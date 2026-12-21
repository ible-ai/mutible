// AcpClient.cpp — see AcpClient.h.
#include "AcpClient.h"

#include "AcpModes.h"

#include <cctype>
#include <cstddef>

namespace Acp {

namespace {

// JSON-RPC's extension error for a request taken back ($/cancel_request).
constexpr int kRequestCancelled = -32800;

// The answer to a permission request whose turn was cancelled.
std::string cancelledAnswer(const Json &requestId) {
    return frame(Json::object(
        {{"jsonrpc", "2.0"},
         {"id", requestId},
         {"result", Json::object({{"outcome", Json::object({{"outcome", "cancelled"}})}})}}));
}

// A word the shell reads back as `s`: bare when it holds only characters
// no shell treats specially, else in single quotes.
std::string quoted(const std::string &s) {
    bool plain = !s.empty();
    for (unsigned char c : s)
        if (!(std::isalnum(c) || c == '/' || c == '.' || c == '_' || c == '-' || c == '+' ||
              c == ':' || c == '@' || c == '%' || c == '=' || c == ','))
            plain = false;
    if (plain) return s;
    std::string out = "'";
    for (char c : s) {
        if (c == '\'') out += "'\\''";
        else out += c;
    }
    return out + "'";
}

bool isUnreserved(unsigned char c) {
    return std::isalnum(c) || c == '-' || c == '.' || c == '_' || c == '~' || c == '/';
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// "b.py", and "src/" for a folder written with its slash.
std::string baseName(const std::string &path) {
    const size_t slash = path.size() > 1 ? path.rfind('/', path.size() - 2) : path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

// "#L10-12", "" without lines.
std::string lineFragment(int first, int last) {
    if (first <= 0) return "";
    return "#L" + std::to_string(first) + "-" + std::to_string(last < first ? first : last);
}

// Capabilities sent as objects ({} for "offered") or booleans.
bool offered(const Json &j) { return j.isObject() || j.asBool(false); }

}  // namespace

// ---- framing

std::vector<std::string> LineSplitter::feed(const char *data, size_t size) {
    std::vector<std::string> lines;
    size_t start = 0;
    for (size_t i = 0; i < size; ++i) {
        if (data[i] != '\n') continue;
        if (skipping_) {
            skipping_ = false;
        } else {
            buf_.append(data + start, i - start);
            if (!buf_.empty() && buf_.back() == '\r') buf_.pop_back();
            if (buf_.size() > max_) ++dropped_;
            else if (!buf_.empty()) lines.push_back(std::move(buf_));
        }
        buf_.clear();
        start = i + 1;
    }
    if (!skipping_) {
        buf_.append(data + start, size - start);
        if (buf_.size() > max_) {
            // Too long already: drop what is held and the rest up to "\n".
            ++dropped_;
            buf_.clear();
            buf_.shrink_to_fit();
            skipping_ = true;
        }
    }
    return lines;
}

std::string LineSplitter::finish() {
    std::string last;
    if (!skipping_) last.swap(buf_);
    if (!last.empty() && last.back() == '\r') last.pop_back();
    buf_.clear();
    skipping_ = false;
    return last;
}

std::string frame(const Json &message) { return message.dump() + "\n"; }

// ---- prompt blocks

std::string fileUri(const std::string &path) {
    static const char hex[] = "0123456789ABCDEF";
    std::string out = "file://";
    for (unsigned char c : path) {
        if (isUnreserved(c)) {
            out += (char)c;
        } else {
            out += '%';
            out += hex[c >> 4];
            out += hex[c & 15];
        }
    }
    return out;
}

std::string pathOfUri(const std::string &uri) {
    if (uri.compare(0, 7, "file://") != 0) return "";
    std::string rest = uri.substr(7);
    // file://localhost/x is /x as well.
    if (rest.compare(0, 9, "localhost") == 0) rest = rest.substr(9);
    const size_t cut = rest.find_first_of("#?");
    if (cut != std::string::npos) rest.resize(cut);
    std::string out;
    for (size_t i = 0; i < rest.size(); ++i) {
        if (rest[i] == '%' && i + 2 < rest.size()) {
            const int hi = hexValue(rest[i + 1]), lo = hexValue(rest[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out += (char)(hi * 16 + lo);
                i += 2;
                continue;
            }
        }
        out += rest[i];
    }
    return out;
}

Json textBlock(const std::string &text) {
    return Json::object({{"type", "text"}, {"text", text}});
}

Json resourceBlock(const std::string &path, const std::string &text,
                   const std::string &mimeType, int firstLine, int lastLine) {
    Json resource = Json::object({{"uri", fileUri(path) + lineFragment(firstLine, lastLine)}});
    if (!mimeType.empty()) resource.set("mimeType", mimeType);
    resource.set("text", text);
    return Json::object({{"type", "resource"}, {"resource", resource}});
}

Json resourceLinkBlock(const std::string &path, int firstLine, int lastLine) {
    std::string uri = fileUri(path), name = baseName(path);
    if (firstLine > 0) {
        if (lastLine < firstLine) lastLine = firstLine;
        uri += lineFragment(firstLine, lastLine);
        name += firstLine == lastLine ? " (line " + std::to_string(firstLine) + ")"
                                      : " (lines " + std::to_string(firstLine) + "-" +
                                            std::to_string(lastLine) + ")";
    }
    return Json::object({{"type", "resource_link"}, {"uri", uri}, {"name", name}});
}

// ---- the program

std::string launchLine(AgentHarness::Kind kind, const std::string &agentCommand,
                       const std::vector<std::string> &extra) {
    const std::vector<std::string> words = AgentHarness::acpArguments(kind);
    if (words.empty()) return "";
    // The program agent.command names, by the harness's one resolution
    // (AgentHarness::programPath, the harness's default program when the line
    // names none). Never a program name written in: an employer's build of
    // agy runs under another name.
    const std::string program = AgentHarness::programPath(kind, agentCommand);
    if (program.empty()) return "";
    std::string line = "exec ";
    if (program.size() > 2 && program[0] == '~' && program[1] == '/')
        line += "~/" + quoted(program.substr(2));
    else
        line += quoted(program);
    for (const std::string &w : words) line += " " + quoted(w);
    for (const std::string &w : extra) line += " " + quoted(w);
    return line;
}

// ---- the client

std::string Permission::optionOfKind(const std::string &kind) const {
    for (const Choice &o : options)
        if (o.description == kind) return o.id;
    return "";
}

Client::Client(std::string clientName, std::string clientVersion)
    : name_(std::move(clientName)), version_(std::move(clientVersion)) {}

std::string Client::request(const std::string &method, Json params, Pending p) {
    const int64_t id = nextId_++;
    p.method = method;
    pending_[id] = p;
    return frame(Json::object(
        {{"jsonrpc", "2.0"}, {"id", id}, {"method", method}, {"params", std::move(params)}}));
}

Conversation &Client::sessionFor(const std::string &sessionId, const std::string &cwd) {
    auto it = sessions_.find(sessionId);
    if (it != sessions_.end()) return *it->second;
    auto made = std::make_unique<Conversation>(sessionId, cwd);
    Conversation &c = *made;
    sessions_[sessionId] = std::move(made);
    return c;
}

const Conversation *Client::session(const std::string &sessionId) const {
    auto it = sessions_.find(sessionId);
    return it == sessions_.end() ? nullptr : it->second.get();
}

std::vector<std::string> Client::sessionIds() const {
    std::vector<std::string> ids;
    for (const auto &kv : sessions_) ids.push_back(kv.first);
    return ids;
}

const Permission *Client::permission(const Json &requestId) const {
    for (const Permission &p : permissions_)
        if (p.requestId == requestId) return &p;
    return nullptr;
}

std::string Client::initialize() {
    Json info = Json::object({{"name", name_}});
    if (!version_.empty()) info.set("version", version_);
    const Json fs = Json::object({{"readTextFile", false}, {"writeTextFile", false}});
    return request("initialize",
                   Json::object({{"protocolVersion", kProtocolVersion},
                                 {"clientCapabilities",
                                  Json::object({{"fs", fs}, {"terminal", false}})},
                                 {"clientInfo", info}}),
                   {});
}

std::string Client::newSession(const std::string &cwd, const Json &mcpServers) {
    Pending p;
    p.detail = cwd;
    return request("session/new",
                   Json::object({{"cwd", cwd},
                                 {"mcpServers", mcpServers.isArray() ? mcpServers : Json::array()}}),
                   p);
}

std::string Client::loadSession(const std::string &sessionId, const std::string &cwd,
                                const Json &mcpServers) {
    // The replay comes before the answer, into an empty history.
    sessionFor(sessionId, cwd).clearHistory();
    Pending p;
    p.sessionId = sessionId;
    return request("session/load",
                   Json::object({{"sessionId", sessionId},
                                 {"cwd", cwd},
                                 {"mcpServers", mcpServers.isArray() ? mcpServers : Json::array()}}),
                   p);
}

std::string Client::resumeSession(const std::string &sessionId, const std::string &cwd,
                                  const Json &mcpServers) {
    sessionFor(sessionId, cwd);
    Pending p;
    p.sessionId = sessionId;
    return request("session/resume",
                   Json::object({{"sessionId", sessionId},
                                 {"cwd", cwd},
                                 {"mcpServers", mcpServers.isArray() ? mcpServers : Json::array()}}),
                   p);
}

std::string Client::listSessions(const std::string &cwd, const std::string &cursor) {
    Json params = Json::object();
    if (!cwd.empty()) params.set("cwd", cwd);
    if (!cursor.empty()) params.set("cursor", cursor);
    return request("session/list", std::move(params), {});
}

std::string Client::prompt(const std::string &sessionId, const Json &blocks) {
    auto it = sessions_.find(sessionId);
    if (it == sessions_.end() || it->second->running() || !blocks.isArray() || !blocks.size())
        return "";
    it->second->addPrompt(blocks);
    cancelling_.erase(sessionId);
    Pending p;
    p.sessionId = sessionId;
    return request("session/prompt", Json::object({{"sessionId", sessionId}, {"prompt", blocks}}),
                   p);
}

std::vector<std::string> Client::cancel(const std::string &sessionId) {
    std::vector<std::string> lines;
    const Conversation *c = session(sessionId);
    if (!c || !c->running()) return lines;
    lines.push_back(frame(Json::object({{"jsonrpc", "2.0"},
                                        {"method", "session/cancel"},
                                        {"params", Json::object({{"sessionId", sessionId}})}})));
    cancelling_.insert(sessionId);
    for (auto it = permissions_.begin(); it != permissions_.end();) {
        if (it->sessionId != sessionId) {
            ++it;
            continue;
        }
        lines.push_back(cancelledAnswer(it->requestId));
        it = permissions_.erase(it);
    }
    return lines;
}

std::string Client::setMode(const std::string &sessionId, const std::string &modeId) {
    Pending p;
    p.sessionId = sessionId;
    p.detail = modeId;
    return request("session/set_mode",
                   Json::object({{"sessionId", sessionId}, {"modeId", modeId}}), p);
}

std::string Client::setModel(const std::string &sessionId, const std::string &modelId) {
    Pending p;
    p.sessionId = sessionId;
    p.detail = modelId;
    return request("session/set_model",
                   Json::object({{"sessionId", sessionId}, {"modelId", modelId}}), p);
}

std::string Client::setConfigOption(const std::string &sessionId, const std::string &configId,
                                    const std::string &value) {
    Pending p;
    p.sessionId = sessionId;
    p.detail = configId;
    return request("session/set_config_option",
                   Json::object({{"sessionId", sessionId}, {"configId", configId},
                                 {"value", value}}),
                   p);
}

std::string Client::answerPermission(const Json &requestId, const std::string &optionId) {
    for (size_t i = 0; i < permissions_.size(); ++i)
        if (permissions_[i].requestId == requestId) return answerAt(i, optionId);
    return "";
}

std::string Client::answerPermission(uint64_t number, const std::string &optionId) {
    for (size_t i = 0; i < permissions_.size(); ++i)
        if (permissions_[i].number == number) return answerAt(i, optionId);
    return "";
}

std::string Client::answerAt(size_t index, const std::string &optionId) {
    bool known = false;
    for (const Choice &o : permissions_[index].options) known = known || o.id == optionId;
    if (!known) return "";
    const Json requestId = permissions_[index].requestId;
    permissions_.erase(permissions_.begin() + (std::ptrdiff_t)index);
    return frame(Json::object(
        {{"jsonrpc", "2.0"},
         {"id", requestId},
         {"result", Json::object({{"outcome", Json::object({{"outcome", "selected"},
                                                           {"optionId", optionId}})}})}}));
}

void Client::dropPermissions(const std::string &sessionId) {
    for (auto it = permissions_.begin(); it != permissions_.end();)
        it = it->sessionId == sessionId ? permissions_.erase(it) : it + 1;
}

Received Client::receive(const std::string &line) {
    Received out;
    Json msg;
    if (!Json::parse(line, msg) || !msg.isObject()) {
        // Not JSON (an agent's stray log line on stdout) or not a message.
        ++malformed_;
        out.ignored = true;
        return out;
    }
    const bool hasMethod = msg["method"].isString();
    const bool hasId = msg.has("id") && !msg["id"].isNull();
    if (hasMethod && hasId) {
        agentRequest(msg, out);
    } else if (hasMethod) {
        const std::string method = msg["method"].asString();
        if (method == "session/update") {
            const std::string sid = msg["params"]["sessionId"].asString();
            if (sid.empty()) {
                ++malformed_;
                out.ignored = true;
                return out;
            }
            const Json &update = msg["params"]["update"];
            if (update["sessionUpdate"].asString() == "current_mode_update")
                for (auto &kv : pending_)
                    if (kv.second.method == "session/set_mode" && kv.second.sessionId == sid)
                        kv.second.reported = update["currentModeId"].asString();
            if (sessionFor(sid).apply(update))
                out.events.push_back({Event::Type::Updated, sid, "", "", Json()});
            else
                out.ignored = true;
        } else if (method == "$/cancel_request") {
            // The agent takes back a request of its own.
            const Json &id = msg["params"]["requestId"];
            out.ignored = true;
            for (auto it = permissions_.begin(); it != permissions_.end(); ++it) {
                if (id.isNull() || it->requestId != id) continue;
                const std::string sid = it->sessionId;
                permissions_.erase(it);
                out.send.push_back(frame(Json::object(
                    {{"jsonrpc", "2.0"},
                     {"id", id},
                     {"error", Json::object({{"code", kRequestCancelled},
                                             {"message", "Request cancelled"}})}})));
                out.events.push_back({Event::Type::Updated, sid, "", "", Json()});
                out.ignored = false;
                break;
            }
        } else {
            // A notification mutible does not know (an extension's "_x/y"):
            // nothing is owed.
            out.ignored = true;
        }
    } else if (hasId && (msg.has("result") || msg.has("error"))) {
        answered(msg, out);
    } else {
        ++malformed_;
        out.ignored = true;
    }
    return out;
}

void Client::answered(const Json &msg, Received &out) {
    const Json &id = msg["id"];
    auto it = id.isNumber() ? pending_.find(id.asInt()) : pending_.end();
    if (it == pending_.end()) {
        ++unmatched_;
        out.ignored = true;
        return;
    }
    const Pending p = it->second;
    // Every event of an answer says which request it was.
    struct Stamp {
        Received &out;
        int64_t request;
        ~Stamp() {
            for (Event &e : out.events) e.request = request;
        }
    } stamp{out, it->first};
    pending_.erase(it);
    const Json &result = msg["result"];
    if (msg.has("error")) {
        const Json &err = msg["error"];
        std::string message = err["message"].asString();
        if (message.empty()) message = "error " + std::to_string(err["code"].asInt());
        if (p.method == "session/prompt") {
            auto s = sessions_.find(p.sessionId);
            if (s != sessions_.end()) s->second->endTurn("", Json(), message);
            dropPermissions(p.sessionId);
            cancelling_.erase(p.sessionId);
            out.events.push_back({Event::Type::TurnEnded, p.sessionId, p.method, "", Json()});
        }
        out.events.push_back({Event::Type::Failed, p.sessionId, p.method, message, Json(),
                              err["code"].asInt()});
        return;
    }
    if (p.method == "initialize") {
        agent_ = AgentInfo();
        agent_.protocolVersion = (int)result["protocolVersion"].asInt();
        if (agent_.protocolVersion != kProtocolVersion) {
            // The schema: the agent answers the version it speaks; one we do
            // not is the end of it.
            out.events.push_back({Event::Type::Failed, "", p.method,
                                  "the agent speaks ACP version " +
                                      std::to_string(agent_.protocolVersion) +
                                      ", not version " + std::to_string(kProtocolVersion),
                                  Json()});
            return;
        }
        const Json &caps = result["agentCapabilities"];
        agent_.loadSession = caps["loadSession"].asBool(false);
        const Json &prompt = caps["promptCapabilities"];
        agent_.image = prompt["image"].asBool(false);
        agent_.audio = prompt["audio"].asBool(false);
        agent_.embeddedContext = prompt["embeddedContext"].asBool(false);
        const Json &sc = caps["sessionCapabilities"];
        agent_.listSessions = offered(sc["list"]);
        agent_.resumeSession = offered(sc["resume"]);
        agent_.closeSession = offered(sc["close"]);
        agent_.forkSession = offered(sc["fork"]);
        if (offered(sc["load"])) agent_.loadSession = true;
        agent_.mcpHttp = caps["mcpCapabilities"]["http"].asBool(false);
        agent_.mcpSse = caps["mcpCapabilities"]["sse"].asBool(false);
        const Json &info = result["agentInfo"];
        agent_.name = info["name"].asString();
        agent_.title = info["title"].asString();
        agent_.version = info["version"].asString();
        for (const Json &m : result["authMethods"].elements())
            if (!m["id"].asString().empty())
                agent_.authMethods.push_back({m["id"].asString(), m["name"].asString(),
                                              m["description"].asString()});
        initialized_ = true;
        out.events.push_back({Event::Type::Initialized, "", p.method, "", Json()});
    } else if (p.method == "session/new") {
        const std::string sid = result["sessionId"].asString();
        if (sid.empty()) {
            out.events.push_back(
                {Event::Type::Failed, "", p.method, "the agent gave no session id", Json()});
            return;
        }
        sessionFor(sid, p.detail).applySetup(result);
        out.events.push_back({Event::Type::SessionReady, sid, p.method, "", Json()});
    } else if (p.method == "session/load" || p.method == "session/resume") {
        sessionFor(p.sessionId).applySetup(result);
        out.events.push_back({Event::Type::SessionReady, p.sessionId, p.method, "", Json()});
    } else if (p.method == "session/list") {
        listed_.clear();
        for (const Json &s : result["sessions"].elements()) {
            if (s["sessionId"].asString().empty()) continue;
            listed_.push_back({s["sessionId"].asString(), s["cwd"].asString(),
                               s["title"].asString(), s["updatedAt"].asString()});
        }
        listCursor_ = result["nextCursor"].asString();
        out.events.push_back({Event::Type::SessionsListed, "", p.method, "", Json()});
    } else if (p.method == "session/prompt") {
        auto s = sessions_.find(p.sessionId);
        const std::string stop = result["stopReason"].asString();
        if (s != sessions_.end()) s->second->endTurn(stop, result["usage"]);
        dropPermissions(p.sessionId);
        cancelling_.erase(p.sessionId);
        out.events.push_back({Event::Type::TurnEnded, p.sessionId, p.method, stop, Json()});
    } else {
        auto s = sessions_.find(p.sessionId);
        if (s != sessions_.end()) {
            if (p.method == "session/set_mode") {
                bool careful = false;
                for (const Choice &m : s->second->modes())
                    if (m.id == p.reported) careful = !modeAsks(m);
                s->second->setCurrentMode(careful ? p.reported : p.detail);
            }
            else if (p.method == "session/set_model") s->second->setCurrentModel(p.detail);
            else if (p.method == "session/set_config_option" &&
                     result["configOptions"].isArray())
                s->second->setConfigOptions(result["configOptions"]);
        }
        out.events.push_back({Event::Type::Answered, p.sessionId, p.method, p.detail, Json()});
    }
}

void Client::agentRequest(const Json &msg, Received &out) {
    const std::string method = msg["method"].asString();
    const Json &id = msg["id"];
    const Json &params = msg["params"];
    if (method == "session/request_permission" && params["sessionId"].isString() &&
        params["toolCall"].isObject() && params["options"].size() > 0) {
        Permission p;
        p.requestId = id;
        p.sessionId = params["sessionId"].asString();
        const Json &tc = params["toolCall"];
        p.toolCallId = tc["toolCallId"].asString();
        // The request's view of the call, as an update: the pane shows the
        // call waiting, with the request's diff.
        Json update = tc;
        update.set("sessionUpdate", "tool_call_update");
        Conversation &c = sessionFor(p.sessionId);
        c.apply(update);
        if (const ToolCall *t = c.tool(p.toolCallId)) p.toolCall = *t;
        for (const Json &o : params["options"].elements())
            if (!o["optionId"].asString().empty())
                p.options.push_back(
                    {o["optionId"].asString(), o["name"].asString(), o["kind"].asString()});
        if (!p.options.empty() && cancelling_.count(p.sessionId)) {
            // It crossed our session/cancel: cancelled, as those waiting were.
            out.send.push_back(cancelledAnswer(id));
            return;
        }
        if (!p.options.empty()) {
            // Another under an id still waiting replaces it.
            for (auto it = permissions_.begin(); it != permissions_.end();)
                it = it->requestId == id ? permissions_.erase(it) : it + 1;
            p.number = nextPermission_++;
            permissions_.push_back(p);
            out.events.push_back({Event::Type::PermissionAsked, p.sessionId, method, "", id});
            return;
        }
    }
    // fs/*, terminal/* (never offered) and anything else: "method not
    // found", so the agent carries on its own way rather than waiting.
    std::string message = "Method not found";
    if (method == "session/request_permission") message = "Invalid params";
    out.send.push_back(frame(Json::object(
        {{"jsonrpc", "2.0"},
         {"id", id},
         {"error", Json::object({{"code", method == "session/request_permission" ? -32602 : -32601},
                                 {"message", message}})}})));
    out.ignored = true;
}

std::vector<Event> Client::agentExited(const std::string &why) {
    std::vector<Event> events;
    for (auto &kv : sessions_) {
        if (!kv.second->running()) continue;
        kv.second->endTurn("", Json(), why);
        events.push_back({Event::Type::TurnEnded, kv.first, "session/prompt", "", Json()});
    }
    for (const auto &kv : pending_)
        if (kv.second.method != "session/prompt")
            events.push_back({Event::Type::Failed, kv.second.sessionId, kv.second.method, why,
                              Json()});
    pending_.clear();
    permissions_.clear();
    cancelling_.clear();
    initialized_ = false;
    return events;
}

}  // namespace Acp
