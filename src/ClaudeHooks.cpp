// ClaudeHooks.cpp — see ClaudeHooks.h.
#include "ClaudeHooks.h"
#include "Rename.h"
#include "ControlProtocol.h"
#include <cerrno>
#include <climits>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

namespace ClaudeHooks {

const char *const kCommand = "mutible notify --from-hook";

Action actionFor(const std::string &e) {
    if (e == "Notification" || e == "PermissionRequest") return Action::Waiting;
    if (e == "Stop") return Action::Done;
    if (e == "UserPromptSubmit" || e == "PostToolUse") return Action::Clear;
    return Action::None;
}

const char *actionName(Action a) {
    switch (a) {
    case Action::Waiting: return "waiting";
    case Action::Done: return "done";
    case Action::Clear: return "clear";
    case Action::None: break;
    }
    return "";
}

Action actionNamed(const std::string &w) {
    if (w == "waiting") return Action::Waiting;
    if (w == "done") return Action::Done;
    if (w == "clear") return Action::Clear;
    return Action::None;
}

bool parseHookInput(const std::string &text, HookInput &out) {
    out = HookInput();
    Json j;
    if (!Json::parse(text, j) || !j.isObject()) return false;
    out.event = j["hook_event_name"].asString();
    out.sessionId = j["session_id"].asString();
    out.transcriptPath = j["transcript_path"].asString();
    out.cwd = j["cwd"].asString();
    out.message = j["message"].asString();
    out.tool = j["tool_name"].asString();
    out.notificationType = j["notification_type"].asString();
    if (out.tool == "AskUserQuestion") {
        const Json &input = j["tool_input"];
        const Json &qs = input["questions"];
        if (qs.isArray() && qs.size() > 0) out.question = qs[0]["question"].asString();
        if (out.question.empty()) out.question = input["question"].asString();
    }
    out.hasLastReply = j["last_assistant_message"].isString();
    out.lastReply = j["last_assistant_message"].asString();
    return true;
}

const char *const kAskingTools = "AskUserQuestion|ExitPlanMode";

bool isAskingTool(const std::string &tool) {
    return tool == "AskUserQuestion" || tool == "ExitPlanMode";
}

Decision decide(const HookInput &in, const std::string &reply) {
    Decision d;
    const std::string &e = in.event;
    if (e == "Notification") {
        d.action = Action::Waiting;
        d.message = in.message;
    } else if (e == "PermissionRequest") {
        d.action = Action::Waiting;
        d.message = in.tool.empty() ? std::string("Claude needs your permission")
                                    : "Claude needs your permission to use " + in.tool;
    } else if (e == "PreToolUse") {
        if (in.tool == "AskUserQuestion") {
            d.action = Action::Waiting;
            d.message = in.question.empty() ? std::string("Claude has a question for you")
                                            : in.question;
        } else if (in.tool == "ExitPlanMode") {
            d.action = Action::Waiting;
            d.message = "Claude has a plan for you to approve";
        }
    } else if (e == "Stop") {
        d.message = questionAtEnd(reply);
        d.action = d.message.empty() ? Action::Done : Action::Waiting;
    } else if (e == "UserPromptSubmit" || e == "PostToolUse") {
        d.action = Action::Clear;
    }
    return d;
}

namespace {

bool isBlank(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

std::string trimmed(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && isBlank(s[a])) a++;
    while (b > a && isBlank(s[b - 1])) b--;
    return s.substr(a, b - a);
}

bool startsWith(const std::string &s, const char *p) { return s.compare(0, strlen(p), p) == 0; }

bool endsWith(const std::string &s, const char *end) {
    const size_t n = strlen(end);
    return s.size() >= n && s.compare(s.size() - n, n, end) == 0;
}

bool isFence(const std::string &line) {
    const std::string t = trimmed(line);
    return startsWith(t, "```") || startsWith(t, "~~~");
}

// A list item: "- ", "* ", "+ ", "1. ", "2) ", indented or not.
bool isListItem(const std::string &line) {
    const std::string t = trimmed(line);
    if (t.size() >= 2 && (t[0] == '-' || t[0] == '*' || t[0] == '+') && t[1] == ' ') return true;
    size_t i = 0;
    while (i < t.size() && i < 3 && t[i] >= '0' && t[i] <= '9') i++;
    return i > 0 && i + 1 < t.size() && (t[i] == '.' || t[i] == ')') && t[i + 1] == ' ';
}

// Does this text end with a question mark, past closing emphasis, quotes
// and brackets?
bool endsWithQuestionMark(std::string t) {
    t = trimmed(t);
    static const char *const closers[] = {"\xE2\x80\x9D", "\xE2\x80\x99", "\xC2\xBB",
                                          "\xEF\xBC\x89", "*", "_", "`", ")", "]", "\"", "'"};
    for (bool more = true; more && !t.empty();) {
        more = false;
        for (const char *c : closers)
            if (endsWith(t, c)) {
                t.erase(t.size() - strlen(c));
                more = true;
            }
        t = trimmed(t);
    }
    return endsWith(t, "?") || endsWith(t, "\xEF\xBC\x9F");   // or U+FF1F
}

// The paragraph as one line, emphasis marks taken out, its end kept when
// long: from a sentence's start where one is near, else a word's, after "…".
std::string tooltipText(const std::vector<std::string> &lines) {
    std::string s;
    for (const std::string &l : lines) {
        std::string t = trimmed(l);
        if (t.empty()) continue;
        if (!s.empty()) s += ' ';
        s += t;
    }
    std::string out;
    for (size_t i = 0; i < s.size(); i++) {
        if ((s[i] == '*' || s[i] == '_') && i + 1 < s.size() && s[i + 1] == s[i]) {
            i++;
            continue;
        }
        out += s[i];
    }
    const size_t kMax = 200;
    if (out.size() <= kMax) return out;
    size_t from = out.size() - kMax;
    // The first sentence that starts within the last kMax bytes.
    for (size_t i = from; i + 1 < out.size(); i++)
        if (i > 0 && out[i] == ' ' &&
            (out[i - 1] == '.' || out[i - 1] == '!' || out[i - 1] == '?' || out[i - 1] == ':'))
            return trimmed(out.substr(i + 1));
    while (from < out.size() && out[from] != ' ') from++;
    return "\xE2\x80\xA6" + trimmed(out.substr(from));
}

}  // namespace

std::string questionAtEnd(const std::string &reply) {
    // Paragraphs, split at blank lines; a fenced block is one paragraph of
    // code, whatever blank lines it holds.
    struct Para {
        std::vector<std::string> lines;
        bool code = false;
    };
    std::vector<Para> paras;
    bool inFence = false, open = false;
    for (size_t start = 0; start <= reply.size();) {
        size_t nl = reply.find('\n', start);
        if (nl == std::string::npos) nl = reply.size();
        const std::string line = reply.substr(start, nl - start);
        start = nl + 1;
        if (isFence(line)) {
            if (!inFence) {
                paras.push_back(Para());
                paras.back().code = true;
            }
            paras.back().lines.push_back(line);
            inFence = !inFence;
            open = false;
            continue;
        }
        if (inFence) {
            paras.back().lines.push_back(line);
            continue;
        }
        if (trimmed(line).empty()) {
            open = false;
            continue;
        }
        if (!open) paras.push_back(Para());
        open = true;
        paras.back().lines.push_back(line);
    }
    // The last paragraph; a list of choices after a question gives way to
    // the lines before it, in its own paragraph or the one before.
    for (size_t k = paras.size(), tries = 0; k > 0 && tries < 2; k--, tries++) {
        const Para &p = paras[k - 1];
        if (p.code) return "";
        std::vector<std::string> lines = p.lines;
        size_t listLines = 0;
        while (!lines.empty() && isListItem(lines.back())) {
            lines.pop_back();
            listLines++;
        }
        // A list whose last item asks (open questions, one to a line).
        if (listLines && endsWithQuestionMark(p.lines.back())) return tooltipText(p.lines);
        if (lines.empty()) continue;   // all choices: the question is the paragraph before
        if (!endsWithQuestionMark(lines.back())) return "";
        return tooltipText(lines);
    }
    return "";
}

std::string lastReplyInTranscript(const std::string &tail) {
    size_t end = tail.size();
    while (end > 0) {
        const size_t nl = tail.rfind('\n', end - 1);
        const size_t begin = nl == std::string::npos ? 0 : nl + 1;
        const std::string line = tail.substr(begin, end - begin);
        end = nl == std::string::npos ? 0 : nl;
        Json j;
        if (line.empty() || !Json::parse(line, j) || !j.isObject()) continue;
        const std::string type = j["type"].asString();
        if (j["isSidechain"].isBool() && j["isSidechain"].asBool()) continue;
        if (type == "user") return "";
        if (type != "assistant") continue;
        const Json &content = j["message"]["content"];
        if (content.isString()) return content.asString();
        std::string text;
        bool tool = false;
        for (size_t i = 0; i < content.size(); i++) {
            const std::string bt = content[i]["type"].asString();
            if (bt == "text") {
                if (!text.empty()) text += "\n\n";
                text += content[i]["text"].asString();
            } else if (bt == "tool_use" || bt == "server_tool_use") {
                tool = true;
            }
        }
        if (tool) return "";
        if (!text.empty()) return text;
        // Only thinking: the text, when there is any, is in a line before.
    }
    return "";
}

std::string readTail(const std::string &path, size_t maxBytes) {
    if (path.empty()) return "";
    int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) return "";
    std::string out;
    struct stat st;
    if (fstat(fd, &st) == 0 && S_ISREG(st.st_mode)) {
        const off_t size = st.st_size;
        const off_t from = size > (off_t)maxBytes ? size - (off_t)maxBytes : 0;
        out.resize((size_t)(size - from));
        size_t got = 0;
        while (got < out.size()) {
            const ssize_t n = pread(fd, &out[got], out.size() - got, from + (off_t)got);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            got += (size_t)n;
        }
        out.resize(got);
    }
    close(fd);
    return out;
}

