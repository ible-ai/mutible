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
// - Google's Antigravity CLI (`agy`, checked against 1.1.22's --help and
//   antigravity.google/docs/cli): tasks, Request a Change, the inline agent,
//   @-mentions, the waiting dots (its hooks, AntigravityHooks.h), and the
//   Agents panel's sessions and Evidence pages (AntigravitySessions.h). No
//   IDE link or plan usage yet, so those parts of mutible hide themselves
//   while it is the harness.
//
// The setting agent.harness (auto, claude or antigravity) picks one; auto
// goes by the program agent.command (develop.command for Request a Change)
// names, so `agent.command = agy` is enough. With agent.harness set and no
// command, the command is the harness's own program.
#pragma once

#include <string>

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

// The harness a command line starts: Antigravity for `agy`, else Claude
// Code (the default for anything it does not know, as before).
Kind kindOfCommand(const std::string &commandLine);
// The harness in use: the choice, or for auto the command's.
Kind resolve(Choice choice, const std::string &commandLine);
// The program run when no command is set: "agy" for Antigravity, else
// "claude".
const char *defaultProgram(Choice choice);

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
    bool planUsage;     // the plan usage forecast
    // Whether the inline agent's run is held to reading: Claude Code's is
    // (--tools Read,Grep,Glob); Antigravity has no switch for one run, so
    // it is only asked not to change anything (inlinePrompt).
    bool inlineReadOnly;
};
const Info &info(Kind kind);

// ---- the inline agent (Cmd+I)
// The shell line that runs it, for `/bin/zsh -l -c`, the prompt written to
// its stdin: "exec <command> <flags>". Claude Code reads the prompt from
// stdin itself (-p, the read-only tools, stream-json with partial
// messages); agy takes it as -p's value, so the line reads stdin into it
// ("-p \"$(cat)\""), with --output-format stream-json and --sandbox (its
// terminal restrictions; nothing where it has no sandbox).
std::string inlineShellLine(Kind kind, const std::string &command);
// The flags alone (Claude Code's are InlineAgent::kPrintFlags).
const char *inlineFlags(Kind kind);
constexpr const char *kClaudePrintFlags =
    "-p --tools Read,Grep,Glob --no-session-persistence --output-format stream-json --verbose "
    "--include-partial-messages";
// The prompt as the harness is given it: Claude Code's as it is; for a
// harness that cannot be held to reading, with a paragraph asking it to
// change no file and run no command.
std::string inlinePrompt(Kind kind, const std::string &prompt);
// What the bar says while such a run works; "" when it is held to reading.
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
// Does a typed command line (633;E's text) start it?
bool startsAgent(Kind kind, const std::string &commandLine);
// Is this executable (proc_pidpath of the foreground process) it?
bool isAgentProgramPath(Kind kind, const std::string &path);

// ---- @-mentions: IdeLink::mentionText(kind, ...), beside Claude Code's.

// ---- where it keeps things (for the changes that read them)
// The folder its transcripts are under, from the home folder:
// <home>/.claude/projects, <home>/.gemini/antigravity-cli/brain. Read only.
std::string transcriptRoot(Kind kind, const std::string &home);

}  // namespace AgentHarness
