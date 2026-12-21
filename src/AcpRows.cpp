// AcpRows.cpp — see AcpRows.h.
#include "AcpRows.h"

#include "AcpAsk.h"
#include "AcpClient.h"
#include "AgentEvidence.h"
#include "AgentView.h"
#include "MermaidDiagram.h"

#include <algorithm>
#include <cctype>

namespace Acp {

namespace {

constexpr size_t kEndLines = 20;          // of an output's start, and of its end
constexpr size_t kWholeBytes = 1 << 20;   // of an output shown whole
constexpr size_t kThoughtBytes = 200;     // of a thought's line (the view cuts it to its width)
constexpr size_t kSubjectBytes = 160;     // of a command on its row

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

bool controls(const std::string &s) {
    for (char c : s)
        if ((unsigned char)c < 0x20 || c == 0x7F) return true;
    return false;
}

bool digits(const std::string &s) {
    if (s.empty() || s.size() > 9) return false;
    for (char c : s)
        if (c < '0' || c > '9') return false;
    return true;
}

// The digits at `at`, moved past; 0 for none or too many.
int number(const std::string &s, size_t &at) {
    size_t end = at;
    while (end < s.size() && s[end] >= '0' && s[end] <= '9') ++end;
    const std::string n = s.substr(at, end - at);
    at = end;
    return digits(n) ? std::stoi(n) : 0;
}

// "L5", "L5-L6", "L5-6", "L5C2-L6C3": true when it names lines.
bool linesOf(const std::string &fragment, LinkTarget &t) {
    size_t at = 0;
    auto one = [&]() -> int {
        if (at < fragment.size() && (fragment[at] == 'L' || fragment[at] == 'l')) ++at;
        const int n = number(fragment, at);
        if (n > 0 && at < fragment.size() && (fragment[at] == 'C' || fragment[at] == 'c')) {
            ++at;
            number(fragment, at);
        }
        return n;
    };
    if (fragment.empty() || (fragment[0] != 'L' && fragment[0] != 'l')) return false;
    const int first = one();
    if (first <= 0) return false;
    int last = first;
    if (at < fragment.size() && fragment[at] == '-') {
        ++at;
        last = std::max(first, one());
    }
    t.line = first;
    t.endLine = last;
    return true;
}

// "a.py:12" and "a.py:12:3": the numbers taken off a path.
void lineSuffix(std::string &path, LinkTarget &t) {
    std::vector<int> numbers;
    std::string rest = path;
    while (numbers.size() < 2) {
        const size_t colon = rest.rfind(':');
        if (colon == std::string::npos || colon == 0 || !digits(rest.substr(colon + 1))) break;
        numbers.push_back(std::stoi(rest.substr(colon + 1)));
        rest.resize(colon);
    }
    if (numbers.empty() || numbers.back() <= 0) return;
    path = rest;
    t.line = t.endLine = numbers.back();
}

std::string decoded(const std::string &s) {
    std::string out;
    auto hex = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10
               : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
    };
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '%' && i + 2 < s.size() && hex(s[i + 1]) >= 0 && hex(s[i + 2]) >= 0) {
            out += (char)(hex(s[i + 1]) * 16 + hex(s[i + 2]));
            i += 2;
        } else {
            out += s[i];
        }
    }
    return out;
}

// The scheme an address starts with, lowercased; "" for none. "a.py:12" is
// a path and its line.
std::string schemeOf(const std::string &s) {
    const size_t colon = s.find(':');
    if (colon == std::string::npos || colon == 0 || s.find_first_of("/?#") < colon) return "";
    if (!std::isalpha((unsigned char)s[0])) return "";
    for (size_t i = 0; i < colon; ++i)
        if (!std::isalnum((unsigned char)s[i]) && s[i] != '+' && s[i] != '-' && s[i] != '.')
            return "";
    std::string rest = s.substr(colon + 1);
    const size_t more = rest.find(':');
    if (s.find('.') < colon && digits(rest.substr(0, more)) &&
        (more == std::string::npos || digits(rest.substr(more + 1))))
        return "";
    return lower(s.substr(0, colon));
}

