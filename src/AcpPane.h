// AcpPane.h — pure C++, no I/O. What a conversation pane does and shows
// over the Agent Client Protocol, without the process and without a view:
// one agent process at a time for the pane, its handshake (initialize, then
// session/new in the pane's folder), the user's prompts (one waits while
// the agent starts) and cancel, and what the pane draws: rows (the user's
// prompts, the agent's messages and thoughts, a tool call with its state,
// and notices such as "Stopped."), the session's title, its plan and
// context, and a status line that says, among other things, that the program is not installed or
// not signed in. The port (mac/src/ConversationSession.mm) starts and stops
// the process, hands each of its lines here, writes what comes back, and
// redraws when version() moves.
//
// Tool-neutral, as AcpClient is: the agent's name, its program's name as
// agent.command gives it (an employer's build of agy has another), and
// where to get it come in as a PaneAgent each time the process starts.
//
// What it decides, from agy 1.6.1's recordings and the protocol's schema
// (acp-pane:* in tests/acp_pane_tests.inc):
//   - A process that ends with status 127 before the session is made is a
//     program not installed (zsh's "command not found" and "no such file").
//   - session/new (or initialize) refused with ACP's auth_required code
//     (-32000), or with a message about signing in, or a process that ends
//     before its session saying so on stderr, is "not signed in": the user
//     runs the program once in a terminal to sign in. The process is then
//     ended (wantsStop) and the next prompt starts another.
//   - A turn that ends "cancelled" leaves its text and a "Stopped." notice.
//   - A process that ends with a turn running ends the turn with a notice;
//     the conversation so far stays on show, and the next prompt starts a
//     new process and a new session below it.
//   - A permission request waits for the user (AcpAsk.h): the first of those
//     waiting is `ask`, answered in order by `answer` with its own number,
//     so a press meant for one that was cancelled, replaced or answered
//     since does nothing. agy ends the turn with no reply when a call is
//     denied, so a denial's reason waits and is sent as the next prompt,
//     "Denied: <reason>", once the turn has ended.
//
// A long conversation is drawn a row at a time: `items` says which rows
// there are and which of them changed (their stamps), without making their
// text, and `row` makes one. What a row says beyond its text (a tool call's
// line and detail, a message's Markdown, a thought's line) is AcpRows.h.
//
// A prompt carries files, lines and pictures as chips (AcpContext.h). They
// are looked at (setLook, the port's) and made into its blocks as it is
// sent, which for a prompt typed while the agent starts is when its session
// is ready, and the prompt's row shows them.
#pragma once

#include "AcpAsk.h"
#include "AcpClient.h"
#include "AcpContext.h"
#include "AcpRows.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace Acp {

// One row of the pane.
struct PaneRow {
    enum class Kind { User, Agent, Thought, Tool, Notice };
    Kind kind = Kind::Notice;
    // The prompt, the message or the thought as written, the tool's title,
    // the notice.
    std::string text;
    // Tool: its state, and in words ("running", "done", "failed", "waiting
    // for you", "pending", "stopped").
    ToolState toolState = ToolState::Pending;
    std::string state;
    ToolKind toolKind = ToolKind::Other;   // Tool
    // Tool: the call itself, for toolRow and toolDetail. Good until the pane
    // changes.
    const ToolCall *tool = nullptr;
    bool live = false;         // Thought: still being written
    bool problem = false;      // a failed tool, or a notice that is an error
    std::vector<Chip> chips;   // User: what went with it, or will
    bool pending = false;      // User: not sent yet
    std::string pendingWhy;    // what it waits for ("waiting for Antigravity to start")
};

// A row before it is made: which one it is, for as long as the pane lives,
// and a stamp that is another whenever the row would be. Good until the pane
// changes.
struct PaneItem {
    PaneRow::Kind kind = PaneRow::Kind::Notice;
    uint64_t key = 0, stamp = 0;
    const PaneRow *made = nullptr;       // a notice, a prompt not sent, an earlier process's row
    const Entry *entry = nullptr;        // else one of the conversation's
    const ToolCall *tool = nullptr;
    bool waiting = false, live = false;
};

// Who the pane talks to, from the settings each time the process starts.
struct PaneAgent {
    std::string name;          // "Antigravity" (AgentHarness::info(kind).name)
    std::string program;       // the program's name as agent.command has it ("agy")
    std::string installHint;   // where to get it ("antigravity.google")
};

class Pane {
public:
    enum class State {
        Idle,          // never started
        Starting,      // started; no session yet
        Ready,         // a session, no turn running
        Running,       // a turn runs
        Stopped,       // the user stopped it
        NotInstalled,  // the program could not be found
        NotSignedIn,   // the agent wants a login first
        Failed,        // ended or refused otherwise (failure())
        Unavailable,   // the harness has no ACP server (Claude Code)
    };

    explicit Pane(std::string cwd, std::string clientVersion = "");

    // ---- the process
    // The process was started: a fresh client, and the lines to write
    // (initialize). The rows so far stay on show above the new session's.
    std::vector<std::string> started(const PaneAgent &agent);
    // It could not be started at all: `why` is the system's reason.
    void couldNotStart(const PaneAgent &agent, const std::string &why);
    // The harness has no ACP server: `harnessName` is the one configured.
    void unavailable(const std::string &harnessName);
    // A line from its stdout: the lines to write back.
    std::vector<std::string> receive(const std::string &line);
    // It ended: its status (a signal as 128 + its number) and the end of
    // its stderr.
    void exited(int status, const std::string &stderrTail);
    // The user is stopping it: its end is then no failure.
    void stopping();

