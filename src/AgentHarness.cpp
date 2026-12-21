// AgentHarness.cpp — see AgentHarness.h.
#include "AgentHarness.h"

#include "Json.h"
#include <cctype>
#include <vector>

namespace AgentHarness {

namespace {

std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trim(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) a++;
    while (b > a && std::isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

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

const Info kClaude = {Kind::ClaudeCode, "Claude Code", "claude", "claude.com/claude-code",
                      /*ideLink*/ true, /*hooks*/ true, /*transcripts*/ true,
                      /*planUsage*/ true, /*inlineReadOnly*/ true};
// Its hooks drive the waiting dots (AntigravityHooks.h), without its own
// permission prompt, which agy has no event for; its sessions are listed
// from its conversation_summaries.db and read from its brain folder
// (AntigravitySessions.h); its plan usage is `agy usage --json`
// (AntigravityUsage.h); the bar's run is held to reading by deny rules
// (inlineSettings).
const Info kAntigravity = {Kind::Antigravity, "Antigravity", "agy", "antigravity.google",
                           /*ideLink*/ false, /*hooks*/ true, /*transcripts*/ true,
                           /*planUsage*/ true, /*inlineReadOnly*/ true};

const char *const kDenyRules[] = {"write_file(*)", "command(*)", "mcp(*)"};

// One shell word: in single quotes, each ' as '\''.
std::string quoted(const std::string &s) {
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
}

}  // namespace

bool parseChoice(const std::string &word, Choice &out) {
    const std::string w = lower(trim(word));
    if (w == "auto") out = Choice::Auto;
    else if (w == "claude" || w == "claude-code") out = Choice::ClaudeCode;
    else if (w == "antigravity" || w == "agy") out = Choice::Antigravity;
    else return false;
    return true;
}

const char *choiceName(Choice c) {
    switch (c) {
    case Choice::ClaudeCode: return "claude";
    case Choice::Antigravity: return "antigravity";
    case Choice::Auto: break;
    }
    return "auto";
}

std::string programOf(const std::string &commandLine) {
    return baseName(programPathOf(commandLine));
}

std::string programPathOf(const std::string &commandLine) {
    const std::vector<std::string> words = firstCommandWords(commandLine);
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
        return w;
    }
    return "";
}

Kind kindOfCommand(const std::string &commandLine) {
    return programOf(commandLine) == kAntigravity.program ? Kind::Antigravity : Kind::ClaudeCode;
}

Kind resolve(Choice choice, const std::string &commandLine) {
    switch (choice) {
    case Choice::ClaudeCode: return Kind::ClaudeCode;
    case Choice::Antigravity: return Kind::Antigravity;
    case Choice::Auto: break;
    }
    return kindOfCommand(commandLine);
}

const char *defaultProgram(Choice choice) {
    return choice == Choice::Antigravity ? kAntigravity.program : kClaude.program;
}

const Info &info(Kind kind) { return kind == Kind::Antigravity ? kAntigravity : kClaude; }

std::string programPath(Kind kind, const std::string &commandLine) {
    const std::string path = programPathOf(commandLine);
    return path.empty() ? std::string(info(kind).program) : path;
}

std::string programName(Kind kind, const std::string &commandLine) {
    return baseName(programPath(kind, commandLine));
}

// ------------------------------------------------------------ the inline agent
std::string inlineSettings(const std::string &agySettings) {
    // agy reads a settings.json saved with a UTF-8 byte order mark.
    const std::string bom = "\xEF\xBB\xBF";
    const std::string text =
        agySettings.compare(0, bom.size(), bom) == 0 ? agySettings.substr(bom.size()) : agySettings;
    Json user;
    if (!Json::parse(text, user) || !user.isObject()) user = Json::object();
    const Json &theirs = user["permissions"];
    Json deny = Json::array(), ask = Json::array();
    std::vector<std::string> seen;
    auto add = [&](Json &list, const std::string &rule) {
        if (rule.empty()) return;
        for (const std::string &s : seen)
            if (s == rule) return;
        seen.push_back(rule);
        list.push(Json(rule));
    };
    for (const char *rule : kDenyRules) add(deny, rule);
    for (size_t i = 0; i < theirs["deny"].size(); i++) add(deny, theirs["deny"][i].asString());
    for (size_t i = 0; i < theirs["ask"].size(); i++) add(ask, theirs["ask"][i].asString());
    Json permissions = Json::object();
    permissions.set("deny", deny);
    if (ask.size()) permissions.set("ask", ask);
    Json out = Json::object();
    out.set("permissions", permissions);
    return out.dump();
}

namespace {

std::string agyFlags(const std::string &settings) {
    // -p takes the prompt as its value; the run's stdin is read into it.
    return "--output-format stream-json --sandbox --settings " + quoted(settings) +
           " -p \"$(cat)\"";
}

}  // namespace

std::string inlineFlags(Kind kind) {
    if (kind == Kind::Antigravity) return agyFlags(inlineSettings(""));
    return kClaudePrintFlags;
}

std::string inlineShellLine(Kind kind, const std::string &command, const std::string &agySettings) {
    const std::string flags =
        kind == Kind::Antigravity ? agyFlags(inlineSettings(agySettings)) : kClaudePrintFlags;
    return "exec " + trim(command) + " " + flags;
}

std::string inlinePrompt(Kind kind, const std::string &prompt) {
    if (kind == Kind::ClaudeCode) return prompt;
    std::string p = prompt;
    if (!p.empty() && p.back() != '\n') p += "\n";
    return p + "\nNobody can answer a question or approve a step while you work, and mutible "
               "applies your answer itself, so change nothing: create, edit and delete no "
               "file, and run no command that changes anything. Read what you need, then "
               "reply only as asked above.\n";
}

std::string inlineNote(Kind kind) {
    if (info(kind).inlineReadOnly) return "";
    return std::string(info(kind).name) +
           " has no read-only mode: it is asked not to change files, but nothing stops it.";
}

// ------------------------------------------------------- an agent in a terminal
std::string withFirstPrompt(Kind kind, const std::string &command, const std::string &promptWord) {
    return trim(command) + (kind == Kind::Antigravity ? " -i " : " ") + promptWord;
}

std::string continueCommand(Kind, const std::string &command) {
    return trim(command) + " --continue";
}

namespace {

bool namedBy(Kind kind, const std::string &name, const std::vector<std::string> &names) {
    if (name.empty()) return false;
    if (name == info(kind).program) return true;
    for (const std::string &n : names)
        if (!n.empty() && name == baseName(n)) return true;
    return false;
}

}  // namespace

bool startsAgent(Kind kind, const std::string &commandLine, const std::vector<std::string> &names) {
    return namedBy(kind, programOf(commandLine), names);
}

bool isAgentProgramPath(Kind kind, const std::string &path, const std::vector<std::string> &names) {
    if (namedBy(kind, baseName(path), names)) return true;
    // Claude Code's native installer keeps each version under its number,
    // and the process is named for it.
    return kind == Kind::ClaudeCode && path.find("/claude/versions/") != std::string::npos;
}

namespace {

std::string withoutTrailingSlash(std::string s) {
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    return s;
}

}  // namespace

std::string antigravityHome(const std::string &setting, const std::string &home) {
    const std::string v = trim(setting);
    const std::string h = withoutTrailingSlash(home);
    if (v.empty() || lower(v) == "auto") return h + "/.gemini";
    if (v == "~") return h;
    if (v.size() > 1 && v[0] == '~' && v[1] == '/') return withoutTrailingSlash(h + v.substr(1));
    return withoutTrailingSlash(v);
}

std::string transcriptRoot(Kind kind, const std::string &home, const std::string &agyHome) {
    if (kind == Kind::Antigravity)
        return (agyHome.empty() ? antigravityHome("", home) : withoutTrailingSlash(agyHome)) +
               "/antigravity-cli/brain";
    return withoutTrailingSlash(home) + "/.claude/projects";
}

std::vector<std::string> acpArguments(Kind kind) {
    if (kind == Kind::Antigravity) return {"acp"};
    return {};
}

std::vector<std::string> acpSandboxArguments(Kind kind) {
    if (kind == Kind::Antigravity) return {"--sandbox"};
    return {};
}

}  // namespace AgentHarness