std::string baseOf(const std::string &path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

const Json &argument(const Json &o, std::initializer_list<const char *> names) {
    static const Json none;
    for (const char *n : names) {
        const std::string want = lower(n);
        for (const auto &kv : o.items())
            if (lower(kv.first) == want) return kv.second;
    }
    return none;
}

std::string clipped(const std::string &s, size_t max) { return AgentView::clipLine(s, max); }

std::string firstLine(const std::string &s) {
    const std::string t = trimmed(s);
    const size_t nl = t.find('\n');
    return nl == std::string::npos ? t : t.substr(0, nl) + " …";
}

// The call read as a permission request's is: what kind it is, its command
// or arguments, its changes with whole paths.
Ask callOf(const ToolCall &tool, const std::string &folder) {
    Permission p;
    p.toolCall = tool;
    p.toolCallId = tool.id;
    return makeAsk(p, 0, "", folder);
}

// The file a call reads or edits: its arguments' path, else the one place
// the agent named.
std::string fileOf(const ToolCall &tool, const std::string &folder) {
    std::string path = argument(tool.rawInput, {"Path", "file_path", "filePath", "AbsolutePath",
                                                "TargetFile"}).asString();
    if (path.empty() && tool.locations.size() == 1) path = tool.locations[0].path;
    if (path.empty() || path[0] == '/' || folder.empty()) return path;
    return folder + (folder.back() == '/' ? "" : "/") + path;
}

// A read's first and last line, 0 for not given.
void readLines(const ToolCall &tool, int &first, int &last) {
    first = (int)argument(tool.rawInput, {"StartLine", "start_line", "line", "offset"}).asInt();
    last = (int)argument(tool.rawInput, {"EndLine", "end_line"}).asInt();
    if (first <= 0 && last <= 0 && tool.locations.size() == 1 && tool.locations[0].line > 0)
        first = (int)std::min<int64_t>(tool.locations[0].line, 1 << 30);
    if (first < 0) first = 0;
    if (last < first) last = 0;
    if (first == 0 && last > 0) first = 1;
}

std::string linesText(int first, int last) {
    if (first <= 0) return "";
    if (last == first) return "line " + std::to_string(first);
    if (last <= 0) return "from line " + std::to_string(first);
    return "lines " + std::to_string(first) + "-" + std::to_string(last);
}

bool exitCode(const ToolCall &tool, int64_t &code) {
    const Json &c = argument(tool.rawOutput, {"exit_code", "exitCode"});
    if (!c.isNumber()) return false;
    code = c.asInt();
    return true;
}

// What a call printed, or why it failed: its content's text, else its raw
// output when that is text.
std::string outputOf(const ToolCall &tool) {
    std::string s = tool.text();
    if (s.empty()) {
        if (tool.rawOutput.isString()) s = tool.rawOutput.asString();
        else s = argument(tool.rawOutput, {"output", "error", "message"}).asString();
    }
    // agy puts its own two lines over a command's output; the exit code is
    // on the row.
    int64_t code = 0;
    if (exitCode(tool, code)) {
        const std::string head =
            "Command exited with code " + std::to_string(code) + ".\n\nCommand output:\n";
        if (s.compare(0, head.size(), head) == 0) s = s.substr(head.size());
    }
    return s;
}

// Text a terminal would have shown, as lines to read: no escape sequences,
// "\r\n" as a newline, a line redrawn after "\r" as it last was.
std::string asLines(const std::string &text) {
    const std::string s = AgentEvidence::stripAnsi(text);
    if (s.find('\r') == std::string::npos) return s;
    std::string out;
    size_t start = 0;                 // of the line being written, in `out`
    for (size_t i = 0; i < s.size(); ++i) {
        if (s[i] == '\r') {
            size_t j = i;
            while (j < s.size() && s[j] == '\r') ++j;
            if (j < s.size() && s[j] != '\n') out.resize(start);
            i = j - 1;
            continue;
        }
        out += s[i];
        if (s[i] == '\n') start = out.size();
    }
    return out;
}

// Adds a text as blocks of `style`: whole, or its first and last lines with
// how many are left out between them.
void addText(std::vector<ToolBlock> &out, ToolBlock::Style style, const std::string &raw,
             bool whole) {
    std::string text = asLines(raw);
    while (!text.empty() && text.back() == '\n') text.pop_back();
    auto add = [&](ToolBlock::Style s, const std::string &t) {
        ToolBlock b;
        b.style = s;
        b.text = t;
        out.push_back(std::move(b));
    };
    std::vector<size_t> starts{0};
    for (size_t i = 0; i < text.size(); ++i)
        if (text[i] == '\n') starts.push_back(i + 1);
    const size_t n = starts.size();
    auto line = [&](size_t i) {
        const size_t end = i + 1 < n ? starts[i + 1] - 1 : text.size();
        return text.substr(starts[i], end - starts[i]);
    };
    // Shown at its ends, a line too long is cut as well.
    bool cut = n > 2 * kEndLines + 1;
    for (size_t i = 0; i < n && !cut; ++i) cut = line(i).size() > 2000;
    if (!cut) {
        add(style, plainlyShown(text));
        return;
    }
    if (whole) {
        const bool over = text.size() > kWholeBytes;
        std::string all = over ? text.substr(0, kWholeBytes) : text;
        while (over && !all.empty() && ((unsigned char)all.back() & 0xC0) == 0x80) all.pop_back();
        if (over && !all.empty() && (unsigned char)all.back() >= 0xC0) all.pop_back();
        add(style, plainlyShown(all));
        if (over) add(ToolBlock::Style::Note, "(cut at 1 MB)");
        add(ToolBlock::Style::Less, "Show less");
        return;
    }
    std::string head, tail;
    const bool ends = n > 2 * kEndLines + 1;
    const size_t headEnd = ends ? kEndLines : n;
    for (size_t i = 0; i < headEnd; ++i)
        head += (i ? "\n" : "") + plainlyShown(clipped(line(i), 2000));
    add(style, head);
    add(ToolBlock::Style::More,
        ends ? AgentView::moreLinesText((long long)(n - 2 * kEndLines)) : "Long lines are cut");
    if (!ends) return;
    for (size_t i = n - kEndLines; i < n; ++i)
        tail += (i > n - kEndLines ? "\n" : "") + plainlyShown(clipped(line(i), 2000));
    add(style, tail);
}

std::string grouped(int64_t n) {
    std::string s = std::to_string(n);
    for (size_t at = s.size(); at > 3 && s[at - 4] != '-'; at -= 3) s.insert(at - 3, ",");
    return s;
}

}  // namespace

