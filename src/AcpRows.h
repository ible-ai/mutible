// AcpRows.h — pure C++, no I/O. What the rows of a conversation pane say
// (AcpPane.h has which rows there are): an agent's message as Markdown runs
// that load and run nothing, where a link in it may go, a tool call's line
// (its file or command, an edit's line counts, its state) and what a click
// on it opens, a thought's one line, the plan, and the context meter. The
// port draws them (mac/src/ConversationTranscript.mm).
//
// Agent output is untrusted. What that decides here:
//   - `readLink` is the only way a link becomes something to open: a file
//     (a file:// address on this computer, or a path, with its lines) or an
//     http(s) address. Every other scheme, a file on another host, and an
//     address with a control character in it is no link at all, and
//     `messageRuns` leaves its words as plain text.
//   - A picture, a video or a sound in a message is a link to it, so nothing
//     is fetched, or read from the disk, until it is clicked. Raw HTML is
//     what MarkdownParser makes of it: a few tags' look, the rest dropped,
//     nothing run. A ```mermaid block stays code.
//   - A tool call is shown by its arguments (the command, the file) rather
//     than the title the agent gives it, wherever they say what it does,
//     and control and bidirectional characters are written out
//     (plainlyShown).
//
// Checked against agy 1.6.1's recorded sessions (acp-rows:* in
// tests/acp_rows_tests.inc).
#pragma once

#include "AcpConversation.h"
#include "MarkdownParser.h"

#include <cstdint>
#include <string>
#include <vector>

namespace Acp {

// ---- links
struct LinkTarget {
    enum class Kind { None, File, Web };
    Kind kind = Kind::None;
    std::string path;              // File: absolute, or starting "~/"
    std::string url;               // Web: as written
    int line = 0, endLine = 0;     // File: 1-based, 0 for none; endLine >= line
};
// Where a link in an agent's message goes; a relative path is from `folder`.
// Lines as agy, GitHub and compilers write them: "#L5", "#L5-L6", "#L5-6",
// "#L5C2-L6C3", "a.py:12", "a.py:12:3".
LinkTarget readLink(const std::string &href, const std::string &folder);
// The same as words for a tooltip: the address, or the path and its lines.
std::string linkTip(const LinkTarget &target, const std::string &folder);

// ---- messages
// An agent's Markdown as the preview's runs, safe to draw: links only where
// readLink gives something to open, pictures and media as links to them.
std::vector<MdRun> messageRuns(const std::string &markdown, const std::string &folder);
// A thought's one line: "Thinking…" while it is written, else "Thought: "
// and its first words, without Markdown's marks.
std::string thoughtLine(const std::string &text, bool live);

// ---- tool calls
enum class ToolState { Waiting, Pending, Running, Done, Failed, Stopped };
// The verb of a kind of call: "Read", "Edit", "Run", ...
std::string toolKindWord(ToolKind kind);
// `waiting`: a permission request for it waits. `live`: its turn runs, so a
// call that has not finished still may.
ToolState toolStateOf(const ToolCall &tool, bool waiting, bool live);

struct ToolChange {                // one file an edit changed
    std::string path;              // absolute
    std::string shown;             // from the folder
    int64_t added = 0, removed = 0;
    bool created = false;          // no text before it
};
struct ToolRow {
    std::string verb;              // "Read", "Edit", "Run", "Use", ...
    std::string subject;           // the file, the command's first line, the MCP tool, the title
    bool command = false;          // the subject is a command (fixed-width)
    bool mcp = false;              // an MCP server's tool (its icon)
    std::string lines;             // a read's lines, "lines 10-12"; "" for all
    ToolState state = ToolState::Pending;
    std::string word;              // the state in words: "done", "exit 1", "waiting for you"
    bool problem = false;          // the state is an error
    // An edit's files, with counts; empty until the agent sent the change,
    // and for an edit that failed (it changed nothing).
    std::vector<ToolChange> changes;
    // A click opens the finished change of one file in a comparison; else it
    // opens and closes the call's detail (toolDetail).
    bool opensChange = false;
    // The whole line for VoiceOver: "Edit a.py, 1 added, 1 removed, done".
    std::string spoken() const;
};
ToolRow toolRow(const ToolCall &tool, const std::string &folder, ToolState state);
// The text before and after of ToolRow::changes[index]; null for none.
const Diff *changeOf(const ToolCall &tool, size_t index);

// What a tool call's row shows when opened.
struct ToolBlock {
    enum class Style {
        Command,     // a command line, after "$ "
        Arguments,   // an MCP tool's arguments, a line each
        Output,      // what it printed or read
        Error,       // why it failed
        Change,      // a change not made yet, "- " and "+ " lines
        Note,        // "(no output)", "In /a/folder"
        File,        // a link: path, line and endLine
        Edited,      // a link to change `index` of ToolRow::changes
        More,        // "161 more lines" between two parts, to show it all
        Less,        // the end of all of it, to show its ends again
    };
    Style style = Style::Output;
    std::string text;
    std::string path;
    int line = 0, endLine = 0;
    size_t index = 0;
};
// Its output's first and last 20 lines, or with `whole` all of it, up to
// 1 MB.
std::vector<ToolBlock> toolDetail(const ToolCall &tool, const std::string &folder,
                                  ToolState state, bool whole);

// ---- the plan
struct PlanSummary {
    // While its turn runs, or something in it is not done. Acp::Pane also
    // drops it with the next prompt.
    bool shown = false;
    std::string heading;           // "Plan: 2 of 5 done"
    size_t done = 0;
    int current = -1;              // the first entry in progress, else the first not done; -1
};
PlanSummary planSummary(const std::vector<PlanEntry> &plan, bool running);

// ---- the context meter
struct ContextMeter {
    bool shown = false;            // the agent has said how large its context is
    double fraction = 0;           // 0 to 1
    std::string text;              // "12%", "<1%"
    std::string tip;               // the counts, and the last turn's tokens
};
ContextMeter contextMeter(int64_t used, int64_t size, const Tokens &lastTurn);

}  // namespace Acp
