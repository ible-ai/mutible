// AcpClient.h — pure C++, no I/O. The client side of the Agent Client
// Protocol (agentclientprotocol.com, protocol version 1): an editor talking
// to a coding agent it started, JSON-RPC 2.0 with one message a line on the
// agent's stdin and stdout. The port starts the process and moves lines
// (mac/src/AcpProcess.mm); everything else is here: the line framing, the
// client's requests and the table of those awaiting an answer, the agent's
// notifications into each session's Conversation (AcpConversation.h), and
// the agent's own requests (permission, which waits for the user; the file
// system and terminal methods, refused, since none is advertised).
//
// Tool-neutral: Antigravity's `agy acp` is the agent it was checked against
// (tests/fixtures/antigravity/acp, recorded from agy 1.6.1; acp:* tests),
// but nothing below depends on it except `launchLine`, which asks
// AgentHarness for the program and its ACP words. Claude Code (through an
// adapter) and Gemini CLI speak the same protocol.
//
// What agy 1.6.1 did that shaped this:
//   - Its permission requests' ids are strings ("1"); a request id is kept
//     as the JSON it came as and answered as such.
//   - It never called fs/* or terminal/* even when they were offered: it
//     reads, writes and runs commands itself. So mutible offers neither,
//     and answers them -32601 if an agent calls them anyway.
//   - Permission options were always `allow` (allow_once) and `deny`
//     (reject_once). On session/cancel the client answers every request
//     still waiting "cancelled", as the schema asks; agy then failed the
//     tool call ("user denied permission") and the turn ended "cancelled".
//     A request that crossed the cancel is answered so too. An agent that
//     withdraws its own request ($/cancel_request, from the schema, not
//     seen from agy) or sends another under the same id replaces it: what
//     was waiting is gone and an answer to it does nothing.
//   - session/set_model and session/set_config_option both worked (the
//     second answers the options; the first sends config_option_update).
//   - session/list answers {sessions: [{sessionId, cwd, title, updatedAt}]};
//     session/load replays the history before answering; session/resume
//     does not, and sends the title.
#pragma once

#include "AcpConversation.h"
#include "AgentHarness.h"
#include "Json.h"

#include <cstddef>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace Acp {

constexpr int kProtocolVersion = 1;

// ---- framing: bytes from the agent's stdout to whole lines
class LineSplitter {
public:
    // A line longer than this is dropped whole (counted in `dropped`), so a
    // runaway agent cannot fill memory; a tool's output in one update can
    // be megabytes, so it is generous.
    explicit LineSplitter(size_t maxLine = 64u << 20) : max_(maxLine) {}
    // The whole lines completed by these bytes, without their "\n" (or
    // "\r\n"); empty lines are left out.
    std::vector<std::string> feed(const char *data, size_t size);
    // At end of input: the last line if it had no "\n" (else "").
    std::string finish();
    size_t pending() const { return buf_.size(); }
    int dropped() const { return dropped_; }

private:
    std::string buf_;
    size_t max_;
    bool skipping_ = false;   // inside a line too long, until its "\n"
    int dropped_ = 0;
};

// A message as one line: compact JSON and "\n" (JSON escapes every newline
// inside strings, so the line holds the whole message).
std::string frame(const Json &message);

// ---- prompt blocks (session/prompt's `prompt`)
// file:// for an absolute path, each byte outside unreserved characters and
// "/" percent-encoded (a space, "#", "%", non-ASCII).
std::string fileUri(const std::string &path);
// The path of a file:// uri, decoded, without its "#..." fragment; "" when
// it is not a file uri.
std::string pathOfUri(const std::string &uri);
Json textBlock(const std::string &text);
// A file's text as the editor has it, unsaved changes and all: an embedded
// resource (needs the agent's promptCapabilities.embeddedContext). agy used
// such a copy as sent. With lines, `text` is those lines alone, and the
// address names them as a link's does.
Json resourceBlock(const std::string &path, const std::string &text,
                   const std::string &mimeType = "", int firstLine = 0, int lastLine = 0);
