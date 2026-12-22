// AcpPane.h — pure C++, no I/O. What a conversation pane does and shows
// over the Agent Client Protocol, without the process and without a view:
// one agent process at a time for the pane, its handshake (initialize, then
// a new session in the pane's folder, or the one to go back to), the mode and
// the other things a session can be set to (AcpModes.h), going from one
// conversation to another, the user's prompts (one waits while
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
//   - A pane with nothing to do (canRest: a session, no turn, no permission
//     request, no prompt, denial, pick, conversation or list on its way)
//     may have its process stopped to save memory once it has been so for
//     agent.conversation-idle-minutes (idleVerdict below; the port keeps
//     the clock, from `activity`). The conversation stays on show, the
//     status line says calmly why the agent is gone (Resting), and the next
//     prompt starts it again and goes on with the conversation, as after
//     any other end (session/resume, else session/load). A prompt sent while
//     it is ending waits for that next start.
//   - A process that ends with a turn running ends the turn with a notice;
//     the conversation so far stays on show, and the next prompt starts a
//     new process that goes on with it (session/resume, which replays
//     nothing; else session/load, which shows it afresh; else a new
//     conversation below it, saying so).
//   - A new conversation starts in the last mode the user picked, if the
//     agent offers it, before the first prompt goes; no mode is ever set
//     that the user did not pick once, and a conversation gone back to keeps
//     the mode the agent gives it (agy's session/load: its default). A mode
//     the agent changes itself is said in the conversation and is not
//     remembered. A prompt never goes while a pick is on its way, and does
//     not go when the pick is refused: it might run in a mode the user had
//     just left.
//   - Going to another conversation leaves the one on show there until the
//     other is ready, or for good when it cannot be opened. What would be
//     lost by it (a turn running, a prompt not sent) is `switchWarning`, for
//     the port to ask about first. The conversation left is not closed
//     (agy names session/close, but no recording has it); its turn is cancelled.
//   - A mode is believed to ask (modeAsks) only until it is seen not to: an
//     edit, deletion or move of a file in the conversation's folder that
//     completes, in a turn of this process, with no permission request for
//     it marks the mode on as one that acts without asking, for the pane's
//     life. The conversation says so once, and the mode stands out. agy
//     1.6.1's Default did that (acp/live-default.jsonl) though its words say
//     it asks; whether it does depends on the user's settings, the folder
//     and presets agy fetches, so nothing but what it did can tell. Files
//     outside the folder are left out (agy's Plan mode writes its plan in
//     its own folder without asking), but for one in the temp folder agy
//     grants (below), outside its own data folder; and so are commands: one
//     run without asking in a mode that asks was let through by the user's
//     own rules.
//   - Before any edit, the mode is also marked when the agent's own rule
//     says it will edit files in the folder without asking (`setGrants`,
//     AntigravityGrants.h: the temp folder the agent was started with, and
//     its settings.json's rules), with the reason, for as long as that
//     holds: the port gives the grants again when the settings file
//     changes, and the forecast follows the conversation's folder. Only
//     the agent's request-review mode (agy's "default") is foreseen, or
//     every mode under "always-proceed". Nothing is foreseen for an agent
//     whose rule is not known (`EditGrants::known`).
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
#include "AcpModes.h"
#include "AcpRows.h"
#include "AntigravityGrants.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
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

// Where the agent writes without asking, as the port knows it when the
// process starts and whenever its settings file changes
// (AntigravityGrants.h).
struct EditGrants {
    bool known = false;        // the agent's rule is known (Antigravity's); else nothing is foreseen
    std::string tempDir;       // tempGrant of TMPDIR as the agent was started, symlinks resolved
    std::string ownDir;        // the agent's own data folder: its writes there are not judged
    std::string home;          // for a ~ in a rule
    AntigravityGrants::Rules rules;
    bool operator==(const EditGrants &o) const {
        return known == o.known && tempDir == o.tempDir && ownDir == o.ownDir &&
               home == o.home && rules == o.rules;
    }
};

// A conversation to go back to: a past one's, or the one a window had open.
struct SavedSession {
    std::string id, title, cwd;
    bool empty() const { return id.empty(); }
};

// The folder's past conversations, as the last listPast found them.
struct PastList {
    enum class State { None, Loading, Ready, Failed, Unsupported };
    State state = State::None;
    std::vector<SessionSummary> sessions;   // the newest first
    std::string message;    // what to say in place of a list: why there is none
};

// What is worth a dot when the pane is not looked at (AttentionBoard.h).
enum class PaneNews { None, Working, Waiting, Done };

