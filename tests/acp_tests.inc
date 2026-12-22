// acp_tests.inc — the `acp:*` groups of run_tests.cpp (AcpClient.h,
// AcpConversation.h: the client side of the Agent Client Protocol).
// Included after antigravity_review_tests.inc, whose fixture reader it uses.
//
// Every recorded `agy acp` session in tests/fixtures/antigravity (acp/*,
// hooks/*-acp; one JSON object a line, {"t", "dir": "c2a" | "a2c" | "note",
// "msg"}) is replayed through Acp::Client: each line the probe sent is made
// again with the client's own calls and must equal what was sent (agy
// accepted those), and each line agy sent is received. Then the
// conversation the client built is checked against what the run did.
// cancel-config-list and load-resume were recorded for this change
// (2026-12-21, agy 1.6.1, `agy acp --sandbox --gemini-dir <scratch>`):
// set_config_option, set_model, a turn cancelled at its permission request,
// one cancelled while it wrote, session/list; then in a new process
// session/load (the history replayed) and session/resume.

#include "AcpClient.h"
#include "AcpContext.h"
#include "AcpModes.h"

#include <deque>

namespace {

struct AcpReplay {
    Acp::Client client{"mutible-probe", "0.1"};
    std::vector<Acp::Event> events;
    std::vector<std::string> mismatches;   // what differed, for the failure's note
    int sent = 0, received = 0;
    std::vector<Json> answeredByClient;    // lines receive() said to send at once
    std::string sessionId;                 // the first session made or loaded

    size_t count(Acp::Event::Type t) const {
        size_t n = 0;
        for (const Acp::Event &e : events) n += e.type == t;
        return n;
    }
};

// The lines the client's own calls make for a message the probe sent.
std::vector<std::string> acpMake(Acp::Client &c, const Json &m) {
    const std::string method = m["method"].asString();
    const Json &p = m["params"];
    if (method == "initialize") return {c.initialize()};
    if (method == "session/new") return {c.newSession(p["cwd"].asString(), p["mcpServers"])};
    if (method == "session/load")
        return {c.loadSession(p["sessionId"].asString(), p["cwd"].asString(), p["mcpServers"])};
    if (method == "session/resume")
        return {c.resumeSession(p["sessionId"].asString(), p["cwd"].asString(), p["mcpServers"])};
    if (method == "session/list")
        return {c.listSessions(p["cwd"].asString(), p["cursor"].asString())};
    if (method == "session/prompt") return {c.prompt(p["sessionId"].asString(), p["prompt"])};
    if (method == "session/set_mode")
        return {c.setMode(p["sessionId"].asString(), p["modeId"].asString())};
    if (method == "session/set_model")
        return {c.setModel(p["sessionId"].asString(), p["modelId"].asString())};
    if (method == "session/set_config_option")
        return {c.setConfigOption(p["sessionId"].asString(), p["configId"].asString(),
                                  p["value"].asString())};
    if (method == "session/cancel") return c.cancel(p["sessionId"].asString());
    if (method.empty() && m["result"]["outcome"]["outcome"].asString() == "selected")
        return {c.answerPermission(m["id"], m["result"]["outcome"]["optionId"].asString())};
    return {};
}

AcpReplay acpReplay(const std::string &name) {
    AcpReplay r;
    std::deque<std::string> made;   // lines made but not yet matched to the record
    for (const Json &row : agyReviewFixture(name)) {
        const std::string dir = row["dir"].asString();
        const Json &m = row["msg"];
        if (dir == "a2c") {
            ++r.received;
            Acp::Received got = r.client.receive(m.dump());
            for (const std::string &line : got.send) {
                Json j;
                Json::parse(line, j);
                r.answeredByClient.push_back(j);
            }
            for (Acp::Event &e : got.events) {
                if (e.type == Acp::Event::Type::SessionReady && r.sessionId.empty())
                    r.sessionId = e.sessionId;
                r.events.push_back(std::move(e));
            }
        } else if (dir == "c2a") {
            ++r.sent;
            if (made.empty())
                for (const std::string &line : acpMake(r.client, m)) made.push_back(line);
            if (made.empty()) {
                r.mismatches.push_back("nothing made for " + m.dump().substr(0, 120));
                continue;
            }
            const std::string line = made.front();
            made.pop_front();
            Json j;
            if (line.empty() || line.back() != '\n' || !Json::parse(line, j)) {
                r.mismatches.push_back("not a framed line: " + line.substr(0, 120));
                continue;
            }
            // initialize's capabilities differ between the recordings (the
            // first offered fs); the rest must be exactly what agy was sent.
            const bool same = m["method"].asString() == "initialize"
                                  ? j["method"] == m["method"] && j["id"] == m["id"] &&
                                        j["params"]["protocolVersion"] ==
                                            m["params"]["protocolVersion"]
                                  : j == m;
            if (!same) r.mismatches.push_back("made " + j.dump().substr(0, 160) + "\n    sent " +
                                              m.dump().substr(0, 160));
        }
    }
    if (!made.empty()) r.mismatches.push_back("made more lines than were sent");
    for (const std::string &s : r.mismatches) std::printf("  [%s] %s\n", name.c_str(), s.c_str());
    return r;
}

// The agent entries' texts of a conversation, in order.
std::vector<std::string> acpTexts(const Acp::Conversation &c, Acp::Entry::Type type) {
    std::vector<std::string> out;
    for (const Acp::Entry &e : c.entries())
        if (e.type == type) out.push_back(e.text);
    return out;
}

// A message's chunks as the recording has them, joined, for a messageId.
std::string acpChunks(const std::string &name, const std::string &kind,
                      const std::string &messageId) {
    std::string text;
    for (const Json &row : agyReviewFixture(name)) {
        const Json &u = row["msg"]["params"]["update"];
        if (row["dir"].asString() == "a2c" && u["sessionUpdate"].asString() == kind &&
            u["messageId"].asString() == messageId)
            text += u["content"]["text"].asString();
    }
    return text;
}

Json acpParse(const std::string &line) {
    Json j;
    Json::parse(line, j);
    return j;
}

std::string acpUpdate(const std::string &sid, const std::string &update) {
    return "{\"jsonrpc\":\"2.0\",\"method\":\"session/update\",\"params\":{\"sessionId\":\"" + sid +
           "\",\"update\":" + update + "}}";
}

}  // namespace