// A reference the agent reads itself. With lines (1-based, inclusive), the
// uri ends "#L<first>-<last>" and the name says "(lines a-b)": agy read
// exactly those lines (`read_file` StartLine and EndLine).
Json resourceLinkBlock(const std::string &path, int firstLine = 0, int lastLine = 0);

// ---- the program
// The shell line, for `/bin/zsh -l -c`, that starts the agent's ACP server
// on stdio: "exec <program> <the harness's ACP words> <extra words>", each
// word quoted (a leading "~/" left for the shell). The program is the one
// agent.command names (Settings::agentCommand(), which already falls back
// to the harness's default program), read by AgentHarness::programPath;
// the words come from AgentHarness::acpArguments. "" when the harness has
// no ACP server.
std::string launchLine(AgentHarness::Kind kind, const std::string &agentCommand,
                       const std::vector<std::string> &extra = {});

// ---- the client
struct AgentInfo {
    int protocolVersion = 0;
    std::string name, title, version;   // agentInfo
    bool loadSession = false;           // session/load
    bool listSessions = false, resumeSession = false, closeSession = false, forkSession = false;
    bool image = false, audio = false, embeddedContext = false;   // promptCapabilities
    bool mcpHttp = false, mcpSse = false;
    std::vector<Choice> authMethods;    // id, name, description
};

// A past session, as session/list gives it.
struct SessionSummary {
    std::string sessionId, cwd, title, updatedAt;
};

// A permission request waiting for the user.
struct Permission {
    // This client's own number for the request, never used again: an agent
    // may reuse a request id ("1") once it was answered, so a late answer is
    // matched by this and not by the id.
    uint64_t number = 0;
    Json requestId;            // as the agent sent it (agy: a string)
    std::string sessionId;
    std::string toolCallId;
    ToolCall toolCall;         // the request's own view of the call (its diff, for agy, the hunk)
    std::vector<Choice> options;   // id = optionId, name, description = kind (allow_once, ...)
    // The option of that kind, or "" (allow_once, then allow_always, for
    // Allow; reject_once, then reject_always, for Deny).
    std::string optionOfKind(const std::string &kind) const;
};

// What a received line did, for the port to act on.
struct Event {
    enum class Type {
        Initialized,      // initialize answered (agent() filled in)
        SessionReady,     // session/new, session/load or session/resume answered
        SessionsListed,   // session/list answered (listed())
        Updated,          // a session's conversation changed
        PermissionAsked,  // a permission request waits (permissions())
        TurnEnded,        // session/prompt answered, or failed
        Answered,         // set_mode, set_model or set_config_option answered
        Failed,           // a request's error (method, message)
    };
    Type type;
    std::string sessionId;
    std::string method;        // the request answered (Failed, Answered, SessionReady)
    std::string message;       // Failed: the agent's error message; TurnEnded: the stop reason
    Json requestId;            // PermissionAsked
    // Failed: the agent's error code (ACP's -32000 is "authentication
    // required"); 0 for a failure of the client's own making.
    int64_t code = 0;
    int64_t request = 0;       // which request of ours it answers (lastRequest()); 0 for none
};

struct Received {
    std::vector<std::string> send;   // lines to write to the agent at once (framed)
    std::vector<Event> events;
    bool ignored = false;            // nothing in it was understood
};

class Client {
public:
    explicit Client(std::string clientName = "mutible", std::string clientVersion = "");

