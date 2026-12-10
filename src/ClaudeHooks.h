// ClaudeHooks.h — pure C++. Claude Code's hooks, as `mutible notify` and
// `mutible hooks` use them (spec feature 7): what a hook hands its command
// on stdin, what each event means for the terminal the session runs in, the
// hook configuration mutible offers, and merging it into a Claude Code
// settings file without touching anything else in it.
//
// A hook's command gets one JSON object on stdin: hook_event_name,
// session_id, transcript_path, cwd, and for a Notification its message;
// PreToolUse, PermissionRequest and PostToolUse name the tool (tool_name,
// tool_input), and Stop gives the reply that ended the turn
// (last_assistant_message, Claude Code 2.1; older ones only the transcript).
// The terminal it came from is named by the environment mutible gives
// every terminal: MUTIBLE_TERMINAL_ID and MUTIBLE_PID (Terminal.mm).
//
// The format is Claude Code's and may change, so it is read defensively:
// unknown fields are ignored, and anything unreadable is "nothing to do",
// never an error a hook would report.
#pragma once
#include "Json.h"
#include <string>
#include <vector>

namespace ClaudeHooks {

// What a hook event does to its terminal's mark.
enum class Action { None, Waiting, Done, Clear };

// By the event's name alone: Notification and PermissionRequest -> Waiting
// (a permission prompt, or idle at the prompt), Stop -> Done,
// UserPromptSubmit and PostToolUse -> Clear, else None (PreToolUse depends
// on its tool, Stop on its reply: decide() says).
Action actionFor(const std::string &eventName);
// "waiting", "done", "clear" (the protocol's and --state's words), "" for None.
const char *actionName(Action a);
Action actionNamed(const std::string &word);   // None for anything else

struct HookInput {
    std::string event, sessionId, transcriptPath, cwd, message;
    std::string tool;            // tool_name (PreToolUse, PermissionRequest, PostToolUse)
    std::string question;        // AskUserQuestion's first question (tool_input)
    std::string notificationType;   // a Notification's notification_type
    std::string lastReply;       // Stop's last_assistant_message
    bool hasLastReply = false;   // the field was there (Claude Code 2.1)
};

// The JSON a hook reads on stdin. False when it is not a JSON object.
bool parseHookInput(const std::string &text, HookInput &out);

// The tools that stop to ask the user, as PreToolUse's matcher names them:
// AskUserQuestion (a question with choices) and ExitPlanMode (a plan to
// approve). Claude Code's own Notification for them comes only after a
// minute idle, so mutible's PreToolUse hook marks the terminal at once.
extern const char *const kAskingTools;   // "AskUserQuestion|ExitPlanMode"
bool isAskingTool(const std::string &tool);

struct Decision {
    Action action = Action::None;
    std::string message;   // a waiting terminal's tooltip; "" for the default
};

// What a hook means for its terminal, with what the session said:
//   Notification            Waiting, Claude Code's message
//   PermissionRequest       Waiting, "Claude needs your permission to use <tool>"
//   PreToolUse, an asking tool   Waiting, the question (or "Claude has a plan
//                           for you to approve"); any other tool None
//   Stop                    Waiting with the question when `reply` (the turn's
//                           last reply) ends with one (questionAtEnd), else Done
//   UserPromptSubmit, PostToolUse   Clear
Decision decide(const HookInput &in, const std::string &reply);

// The question a reply ends with, as a tooltip shows it (at most about 200
// characters, its end kept), or "" when it does not end with one. The reply
// is Markdown: its last paragraph, past a list of choices after a question
// ("Which one?" then "1. ...", "2. ..."), with emphasis, quotes and
// brackets around the end taken off, must end with "?" (or a full-width
// one). A reply that ends in a code block does not.
std::string questionAtEnd(const std::string &reply);

// The text of the reply that ended the turn, from the end of a transcript
// (JSON lines, the first maybe cut): the last assistant entry's text blocks,
// unless the last assistant entry is a tool call, or the user's prompt or a
// tool result comes after it ("" then). For a Claude Code older than
// last_assistant_message.
std::string lastReplyInTranscript(const std::string &jsonlTail);

// The last `maxBytes` of a file ("" when it cannot be read).
std::string readTail(const std::string &path, size_t maxBytes);

// The `notify` request's arguments for a hook's stdin and the two variables
// (as found in the environment, null when unset). False, with nothing to
// send, when the variables are missing or malformed, the input is not a
// hook's, or its event means nothing here: the command then exits 0 and
// prints nothing, so a hook can never break Claude Code. A Stop's reply is
// its last_assistant_message, else read from the end of its transcript;
// "tool" is sent for PreToolUse, PermissionRequest and PostToolUse, so a
// waiting mark is cleared only by its own tool's PostToolUse (AttentionBoard).
bool notifyArgsFromHook(const std::string &stdinText, const char *terminalIdVar,
                        const char *pidVar, Json &args, int &pid);

// A positive decimal number of at most 9 digits, else 0.
int parsePositive(const char *text);

// ------------------------------------------------------- the configuration
// The command each hook runs.
extern const char *const kCommand;   // "mutible notify --from-hook"
// The events it is installed for, in order: Notification, Stop,
// UserPromptSubmit and PostToolUse since 2026-11-06, PreToolUse (for the
// asking tools only, by its matcher) and PermissionRequest since
// 2026-12-10. A settings file with only the first four is not installed():
// the offer, the menu item and `hooks --install` add the two, with the
// user's yes, as they add any missing event.
const std::vector<std::string> &events();
// {"hooks": {"Notification": [{"hooks": [{"type": "command", "command": ...}]}], ...},
// PreToolUse's entry with "matcher": kAskingTools.
Json configuration();
// The same with another spelling of the command (commandFor's), for only
// these events (every event when empty): what an install adds, to show.
Json configuration(const std::string &command, const std::vector<std::string> &onlyEvents);

// The command to install: kCommand when `mutible` is on the PATH Claude
// Code's hooks see (`launcher` empty), else the launcher's full path,
// quoted for the shell, then " notify --from-hook" (an app copied by hand,
// with no `mutible` on the PATH).
std::string commandFor(const std::string &launcher);

struct MergeResult {
    bool ok = false;
    std::string error;                   // when not ok: why the file was left alone
    bool changed = false;                // something was added
    std::vector<std::string> added;      // the events given the hook
    std::string text;                    // the whole file, when changed
};

// The settings file's text (empty for a file that is not there yet) with
// the hook added to every event that does not already run it. Every other
// key, hook and matcher stays where it was; a second run changes nothing.
// A file that is not a JSON object, or whose "hooks" (or an event's list)
// is the wrong type, is refused, so nothing of the user's is lost.
// The text is written with two-space indents, as Claude Code writes it.
MergeResult merge(const std::string &settingsText);
// The same, adding `command` (commandFor's) rather than kCommand.
MergeResult merge(const std::string &settingsText, const std::string &command);

// Are the hooks in this settings text already (every event runs our
// command)? False for a file merge would refuse.
bool installed(const std::string &settingsText);
// Some of the events run our command, not all: hooks an older mutible
// installed (the four events before 2026-12-10), which an install brings up
// to date. False for none, all, or a file merge would refuse.
bool partlyInstalled(const std::string &settingsText);

// "Notification, Stop, and PostToolUse": the events in prose, with an
// Oxford comma, for the messages that name what was added.
std::string eventList(const std::vector<std::string> &events);

// Does this hook entry (one element of an event's list) run mutible's
// command?
bool runsOurCommand(const Json &entry);

// ------------------------------------------------------- writing the file
// The file a write to `path` lands in: the end of any chain of symlinks at
// it, even a file not there yet (a dangling link, as a dotfiles checkout
// leaves before its first run), a relative link read against its own
// folder; `path` when it is no link, "" for a loop.
std::string writeTarget(const std::string &path);

// Writes `text` to the settings file at `path` so a reader sees the old
// file or the new one, never half of each: a temporary in the folder of
// the file `path` names (writeTarget: a settings.json that is a symlink
// into a dotfiles folder stays a link, and the dotfiles copy changes),
// given that file's mode (`newMode` for a new file), flushed, then renamed
// over it. A file with other hard links is written in place instead, so its
// other names see the new text too. False, with `error` saying why, when
// nothing was written.
bool writeSettingsFile(const std::string &path, const std::string &text, unsigned newMode,
                       std::string &error);

// ------------------------------------------------------- installing
// Claude Code's settings file: $CLAUDE_CONFIG_DIR/settings.json when that
// variable is set (either argument may be null), else ~/.claude/settings.json.
std::string settingsPath(const char *configDir, const char *home);

// Reads the settings file. A file that is not there is no error: true,
// `exists` false, `text` empty. False with `error` for one that cannot be
// read or is not a plain file.
bool readSettingsFile(const std::string &path, std::string &text, bool &exists,
                      std::string &error);

// A copy of the settings file's `text` beside it, as
// `<path>.mutible-backup-<YYYYmmdd-HHMMSS>` (local time of `now`, never over
// an earlier backup), with `mode`. False, `error` saying why, when it could
// not be written; `backup` is where it went.
bool backupSettings(const std::string &path, const std::string &text, unsigned mode, long now,
                    std::string &backup, std::string &error);

struct InstallResult {
    bool ok = false;                 // false: nothing was written, `error` says why
    std::string error;
    bool refused = false;            // the file is not one merge can change (left alone)
    bool changed = false;            // false with ok: the hooks were there already
    std::vector<std::string> added;  // the events given the hook
    std::string backup;              // where the old file was copied, "" for a new file
};

// `mutible hooks --install`, and the app's Install Claude Code Hooks…
// after the user said yes to what it adds: reads the file at `path`,
// merges `command` in (merge), and when that changes it, first copies the
// file as it was to `<path>.mutible-backup-<YYYYmmdd-HHMMSS>` (local time
// of `now`, never over an earlier backup), then writes the new text
// (writeSettingsFile; a new file gets mode 0600 in a folder made 0700).
InstallResult install(const std::string &path, const std::string &command, long now);

// ------------------------------------------------------- seeing Claude Code
// Does a command line typed at the shell (633;E's text) start Claude Code?
// Its program, past variable assignments and exec, command, builtin,
// noglob, nohup, time and env (with env's own assignments), is `claude` or
// a path ending in /claude.
bool startsClaude(const std::string &commandLine);
// Is this executable's path Claude Code's (proc_pidpath of the foreground
// process)? Its name is `claude`, or it sits in a `claude/versions` folder,
// where the native installer keeps each version under its number.
bool isClaudeProgramPath(const std::string &path);

// The offer (a bar over the terminals when Claude Code starts in one): shown
// unless Not Now was pressed once (`muted`, kept between launches), the
// hooks are in already, it was offered earlier this launch, or a bar is up.
bool shouldOffer(bool muted, bool installed, bool offeredThisLaunch, bool barShown);

}  // namespace ClaudeHooks
