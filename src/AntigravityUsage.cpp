// AntigravityUsage.cpp — see AntigravityUsage.h.
#include "AntigravityUsage.h"

#include "AgentHarness.h"
#include "AgentTranscript.h"   // parseTime
#include "ClaudeUsage.h"       // formatDuration
#include "Json.h"
#include <cmath>
#include <cstdio>

namespace AntigravityUsage {

namespace {

std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\t' || s[a] == '\n' || s[a] == '\r')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\n' || s[b - 1] == '\r')) b--;
    return s.substr(a, b - a);
}

// agy's words for a failure: `error` (a string or {message}), else its
// `response`.
std::string agyError(const Json &j) {
    const Json &e = j["error"];
    std::string text = e.isString() ? e.asString() : e["message"].asString();
    if (trim(text).empty()) text = j["response"].asString();
    return trim(text);
}

std::string number(double v) {
    char buf[32];
    if (std::fabs(v - std::round(v)) < 1e-9) std::snprintf(buf, sizeof buf, "%.0f", v);
    else std::snprintf(buf, sizeof buf, "%.1f", v);
    return buf;
}

std::string quoted(const std::string &s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
}

}  // namespace

bool parse(const std::string &output, Report &out, const std::string &program) {
    out = Report();
    // The last line that reads as a JSON object.
    Json j;
    bool found = false;
    size_t end = output.size();
    while (end > 0 && !found) {
        size_t start = output.rfind('\n', end - 1);
        start = start == std::string::npos ? 0 : start + 1;
        const std::string line = trim(output.substr(start, end - start));
        if (!line.empty() && line[0] == '{' && Json::parse(line, j) && j.isObject()) found = true;
        end = start == 0 ? 0 : start - 1;
    }
    if (!found && Json::parse(trim(output), j) && j.isObject()) found = true;
    if (!found) {
        out.error = trim(output).empty() ? program + " printed nothing"
                                         : program + "'s answer is not JSON";
        return false;
    }
    const std::string status = j["status"].asString();
    const Json &data = j["command"]["data"];
    if ((!status.empty() && status != "SUCCESS") || !data.isObject()) {
        out.error = agyError(j);
        if (out.error.empty())
            out.error = status.empty() || status == "SUCCESS"
                            ? program + "'s answer has no usage in it"
                            : program + " says " + status;
        return false;
    }
    out.description = trim(data["description"].asString());
    const Json &groups = data["groups"];
    for (size_t g = 0; g < groups.size(); g++) {
        const Json &gj = groups[g];
        if (!gj.isObject()) continue;
        Group group;
        group.name = trim(gj["name"].asString());
        group.description = trim(gj["description"].asString());
        const Json &buckets = gj["buckets"];
        for (size_t i = 0; i < buckets.size(); i++) {
            const Json &bj = buckets[i];
            if (!bj.isObject()) continue;
            Bucket b;
            b.id = bj["id"].asString();
            b.name = trim(bj["name"].asString());
            b.description = trim(bj["description"].asString());
            b.window = trim(bj["window"].asString());
            if (bj["remaining_fraction"].isNumber()) {
                const double f = bj["remaining_fraction"].asNumber();
                b.remainingFraction = f < 0 ? 0 : (f > 1 ? 1 : f);
            }
            if (bj["remaining_amount"].isNumber() && bj["remaining_amount"].asNumber() >= 0)
                b.remainingAmount = bj["remaining_amount"].asNumber();
            b.resetTime = AgentTranscript::parseTime(bj["reset_time"].asString());
            group.buckets.push_back(b);
        }
        out.groups.push_back(group);
    }
    out.ok = true;
    return true;
}

std::vector<std::string> describe(const Report &r, double now) {
    std::vector<std::string> lines;
    if (!r.ok) {
        lines.push_back("Antigravity's usage could not be read" +
                        (r.error.empty() ? std::string(".") : ": " + r.error +
                                                                  (r.error.back() == '.' ? "" : ".")));
        return lines;
    }
    for (const Group &g : r.groups) {
        const std::string who = g.name.empty() ? std::string("Antigravity") : g.name;
        if (g.buckets.empty()) {
            if (!g.description.empty()) lines.push_back(who + ": " + g.description);
            continue;
        }
        for (const Bucket &b : g.buckets) {
            std::string s = who + ": ";
            const double pct = b.remainingFraction * 100;
            const std::string pctText =
                pct < 1 ? std::string("under 1%") : number(std::floor(pct)) + "%";
            if (!b.window.empty()) {
                // "92% of the weekly limit left", "40 left of the daily limit"
                const std::string limit = b.window + " limit";
                if (b.remainingFraction == 0) s += "none of the " + limit + " left";
                else if (b.remainingFraction > 0) s += pctText + " of the " + limit + " left";
                else if (b.remainingAmount >= 0) s += number(b.remainingAmount) + " left of the " + limit;
                else s += limit + ", no figure given";
            } else {
                // "Credits, 2.5 left"
                s += (b.name.empty() ? (b.id.empty() ? std::string("limit") : b.id) : b.name) + ", ";
                if (b.remainingFraction == 0) s += "none left";
                else if (b.remainingFraction > 0) s += pctText + " left";
                else if (b.remainingAmount >= 0) s += number(b.remainingAmount) + " left";
                else s += "no figure given";
            }
            if (b.resetTime > now)
                s += "; it resets in " + ClaudeUsage::formatDuration(b.resetTime - now);
            lines.push_back(s + ".");
        }
    }
    if (lines.empty()) lines.push_back("Antigravity reports no limits for this account.");
    return lines;
}

std::string shellLine(const std::string &agentCommand) {
    const std::string program =
        AgentHarness::programPath(AgentHarness::Kind::Antigravity, agentCommand);
    std::string word;
    if (program.size() > 2 && program[0] == '~' && program[1] == '/')
        word = "~/" + quoted(program.substr(2));
    else
        word = quoted(program);
    return "exec " + word + " usage --json";
}

std::string failureLine(int status, const std::string &stderrText, const std::string &program) {
    // The first line with something on it.
    std::string first;
    for (size_t start = 0; start <= stderrText.size() && first.empty();) {
        size_t nl = stderrText.find('\n', start);
        if (nl == std::string::npos) nl = stderrText.size();
        first = trim(stderrText.substr(start, nl - start));
        start = nl + 1;
    }
    if (first.size() > 200) first = first.substr(0, 200) + "…";
    std::string s = "Antigravity's usage could not be read: ";
    if (status == 127) s += program + " was not found";
    else s += program + " exited with status " + std::to_string(status);
    if (!first.empty()) s += " (" + first + ")";
    return s + ".";
}

}  // namespace AntigravityUsage
