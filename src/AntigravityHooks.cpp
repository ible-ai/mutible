// AntigravityHooks.cpp — see AntigravityHooks.h.
#include "AntigravityHooks.h"

#include "ControlProtocol.h"
#include "Rename.h"
#include <cerrno>
#include <cstring>
#include <sys/stat.h>
#include <unistd.h>

namespace AntigravityHooks {

const char *const kAskingTool = "ask_question";

const std::vector<std::string> &askingTools() {
    static const std::vector<std::string> t = {"ask_question", "ask_permission",
                                               "ask_custom_permission"};
    return t;
}

bool isAskingTool(const std::string &tool) {
    for (const std::string &t : askingTools())
        if (t == tool) return true;
    return false;
}

std::string mutibleTranscript(const std::string &path) {
    static const std::string full = "/.system_generated/logs/transcript_full.jsonl";
    if (path.size() < full.size() || path.compare(path.size() - full.size(), full.size(), full) != 0)
        return path;
    return path.substr(0, path.size() - full.size()) + "/.system_generated/logs/transcript.jsonl";
}

const char *const kHookReply = "{}\n";
const char *const kCommand = "mutible notify --from-antigravity-hook";
const char *const kHookName = "mutible-waiting-dots";

bool parseHookInput(const std::string &text, HookInput &out) {
    out = HookInput();
    Json j;
    if (!Json::parse(text, j) || !j.isObject()) return false;
    out.event = j["hookEventName"].asString();
    out.conversationId = j["conversationId"].asString();
    out.rootConversationId = j["rootConversationId"].asString();
    out.transcriptPath = j["transcriptPath"].asString();
    out.cwd = j["cwd"].asString();
    const Json &call = j["toolCall"];
    out.tool = call["name"].asString();
    if (out.tool == kAskingTool) {
        // ask_question's arguments: questions [{question, options,
        // is_multi_select}].
        const Json &qs = call["args"]["questions"];
        if (qs.isArray() && qs.size() > 0) out.question = qs[0]["question"].asString();
        if (out.question.empty()) out.question = call["args"]["question"].asString();
    }
    out.terminationReason = j["terminationReason"].asString();
    return true;
}

bool isSubagent(const HookInput &in) {
    return !in.rootConversationId.empty() && !in.conversationId.empty() &&
           in.rootConversationId != in.conversationId;
}

Decision decide(const HookInput &in) {
    Decision d;
    const std::string &e = in.event;
    if (e == "PreToolUse") {
        if (in.tool == kAskingTool) {
            d.action = Action::Waiting;
            d.message = in.question.empty() ? std::string("Antigravity has a question for you")
                                            : in.question;
        } else if (isAskingTool(in.tool)) {
            d.action = Action::Waiting;
            d.message = "Antigravity asks for permission";
        }
    } else if (e == "PostToolUse") {
        d.action = Action::Clear;
    } else if (e == "PreInvocation") {
        if (!isSubagent(in)) d.action = Action::Clear;
    } else if (e == "Stop") {
        if (!isSubagent(in))
            d.action = in.terminationReason == "USER_CANCELED" ? Action::Clear : Action::Done;
    }
    return d;
}

bool notifyArgsFromHook(const std::string &stdinText, const char *terminalVar,
                        const char *pidVar, Json &args, int &pid) {
    args = Json::object();
    pid = ClaudeHooks::parsePositive(pidVar);
    const int terminal = ClaudeHooks::parsePositive(terminalVar);
    if (!pid || !terminal) return false;
    HookInput in;
    if (!parseHookInput(stdinText, in)) return false;
    const Decision d = decide(in);
    if (d.action == Action::None) return false;
    args.set("terminal", terminal);
    args.set("state", ClaudeHooks::actionName(d.action));
    args.set("event", in.event);
    if (!d.message.empty()) args.set("message", ControlChannel::cleanNoteText(d.message));
    if (!in.tool.empty() && (in.event == "PreToolUse" || in.event == "PostToolUse"))
        args.set("tool", in.tool);
    if (!in.conversationId.empty()) args.set("session_id", in.conversationId);
    if (!in.transcriptPath.empty()) args.set("transcript_path", mutibleTranscript(in.transcriptPath));
    if (!in.cwd.empty()) args.set("cwd", in.cwd);
    return true;
}

// ------------------------------------------------------- the configuration
const std::vector<std::string> &events() {
    static const std::vector<std::string> e = {"PreInvocation", "PreToolUse", "PostToolUse",
                                               "Stop"};
    return e;
}

namespace {

Json handler(const std::string &command) {
    Json h = Json::object();
    h.set("type", "command");
    h.set("command", command);
    // notify gives up on mutible after 5 s; agy's default is 30.
    h.set("timeout", 10);
    return h;
}

bool isToolEvent(const std::string &event) {
    return event == "PreToolUse" || event == "PostToolUse";
}

Json eventList(const std::string &command, const std::string &event) {
    Json list = Json::array();
    if (isToolEvent(event)) {
        // Every other tool call runs no hook: only the tools that wait for
        // the user need one. A group each, so the matcher is a plain name
        // whatever agy's regex makes of "|".
        for (const std::string &tool : askingTools()) {
            Json hooks = Json::array();
            hooks.push(handler(command));
            Json group = Json::object();
            group.set("matcher", tool);
            group.set("hooks", hooks);
            list.push(group);
        }
    } else {
        list.push(handler(command));
    }
    return list;
}

// Does this event's list (either shape) run our command?
bool listRunsOurs(const Json &list) {
    for (size_t i = 0; i < list.size(); i++) {
        const Json &item = list[i];
        if (isOurCommand(item["command"].asString())) return true;
        const Json &inner = item["hooks"];
        for (size_t k = 0; k < inner.size(); k++)
            if (isOurCommand(inner[k]["command"].asString())) return true;
    }
    return false;
}

// Does this event's list run our command where it should: for a tool
// event, a group for each asking tool (a hook from before agy 1.6 had
// ask_question's alone, and is brought up to date); else anywhere.
bool listCoversOurs(const Json &list, const std::string &event) {
    if (!isToolEvent(event)) return listRunsOurs(list);
    for (const std::string &tool : askingTools()) {
        bool found = false;
        for (size_t i = 0; i < list.size() && !found; i++) {
            const Json &group = list[i];
            if (group["matcher"].asString() != tool) continue;
            const Json &inner = group["hooks"];
            for (size_t k = 0; k < inner.size() && !found; k++)
                found = isOurCommand(inner[k]["command"].asString());
        }
        if (!found) return false;
    }
    return true;
}

bool blank(const std::string &text) {
    for (char c : text)
        if (c != ' ' && c != '\t' && c != '\n' && c != '\r') return false;
    return true;
}

// The file's object: empty for a blank file; false, with `error`, for one
// that is not a JSON object.
bool parseRoot(const std::string &text, Json &root, std::string &error) {
    root = Json::object();
    if (blank(text)) return true;
    std::string err;
    if (!Json::parse(text, root, &err)) {
        error = "it is not valid JSON (" + err + ")";
        return false;
    }
    if (!root.isObject()) {
        error = "it is not a JSON object";
        return false;
    }
    return true;
}

}  // namespace

Json configuration(const std::string &command) {
    Json ours = Json::object();
    for (const std::string &ev : events()) ours.set(ev, eventList(command, ev));
    Json root = Json::object();
    root.set(kHookName, ours);
    return root;
}

std::string commandFor(const std::string &launcher) {
    if (launcher.empty()) return kCommand;
    // ClaudeHooks' quoting, with this command's flag.
    std::string c = ClaudeHooks::commandFor(launcher);
    const std::string claudeTail = " notify --from-hook";
    if (c.size() >= claudeTail.size()) c.erase(c.size() - claudeTail.size());
    return c + " notify --from-antigravity-hook";
}

bool isOurCommand(const std::string &c) {
    for (const char *name : {"mutible", Rename::kOldName})
        for (const char *flag : {" notify --from-antigravity-hook", " notify --from-agy-hook"})
            if (c.find(name) != std::string::npos && c.find(flag) != std::string::npos) return true;
    return false;
}

ClaudeHooks::MergeResult merge(const std::string &text, const std::string &command) {
    ClaudeHooks::MergeResult r;
    Json root;
    if (!parseRoot(text, root, r.error)) return r;
    const bool had = root.has(kHookName);
    const Json &old = root[kHookName];
    if (had && !old.isObject()) {
        r.error = std::string("its \"") + kHookName + "\" is not an object";
        return r;
    }
    r.ok = true;
    // Turned off by the user: theirs to turn on again.
    if (had && old["enabled"].isBool() && !old["enabled"].asBool()) return r;
    for (const std::string &ev : events())
        if (!had || !old[ev].isArray() || !listCoversOurs(old[ev], ev)) r.added.push_back(ev);
    r.changed = !r.added.empty();
    if (!r.changed) return r;
    const Json ours = configuration(command)[kHookName];
    Json out = Json::object();
    for (const auto &kv : root.items()) out.set(kv.first, kv.first == kHookName ? ours : kv.second);
    if (!had) out.set(kHookName, ours);
    r.text = ControlChannel::prettyJson(out) + "\n";
    return r;
}

bool installed(const std::string &text) {
    ClaudeHooks::MergeResult r = merge(text, kCommand);
    return r.ok && !r.changed;
}

RemoveResult removeHook(const std::string &text) {
    RemoveResult r;
    Json root;
    if (!parseRoot(text, root, r.error)) return r;
    r.ok = true;
    if (!root.has(kHookName)) return r;
    Json out = Json::object();
    for (const auto &kv : root.items())
        if (kv.first != kHookName) out.set(kv.first, kv.second);
    r.changed = true;
    r.empty = out.size() == 0;
    r.text = ControlChannel::prettyJson(out) + "\n";
    return r;
}

// ------------------------------------------------------- the file
std::string hooksPath(const std::string &antigravityHome) {
    std::string h = antigravityHome;
    while (h.size() > 1 && h.back() == '/') h.pop_back();
    return h + "/config/hooks.json";
}

namespace {

// Each missing folder above `path`, made 0700.
void makeParents(const std::string &path) {
    for (size_t slash = path.find('/', 1); slash != std::string::npos;
         slash = path.find('/', slash + 1))
        mkdir(path.substr(0, slash).c_str(), 0700);
}

}  // namespace

ClaudeHooks::InstallResult install(const std::string &path, const std::string &command, long now) {
    ClaudeHooks::InstallResult out;
    std::string text, error;
    bool exists = false;
    if (!ClaudeHooks::readSettingsFile(path, text, exists, error)) {
        out.error = error;
        return out;
    }
    ClaudeHooks::MergeResult r = merge(text, command);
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
        if (!ClaudeHooks::backupSettings(path, text, mode, now, out.backup, error)) {
            out.error = "could not back up " + path + ", so it was left alone: " + error;
            return out;
        }
    } else {
        makeParents(path);
    }
    if (!ClaudeHooks::writeSettingsFile(path, r.text, mode, error)) {
        out.error = error;
        return out;
    }
    out.ok = true;
    out.changed = true;
    return out;
}

