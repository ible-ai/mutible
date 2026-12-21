// acp_pane_tests.inc — the `acp-pane:*` groups of run_tests.cpp (AcpPane.h:
// what a conversation pane does and shows over the Agent Client Protocol).
// Included after acp_tests.inc, whose fixtures it replays.
//
// The recorded `agy acp` sessions are replayed through an Acp::Pane: the
// pane makes initialize and session/new by itself, the user's prompts,
// cancels and answers to permission requests are made with its own calls,
// and requests the pane does not make (set_config_option, session/list, ...)
// are left out along with their answers; the recording's request ids are
// mapped to the pane's. Then the rows, the title and the status line are
// checked. The cases agy was not recorded in (not installed, not signed in,
// a crash, a stop) are made up in the protocol's shapes. Answering a
// permission request is acp_ask_tests.inc.

#include "AcpPane.h"

#include <deque>
#include <set>

namespace {

const Acp::PaneAgent kPaneAgy{"Antigravity", "agy", "antigravity.google"};

struct PaneReplay {
    Acp::Pane pane{"/private/tmp/agy-probe/work"};
    std::deque<std::string> out;          // lines the pane gave to write, not yet matched
    std::map<std::string, Json> ids;      // a recorded request id (dumped) -> the pane's
    std::set<std::string> skipped;        // recorded requests the pane does not make
    std::vector<std::string> mismatches;
    std::vector<Acp::Ask> asks;           // the permission requests, as shown when answered
};

void paneTake(PaneReplay &r, const std::vector<std::string> &lines) {
    for (const std::string &l : lines) r.out.push_back(l);
}

// Replays the fixture's rows [0, stop) through a pane.
void paneReplay(PaneReplay &r, const std::string &name, size_t stop = (size_t)-1) {
    const std::vector<Json> rows = agyReviewFixture(name);
    paneTake(r, r.pane.started(kPaneAgy));
    for (size_t k = 0; k < rows.size() && k < stop; ++k) {
        const std::string dir = rows[k]["dir"].asString();
        const Json &m = rows[k]["msg"];
        if (dir == "c2a") {
            const std::string method = m["method"].asString();
            if (method == "session/prompt") {
                std::vector<std::string> send;
                if (!r.pane.submit(m["params"]["prompt"][0]["text"].asString(), send))
                    r.mismatches.push_back("the pane refused a prompt");
                paneTake(r, send);
            } else if (method == "session/cancel") {
                paneTake(r, r.pane.cancel());
            } else if (method.empty() &&
                       m["result"]["outcome"]["outcome"].asString() == "selected") {
                // The probe's answer to a permission request, pressed on the
                // one the pane shows.
                Acp::Ask ask;
                std::vector<std::string> send;
                if (!r.pane.ask(&ask) ||
                    !r.pane.answer(ask.id, m["result"]["outcome"]["optionId"].asString(), "", send))
                    r.mismatches.push_back("no request to answer");
                r.asks.push_back(ask);
                paneTake(r, send);
            } else if (!method.empty() && method != "initialize" && method != "session/new") {
                r.skipped.insert(m["id"].dump());
                continue;
            }
            if (r.out.empty()) {
                r.mismatches.push_back("nothing written for " + m.dump().substr(0, 100));
                continue;
            }
            Json j;
            Json::parse(r.out.front(), j);
            r.out.pop_front();
            if (j["method"] != m["method"] ||
                (method.empty() && (j["result"] != m["result"] || j["id"] != m["id"])) ||
                (method == "session/prompt" &&
                 j["params"]["prompt"][0] != m["params"]["prompt"][0]))
                r.mismatches.push_back("wrote " + j.dump().substr(0, 140) + "\n    sent " +
                                       m.dump().substr(0, 140));
            if (!method.empty() && m.has("id")) r.ids[m["id"].dump()] = j["id"];
        } else if (dir == "a2c") {
            Json msg = m;
            if (!m.has("method") && m.has("id")) {
                const std::string key = m["id"].dump();
                if (r.skipped.count(key)) continue;
                auto it = r.ids.find(key);
                if (it != r.ids.end()) msg.set("id", it->second);
            }
            paneTake(r, r.pane.receive(msg.dump()));
        }
    }
    for (const std::string &s : r.mismatches) std::printf("  [%s] %s\n", name.c_str(), s.c_str());
}

std::string paneRowsText(const Acp::Pane &p) {
    std::string s;
    for (const Acp::PaneRow &row : p.rows()) {
        switch (row.kind) {
        case Acp::PaneRow::Kind::User: s += row.pending ? "you (waiting): " : "you: "; break;
        case Acp::PaneRow::Kind::Agent: s += "agent: "; break;
        case Acp::PaneRow::Kind::Thought: s += "thought: "; break;
        case Acp::PaneRow::Kind::Tool:
            s += "tool " + Acp::toolKindWord(row.toolKind) + " [" + row.state + "]: ";
            break;
        case Acp::PaneRow::Kind::Notice: s += row.problem ? "problem: " : "note: "; break;
        }
        s += row.text.substr(0, 60) + "\n";
    }
    return s;
}

}  // namespace

