// AgentView.cpp — see AgentView.h.
#include "AgentView.h"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <map>
#include <set>

namespace AgentView {

using AgentIndex::Place;

std::vector<FileGroup> groupFiles(const std::vector<AgentIndex::FileTouch> &files) {
    std::vector<FileGroup> out;
    for (Place p : {Place::Main, Place::Worktree, Place::Outside}) {
        FileGroup g{p, {}};
        for (size_t i = 0; i < files.size(); i++)
            if (files[i].place == p && files[i].touched()) g.files.push_back(i);
        if (!g.files.empty()) out.push_back(std::move(g));
    }
    return out;
}

static std::string parentOf(const std::string &path) {
    size_t slash = path.rfind('/');
    if (slash == std::string::npos) return "";
    return slash == 0 ? "/" : path.substr(0, slash);
}

// `dir` below `root`: "" for root itself, "a/b" below it; npos-like false
// when it is not inside.
static bool below(const std::string &dir, const std::string &root, std::string *out) {
    if (root.empty()) return false;
    if (dir == root) { *out = ""; return true; }
    if (dir.size() > root.size() && dir.compare(0, root.size(), root) == 0 && dir[root.size()] == '/') {
        *out = dir.substr(root.size() + 1);
        return true;
    }
    return false;
}

std::string folderText(const std::string &path, AgentIndex::Place place,
                       const std::string &folder, const std::string &worktree,
                       const std::string &scratchpad, const std::string &home) {
    const std::string dir = parentOf(AgentIndex::normalizePath(path));
    std::string rel;
    if (place == AgentIndex::Place::Worktree) {
        if (below(dir, AgentIndex::normalizePath(worktree), &rel)) return rel;
        const std::string mark = "/.claude/worktrees/";
        size_t at = dir.rfind(mark);   // the innermost, as AgentIndex's worktreeOf
        if (at != std::string::npos) {
            size_t start = at + mark.size();
            size_t end = dir.find('/', start);
            return end == std::string::npos ? "" : dir.substr(end + 1);
        }
    }
    if (place == AgentIndex::Place::Main && below(dir, AgentIndex::normalizePath(folder), &rel))
        return rel;
    if (!scratchpad.empty() && below(dir, AgentIndex::normalizePath(scratchpad), &rel))
        return rel.empty() ? "scratchpad" : "scratchpad/" + rel;
    if (below(dir, home, &rel)) return rel.empty() ? "~" : "~/" + rel;
    return dir;
}

static std::string plural(int n, const char *one, const char *many) {
    return std::to_string(n) + " " + (n == 1 ? one : many);
}

std::string countsText(int files, int commands) {
    if (files <= 0 && commands <= 0) return "no files or commands";
    std::string f = files > 0 ? plural(files, "file", "files") : "no files";
    std::string c = commands > 0 ? plural(commands, "command", "commands") : "no commands";
    return f + ", " + c;
}

std::string detailLine(bool running, const std::string &age, const std::string &where,
                       int files, int commands) {
    return detailLine(running ? RowState::Running : RowState::Finished, age, where, files,
                      commands);
}

RowState rowState(bool running, int mark, int depth) {
    if (depth == 0 && mark == 1) return RowState::Waiting;
    if (depth == 0 && mark == 2) return RowState::Done;
    return running ? RowState::Running : RowState::Finished;
}

const char *stateWords(RowState s) {
    switch (s) {
    case RowState::Running: return "running";
    case RowState::Finished: return "finished";
    case RowState::Waiting: return "waiting for you";
    case RowState::Done: return "done";
    }
    return "";
}

std::set<std::string> sessionsOf(const std::vector<RunningAgent> &running) {
    std::set<std::string> out;
    for (const RunningAgent &r : running)
        for (const std::string &id : r.sessions)
            if (!id.empty()) out.insert(id);
    return out;
}

std::vector<size_t> unlisted(const std::vector<RunningAgent> &running,
                             const std::set<std::string> &listed) {
    std::vector<size_t> out;
    for (size_t i = 0; i < running.size(); i++) {
        bool found = false;
        for (const std::string &id : running[i].sessions)
            if (!id.empty() && listed.count(id)) { found = true; break; }
        if (!found) out.push_back(i);
    }
    return out;
}

// A title's leading marks: spaces, '*', and the symbols agents draw there
// (Claude Code's ✳ and braille spinner, U+2700-U+27BF and U+2800-U+28FF;
// the middle dot and bullets).
static size_t skipMarks(const std::string &t, size_t i) {
    while (i < t.size()) {
        unsigned char c = (unsigned char)t[i];
        if (c == ' ' || c == '*' || c == '\t') { i++; continue; }
        if (c == 0xE2 && i + 2 < t.size()) {
            unsigned char c1 = (unsigned char)t[i + 1];
            // U+2700-U+28FF: E2 9C 80 .. E2 A3 BF; U+2022 bullet E2 80 A2; U+00B7 is C2 B7.
            if ((c1 >= 0x9C && c1 <= 0xA3) || (c1 == 0x80 && (unsigned char)t[i + 2] == 0xA2)) {
                i += 3;
                continue;
            }
        }
        if (c == 0xC2 && i + 1 < t.size() && (unsigned char)t[i + 1] == 0xB7) { i += 2; continue; }
        break;
    }
    return i;
}

std::string runningName(const std::string &title, const std::string &agent) {
    std::string t = title;
    for (const char *prefix : {"Antigravity CLI", "Antigravity", "Claude Code"}) {
        const std::string p = prefix;
        if (t.compare(0, p.size(), p) == 0 && (t.size() == p.size() || t[p.size()] == ' ')) {
            t = t.substr(p.size());
            break;
        }
    }
    size_t i = skipMarks(t, 0);
    t = t.substr(i);
    while (!t.empty() && (t.back() == ' ' || t.back() == '\t')) t.pop_back();
    std::string lower;
    for (char c : t) lower += (char)std::tolower((unsigned char)c);
    static const char *const kNothing[] = {"", "agy", "claude", "zsh", "bash", "sh", "fish", "-zsh",
                                           "antigravity", "claude code"};
    for (const char *n : kNothing)
        if (lower == n) return agent + " in a terminal";
    return AgentIndex::describePrompt(t, 80);
}

std::string runningDetail(RowState state, const std::string &agent) {
    std::string out = stateWords(state);
    if (!agent.empty()) out += " · " + agent;
    return out + " · in a terminal, no session found";
}

const char *stateWord(RowState s) {
    return s == RowState::Waiting ? "waiting" : stateWords(s);
}

std::string summaryLine(int waiting, int running, int total) {
    if (total <= 0) return "";
    std::string s;
    if (waiting > 0) s += std::to_string(waiting) + " waiting \xC2\xB7 ";
    if (running > 0) s += std::to_string(running) + " running \xC2\xB7 ";
    return s + std::to_string(total) + (total == 1 ? " session" : " sessions");
}

std::string detailLine(RowState state, const std::string &age, const std::string &where,
                       int files, int commands) {
    std::vector<std::string> parts;
    parts.push_back(stateWords(state));
    if (!age.empty()) parts.push_back(age);
    if (!where.empty()) parts.push_back(where);
    if (files >= 0 && commands >= 0) parts.push_back(countsText(files, commands));
    std::string s;
    for (const std::string &p : parts) {
        if (!s.empty()) s += " \xC2\xB7 ";   // " · "
        s += p;
    }
    return s;
}

std::string emptyText(bool projectsMissing, bool loaded, const std::string &projectsDir,
                      const std::string &agent, bool everyFolder) {
    if (!loaded) return "Reading agent transcripts\xE2\x80\xA6";
    const std::string where = everyFolder ? "on this Mac" : "in this folder";
    if (projectsMissing)
        return "No " + agent + " transcripts: " + projectsDir +
               " does not exist. Sessions show here once " + agent + " has worked " + where + ".";
    return everyFolder ? "No agent sessions are recorded on this Mac."
                       : "No agent sessions have worked in this folder.";
}

std::vector<FolderGroup> groupByFolder(const std::vector<DashboardSession> &sessions) {
    std::map<std::string, size_t> at;
    std::vector<FolderGroup> out;
    std::vector<size_t> order(sessions.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](size_t a, size_t b) {
        return sessions[a].lastActivity > sessions[b].lastActivity;
    });
    for (size_t i : order) {
        const DashboardSession &s = sessions[i];
        const std::string folder = AgentIndex::projectFolder(s.cwd, s.worktree);
        auto it = at.find(folder);
        if (it == at.end()) {
            it = at.emplace(folder, out.size()).first;
            FolderGroup g;
            g.folder = folder;
            g.newest = s.lastActivity;
            out.push_back(std::move(g));
        }
        out[it->second].sessions.push_back(i);
    }
    // Newest first already (each group made at its newest session); the
    // sessions that recorded no folder last.
    std::stable_partition(out.begin(), out.end(),
                          [](const FolderGroup &g) { return !g.folder.empty(); });
    return out;
}