UninstallResult uninstall(const std::string &path, long now) {
    UninstallResult out;
    std::string text, error;
    bool exists = false;
    if (!ClaudeHooks::readSettingsFile(path, text, exists, error)) {
        out.error = error;
        return out;
    }
    RemoveResult r = removeHook(text);
    if (!r.ok) {
        out.error = path + " was left alone: " + r.error;
        return out;
    }
    if (!r.changed) {
        out.ok = true;
        return out;
    }
    mode_t mode = 0600;
    struct stat st;
    if (stat(path.c_str(), &st) == 0) mode = st.st_mode & 07777;
    if (!ClaudeHooks::backupSettings(path, text, mode, now, out.backup, error)) {
        out.error = "could not back up " + path + ", so it was left alone: " + error;
        return out;
    }
    struct stat lst;
    const bool link = lstat(path.c_str(), &lst) == 0 && S_ISLNK(lst.st_mode);
    if (r.empty && !link) {
        // Only mutible's hook was in it: the file goes. A symlink (a
        // dotfiles checkout) keeps its file, written as an empty object.
        if (::unlink(path.c_str()) != 0) {
            out.error = path + ": " + std::strerror(errno);
            return out;
        }
        out.removedFile = true;
    } else if (!ClaudeHooks::writeSettingsFile(path, r.text, mode, error)) {
        out.error = error;
        return out;
    }
    out.ok = true;
    out.changed = true;
    return out;
}

}  // namespace AntigravityHooks
