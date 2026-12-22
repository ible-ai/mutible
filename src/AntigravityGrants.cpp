// AntigravityGrants.cpp — see AntigravityGrants.h.
#include "AntigravityGrants.h"

#include "Json.h"

#include <cctype>

namespace AntigravityGrants {

namespace {

std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// /private/var is /var and /private/tmp is /tmp on the Mac; doubled and
// trailing slashes dropped.
std::string plain(std::string p) {
    std::string out;
    for (char c : p)
        if (c != '/' || out.empty() || out.back() != '/') out += c;
    if (out.rfind("/private/", 0) == 0) out = out.substr(8);
    while (out.size() > 1 && out.back() == '/') out.pop_back();
    return out;
}

bool climbs(const std::string &p) {
    return p.find("/../") != std::string::npos ||
           (p.size() >= 3 && p.compare(p.size() - 3, 3, "/..") == 0);
}

void strings(const Json &list, std::vector<std::string> &out) {
    for (size_t i = 0; i < list.size(); ++i)
        if (list[i].isString()) out.push_back(list[i].asString());
}

}  // namespace

Rules parseSettings(const std::string &text) {
    const std::string bom = "\xEF\xBB\xBF";
    const std::string t = text.compare(0, bom.size(), bom) == 0 ? text.substr(bom.size()) : text;
    Rules r;
    Json j;
    if (!Json::parse(t, j) || !j.isObject()) return r;
    const Json &p = j["permissions"];
    if (p.isObject()) {
        if (p["allow"].isArray()) strings(p["allow"], r.allow);
        if (p["ask"].isArray()) strings(p["ask"], r.ask);
        if (p["deny"].isArray()) strings(p["deny"], r.deny);
    }
    if (j["toolPermission"].isString()) r.toolPermission = j["toolPermission"].asString();
    return r;
}

std::string tempGrant(const std::string &tmpdir) {
    // Go's os.TempDir() on Unix: $TMPDIR, else /tmp.
    return tmpdir.empty() ? "/tmp" : tmpdir;
}

bool within(const std::string &path, const std::string &folder) {
    if (path.empty() || folder.empty() || path[0] != '/' || folder[0] != '/') return false;
    if (climbs(path)) return false;
    const std::string p = plain(path), f = plain(folder);
    if (f == "/") return true;
    return p == f || (p.size() > f.size() && p.compare(0, f.size(), f) == 0 && p[f.size()] == '/');
}

Cover covers(const std::string &rule, const std::string &tool, const std::string &folder,
             const std::string &home) {
    const std::string r = trim(rule);
    if (r == tool) return Cover::Maybe;   // the tool's name alone: every path, perhaps
    if (r.size() < tool.size() + 2 || r.compare(0, tool.size(), tool) != 0 ||
        r[tool.size()] != '(' || r.back() != ')')
        return Cover::No;
    std::string arg = trim(r.substr(tool.size() + 1, r.size() - tool.size() - 2));
    if (arg.empty()) return Cover::No;
    if (arg == "*" || arg == "**") return Cover::Yes;
    if (arg == "~") arg = home;
    else if (arg.rfind("~/", 0) == 0) arg = home + arg.substr(1);
    // A relative path: perhaps from the workspace, perhaps not; not plain.
    if (arg.empty() || arg[0] != '/') return Cover::Maybe;
    // "<folder>/**" (and "/**/*") is the folder and all of it.
    for (bool again = true; again;) {
        again = false;
        for (const char *tail : {"/**/*", "/**"}) {
            const std::string t = tail;
            if (arg.size() > t.size() && arg.compare(arg.size() - t.size(), t.size(), t) == 0) {
                arg.erase(arg.size() - t.size());
                again = true;
            }
        }
    }
    if (arg.empty()) arg = "/";
    const size_t glob = arg.find_first_of("*?[{");
    if (glob == std::string::npos) {
        if (within(folder, arg)) return Cover::Yes;
        if (within(arg, folder)) return Cover::Maybe;   // a file or folder inside it
        return Cover::No;
    }
    // Another pattern: whether its fixed part (the folders before the first
    // wildcard) is above the folder or inside it. Which files it then
    // matches is agy's syntax, not documented, so it is never plainly all.
    std::string fixed = arg.substr(0, glob);
    const size_t slash = fixed.rfind('/');
    fixed = slash == std::string::npos || slash == 0 ? "/" : fixed.substr(0, slash);
    if (within(folder, fixed) || within(fixed, folder)) return Cover::Maybe;
    return Cover::No;
}

Forecast foresee(const Inputs &in) {
    Forecast f;
    const std::string name = in.agentName.empty() ? "Antigravity" : in.agentName;
    const std::string tp = lower(trim(in.rules.toolPermission));
    if (tp == "strict") {
        f.rule = "\"toolPermission\": \"strict\"";
        f.reason = name + "'s settings ask before everything: " + f.rule;
        return f;
    }
    for (const auto *list : {&in.rules.deny, &in.rules.ask}) {
        for (const std::string &rule : *list) {
            for (const char *tool : {"write_file", "read_file"}) {
                if (covers(rule, tool, in.folder, in.home) != Cover::Yes) continue;
                f.rule = rule;
                f.reason = name + "'s settings " +
                           (list == &in.rules.deny ? "refuse " : "ask before ") +
                           (std::string(tool) == "write_file" ? "writing" : "reading") +
                           " here: " + rule;
                return f;
            }
        }
    }
    if (tp == "always-proceed") {
        f.unasked = f.everyMode = true;
        f.rule = "\"toolPermission\": \"always-proceed\"";
        f.reason = name + "'s settings say never to ask: " + f.rule;
        return f;
    }
    if (!in.tempDir.empty() && within(in.folder, in.tempDir)) {
        f.unasked = true;
        f.reason = "This folder is inside the temporary folder, where " + name +
                   " writes without asking";
        return f;
    }
    const std::string *maybe = nullptr;
    for (const std::string &rule : in.rules.allow) {
        const Cover c = covers(rule, "write_file", in.folder, in.home);
        if (c == Cover::Yes) {
            f.unasked = true;
            f.rule = rule;
            f.reason = name + "'s settings allow writing here without asking: " + rule;
            return f;
        }
        if (c == Cover::Maybe && !maybe) maybe = &rule;
    }
    if (maybe) {
        f.unasked = f.partly = true;
        f.rule = *maybe;
        f.reason = name + "'s settings may allow writing some files here without asking: " + *maybe;
        return f;
    }
    f.reason = name + " asks before each edit here";
    return f;
}

}  // namespace AntigravityGrants
