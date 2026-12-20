// AntigravityHooks.h — pure C++. The waiting dots for Antigravity's CLI
// (`agy`), as ClaudeHooks.h is for Claude Code: what agy's hooks hand their
// command on stdin, what each event means for the terminal the session runs
// in, the hook mutible offers, and merging it into agy's hooks file (and
// taking it out again) without touching anything else in it.
//
// agy's hooks (antigravity.google/docs/hooks, "Antigravity CLI"): a JSON
// file, ~/.gemini/config/hooks.json for every workspace (or a workspace's
// .agents/hooks.json, which mutible leaves alone), mapping hook names to
// their events. Each named hook has an optional "enabled" and event keys:
// PreToolUse and PostToolUse take a list of {"matcher": <regex on the tool
// name>, "hooks": [handler]}, SessionStart, PreInvocation, PostInvocation
// and Stop a list of handlers directly; a handler is {"type": "command",
// "command": ..., "timeout": seconds}. The command gets one JSON object on
// stdin, its fields in camelCase: hookEventName, conversationId,
// rootConversationId (a subagent's top-level conversation), transcriptPath,
// cwd, and for the tool events toolCall {id, name, args}, for Stop
// terminationReason; it prints JSON on stdout, where `{}` changes nothing.
// A failed or silent hook is logged and ignored.
//
// What agy can tell: a turn has ended (Stop: done), the model is called
// again (PreInvocation: working, so the mark goes), and it asks a question
// (PreToolUse of ask_question: waiting, the question as the tooltip, until
// that tool's PostToolUse). What it cannot: no event fires while it waits
// for permission to run a tool, so that wait shows no dot; and Stop does
// not carry the reply, so a turn that ends by asking in prose is "done",
// not "waiting".
//
// The terminal is named as for Claude Code: MUTIBLE_TERMINAL_ID and
// MUTIBLE_PID (Terminal.mm). Anything unreadable is "nothing to do".
#pragma once
#include "ClaudeHooks.h"   // Action, Decision, MergeResult, InstallResult
#include "Json.h"
#include <string>
#include <vector>

namespace AntigravityHooks {

using ClaudeHooks::Action;
using ClaudeHooks::Decision;

struct HookInput {
    std::string event;            // hookEventName
    std::string conversationId, rootConversationId, transcriptPath, cwd;
    std::string tool;             // toolCall.name (PreToolUse, PostToolUse)
    std::string question;         // ask_question's first question (toolCall.args)
    std::string terminationReason;   // Stop's
};

// The JSON a hook reads on stdin. False when it is not a JSON object.
bool parseHookInput(const std::string &text, HookInput &out);

// agy's tool that stops to ask the user (multiple-choice questions), as
// PreToolUse's and PostToolUse's matcher names it.
extern const char *const kAskingTool;   // "ask_question"

// A subagent's event (its rootConversationId is another conversation's):
// its loop ending or calling the model says nothing about the user's turn.
bool isSubagent(const HookInput &in);

// What a hook means for its terminal:
//   PreToolUse of ask_question   Waiting, the question (or "Antigravity has
//                                a question for you"); any other tool None
//   PostToolUse                  Clear (the board keeps a question's mark
//                                against any tool but the one that asked)
//   PreInvocation                Clear: working again (a subagent's None)
//   Stop                         Done; Clear when the user cancelled the
//                                turn; a subagent's None
//   SessionStart, PostInvocation, anything else   None
Decision decide(const HookInput &in);

// The `notify` request's arguments for a hook's stdin and the two variables,
// as ClaudeHooks::notifyArgsFromHook: false, with nothing to send, when the
// variables are missing, the input is not a hook's or it means nothing here.
// "event" is agy's event name, "tool" sent for the tool events, the
// conversation as "session_id".
bool notifyArgsFromHook(const std::string &stdinText, const char *terminalIdVar,
                        const char *pidVar, Json &args, int &pid);

// What the command prints on stdout whatever happens: an empty object,
// which agy reads as "carry on as you would" for every event.
extern const char *const kHookReply;   // "{}\n"

// ------------------------------------------------------- the configuration
// The command each hook runs.
extern const char *const kCommand;   // "mutible notify --from-agy-hook"
// The name of mutible's hook in the file: the one key it adds, and the one
// removeHook() takes away.
extern const char *const kHookName;   // "mutible-waiting-dots"
// The events it is installed for, in order: PreInvocation, PreToolUse and
// PostToolUse (both for ask_question only, by the matcher), Stop.
const std::vector<std::string> &events();
// {"mutible-waiting-dots": {"PreInvocation": [handler], "PreToolUse":
// [{"matcher": "ask_question", "hooks": [handler]}], ...}}, each handler
// {"type": "command", "command": <command>, "timeout": 10}.
Json configuration(const std::string &command);
// The command to install: kCommand, or the launcher's quoted path then
// " notify --from-agy-hook" (ClaudeHooks::commandFor's rule).
std::string commandFor(const std::string &launcher);
// Does this command run `mutible notify --from-agy-hook` (any spelling of
// the launcher, the name before the rename too)?
bool isOurCommand(const std::string &command);

// The hooks file's text (empty for a file that is not there) with mutible's
// hook in: kHookName set to configuration(command)'s, in its place when it
// was there (a hook from an older mutible, or another spelling of the
// command), else at the end. Every other hook stays as it was; a second run
// changes nothing. A file that is not a JSON object, or whose kHookName is
// not an object, is refused. `added` lists the events given the hook.
// Written with two-space indents.
ClaudeHooks::MergeResult merge(const std::string &text, const std::string &command);
// Installed: kHookName is there and runs our command for every event, or
// the user turned it off there ("enabled": false), which is theirs to do.
bool installed(const std::string &text);

struct RemoveResult {
    bool ok = false;
    std::string error;       // when not ok: why the file was left alone
    bool changed = false;    // mutible's hook was there and is gone
    bool empty = false;      // nothing else is left in the file
    std::string text;        // the whole file, when changed
};
// The text without kHookName; every other hook as it was.
RemoveResult removeHook(const std::string &text);

// ------------------------------------------------------- the file
// agy's hooks file for every workspace: <home>/.gemini/config/hooks.json.
std::string hooksPath(const std::string &home);

// Install: reads `path`, merges (merge), and when that changes it backs the
// file up first (`<path>.mutible-backup-<stamp>`, ClaudeHooks::backupSettings)
// and writes it (ClaudeHooks::writeSettingsFile: a symlink stays a link); a
// new file gets mode 0600, its missing folders 0700.
ClaudeHooks::InstallResult install(const std::string &path, const std::string &command, long now);

struct UninstallResult {
    bool ok = false;           // false: nothing was written, `error` says why
    std::string error;
    bool changed = false;      // false with ok: mutible's hook was not there
    bool removedFile = false;  // the file held only mutible's hook, so it went
    std::string backup;        // where the file as it was was copied
};
// Undo: backs the file up, then writes it without mutible's hook, or
// removes it when nothing else is left in it (a symlink is kept, its file
// written as an empty object).
UninstallResult uninstall(const std::string &path, long now);

}  // namespace AntigravityHooks
