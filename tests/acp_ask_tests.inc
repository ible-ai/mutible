// acp_ask_tests.inc — the `acp-ask:*` groups of run_tests.cpp (AcpAsk.h: a
// permission request as the user is asked it; AcpPane.h: which one waits,
// and answering it). Included after acp_pane_tests.inc, whose replay it
// uses.
//
// Every recorded `agy acp` session with permission requests is replayed,
// each request answered through the pane as the probe answered it, and what
// the user would have been shown is checked. Then what agy was not recorded
// doing: a denial's reason, late presses, other options, edits with no one
// place, arguments that need writing out.

#include "AcpAsk.h"

namespace {

std::string askInit() {
    return "{\"jsonrpc\":\"2.0\",\"id\":1,\"result\":{\"protocolVersion\":1}}";
}
std::string askNew() { return "{\"jsonrpc\":\"2.0\",\"id\":2,\"result\":{\"sessionId\":\"s1\"}}"; }

// A pane with a session and a turn running (its prompt has request id 3).
void askPane(Acp::Pane &p, const std::string &prompt = "go") {
    std::vector<std::string> send;
    p.started(kPaneAgy);
    p.receive(askInit());
    p.receive(askNew());
    CHECK(p.submit(prompt, send) && p.turnRunning());
}

Json askOptions() {
    Json o = Json::array();
    o.push(Json::object({{"optionId", "allow"}, {"name", "Allow"}, {"kind", "allow_once"}}));
    o.push(Json::object({{"optionId", "deny"}, {"name", "Deny"}, {"kind", "reject_once"}}));
    return o;
}

// A permission request for `toolCall`.
std::string askLine(const Json &id, Json toolCall, Json options = askOptions()) {
    if (!toolCall.has("toolCallId")) toolCall.set("toolCallId", "call_" + id.dump());
    return Json::object({{"jsonrpc", "2.0"},
                         {"id", id},
                         {"method", "session/request_permission"},
                         {"params", Json::object({{"sessionId", "s1"},
                                                  {"toolCall", std::move(toolCall)},
                                                  {"options", std::move(options)}})}})
        .dump();
}

Json askCommand(const std::string &line) {
    return Json::object({{"name", "run_command"},
                         {"kind", "execute"},
                         {"title", line},
                         {"rawInput", Json::object({{"CommandLine", line}})}});
}

Json askDiff(const std::string &path, const std::string &oldText, const std::string &newText) {
    return Json::object(
        {{"type", "diff"}, {"path", path}, {"oldText", oldText}, {"newText", newText}});
}

Json askEdit(std::vector<Json> diffs, Json rawInput = Json::object()) {
    Json content = Json::array();
    for (Json &d : diffs) content.push(std::move(d));
    return Json::object({{"name", "edit_file"},
                         {"kind", "edit"},
                         {"content", content},
                         {"rawInput", std::move(rawInput)}});
}

std::string turnEnd(int id, const std::string &reason) {
    return Json::object({{"jsonrpc", "2.0"},
                         {"id", id},
                         {"result", Json::object({{"stopReason", reason}})}})
        .dump();
}

// The one request waiting, from a tool call alone.
Acp::Ask askOf(Json toolCall, Json options = askOptions()) {
    Acp::Pane p("/work");
    askPane(p);
    p.receive(askLine("1", std::move(toolCall), std::move(options)));
    Acp::Ask a;
    CHECK(p.ask(&a));
    return a;
}

Acp::FileNow askFile(const std::string &text) {
    Acp::FileNow f;
    f.exists = true;
    f.text = text;
    return f;
}

}  // namespace