// ------------------------------------------------------------------ links
LinkTarget readLink(const std::string &written, const std::string &folder) {
    LinkTarget t;
    const std::string href = trimmed(written);
    if (href.empty() || href[0] == '#' || controls(href)) return t;
    const std::string scheme = schemeOf(href);
    if (scheme == "http" || scheme == "https") {
        const size_t host = scheme.size() + 3;
        if (href.compare(scheme.size(), 3, "://") != 0 || href.size() <= host ||
            href[host] == '/' || href.find_first_of(" \\\"<>") != std::string::npos)
            return t;
        t.kind = LinkTarget::Kind::Web;
        t.url = href;
        return t;
    }
    std::string path = href, fragment;
    const size_t hash = path.find('#');
    if (hash != std::string::npos) {
        fragment = path.substr(hash + 1);
        path.resize(hash);
    }
    if (scheme == "file") {
        // On this computer only: another host's name would mount a share.
        if (lower(path.substr(0, 7)) != "file://") return t;
        path = path.substr(7);
        if (lower(path.substr(0, 10)) == "localhost/") path = path.substr(9);
        if (path.empty() || path[0] != '/') return t;
    } else if (!scheme.empty()) {
        return t;
    }
    path = decoded(path);
    if (path.empty() || controls(path) || path.compare(0, 2, "//") == 0) return t;
    if (!linesOf(fragment, t) && scheme.empty()) lineSuffix(path, t);
    if (path[0] != '/' && path.compare(0, 2, "~/") != 0) {
        if (folder.empty()) return t;
        path = folder + (folder.back() == '/' ? "" : "/") + path;
    }
    t.kind = LinkTarget::Kind::File;
    t.path = path;
    return t;
}

std::string linkTip(const LinkTarget &t, const std::string &folder) {
    if (t.kind == LinkTarget::Kind::Web) return plainlyShown(t.url, true);
    if (t.kind != LinkTarget::Kind::File) return "";
    const std::string lines = linesText(t.line, t.endLine);
    return shownPath(t.path, folder) + (lines.empty() ? "" : ", " + lines);
}

// --------------------------------------------------------------- messages
std::vector<MdRun> messageRuns(const std::string &markdown, const std::string &folder) {
    std::vector<MdRun> runs = MarkdownParser::parse(markdown);
    for (MdRun &r : runs) {
        if (r.image || r.media) {
            if (!r.link) r.url = r.src;
            r.link = true;
            if (r.text.empty()) {
                const std::string name = baseOf(r.src.substr(0, 1000));
                r.text = r.src.compare(0, 5, "data:") == 0 || name.empty() ? "picture" : name;
            }
            r.image = false;
            r.media = 0;
            r.src.clear();
            r.poster.clear();
            r.width = r.height = MdLength();
        }
        if (r.link && readLink(r.url, folder).kind == LinkTarget::Kind::None) {
            r.link = false;
            r.url.clear();
        }
        // Drawn by a program the diagram's text would be handed to.
        if (MermaidDiagram::isMermaidRun(r)) r.lang.clear();
        // Nothing here folds or ticks: a <details> shows open.
        r.detailsLine = -1;
    }
    return runs;
}

