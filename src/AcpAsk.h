// AcpAsk.h — pure C++, no I/O. An agent's permission request
// (session/request_permission) as the user is asked it: what the agent
// wants to do, everything the user needs to see before saying yes, and the
// buttons. The port draws an AskText and gives back the optionId of the
// button pressed; nothing here answers by itself.
//
//   - An edit (its content has a diff). agy sends the hunk alone, so
//     `placeEdit` puts it in the file as it is now (EditPlacement.h) for a
//     comparison of the whole file. When it has not exactly one place, or
//     cannot be known to (the file is not text, the arguments say it is
//     added to the end), the hunk itself is shown and nothing is guessed.
//     A diff with no old text is a whole new content: a new file, or a file
//     replaced. The decision is for the whole call.
//   - A command: its whole command line and the folder it runs in.
//   - An MCP tool: the server, the tool and the arguments. agy names one
//     `mcp_<server>_<tool>`, or calls `call_mcp_tool` with ServerName,
//     ToolName and Arguments; Claude Code's are `mcp__<server>__<tool>`.
//   - Anything else: its title and its arguments.
//
// The text shown is never cut here, and characters that would hide or
// reorder part of it (control characters, bidirectional overrides,
// zero-width spaces) are written out ("\u{202E}"). Boolean arguments that
// are on (AllowMultiple, a sandbox bypass) are listed, since they change
// what is being approved.
//
// Checked against agy 1.6.1's recorded requests (acp-ask:* in
// tests/acp_ask_tests.inc).
#pragma once

#include "AcpClient.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Acp {

struct Ask {
    enum class Kind { Edit, Command, McpTool, Other };
    // The pane's number for it, never used again (Pane::answer).
    uint64_t id = 0;
    Kind kind = Kind::Other;
    std::string agent;             // "Antigravity"
    std::string folder;            // the conversation's
    std::string title;             // the tool call's (or its tool's name)
    std::string toolCallId;
    // Edit: the changes, their paths absolute. `path` is the one file they
    // are all in, "" when they are in several.
    std::vector<Diff> diffs;
    std::string path;
    bool appends = false;          // its arguments say it adds to the end
    std::string command, commandFolder;   // Command
    std::string server, tool;             // McpTool
    std::string arguments;         // McpTool, Other: a line each
    std::string flags;             // Edit, Command: the arguments that are `true`
    std::vector<Choice> options;   // the agent's, in its order
};

Ask makeAsk(const Permission &permission, uint64_t id, const std::string &agentName,
            const std::string &folder);

// The file an edit is for, as the port read it. With unsaved changes in the
// editor, `text` is the editor's: they are saved before the edit is allowed.
struct FileNow {
    bool exists = false;
    bool unsaved = false;
    std::string text;
    std::string why;               // why it could not be read as text, else ""
};

struct EditPlan {
    bool placed = false;           // before and after are the whole file
    bool exists = false;
    bool replacesAll = false;      // the file is there and gets a whole new content
    std::string before, after;
    std::string why;               // not placed: the reason, a clause ("the text ... is not in a.py")
    bool operator==(const EditPlan &o) const {
        return placed == o.placed && exists == o.exists && replacesAll == o.replacesAll &&
               before == o.before && after == o.after && why == o.why;
    }
    bool operator!=(const EditPlan &o) const { return !(*this == o); }
};
EditPlan placeEdit(const Ask &ask, const FileNow &file);

struct AskButton {
    std::string optionId;          // what the agent is answered
    std::string title;             // "Allow", "Save and Allow", "Deny", or the agent's words
    bool allows = false;           // anything but a reject_* kind
    bool primary = false;          // Command+Return (Allow) or Command+Delete (Deny) presses it
};

struct AskText {
    std::string headline;          // "Antigravity wants to edit src/a.py."
    std::string detail;            // where it runs, why a change is shown alone; may be ""
    std::string warning;           // unsaved changes; else ""
    std::string code;              // the command, the arguments or the hunk; "" when none
    std::vector<AskButton> buttons;
    const AskButton *primary(bool allows) const;
};
// `plan` null: not an edit, or its file is not read yet. `unsaved`: the
// files it edits that have unsaved changes in the editor.
AskText askText(const Ask &ask, const EditPlan *plan,
                const std::vector<std::string> &unsaved = {});
// The files an edit changes, each once.
std::vector<std::string> editedFiles(const Ask &ask);

// An edit's changes alone, "- " and "+ " lines, each under its file's name
// when there are several files.
std::string changeLines(const Ask &ask);

// "1 more request waits." for `others` waiting behind the one shown; "".
std::string moreWaiting(size_t others);
// The next prompt after a denial with a reason: "Denied: <reason>" ("" when
// the reason is blank).
std::string denialPrompt(const std::string &reason);

// Relative to the folder when inside it, else whole.
std::string shownPath(const std::string &path, const std::string &folder);
// Text with what would hide or reorder it written out; `oneLine` writes out
// newlines and tabs too.
std::string plainlyShown(const std::string &text, bool oneLine = false);

}  // namespace Acp
