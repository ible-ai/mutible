// AcpConversation.h — pure C++, no I/O. One conversation (an ACP session)
// with an agent over the Agent Client Protocol (agentclientprotocol.com), as
// a pane would show it: the turns' messages and thoughts, the tool calls
// with their state, output and diffs, the plan, the modes, models and
// configuration options the agent offers, the slash commands, the context
// use, the title, and whether a turn is running and how the last one ended.
// AcpClient feeds it the agent's session/update notifications and the
// answers to its own requests; nothing here knows the agent's name.
//
// Written against the protocol's schema (version 1) and checked against
// real traffic from Antigravity's `agy acp` 1.6.1
// (tests/fixtures/antigravity/acp; acp:* in tests/acp_tests.inc):
//   - message and thought chunks carry a `messageId` ("step-3"), and the
//     same ids come again in later turns, so chunks are joined by id only
//     within a turn; chunks without an id join the entry just before them
//     when it is the same kind, as the schema's streaming implies.
//   - a tool call is announced (`tool_call`) and then updated
//     (`tool_call_update`) with only the fields that changed; `content`, when
//     sent, is the whole list. agy also sends its own tool name in `name` and
//     the arguments in `args` as well as `rawInput` (kept as `name`; `args`
//     stands in for a missing rawInput).
//   - a permission request's tool call is an update too, so its diff (agy:
//     the hunk alone) shows until the completed update's (agy: the whole
//     file before and after) replaces it.
//   - session/load replays the history as user_message_chunk (no id),
//     tool_call (already finished) and agent_message_chunk before it
//     answers.
// An update of a kind not listed here is counted and ignored, never an
// error: agents add kinds (the schema is young, and `_meta` carries more).
#pragma once

#include "Json.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace Acp {

// ---- tool calls
enum class ToolStatus { Pending, InProgress, Completed, Failed };
enum class ToolKind { Read, Edit, Delete, Move, Search, Execute, Think, Fetch, SwitchMode, Other };
ToolStatus toolStatusFrom(const std::string &word);   // unknown: Pending
const char *toolStatusName(ToolStatus s);              // "pending", "in_progress", ...
ToolKind toolKindFrom(const std::string &word);        // unknown: Other
const char *toolKindName(ToolKind k);                  // "read", "edit", ...

// A file's change. `hasOld` is false for a new file (no oldText sent).
struct Diff {
    std::string path;
    bool hasOld = false;
    std::string oldText, newText;
    int64_t added = 0, removed = 0;   // its lines, counted as it arrived
};

// One item of a tool call's content.
struct ToolContent {
    enum class Type { Text, Diff, Terminal, Other };
    Type type = Type::Other;
    std::string text;          // Text: a content block's text (a resource's text,
                               // a resource_link's name or uri)
    Diff diff;                 // Diff
    std::string terminalId;    // Terminal
};

struct Location {
    std::string path;
    int64_t line = -1;         // 1-based when the agent sent one; -1 otherwise
};

struct ToolCall {
    std::string id;            // toolCallId
    std::string title;
    std::string name;          // the agent's own tool name, when it sends one (agy: "edit_file")
    ToolKind kind = ToolKind::Other;
    ToolStatus status = ToolStatus::Pending;
    std::vector<Location> locations;
    std::vector<ToolContent> content;
    Json rawInput, rawOutput;
    int updates = 0;           // how many updates it has had after the first
    uint64_t version = 0;      // the conversation's version() at its last change

    // The first diff in its content, or null.
    const Diff *diff() const;
    // Its content's text items joined by "\n" (output, an error).
    std::string text() const;
    // The command an execute call runs, from rawInput's usual names
    // (command, cmd, CommandLine, any case); "" when there is none.
    std::string command() const;
    bool finished() const {
        return status == ToolStatus::Completed || status == ToolStatus::Failed;
    }
};

// What a prompt carried besides its text: a resource_link the agent reads
// itself, a resource (a copy of a file's text), or an image.
struct Attached {
    enum class Kind { Link, Copy, Image };
    Kind kind = Kind::Link;
    std::string uri;           // with its lines, "#L10-12"; "" for a pasted image
};

// ---- the conversation as a list of entries, in order
struct Entry {
    enum class Type { User, Agent, Thought, Tool };
    Type type = Type::Agent;
    int turn = 0;              // which turn (each user prompt starts one; 0 before any)
    std::string messageId;     // the agent's id for a message or thought, if any
    std::string text;          // User, Agent, Thought: the text so far
    std::vector<Attached> attachments;   // User: in order
    std::string toolCallId;    // Tool
    uint64_t version = 0;      // the conversation's version() at its last change
};

