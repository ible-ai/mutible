// AcpConversation.cpp — see AcpConversation.h.
#include "AcpConversation.h"

#include "LineDiff.h"
#include "Text.h"

#include <algorithm>
#include <cctype>

namespace Acp {

namespace {

struct Word {
    const char *word;
    int value;
};

const Word kStatuses[] = {
    {"pending", (int)ToolStatus::Pending},
    {"in_progress", (int)ToolStatus::InProgress},
    {"completed", (int)ToolStatus::Completed},
    {"failed", (int)ToolStatus::Failed},
};

const Word kKinds[] = {
    {"read", (int)ToolKind::Read},       {"edit", (int)ToolKind::Edit},
    {"delete", (int)ToolKind::Delete},   {"move", (int)ToolKind::Move},
    {"search", (int)ToolKind::Search},   {"execute", (int)ToolKind::Execute},
    {"think", (int)ToolKind::Think},     {"fetch", (int)ToolKind::Fetch},
    {"switch_mode", (int)ToolKind::SwitchMode}, {"other", (int)ToolKind::Other},
};

std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

// A member by any of `names`, any case (agy writes CommandLine, others
// command).
const Json *memberAnyCase(const Json &object, std::initializer_list<const char *> names) {
    if (!object.isObject()) return nullptr;
    for (const char *name : names) {
        const std::string want = lower(name);
        for (const auto &kv : object.items())
            if (lower(kv.first) == want) return &kv.second;
    }
    return nullptr;
}

std::vector<Choice> choicesFrom(const Json &list, const char *idKey) {
    std::vector<Choice> out;
    for (const Json &j : list.elements()) {
        if (!j.isObject()) continue;
        Choice c;
        c.id = j[idKey].asString();
        c.name = j["name"].asString();
        c.description = j["description"].asString();
        if (c.name.empty()) c.name = c.id;
        if (!c.id.empty()) out.push_back(std::move(c));
    }
    return out;
}

std::vector<ConfigOption> configOptionsFrom(const Json &list) {
    std::vector<ConfigOption> out;
    for (const Json &j : list.elements()) {
        if (!j.isObject() || j["id"].asString().empty()) continue;
        ConfigOption o;
        o.id = j["id"].asString();
        o.name = j["name"].asString();
        o.category = j["category"].asString();
        o.type = j["type"].asString();
        // A select's value is a string; anything else is kept as its JSON.
        const Json &cur = j["currentValue"];
        o.current = cur.isString() ? cur.asString() : (cur.isNull() ? "" : cur.dump());
        o.options = choicesFrom(j["options"], "value");
        out.push_back(std::move(o));
    }
    return out;
}

int64_t lineCount(const std::string &s) {
    return std::count(s.begin(), s.end(), '\n') + (!s.empty() && s.back() != '\n');
}

// Counted once, as the change arrives: a whole file twice over is too much
// to compare each time a row is drawn.
void countLines(Diff &d) {
    if (d.oldText.empty() || d.newText.empty()) {
        d.added = lineCount(d.newText);
        d.removed = lineCount(d.oldText);
        return;
    }
    for (const LineDiff::Hunk &h : LineDiff::diff(Model::utf16FromUtf8(d.oldText),
                                                  Model::utf16FromUtf8(d.newText), 40000, 0.05,
                                                  false)) {
        d.added += (int64_t)h.newLines;
        d.removed += (int64_t)h.oldLines;
    }
}

// A user's block that is not its text; false for any other.
bool attachedFrom(const Json &block, Attached &a) {
    const std::string type = block["type"].asString();
    if (type == "resource") {
        a.kind = Attached::Kind::Copy;
        a.uri = block["resource"]["uri"].asString();
    } else if (type == "resource_link" || type == "image") {
        a.kind = type == "image" ? Attached::Kind::Image : Attached::Kind::Link;
        a.uri = block["uri"].asString();
    } else {
        return false;
    }
    return true;
}

ToolContent contentFrom(const Json &item) {
    ToolContent c;
    const std::string type = item["type"].asString();
    if (type == "content") {
        c.type = ToolContent::Type::Text;
        c.text = blockText(item["content"]);
    } else if (type == "diff") {
        c.type = ToolContent::Type::Diff;
        c.diff.path = item["path"].asString();
        c.diff.hasOld = item["oldText"].isString();
        c.diff.oldText = item["oldText"].asString();
        c.diff.newText = item["newText"].asString();
        countLines(c.diff);
    } else if (type == "terminal") {
        c.type = ToolContent::Type::Terminal;
        c.terminalId = item["terminalId"].asString();
    }
    return c;
}

}  // namespace

ToolStatus toolStatusFrom(const std::string &word) {
    for (const Word &w : kStatuses)
        if (word == w.word) return (ToolStatus)w.value;
    return ToolStatus::Pending;
}

const char *toolStatusName(ToolStatus s) {
    for (const Word &w : kStatuses)
        if ((int)s == w.value) return w.word;
    return "pending";
}

ToolKind toolKindFrom(const std::string &word) {
    for (const Word &w : kKinds)
        if (word == w.word) return (ToolKind)w.value;
    return ToolKind::Other;
}

const char *toolKindName(ToolKind k) {
    for (const Word &w : kKinds)
        if ((int)k == w.value) return w.word;
    return "other";
}

std::string blockText(const Json &block) {
    const std::string type = block["type"].asString();
    if (type == "text") return block["text"].asString();
    if (type == "resource") return block["resource"]["text"].asString();
    if (type == "resource_link") {
        const std::string name = block["name"].asString();
        return name.empty() ? block["uri"].asString() : name;
    }
    return "";
}

Tokens Tokens::from(const Json &usage) {
    Tokens t;
    auto read = [&](const char *key, int64_t &into) {
        if (usage[key].isNumber()) into = usage[key].asInt();
    };
    read("inputTokens", t.input);
    read("outputTokens", t.output);
    read("cachedReadTokens", t.cachedRead);
    read("cachedWriteTokens", t.cachedWrite);
    read("thoughtTokens", t.thought);
    read("totalTokens", t.total);
    return t;
}

const Diff *ToolCall::diff() const {
    for (const ToolContent &c : content)
        if (c.type == ToolContent::Type::Diff) return &c.diff;
    return nullptr;
}

std::string ToolCall::text() const {
    std::string out;
    for (const ToolContent &c : content) {
        if (c.type != ToolContent::Type::Text) continue;
        if (!out.empty()) out += "\n";
        out += c.text;
    }
    return out;
}

std::string ToolCall::command() const {
    const Json *c = memberAnyCase(rawInput, {"command", "cmd", "commandLine"});
    if (!c) return "";
    if (c->isString()) return c->asString();
    // ["ls", "-l"]: the words joined, as a reader would see them.
    std::string out;
    for (const Json &w : c->elements()) {
        if (!w.isString()) continue;
        if (!out.empty()) out += " ";
        out += w.asString();
    }
    return out;
}

Conversation::Conversation(std::string sessionId, std::string cwd)
    : sessionId_(std::move(sessionId)), cwd_(std::move(cwd)) {}

const ToolCall *Conversation::tool(const std::string &toolCallId) const {
    auto it = toolIndex_.find(toolCallId);
    return it == toolIndex_.end() ? nullptr : &tools_[it->second];
}

const ConfigOption *Conversation::configOption(const std::string &id) const {
    for (const ConfigOption &o : configOptions_)
        if (o.id == id) return &o;
    return nullptr;
}

void Conversation::ignore(const std::string &kind) {
    ++ignoredUpdates_;
    if (std::find(ignoredKinds_.begin(), ignoredKinds_.end(), kind) == ignoredKinds_.end())
        ignoredKinds_.push_back(kind);
}

bool Conversation::apply(const Json &update) {
    if (!update.isObject()) {
        ignore("(not an object)");
        return false;
    }
    const std::string kind = update["sessionUpdate"].asString();
    if (kind == "user_message_chunk") {
        addChunk(Entry::Type::User, update);
    } else if (kind == "agent_message_chunk") {
        addChunk(Entry::Type::Agent, update);
    } else if (kind == "agent_thought_chunk") {
        addChunk(Entry::Type::Thought, update);
    } else if (kind == "tool_call") {
        applyToolCall(update, true);
    } else if (kind == "tool_call_update") {
        applyToolCall(update, false);
    } else if (kind == "plan") {
        // The whole plan every time.
        plan_.clear();
        planTurn_ = turn_;
        for (const Json &e : update["entries"].elements())
            plan_.push_back({e["content"].asString(), e["priority"].asString(),
                             e["status"].asString()});
    } else if (kind == "available_commands_update") {
        commands_.clear();
        for (const Json &c : update["availableCommands"].elements()) {
            if (c["name"].asString().empty()) continue;
            commands_.push_back({c["name"].asString(), c["description"].asString(),
                                 c["input"]["hint"].asString()});
        }
    } else if (kind == "current_mode_update") {
        currentMode_ = update["currentModeId"].asString();
    } else if (kind == "config_option_update") {
        takeOptions(update["configOptions"]);
    } else if (kind == "session_info_update") {
        // Each field present replaces; a null title clears it.
        if (update.has("title")) title_ = update["title"].asString();
        if (update.has("updatedAt")) updatedAt_ = update["updatedAt"].asString();
    } else if (kind == "usage_update") {
        if (update["used"].isNumber()) contextUsed_ = update["used"].asInt();
        if (update["size"].isNumber()) contextSize_ = update["size"].asInt();
    } else {
        ignore(kind.empty() ? "(no sessionUpdate)" : kind);
        return false;
    }
    ++version_;
    return true;
}

void Conversation::addChunk(Entry::Type type, const Json &update) {
    const Json &block = update["content"];
    const std::string id = update["messageId"].asString();
    // A user chunk opens a turn unless it continues the user entry just
    // before it (session/load replays a prompt in one or more chunks).
    const bool continuesUser = type == Entry::Type::User && !entries_.empty() &&
                               entries_.back().type == Entry::Type::User &&
                               entries_.back().messageId == id;
    if (type == Entry::Type::User && !continuesUser) ++turn_;

    Entry *into = nullptr;
    if (!id.empty()) {
        // The same id within this turn: agy's ids ("step-3") come again in
        // later turns.
        for (auto it = entries_.rbegin(); it != entries_.rend() && it->turn == turn_; ++it)
            if (it->type == type && it->messageId == id) {
                into = &*it;
                break;
            }
    } else if (!entries_.empty() && entries_.back().type == type &&
               entries_.back().messageId.empty() && entries_.back().turn == turn_) {
        into = &entries_.back();
    }
    if (!into) {
        Entry e;
        e.type = type;
        e.turn = turn_;
        e.messageId = id;
        entries_.push_back(std::move(e));
        into = &entries_.back();
    }
    into->version = version_ + 1;
    Attached attached;
    if (type == Entry::Type::User && attachedFrom(block, attached)) {
        into->attachments.push_back(std::move(attached));
    } else {
        into->text += blockText(block);
    }
}

void Conversation::applyToolCall(const Json &u, bool announced) {
    const std::string id = u["toolCallId"].asString();
    if (id.empty()) {
        ignore(announced ? "tool_call (no toolCallId)" : "tool_call_update (no toolCallId)");
        return;
    }
    auto found = toolIndex_.find(id);
    ToolCall *t;
    if (found == toolIndex_.end()) {
        // New, or an update for a call never announced (the schema lets a
        // client show it): either way an entry of its own.
        toolIndex_[id] = tools_.size();
        tools_.push_back(ToolCall());
        t = &tools_.back();
        t->id = id;
        Entry e;
        e.type = Entry::Type::Tool;
        e.turn = turn_;
        e.toolCallId = id;
        entries_.push_back(std::move(e));
    } else {
        t = &tools_[found->second];
        ++t->updates;
    }
    t->version = version_ + 1;
    // Every field sent replaces the one held; those not sent stay.
    if (u.has("title")) t->title = u["title"].asString();
    if (u.has("name")) t->name = u["name"].asString();
    if (u.has("kind")) t->kind = toolKindFrom(u["kind"].asString());
    if (u.has("status")) t->status = toolStatusFrom(u["status"].asString());
    if (u.has("rawInput")) t->rawInput = u["rawInput"];
    else if (u.has("args") && t->rawInput.isNull()) t->rawInput = u["args"];
    if (u.has("rawOutput")) t->rawOutput = u["rawOutput"];
    if (u.has("locations")) {
        t->locations.clear();
        for (const Json &l : u["locations"].elements()) {
            if (!l.isObject()) continue;
            Location loc;
            loc.path = l["path"].asString();
            if (l["line"].isNumber()) loc.line = l["line"].asInt();
            t->locations.push_back(std::move(loc));
        }
    }
    if (u.has("content")) {
        t->content.clear();
        for (const Json &c : u["content"].elements())
            if (c.isObject()) t->content.push_back(contentFrom(c));
    }
}

void Conversation::applySetup(const Json &result) {
    const Json &modes = result["modes"];
    if (modes.isObject()) {
        modes_ = choicesFrom(modes["availableModes"], "id");
        currentMode_ = modes["currentModeId"].asString();
    }
    const Json &models = result["models"];
    if (models.isObject()) {
        models_ = choicesFrom(models["availableModels"], "modelId");
        currentModel_ = models["currentModelId"].asString();
    }
    if (result["configOptions"].isArray()) takeOptions(result["configOptions"]);
    ++version_;
}

void Conversation::addPrompt(const Json &blocks) {
    ++turn_;
    Entry e;
    e.type = Entry::Type::User;
    e.turn = turn_;
    for (const Json &b : blocks.elements()) {
        Attached attached;
        if (b["type"].asString() == "text") e.text += b["text"].asString();
        else if (attachedFrom(b, attached)) e.attachments.push_back(std::move(attached));
    }
    e.version = version_ + 1;
    entries_.push_back(std::move(e));
    running_ = true;
    stopReason_.clear();
    error_.clear();
    ++version_;
}

void Conversation::endTurn(const std::string &stopReason, const Json &usage,
                           const std::string &error) {
    running_ = false;
    stopReason_ = stopReason;
    error_ = error;
    if (usage.isObject()) lastTurn_ = Tokens::from(usage);
    ++version_;
}

void Conversation::clearHistory() {
    entries_.clear();
    tools_.clear();
    toolIndex_.clear();
    plan_.clear();
    planTurn_ = 0;
    turn_ = 0;
    ++version_;
}

void Conversation::setCurrentMode(const std::string &id) {
    currentMode_ = id;
    ++version_;
}

void Conversation::setCurrentModel(const std::string &id) {
    currentModel_ = id;
    ++version_;
}

void Conversation::setConfigOptions(const Json &options) {
    takeOptions(options);
    ++version_;
}

// The whole list each time. An agent that offers its modes both ways (agy)
// says which is on in both, and this may be the only word of a change.
void Conversation::takeOptions(const Json &options) {
    configOptions_ = configOptionsFrom(options);
    for (const ConfigOption &o : configOptions_) {
        if (o.category != "mode") continue;
        for (const Choice &m : modes_)
            if (m.id == o.current) currentMode_ = o.current;
    }
}

}  // namespace Acp