    // ---- the user
    // A prompt (blank is refused). Sent at once when the session is ready;
    // else it waits for the session the next start makes, and
    // needsProcess() says to start one. False while a turn runs or another
    // prompt waits.
    bool submit(const std::string &text, std::vector<std::string> &send) {
        return submit(text, {}, send);
    }
    bool submit(const std::string &text, const std::vector<Attachment> &chips,
                std::vector<std::string> &send);
    // Brings a prompt's chips up to their files' text now (Acp::look),
    // called as the prompt goes.
    void setLook(std::function<void(std::vector<Attachment> &)> look) { look_ = std::move(look); }
    // Stops the running turn (session/cancel, and "cancelled" to a waiting
    // permission request); drops a prompt still waiting for the agent.
    std::vector<std::string> cancel();
    // The permission request to answer now, the first of those waiting;
    // false when none waits.
    bool ask(Ask *out) const;
    // Its number (Ask::id), 0 for none.
    uint64_t askId() const;
    size_t asksWaiting() const;
    // The user's press on one of its options: the line to write. False, with
    // nothing to write, for any request but the one `ask` gives (a press
    // that came late) and for an option that is not its own. `reason`, with
    // a denial, is the next prompt once the turn has ended.
    bool answer(uint64_t askId, const std::string &optionId, const std::string &reason,
                std::vector<std::string> &send);

    // ---- what the port reads
    State state() const { return state_; }
    bool processRunning() const { return processRunning_; }
    // A prompt waits and no process runs: start one.
    bool needsProcess() const { return !processRunning_ && !pending_.text.empty(); }
    // The session could not be made (not signed in, refused): end the
    // process; the next prompt starts another.
    bool wantsStop() const {
        return processRunning_ && !stopping_ &&
               (state_ == State::NotSignedIn || state_ == State::Failed);
    }
    bool turnRunning() const { return state_ == State::Running; }
    // Whether Send (rather than Stop) is what the composer offers.
    bool canSubmit() const { return !turnRunning() && pending_.text.empty(); }
    // What the agent says it takes and offers; null until it has said.
    const AgentInfo *capabilities() const {
        return client_->agent().protocolVersion ? &client_->agent() : nullptr;
    }
    // Its slash commands, none before it sent them.
    const std::vector<Command> &commands() const;
    // The line under the pane's header ("" for none), and whether it is a
    // problem (drawn in the error color).
    std::string status() const;
    bool statusIsProblem() const;
    // The rows in order, unmade, and one of them made; rows() makes all.
    std::vector<PaneItem> items() const;
    PaneRow row(const PaneItem &item) const;
    std::vector<PaneRow> rows() const;
    // The tool call of the row with that key; null when it has none.
    const ToolCall *toolOf(uint64_t key) const;
    std::string title() const;
    // The conversation's folder, which relative paths are from.
    const std::string &folder() const { return cwd_; }
    // The agent's plan, empty while there is none, and what to say of it.
    const std::vector<PlanEntry> &plan() const;
    PlanSummary planSummary() const;
    ContextMeter contextMeter() const;
    const std::string &sessionId() const { return sessionId_; }
    const Client &client() const { return *client_; }
    const PaneAgent &agent() const { return agent_; }
    const std::string &failure() const { return failure_; }
    // Bumped by every change, so a view can tell whether to redraw.
    uint64_t version() const { return version_; }

private:
    struct Note {
        size_t at;      // before the conversation's entry of this index
        uint64_t key;
        PaneRow row;
    };
    struct Past {
        uint64_t key;
        PaneRow row;    // `tool` is `call`
        std::shared_ptr<const ToolCall> call;
    };
    struct Prompt {
        std::string text;
        std::vector<Attachment> chips;
    };
    std::string cwd_, clientVersion_;
    std::function<void(std::vector<Attachment> &)> look_;
    std::unique_ptr<Client> client_;
    PaneAgent agent_;
    State state_ = State::Idle;
    bool processRunning_ = false, stopping_ = false;
    std::string sessionId_, failure_, unavailableHarness_;
    Prompt pending_;                 // typed before the session was ready
    std::string denial_;             // "Denied: ...", for when the turn has ended
    uint32_t starts_ = 0;            // processes started: the high half of an Ask's id
    uint64_t noteCount_ = 0;         // notices made, for their keys
    std::vector<Past> history_;      // earlier processes' rows
    std::vector<Note> notes_;        // this process's notices, by place
    mutable PaneRow pendingRow_, denialRow_;   // what `items` points to for them
    uint64_t version_ = 0;

    const Conversation *conversation() const;
    void note(PaneRow row);
    void notice(const std::string &text, bool problem);
    void dropPending(const std::string &why);
    void dropDenial();
    const Permission *firstAsk() const;
    uint64_t idOf(const Permission &p) const { return ((uint64_t)starts_ << 32) | p.number; }
    void sessionRefused(const std::string &message, int64_t code);
    std::vector<PaneItem> sessionItems() const;
    PaneRow promptRow(const Prompt &p) const;
    // The prompt's line for the session, "" when it cannot go now.
    std::string sendPrompt(Prompt p);
};

// Whether an error message or a stderr text speaks of signing in.
bool mentionsSignIn(const std::string &text);

}  // namespace Acp