std::string thoughtLine(const std::string &text, bool live) {
    if (live) return "Thinking…";
    std::string words;
    for (const MdRun &r : MarkdownParser::parse(clipped(trimmed(text), 4 * kThoughtBytes))) {
        for (char c : r.text) {
            if (c == '\n' || c == '\t') c = ' ';
            if (c == ' ' && (words.empty() || words.back() == ' ')) continue;
            words += c;
        }
        if (words.size() > kThoughtBytes) break;
    }
    words = trimmed(plainlyShown(clipped(words, kThoughtBytes), true));
    return words.empty() ? "Thought" : "Thought: " + words;
}

// ------------------------------------------------------------- tool calls
std::string toolKindWord(ToolKind kind) {
    switch (kind) {
    case ToolKind::Read: return "Read";
    case ToolKind::Edit: return "Edit";
    case ToolKind::Delete: return "Delete";
    case ToolKind::Move: return "Move";
    case ToolKind::Search: return "Search";
    case ToolKind::Execute: return "Run";
    case ToolKind::Think: return "Think";
    case ToolKind::Fetch: return "Fetch";
    case ToolKind::SwitchMode: return "Mode";
    case ToolKind::Other: break;
    }
    return "Tool";
}

ToolState toolStateOf(const ToolCall &tool, bool waiting, bool live) {
    switch (tool.status) {
    case ToolStatus::Completed: return ToolState::Done;
    case ToolStatus::Failed: return ToolState::Failed;
    case ToolStatus::Pending:
    case ToolStatus::InProgress: break;
    }
    if (waiting) return ToolState::Waiting;
    if (!live) return ToolState::Stopped;
    return tool.status == ToolStatus::InProgress ? ToolState::Running : ToolState::Pending;
}

ToolRow toolRow(const ToolCall &tool, const std::string &folder, ToolState state) {
    ToolRow r;
    r.state = state;
    const Ask call = callOf(tool, folder);
    const std::string file = fileOf(tool, folder);
    r.verb = toolKindWord(tool.kind);
    r.subject = plainlyShown(call.title, true);
    if (call.kind == Ask::Kind::Edit) {
        r.verb = "Edit";
        for (const Diff &d : call.diffs) {
            ToolChange c;
            c.path = d.path;
            c.shown = shownPath(d.path, folder);
            c.added = d.added;
            c.removed = d.removed;
            c.created = !d.hasOld;
            r.changes.push_back(std::move(c));
        }
        if (r.changes.size() == 1) {
            r.subject = r.changes[0].shown;
            if (r.changes[0].created) r.verb = "Write";
        } else {
            r.subject = std::to_string(r.changes.size()) + " changes in " +
                        (call.path.empty() ? std::to_string(editedFiles(call).size()) + " files"
                                           : shownPath(call.path, folder));
        }
        r.opensChange = state == ToolState::Done && r.changes.size() == 1;
        if (state == ToolState::Failed || state == ToolState::Stopped) r.changes.clear();
    } else if (call.kind == Ask::Kind::McpTool) {
        r.verb = "Use";
        r.mcp = true;
        r.subject = call.server.empty() ? call.tool : call.tool + " (" + call.server + ")";
    } else if (call.kind == Ask::Kind::Command) {
        r.verb = "Run";
        r.command = true;
        r.subject = plainlyShown(clipped(firstLine(call.command), kSubjectBytes), true);
    } else if (!file.empty() && (tool.kind == ToolKind::Read || tool.kind == ToolKind::Edit ||
                                 tool.kind == ToolKind::Delete)) {
        r.subject = shownPath(file, folder);
        if (tool.kind == ToolKind::Read) {
            int first = 0, last = 0;
            readLines(tool, first, last);
            r.lines = linesText(first, last);
        }
    }
    int64_t code = 0;
    switch (state) {
    case ToolState::Waiting: r.word = "waiting for you"; break;
    case ToolState::Pending: r.word = "pending"; break;
    case ToolState::Running: r.word = "running"; break;
    case ToolState::Stopped: r.word = "stopped"; break;
    case ToolState::Failed:
        r.word = "failed";
        r.problem = true;
        break;
    case ToolState::Done:
        r.word = "done";
        // A command that ran and failed is done to the agent, not to a reader.
        if (exitCode(tool, code) && code != 0) {
            r.word = "exit " + std::to_string(code);
            r.problem = true;
        }
        break;
    }
    return r;
}

const Diff *changeOf(const ToolCall &tool, size_t index) {
    for (const ToolContent &c : tool.content)
        if (c.type == ToolContent::Type::Diff && index-- == 0) return &c.diff;
    return nullptr;
}