struct PlanEntry {
    std::string content, priority, status;   // priority high|medium|low; status pending|in_progress|completed
};

// A mode, a model or one value of a configuration option.
struct Choice {
    std::string id, name, description;
};

// A session configuration option (`configOptions`, the schema's newer way
// to offer models and the like): agy offers "model", "thought_level" and
// "mode", each a select.
struct ConfigOption {
    std::string id, name, category, type;   // type "select" (others are kept, not understood)
    std::string current;
    std::vector<Choice> options;
};

struct Command {
    std::string name, description, hint;   // hint: input.hint, when it takes input
};

// Token counts: a turn's (session/prompt's `usage`), or agy's per-turn
// figures. -1 for a count not sent.
struct Tokens {
    int64_t input = -1, output = -1, cachedRead = -1, cachedWrite = -1, thought = -1, total = -1;
    static Tokens from(const Json &usage);
};

class Conversation {
public:
    explicit Conversation(std::string sessionId = "", std::string cwd = "");

    // ---- fed by AcpClient
    // A session/update's `update` object. False when it was not understood
    // (an unknown kind, or not an object): counted in ignoredUpdates.
    bool apply(const Json &update);
    // What session/new, session/load and session/resume answer: modes,
    // models (the schema's unstable `models`), configOptions.
    void applySetup(const Json &result);
    // A prompt the client sent: a User entry with its blocks' text and
    // attachments, and a turn running.
    void addPrompt(const Json &blocks);
    // The turn's end: session/prompt's answer, or its error (stopReason
    // empty and `error` set).
    void endTurn(const std::string &stopReason, const Json &usage, const std::string &error = "");
    // Before session/load's replay: an empty history.
    void clearHistory();

    // ---- read by the pane
    const std::string &sessionId() const { return sessionId_; }
    const std::string &cwd() const { return cwd_; }
    const std::string &title() const { return title_; }
    const std::string &updatedAt() const { return updatedAt_; }
    const std::vector<Entry> &entries() const { return entries_; }
    const ToolCall *tool(const std::string &toolCallId) const;
    const std::vector<ToolCall> &tools() const { return tools_; }
    const std::vector<PlanEntry> &plan() const { return plan_; }
    int planTurn() const { return planTurn_; }   // the turn that sent it last; 0 for none
    const std::vector<Choice> &modes() const { return modes_; }
    const std::string &currentMode() const { return currentMode_; }
    const std::vector<Choice> &models() const { return models_; }
    const std::string &currentModel() const { return currentModel_; }
    const std::vector<ConfigOption> &configOptions() const { return configOptions_; }
    const ConfigOption *configOption(const std::string &id) const;
    const std::vector<Command> &commands() const { return commands_; }
    int64_t contextUsed() const { return contextUsed_; }   // usage_update: -1 until sent
    int64_t contextSize() const { return contextSize_; }
    const Tokens &lastTurnTokens() const { return lastTurn_; }
    bool running() const { return running_; }
    const std::string &stopReason() const { return stopReason_; }   // the last turn's
    const std::string &error() const { return error_; }             // the last turn's, if it failed
    int turns() const { return turn_; }
    int ignoredUpdates() const { return ignoredUpdates_; }
    // The kinds ignored, each once, in the order first seen.
    const std::vector<std::string> &ignoredKinds() const { return ignoredKinds_; }
    // Bumped by every change, so a view can tell whether to redraw.
    uint64_t version() const { return version_; }

    // Set by AcpClient as its own requests are answered.
    void setCurrentMode(const std::string &id);
    void setCurrentModel(const std::string &id);
    void setConfigOptions(const Json &options);

private:
    std::string sessionId_, cwd_, title_, updatedAt_;
    std::vector<Entry> entries_;
    std::vector<ToolCall> tools_;
    std::map<std::string, size_t> toolIndex_;
    std::vector<PlanEntry> plan_;
    int planTurn_ = 0;
    std::vector<Choice> modes_, models_;
    std::string currentMode_, currentModel_;
    std::vector<ConfigOption> configOptions_;
    std::vector<Command> commands_;
    int64_t contextUsed_ = -1, contextSize_ = -1;
    Tokens lastTurn_;
    bool running_ = false;
    std::string stopReason_, error_;
    int turn_ = 0;
    int ignoredUpdates_ = 0;
    std::vector<std::string> ignoredKinds_;
    uint64_t version_ = 0;

    void addChunk(Entry::Type type, const Json &update);
    void applyToolCall(const Json &update, bool announced);
    void takeOptions(const Json &options);
    void ignore(const std::string &kind);
};

// The text a content block shows: text's text, a resource's text, a
// resource_link's name (else uri); "" for an image, audio or anything else.
std::string blockText(const Json &block);

}  // namespace Acp
