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
    // Set: the recording's set_mode and set_config_option are made with the
    // pane's pick, not left out.
    bool picks = false;
    std::string denied;                   // "Denied: ...", which the pane sends by itself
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
                const std::string text = m["params"]["prompt"][0]["text"].asString();
                std::vector<std::string> send;
                if (!r.denied.empty() && text == r.denied)
                    r.denied.clear();   // written already, as the denied turn ended
                else if (!r.pane.submit(text, send))
                    r.mismatches.push_back("the pane refused a prompt");
                paneTake(r, send);
            } else if (r.picks && (method == "session/set_mode" ||
                                   method == "session/set_config_option")) {
                const Json &p = m["params"];
                std::vector<std::string> send;
                if (!r.pane.pick(method == "session/set_mode" ? "mode" : p["configId"].asString(),
                                 method == "session/set_mode" ? p["modeId"].asString()
                                                              : p["value"].asString(),
                                 send))
                    r.mismatches.push_back("the pane refused a pick");
                paneTake(r, send);
            } else if (method == "session/cancel") {
                paneTake(r, r.pane.cancel());
            } else if (method.empty() &&
                       m["result"]["outcome"]["outcome"].asString() == "selected") {
                // The probe's answer to a permission request, pressed on the
                // one the pane shows.
                Acp::Ask ask;
                std::vector<std::string> send;
                const std::string option = m["result"]["outcome"]["optionId"].asString();
                // A denial whose reason the recording sent as the next prompt.
                std::string reason;
                bool rejects = false;
                if (r.pane.ask(&ask))
                    for (const Acp::Choice &o : ask.options)
                        rejects = rejects || (o.id == option && o.description.rfind("reject", 0) == 0);
                for (size_t n = k + 1; rejects && n < rows.size() && n < stop; ++n) {
                    const Json &next = rows[n]["msg"];
                    if (rows[n]["dir"].asString() != "c2a" ||
                        next["method"].asString() != "session/prompt")
                        continue;
                    const std::string text = next["params"]["prompt"][0]["text"].asString();
                    if (text.rfind("Denied: ", 0) == 0) {
                        reason = text.substr(8);
                        r.denied = text;
                    }
                    break;
                }
                if (!ask.id || !r.pane.answer(ask.id, option, reason, send))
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

    // The live-* recordings are agy 1.6.1 driven by the pane itself (a probe
    // around Acp::Pane, 2026-12-21), signed in, in a scratch folder.
    auto modeOn = [](const Pane &p) {
        for (const Picker &k : p.pickers())
            if (k.isMode) return k;
        return Picker{};
    };
    auto notices = [](const Pane &p, const std::string &has) {
        std::vector<PaneRow> out;
        for (const PaneRow &row : p.rows())
            if (row.kind == PaneRow::Kind::Notice && row.text.find(has) != std::string::npos)
                out.push_back(row);
        return out;
    };

    GROUP("acp-pane:live-default");
    {
        // Default mode, whose words say it asks before edits: agy edited
        // words.txt in the folder without a request (with the settings of a
        // fresh --gemini-dir; with the owner's, it asked in a folder under the
        // home folder and not under $TMPDIR). Then three commands that it did
        // ask about: allowed, denied, and two in one turn, asked one after
        // the other (never two requests at once), the second stopped while
        // it waited.
        PaneReplay r;
        paneReplay(r, "acp/live-default.jsonl");
        CHECK(r.mismatches.empty() && r.out.empty());
        const Pane &p = r.pane;
        const std::vector<PaneRow> marked = notices(p, "without asking you");
        CHECK(marked.size() == 1);
        if (!marked.empty()) {
            CHECK(marked[0].problem);
            CHECK(marked[0].text == "Antigravity edited words.txt without asking you. In Default "
                                    "mode it does not ask before every edit, so the mode is "
                                    "marked.");
        }
        const Picker m = modeOn(p);
        CHECK(m.current == "default" && m.seenUnasked && m.standsOut);
        CHECK((m.actedUnasked == std::vector<std::string>{"default"}));
        const Choice *def = m.choice("default"), *plan = m.choice("plan");
        CHECK(def && plan && !m.asks(*def) && m.asks(*plan) && modeAsks(*def));
        // The commands were asked about, each with its whole line and folder.
        CHECK(r.asks.size() == 3);
        for (const Ask &a : r.asks)
            CHECK(a.kind == Ask::Kind::Command && a.commandFolder == "/private/tmp/agy-probe/work");
        if (r.asks.size() == 3) {
            CHECK(r.asks[0].command == "ls sub && echo 'done \"ok\"'");
            CHECK(r.asks[1].command == "echo no-thanks" && r.asks[2].command == "echo first");
        }
        CHECK(p.state() == S::Ready && !p.statusIsProblem());
        if (marked.size() != 1 || r.asks.size() != 3) std::printf("%s", paneRowsText(p).c_str());
    }

    GROUP("acp-pane:live-deny-reason");
    {
        // An edit outside the folder was asked about; denied with a reason,
        // the reason went as the next prompt and agy did as it said, asking
        // again. Nothing was done unasked, so Default stays as it is.
        PaneReplay r;
        r.picks = true;
        paneReplay(r, "acp/live-deny-reason.jsonl");
        CHECK(r.mismatches.empty() && r.out.empty());
        CHECK(r.denied.empty());   // the pane sent "Denied: ..." itself
        CHECK(r.asks.size() == 2);
        for (const Ask &a : r.asks)
            CHECK(a.kind == Ask::Kind::Edit && a.path == "/private/tmp/agy-probe/other/words.txt");
        const Pane &p = r.pane;
        CHECK(notices(p, "without asking").empty());
        const Picker m = modeOn(p);
        CHECK(m.current == "default" && !m.seenUnasked && !m.standsOut && m.actedUnasked.empty());
    }

    GROUP("acp-pane:live-modes");
    {
        // Accept edits asked about a command; Auto ran one unasked; Plan
        // read the file and wrote its plan in agy's own folder unasked, the
        // file left alone; then Default asked, and the mode was changed while
        // that request waited. None of that is an edit in the folder made
        // unasked by a mode that says it asks.
        PaneReplay r;
        r.picks = true;
        paneReplay(r, "acp/live-modes.jsonl");
        CHECK(r.mismatches.empty() && r.out.empty());
        const Pane &p = r.pane;
        CHECK(notices(p, "without asking").empty());
        const Picker m = modeOn(p);
        CHECK(m.current == "accept-edits" && m.standsOut && !m.seenUnasked &&
              m.actedUnasked.empty());
        CHECK(r.asks.size() == 2);
        if (!notices(p, "without asking").empty()) std::printf("%s", paneRowsText(p).c_str());
    }

    GROUP("acp-pane:live-not-signed-in");
    {
        // A fresh HOME and --gemini-dir: session/new refused with -32000.
        PaneReplay r;
        paneReplay(r, "acp/live-not-signed-in.jsonl");
        CHECK(r.mismatches.empty());
        CHECK(r.pane.state() == S::NotSignedIn && r.pane.wantsStop());
        CHECK(r.pane.status() == "Antigravity is not signed in. Run agy once in a terminal to "
                                 "sign in, then send your message again.");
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
        // This agent can go back to nothing, which is said.
        CHECK(rows.size() == 5 && rows[0].text == "first" && rows[4].text == "second" &&
              rows[4].kind == PaneRow::Kind::User && !rows[4].pending &&
              rows[3].text == "Antigravity cannot go back to the conversation above, so this is a "
                              "new one.");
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

// Modes, the other pickers, past conversations and restarts (the sessions
// step). The stand-in's lines are agy's shapes; the recordings are replayed
// where agy was recorded doing the same.
namespace {

struct Talk {   // a pane and what it wrote, answered by hand
    Acp::Pane pane{"/work"};
    std::vector<Json> wrote;
    std::string remembered;
    std::vector<std::string> kept;     // what was written to the memory, in order
    void take(const std::vector<std::string> &lines) {
        for (const std::string &l : lines) {
            Json j;
            Json::parse(l, j);
            wrote.push_back(j);
        }
    }
    Talk() {
        pane.setModeMemory([this] { return remembered; },
                           [this](const std::string &m) { kept.push_back(remembered = m); });
    }
    // The last request of that method, null when none.
    Json last(const std::string &method) const {
        for (size_t i = wrote.size(); i-- > 0;)
            if (wrote[i]["method"].asString() == method) return wrote[i];
        return Json();
    }
    size_t count(const std::string &method) const {
        size_t n = 0;
        for (const Json &j : wrote) n += j["method"].asString() == method;
        return n;
    }
    void answer(const std::string &method, const Json &result) {
        take(pane.receive(Json::object({{"jsonrpc", "2.0"},
                                        {"id", last(method)["id"]},
                                        {"result", result}})
                              .dump()));
    }
    void refuse(const std::string &method, const std::string &message, int code = -32603) {
        take(pane.receive(
            Json::object({{"jsonrpc", "2.0"},
                          {"id", last(method)["id"]},
                          {"error", Json::object({{"code", code}, {"message", message}})}})
                .dump()));
    }
    void update(const std::string &sid, Json u) {
        take(pane.receive(Json::object({{"jsonrpc", "2.0"},
                                        {"method", "session/update"},
                                        {"params", Json::object({{"sessionId", sid},
                                                                 {"update", std::move(u)}})}})
                              .dump()));
    }
    void start(const std::string &caps = "{\"loadSession\":true,\"sessionCapabilities\":"
                                         "{\"list\":{},\"resume\":{},\"load\":{}}}") {
        take(pane.started(kPaneAgy));
        Json c;
        Json::parse(caps, c);
        answer("initialize",
               Json::object({{"protocolVersion", 1}, {"agentCapabilities", c}}));
    }
    std::vector<std::string> send;
    bool say(const std::string &text) {
        std::vector<std::string> out;
        const bool ok = pane.submit(text, out);
        take(out);
        return ok;
    }
    void endTurn(const std::string &why = "end_turn") {
        answer("session/prompt", Json::object({{"stopReason", why}}));
    }
    const Acp::Picker mode() const {
        for (const Acp::Picker &p : pane.pickers())
            if (p.isMode) return p;
        return {};
    }
    std::string lastRow() const {
        const std::vector<Acp::PaneRow> r = pane.rows();
        return r.empty() ? "" : r.back().text;
    }
};

// What session/new answers: agy's own four modes, one of them on.
Json setupWith(const std::string &sid, const std::string &mode, bool withoutAuto = false) {
    Json r;
    for (const Json &row : agyReviewFixture("acp/read-edit.jsonl"))
        if (row["msg"]["result"]["modes"].isObject()) {
            r = row["msg"]["result"];
            break;
        }
    Json modes = r["modes"], kept = Json::array();
    for (const Json &m : modes["availableModes"].elements())
        if (!withoutAuto || m["id"].asString() != "auto") kept.push(m);
    modes.set("availableModes", kept);
    modes.set("currentModeId", mode);
    r.set("modes", modes);
    r.set("sessionId", sid);
    Json options = Json::array();
    for (Json o : r["configOptions"].elements()) {
        if (o["category"].asString() == "mode") o.set("currentValue", mode);
        options.push(o);
    }
    r.set("configOptions", options);
    return r;
}

}  // namespace

static void testAcpPaneSessions() {
    using namespace Acp;
    using S = Pane::State;
    using L = PastList::State;

    GROUP("acp-modes:asks");
    {
        auto asks = [](const char *id, const char *said) {
            return modeAsks({id, id, said});
        };
        // agy's four, in its own words.
        const Json setup = setupWith("s", "default");
        std::vector<std::string> loose;
        for (const Json &m : setup["modes"]["availableModes"].elements())
            if (!modeAsks({m["id"].asString(), m["name"].asString(), m["description"].asString()}))
                loose.push_back(m["id"].asString());
        CHECK((loose == std::vector<std::string>{"accept-edits", "auto"}));
        // Any other mode is not believed to ask, whatever it says.
        CHECK(!asks("bypassPermissions", "Asks nothing") && !asks("turbo", "") &&
              !asks("careful", "Always asks"));
        CHECK(asks("read-only", "") && asks("Plan", "Reads only"));
        // A usual name whose words say otherwise.
        CHECK(!asks("default", "Runs commands without asking") && !asks("ask", "Never ask"));
    }

    GROUP("acp-modes:pickers");
    {
        Conversation c("s", "/work");
        CHECK(pickersOf(c).empty() && modeOf(c).empty());
        c.applySetup(setupWith("s", "plan"));
        std::vector<Picker> p = pickersOf(c);
        // The option "mode" is not shown a second time, and `models` not at all.
        CHECK(p.size() == 3);
        if (p.size() == 3) {
            CHECK(p[0].isMode && p[0].fromModes && p[0].name == "Mode" &&
                  p[0].currentName == "Plan" && !p[0].standsOut && p[0].choices.size() == 4);
            CHECK(p[1].id == "model" && p[1].name == "Model" &&
                  p[1].currentName == "Gemini Helium" && !p[1].standsOut);
            CHECK(p[2].id == "thought_level" && p[2].currentName == "High");
            CHECK(nextValue(p[0], "plan") == "default" && nextValue(p[0], "default") == "accept-edits" &&
                  nextValue(p[0], "gone") == "default" && nextValue(Picker(), "x").empty());
        }
        // An agent with only the option.
        Json only = Json::object({{"configOptions", setupWith("s", "auto")["configOptions"]}});
        Conversation d("s", "/work");
        d.applySetup(only);
        p = pickersOf(d);
        CHECK(p.size() == 3 && p[0].isMode && !p[0].fromModes && p[0].id == "mode" &&
              p[0].currentName == "Auto" && p[0].standsOut && modeOf(d) == "auto");
        // A mode the agent did not list stands out by its id.
        Json odd;
        Json::parse("{\"sessionUpdate\":\"current_mode_update\",\"currentModeId\":\"turbo\"}", odd);
        c.apply(odd);
        p = pickersOf(c);
        CHECK(p[0].currentName == "turbo" && p[0].standsOut);
        // A list of options alone brings the mode up to date.
        c.setConfigOptions(only["configOptions"]);
        CHECK(modeOf(c) == "auto");
    }

    GROUP("acp-modes:replay-set-mode");
    {
        // agy answered set_mode {} and said the mode after, once the next
        // prompt was written.
        Client client;
        client.initialize();
        const std::vector<Json> rows = agyReviewFixture("acp/ide-mcp-acp.jsonl");
        std::vector<std::string> modes;
        int64_t shift = 0;
        std::string sid;
        for (const Json &row : rows) {
            const Json &m = row["msg"];
            if (row["dir"].asString() == "c2a") {
                const std::string method = m["method"].asString();
                if (method == "session/new") client.newSession(m["params"]["cwd"].asString());
                else if (method == "session/prompt") client.prompt(sid, m["params"]["prompt"]);
                else if (method == "session/set_mode")
                    client.setMode(sid, m["params"]["modeId"].asString());
                if (!method.empty() && m.has("id"))
                    shift += client.lastRequest() != m["id"].asInt();
                continue;
            }
            client.receive(m.dump());
            if (sid.empty() && !client.sessionIds().empty()) sid = client.sessionIds()[0];
            const Conversation *c = client.session(sid);
            if (c && (modes.empty() || modes.back() != modeOf(*c))) modes.push_back(modeOf(*c));
        }
        CHECK(shift == 0);
        CHECK((modes == std::vector<std::string>{"default", "plan"}));
    }

    GROUP("acp-modes:pick-and-cycle");
    {
        Talk t;
        CHECK(t.pane.pickers().empty() && !t.pane.cycleMode());
        t.start();
        t.answer("session/new", setupWith("s1", "default"));
        CHECK(t.pane.state() == S::Ready && t.count("session/set_mode") == 0);
        CHECK(t.mode().currentName == "Default" && !t.mode().standsOut);
        // Shift+Tab past Accept edits and Auto to Plan turns neither on.
        CHECK(t.pane.cycleMode() && t.mode().wantedName == "Accept edits" && t.mode().standsOut);
        CHECK(t.pane.cycleMode() && t.pane.cycleMode());
        CHECK(t.mode().wantedName == "Plan" && t.mode().currentName == "Default" &&
              !t.mode().standsOut && t.count("session/set_mode") == 0);
        t.take(t.pane.sendPicks());
        CHECK(t.count("session/set_mode") == 1 &&
              t.last("session/set_mode")["params"]["modeId"].asString() == "plan" &&
              t.pane.sendPicks().empty());
        // A prompt meanwhile waits for it.
        CHECK(t.say("make a plan") && t.count("session/prompt") == 0);
        CHECK(t.pane.rows().size() == 1 && t.pane.rows()[0].pending);
        CHECK(t.kept.empty());
        t.answer("session/set_mode", Json::object());
        CHECK(t.count("session/prompt") == 1 && t.pane.state() == S::Running);
        CHECK(t.mode().currentName == "Plan" && t.mode().wantedName.empty());
        CHECK((t.kept == std::vector<std::string>{"plan"}));
        // The update that follows says the same and makes no notice.
        t.update("s1", Json::object({{"sessionUpdate", "current_mode_update"},
                                     {"currentModeId", "plan"}}));
        CHECK(t.pane.rows().size() == 1);
        // The agent's own change is said, loud when it is a mode that does
        // not ask, and not remembered.
        t.update("s1", Json::object({{"sessionUpdate", "current_mode_update"},
                                     {"currentModeId", "auto"}}));
        CHECK(t.lastRow() == "Antigravity changed the mode to Auto." && t.pane.rows().back().problem);
        CHECK(t.mode().standsOut && t.kept.size() == 1);
        t.update("s1", Json::object({{"sessionUpdate", "current_mode_update"},
                                     {"currentModeId", "default"}}));
        CHECK(t.lastRow() == "Antigravity changed the mode to Default." &&
              !t.pane.rows().back().problem);
        t.endTurn();
        // Refused: said, the mode as it was, and the prompt that waited for
        // it is not sent.
        std::vector<std::string> send;
        CHECK(!t.pane.pick("mode", "turbo", send) && !t.pane.pick("nothing", "plan", send));
        CHECK(t.pane.pick("mode", "plan", send));
        t.take(send);
        CHECK(t.say("and now this") && t.count("session/prompt") == 1);
        t.refuse("session/set_mode", "not here");
        CHECK(t.pane.canSubmit() && t.count("session/prompt") == 1);
        const std::vector<PaneRow> rows = t.pane.rows();
        CHECK(rows.size() >= 3 && rows[rows.size() - 3].text ==
                                      "The mode could not be changed to Plan: not here. It is "
                                      "still Default." &&
              rows[rows.size() - 2].text == "and now this" && rows.back().text == "Not sent.");
        CHECK(t.mode().currentName == "Default" && t.kept.size() == 1);
        // Picking the mode already on is a choice as well.
        send.clear();
        CHECK(t.pane.pick("mode", "default", send) && send.empty());
        CHECK((t.kept == std::vector<std::string>{"plan", "default"}));
    }

    GROUP("acp-modes:crossed");
    {
        // The agent says a mode that does not ask is on while ours is on its
        // way, and answers ours without a word: the one to be careful of.
        Talk t;
        t.start();
        t.answer("session/new", setupWith("s1", "default"));
        std::vector<std::string> send;
        t.pane.pick("mode", "plan", send);
        t.take(send);
        t.update("s1", Json::object({{"sessionUpdate", "current_mode_update"},
                                     {"currentModeId", "auto"}}));
        t.answer("session/set_mode", Json::object());
        CHECK(t.mode().currentName == "Auto" && t.mode().standsOut && t.kept.empty());
        // The other way round ours is believed.
        send.clear();
        t.pane.pick("mode", "accept-edits", send);
        t.take(send);
        t.update("s1", Json::object({{"sessionUpdate", "current_mode_update"},
                                     {"currentModeId", "plan"}}));
        t.answer("session/set_mode", Json::object());
        CHECK(t.mode().currentName == "Accept edits" && t.kept.size() == 1);
    }

    GROUP("acp-modes:options");
    {
        Talk t;
        t.start();
        t.answer("session/new", setupWith("s1", "default"));
        std::vector<std::string> send;
        CHECK(t.pane.pick("thought_level", "low", send) && send.size() == 1);
        t.take(send);
        const Json set = t.last("session/set_config_option");
        CHECK(set["params"]["configId"].asString() == "thought_level" &&
              set["params"]["value"].asString() == "low");
        CHECK(t.pane.pickers()[2].wantedName == "Low");
        // The recorded answer.
        for (const Json &row : agyReviewFixture("acp/cancel-config-list.jsonl"))
            if (row["msg"]["id"].asInt() == 3 && row["msg"].has("result"))
                t.answer("session/set_config_option", row["msg"]["result"]);
        CHECK(t.pane.pickers()[2].currentName == "Low" && t.pane.pickers()[2].wantedName.empty());
        CHECK(t.kept.empty() && t.pane.rows().empty());
        send.clear();
        t.pane.pick("model", "gemini-4-hydrogen", send);
        t.take(send);
        t.refuse("session/set_config_option", "quota");
        CHECK(t.lastRow() == "Model could not be changed to Gemini Hydrogen: quota.");
    }

    GROUP("acp-modes:remembered");
    {
        // A new conversation starts in the last mode used, before its prompt.
        Talk t;
        t.remembered = "auto";
        CHECK(t.say("hello"));
        t.start();
        t.answer("session/new", setupWith("s1", "default"));
        CHECK(t.last("session/set_mode")["params"]["modeId"].asString() == "auto" &&
              t.count("session/prompt") == 0 && t.mode().standsOut);
        t.answer("session/set_mode", Json::object());
        CHECK(t.count("session/prompt") == 1 && t.mode().currentName == "Auto" && t.kept.empty());
        // Offered no more: the agent's own, and it says so.
        Talk u;
        u.remembered = "auto";
        CHECK(u.say("hello"));
        u.start();
        u.answer("session/new", setupWith("s1", "default", true));
        CHECK(u.count("session/set_mode") == 0 && u.count("session/prompt") == 1);
        CHECK(u.pane.rows()[0].text == "Antigravity no longer offers the mode used last, auto. This "
                                       "conversation starts in Default.");
        CHECK(u.remembered == "auto");
        // Refused: the prompt does not go in another mode than the one the
        // user was in.
        Talk v;
        v.remembered = "plan";
        CHECK(v.say("hello"));
        v.start();
        v.answer("session/new", setupWith("s1", "default"));
        v.refuse("session/set_mode", "no");
        CHECK(v.count("session/prompt") == 0 && v.lastRow() == "Not sent.");
        // An agent without modes is asked for none.
        Talk w;
        w.remembered = "plan";
        w.start();
        w.answer("session/new", Json::object({{"sessionId", "s1"}}));
        CHECK(w.count("session/set_mode") == 0 && w.pane.rows().empty() && w.pane.pickers().empty());
        // A past conversation keeps the agent's.
        Talk x;
        x.remembered = "auto";
        x.pane.restore({"old", "Old", ""});
        x.pane.wake();
        x.start();
        x.answer("session/load", setupWith("old", "default"));
        CHECK(x.count("session/set_mode") == 0 && x.mode().currentName == "Default");
    }

    GROUP("acp-modes:seen-unasked");
    {
        // A mode is marked by an edit in the folder made with no request in
        // a turn of ours, and by nothing else (acp-pane:live-default is agy).
        auto tool = [](const std::string &id, const std::string &kind, const std::string &status,
                       const std::string &path) {
            Json u = Json::object({{"sessionUpdate", "tool_call"},
                                   {"toolCallId", id},
                                   {"title", "File"},
                                   {"kind", kind},
                                   {"status", status}});
            Json at = Json::array();
            if (!path.empty()) at.push(Json::object({{"path", path}}));
            if (!path.empty()) u.set("locations", at);
            return u;
        };
        auto marks = [](const Talk &t) {
            size_t n = 0;
            for (const PaneRow &r : t.pane.rows())
                n += r.kind == PaneRow::Kind::Notice &&
                     r.text.find("without asking you") != std::string::npos;
            return n;
        };
        // A history replayed by session/load is not judged.
        Talk t;
        t.pane.restore({"old", "Old", ""});
        t.pane.wake();
        t.start();
        t.update("old", tool("h1", "edit", "completed", "/work/a.py"));
        t.answer("session/load", setupWith("old", "default"));
        CHECK(t.pane.state() == S::Ready && marks(t) == 0 && !t.mode().standsOut);
        // An edit asked about, one that failed, one outside the folder, a
        // command, and a read: none.
        CHECK(t.say("go"));
        t.update("old", tool("e1", "edit", "pending", "/work/a.py"));
        Json options = Json::array();
        options.push(Json::object({{"optionId", "allow"}, {"name", "Allow"}, {"kind", "allow_once"}}));
        t.take(t.pane.receive(
            Json::object({{"jsonrpc", "2.0"},
                          {"id", "1"},
                          {"method", "session/request_permission"},
                          {"params",
                           Json::object({{"sessionId", "old"},
                                         {"toolCall", Json::object({{"toolCallId", "e1"}})},
                                         {"options", options}})}})
                .dump()));
        Ask ask;
        std::vector<std::string> send;
        CHECK(t.pane.ask(&ask) && t.pane.answer(ask.id, "allow", "", send));
        t.take(send);
        t.update("old", tool("e1", "edit", "completed", "/work/a.py"));
        t.update("old", tool("e2", "edit", "failed", "/work/a.py"));
        t.update("old", tool("e3", "edit", "completed", "/elsewhere/a.py"));
        t.update("old", tool("e4", "edit", "completed", "/work-other/a.py"));
        t.update("old", tool("x1", "execute", "completed", ""));
        t.update("old", tool("r1", "read", "completed", "/work/a.py"));
        t.endTurn();
        CHECK(marks(t) == 0 && !t.mode().standsOut && t.mode().actedUnasked.empty());
        // Then one in the folder, unasked: said once, however many follow.
        CHECK(t.say("again"));
        t.update("old", tool("e5", "delete", "completed", "/work/sub/b.py"));
        CHECK(marks(t) == 1);
        if (marks(t) != 1 || t.lastRow().find("Antigravity deleted") != 0)
            std::printf("%s", paneRowsText(t.pane).c_str());
        CHECK(t.lastRow() == "Antigravity deleted sub/b.py without asking you. In Default mode it "
                             "does not ask before every edit, so the mode is marked.");
        t.update("old", tool("e6", "edit", "completed", "/work/a.py"));
        CHECK(marks(t) == 1);
        t.endTurn();
        CHECK(marks(t) == 1 && t.mode().standsOut && t.mode().seenUnasked);
        // Another mode that says it asks is judged on its own; one known
        // not to ask is not said again.
        Picker m = t.mode();
        const Choice *plan = m.choice("plan"), *def = m.choice("default");
        CHECK(plan && def && m.asks(*plan) && !m.asks(*def));
        CHECK(t.pane.pick("mode", "accept-edits", send));
        t.take(send);
        t.answer("session/set_mode", Json::object());
        t.update("old", Json::object({{"sessionUpdate", "current_mode_update"},
                                      {"currentModeId", "accept-edits"}}));
        CHECK(t.say("edit"));
        t.update("old", tool("e7", "edit", "completed", "/work/a.py"));
        t.endTurn();
        CHECK(marks(t) == 1 && t.mode().standsOut && !t.mode().seenUnasked);
        // The mark lasts the pane's life, a new process included.
        t.pane.exited(0, "");
        t.take(t.pane.started(kPaneAgy));
        CHECK((t.mode().actedUnasked == std::vector<std::string>{"default"}) || t.mode().id.empty());
        // A path given relative is the folder's.
        Talk r;
        r.start();
        r.answer("session/new", setupWith("s1", "default"));
        CHECK(r.say("go"));
        r.update("s1", tool("e1", "edit", "completed", "a.py"));
        CHECK(marks(r) == 1 && r.lastRow().find("edited a.py") != std::string::npos);
    }

    GROUP("acp-modes:foreseen");
    {
        // Before any edit, Default is marked when the agent's own rule says
        // it will edit files in the folder without asking
        // (AntigravityGrants.h), with the reason, for as long as that holds.
        const std::string kTemp =
            "This folder is inside the temporary folder, where Antigravity writes without asking";
        auto grants = [](const std::string &temp, const std::string &settings = "") {
            EditGrants g;
            g.known = true;
            g.tempDir = temp;
            g.home = "/Users/me";
            g.rules = AntigravityGrants::parseSettings(settings);
            return g;
        };
        Talk t;
        t.start();
        t.answer("session/new", setupWith("s1", "default"));
        // Nothing known (Claude Code, or no grants given yet): nothing foreseen.
        CHECK(!t.mode().standsOut && t.mode().foreseenUnasked.empty() && !t.pane.forecast().unasked);
        // The folder outside the temp folder: Default asks.
        t.pane.setGrants(grants("/private/var/folders/xy/T"));
        CHECK(!t.mode().standsOut && !t.mode().foreseen && t.mode().foreseenUnasked.empty());
        // The same folder through a symlink into the temp folder.
        uint64_t v = t.pane.version();
        t.pane.setGrants(grants("/private/var/folders/xy/T"),
                         [](const std::string &f) {
                             return f == "/work" ? std::string("/var/folders/xy/T/work") : f;
                         });
        Picker m = t.mode();
        CHECK(m.current == "default" && m.standsOut && m.foreseen && !m.seenUnasked);
        CHECK((m.foreseenUnasked == std::vector<std::string>{"default"}) && m.foreseenWhy == kTemp);
        CHECK(m.actedUnasked.empty());
        const Choice *def = m.choice("default"), *plan = m.choice("plan");
        CHECK(def && plan && !m.asks(*def) && m.asks(*plan) && modeAsks(*def));
        // The same grants again change nothing; a settings file that
        // changed does.
        t.pane.setGrants(grants("/private/var/folders/xy/T"));
        CHECK(t.pane.version() == v && !t.mode().foreseen);
        t.pane.setGrants(grants("/private/var/folders/xy/T",
                                "{\"permissions\":{\"allow\":[\"write_file(/work)\"]}}"));
        CHECK(t.pane.version() != v);
        m = t.mode();
        CHECK(m.foreseen && m.standsOut &&
              m.foreseenWhy == "Antigravity's settings allow writing here without asking: "
                               "write_file(/work)");
        // An ask rule takes it away; always-proceed marks every mode that
        // says it asks.
        t.pane.setGrants(grants("/private/var/folders/xy/T",
                                "{\"permissions\":{\"allow\":[\"write_file(*)\"],"
                                "\"ask\":[\"write_file(/work)\"]}}"));
        CHECK(!t.mode().foreseen && !t.mode().standsOut);
        t.pane.setGrants(grants("/x", "{\"toolPermission\":\"always-proceed\"}"));
        CHECK((t.mode().foreseenUnasked == std::vector<std::string>{"default", "plan"}) &&
              t.mode().foreseen);
        // A pick of a foreseen mode stands out while it is on its way.
        t.pane.setGrants(grants("/x", "{\"permissions\":{\"allow\":[\"write_file(/)\"]}}"));
        std::vector<std::string> send;
        CHECK(t.pane.pick("mode", "plan", send));
        t.take(send);
        t.answer("session/set_mode", Json::object());
        t.update("s1", Json::object({{"sessionUpdate", "current_mode_update"},
                                     {"currentModeId", "plan"}}));
        CHECK(!t.mode().standsOut && !t.mode().foreseen);
        CHECK(t.pane.pick("mode", "default", send));
        t.take(send);
        CHECK(t.mode().wantedName == "Default" && t.mode().standsOut && !t.mode().foreseen);
        t.answer("session/set_mode", Json::object());
        t.update("s1", Json::object({{"sessionUpdate", "current_mode_update"},
                                     {"currentModeId", "default"}}));
        CHECK(t.mode().foreseen);
        // The after-the-fact mark is kept beside it: an edit unasked in the
        // folder is still said, and marks the mode as seen too.
        CHECK(t.say("go"));
        t.update("s1", Json::object({{"sessionUpdate", "tool_call"}, {"toolCallId", "e1"},
                                     {"kind", "edit"}, {"status", "completed"},
                                     {"locations", Json::array().push(
                                                       Json::object({{"path", "/work/a.py"}}))}}));
        CHECK(t.lastRow().find("Antigravity edited a.py without asking you.") == 0);
        t.endTurn();
        CHECK(t.mode().seenUnasked && t.mode().foreseen);
        // The forecast follows the conversation's folder: a new one
        // elsewhere is not covered by write_file(/work).
        Talk u;
        u.start();
        u.answer("session/new", setupWith("s1", "default"));
        u.pane.setGrants(grants("/private/var/folders/xy/T",
                                "{\"permissions\":{\"allow\":[\"write_file(/work)\"]}}"));
        CHECK(u.mode().foreseen);
        CHECK(u.say("hi"));
        u.endTurn();
        u.pane.setFolder("/elsewhere");
        CHECK(u.mode().foreseen);   // the one on show keeps its own folder
        send.clear();
        u.pane.newConversation(send);
        u.take(send);
        u.answer("session/new", setupWith("s2", "default"));
        CHECK(u.pane.folder() == "/elsewhere" && !u.mode().foreseen && !u.mode().standsOut);
        // Not known: nothing foreseen, whatever the folder.
        EditGrants none = grants("/");
        none.known = false;
        u.pane.setGrants(none);
        CHECK(!u.pane.forecast().unasked && u.mode().foreseenUnasked.empty());
    }

    GROUP("acp-pane:temp-grant-judged");
    {
        // agy writes unasked under its temp folder wherever the conversation's
        // folder is (the evidence's run 7): an edit there, outside the
        // folder, that completes unasked in a turn of ours marks the mode
        // too. Not one in the agent's own data folder (Plan's plan), not
        // one asked about, not a command, not a replayed history, and not
        // while the agent's rule is not known.
        auto tool = [](const std::string &id, const std::string &kind, const std::string &path) {
            Json u = Json::object({{"sessionUpdate", "tool_call"}, {"toolCallId", id},
                                   {"title", "File"}, {"kind", kind}, {"status", "completed"}});
            if (!path.empty())
                u.set("locations", Json::array().push(Json::object({{"path", path}})));
            return u;
        };
        auto marks = [](const Talk &t) {
            size_t n = 0;
            for (const PaneRow &r : t.pane.rows())
                n += r.kind == PaneRow::Kind::Notice &&
                     r.text.find("without asking you") != std::string::npos;
            return n;
        };
        EditGrants g;
        g.known = true;
        g.tempDir = "/private/var/folders/xy/T";
        g.ownDir = "/private/var/folders/xy/T/gem/antigravity-cli";
        // Not known: an edit under the temp folder outside /work is left out.
        Talk n;
        n.start();
        n.answer("session/new", setupWith("s1", "default"));
        CHECK(n.say("go"));
        n.update("s1", tool("e1", "edit", "/var/folders/xy/T/outside/words.txt"));
        n.endTurn();
        CHECK(marks(n) == 0);
        // A replayed history is not judged.
        Talk t;
        t.pane.setGrants(g);
        t.pane.restore({"old", "Old", ""});
        t.pane.wake();
        t.start();
        t.update("old", tool("h1", "edit", "/var/folders/xy/T/outside/old.txt"));
        t.answer("session/load", setupWith("old", "default"));
        CHECK(marks(t) == 0 && !t.mode().standsOut);
        // Its own data folder, a file outside both, a command: none.
        CHECK(t.say("go"));
        t.update("old", tool("p1", "edit",
                             "/var/folders/xy/T/gem/antigravity-cli/brain/s/implementation_plan.md"));
        t.update("old", tool("o1", "edit", "/Users/me/other/words.txt"));
        t.update("old", tool("x1", "execute", "/var/folders/xy/T/outside"));
        t.endTurn();
        CHECK(marks(t) == 0 && !t.mode().standsOut);
        // The temp folder, outside the conversation's folder: marked.
        CHECK(t.say("again"));
        t.update("old", tool("e2", "edit", "/var/folders/xy/T/outside/words.txt"));
        CHECK(marks(t) == 1);
        CHECK(t.lastRow() == "Antigravity edited /var/folders/xy/T/outside/words.txt without asking "
                             "you. In Default mode it does not ask before every edit, so the mode "
                             "is marked.");
        t.endTurn();
        CHECK(t.mode().seenUnasked && t.mode().standsOut && !t.mode().foreseen);
        if (marks(t) != 1) std::printf("%s", paneRowsText(t.pane).c_str());
    }

    GROUP("acp-sessions:replay-load");
    {
        // agy's own replay, by a window that had this conversation open.
        const std::vector<Json> rows = agyReviewFixture("acp/load-resume.jsonl");
        const std::string id = "f5838d05-5af6-48fd-a670-e3bb4b0f2794";
        Pane p("/private/tmp/agy-probe/work");
        p.restore({id, "Run Shell Command Ls", ""});
        CHECK(!p.needsProcess() && p.title() == "Run Shell Command Ls" && p.saved().id == id);
        CHECK(p.status() == "Click in the box, or send a message, to open this conversation again." &&
              !p.statusIsProblem());
        p.wake();
        CHECK(p.needsProcess() && p.status().empty());
        std::vector<std::string> out = p.started(kPaneAgy);
        CHECK(!p.needsProcess());
        out = p.receive(rows[1]["msg"].dump());
        CHECK(out.size() == 1);
        Json asked;
        Json::parse(out.empty() ? "null" : out[0], asked);
        CHECK(asked == rows[2]["msg"]);   // word for word what the probe sent
        CHECK(p.status() == "Opening “Run Shell Command Ls”…" && p.switching());
        for (size_t k = 3; k < 7; ++k) p.receive(rows[k]["msg"].dump());
        CHECK(p.rows().empty());          // the replay shows once it is whole
        p.receive(rows[7]["msg"].dump());
        CHECK(p.state() == S::Ready && p.status().empty() && !p.switching());
        CHECK(p.rows().size() == 4 && p.title() == "Run Shell Command Ls" && p.saved().id == id);
        CHECK(paneRowsText(p).find("you: Run the shell command ls") == 0);
        CHECK(p.news() == PaneNews::None);
        // The process ends and the next prompt goes on with session/resume,
        // the rows as they were.
        p.exited(1, "");
        std::vector<std::string> send;
        CHECK(p.submit("more", send) && p.needsProcess());
        p.started(kPaneAgy);
        CHECK(p.title() == "Run Shell Command Ls");
        out = p.receive(rows[1]["msg"].dump());
        Json::parse(out.empty() ? "null" : out[0], asked);
        CHECK(asked["method"].asString() == "session/resume" && asked["params"] == rows[8]["msg"]["params"]);
        Json ok = rows[9]["msg"];
        ok.set("id", asked["id"]);
        out = p.receive(ok.dump());
        CHECK(out.size() == 1 && out[0].find("session/prompt") != std::string::npos);
        CHECK(p.rows().size() == 6);      // four, "ended", and the prompt
        p.receive(rows[10]["msg"].dump());
        CHECK(p.title() == "Run Shell Command Ls" && p.state() == S::Running);
    }

    GROUP("acp-sessions:list");
    {
        Talk t;
        t.start();
        t.answer("session/new", setupWith("s1", "default"));
        std::vector<std::string> send;
        t.pane.listPast(send);
        t.take(send);
        CHECK(t.pane.past().state == L::Loading &&
              t.last("session/list")["params"]["cwd"].asString() == "/work");
        // agy's recorded answer, then a second page with an older one, the
        // same one again and this pane's own, which has had no prompt.
        Json page;
        for (const Json &row : agyReviewFixture("acp/cancel-config-list.jsonl"))
            if (row["msg"]["result"].has("sessions")) page = row["msg"]["result"];
        page.set("nextCursor", "p2");
        t.answer("session/list", page);
        CHECK(t.pane.past().state == L::Loading &&
              t.last("session/list")["params"]["cursor"].asString() == "p2");
        Json two;
        Json::parse("{\"sessions\":[{\"sessionId\":\"old\",\"cwd\":\"/work\",\"updatedAt\":"
                    "\"2026-12-01T00:00:00Z\"},{\"sessionId\":\"new\",\"cwd\":\"/work\",\"title\":"
                    "\"N\",\"updatedAt\":\"2026-12-22T00:00:00Z\"},{\"sessionId\":\"s1\"},"
                    "{\"sessionId\":\"old\"}]}",
                    two);
        t.answer("session/list", two);
        const PastList &l = t.pane.past();
        CHECK(l.state == L::Ready && l.sessions.size() == 3);
        if (l.sessions.size() == 3)
            CHECK(l.sessions[0].sessionId == "new" && l.sessions[1].title == "Run Shell Command Ls" &&
                  l.sessions[2].sessionId == "old");
        // None, a failure, and an agent without the ability.
        send.clear();
        t.pane.listPast(send);
        t.take(send);
        t.answer("session/list", Json::object({{"sessions", Json::array()}}));
        CHECK(l.state == L::Ready && l.sessions.empty() &&
              l.message == "No past conversations in this folder.");
        send.clear();
        t.pane.listPast(send);
        t.take(send);
        t.refuse("session/list", "database is locked");
        CHECK(l.state == L::Failed &&
              l.message == "Antigravity could not list its conversations: database is locked.");
        CHECK(t.pane.rows().empty());   // said in the list, not in the conversation
        Talk u;
        u.pane.listPast(send = {});
        CHECK(send.empty() && u.pane.needsProcess() && u.pane.past().state == L::Loading);
        u.start("{\"loadSession\":true}");
        CHECK(u.count("session/list") == 0 && u.pane.past().state == L::Unsupported &&
              u.pane.past().message == "Antigravity does not offer its past conversations.");
        // Asked before the agent runs, it is listed as soon as it does; and
        // an agent that cannot start says so there.
        Talk v;
        v.pane.listPast(send = {});
        v.start();
        CHECK(v.count("session/list") == 1);
        Talk w;
        w.pane.listPast(send = {});
        w.take(w.pane.started(kPaneAgy));
        w.pane.exited(127, "zsh:1: command not found: agy");
        CHECK(w.pane.past().state == L::Failed &&
              w.pane.past().message.find("agy is not installed") == 0 && !w.pane.needsProcess());
    }

    GROUP("acp-sessions:switch");
    {
        Talk t;
        t.start();
        t.answer("session/new", setupWith("s1", "default"));
        CHECK(t.pane.saved().empty());   // nothing said in it yet
        std::vector<std::string> send;
        t.pane.newConversation(send);
        CHECK(send.empty());             // it is a new one
        CHECK(t.say("one") && t.pane.saved().id == "s1");
        CHECK(t.pane.news() == PaneNews::Working);
        CHECK(t.pane.switchWarning() == "Antigravity is still working in this conversation. Leaving "
                                        "it stops the turn.");
        const uint64_t key = t.pane.items()[0].key;
        t.pane.openPast({"s1", "", ""}, send);
        CHECK(send.empty());             // on show already
        t.pane.openPast({"old", "Old One", "/work/tree"}, send);
        t.take(send);
        CHECK(t.count("session/cancel") == 1 &&
              t.last("session/load")["params"]["cwd"].asString() == "/work/tree");
        // The old one stays until the other is here.
        CHECK(t.pane.title().empty() && t.pane.rows().size() == 1 && t.pane.switching() &&
              t.pane.status() == "Opening “Old One”…" && t.pane.saved().id == "old");
        t.endTurn("cancelled");
        CHECK(t.lastRow() == "Stopped." && t.pane.news() == PaneNews::None);
        CHECK(t.say("to the old one") && t.count("session/prompt") == 1);
        t.update("old", Json::object({{"sessionUpdate", "user_message_chunk"},
                                      {"content", textBlock("long ago")}}));
        t.answer("session/load", setupWith("old", "default"));
        CHECK(t.last("session/prompt")["params"]["sessionId"].asString() == "old" &&
              t.count("session/prompt") == 2);
        CHECK(t.pane.title() == "Old One" && t.pane.folder() == "/work/tree" &&
              t.pane.rows().size() == 2 && t.pane.rows()[0].text == "long ago");
        CHECK(t.pane.items()[0].key != key);
        t.endTurn();
        CHECK(t.pane.news() == PaneNews::Done && t.pane.switchWarning().empty());
        // One that is gone: said, and nothing else changes.
        send.clear();
        t.pane.openPast({"gone", "Gone", ""}, send);
        t.take(send);
        t.refuse("session/load", "session not found");
        CHECK(t.lastRow() == "“Gone” could not be opened: session not found." &&
              t.pane.title() == "Old One" && t.pane.canSubmit() && !t.pane.switching());
        // An answer to a request since replaced by another is not taken.
        send.clear();
        t.pane.openPast({"a", "A", ""}, send);
        t.take(send);
        const Json late = t.last("session/load");
        send.clear();
        t.pane.newConversation(send);
        t.take(send);
        CHECK(t.pane.status() == "Starting a new conversation…");
        Json options = Json::array();
        options.push(Json::object({{"optionId", "allow"}, {"name", "Allow"}, {"kind", "allow_once"}}));
        t.take(t.pane.receive(
            Json::object({{"jsonrpc", "2.0"}, {"id", late["id"]}, {"result", Json::object()}}).dump()));
        CHECK(t.pane.title() == "Old One");
        t.answer("session/new", setupWith("s2", "default"));
        CHECK(t.pane.sessionId() == "s2" && t.pane.rows().empty() && t.pane.title().empty() &&
              t.pane.folder() == "/work");
        // An agent that can do neither says so.
        Talk u;
        u.start("{}");
        u.answer("session/new", setupWith("s1", "default"));
        send.clear();
        u.pane.openPast({"old", "Old", ""}, send);
        CHECK(send.empty() && u.lastRow() == "Antigravity cannot open its past conversations.");
        // Only resume: opened, and it says what is missing.
        Talk r;
        r.start("{\"sessionCapabilities\":{\"resume\":{}}}");
        r.answer("session/new", setupWith("s1", "default"));
        send.clear();
        r.pane.openPast({"old", "Old", ""}, send);
        r.take(send);
        r.answer("session/resume", setupWith("old", "default"));
        CHECK(r.pane.title() == "Old" && r.lastRow().find("does not send the earlier") !=
                                             std::string::npos);
    }

    GROUP("acp-sessions:restart");
    {
        // Gone when the window comes back: said, and a new conversation; the
        // prompt that was for the old one is not sent into it.
        Talk t;
        t.remembered = "plan";
        t.pane.restore({"gone", "Gone", ""});
        CHECK(t.say("go on") && t.pane.needsProcess());
        t.start();
        t.refuse("session/load", "session not found");
        CHECK(t.count("session/new") == 1);
        t.answer("session/new", setupWith("s1", "default"));
        CHECK(t.pane.state() == S::Ready || t.count("session/set_mode") == 1);
        t.answer("session/set_mode", Json::object());
        CHECK(t.count("session/prompt") == 0 && t.pane.canSubmit() && t.pane.saved().empty());
        const std::vector<PaneRow> rows = t.pane.rows();
        CHECK(rows.size() == 3 && rows[0].text == "go on" && rows[1].text == "Not sent." &&
              rows[2].text == "“Gone” could not be opened: session not found. This is a new "
                              "conversation.");
        // Not signed in: it is kept for the next try.
        Talk u;
        u.pane.restore({"old", "Old", ""});
        u.pane.wake();
        u.start();
        u.refuse("session/load", "Authentication required", -32000);
        CHECK(u.pane.state() == S::NotSignedIn && u.count("session/new") == 0 &&
              u.pane.saved().id == "old");
        u.pane.stopping();
        u.pane.exited(143, "");
        u.say("again");
        u.start();
        CHECK(u.count("session/load") == 2);
        // A mode the user picked is on again after a crash; the agent's own
        // change is not brought back.
        Talk v;
        v.start();
        v.answer("session/new", setupWith("s1", "default"));
        std::vector<std::string> send;
        v.pane.pick("mode", "accept-edits", send);
        v.take(send);
        v.answer("session/set_mode", Json::object());
        v.say("one");
        v.endTurn();
        v.pane.exited(1, "");
        CHECK(v.pane.pickers().empty());
        v.say("two");
        v.start();
        v.answer("session/resume", setupWith("s1", "default"));
        CHECK(v.count("session/set_mode") == 2 && v.count("session/prompt") == 1);
        v.answer("session/set_mode", Json::object());
        CHECK(v.mode().currentName == "Accept edits" && v.count("session/prompt") == 2);
        v.update("s1", Json::object({{"sessionUpdate", "current_mode_update"},
                                     {"currentModeId", "auto"}}));
        v.pane.exited(1, "");
        CHECK(v.pane.news() == PaneNews::Done);
        v.say("three");
        v.start();
        v.answer("session/resume", setupWith("s1", "default"));
        CHECK(v.count("session/set_mode") == 2 && v.mode().currentName == "Default");
        // New Conversation with nothing running starts one, the old rows gone.
        v.pane.stopping();
        v.pane.exited(143, "");
        send.clear();
        v.pane.newConversation(send);
        CHECK(v.pane.rows().empty() && v.pane.needsProcess() && v.pane.saved().empty());
        v.start();
        CHECK(v.count("session/new") == 2);
    }
    GROUP("acp-pane:idle-verdict");
    {
        // agent.conversation-idle-minutes: 30 by default, fractions, 0 never.
        CHECK(parseSettings("").conversationIdleMinutes() == 30);
        CHECK(parseSettings("agent.conversation-idle-minutes = 0.5\n").conversationIdleMinutes() == 0.5);
        CHECK(parseSettings("agent.conversation-idle-minutes = 0\n").conversationIdleMinutes() == 0);
        for (const char *bad : {"-1", "soon", "10081"}) {
            std::vector<SettingsError> errs;
            Settings b = parseSettings(std::string("agent.conversation-idle-minutes = ") + bad + "\n",
                                       &errs);
            CHECK(errs.size() == 1 && b.conversationIdleMinutes() == 30);
        }
        // Never, not yet, now, and busy.
        CHECK(!idleVerdict({0, 1e9, true, false}).stop && idleVerdict({0, 1e9, true, false}).checkAfter < 0);
        CHECK(!idleVerdict({std::nan(""), 1e9, true, false}).stop);
        IdleVerdict v = idleVerdict({30, 600, true, false});
        CHECK(!v.stop && v.checkAfter == 1200);
        v = idleVerdict({30, 1800, true, false});
        CHECK(v.stop && v.checkAfter < 0);
        v = idleVerdict({30, 4000, false, false});   // a turn, a request, a prompt on its way
        CHECK(!v.stop && v.checkAfter == kIdleBusyRecheck);
        v = idleVerdict({30, 4000, true, true});     // a message being written
        CHECK(!v.stop && v.checkAfter == kIdleBusyRecheck);
        v = idleVerdict({0.1, 7, false, false});     // fewer minutes than the recheck
        CHECK(!v.stop && v.checkAfter == 6);
        CHECK(idleSpan(30) == "30 minutes" && idleSpan(1) == "a minute" && idleSpan(0.5) == "30 seconds" &&
              idleSpan(0.01) == "a second" && idleSpan(180) == "3 hours" && idleSpan(60.2) == "60 minutes");
    }

    GROUP("acp-pane:idle-stop");
    {
        // Nothing to do, stopped, said calmly, and going on with the next
        // message in a new process (session/resume), the rows kept.
        Talk t;
        t.start();
        CHECK(!t.pane.canRest());   // no session yet
        t.answer("session/new", setupWith("s1", "default"));
        CHECK(t.pane.canRest());
        const uint64_t a0 = t.pane.activity();
        CHECK(t.say("one") && !t.pane.canRest() && t.pane.activity() != a0);
        CHECK(!t.pane.stoppingIdle(30));   // never during a turn
        t.update("s1", Json::object({{"sessionUpdate", "agent_message_chunk"},
                                     {"content", Json::object({{"type", "text"}, {"text", "Hi."}})}}));
        const uint64_t a1 = t.pane.activity();
        t.endTurn();
        CHECK(t.pane.canRest() && t.pane.activity() != a1);
        // A notification that changes no state is no use.
        const uint64_t a2 = t.pane.activity();
        t.update("s1", Json::object({{"sessionUpdate", "usage_update"}, {"used", 10}, {"size", 100}}));
        CHECK(t.pane.activity() == a2);
        const PaneNews news = t.pane.news();
        CHECK(t.pane.stoppingIdle(30) && !t.pane.canRest() && !t.pane.stoppingIdle(30));
        t.pane.exited(0, "");
        CHECK(t.pane.state() == S::Resting && !t.pane.processRunning() && !t.pane.needsProcess());
        CHECK(!t.pane.statusIsProblem());
        CHECK(t.pane.status() == "Antigravity was stopped after 30 minutes with nothing to do, to save "
                                 "memory. Your next message starts it again, and the conversation goes on.");
        CHECK(t.pane.news() == news && t.pane.saved().id == "s1");
        std::vector<PaneRow> rows = t.pane.rows();
        CHECK(rows.size() == 2 && rows[0].text == "one" && rows[1].text == "Hi.");
        CHECK(t.say("two") && t.pane.needsProcess());
        t.start();
        CHECK(t.count("session/resume") == 1 && t.last("session/resume")["params"]["sessionId"].asString() == "s1");
        t.answer("session/resume", setupWith("s1", "default"));
        CHECK(t.count("session/prompt") == 2 && t.pane.state() == S::Running && t.pane.status() == "Antigravity is working…");
        t.endTurn();
        rows = t.pane.rows();
        CHECK(rows.size() == 3 && rows[0].text == "one" && rows[1].text == "Hi." && rows[2].text == "two");

        // An agent without session/resume opens it with session/load.
        Talk l;
        l.start("{\"loadSession\":true}");
        l.answer("session/new", setupWith("s1", "default"));
        l.say("one");
        l.endTurn();
        CHECK(l.pane.stoppingIdle(0.5));
        l.pane.exited(143, "");
        CHECK(l.pane.status().find("after 30 seconds with nothing to do") != std::string::npos);
        l.say("two");
        l.start("{\"loadSession\":true}");
        CHECK(l.count("session/load") == 1 && l.count("session/resume") == 0);

        // A message sent while it ends waits for the next start, not into
        // the process going.
        Talk m;
        m.start();
        m.answer("session/new", setupWith("s1", "default"));
        m.say("one");
        m.endTurn();
        CHECK(m.pane.stoppingIdle(30));
        CHECK(m.say("late") && m.count("session/prompt") == 1 && !m.pane.needsProcess());
        m.pane.exited(0, "");
        CHECK(m.pane.state() == S::Resting && m.pane.needsProcess());
        m.start();
        m.answer("session/resume", setupWith("s1", "default"));
        CHECK(m.count("session/prompt") == 2 && m.last("session/prompt")["params"]["prompt"][0]["text"].asString() == "late");

        // The user's own Stop is still "stopped", and a message typed while
        // it ends is not sent.
        Talk u;
        u.start();
        u.answer("session/new", setupWith("s1", "default"));
        u.pane.stopping();
        CHECK(!u.pane.canRest());
        u.say("late");
        u.pane.exited(143, "");
        CHECK(u.pane.state() == S::Stopped && u.count("session/prompt") == 0 && u.lastRow() == "Not sent.");
    }

    GROUP("acp-pane:idle-held");
    {
        // What holds it: a permission request, a denial's reason waiting, a
        // prompt waiting for the session, a pick on its way, a list asked.
        Talk t;
        t.start();
        CHECK(t.say("early") && !t.pane.canRest());   // waits for the session
        t.answer("session/new", setupWith("s1", "default"));
        CHECK(t.pane.state() == S::Running && !t.pane.canRest());
        Json options = Json::array();
        options.push(Json::object({{"optionId", "allow"}, {"name", "Allow"}, {"kind", "allow_once"}}));
        options.push(Json::object({{"optionId", "deny"}, {"name", "Deny"}, {"kind", "reject_once"}}));
        const uint64_t a0 = t.pane.activity();
        t.take(t.pane.receive(
            Json::object({{"jsonrpc", "2.0"},
                          {"id", "1"},
                          {"method", "session/request_permission"},
                          {"params",
                           Json::object({{"sessionId", "s1"},
                                         {"toolCall", Json::object({{"toolCallId", "c1"}})},
                                         {"options", options}})}})
                .dump()));
        CHECK(t.pane.asksWaiting() == 1 && t.pane.activity() != a0 && !t.pane.canRest());
        Ask ask;
        std::vector<std::string> send;
        CHECK(t.pane.ask(&ask) && t.pane.answer(ask.id, "deny", "not that", send));
        t.take(send);
        CHECK(!t.pane.canRest());   // the turn, then its reason
        t.endTurn();
        CHECK(t.count("session/prompt") == 2 && !t.pane.canRest());   // the reason went
        t.endTurn();
        CHECK(t.pane.canRest());
        send.clear();
        CHECK(t.pane.pick("mode", "plan", send));
        t.take(send);
        CHECK(!t.pane.canRest() && !t.pane.stoppingIdle(30));
        t.answer("session/set_mode", Json::object());
        CHECK(t.pane.canRest());
        send.clear();
        t.pane.listPast(send);
        t.take(send);
        CHECK(!t.pane.canRest());
        t.answer("session/list", Json::object({{"sessions", Json::array()}}));
        CHECK(t.pane.canRest());
        // Going to another conversation holds it until that one is ready.
        send.clear();
        t.pane.newConversation(send);
        t.take(send);
        CHECK(!t.pane.canRest());
        t.answer("session/new", setupWith("s2", "default"));
        // ...and the mode last picked, set before anything else.
        CHECK(t.count("session/set_mode") == 2 && !t.pane.canRest());
        t.answer("session/set_mode", Json::object());
        CHECK(t.pane.canRest());
    }
}
