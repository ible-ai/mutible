// AcpAsk.cpp — see AcpAsk.h.
#include "AcpAsk.h"
#include "EditPlacement.h"

#include <algorithm>
#include <cctype>
#include <cstdio>

namespace Acp {

namespace {

std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trimmed(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

// The member with one of these names, in any case (agy: "CommandLine").
const Json &memberOf(const Json &o, std::initializer_list<const char *> names) {
    static const Json none;
    for (const char *n : names) {
        const std::string want = lower(n);
        for (const auto &kv : o.items())
            if (lower(kv.first) == want) return kv.second;
    }
    return none;
}

std::string absolute(const std::string &path, const std::string &folder) {
    if (path.empty() || path[0] == '/' || folder.empty()) return path;
    return folder + (folder.back() == '/' ? "" : "/") + path;
}

std::string nameOf(const std::string &path) {
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// An object's members, a line each; a string as it is, below its name when
// it has lines of its own.
std::string argumentLines(const Json &args) {
    if (args.isNull()) return "";
    if (!args.isObject()) return plainlyShown(args.isString() ? args.asString() : args.dump());
    std::string out;
    for (const auto &kv : args.items()) {
        if (!out.empty()) out += "\n";
        const std::string value =
            plainlyShown(kv.second.isString() ? kv.second.asString() : kv.second.dump());
        out += plainlyShown(kv.first, true) + ":";
        out += (value.find('\n') == std::string::npos ? " " : "\n") + value;
    }
    return out;
}

std::string flagsOf(const Json &args) {
    std::string out;
    for (const auto &kv : args.items())
        if (kv.second.isBool() && kv.second.asBool())
            out += (out.empty() ? "" : ", ") + plainlyShown(kv.first, true) + ": true";
    return out;
}

// "mcp_<server>_<tool>" (agy) or "mcp__<server>__<tool>" (Claude Code). With
// more underscores than those the split is not known: `tool` is then the
// whole name and `server` empty.
bool mcpName(const std::string &name, std::string &server, std::string &tool) {
    const bool two = name.rfind("mcp__", 0) == 0;
    if (!two && name.rfind("mcp_", 0) != 0) return false;
    const std::string rest = name.substr(two ? 5 : 4), sep = two ? "__" : "_";
    const size_t at = rest.find(sep);
    if (at == std::string::npos || at == 0 || at + sep.size() >= rest.size()) return false;
    if (rest.find(sep, at + sep.size()) != std::string::npos) {
        server.clear();
        tool = name;
        return true;
    }
    server = rest.substr(0, at);
    tool = rest.substr(at + sep.size());
    return true;
}

void addLines(std::string &out, const char *mark, const std::string &text) {
    size_t at = 0;
    while (at < text.size()) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        out += mark + plainlyShown(text.substr(at, nl - at)) + "\n";
        at = nl + 1;
    }
}

// The changes alone, "- " and "+ " lines, each under its file's name when
// there are several files.
std::string hunkText(const Ask &ask) {
    std::string out;
    std::string shown = ask.path;
    for (const Diff &d : ask.diffs) {
        if (!out.empty()) out += "\n";
        if (d.path != shown) out += shownPath(d.path, ask.folder) + "\n";
        shown = d.path;
        if (d.hasOld) addLines(out, "- ", d.oldText);
        addLines(out, "+ ", d.newText);
    }
    if (!out.empty() && out.back() == '\n') out.pop_back();
    return out;
}

bool rejects(const std::string &kind) { return kind.rfind("reject", 0) == 0; }

}  // namespace

std::string plainlyShown(const std::string &text, bool oneLine) {
    std::string out;
    out.reserve(text.size());
    char buf[16];
    for (size_t i = 0; i < text.size();) {
        const unsigned char c = (unsigned char)text[i];
        if (c < 0x20 || c == 0x7F) {
            if (!oneLine && (c == '\n' || c == '\t')) out += (char)c;
            else if (c == '\n') out += "\\n";
            else if (c == '\t') out += "\\t";
            else if (c == '\r') out += "\\r";
            else {
                std::snprintf(buf, sizeof buf, "\\x%02X", c);
                out += buf;
            }
            ++i;
            continue;
        }
        // The characters to write out are all three bytes long: U+200B,
        // U+200E, U+200F, U+2028 to U+202E, U+2060 to U+2069, U+FEFF (and
        // the C1 controls, two).
        if (c == 0xC2 && i + 1 < text.size() && (unsigned char)text[i + 1] < 0xA0) {
            std::snprintf(buf, sizeof buf, "\\u{%X}", (unsigned)(unsigned char)text[i + 1]);
            out += buf;
            i += 2;
            continue;
        }
        if ((c == 0xE2 || c == 0xEF) && i + 2 < text.size()) {
            const unsigned cp = ((c & 0x0Fu) << 12) | (((unsigned char)text[i + 1] & 0x3Fu) << 6) |
                                ((unsigned char)text[i + 2] & 0x3Fu);
            if (cp == 0x200B || cp == 0x200E || cp == 0x200F || (cp >= 0x2028 && cp <= 0x202E) ||
                (cp >= 0x2060 && cp <= 0x2069) || cp == 0xFEFF) {
                std::snprintf(buf, sizeof buf, "\\u{%X}", cp);
                out += buf;
                i += 3;
                continue;
            }
        }
        out += (char)c;
        ++i;
    }
    return out;
}

std::string shownPath(const std::string &path, const std::string &folder) {
    std::string root = folder;
    while (root.size() > 1 && root.back() == '/') root.pop_back();
    const bool climbs = path.find("/../") != std::string::npos ||
                        (path.size() > 2 && path.compare(path.size() - 3, 3, "/..") == 0);
    if (!climbs && root.size() > 1 && path.size() > root.size() + 1 &&
        path.compare(0, root.size(), root) == 0 && path[root.size()] == '/')
        return plainlyShown(path.substr(root.size() + 1), true);
    return plainlyShown(path, true);
}

Ask makeAsk(const Permission &permission, uint64_t id, const std::string &agentName,
            const std::string &folder) {
    Ask a;
    a.id = id;
    a.agent = agentName.empty() ? "The agent" : agentName;
    a.folder = folder;
    const ToolCall &call = permission.toolCall;
    a.toolCallId = permission.toolCallId;
    a.title = !call.title.empty() ? call.title : !call.name.empty() ? call.name : "a tool call";
    a.options = permission.options;
    const Json &args = call.rawInput;
    for (const ToolContent &c : call.content)
        if (c.type == ToolContent::Type::Diff) {
            a.diffs.push_back(c.diff);
            a.diffs.back().path = absolute(c.diff.path, folder);
        }
    if (!a.diffs.empty()) {
        a.kind = Ask::Kind::Edit;
        a.path = a.diffs[0].path;
        for (const Diff &d : a.diffs)
            if (d.path != a.path) {
                a.path.clear();
                break;
            }
        a.appends = memberOf(args, {"append"}).asBool(false);
        a.flags = flagsOf(args);
        return a;
    }
    std::string server = memberOf(args, {"ServerName", "server"}).asString();
    std::string tool = memberOf(args, {"ToolName", "tool"}).asString();
    if (!server.empty() && !tool.empty()) {
        a.kind = Ask::Kind::McpTool;
        a.server = plainlyShown(server, true);
        a.tool = plainlyShown(tool, true);
        const Json &inner = memberOf(args, {"Arguments", "input"});
        a.arguments = argumentLines(inner.isNull() ? args : inner);
        return a;
    }
    if (mcpName(call.name, server, tool)) {
        a.kind = Ask::Kind::McpTool;
        a.server = plainlyShown(server, true);
        a.tool = plainlyShown(tool, true);
        a.arguments = argumentLines(args);
        return a;
    }
    a.command = call.command();
    if (!a.command.empty()) {
        a.kind = Ask::Kind::Command;
        a.commandFolder = memberOf(args, {"cwd", "workdir", "workingDirectory"}).asString();
        a.commandFolder = a.commandFolder.empty() ? folder : absolute(a.commandFolder, folder);
        a.flags = flagsOf(args);
        return a;
    }
    a.arguments = argumentLines(args);
    return a;
}

EditPlan placeEdit(const Ask &ask, const FileNow &file) {
    EditPlan p;
    p.exists = file.exists;
    if (ask.path.empty()) {
        p.why = "it changes several files";
        return p;
    }
    const std::string name = plainlyShown(nameOf(ask.path), true);
    if (!file.why.empty()) {
        p.why = file.why;
        return p;
    }
    if (ask.appends && file.exists) {
        p.why = "its arguments say it is added to the end of " + name;
        return p;
    }
    std::string now = file.text;
    bool there = file.exists;
    for (const Diff &d : ask.diffs) {
        if (!d.hasOld || (d.oldText.empty() && now.empty())) {
            // The whole content: a new file, or this one replaced.
            p.replacesAll = file.exists;
            now = d.newText;
            there = true;
            continue;
        }
        if (!there) {
            p.why = name + " does not exist";
            return p;
        }
        const EditPlacement::Placed at = EditPlacement::replace(now, d.oldText, d.newText);
        if (!at.ok) {
            p.why = at.found == 0
                        ? "the text it replaces is not in " + name
                        : "the text it replaces is in " + name + " " + std::to_string(at.found) +
                              " times";
            p.replacesAll = false;
            return p;
        }
        now = at.after;
    }
    p.placed = true;
    p.before = file.text;
    p.after = std::move(now);
    return p;
}

const AskButton *AskText::primary(bool allows) const {
    for (const AskButton &b : buttons)
        if (b.primary && b.allows == allows) return &b;
    return nullptr;
}

std::vector<std::string> editedFiles(const Ask &ask) {
    std::vector<std::string> out;
    for (const Diff &d : ask.diffs)
        if (std::find(out.begin(), out.end(), d.path) == out.end()) out.push_back(d.path);
    return out;
}

AskText askText(const Ask &ask, const EditPlan *plan, const std::vector<std::string> &unsaved) {
    AskText t;
    const std::string who = ask.agent + " wants to ";
    switch (ask.kind) {
    case Ask::Kind::Edit: {
        if (ask.path.empty()) {
            t.headline = who + "edit " + std::to_string(editedFiles(ask).size()) + " files.";
        } else {
            const std::string file = shownPath(ask.path, ask.folder);
            const bool whole = !ask.diffs[0].hasOld;
            t.headline = who +
                         (plan && plan->replacesAll        ? "replace everything in "
                          : plan && plan->placed && !plan->exists ? "create "
                          : whole                          ? "write "
                                                           : "edit ") +
                         file + ".";
        }
        if (plan && !plan->placed) {
            t.detail = "Only the change itself can be shown: " + plan->why + ".";
            t.code = hunkText(ask);
        }
        if (!unsaved.empty()) {
            const bool one = unsaved.size() == 1;
            for (size_t i = 0; i < unsaved.size(); ++i)
                t.warning += (i ? i + 1 == unsaved.size() ? " and " : ", " : "") +
                             plainlyShown(nameOf(unsaved[i]), true);
            t.warning += std::string(one ? " has" : " have") + " unsaved changes. " + ask.agent +
                         " edits the file" + (one ? "" : "s") +
                         " on disk, so they must be saved first.";
        }
        break;
    }
    case Ask::Kind::Command:
        t.headline = who + "run a command.";
        t.detail = "In " + plainlyShown(ask.commandFolder, true);
        t.code = plainlyShown(ask.command);
        break;
    case Ask::Kind::McpTool:
        t.headline = who + "use " +
                     (ask.server.empty() ? "the MCP tool " + ask.tool
                                         : ask.tool + " from the MCP server " + ask.server) +
                     ".";
        t.detail = ask.arguments.empty() ? "With no arguments." : "With these arguments:";
        t.code = ask.arguments;
        break;
    case Ask::Kind::Other:
        t.headline = ask.agent + " asks permission: " + plainlyShown(ask.title, true);
        t.code = ask.arguments;
        break;
    }
    if (!ask.flags.empty()) t.detail += (t.detail.empty() ? "" : "\n") + ask.flags;

    // The agent's options: allow once, the other allows, deny once, the
    // other denials. Its own words name all but a lone "once" of each.
    size_t allowOnce = 0, rejectOnce = 0;
    for (const Choice &o : ask.options) {
        allowOnce += o.description == "allow_once";
        rejectOnce += o.description == "reject_once";
    }
    for (int pass = 0; pass < 4; ++pass)
        for (const Choice &o : ask.options) {
            const std::string &kind = o.description;
            const bool deny = rejects(kind), once = kind == "allow_once" || kind == "reject_once";
            if (pass != (deny ? 2 : 0) + (once ? 0 : 1)) continue;
            AskButton b;
            b.optionId = o.id;
            b.allows = !deny;
            const std::string own = plainlyShown(o.name.empty() ? o.id : o.name, true);
            if (once && (deny ? rejectOnce : allowOnce) == 1) b.title = deny ? "Deny" : "Allow";
            else if (!o.name.empty()) b.title = own;
            else b.title = kind == "allow_always"    ? "Always Allow"
                           : kind == "reject_always" ? "Always Deny"
                                                     : own;
            if (once && !t.primary(b.allows)) b.primary = true;
            if (b.allows && !unsaved.empty()) b.title = "Save and " + b.title;
            t.buttons.push_back(std::move(b));
        }
    return t;
}

std::string moreWaiting(size_t others) {
    if (others == 0) return "";
    return others == 1 ? "1 more request waits."
                       : std::to_string(others) + " more requests wait.";
}

std::string denialPrompt(const std::string &reason) {
    const std::string r = trimmed(reason);
    return r.empty() ? "" : "Denied: " + r;
}

}  // namespace Acp