static void testAcpPane() {
    using namespace Acp;
    using S = Pane::State;

    GROUP("acp-pane:replay-read-edit");
    {
        // Up to the second turn's permission request, which waits (the whole
        // session, with its answer, is acp-ask:replay-allow).
        const std::vector<Json> rows = agyReviewFixture("acp/read-edit.jsonl");
        size_t stop = rows.size();
        for (size_t k = 0; k < rows.size(); ++k)
            if (rows[k]["dir"].asString() == "c2a" && !rows[k]["msg"].has("method")) {
                stop = k;
                break;
            }
        CHECK(stop < rows.size());
        PaneReplay r;
        paneReplay(r, "acp/read-edit.jsonl", stop);
        CHECK(r.mismatches.empty() && r.out.empty());
        const Pane &p = r.pane;
        const std::vector<PaneRow> got = p.rows();
        CHECK(got.size() == 5);
        if (got.size() != 5) std::printf("%s", paneRowsText(p).c_str());   // what it made
        if (got.size() == 5) {
            CHECK(got[0].kind == PaneRow::Kind::User &&
                  got[0].text.find("Read a.py and tell me") == 0 && !got[0].pending);
            CHECK(got[1].kind == PaneRow::Kind::Tool && got[1].text == "File a.py" &&
                  got[1].toolKind == ToolKind::Read && got[1].state == "done" && !got[1].problem);
            CHECK(got[2].kind == PaneRow::Kind::Agent &&
                  got[2].text.find("defines a function `add(a, b)`") != std::string::npos);
            CHECK(got[3].kind == PaneRow::Kind::User);
            CHECK(got[4].kind == PaneRow::Kind::Tool && got[4].toolKind == ToolKind::Edit &&
                  got[4].state == "waiting for you");
        }
        CHECK(p.title() == "Analyze a.py File Purpose");
        CHECK(p.state() == S::Running && p.turnRunning() && !p.canSubmit());
        CHECK(p.status() == "Antigravity waits for your answer.");
        CHECK(!p.statusIsProblem());
        // Another prompt while the turn runs is refused.
        std::vector<std::string> send;
        CHECK(!r.pane.submit("and another", send) && send.empty());
        // Stop: the cancel notification, then "cancelled" to the request.
        const std::vector<std::string> stop2 = r.pane.cancel();
        CHECK(stop2.size() == 2);
        if (stop2.size() == 2) {
            Json a, b;
            Json::parse(stop2[0], a);
            Json::parse(stop2[1], b);
            CHECK(a["method"].asString() == "session/cancel" && !a.has("id"));
            CHECK(b["id"].asString() == "1" &&
                  b["result"]["outcome"]["outcome"].asString() == "cancelled");
        }
        // agy then fails the call and ends the turn "cancelled".
        r.pane.receive(Json::object({{"jsonrpc", "2.0"},
                                     {"id", r.ids["4"]},
                                     {"result", Json::object({{"stopReason", "cancelled"}})}})
                           .dump());
        CHECK(p.state() == S::Ready && p.canSubmit() && p.status().empty());
        const std::vector<PaneRow> after = p.rows();
        CHECK(!after.empty() && after.back().kind == PaneRow::Kind::Notice &&
              after.back().text == "Stopped." && !after.back().problem);
    }

    GROUP("acp-pane:replay-cancel");
    {
        PaneReplay r;
        paneReplay(r, "acp/cancel-config-list.jsonl");
        CHECK(r.mismatches.empty() && r.out.empty());
        CHECK(r.skipped.size() == 4);   // set_config_option, set_model, two session/list
        const Pane &p = r.pane;
        const std::vector<PaneRow> got = p.rows();
        CHECK(got.size() == 6);
        if (got.size() != 6) std::printf("%s", paneRowsText(p).c_str());   // what it made
        if (got.size() == 6) {
            CHECK(got[0].kind == PaneRow::Kind::User);
            CHECK(got[1].kind == PaneRow::Kind::Tool && got[1].toolKind == ToolKind::Execute &&
                  got[1].state == "failed" && got[1].problem);
            CHECK(got[2].kind == PaneRow::Kind::Notice && got[2].text == "Stopped.");
            CHECK(got[3].kind == PaneRow::Kind::User &&
                  got[3].text.find("Without using any tool") == 0);
            CHECK(got[4].kind == PaneRow::Kind::Agent &&
                  got[4].text.find("1. Seven is the fourth prime") == 0);
            CHECK(got[5].kind == PaneRow::Kind::Notice && got[5].text == "Stopped.");
        }
        CHECK(p.title() == "Run Shell Command Ls");
        CHECK(p.state() == S::Ready && p.status().empty() && p.processRunning());
    }

    // The handshake by hand, a prompt typed before the agent was ready, and
    // a streamed answer.
    const std::string initOk =
        "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"protocolVersion\":1,"
        "\"agentInfo\":{\"name\":\"stand-in\"}}}";
    const std::string newOk = "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{\"sessionId\":\"s1\"}}";
    auto chunk = [](const std::string &text) {
        return Json::object({{"jsonrpc", "2.0"},
                             {"method", "session/update"},
                             {"params", Json::object({{"sessionId", "s1"},
                                                      {"update", Json::object({{"sessionUpdate",
                                                                                "agent_message_chunk"},
                                                                               {"content", textBlock(text)}})}})}})
            .dump();
    };

    GROUP("acp-pane:handshake");
    {
        Pane p("/work");
        CHECK(p.state() == S::Idle && p.status().empty() && !p.needsProcess());
        std::vector<std::string> send;
        CHECK(!p.submit("  \n ", send));   // blank
        CHECK(p.submit("hello there", send) && send.empty());
        CHECK(p.needsProcess() && !p.canSubmit());
        std::vector<PaneRow> rows = p.rows();
        CHECK(rows.size() == 1 && rows[0].pending && rows[0].text == "hello there");
        std::vector<std::string> out = p.started({"Antigravity", "corp-agent", "antigravity.google"});
        CHECK(out.size() == 1 && out[0].find("\"initialize\"") != std::string::npos);
        CHECK(p.state() == S::Starting && p.status() == "Starting corp-agent…" &&
              !p.needsProcess() && p.processRunning());
        out = p.receive(initOk);
        CHECK(out.size() == 1 && out[0].find("\"session/new\"") != std::string::npos &&
              out[0].find("\"cwd\":\"/work\"") != std::string::npos);
        out = p.receive(newOk);
        // The waiting prompt goes as soon as the session is ready.
        CHECK(out.size() == 1 && out[0].find("\"session/prompt\"") != std::string::npos &&
              out[0].find("hello there") != std::string::npos);
        CHECK(p.state() == S::Running && p.status() == "Antigravity is working…");
        rows = p.rows();
        CHECK(rows.size() == 1 && !rows[0].pending && rows[0].kind == PaneRow::Kind::User);
        const uint64_t v = p.version();
        p.receive(chunk("Hel"));
        p.receive(chunk("lo."));
        CHECK(p.version() > v);
        rows = p.rows();
        CHECK(rows.size() == 2 && rows[1].kind == PaneRow::Kind::Agent && rows[1].text == "Hello.");
        p.receive("{\"jsonrpc\":\"2.0\",\"id\":3,\"result\":{\"stopReason\":\"end_turn\"}}");
        CHECK(p.state() == S::Ready && p.canSubmit() && p.status().empty());
        CHECK(p.rows().size() == 2);   // end_turn adds no notice
        // The next prompt goes at once.
        send.clear();
        CHECK(p.submit("again", send) && send.size() == 1 && p.state() == S::Running);
        // A prompt that fails ends the turn with its error.
        p.receive("{\"jsonrpc\":\"2.0\",\"id\":4,\"error\":{\"code\":-32603,\"message\":\"quota "
                  "exhausted\"}}");
        rows = p.rows();
        CHECK(p.state() == S::Ready && !rows.empty() && rows.back().problem &&
              rows.back().text == "quota exhausted");
        // Cancel with no turn running writes nothing.
        CHECK(p.cancel().empty());
    }

    GROUP("acp-pane:not-installed");
    {
        Pane p("/work");
        p.started({"Antigravity", "corp-agent", "antigravity.google"});
        p.exited(127, "zsh:1: command not found: corp-agent\n");
        CHECK(p.state() == S::NotInstalled && p.statusIsProblem() && !p.processRunning());
        CHECK(p.status() ==
              "corp-agent is not installed, or not on your login shell's PATH. Get it from "
              "antigravity.google, or name it in agent.command.");
        // A prompt now waits for the next start, which fails the same way:
        // it shows as typed, not sent.
        std::vector<std::string> send;
        CHECK(p.submit("hi", send) && p.needsProcess());
        p.started({"Antigravity", "corp-agent", "antigravity.google"});
        p.exited(127, "zsh:1: no such file or directory: /opt/corp-agent\n");
        CHECK(p.state() == S::NotInstalled && !p.needsProcess());
        const std::vector<PaneRow> rows = p.rows();
        CHECK(rows.size() == 2 && rows[0].kind == PaneRow::Kind::User && !rows[0].pending &&
              rows[1].text == "Not sent." && rows[1].problem);
        // A system refusal to start it at all.
        Pane q("/work");
        q.couldNotStart(kPaneAgy, "The file “zsh” doesn’t exist.");
        CHECK(q.state() == S::Failed && q.statusIsProblem() &&
              q.status().find("agy could not be started: ") == 0);
    }

    GROUP("acp-pane:not-signed-in");
    {
        // ACP's auth_required.
        Pane p("/work");
        p.started(kPaneAgy);
        p.receive(initOk);
        CHECK(!p.wantsStop());
        p.receive("{\"jsonrpc\":\"2.0\",\"id\":2,\"error\":{\"code\":-32000,\"message\":"
                  "\"Authentication required\"}}");
        CHECK(p.state() == S::NotSignedIn && p.wantsStop() && p.statusIsProblem());
        CHECK(p.status() == "Antigravity is not signed in. Run agy once in a terminal to sign "
                            "in, then send your message again.");
        p.stopping();   // the port ends it; the state stays
        CHECK(!p.wantsStop());
        p.exited(143, "");
        CHECK(p.state() == S::NotSignedIn && !p.processRunning());
        // A message about logging in, whatever its code.
        Pane q("/work");
        q.started(kPaneAgy);
        q.receive(initOk);
        q.receive("{\"jsonrpc\":\"2.0\",\"id\":2,\"error\":{\"code\":-32603,\"message\":"
                  "\"please log in first\"}}");
        CHECK(q.state() == S::NotSignedIn && q.wantsStop());
        q.exited(143, "");
        CHECK(q.state() == S::NotSignedIn);
        // Any other refusal is a failure that says the agent's words.
        Pane f("/work");
        f.started(kPaneAgy);
        f.receive(initOk);
        f.receive("{\"jsonrpc\":\"2.0\",\"id\":2,\"error\":{\"code\":-32603,\"message\":"
                  "\"workspace not trusted\"}}");
        CHECK(f.state() == S::Failed && f.wantsStop());
        CHECK(f.status() == "Antigravity refused to start a conversation: workspace not "
                            "trusted. Send a message to start it again.");
        // A process that quits before its session, saying so on stderr.
        Pane e("/work");
        e.started(kPaneAgy);
        e.exited(1, "Error: you are not logged in.\nRun agy to sign in.\n");
        CHECK(e.state() == S::NotSignedIn);
        CHECK(mentionsSignIn("Authentication required") && !mentionsSignIn("file not found"));
    }

    GROUP("acp-pane:exit-and-restart");
    {
        Pane p("/work");
        p.started(kPaneAgy);
        p.receive(initOk);
        p.receive(newOk);
        std::vector<std::string> send;
        CHECK(p.submit("first", send) && send.size() == 1);
        p.receive(chunk("Partial"));
        p.exited(2, "panic: runtime error\n\tgoroutine 1\nfatal: the end\n\n");
        CHECK(p.state() == S::Failed && p.statusIsProblem() && !p.turnRunning());
        CHECK(p.status() == "agy ended (status 2): fatal: the end. Send a message to start it "
                            "again.");
        std::vector<PaneRow> rows = p.rows();
        CHECK(rows.size() == 3 && rows[1].text == "Partial" && rows[2].problem &&
              rows[2].text == "agy ended (status 2): fatal: the end.");
        // The next prompt starts another process and a new session below.
        send.clear();
        CHECK(p.submit("second", send) && send.empty() && p.needsProcess());
        p.started(kPaneAgy);
        CHECK(p.title().empty() && p.sessionId().empty());
        p.receive(initOk);
        std::vector<std::string> out =
            p.receive("{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{\"sessionId\":\"s2\"}}");
        CHECK(out.size() == 1 && out[0].find("second") != std::string::npos);
        rows = p.rows();
        CHECK(rows.size() == 4 && rows[0].text == "first" && rows[3].text == "second" &&
              rows[3].kind == PaneRow::Kind::User && !rows[3].pending);
        CHECK(p.sessionId() == "s2" && p.state() == S::Running);
        // The user stops it mid-turn: no failure, "Stopped." in place.
        p.stopping();
        p.exited(143, "");
        CHECK(p.state() == S::Stopped && !p.statusIsProblem());
        CHECK(p.status() == "Antigravity stopped. Send a message to start it again.");
        rows = p.rows();
        CHECK(rows.back().kind == PaneRow::Kind::Notice && rows.back().text == "Stopped." &&
              !rows.back().problem);
        // A prompt typed while it starts can be taken back.
        send.clear();
        CHECK(p.submit("third", send) && p.needsProcess());
        p.started(kPaneAgy);
        CHECK(p.cancel().empty() && p.canSubmit() && !p.needsProcess());
        CHECK(p.rows().back().text != "third");
        // Lines after the end are ignored.
        p.exited(0, "");
        const uint64_t v = p.version();
        CHECK(p.receive(chunk("late")).empty() && p.version() == v);
    }

    GROUP("acp-pane:unavailable");
    {
        Pane p("/work");
        std::vector<std::string> send;
        CHECK(p.submit("hi", send));
        p.unavailable("Claude Code");
        CHECK(p.state() == S::Unavailable && p.statusIsProblem() && !p.needsProcess());
        CHECK(p.status() == "The conversation pane needs agent.harness = antigravity: Claude "
                            "Code has no Agent Client Protocol server of its own.");
        CHECK(toolKindWord(ToolKind::Execute) == "Run" && toolKindWord(ToolKind::Other) == "Tool");
    }

    GROUP("acp-pane:launch");
    {
        // The pane's line: the program agent.command names, `acp`, and the
        // sandbox's word only when agent.conversation-sandbox is on.
        CHECK(launchLine(AgentHarness::Kind::Antigravity, "'/opt/corp agent/bin/corp-agent' --x",
                         AgentHarness::acpSandboxArguments(AgentHarness::Kind::Antigravity)) ==
              "exec '/opt/corp agent/bin/corp-agent' acp --sandbox");
        CHECK(AgentHarness::acpSandboxArguments(AgentHarness::Kind::ClaudeCode).empty());
        Settings s = parseSettings("agent.conversation-sandbox = on\n");
        CHECK(s.conversationSandbox());
        CHECK(!parseSettings("").conversationSandbox());
        std::vector<SettingsError> errs;
        parseSettings("agent.conversation-sandbox = maybe\n", &errs);
        CHECK(errs.size() == 1);
    }
}