int parsePositive(const char *text) {
    if (!text || !*text) return 0;
    int n = 0, digits = 0;
    for (const char *p = text; *p; p++) {
        if (*p < '0' || *p > '9' || ++digits > 9) return 0;
        n = n * 10 + (*p - '0');
    }
    return n;
}

bool notifyArgsFromHook(const std::string &stdinText, const char *terminalVar,
                        const char *pidVar, Json &args, int &pid) {
    args = Json::object();
    pid = parsePositive(pidVar);
    const int terminal = parsePositive(terminalVar);
    if (!pid || !terminal) return false;
    HookInput in;
    if (!parseHookInput(stdinText, in)) return false;
    std::string reply;
    if (in.event == "Stop")
        reply = in.hasLastReply ? in.lastReply
                                : lastReplyInTranscript(readTail(in.transcriptPath, 256 * 1024));
    const Decision d = decide(in, reply);
    if (d.action == Action::None) return false;
    args.set("terminal", terminal);
    args.set("state", actionName(d.action));
    args.set("event", in.event);
    if (!d.message.empty()) args.set("message", ControlChannel::cleanNoteText(d.message));
    if (!in.tool.empty() && (in.event == "PreToolUse" || in.event == "PermissionRequest" ||
                             in.event == "PostToolUse"))
        args.set("tool", in.tool);
    if (!in.sessionId.empty()) args.set("session_id", in.sessionId);
    if (!in.transcriptPath.empty()) args.set("transcript_path", in.transcriptPath);
    if (!in.cwd.empty()) args.set("cwd", in.cwd);
    return true;
}

