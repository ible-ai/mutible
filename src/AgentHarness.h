// AgentHarness.h — pure C++, no I/O. Which agent CLI mutible hands work to,
// and everything that differs between them: the line that starts one in a
// terminal with a first prompt, the inline agent's run (flags, how the
// prompt reaches it, the stream it prints, read by InlineAgent::Stream), the
// text of an @-mention, how a terminal is seen to run one, and what else of
// mutible works with it (capabilities a later change fills in).
//
// Two harnesses:
//
// - Claude Code (`claude`), what mutible was written for: every feature.
// - Google's Antigravity CLI (`agy` by default, written against 1.1.22
//   and checked again against 1.6.1's --help, its embedded docs and real
//   runs):
//   tasks, Request a Change, the inline agent, @-mentions, the waiting dots
//   (its hooks, AntigravityHooks.h), the Agents panel's sessions and
//   Evidence pages (AntigravitySessions.h), and the plan usage (`agy usage
//   --json`, AntigravityUsage.h). No IDE link, so View > Claude Code IDE
//   Link hides itself while it is the harness.
//
// The setting agent.harness (auto, claude or antigravity) picks one; auto
// goes by the program agent.command (develop.command for Request a Change)
// names, so `agent.command = agy` is enough. With agent.harness set and no
// command, the command is the harness's own program.
//
// The program is never assumed to be called `agy` or `claude`: an
// Antigravity-compatible tool under another name (a full path, a wrapper
// with arguments, a build named otherwise) works with `agent.harness =
// antigravity` and that name in agent.command. Everything that runs the
// tool runs the configured command line, or programPath() of it for a
// subcommand; everything that recognises it in a terminal takes the
// configured program's name as well as the default (startsAgent,
// isAgentProgramPath, Settings::agentProgramNames). info(kind).program is
// only the default, used when no command is set. auto recognises only the
// default names, so another name needs agent.harness.
#pragma once

#include <string>
#include <vector>