std::string ToolRow::spoken() const {
    std::string s = verb + " " + subject;
    if (!lines.empty()) s += ", " + lines;
    if (changes.size() == 1)
        s += ", " + std::to_string(changes[0].added) + " added, " +
             std::to_string(changes[0].removed) + " removed";
    return s + ", " + word;
}

std::vector<ToolBlock> toolDetail(const ToolCall &tool, const std::string &folder,
                                  ToolState state, bool whole) {
    std::vector<ToolBlock> out;
    using Style = ToolBlock::Style;
    auto add = [&](Style style, const std::string &text) -> ToolBlock & {
        ToolBlock b;
        b.style = style;
        b.text = text;
        out.push_back(std::move(b));
        return out.back();
    };
    const Ask call = callOf(tool, folder);
    const bool finished = state == ToolState::Done || state == ToolState::Failed;
    if (call.kind == Ask::Kind::Command) {
        add(Style::Command, plainlyShown(call.command));
        if (call.commandFolder != folder)
            add(Style::Note, "In " + plainlyShown(call.commandFolder, true));
    } else if (call.kind == Ask::Kind::McpTool) {
        if (call.arguments.empty()) add(Style::Note, "(no arguments)");
        else add(Style::Arguments, call.arguments);
    } else if (call.kind == Ask::Kind::Edit && state == ToolState::Done) {
        const ToolRow row = toolRow(tool, folder, state);
        for (size_t i = 0; i < row.changes.size(); ++i)
            add(Style::Edited, row.changes[i].shown).index = i;
        return out;
    } else {
        std::string file = fileOf(tool, folder);
        if (file.empty() && call.diffs.size() == 1) file = call.diffs[0].path;
        if (!file.empty()) {
            int first = 0, last = 0;
            if (tool.kind == ToolKind::Read) readLines(tool, first, last);
            const std::string lines = linesText(first, last);
            ToolBlock &b = add(Style::File, shownPath(file, folder) + (lines.empty() ? "" : ", " + lines));
            b.path = file;
            b.line = first;
            b.endLine = last;
        } else if (!call.arguments.empty()) {
            add(Style::Arguments, call.arguments);
        }
        if (call.kind == Ask::Kind::Edit && !finished) addText(out, Style::Change, changeLines(call), whole);
    }
    const std::string said = outputOf(tool);
    if (!trimmed(said).empty())
        addText(out, state == ToolState::Failed ? Style::Error : Style::Output, said, whole);
    else if (state == ToolState::Failed)
        add(Style::Error, "It failed, and the agent did not say why.");
    else if (state == ToolState::Done)
        add(Style::Note, "(no output)");
    else if (call.kind != Ask::Kind::Edit)
        add(Style::Note, state == ToolState::Stopped ? "(stopped before it finished)"
                                                     : "(no result yet)");
    return out;
}

// --------------------------------------------------- the plan, the context
PlanSummary planSummary(const std::vector<PlanEntry> &plan, bool running) {
    PlanSummary s;
    int next = -1;
    for (size_t i = 0; i < plan.size(); ++i) {
        if (plan[i].status == "completed") {
            ++s.done;
            continue;
        }
        if (next < 0) next = (int)i;
        if (s.current < 0 && plan[i].status == "in_progress") s.current = (int)i;
    }
    if (s.current < 0) s.current = next;
    s.shown = !plan.empty() && (running || s.done < plan.size());
    s.heading = "Plan: " + std::to_string(s.done) + " of " + std::to_string(plan.size()) + " done";
    return s;
}

ContextMeter contextMeter(int64_t used, int64_t size, const Tokens &t) {
    ContextMeter m;
    if (used < 0 || size <= 0) return m;
    m.shown = true;
    m.fraction = std::min(1.0, (double)used / (double)size);
    const int percent = (int)(m.fraction * 100 + 0.5);
    m.text = used > 0 && percent == 0 ? "<1%" : std::to_string(percent) + "%";
    m.tip = "Context: " + grouped(used) + " of " + grouped(size) + " tokens (" + m.text + ")";
    std::string turn;
    auto add = [&](int64_t n, const char *what) {
        if (n > 0) turn += (turn.empty() ? "" : ", ") + grouped(n) + " " + what;
    };
    add(t.input, "in");
    add(t.output, "out");
    add(t.cachedRead, "read from the cache");
    add(t.cachedWrite, "written to the cache");
    add(t.thought, "thinking");
    if (!turn.empty()) m.tip += "\nLast turn: " + turn;
    if (t.total > 0) m.tip += "\nLast turn in all: " + grouped(t.total);
    return m;
}

}  // namespace Acp