// ------------------------------------------------------- the configuration
const std::vector<std::string> &events() {
    static const std::vector<std::string> e = {"Notification", "Stop", "UserPromptSubmit",
                                               "PostToolUse", "PreToolUse", "PermissionRequest"};
    return e;
}

namespace {

Json entry(const std::string &command, const std::string &event) {
    Json hook = Json::object();
    hook.set("type", "command");
    hook.set("command", command);
    Json list = Json::array();
    list.push(hook);
    Json e = Json::object();
    // PreToolUse runs for every tool call: only the asking tools need it.
    if (event == "PreToolUse") e.set("matcher", kAskingTools);
    e.set("hooks", list);
    return e;
}

bool isOurCommand(const std::string &c) {
    // Any spelling that runs `mutible notify --from-hook` (a full path to
    // the launcher, extra flags after it) counts as installed.
    // The command before the rename (src/Rename.h) counts too: Claude
    // Code's settings files keep it, and it still runs.
    for (const char *name : {"mutible", Rename::kOldName})
        if (c.find(std::string(name) + " notify --from-hook") != std::string::npos ||
            (c.find(name) != std::string::npos && c.find(" notify --from-hook") != std::string::npos))
            return true;
    return false;
}

}  // namespace

bool runsOurCommand(const Json &e) {
    const Json &hooks = e["hooks"];
    for (size_t i = 0; i < hooks.size(); i++)
        if (isOurCommand(hooks[i]["command"].asString())) return true;
    return false;
}

Json configuration() { return configuration(kCommand, {}); }

