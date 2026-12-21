// AcpPane.h — pure C++, no I/O. What a conversation pane does and shows
// over the Agent Client Protocol, without the process and without a view:
// one agent process at a time for the pane, its handshake (initialize, then
// session/new in the pane's folder), the user's prompts (one waits while
// the agent starts) and cancel, and what the pane draws: rows of plain text
// (the user's prompts, the agent's messages, a line per tool call with its
// state, and notices such as "Stopped."), the session's title, and a status
// line that says, among other things, that the program is not installed or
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
// Thoughts are left out of the rows for now (the pane's next PR shows them
// collapsed), and permission requests show only as "waiting for you" on
// their tool's row and in the status line: answering them comes later.
#pragma once

#include "AcpClient.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace Acp {

// One row of the pane, as plain text.
struct PaneRow {
    enum class Kind { User, Agent, Tool, Notice };
    Kind kind = Kind::Notice;
    std::string text;          // the prompt, the message, the tool's title, the notice
    // Tool: its state in words ("running", "done", "failed", "waiting for
    // you", "pending").
    std::string state;
    ToolKind toolKind = ToolKind::Other;   // Tool
    bool problem = false;      // a failed tool, or a notice that is an error
    bool pending = false;      // User: not sent yet (the agent is starting)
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
    bool submit(const std::string &text, std::vector<std::string> &send);
    // Stops the running turn (session/cancel, and "cancelled" to a waiting
    // permission request); drops a prompt still waiting for the agent.
    std::vector<std::string> cancel();

    // ---- what the port reads
    State state() const { return state_; }
    bool processRunning() const { return processRunning_; }
    // A prompt waits and no process runs: start one.
    bool needsProcess() const { return !processRunning_ && !pending_.empty(); }
    // The session could not be made (not signed in, refused): end the
    // process; the next prompt starts another.
    bool wantsStop() const {
        return processRunning_ && !stopping_ &&
               (state_ == State::NotSignedIn || state_ == State::Failed);
    }
    bool turnRunning() const { return state_ == State::Running; }
    // Whether Send (rather than Stop) is what the composer offers.
    bool canSubmit() const { return !turnRunning() && pending_.empty(); }
    // The line under the pane's header ("" for none), and whether it is a
    // problem (drawn in the error color).
    std::string status() const;
    bool statusIsProblem() const;
    std::vector<PaneRow> rows() const;
    std::string title() const;
    const std::string &sessionId() const { return sessionId_; }
    const Client &client() const { return *client_; }
    const PaneAgent &agent() const { return agent_; }
    const std::string &failure() const { return failure_; }
    // Bumped by every change, so a view can tell whether to redraw.
    uint64_t version() const { return version_; }

private:
    struct Note {
        size_t at;      // before the conversation's entry of this index
        PaneRow row;
    };
    std::string cwd_, clientVersion_;
    std::unique_ptr<Client> client_;
    PaneAgent agent_;
    State state_ = State::Idle;
    bool processRunning_ = false, stopping_ = false;
    std::string sessionId_, pending_, failure_, unavailableHarness_;
    std::vector<PaneRow> history_;   // earlier processes' rows
    std::vector<Note> notes_;        // this process's notices, by place
    uint64_t version_ = 0;

    const Conversation *conversation() const;
    void note(PaneRow row);
    void notice(const std::string &text, bool problem);
    void dropPending(const std::string &why);
    void sessionRefused(const std::string &message, int64_t code);
    std::vector<PaneRow> liveRows() const;
};

// A tool call's state as the pane words it; `waiting` when a permission
// request for it waits for the user.
std::string toolStateWord(const ToolCall &tool, bool waiting);
// The verb a tool row starts with: "Read", "Edit", "Run", ...
std::string toolKindWord(ToolKind kind);
// Whether an error message or a stderr text speaks of signing in.
bool mentionsSignIn(const std::string &text);

}  // namespace Acp