namespace AgentHarness {

enum class Kind { ClaudeCode, Antigravity };
// The setting: auto (by the command's program) or one of them.
enum class Choice { Auto, ClaudeCode, Antigravity };

// "auto", "claude" (or "claude-code"), "antigravity" (or "agy"), any case.
// False for anything else.
bool parseChoice(const std::string &word, Choice &out);
const char *choiceName(Choice c);   // "auto", "claude", "antigravity"

// The program a command line runs: its first word past variable
// assignments and exec, command, builtin, noglob, nohup, time, env and
// caffeinate (with their own options), as a base name ("agy" for
// "FOO=1 /opt/bin/agy --model x"). "" for none.
std::string programOf(const std::string &commandLine);
// The same word as written, its path kept ("/opt/bin/agy", "~/bin/agy").
std::string programPathOf(const std::string &commandLine);

// The harness a command line starts: Antigravity for `agy` (the default
// name only: another name is Antigravity's by agent.harness), else Claude
// Code (the default for anything it does not know, as before).
Kind kindOfCommand(const std::string &commandLine);
// The harness in use: the choice, or for auto the command's.
Kind resolve(Choice choice, const std::string &commandLine);
// The program run when no command is set: "agy" for Antigravity, else
// "claude".
const char *defaultProgram(Choice choice);

// ---- the program: the one source for running and recognising the tool
// The program a harness runs, from the configured command line (pass
// Settings::agentCommand(), or developCommand() for Request a Change, with
// the matching agentKind() or developKind()): the line's program word as
// written, its path kept and its arguments, variables and wrappers such as
// env or exec dropped ("/opt/corp/bin/jetski" for "FOO=1
// /opt/corp/bin/jetski --model x", "~/bin/agy" for "~/bin/agy -c"), or
// info(kind).program ("agy", "claude") when the line names none. Use it to
// run one of the tool's own subcommands (`<program> usage --json`,
// `<program> acp`), which take none of the session's flags; a session
// itself runs the whole command line (inlineShellLine, withFirstPrompt).
// Settings::agentProgramPath() is this for agent.command. Not quoted, and a
// leading ~/ is left for the caller (a shell) to expand.
std::string programPath(Kind kind, const std::string &commandLine);
// Its base name ("jetski"): what a process or a typed line is recognised
// by.
std::string programName(Kind kind, const std::string &commandLine);

struct Info {
    Kind kind;
    const char *name;          // "Claude Code", "Antigravity": what the UI calls it
    const char *program;       // "claude", "agy"
    const char *installHint;   // where to get it: "claude.com/claude-code"
    // What of mutible works with it. Antigravity has hooks and transcripts;
    // the rest are false until the change that brings each; the UI hides
    // what is false.
    bool ideLink;       // /ide (View > Claude Code IDE Link, at_mentioned)
    bool hooks;         // the waiting dots (mutible notify --from-hook, or
                        // --from-agy-hook: AntigravityHooks.h)
    bool transcripts;   // the Agents panel's sessions, Evidence pages
    bool planUsage;     // the Agents panel's plan usage (Claude Code's
                        // forecast, or agy's `usage --json`)
    // Whether the inline agent's run is held to reading: Claude Code's is
    // (--tools Read,Grep,Glob); agy's by deny rules for the one run
    // (--settings, agy 1.6), with its write tools still offered, so it is
    // also asked not to try (inlinePrompt).
    bool inlineReadOnly;
};
const Info &info(Kind kind);

// ---- the inline agent (Cmd+I)
// The shell line that runs it, for `/bin/zsh -l -c`, the prompt written to
// its stdin: "exec <command> <flags>". Claude Code reads the prompt from
// stdin itself (-p, the read-only tools, stream-json with partial
// messages); agy takes it as -p's value, so the line reads stdin into it
// ("-p \"$(cat)\""), with --output-format stream-json, --sandbox (its
// terminal restrictions; nothing where it has no sandbox) and --settings
// holding inlineSettings(agySettings) as one quoted word. `agySettings` is
// the text of agy's own settings.json ("" when there is none, or for
// Claude Code).
std::string inlineShellLine(Kind kind, const std::string &command,
                            const std::string &agySettings = "");
// The flags alone, with no rules of the user's (Claude Code's are
// InlineAgent::kPrintFlags).
std::string inlineFlags(Kind kind);
constexpr const char *kClaudePrintFlags =
    "-p --tools Read,Grep,Glob --no-session-persistence --output-format stream-json --verbose "
    "--include-partial-messages";
// agy's settings for the bar's one run, never saved (`--settings`, a JSON
// object of settings.json keys): permissions that deny every file write,
// every command and every MCP tool, so the run can only read. Checked
// against agy 1.6.1 (2026-12-20): an edit_file under --mode accept-edits
// and a sandboxed `echo >> a.py` were both refused ("Matches
// user-configured deny rule"), a read went through, and without them the
// sandboxed command changed the file. Whether agy adds these lists to the
// user's or puts them in their place is not documented, so the user's own
// deny and ask rules from `agySettings` (settings.json's "permissions") are
// copied in after mutible's: neither way loses one. Compact JSON.
std::string inlineSettings(const std::string &agySettings);
// The prompt as the harness is given it: Claude Code's as it is; agy's,
// whose refused write tools it still sees, with a paragraph asking it to
// change no file and run no command, so it answers instead of trying.
std::string inlinePrompt(Kind kind, const std::string &prompt);
// What the bar says while such a run works; "" when it is held to reading
// (both harnesses now).
std::string inlineNote(Kind kind);

// ---- an agent in a terminal (New Agent Task, Request a Change, Cmd+Return)
// The words after the command that start it interactively with a first
// prompt: `<prompt>` for Claude Code, `-i <prompt>` for agy, whose bare
// arguments are refused. `prompt` is already a shell word (quoted, or
// "$(cat <file>)").
std::string withFirstPrompt(Kind kind, const std::string &command, const std::string &promptWord);
// The last conversation in the folder, after a restart: `<command>
// --continue` for both.
std::string continueCommand(Kind kind, const std::string &command);

// ---- seeing it in a terminal
// `names` are the configured programs' base names
// (Settings::agentProgramNames(kind)), recognised beside info(kind).program.
// Does a typed command line (633;E's text) start it?
bool startsAgent(Kind kind, const std::string &commandLine,
                 const std::vector<std::string> &names = {});
// Is this executable (proc_pidpath of the foreground process) it? A wrapper
// script that runs a binary of another name is seen only by its typed line.
bool isAgentProgramPath(Kind kind, const std::string &path,
                        const std::vector<std::string> &names = {});

// ---- @-mentions: IdeLink::mentionText(kind, ...), beside Claude Code's.

// ---- where it keeps things (for the changes that read them)
// Antigravity's data folder (agy's --gemini_dir, ~/.gemini), from the
// setting agent.antigravity-home as written: "" or "auto" for
// <home>/.gemini, a leading ~ expanded with `home`, trailing slashes
// dropped. Its antigravity-cli folder (AntigravitySessions::cliDir) and
// config/hooks.json (AntigravityHooks::hooksPath) are derived from it.
// Settings::antigravityHome(home) is this for the setting.
std::string antigravityHome(const std::string &setting, const std::string &home);
// The folder its transcripts are under: <home>/.claude/projects, or
// <antigravity home>/antigravity-cli/brain (`antigravityHome`, "" for
// <home>/.gemini). Read only.
std::string transcriptRoot(Kind kind, const std::string &home,
                           const std::string &antigravityHome = "");

// ---- its Agent Client Protocol server (AcpClient.h)
// The words after the program that start an ACP server on stdio: {"acp"}
// for Antigravity (`agy acp`, checked against 1.6.1), none for Claude Code,
// which has no ACP server of its own. Acp::launchLine puts them after the
// program agent.command names.
std::vector<std::string> acpArguments(Kind kind);
// The words that put that server's sessions in the agent's sandbox, added
// after acpArguments when agent.conversation-sandbox is on: {"--sandbox"}
// for Antigravity (agy's terminal restrictions; `agy acp --sandbox`, as the
// recordings were made), none for Claude Code.
std::vector<std::string> acpSandboxArguments(Kind kind);

}  // namespace AgentHarness