Json configuration(const std::string &command, const std::vector<std::string> &only) {
    Json hooks = Json::object();
    for (const std::string &ev : events()) {
        bool wanted = only.empty();
        for (const std::string &o : only) wanted = wanted || o == ev;
        if (!wanted) continue;
        Json list = Json::array();
        list.push(entry(command, ev));
        hooks.set(ev, list);
    }
    Json root = Json::object();
    root.set("hooks", hooks);
    return root;
}

std::string commandFor(const std::string &launcher) {
    if (launcher.empty()) return kCommand;
    bool plain = true;
    for (unsigned char c : launcher) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                        c == '/' || c == '.' || c == '_' || c == '-' || c == '+' || c == ',' ||
                        c == ':' || c == '@' || c == '%';
        plain = plain && ok;
    }
    std::string quoted = launcher;
    if (!plain) {
        quoted = "'";
        for (char c : launcher) quoted += c == '\'' ? std::string("'\\''") : std::string(1, c);
        quoted += "'";
    }
    return quoted + " notify --from-hook";
}

bool installed(const std::string &text) {
    MergeResult r = merge(text);
    return r.ok && !r.changed;
}

bool partlyInstalled(const std::string &text) {
    MergeResult r = merge(text);
    return r.ok && r.changed && r.added.size() < events().size();
}

std::string eventList(const std::vector<std::string> &ev) {
    std::string out;
    for (size_t i = 0; i < ev.size(); i++) {
        if (i) out += ev.size() == 2 ? " and " : (i + 1 == ev.size() ? ", and " : ", ");
        out += ev[i];
    }
    return out;
}

MergeResult merge(const std::string &text) { return merge(text, kCommand); }

MergeResult merge(const std::string &text, const std::string &command) {
    MergeResult r;
    bool blank = true;
    for (char c : text)
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') blank = false;
    Json root = Json::object();
    if (!blank) {
        std::string err;
        if (!Json::parse(text, root, &err)) {
            r.error = "it is not valid JSON (" + err + ")";
            return r;
        }
        if (!root.isObject()) {
            r.error = "it is not a JSON object";
            return r;
        }
    }
    const Json &oldHooks = root["hooks"];
    if (root.has("hooks") && !oldHooks.isObject()) {
        r.error = "its \"hooks\" is not an object";
        return r;
    }
    for (const auto &kv : oldHooks.items())
        if (!kv.second.isArray()) {
            for (const std::string &ev : events())
                if (kv.first == ev) {
                    r.error = "its \"hooks\" entry for " + ev + " is not a list";
                    return r;
                }
        }
    // The user's events in their order, each list as it was plus ours at
    // its end when missing; then the events it did not have yet.
    Json hooks = Json::object();
    for (const auto &kv : oldHooks.items()) {
        bool ours = false;
        for (const std::string &ev : events()) ours = ours || kv.first == ev;
        if (!ours) {
            hooks.set(kv.first, kv.second);
            continue;
        }
        bool have = false;
        for (size_t i = 0; i < kv.second.size(); i++) have = have || runsOurCommand(kv.second[i]);
        if (have) {
            hooks.set(kv.first, kv.second);
            continue;
        }
        Json list = Json::array();
        for (size_t i = 0; i < kv.second.size(); i++) list.push(kv.second[i]);
        list.push(entry(command, kv.first));
        hooks.set(kv.first, list);
        r.added.push_back(kv.first);
    }
    for (const std::string &ev : events()) {
        if (oldHooks.has(ev)) continue;
        Json list = Json::array();
        list.push(entry(command, ev));
        hooks.set(ev, list);
        r.added.push_back(ev);
    }
    r.ok = true;
    r.changed = !r.added.empty();
    if (!r.changed) return r;
    Json out = Json::object();
    bool placed = false;
    for (const auto &kv : root.items()) {
        if (kv.first == "hooks") {
            out.set("hooks", hooks);
            placed = true;
        } else {
            out.set(kv.first, kv.second);
        }
    }
    if (!placed) out.set("hooks", hooks);
    r.text = ControlChannel::prettyJson(out) + "\n";
    return r;
}