static void testAcp() {
    using namespace Acp;
    using T = Event::Type;

    GROUP("acp:framing");
    {
        LineSplitter s;
        auto a = s.feed("{\"a\":1}\n{\"b\"", 12);
        CHECK(a.size() == 1 && a[0] == "{\"a\":1}");
        CHECK(s.pending() == 4);
        const std::string rest = ":2}\r\n\n\n{\"c\":3}";
        auto b = s.feed(rest.data(), rest.size());
        CHECK(b.size() == 1 && b[0] == "{\"b\":2}");   // \r dropped, empty lines left out
        CHECK(s.finish() == "{\"c\":3}");
        CHECK(s.pending() == 0 && s.finish().empty());
        // A line over the limit is dropped whole, across feeds; the next is kept.
        LineSplitter small(8);
        auto c = small.feed("0123456789", 10);
        CHECK(c.empty() && small.dropped() == 1 && small.pending() == 0);
        auto d = small.feed("abc\nshort\n", 10);
        CHECK(d.size() == 1 && d[0] == "short" && small.dropped() == 1);
        auto e = small.feed("123456789\nok\n", 13);
        CHECK(e.size() == 1 && e[0] == "ok" && small.dropped() == 2);
        // Byte at a time.
        LineSplitter one;
        std::vector<std::string> lines;
        const std::string text = "{\"x\":\"a\\nb\"}\n[1]\n";
        for (char ch : text)
            for (std::string &l : one.feed(&ch, 1)) lines.push_back(l);
        CHECK(lines.size() == 2 && lines[0] == "{\"x\":\"a\\nb\"}" && lines[1] == "[1]");
        // frame: one line, newlines inside strings escaped.
        const std::string f = frame(Json::object({{"t", "a\nb"}}));
        CHECK(f == "{\"t\":\"a\\nb\"}\n");
    }

    GROUP("acp:uri");
    {
        CHECK(fileUri("/private/tmp/agy-probe/work/a.py") == "file:///private/tmp/agy-probe/work/a.py");
        CHECK(fileUri("/a b/c#d%e.txt") == "file:///a%20b/c%23d%25e.txt");
        CHECK(fileUri("/r\xC3\xA9sum\xC3\xA9.md") == "file:///r%C3%A9sum%C3%A9.md");
        CHECK(pathOfUri("file:///a%20b/c%23d%25e.txt") == "/a b/c#d%e.txt");
        CHECK(pathOfUri("file:///x/b.py#L10-12") == "/x/b.py");
        CHECK(pathOfUri("file://localhost/x/y") == "/x/y");
        CHECK(pathOfUri("https://example.com/x").empty());
        CHECK(pathOfUri("file:///bad%2") == "/bad%2");
        // The blocks agy was sent (attach-deny-run), made again.
        const auto rows = agyReviewFixture("acp/attach-deny-run.jsonl");
        Json sent;
        for (const Json &row : rows)
            if (row["msg"]["method"].asString() == "session/prompt") {
                sent = row["msg"]["params"]["prompt"];
                break;
            }
        CHECK(sent.size() == 3);
        CHECK(resourceBlock("/private/tmp/agy-probe/work/a.py",
                            sent[1]["resource"]["text"].asString(), "text/x-python") == sent[1]);
        CHECK(resourceLinkBlock("/private/tmp/agy-probe/work/b.py", 10, 12) == sent[2]);
        CHECK(textBlock(sent[0]["text"].asString()) == sent[0]);
        const Json one = resourceLinkBlock("/w/c.py", 4, 0);
        CHECK(one["uri"].asString() == "file:///w/c.py#L4-4" &&
              one["name"].asString() == "c.py (line 4)");
        CHECK(resourceLinkBlock("/w/c.py")["uri"].asString() == "file:///w/c.py");
        CHECK(resourceLinkBlock("/w/c.py")["name"].asString() == "c.py");
    }

    GROUP("acp:launch");
    {
        using AgentHarness::Kind;
        // The program agent.command names, never a name written in, and the
        // harness's ACP words after it.
        CHECK(launchLine(Kind::Antigravity, "agy") == "exec agy acp");
        CHECK(launchLine(Kind::Antigravity, "/opt/corp/bin/corp-agent --model x") ==
              "exec /opt/corp/bin/corp-agent acp");
        CHECK(launchLine(Kind::Antigravity, "FOO=1 exec ~/bin/my agent", {"--sandbox"}) ==
              launchLine(Kind::Antigravity, "FOO=1 exec ~/bin/my", {"--sandbox"}));
        CHECK(launchLine(Kind::Antigravity, "~/bin/work-agent", {"--sandbox"}) ==
              "exec ~/bin/work-agent acp --sandbox");
        CHECK(launchLine(Kind::Antigravity, "'/Apps/My Agent/agent'") ==
              "exec '/Apps/My Agent/agent' acp");
        CHECK(launchLine(Kind::Antigravity, "agy", {"--ide-mcp-port", "4711", "it's"}) ==
              "exec agy acp --ide-mcp-port 4711 'it'\\''s'");
        CHECK(launchLine(Kind::ClaudeCode, "claude").empty());   // no ACP server of its own
        CHECK(launchLine(Kind::Antigravity, "") == "exec agy acp");   // the default program
        CHECK(AgentHarness::acpArguments(Kind::Antigravity).size() == 1);
        CHECK(AgentHarness::acpArguments(Kind::ClaudeCode).empty());
        // Through the settings, as the app asks: the harness's default program
        // when agent.command is unset, the user's own program otherwise.
        std::vector<SettingsError> e;
        Settings def = parseSettings("agent.harness = antigravity\n", &e);
        CHECK(launchLine(def.agentKind(), def.agentCommand()) ==
              std::string("exec ") + AgentHarness::defaultProgram(def.agentHarness()) + " acp");
        Settings corp = parseSettings("agent.harness = antigravity\nagent.command = corp-cli\n", &e);
        CHECK(e.empty() && launchLine(corp.agentKind(), corp.agentCommand()) == "exec corp-cli acp");
        Settings claude = parseSettings("", &e);
        CHECK(launchLine(claude.agentKind(), claude.agentCommand()).empty());
    }

    GROUP("acp:requests");
    {
        Client c("mutible", "1.6.37");
        const Json init = acpParse(c.initialize());
        CHECK(init["method"].asString() == "initialize" && init["id"].asInt() == 1);
        CHECK(init["params"]["protocolVersion"].asInt() == 1);
        // Nothing offered: no file system, no terminal.
        CHECK(init["params"]["clientCapabilities"]["fs"]["readTextFile"] == Json(false));
        CHECK(init["params"]["clientCapabilities"]["fs"]["writeTextFile"] == Json(false));
        CHECK(init["params"]["clientCapabilities"]["terminal"] == Json(false));
        CHECK(init["params"]["clientInfo"]["name"].asString() == "mutible");
        CHECK(init["params"]["clientInfo"]["version"].asString() == "1.6.37");
        CHECK(c.waiting() == 1 && !c.initialized());
        // No session, no prompt; no turn, nothing to cancel.
        CHECK(c.prompt("nope", Json::array().push(textBlock("hi"))).empty());
        CHECK(c.cancel("nope").empty());
        const Json list = acpParse(c.listSessions());
        CHECK(list["params"].isObject() && list["params"].size() == 0 && list["id"].asInt() == 2);
        const Json news = acpParse(c.newSession("/w"));
        CHECK(news["params"]["mcpServers"].isArray() && news["params"]["cwd"].asString() == "/w");
        Received r = c.receive("{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":{\"sessionId\":\"s1\"}}");
        CHECK(r.events.size() == 1 && r.events[0].type == T::SessionReady &&
              r.events[0].sessionId == "s1" && r.events[0].method == "session/new");
        CHECK(c.session("s1") && c.session("s1")->cwd() == "/w");
        CHECK(c.prompt("s1", Json::array()).empty());   // an empty prompt
        const std::string p = c.prompt("s1", Json::array().push(textBlock("hi")));
        CHECK(!p.empty() && c.session("s1")->running());
        CHECK(c.prompt("s1", Json::array().push(textBlock("again"))).empty());   // one turn at a time
        const auto cancelled = c.cancel("s1");
        CHECK(cancelled.size() == 1 && acpParse(cancelled[0])["method"].asString() == "session/cancel" &&
              !acpParse(cancelled[0]).has("id"));
    }

    // ---- every recorded session, replayed
    GROUP("acp:replay-read-edit");
    {
        AcpReplay r = acpReplay("acp/read-edit.jsonl");
        CHECK(r.sent == 5 && r.received == 25 && r.mismatches.empty());
        CHECK(r.client.malformed() == 0 && r.client.unmatched() == 0 && r.client.waiting() == 0);
        CHECK(r.answeredByClient.empty());
        const AgentInfo &a = r.client.agent();
        CHECK(r.client.initialized() && a.protocolVersion == 1);
        CHECK(a.name == "Antigravity ACP Server" && a.version == "1.6.1");
        CHECK(a.loadSession && a.listSessions && a.resumeSession && a.closeSession && a.forkSession);
        CHECK(a.image && a.audio && a.embeddedContext && a.mcpHttp && !a.mcpSse);
        CHECK(a.authMethods.size() == 3 && a.authMethods[0].id == "oauth-personal");
        const Conversation *c = r.client.session(r.sessionId);
        CHECK(c != nullptr);
        if (!c) return;
        CHECK(c->ignoredUpdates() == 0 && c->ignoredKinds().empty());
        CHECK(c->title() == "Analyze a.py File Purpose");
        CHECK(c->modes().size() == 4 && c->currentMode() == "default" &&
              c->modes()[1].id == "accept-edits" && c->modes()[3].name == "Plan");
        CHECK(c->models().size() == 8 && c->currentModel() == "gemini-helium-high");
        CHECK(c->configOptions().size() == 3);
        const ConfigOption *model = c->configOption("model");
        CHECK(model && model->category == "model" && model->type == "select" &&
              model->current == "gemini-helium" && model->options.size() == 2);
        CHECK(c->configOption("thought_level") && c->configOption("thought_level")->options.size() == 4);
        CHECK(c->commands().size() > 3 && c->commands()[0].name == "goal");
        CHECK(c->contextSize() == 1048576 && c->contextUsed() == 13299);
        CHECK(!c->running() && c->stopReason() == "end_turn" && c->error().empty() && c->turns() == 2);
        CHECK(c->lastTurnTokens().input == 4681 && c->lastTurnTokens().output == 391 &&
              c->lastTurnTokens().thought == 218 && c->lastTurnTokens().total == 26440);
        // Two turns: the prompt, a read and the answer; the prompt, an edit
        // and the answer.
        std::vector<Entry::Type> shape;
        for (const Entry &e : c->entries()) shape.push_back(e.type);
        const std::vector<Entry::Type> want = {Entry::Type::User, Entry::Type::Tool,
                                               Entry::Type::Agent, Entry::Type::User,
                                               Entry::Type::Tool, Entry::Type::Agent};
        CHECK(shape == want);
        const auto agent = acpTexts(*c, Entry::Type::Agent);
        CHECK(agent.size() == 2 && agent[0] == acpChunks("acp/read-edit.jsonl",
                                                         "agent_message_chunk", "step-3"));
        CHECK(agent.size() == 2 && agent[1] == acpChunks("acp/read-edit.jsonl",
                                                         "agent_message_chunk", "step-7"));
        CHECK(agent.size() == 2 && agent[1].find("Added `sub(a, b)`") == 0);
        CHECK(c->entries()[0].text.find("Read a.py") == 0 && c->entries()[3].turn == 2);
        CHECK(c->tools().size() == 2);
        const ToolCall &read = c->tools()[0];
        CHECK(read.name == "read_file" && read.kind == ToolKind::Read &&
              read.status == ToolStatus::Completed && read.title == "File a.py");
        const ToolCall &edit = c->tools()[1];
        CHECK(edit.name == "edit_file" && edit.kind == ToolKind::Edit &&
              edit.status == ToolStatus::Completed && edit.updates == 4);
        CHECK(edit.locations.size() == 1 && edit.locations[0].path == "/private/tmp/agy-probe/work/a.py");
        CHECK(edit.rawInput["Target"].asString() == "def add(a, b):\n    return a + b");
        // The completed update's diff is the whole file, before and after.
        const Diff *d = edit.diff();
        CHECK(d && d->hasOld && d->oldText == "def add(a, b):\n    return a + b\n" &&
              d->newText == "def add(a, b):\n    return a + b\n\n\ndef sub(a, b):\n    return a - b\n");
        // The permission: asked with the hunk, answered allow, none left.
        CHECK(r.count(T::PermissionAsked) == 1 && r.client.permissions().empty());
        CHECK(r.count(T::TurnEnded) == 2 && r.count(T::Failed) == 0);
    }

    GROUP("acp:permission");
    {
        // read-edit up to the permission request, to look at it waiting.
        Client c("mutible-probe", "0.1");
        const Permission *waiting = nullptr;
        for (const Json &row : agyReviewFixture("acp/read-edit.jsonl")) {
            if (row["dir"].asString() == "c2a") acpMake(c, row["msg"]);
            if (row["dir"].asString() != "a2c") continue;
            Received got = c.receive(row["msg"].dump());
            if (!got.events.empty() && got.events[0].type == T::PermissionAsked) {
                waiting = c.permission(got.events[0].requestId);
                CHECK(got.events[0].requestId == Json("1"));   // agy's ids are strings
                break;
            }
        }
        CHECK(waiting != nullptr);
        if (!waiting) return;
        CHECK(waiting->toolCallId == "call_7517818568595347813" && waiting->options.size() == 2);
        CHECK(waiting->optionOfKind("allow_once") == "allow" &&
              waiting->optionOfKind("reject_once") == "deny" &&
              waiting->optionOfKind("allow_always").empty());
        // The request's diff is the hunk alone, and the conversation shows it
        // waiting with that diff.
        const Diff *hunk = waiting->toolCall.diff();
        CHECK(hunk && hunk->oldText == "def add(a, b):\n    return a + b" &&
              hunk->newText.find("def sub") != std::string::npos);
        const Conversation *s = c.session(waiting->sessionId);
        CHECK(s && s->tool(waiting->toolCallId) &&
              s->tool(waiting->toolCallId)->status == ToolStatus::Pending &&
              s->tool(waiting->toolCallId)->diff() &&
              s->tool(waiting->toolCallId)->diff()->oldText == hunk->oldText);
        const Json id = waiting->requestId;
        CHECK(c.answerPermission(id, "always").empty());   // not one of its options
        CHECK(c.answerPermission(Json("9"), "allow").empty());
        CHECK(c.permissions().size() == 1);
        const Json answer = acpParse(c.answerPermission(id, "deny"));
        CHECK(answer["id"] == Json("1") && !answer.has("method") &&
              answer["result"]["outcome"]["outcome"].asString() == "selected" &&
              answer["result"]["outcome"]["optionId"].asString() == "deny");
        CHECK(c.permissions().empty() && c.answerPermission(id, "allow").empty());
    }

    GROUP("acp:replay-attach-deny-run");
    {
        AcpReplay r = acpReplay("acp/attach-deny-run.jsonl");
        CHECK(r.sent == 9 && r.mismatches.empty());
        CHECK(r.client.malformed() == 0 && r.client.unmatched() == 0 && r.client.waiting() == 0);
        const Conversation *c = r.client.session(r.sessionId);
        CHECK(c != nullptr);
        if (!c) return;
        CHECK(c->ignoredUpdates() == 0 && c->turns() == 4 && !c->running());
        // The first prompt's attachments: the unsaved copy and the line range.
        const Entry &first = c->entries()[0];
        CHECK(first.type == Entry::Type::User && first.attachments.size() == 2 &&
              first.attachments[0].uri == "file:///private/tmp/agy-probe/work/a.py" &&
              first.attachments[1].uri == "file:///private/tmp/agy-probe/work/b.py#L10-12");
        CHECK(c->tools().size() == 5);
        const ToolCall *read = c->tool("call_14675029331092296434");
        CHECK(read && read->rawInput["StartLine"].asInt() == 10 && read->rawInput["EndLine"].asInt() == 12);
        CHECK(read && read->text().find("Showing lines 10-12 of 36") == 0);
        // The new file, denied: failed, with agy's text; no diff kept from
        // the request once the failure replaced the content.
        const ToolCall *write = c->tool("call_16578399118447951240");
        CHECK(write && write->name == "write_file" && write->status == ToolStatus::Failed);
        CHECK(write && write->text().find("user denied permission for write_file") != std::string::npos);
        CHECK(write && write->diff() == nullptr);
        // `ls`, allowed: its command and output.
        const ToolCall *ls = c->tool("call_715658726394639872");
        CHECK(ls && ls->kind == ToolKind::Execute && ls->command() == "ls" &&
              ls->status == ToolStatus::Completed && ls->rawOutput["exit_code"].asInt() == 0 &&
              ls->text().find("a.py\tb.py") != std::string::npos);
        // The denied turn ended with no reply: its user entry and the tool only.
        int turn3Agent = 0;
        for (const Entry &e : c->entries())
            if (e.turn == 3 && e.type == Entry::Type::Agent) ++turn3Agent;
        CHECK(turn3Agent == 0);
        CHECK(r.count(T::PermissionAsked) == 3 && r.count(T::TurnEnded) == 4);
    }

    GROUP("acp:replay-ide-mcp");
    {
        AcpReplay r = acpReplay("acp/ide-mcp-acp.jsonl");
        CHECK(r.mismatches.empty() && r.client.malformed() == 0 && r.client.waiting() == 0);
        const Conversation *c = r.client.session(r.sessionId);
        CHECK(c != nullptr);
        if (!c) return;
        CHECK(c->ignoredUpdates() == 0);
        // set_mode answered {}, then current_mode_update and the options.
        CHECK(c->currentMode() == "plan" && c->configOption("mode") &&
              c->configOption("mode")->current == "plan");
        CHECK(r.count(T::Answered) == 1);
        // Thoughts apart from messages, though they share "step-4".
        const auto thoughts = acpTexts(*c, Entry::Type::Thought);
        CHECK(thoughts.size() == 3 && thoughts[0].find("Diagnostics report") == 0);
        const auto agent = acpTexts(*c, Entry::Type::Agent);
        CHECK(agent.size() == 2 && agent[0] == acpChunks("acp/ide-mcp-acp.jsonl",
                                                         "agent_message_chunk", "step-4"));
        const ToolCall *sel = c->tool("call_5213079207755212762");
        CHECK(sel && sel->name == "mcp_ide-tools_getCurrentSelection" &&
              sel->status == ToolStatus::Completed);
        // Plan mode's artifact: a write_file no one was asked about.
        CHECK(c->tool("call_4737049308191524517") &&
              c->tool("call_4737049308191524517")->status == ToolStatus::Completed);
    }

    GROUP("acp:replay-mcp-http");
    {
        AcpReplay r = acpReplay("acp/session-mcp-http-acp.jsonl");
        CHECK(r.mismatches.empty() && r.client.malformed() == 0 && r.client.waiting() == 0);
        const Conversation *c = r.client.session(r.sessionId);
        CHECK(c && c->ignoredUpdates() == 0 && c->tools().size() == 4);
        CHECK(c && c->tools()[2].name == "call_mcp_tool" && c->tools()[2].kind == ToolKind::Execute);
        CHECK(r.count(T::PermissionAsked) == 2);
    }

    GROUP("acp:replay-hooks");
    {
        // The three runs with a PreToolUse hook: denied by the hook (no
        // permission asked), overwritten (asked), approved (not asked).
        struct Run {
            const char *file;
            ToolStatus edit;
            size_t asked;
        };
        const Run runs[] = {{"hooks/review-deny-acp.jsonl", ToolStatus::Failed, 0},
                            {"hooks/review-overwrite-acp.jsonl", ToolStatus::Completed, 1},
                            {"hooks/review-auto-approve-acp.jsonl", ToolStatus::Completed, 0}};
        for (const Run &run : runs) {
            AcpReplay r = acpReplay(run.file);
            CHECK(r.mismatches.empty() && r.client.malformed() == 0 && r.client.waiting() == 0);
            const Conversation *c = r.client.session(r.sessionId);
            CHECK(c && c->ignoredUpdates() == 0 && !c->running() && c->stopReason() == "end_turn");
            const ToolCall *edit = nullptr;
            if (c)
                for (const ToolCall &t : c->tools())
                    if (t.name == "edit_file") edit = &t;
            CHECK(edit && edit->status == run.edit);
            CHECK(r.count(T::PermissionAsked) == run.asked);
        }
    }

    GROUP("acp:replay-cancel");
    {
        AcpReplay r = acpReplay("acp/cancel-config-list.jsonl");
        CHECK(r.sent == 11 && r.mismatches.empty());
        CHECK(r.client.malformed() == 0 && r.client.unmatched() == 0 && r.client.waiting() == 0);
        const Conversation *c = r.client.session(r.sessionId);
        CHECK(c != nullptr);
        if (!c) return;
        CHECK(c->ignoredUpdates() == 0);
        // set_config_option answers the options; set_model answers {} and
        // agy sends config_option_update.
        CHECK(c->configOption("thought_level") && c->configOption("thought_level")->current == "low");
        CHECK(c->currentModel() == "gemini-helium-low");
        CHECK(r.count(T::Answered) == 2);
        // The first turn cancelled at its permission request: the cancel
        // and the "cancelled" answer were made by cancel() (and matched what
        // agy was sent), the command failed, the turn ended "cancelled".
        const ToolCall *ls = c->tool("call_16610727525596283473");
        CHECK(ls && ls->status == ToolStatus::Failed && ls->command() == "ls");
        CHECK(r.count(T::PermissionAsked) == 1 && r.client.permissions().empty());
        // The second cancelled mid-answer: what had come is kept.
        CHECK(!c->running() && c->stopReason() == "cancelled" && c->turns() == 2);
        const auto agent = acpTexts(*c, Entry::Type::Agent);
        CHECK(agent.size() == 1 && agent[0].find("1. Seven is the fourth prime") == 0);
        CHECK(r.count(T::TurnEnded) == 2);
        // session/list, with a folder and without.
        CHECK(r.count(T::SessionsListed) == 2);
        const auto &listed = r.client.listed();
        CHECK(listed.size() == 1 && listed[0].sessionId == r.sessionId &&
              listed[0].title == "Run Shell Command Ls" &&
              listed[0].cwd == "/private/tmp/agy-probe/work" &&
              listed[0].updatedAt == "2026-12-21T11:01:24Z" && r.client.listCursor().empty());
    }

    GROUP("acp:replay-load");
    {
        AcpReplay r = acpReplay("acp/load-resume.jsonl");
        CHECK(r.sent == 3 && r.mismatches.empty());
        CHECK(r.client.malformed() == 0 && r.client.unmatched() == 0 && r.client.waiting() == 0);
        const Conversation *c = r.client.session("f5838d05-5af6-48fd-a670-e3bb4b0f2794");
        CHECK(c != nullptr);
        if (!c) return;
        CHECK(c->ignoredUpdates() == 0 && c->cwd() == "/private/tmp/agy-probe/work");
        // The history as the first process left it: two prompts, the failed
        // command, the half answer.
        std::vector<Entry::Type> shape;
        for (const Entry &e : c->entries()) shape.push_back(e.type);
        const std::vector<Entry::Type> want = {Entry::Type::User, Entry::Type::Tool,
                                               Entry::Type::User, Entry::Type::Agent};
        CHECK(shape == want);
        CHECK(c->turns() == 2 && !c->running());
        CHECK(c->entries()[0].text.find("Run the shell command ls") == 0);
        CHECK(c->tools().size() == 1 && c->tools()[0].status == ToolStatus::Failed);
        CHECK(c->modes().size() == 4 && c->models().size() == 8);
        // session/resume: no replay, the title.
        CHECK(r.count(T::SessionReady) == 2 && c->title() == "Run Shell Command Ls");
        CHECK(c->entries().size() == 4);
    }

    GROUP("acp:replay-live-sessions");
    {
        // agy 1.6.1, 2026-12-21: the folder had a conversation with turns,
        // one made and left empty, and one from `agy -p` in a terminal.
        // session/list named only the first; session/load opened the
        // terminal's all the same. The first came back in Default, though it
        // was left in Accept edits, its "/plan ..." prompt in two chunks.
        // Then a turn waiting on a request was stopped to open another: the
        // cancel and "cancelled" went first, and agy ended it as the load ran.
        AcpReplay r = acpReplay("acp/live-sessions.jsonl");
        CHECK(r.mismatches.empty());
        CHECK(r.client.malformed() == 0 && r.client.unmatched() == 0);
        const std::vector<SessionSummary> &listed = r.client.listed();
        CHECK(listed.size() == 1 && r.count(T::SessionsListed) == 1);
        if (!listed.empty())
            CHECK(listed[0].sessionId == "a16fb89e-5ef7-4e5e-bc1f-4d705c9dc3de" &&
                  listed[0].cwd == "/private/tmp/agy-probe/work");
        const Conversation *term = r.client.session("2c372ece-3354-4aa2-ac36-9ddf3a6cc98e");
        const Conversation *kept = r.client.session("a16fb89e-5ef7-4e5e-bc1f-4d705c9dc3de");
        CHECK(term && kept);
        if (!term || !kept) return;
        CHECK(term->entries().size() >= 2 &&
              term->entries()[0].text == "Reply with the single word: hello");
        CHECK(modeOf(*kept) == "default");
        bool plan = false;
        for (const Entry &e : kept->entries())
            plan = plan || (e.type == Entry::Type::User &&
                            e.text == "/plan Append a line eta to words.txt.");
        CHECK(plan);
        CHECK(!kept->running() && kept->tools().back().status == ToolStatus::Failed);
    }

    GROUP("acp:replay-live-attach");
    {
        // The chips' blocks as agy 1.6.1 took them: the selection as a link
        // with its lines, unsaved lines as a copy whose uri names them, a
        // folder as a link ending in "/", and a picture. agy read lines 5-6
        // of calc.py, quoted the copy as sent, listed the folder (asking to
        // run ls), and named the picture's two colours.
        AcpReplay r = acpReplay("acp/live-attach.jsonl");
        CHECK(r.mismatches.empty() && r.client.malformed() == 0);
        std::vector<Json> sent;
        for (const Json &row : agyReviewFixture("acp/live-attach.jsonl"))
            if (row["msg"]["method"].asString() == "session/prompt")
                sent.push_back(row["msg"]["params"]["prompt"]);
        CHECK(sent.size() == 2);
        if (sent.size() != 2) return;
        Attachment sel;
        sel.path = "/private/tmp/agy-probe/work/calc.py";
        sel.selection = true;
        sel.first = 5;
        sel.last = 6;
        sel.savedFirst = 5;
        sel.savedLast = 6;
        Attachment copy;
        copy.path = "/private/tmp/agy-probe/work/words.txt";
        copy.first = 2;
        copy.last = 3;
        copy.unsaved = true;
        copy.text = "BETA-UNSAVED\nGAMMA-UNSAVED";
        Attachment folder;
        folder.kind = Attachment::Kind::Folder;
        folder.path = "/private/tmp/agy-probe/work/sub";
        const AgentInfo &agy = r.client.agent();
        const Json made = promptBlocks(sent[0][0]["text"].asString(), {sel, copy, folder}, agy,
                                       "Antigravity");
        CHECK(made == sent[0]);
        if (made != sent[0]) std::printf("  made %s\n  sent %s\n", made.dump().c_str(),
                                         sent[0].dump().c_str());
        CHECK(sent[1][1]["type"].asString() == "image" &&
              sent[1][1]["mimeType"].asString() == "image/png");
        const Conversation *c = r.client.session(r.sessionId);
        CHECK(c && c->tools().size() == 2 && c->tools()[0].status == ToolStatus::Completed);
    }

    GROUP("acp:merge");
    {
        Conversation c("s");
        auto chunk = [&](const char *kind, const char *id, const char *text) {
            Json u = Json::object({{"sessionUpdate", kind},
                                   {"content", Json::object({{"type", "text"}, {"text", text}})}});
            if (id) u.set("messageId", id);
            return c.apply(u);
        };
        c.addPrompt(Json::array().push(textBlock("one")));
        CHECK(chunk("agent_message_chunk", "step-1", "a"));
        CHECK(chunk("agent_thought_chunk", "step-1", "think"));
        CHECK(chunk("agent_message_chunk", "step-1", "b"));   // back to the same message
        CHECK(chunk("agent_message_chunk", "step-2", "c"));
        CHECK(c.entries().size() == 4 && c.entries()[1].text == "ab" &&
              c.entries()[2].text == "think" && c.entries()[3].text == "c");
        // Without ids: contiguous chunks join, anything between splits them.
        CHECK(chunk("agent_message_chunk", nullptr, "d"));
        CHECK(chunk("agent_message_chunk", nullptr, "e"));
        CHECK(chunk("agent_thought_chunk", nullptr, "t"));
        CHECK(chunk("agent_message_chunk", nullptr, "f"));
        CHECK(c.entries().size() == 7 && c.entries()[4].text == "de" && c.entries()[6].text == "f");
        // A later turn's "step-1" is a new message.
        c.endTurn("end_turn", Json());
        c.addPrompt(Json::array().push(textBlock("two")));
        CHECK(chunk("agent_message_chunk", "step-1", "g"));
        CHECK(c.entries().size() == 9 && c.entries()[8].text == "g" && c.entries()[8].turn == 2);
        CHECK(c.entries()[1].text == "ab");
        // A resource_link chunk reads as its name; an image as nothing.
        Json link = Json::object({{"sessionUpdate", "agent_message_chunk"},
                                  {"messageId", "step-1"},
                                  {"content", Json::object({{"type", "resource_link"},
                                                            {"uri", "file:///x/a.py"},
                                                            {"name", " a.py"}})}});
        CHECK(c.apply(link) && c.entries()[8].text == "g a.py");
        Json image = link;
        image.set("content", Json::object({{"type", "image"}, {"data", "AAAA"}}));
        CHECK(c.apply(image) && c.entries()[8].text == "g a.py");
        // Replayed user chunks: one entry each, a turn each.
        Conversation l("s");
        CHECK(l.apply(acpParse("{\"sessionUpdate\":\"user_message_chunk\",\"content\":{\"type\":\"text\",\"text\":\"hel\"}}")));
        CHECK(l.apply(acpParse("{\"sessionUpdate\":\"user_message_chunk\",\"content\":{\"type\":\"text\",\"text\":\"lo\"}}")));
        CHECK(l.apply(acpParse("{\"sessionUpdate\":\"agent_message_chunk\",\"content\":{\"type\":\"text\",\"text\":\"hi\"}}")));
        CHECK(l.apply(acpParse("{\"sessionUpdate\":\"user_message_chunk\",\"content\":{\"type\":\"resource_link\",\"uri\":\"file:///a\",\"name\":\"a\"}}")));
        CHECK(l.entries().size() == 3 && l.entries()[0].text == "hello" && l.turns() == 2 &&
              l.entries()[2].attachments.size() == 1 && l.entries()[2].text.empty());
    }

    GROUP("acp:tools");
    {
        Conversation c("s");
        CHECK(c.apply(acpParse(
            "{\"sessionUpdate\":\"tool_call\",\"toolCallId\":\"t1\",\"title\":\"Run tests\","
            "\"kind\":\"execute\",\"status\":\"pending\",\"rawInput\":{\"command\":[\"make\",\"test\"]}}")));
        const ToolCall *t = c.tool("t1");
        CHECK(t && t->command() == "make test" && t->status == ToolStatus::Pending && t->updates == 0);
        // An update changes only what it sends.
        CHECK(c.apply(acpParse("{\"sessionUpdate\":\"tool_call_update\",\"toolCallId\":\"t1\","
                               "\"status\":\"in_progress\"}")));
        t = c.tool("t1");
        CHECK(t && t->title == "Run tests" && t->kind == ToolKind::Execute &&
              t->status == ToolStatus::InProgress && t->updates == 1);
        CHECK(c.apply(acpParse(
            "{\"sessionUpdate\":\"tool_call_update\",\"toolCallId\":\"t1\",\"status\":\"completed\","
            "\"content\":[{\"type\":\"content\",\"content\":{\"type\":\"text\",\"text\":\"ok\"}},"
            "{\"type\":\"terminal\",\"terminalId\":\"term-1\"},{\"type\":\"mystery\"}],"
            "\"locations\":[{\"path\":\"/w/a.c\",\"line\":12},{\"path\":\"/w/b.c\"}]}")));
        t = c.tool("t1");
        CHECK(t && t->finished() && t->content.size() == 3 && t->text() == "ok" &&
              t->content[1].type == ToolContent::Type::Terminal &&
              t->content[1].terminalId == "term-1" &&
              t->content[2].type == ToolContent::Type::Other);
        CHECK(t && t->locations.size() == 2 && t->locations[0].line == 12 && t->locations[1].line == -1);
        // A new file's diff has no old text.
        CHECK(c.apply(acpParse("{\"sessionUpdate\":\"tool_call_update\",\"toolCallId\":\"t2\","
                               "\"kind\":\"edit\",\"content\":[{\"type\":\"diff\",\"path\":\"/w/n.py\","
                               "\"newText\":\"x = 1\\n\"}]}")));
        const ToolCall *n = c.tool("t2");   // never announced: an entry all the same
        CHECK(n && n->diff() && !n->diff()->hasOld && n->diff()->newText == "x = 1\n");
        CHECK(c.entries().size() == 2 && c.entries()[1].toolCallId == "t2");
        // A second tool_call for the same id is an update, not a new entry.
        CHECK(c.apply(acpParse("{\"sessionUpdate\":\"tool_call\",\"toolCallId\":\"t2\",\"title\":\"New\"}")));
        CHECK(c.entries().size() == 2 && c.tool("t2")->title == "New" && c.tool("t2")->diff());
        // Names of statuses and kinds, both ways; unknown words fall back.
        CHECK(toolStatusFrom("in_progress") == ToolStatus::InProgress &&
              std::string(toolStatusName(ToolStatus::Failed)) == "failed" &&
              toolStatusFrom("weird") == ToolStatus::Pending);
        CHECK(toolKindFrom("switch_mode") == ToolKind::SwitchMode &&
              std::string(toolKindName(ToolKind::Fetch)) == "fetch" &&
              toolKindFrom("teleport") == ToolKind::Other);
        // The plan, whole each time; the title cleared by null.
        CHECK(c.apply(acpParse("{\"sessionUpdate\":\"plan\",\"entries\":[{\"content\":\"a\",\"priority\":"
                               "\"high\",\"status\":\"pending\"},{\"content\":\"b\",\"priority\":\"low\","
                               "\"status\":\"completed\"}]}")));
        CHECK(c.plan().size() == 2 && c.plan()[1].status == "completed");
        CHECK(c.apply(acpParse("{\"sessionUpdate\":\"plan\",\"entries\":[]}")) && c.plan().empty());
        CHECK(c.apply(acpParse("{\"sessionUpdate\":\"session_info_update\",\"title\":\"T\",\"updatedAt\":\"2026\"}")));
        CHECK(c.apply(acpParse("{\"sessionUpdate\":\"session_info_update\",\"title\":null}")));
        CHECK(c.title().empty() && c.updatedAt() == "2026");
    }

    GROUP("acp:malformed");
    {
        Client c;
        c.initialize();
        c.newSession("/w");
        c.receive("{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{\"sessionId\":\"s\"}}");
        const uint64_t before = c.session("s")->version();
        // Never fatal, never an answer to a notification.
        const char *junk[] = {"", "not json", "{", "[1,2]", "null", "42", "\"x\"",
                              "{\"jsonrpc\":\"2.0\"}", "{\"id\":7}",
                              "{\"jsonrpc\":\"2.0\",\"method\":\"session/update\",\"params\":{}}",
                              "{\"jsonrpc\":\"2.0\",\"method\":\"session/update\",\"params\":{\"sessionId\":\"s\"}}",
                              "{\"jsonrpc\":\"2.0\",\"method\":\"session/update\",\"params\":{\"sessionId\":\"s\",\"update\":[]}}",
                              "{\"method\":5}"};
        for (const char *line : junk) {
            Received r = c.receive(line);
            CHECK(r.ignored && r.send.empty() && r.events.empty());
        }
        CHECK(c.malformed() >= 9);
        // An update kind unknown: counted, ignored, and the next one still works.
        Received u = c.receive(acpUpdate("s", "{\"sessionUpdate\":\"hologram\",\"x\":1}"));
        CHECK(u.ignored && u.events.empty());
        Received ok = c.receive(acpUpdate("s", "{\"sessionUpdate\":\"session_info_update\",\"title\":\"T\"}"));
        CHECK(!ok.ignored && ok.events.size() == 1 && ok.events[0].type == T::Updated);
        CHECK(c.session("s")->title() == "T" && c.session("s")->version() > before);
        CHECK(c.session("s")->ignoredKinds().size() == 2 &&
              c.session("s")->ignoredKinds()[1] == "hologram");
        // A tool update with no id, a chunk whose content is missing.
        CHECK(c.receive(acpUpdate("s", "{\"sessionUpdate\":\"tool_call_update\",\"status\":\"failed\"}")).ignored == false);
        CHECK(c.session("s")->tools().empty());
        CHECK(!c.receive(acpUpdate("s", "{\"sessionUpdate\":\"agent_message_chunk\"}")).ignored);
        // An unknown notification: nothing owed.
        Received n = c.receive("{\"jsonrpc\":\"2.0\",\"method\":\"_vendor/ping\",\"params\":{}}");
        CHECK(n.ignored && n.send.empty());
        // Answers to nothing of ours.
        CHECK(c.receive("{\"jsonrpc\":\"2.0\",\"id\":99,\"result\":{}}").ignored);
        CHECK(c.receive("{\"jsonrpc\":\"2.0\",\"id\":\"2\",\"result\":{}}").ignored);
        CHECK(c.unmatched() == 2);
        // The agent's requests mutible does not offer: -32601 at once, its id kept.
        for (const char *m : {"fs/read_text_file", "fs/write_text_file", "terminal/create",
                              "terminal/output", "_vendor/thing"}) {
            Received r = c.receive(std::string("{\"jsonrpc\":\"2.0\",\"id\":\"q7\",\"method\":\"") + m +
                                   "\",\"params\":{\"sessionId\":\"s\",\"path\":\"/etc/hosts\"}}");
            CHECK(r.send.size() == 1 && r.events.empty());
            const Json e = acpParse(r.send.empty() ? "" : r.send[0]);
            CHECK(e["id"] == Json("q7") && e["error"]["code"].asInt() == -32601 && !e.has("result"));
        }
        // A permission request with no options: invalid, answered at once.
        Received bad = c.receive("{\"jsonrpc\":\"2.0\",\"id\":5,\"method\":\"session/request_permission\","
                                 "\"params\":{\"sessionId\":\"s\",\"toolCall\":{\"toolCallId\":\"x\"},\"options\":[]}}");
        CHECK(bad.send.size() == 1 && acpParse(bad.send[0])["error"]["code"].asInt() == -32602 &&
              acpParse(bad.send[0])["id"].asInt() == 5 && c.permissions().empty());
        // Megabytes of output in one update are fine.
        const std::string big(3 << 20, 'x');
        Received huge = c.receive(acpUpdate("s", "{\"sessionUpdate\":\"tool_call\",\"toolCallId\":\"b\","
                                                 "\"content\":[{\"type\":\"content\",\"content\":{\"type\":\"text\",\"text\":\"" +
                                                 big + "\"}}]}"));
        CHECK(!huge.ignored && c.session("s")->tool("b") &&
              c.session("s")->tool("b")->text().size() == big.size());
        // A line cut off part way through.
        CHECK(c.receive(acpUpdate("s", "{\"sessionUpdate\":\"agent_message_chunk\"").substr(0, 60)).ignored);
    }

    GROUP("acp:errors");
    {
        Client c;
        c.initialize();
        // A version we do not speak is the end of it.
        Received v = c.receive("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"protocolVersion\":2}}");
        CHECK(v.events.size() == 1 && v.events[0].type == T::Failed &&
              v.events[0].message.find("version 2") != std::string::npos && !c.initialized());
        Client d;
        d.initialize();
        d.receive("{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"protocolVersion\":1,\"agentCapabilities\":{}}}");
        CHECK(d.initialized() && !d.agent().loadSession && !d.agent().embeddedContext);
        // session/new refused (not logged in): Failed with the agent's words.
        d.newSession("/w");
        Received f = d.receive("{\"jsonrpc\":\"2.0\",\"id\":2,\"error\":{\"code\":-32000,\"message\":\"Authentication required\"}}");
        CHECK(f.events.size() == 1 && f.events[0].type == T::Failed &&
              f.events[0].method == "session/new" && f.events[0].message == "Authentication required");
        CHECK(d.sessionIds().empty());
        // A prompt that fails ends its turn with the error.
        d.newSession("/w");
        d.receive("{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":{\"sessionId\":\"s\"}}");
        d.prompt("s", Json::array().push(textBlock("hi")));
        Received pe = d.receive("{\"jsonrpc\":\"2.0\",\"id\":4,\"error\":{\"code\":-32603}}");
        CHECK(pe.events.size() == 2 && pe.events[0].type == T::TurnEnded && pe.events[1].type == T::Failed);
        CHECK(!d.session("s")->running() && d.session("s")->error() == "error -32603" &&
              d.session("s")->stopReason().empty());
        // The agent quits mid-turn with a permission waiting and a request out.
        d.prompt("s", Json::array().push(textBlock("again")));
        d.receive("{\"jsonrpc\":\"2.0\",\"id\":\"p\",\"method\":\"session/request_permission\",\"params\":{"
                  "\"sessionId\":\"s\",\"toolCall\":{\"toolCallId\":\"t\"},\"options\":[{\"optionId\":\"a\","
                  "\"name\":\"Allow\",\"kind\":\"allow_once\"}]}}");
        CHECK(d.permissions().size() == 1);
        d.setMode("s", "plan");
        const auto gone = d.agentExited("the agent quit (status 1)");
        CHECK(gone.size() == 2 && gone[0].type == T::TurnEnded && gone[1].type == T::Failed &&
              gone[1].method == "session/set_mode");
        CHECK(!d.session("s")->running() && d.session("s")->error() == "the agent quit (status 1)");
        CHECK(d.permissions().empty() && d.waiting() == 0 && !d.initialized());
        // Cancel with a permission waiting answers it "cancelled".
        Client e;
        e.initialize();
        e.newSession("/w");
        e.receive("{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{\"sessionId\":\"s\"}}");
        e.prompt("s", Json::array().push(textBlock("x")));
        e.receive("{\"jsonrpc\":\"2.0\",\"id\":11,\"method\":\"session/request_permission\",\"params\":{"
                  "\"sessionId\":\"s\",\"toolCall\":{\"toolCallId\":\"t\"},\"options\":[{\"optionId\":\"a\","
                  "\"name\":\"Allow\",\"kind\":\"allow_once\"}]}}");
        const auto lines = e.cancel("s");
        CHECK(lines.size() == 2 && acpParse(lines[1])["id"].asInt() == 11 &&
              acpParse(lines[1])["result"]["outcome"]["outcome"].asString() == "cancelled");
        CHECK(e.permissions().empty());
    }
}