    // ---- requests: each gives the framed line to write
    // The capabilities sent are none: no fs, no terminal (agents run their
    // own; agy never used them).
    std::string initialize();
    // mcpServers: the schema's list (empty array when none).
    std::string newSession(const std::string &cwd, const Json &mcpServers = Json::array());
    // Replays the history into the conversation, which starts empty.
    std::string loadSession(const std::string &sessionId, const std::string &cwd,
                            const Json &mcpServers = Json::array());
    // Unstable in the schema; agy offers it: the session again, no replay.
    std::string resumeSession(const std::string &sessionId, const std::string &cwd,
                              const Json &mcpServers = Json::array());
    // "" cwd lists every folder's.
    std::string listSessions(const std::string &cwd = "", const std::string &cursor = "");
    // A prompt (textBlock, resourceBlock, resourceLinkBlock); the
    // conversation gets the user's entry and runs. "" for a session not
    // known or a turn already running.
    std::string prompt(const std::string &sessionId, const Json &blocks);
    // Stops the turn: the session/cancel notification, then the answer
    // "cancelled" to each permission request of the session still waiting
    // (the schema asks for both). Nothing when no turn runs.
    std::vector<std::string> cancel(const std::string &sessionId);
    // The mode asked for is on once this is answered, unless the agent said
    // meanwhile that another is, and that one does not ask first (modeAsks):
    // of two that may be on, the one to be careful of is shown.
    std::string setMode(const std::string &sessionId, const std::string &modeId);
    // The unstable session/set_model (agy's `models`).
    std::string setModel(const std::string &sessionId, const std::string &modelId);
    // session/set_config_option (a select's value).
    std::string setConfigOption(const std::string &sessionId, const std::string &configId,
                                const std::string &value);
    // The user's answer to a waiting permission request: the option's id.
    // "" when no such request waits or the option is not one of its own.
    std::string answerPermission(const Json &requestId, const std::string &optionId);
    // The same by the client's own number for it (Permission::number).
    std::string answerPermission(uint64_t number, const std::string &optionId);

    // ---- the agent's lines
    Received receive(const std::string &line);
    // The process ended: every turn ends with `why` as its error, waiting
    // permissions and requests are dropped.
    std::vector<Event> agentExited(const std::string &why);

    // ---- state
    bool initialized() const { return initialized_; }
    const AgentInfo &agent() const { return agent_; }
    const Conversation *session(const std::string &sessionId) const;
    std::vector<std::string> sessionIds() const;
    const std::vector<Permission> &permissions() const { return permissions_; }
    const Permission *permission(const Json &requestId) const;
    const std::vector<SessionSummary> &listed() const { return listed_; }
    const std::string &listCursor() const { return listCursor_; }   // nextCursor, "" at the end
    int64_t lastRequest() const { return nextId_ - 1; }   // the last request's id
    size_t waiting() const { return pending_.size(); }               // requests not yet answered
    int malformed() const { return malformed_; }      // lines that were not JSON-RPC
    int unmatched() const { return unmatched_; }      // answers to no request of ours

private:
    struct Pending {
        std::string method, sessionId, detail;   // detail: the mode, model or option set
        std::string reported;   // set_mode: the mode the agent said was on meanwhile
    };
    std::string name_, version_;
    int64_t nextId_ = 1;
    std::map<int64_t, Pending> pending_;
    bool initialized_ = false;
    AgentInfo agent_;
    std::map<std::string, std::unique_ptr<Conversation>> sessions_;
    std::vector<Permission> permissions_;
    uint64_t nextPermission_ = 1;
    // Sessions whose turn was cancelled and has not ended yet: a permission
    // request that comes meanwhile (it crossed the cancel) is answered
    // "cancelled" at once and never shown.
    std::set<std::string> cancelling_;
    std::vector<SessionSummary> listed_;
    std::string listCursor_;
    int malformed_ = 0, unmatched_ = 0;

    std::string request(const std::string &method, Json params, Pending p);
    Conversation &sessionFor(const std::string &sessionId, const std::string &cwd = "");
    void answered(const Json &msg, Received &out);
    void agentRequest(const Json &msg, Received &out);
    void dropPermissions(const std::string &sessionId);
    std::string answerAt(size_t index, const std::string &optionId);
};

}  // namespace Acp