std::string writeTarget(const std::string &path) {
    char resolved[PATH_MAX];
    if (realpath(path.c_str(), resolved)) return resolved;
    std::string p = path;
    for (int hops = 0; hops < 40; hops++) {
        struct stat st;
        if (lstat(p.c_str(), &st) != 0 || !S_ISLNK(st.st_mode)) return p;
        char buf[PATH_MAX];
        const ssize_t n = readlink(p.c_str(), buf, sizeof buf - 1);
        if (n <= 0) return p;
        std::string next(buf, (size_t)n);
        if (next[0] != '/') {
            const size_t slash = p.rfind('/');
            next = (slash == std::string::npos ? std::string() : p.substr(0, slash + 1)) + next;
        }
        p = next;
    }
    return std::string();
}

namespace {

// Overwrites the file itself: every name it has sees the new text.
bool writeInPlace(const std::string &target, const std::string &text, std::string &error) {
    const int fd = open(target.c_str(), O_WRONLY | O_CLOEXEC | O_NOFOLLOW);
    if (fd < 0) {
        error = target + ": " + std::strerror(errno);
        return false;
    }
    size_t off = 0;
    int failed = 0;
    while (off < text.size() && !failed) {
        const ssize_t n = pwrite(fd, text.data() + off, text.size() - off, (off_t)off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) failed = n < 0 ? errno : EIO;
        else off += (size_t)n;
    }
    if (!failed && ftruncate(fd, (off_t)text.size()) != 0) failed = errno;
    if (!failed && fsync(fd) != 0) failed = errno;
    if (close(fd) != 0 && !failed) failed = errno;
    if (failed) error = target + ": " + std::strerror(failed);
    return !failed;
}

}  // namespace

bool writeSettingsFile(const std::string &path, const std::string &text, unsigned newMode,
                       std::string &error) {
    const std::string target = writeTarget(path);
    if (target.empty()) {
        error = path + ": the symbolic link loops";
        return false;
    }
    mode_t mode = (mode_t)(newMode & 07777);
    struct stat st;
    if (stat(target.c_str(), &st) == 0) {
        if (!S_ISREG(st.st_mode)) {
            error = path + " is not a plain file";
            return false;
        }
        mode = st.st_mode & 07777;
        // A file with other names (a dotfile manager's hard link): a rename
        // would leave them on the old text, so it is written in place, as
        // FolderSearch::writeFileAtomically does.
        if (st.st_nlink > 1) return writeInPlace(target, text, error);
    }
    std::string tmp = target + ".mutible-XXXXXX";
    std::vector<char> name(tmp.begin(), tmp.end());
    name.push_back('\0');
    const int fd = mkstemp(name.data());
    if (fd < 0) {
        error = target + ": " + std::strerror(errno);
        return false;
    }
    fchmod(fd, mode);
    size_t off = 0;
    bool ok = true;
    while (off < text.size()) {
        const ssize_t n = write(fd, text.data() + off, text.size() - off);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) { ok = false; break; }
        off += (size_t)n;
    }
    ok = ok && fsync(fd) == 0;
    ok = close(fd) == 0 && ok;
    if (!ok || rename(name.data(), target.c_str()) != 0) {
        error = target + ": " + std::strerror(errno);
        unlink(name.data());
        return false;
    }
    return true;
}

// ------------------------------------------------------- installing
std::string settingsPath(const char *configDir, const char *home) {
    if (configDir && *configDir) {
        std::string dir = configDir;
        while (!dir.empty() && (dir.back() == ' ' || dir.back() == '\n' || dir.back() == '\t'))
            dir.pop_back();
        while (dir.size() > 1 && dir.back() == '/') dir.pop_back();
        return dir + "/settings.json";
    }
    return std::string(home && *home ? home : "") + "/.claude/settings.json";
}

bool readSettingsFile(const std::string &path, std::string &text, bool &exists,
                      std::string &error) {
    text.clear();
    exists = false;
    struct stat st;
    if (stat(path.c_str(), &st) != 0) {
        if (errno == ENOENT) return true;
        error = path + ": " + std::strerror(errno);
        return false;
    }
    if (!S_ISREG(st.st_mode)) {
        error = path + " is not a plain file";
        return false;
    }
    const int fd = open(path.c_str(), O_RDONLY | O_CLOEXEC);
    if (fd < 0) {
        error = path + ": " + std::strerror(errno);
        return false;
    }
    char buf[65536];
    for (;;) {
        const ssize_t n = read(fd, buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n < 0) {
            error = path + ": " + std::strerror(errno);
            close(fd);
            return false;
        }
        if (n == 0) break;
        text.append(buf, (size_t)n);
    }
    close(fd);
    exists = true;
    return true;
}