class Pane {
public:
    enum class State {
        Idle,          // never started
        Starting,      // started; no session yet
        Ready,         // a session, no turn running
        Running,       // a turn runs
        Stopped,       // the user stopped it
        Resting,       // stopped while it had nothing to do (stoppingIdle); the next prompt starts it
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
    // The pane has nothing its process would lose by ending now: a session,
    // no turn running, no permission request waiting, no prompt or denial's
    // reason waiting to go, no pick, conversation or list on its way.
    bool canRest() const;
    // The port is stopping it for that, after `minutes` of nothing: like
    // stopping(), and once it has ended the pane is Resting. False, with
    // nothing done, when it cannot rest.
    bool stoppingIdle(double minutes);
    // Moves whenever the user does something in the pane or what the pane
    // shows of the agent's work changes state (a turn starting or ending, a
    // permission request coming or going, a session made): the port's idle
    // clock starts again from it. A notification that changes neither does
    // not move it.
    uint64_t activity() const { return activity_; }

    // ---- which conversation
    // Before the first start: the conversation a window had open. Nothing
    // starts until wake() or a prompt.
    void restore(const SavedSession &saved);
    // A restored conversation, or a list, is wanted now: needsProcess().
    void wake();
    // What going to another conversation now would lose, as a question's
    // text; "" when nothing.
    std::string switchWarning() const;
    // The folder new conversations start in and past ones are listed for
    // from now on; the one on show keeps its own.
    void setFolder(const std::string &cwd) { cwd_ = cwd; }
    // Both do it whatever switchWarning says, stopping what runs, and give
    // the lines to write (none while no process runs: needsProcess).
    void newConversation(std::vector<std::string> &send);
    // `saved.cwd` "" is the pane's folder. The one on show already: nothing.
    void openPast(const SavedSession &saved, std::vector<std::string> &send);
    // Asks for the folder's past conversations, page after page; `past`
    // says how it went.
    void listPast(std::vector<std::string> &send);
    const PastList &past() const { return past_; }
    // The conversation to come back to after a restart: the one on show or
    // on its way, once it has had a prompt; else empty.
    SavedSession saved() const;
    // A conversation is on its way: its title may be shown already.
    bool switching() const { return processRunning_ && target_.asked; }

    // ---- the mode and the other pickers
    // Where the last mode used is kept, for every window (the port's
    // preferences): read as a new conversation starts, written as the
    // agent takes a mode the user picked.
    void setModeMemory(std::function<std::string()> read,
                       std::function<void(const std::string &)> write) {
        readMode_ = std::move(read);
        writeMode_ = std::move(write);
    }
    // None until there is a session.
    std::vector<Picker> pickers() const;
    // Where the agent writes without asking; `resolve` gives a folder with
    // its symlinks resolved ("" or none: as it is). A change bumps version().
    void setGrants(const EditGrants &grants,
                   std::function<std::string(const std::string &)> resolve = nullptr);
    const EditGrants &grants() const { return grants_; }
    // What the agent's rule says of its request-review mode in the
    // conversation's folder (AntigravityGrants::foresee); nothing unasked
    // while the grants are not known.
    AntigravityGrants::Forecast forecast() const;
    // The user's pick. False for a value the picker does not offer.
    bool pick(const std::string &pickerId, const std::string &value,
              std::vector<std::string> &send);
    // The next mode in the agent's order. It is only asked for by sendPicks,
    // which the port calls a moment after the last press (submit calls it
    // too), so that going past a mode does not turn it on.
    bool cycleMode();
    std::vector<std::string> sendPicks();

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
    // A prompt waits, or a conversation or a list, and no process runs:
    // start one.
    bool needsProcess() const { return !processRunning_ && (wake_ || !pending_.text.empty()); }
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
    // The conversation's folder, which relative paths are from: the pane's,
    // or a past conversation's own.
    const std::string &folder() const { return folder_.empty() ? cwd_ : folder_; }
    // The agent's plan, empty while there is none, and what to say of it.
    const std::vector<PlanEntry> &plan() const;
    PlanSummary planSummary() const;
    ContextMeter contextMeter() const;
    const std::string &sessionId() const { return sessionId_; }
    const Client &client() const { return *client_; }
    const PaneAgent &agent() const { return agent_; }
    const std::string &failure() const { return failure_; }
    // Waiting for an answer, working, or done with a turn that ended by
    // itself (not one the user stopped) since the last prompt.
    PaneNews news() const;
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
    // The session the next SessionReady is to be.
    struct Target {
        enum class Kind {
            New,
            Open,       // a past one, in place of what is on show
            Continue,   // the one on show, in another process
        };
        Kind kind = Kind::New;
        SavedSession saved;
        bool resumed = false;      // asked with session/resume
        bool asked = false;        // the request is written
        int64_t request = 0;
    };
    // A pick on its way: only the last value for each picker is kept.
    struct Pick {
        std::string id, value;
        bool byUser = true;        // else the remembered mode, or the one a restart lost
        int64_t request = 0;
    };
    std::string cwd_, clientVersion_;
    std::string folder_;             // the session's; "" while there is none
    std::string savedTitle_;         // the title it was opened by: session/load sends none
    Target target_;
    bool wake_ = false;
    bool used_ = false;              // the session has had a prompt, in this process or before
    bool turnDone_ = false;
    PastList past_;
    int64_t listRequest_ = 0;        // 0: none on its way
    int listPages_ = 0;
    std::set<std::string> unused_;   // sessions made here and never prompted
    std::vector<Pick> picks_;        // not written yet
    Pick asked_;                     // written, not answered; id "" for none
    std::string mode_;               // the mode the pane has said is on
    std::string keptMode_;           // the mode the user picked or was given, while it is on
    std::vector<std::string> unasked_;   // modes seen acting without asking, for the pane's life
    std::set<std::string> askedCalls_;   // tool calls a permission request came for, this process
    std::set<std::string> judgedCalls_;  // tool calls looked at by judgeTools
    EditGrants grants_;
    std::function<std::string(const std::string &)> resolve_;
    mutable std::string forecastFor_;    // the folder forecast_ is for; "" for none yet
    mutable AntigravityGrants::Forecast forecast_;
    size_t turnTools_ = 0;           // the conversation's tool calls before this process's turns
    std::function<std::string()> readMode_;
    std::function<void(const std::string &)> writeMode_;
    std::function<void(std::vector<Attachment> &)> look_;
    std::unique_ptr<Client> client_;
    PaneAgent agent_;
    State state_ = State::Idle;
    bool processRunning_ = false, stopping_ = false;
    std::string sessionId_, failure_, unavailableHarness_;
    Prompt pending_;                 // typed before the session was ready
    std::string denial_;             // "Denied: ...", for when the turn has ended
    uint32_t starts_ = 0;            // processes started: the high half of an Ask's id
    uint32_t shown_ = 0;             // conversations shown: the high half of an entry's key
    uint64_t noteCount_ = 0;         // notices made, for their keys
    std::vector<Past> history_;      // earlier processes' rows
    std::vector<Note> notes_;        // this process's notices, by place
    mutable PaneRow pendingRow_, denialRow_;   // what `items` points to for them
    uint64_t version_ = 0;
    uint64_t activity_ = 0;
    bool resting_ = false;           // the stop under way is stoppingIdle's
    double restMinutes_ = 0;         // after how long, for the status line