std::string folderTitle(const std::string &folder, const std::string &home) {
    if (folder.empty()) return "No folder recorded";
    std::string h = home;
    while (h.size() > 1 && h.back() == '/') h.pop_back();
    if (!h.empty() && h != "/" && AgentIndex::isInside(folder, h))
        return "~" + folder.substr(h.size());
    return folder;
}

std::string worktreeBadge(int ahead, bool dirty) {
    std::string s;
    if (ahead > 0) s = std::to_string(ahead) + " ahead";
    if (dirty) s += s.empty() ? "modified" : " \xC2\xB7 modified";
    if (s.empty() && ahead == 0) s = "up to date";
    return s;
}

std::string mainRef(const std::vector<AgentIndex::Worktree> &all) {
    for (const AgentIndex::Worktree &w : all) {
        if (!w.main) continue;
        if (!w.branch.empty()) return w.branch;
        return w.head;
    }
    return "";
}

CompareBase compareBase(const std::string &mainRef, const std::string &mergeBase) {
    std::string sha = mergeBase;
    while (!sha.empty() && std::isspace((unsigned char)sha.back())) sha.pop_back();
    while (!sha.empty() && std::isspace((unsigned char)sha.front())) sha.erase(0, 1);
    bool hex = sha.size() >= 7;
    for (char c : sha) hex = hex && ((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'));
    CompareBase b;
    if (!hex) {
        b.ref = mainRef;
        b.label = mainRef;
        return b;
    }
    b.ref = sha;
    b.label = mainRef + " at the branch point (" + sha.substr(0, 7) + ")";
    return b;
}

bool indexesFolder(const std::string &folder, const std::string &home) {
    auto trim = [](std::string p) {
        while (p.size() > 1 && p.back() == '/') p.pop_back();
        return p;
    };
    const std::string f = trim(folder);
    if (f.empty() || f == "/") return false;
    return home.empty() || f != trim(home);
}

static std::vector<std::string> splitNul(const std::string &s) {
    std::vector<std::string> out;
    size_t a = 0;
    while (a < s.size()) {
        size_t b = s.find('\0', a);
        if (b == std::string::npos) b = s.size();
        out.push_back(s.substr(a, b - a));
        a = b + 1;
    }
    return out;
}

std::vector<Change> parseChanges(const std::string &nameStatusZ, const std::string &untrackedZ) {
    std::vector<Change> out;
    std::set<std::string> seen;
    std::vector<std::string> f = splitNul(nameStatusZ);
    for (size_t i = 0; i < f.size();) {
        const std::string &st = f[i];
        if (st.empty()) { i++; continue; }
        Change c;
        c.status = st[0];
        bool two = c.status == 'R' || c.status == 'C';
        if (two) {
            if (i + 2 >= f.size()) break;
            c.from = f[i + 1];
            c.path = f[i + 2];
            i += 3;
        } else {
            if (i + 1 >= f.size()) break;
            c.path = f[i + 1];
            i += 2;
        }
        if (c.path.empty() || !seen.insert(c.path).second) continue;
        out.push_back(std::move(c));
    }
    for (const std::string &p : splitNul(untrackedZ)) {
        if (p.empty() || !seen.insert(p).second) continue;
        Change c;
        c.status = '?';
        c.path = p;
        out.push_back(std::move(c));
    }
    std::sort(out.begin(), out.end(),
              [](const Change &a, const Change &b) { return a.path < b.path; });
    return out;
}

static std::string grouped(long long n) {
    std::string digits = std::to_string(n < 0 ? -n : n), out;
    int k = 0;
    for (size_t i = digits.size(); i-- > 0;) {
        out.insert(out.begin(), digits[i]);
        if (++k % 3 == 0 && i > 0) out.insert(out.begin(), ',');
    }
    return n < 0 ? "-" + out : out;
}

std::string summaryText(const AgentEvidence::Summary &s) {
    if (!s.found) return "";
    std::vector<std::string> parts;
    if (s.failed > 0) parts.push_back(grouped(s.failed) + " failed");
    if (s.errors > 0) parts.push_back(grouped(s.errors) + (s.errors == 1 ? " error" : " errors"));
    parts.push_back(grouped(s.passed) + " passed");
    if (s.skipped > 0) parts.push_back(grouped(s.skipped) + " skipped");
    // mutible's own "N passed, 0 failed" says so even with none failed.
    if (s.failed == 0 && s.format == "count") parts.push_back("0 failed");
    std::string out;
    for (const std::string &p : parts) {
        if (!out.empty()) out += ", ";
        out += p;
    }
    return out;
}

const char *resultWord(const AgentEvidence::Command &c) {
    if (!c.answered) return "running";
    return c.isError ? "error" : "ok";
}

std::string moreLinesText(long long omitted) {
    if (omitted < 0) return "more lines";
    return grouped(omitted) + (omitted == 1 ? " more line" : " more lines");
}

std::string clipLine(const std::string &line, size_t max) {
    if (line.size() <= max) return line;
    size_t n = max;
    while (n > 0 && (static_cast<unsigned char>(line[n]) & 0xC0) == 0x80) n--;
    return line.substr(0, n) + "\xE2\x80\xA6";
}

std::string notFoundText(const std::string &target, const std::vector<std::string> &tried,
                         const std::string &home) {
    std::string s = "Not found: " + target;
    if (tried.empty()) return s;
    s += " (looked in ";
    for (size_t i = 0; i < tried.size(); i++) {
        std::string t = tried[i];
        if (!home.empty() && (t == home || t.compare(0, home.size() + 1, home + "/") == 0))
            t = "~" + t.substr(home.size());
        if (i) s += ", ";
        s += t;
    }
    return s + ")";
}

bool taskMatches(const std::string &taskPath, const std::string &taskPrompt, double taskStarted,
                 const std::string &sessionWorktree, const std::string &sessionCwd,
                 const std::string &sessionPrompt, double sessionStarted) {
    if (!taskPath.empty()) {
        if (!sessionWorktree.empty() && sessionWorktree == taskPath) return true;
        if (!sessionCwd.empty() && AgentIndex::isInside(sessionCwd, taskPath)) return true;
    }
    const std::string want = AgentIndex::describePrompt(taskPrompt, 80);
    return !want.empty() && want == sessionPrompt && sessionStarted > 0 &&
           sessionStarted >= taskStarted - 60;
}

}  // namespace AgentView