bool backupSettings(const std::string &path, const std::string &text, unsigned mode, long now,
                    std::string &backup, std::string &error) {
    // Named for the time, never over an earlier one.
    char stamp[32];
    const time_t t = (time_t)now;
    struct tm tm;
    localtime_r(&t, &tm);
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tm);
    backup = path + ".mutible-backup-" + stamp;
    for (int n = 2; access(backup.c_str(), F_OK) == 0; n++)
        backup = path + ".mutible-backup-" + stamp + "-" + std::to_string(n);
    if (writeSettingsFile(backup, text, mode, error)) return true;
    backup.clear();
    return false;
}

InstallResult install(const std::string &path, const std::string &command, long now) {
    InstallResult out;
    std::string text, error;
    bool exists = false;
    if (!readSettingsFile(path, text, exists, error)) {
        out.error = error;
        return out;
    }
    MergeResult r = merge(text, command);
    if (!r.ok) {
        out.refused = true;
        out.error = path + " was left alone: " + r.error;
        return out;
    }
    out.added = r.added;
    if (!r.changed) {
        out.ok = true;
        return out;
    }
    mode_t mode = 0600;
    if (exists) {
        struct stat st;
        if (stat(path.c_str(), &st) == 0) mode = st.st_mode & 07777;
        if (!backupSettings(path, text, mode, now, out.backup, error)) {
            out.error = "could not back up " + path + ", so it was left alone: " + error;
            return out;
        }
    } else {
        const size_t slash = path.rfind('/');
        if (slash != std::string::npos && slash > 0) mkdir(path.substr(0, slash).c_str(), 0700);
    }
    if (!writeSettingsFile(path, r.text, mode, error)) {
        out.error = error;
        return out;
    }
    out.ok = true;
    out.changed = true;
    return out;
}

// ------------------------------------------------------- seeing Claude Code
namespace {

std::string baseName(const std::string &word) {
    const size_t slash = word.rfind('/');
    return slash == std::string::npos ? word : word.substr(slash + 1);
}

bool isAssignment(const std::string &w) {
    const size_t eq = w.find('=');
    if (eq == std::string::npos || eq == 0) return false;
    for (size_t i = 0; i < eq; i++) {
        const char c = w[i];
        const bool ok = c == '_' || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
                        (i > 0 && c >= '0' && c <= '9');
        if (!ok) return false;
    }
    return true;
}

// The line's words, quotes taken off; stops at the first ; & | or newline,
// since only the line's first command is looked at.
std::vector<std::string> firstCommandWords(const std::string &line) {
    std::vector<std::string> words;
    std::string w;
    bool in = false;
    char quote = 0;
    for (size_t i = 0; i < line.size(); i++) {
        const char c = line[i];
        if (quote) {
            if (c == quote) quote = 0;
            else w += c;
            continue;
        }
        if (c == '\'' || c == '"') { quote = c; in = true; continue; }
        if (c == '\\' && i + 1 < line.size()) { w += line[++i]; in = true; continue; }
        if (c == ';' || c == '&' || c == '|' || c == '\n' || c == '(' || c == ')') break;
        if (c == ' ' || c == '\t') {
            if (in) words.push_back(w);
            w.clear();
            in = false;
            continue;
        }
        w += c;
        in = true;
    }
    if (in) words.push_back(w);
    return words;
}

}  // namespace

bool startsClaude(const std::string &line) {
    const std::vector<std::string> words = firstCommandWords(line);
    size_t i = 0;
    while (i < words.size()) {
        const std::string &w = words[i];
        if (isAssignment(w)) { i++; continue; }
        if (w == "exec" || w == "command" || w == "builtin" || w == "noglob" || w == "nohup" ||
            w == "time" || w == "env" || w == "caffeinate") {
            i++;
            // Their own options (env -i, exec -a name, caffeinate -i).
            while (i < words.size() && !words[i].empty() && words[i][0] == '-') {
                if ((w == "exec" && words[i] == "-a") || (w == "env" && words[i] == "-u")) i++;
                i++;
            }
            continue;
        }
        return baseName(w) == "claude";
    }
    return false;
}

bool isClaudeProgramPath(const std::string &path) {
    if (baseName(path) == "claude") return true;
    return path.find("/claude/versions/") != std::string::npos;
}

bool shouldOffer(bool muted, bool installed, bool offeredThisLaunch, bool barShown) {
    return !muted && !installed && !offeredThisLaunch && !barShown;
}

}  // namespace ClaudeHooks