    const Conversation *conversation() const;
    void note(PaneRow row);
    void notice(const std::string &text, bool problem);
    void dropPending(const std::string &why);
    void dropDenial();
    const Permission *firstAsk() const;
    uint64_t idOf(const Permission &p) const { return ((uint64_t)starts_ << 32) | p.number; }
    void sessionRefused(const std::string &message, int64_t code);
    const std::string &named() const;       // the agent's name, "The agent" without one
    void askForSession(std::vector<std::string> &send);
    void sessionReady(const Event &e, std::vector<std::string> &send);
    void sessionFailed(const Event &e, std::vector<std::string> &send);
    void listed(std::vector<std::string> &send);
    void leave(std::vector<std::string> &send);   // stops what the conversation on show does
    void clearRows();
    // The process runs, and is not one about to be ended.
    bool usable() const;
    std::string wantedOf(const std::string &pickerId) const;
    void wantPick(const std::string &id, const std::string &value, bool byUser);
    void pickAnswered(bool ok, const std::string &message, std::vector<std::string> &send);
    void modeMoved();
    // Whether a mode is believed to ask: modeAsks, unless seen otherwise.
    bool asks(const Choice &mode) const;
    // Looks at the tool calls of the turn that finished since: see the top.
    void judgeTools();
    bool picksWaiting() const { return !picks_.empty() || !asked_.id.empty(); }
    // Sends the prompt that waits, when nothing it waits for is left.
    void sendPending(std::vector<std::string> &send);
    std::vector<PaneItem> sessionItems() const;
    PaneRow promptRow(const Prompt &p) const;
    // The prompt's line for the session, "" when it cannot go now.
    std::string sendPrompt(Prompt p);
};

// Whether an error message or a stderr text speaks of signing in.
bool mentionsSignIn(const std::string &text);

// ------------------------------------------------ stopping an idle agent
// A pane's agent is stopped once the pane has had nothing to do for
// agent.conversation-idle-minutes (Settings::conversationIdleMinutes), as a
// window's language servers are (Lsp::idleVerdict): many windows, each with
// a conversation nobody is looking at, would otherwise each keep an agent
// (agy acp 1.6.1: about 130 MB). The port says how long it has been since
// the pane was used (activity() moved, or the user typed in the box).
struct IdleCheck {
    double minutes = 0;       // agent.conversation-idle-minutes; 0 or less: never
    double idleSeconds = 0;   // since the pane was last used
    bool canRest = false;     // Pane::canRest
    bool draft = false;       // the box holds a message not sent (words, or the user's own chips)
};
struct IdleVerdict {
    bool stop = false;
    // When to look again, in seconds from now, or < 0 for not at all (it
    // stops now, or never does).
    double checkAfter = -1;
};
// Stop when the pane has been idle for the minutes and has nothing it would
// lose; with something (a turn, a request, a message being written) it is
// looked at again in kIdleBusyRecheck seconds (less when the minutes are
// fewer).
IdleVerdict idleVerdict(const IdleCheck &c);
constexpr double kIdleBusyRecheck = 30;
// "30 minutes", "a minute", "45 seconds": how long, for the status line.
std::string idleSpan(double minutes);

}  // namespace Acp