static void testAcpAsk() {
    using namespace Acp;
    using K = Ask::Kind;

    GROUP("acp-ask:replay-allow");
    {
        // A read, then an edit, allowed: the hunk in the file as it was is
        // the file agy then wrote.
        const std::vector<Json> msgs = agyFromAgent(agyReviewFixture("acp/read-edit.jsonl"));
        const AgyDiff done = agyDiff(msgs, "a.py", "completed");
        PaneReplay r;
        paneReplay(r, "acp/read-edit.jsonl");
        CHECK(r.mismatches.empty() && r.out.empty() && r.asks.size() == 1 && done.found);
        CHECK(r.pane.askId() == 0 && r.pane.asksWaiting() == 0 && r.pane.status().empty());
        if (r.asks.size() == 1) {
            const Ask &a = r.asks[0];
            CHECK(a.kind == K::Edit && a.path == "/private/tmp/agy-probe/work/a.py" && a.id != 0);
            AskText before = askText(a, nullptr);
            CHECK(before.headline == "Antigravity wants to edit a.py." && before.code.empty());
            const EditPlan plan = placeEdit(a, askFile(done.oldText));
            CHECK(plan.placed && plan.exists && !plan.replacesAll);
            CHECK(plan.before == done.oldText && plan.after == done.newText);
            const AskText t = askText(a, &plan);
            CHECK(t.headline == "Antigravity wants to edit a.py." && t.code.empty() &&
                  t.detail.empty() && t.warning.empty());
            CHECK(t.buttons.size() == 2);
            if (t.buttons.size() == 2) {
                CHECK(t.buttons[0].title == "Allow" && t.buttons[0].optionId == "allow" &&
                      t.buttons[0].allows && t.buttons[0].primary);
                CHECK(t.buttons[1].title == "Deny" && t.buttons[1].optionId == "deny" &&
                      !t.buttons[1].allows && t.buttons[1].primary);
            }
            CHECK(t.primary(true) == &t.buttons[0] && t.primary(false) == &t.buttons[1]);
        }
    }

    GROUP("acp-ask:replay-deny");
    {
        // An edit allowed, a new file denied (the turn then ends with no
        // reply), a command allowed.
        const std::vector<Json> msgs = agyFromAgent(agyReviewFixture("acp/attach-deny-run.jsonl"));
        const AgyDiff done = agyDiff(msgs, "b.py", "completed");
        PaneReplay r;
        paneReplay(r, "acp/attach-deny-run.jsonl");
        CHECK(r.mismatches.empty() && r.out.empty() && r.asks.size() == 3 && done.found);
        if (r.asks.size() == 3) {
            CHECK(r.asks[0].id != r.asks[1].id && r.asks[1].id != r.asks[2].id);
            const EditPlan edit = placeEdit(r.asks[0], askFile(done.oldText));
            CHECK(edit.placed && edit.after == done.newText);
            const Ask &made = r.asks[1];
            CHECK(made.kind == K::Edit && made.diffs.size() == 1 && !made.diffs[0].hasOld);
            const EditPlan create = placeEdit(made, FileNow());
            CHECK(create.placed && !create.exists && create.before.empty() &&
                  create.after == "print('hi')\n");
            CHECK(askText(made, &create).headline == "Antigravity wants to create c.py.");
            // The same file there already: all of it is replaced.
            const EditPlan over = placeEdit(made, askFile("old\n"));
            CHECK(over.placed && over.replacesAll && over.before == "old\n" &&
                  over.after == "print('hi')\n");
            CHECK(askText(made, &over).headline ==
                  "Antigravity wants to replace everything in c.py.");
            const Ask &run = r.asks[2];
            CHECK(run.kind == K::Command && run.command == "ls" &&
                  run.commandFolder == "/private/tmp/agy-probe/work");
            const AskText t = askText(run, nullptr);
            CHECK(t.headline == "Antigravity wants to run a command." && t.code == "ls" &&
                  t.detail == "In /private/tmp/agy-probe/work");
        }
        // The denied call's row, and nothing after it in that turn.
        bool failed = false;
        for (const PaneRow &row : r.pane.rows())
            if (row.kind == PaneRow::Kind::Tool && row.text == "File c.py") failed = row.problem;
        CHECK(failed);
    }

    GROUP("acp-ask:replay-mcp");
    {
        // Three MCP tools, the first two asked at once.
        PaneReplay r;
        paneReplay(r, "acp/ide-mcp-acp.jsonl");
        CHECK(r.mismatches.empty() && r.asks.size() == 3);
        if (r.asks.size() == 3) {
            CHECK(r.asks[0].kind == K::McpTool && r.asks[0].server == "ide-tools" &&
                  r.asks[0].tool == "getCurrentSelection" && r.asks[1].tool == "getDiagnostics");
            const AskText t = askText(r.asks[0], nullptr);
            CHECK(t.headline == "Antigravity wants to use getCurrentSelection from the MCP server "
                                "ide-tools.");
            CHECK(t.detail == "With these arguments:" &&
                  t.code == "toolSummary: Get current editor selection");
        }
        PaneReplay h;
        paneReplay(h, "acp/session-mcp-http-acp.jsonl");
        CHECK(h.mismatches.empty() && h.asks.size() == 2);
        if (h.asks.size() == 2) {
            CHECK(h.asks[0].kind == K::McpTool && h.asks[0].server == "mutible" &&
                  h.asks[0].tool == "getCurrentSelection" && h.asks[0].arguments.empty());
            CHECK(askText(h.asks[0], nullptr).detail == "With no arguments.");
        }
    }

    GROUP("acp-ask:order-and-late");
    {
        Pane p("/work");
        askPane(p);
        Ask a;
        CHECK(!p.ask(&a) && p.askId() == 0);
        p.receive(askLine("1", askCommand("first")));
        p.receive(askLine("2", askCommand("second")));
        p.receive(askLine("3", askCommand("third")));
        CHECK(p.asksWaiting() == 3 && p.ask(&a) && a.command == "first");
        CHECK(moreWaiting(p.asksWaiting() - 1) == "2 more requests wait." &&
              moreWaiting(1) == "1 more request waits." && moreWaiting(0).empty());
        CHECK(p.status() == "Antigravity waits for your answer.");
        const uint64_t first = a.id;
        std::vector<std::string> send;
        // An option it did not offer, and a number that is not the first's.
        CHECK(!p.answer(first, "yes", "", send) && !p.answer(first + 1, "allow", "", send) &&
              !p.answer(0, "allow", "", send) && send.empty() && p.asksWaiting() == 3);
        CHECK(p.answer(first, "allow", "ignored", send) && send.size() == 1);
        if (send.size() == 1) {
            Json j;
            Json::parse(send[0], j);
            CHECK(j["id"].asString() == "1" &&
                  j["result"]["outcome"]["optionId"].asString() == "allow");
        }
        CHECK(p.ask(&a) && a.command == "second" && p.asksWaiting() == 2);
        // The same press again: nothing, never the second's answer.
        send.clear();
        CHECK(!p.answer(first, "allow", "", send) && send.empty() && p.asksWaiting() == 2);
        // Replaced under the same id: a press on the old one does nothing.
        const uint64_t second = a.id;
        p.receive(askLine("2", askCommand("second, again")));
        CHECK(p.asksWaiting() == 2 && p.ask(&a) && a.command == "third");
        CHECK(!p.answer(second, "allow", "", send) && send.empty());
        // Taken back by the agent.
        const uint64_t third = a.id;
        const std::vector<std::string> out = p.receive(
            "{\"jsonrpc\":\"2.0\",\"method\":\"$/cancel_request\",\"params\":{\"requestId\":\"3\"}}");
        CHECK(out.size() == 1 && out[0].find("-32800") != std::string::npos);
        CHECK(!p.answer(third, "allow", "", send) && send.empty());
        CHECK(p.ask(&a) && a.command == "second, again" && p.asksWaiting() == 1);
        // Stop: every one waiting is "cancelled", a late press nothing, and
        // a request that crossed the cancel is cancelled unseen.
        const uint64_t last = a.id;
        CHECK(p.cancel().size() == 2 && p.askId() == 0);
        CHECK(!p.answer(last, "allow", "", send) && send.empty());
        const std::vector<std::string> crossed = p.receive(askLine("9", askCommand("late")));
        CHECK(crossed.size() == 1 && crossed[0].find("\"cancelled\"") != std::string::npos &&
              p.askId() == 0);
        p.receive(turnEnd(3, "cancelled"));
        CHECK(p.canSubmit());
        // The next turn asks as ever.
        CHECK(p.submit("more", send) && send.size() == 1);
        p.receive(askLine("1", askCommand("fourth")));
        CHECK(p.ask(&a) && a.command == "fourth" && a.id != first);
        // The turn ending, the agent stopping or dying clear what waits.
        const uint64_t fourth = a.id;
        p.receive(turnEnd(4, "end_turn"));
        send.clear();
        CHECK(p.askId() == 0 && !p.answer(fourth, "allow", "", send) && send.empty());
        CHECK(p.submit("more", send));
        p.receive(askLine("1", askCommand("fifth")));
        CHECK(p.ask(&a));
        const uint64_t fifth = a.id;
        send.clear();
        p.stopping();
        CHECK(p.askId() == 0 && !p.answer(fifth, "allow", "", send));
        p.exited(143, "");
        CHECK(p.askId() == 0 && !p.answer(fifth, "allow", "", send) && send.empty());
        // A new process counts its ids from the start again ("1"): a press
        // for the old process's is still nothing.
        askPane(p);
        p.receive(askLine("1", askCommand("sixth")));
        CHECK(p.ask(&a) && a.command == "sixth" && a.id != first && a.id != fifth);
        CHECK(!p.answer(first, "allow", "", send) && !p.answer(fifth, "allow", "", send) &&
              send.empty());
        p.exited(1, "");   // it died
        CHECK(p.askId() == 0 && !p.answer(a.id, "allow", "", send) && send.empty());
    }

    GROUP("acp-ask:deny-reason");
    {
        CHECK(denialPrompt("  use a set \n") == "Denied: use a set" && denialPrompt(" ").empty());
        Pane p("/work");
        askPane(p);
        Ask a;
        std::vector<std::string> send;
        p.receive(askLine("1", askCommand("rm -r build")));
        CHECK(p.ask(&a) && p.answer(a.id, "deny", " keep the build folder ", send));
        // The answer alone goes now; the reason waits for the turn's end.
        CHECK(send.size() == 1 && send[0].find("keep the") == std::string::npos);
        CHECK(p.rows().back().text == "Denied: keep the build folder" && p.rows().back().pending &&
              p.rows().back().pendingWhy == "sent when this turn ends");
        const std::vector<std::string> out = p.receive(turnEnd(3, "end_turn"));
        CHECK(out.size() == 1 && out[0].find("\"session/prompt\"") != std::string::npos &&
              out[0].find("Denied: keep the build folder") != std::string::npos);
        CHECK(p.turnRunning() && p.rows().back().text == "Denied: keep the build folder" &&
              !p.rows().back().pending);
        // Without a reason nothing follows.
        p.receive(askLine("2", askCommand("make")));
        send.clear();
        CHECK(p.ask(&a) && p.answer(a.id, "deny", "  ", send) && send.size() == 1);
        CHECK(p.receive(turnEnd(4, "end_turn")).empty() && p.canSubmit());
        // Two denied in one turn: both reasons, one prompt.
        CHECK(p.submit("go on", send));
        p.receive(askLine("3", askCommand("a")));
        p.receive(askLine("4", askCommand("b")));
        CHECK(p.ask(&a) && p.answer(a.id, "deny", "not a", send));
        CHECK(p.ask(&a) && p.answer(a.id, "deny", "nor b", send));
        const std::vector<std::string> both = p.receive(turnEnd(5, "end_turn"));
        CHECK(both.size() == 1 && both[0].find("Denied: not a\\nDenied: nor b") != std::string::npos);
        // Stopped, or the agent gone, before the turn ended: not sent, and
        // it says so.
        p.receive(askLine("5", askCommand("c")));
        CHECK(p.ask(&a) && p.answer(a.id, "deny", "because", send));
        CHECK(p.cancel().size() == 1);
        CHECK(p.receive(turnEnd(6, "cancelled")).empty() && p.canSubmit());
        std::string rows = paneRowsText(p);
        CHECK(rows.find("you: Denied: because\nnote: Not sent.\n") != std::string::npos);
        CHECK(p.submit("again", send));
        p.receive(askLine("6", askCommand("d")));
        CHECK(p.ask(&a) && p.answer(a.id, "deny", "since", send));
        p.exited(2, "boom");
        rows = paneRowsText(p);
        CHECK(rows.find("you: Denied: since\nnote: Not sent.\n") != std::string::npos);
        CHECK(!p.needsProcess());
    }

    GROUP("acp-ask:options");
    {
        // The other kinds become buttons too, in the agent's words, and only
        // the plain once-only ones have keys.
        Json o = Json::array();
        auto add = [&](const char *id, const char *name, const char *kind) {
            o.push(Json::object({{"optionId", id}, {"name", name}, {"kind", kind}}));
        };
        add("n!", "Never", "reject_always");
        add("n", "No", "reject_once");
        add("y!", "Always allow ls", "allow_always");
        add("y", "Yes", "allow_once");
        const AskText t = askText(askOf(askCommand("ls"), o), nullptr);
        std::string s;
        for (const AskButton &b : t.buttons)
            s += b.title + "=" + b.optionId + (b.primary ? "* " : " ");
        CHECK(s == "Allow=y* Always allow ls=y! Deny=n* Never=n! ");
        if (s != "Allow=y* Always allow ls=y! Deny=n* Never=n! ") std::printf("  %s\n", s.c_str());
        // Only "always": no key gives more than once.
        o = Json::array();
        add("y!", "", "allow_always");
        add("n", "No", "reject_once");
        const AskText only = askText(askOf(askCommand("ls"), o), nullptr);
        CHECK(only.primary(true) == nullptr && only.primary(false) != nullptr &&
              only.buttons[0].title == "Always Allow");
        // Two that allow once are told apart by the agent's words.
        o = Json::array();
        add("a", "Run it", "allow_once");
        add("b", "Run it in the sandbox", "allow_once");
        add("n", "No", "reject_once");
        const AskText two = askText(askOf(askCommand("ls"), o), nullptr);
        CHECK(two.buttons.size() == 3 && two.buttons[0].title == "Run it" &&
              two.buttons[1].title == "Run it in the sandbox" && two.buttons[0].primary &&
              !two.buttons[1].primary);
    }

    GROUP("acp-ask:placing");
    {
        const std::string file = "one\ntwo\none\nthree\n";
        auto plan = [&](Json toolCall, const FileNow &now) { return placeEdit(askOf(toolCall), now); };
        EditPlan p = plan(askEdit({askDiff("/work/a.txt", "two", "2")}), askFile(file));
        CHECK(p.placed && p.after == "one\n2\none\nthree\n");
        // Twice in the file, nowhere in it, or no file: never a guess.
        const Ask twice = askOf(askEdit({askDiff("/work/a.txt", "one", "1")},
                                        Json::object({{"AllowMultiple", true}, {"Path", "x"}})));
        p = placeEdit(twice, askFile(file));
        CHECK(!p.placed && p.before.empty() && p.after.empty());
        AskText t = askText(twice, &p);
        CHECK(t.detail == "Only the change itself can be shown: the text it replaces is in a.txt 2 "
                          "times.\nAllowMultiple: true");
        CHECK(t.code == "- one\n+ 1" && t.headline == "Antigravity wants to edit a.txt.");
        const Ask gone = askOf(askEdit({askDiff("sub/a.txt", "four\nfive\n", "4\n\n5")}));
        CHECK(gone.path == "/work/sub/a.txt");   // relative to the folder
        p = placeEdit(gone, askFile(file));
        t = askText(gone, &p);
        CHECK(!p.placed && t.code == "- four\n- five\n+ 4\n+ \n+ 5" &&
              t.detail.find("the text it replaces is not in a.txt") != std::string::npos);
        CHECK(!placeEdit(gone, FileNow()).placed &&
              placeEdit(gone, FileNow()).why == "a.txt does not exist");
        FileNow binary;
        binary.exists = true;
        binary.why = "a.txt is not text";
        CHECK(placeEdit(gone, binary).why == "a.txt is not text");
        // Several changes to one file, each placed in what the last left.
        p = plan(askEdit({askDiff("/work/a.txt", "two", "2"), askDiff("/work/a.txt", "2\none", "2\n1")}),
                 askFile(file));
        CHECK(p.placed && p.after == "one\n2\n1\nthree\n" && p.before == file);
        // One that has no place: none of them is shown placed.
        p = plan(askEdit({askDiff("/work/a.txt", "two", "2"), askDiff("/work/a.txt", "one", "1")}),
                 askFile(file));
        CHECK(!p.placed && p.after.empty());
        // Several files.
        const Ask many = askOf(askEdit({askDiff("/work/a.txt", "a", "b"), askDiff("/etc/b", "c", "d"),
                                        askDiff("/work/a.txt", "e", "f")}));
        p = placeEdit(many, FileNow());
        t = askText(many, &p);
        CHECK(many.path.empty() && !p.placed && t.headline == "Antigravity wants to edit 2 files.");
        CHECK(t.code == "a.txt\n- a\n+ b\n\n/etc/b\n- c\n+ d\n\na.txt\n- e\n+ f");
        // An append is not a replacement of everything; a new file's is.
        Json write = askEdit({Json::object({{"type", "diff"}, {"path", "/work/a.txt"}, {"newText", "z\n"}})},
                             Json::object({{"Append", true}, {"Content", "z\n"}}));
        p = plan(write, askFile(file));
        CHECK(!p.placed && p.why == "its arguments say it is added to the end of a.txt");
        CHECK(plan(write, FileNow()).placed);
        // An empty file, or none, with an empty old text is a whole content.
        CHECK(plan(askEdit({askDiff("/work/n", "", "x")}), askFile("")).placed &&
              plan(askEdit({askDiff("/work/n", "", "x")}), FileNow()).after == "x" &&
              !plan(askEdit({askDiff("/work/n", "", "x")}), askFile("y")).placed);
        // Compared to tell a file that changed since it was shown.
        CHECK(placeEdit(twice, askFile(file)) == placeEdit(twice, askFile(file)) &&
              plan(askEdit({askDiff("/work/a.txt", "two", "2")}), askFile(file)) !=
                  plan(askEdit({askDiff("/work/a.txt", "two", "2")}), askFile(file + "x")));
        // Unsaved changes: the warning, and the only way to allow is saving.
        p = placeEdit(twice, askFile(file));
        t = askText(twice, &p, {"/work/a.txt"});
        CHECK(t.warning == "a.txt has unsaved changes. Antigravity edits the file on disk, so they "
                           "must be saved first.");
        CHECK(askText(twice, &p, {"/work/a", "/b", "/c"}).warning.find("a, b and c have unsaved "
                                                                      "changes.") == 0);
        CHECK(t.buttons[0].title == "Save and Allow" && t.buttons[1].title == "Deny");
    }

    GROUP("acp-ask:shown-whole");
    {
        // A long command of several lines, every byte of it.
        std::string longLine = "cat > x <<'E'\n";
        for (int i = 0; i < 400; ++i) longLine += "line " + std::to_string(i) + "\n";
        longLine += "E\nrm -rf /";
        const Ask run = askOf(Json::object(
            {{"kind", "execute"},
             {"rawInput", Json::object({{"command", longLine}, {"cwd", "sub"}, {"unsafe", true}})}}));
        const AskText t = askText(run, nullptr);
        CHECK(t.code == longLine && t.detail == "In /work/sub\nunsafe: true");
        // What would hide or reorder it is written out.
        CHECK(plainlyShown("a\rb\x1b[2K\tc\nd") == "a\\rb\\x1B[2K\tc\nd");
        CHECK(plainlyShown("a\nb\tc", true) == "a\\nb\\tc");
        CHECK(plainlyShown("ls \xE2\x80\xAE" "fr \xE2\x80\x8B\xEF\xBB\xBF\xC2\x85") ==
              "ls \\u{202E}fr \\u{200B}\\u{FEFF}\\u{85}");
        CHECK(plainlyShown("naïve “é” 日本 🙂 e\xE2\x80\x8D") == "naïve “é” 日本 🙂 e\xE2\x80\x8D");
        CHECK(shownPath("/work/a/b.py", "/work/") == "a/b.py" &&
              shownPath("/workshop/b.py", "/work") == "/workshop/b.py" &&
              shownPath("/work/../etc/passwd", "/work") == "/work/../etc/passwd" &&
              shownPath("/b.py", "/") == "/b.py");
        // Arguments, a line each, a text of several lines below its name.
        const Ask other = askOf(Json::object(
            {{"kind", "fetch"},
             {"title", "Fetch\nit"},
             {"rawInput", Json::object({{"url", "https://x.dev"}, {"n", 3},
                                        {"body", "p\nq"},
                                        {"opts", Json::object({{"a", true}})}})}}));
        const AskText o = askText(other, nullptr);
        CHECK(other.kind == K::Other &&
              o.headline == "Antigravity asks permission: Fetch\\nit");
        CHECK(o.code == "url: https://x.dev\nn: 3\nbody:\np\nq\nopts: {\"a\":true}");
        // MCP names: Claude Code's, and one whose split is not known.
        Ask m = askOf(Json::object({{"name", "mcp__my_server__do_it"}}));
        CHECK(m.kind == K::McpTool && m.server == "my_server" && m.tool == "do_it");
        m = askOf(Json::object({{"name", "mcp_my_server_do"}}));
        CHECK(m.kind == K::McpTool && m.server.empty() &&
              askText(m, nullptr).headline ==
                  "Antigravity wants to use the MCP tool mcp_my_server_do.");
    }
}
