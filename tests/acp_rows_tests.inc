// acp_rows_tests.inc — the `acp-rows:*` groups of run_tests.cpp (AcpRows.h:
// what a conversation pane's rows say, and where a link in one may go; and
// AcpPane.h's items, which of them changed). Included after
// acp_ask_tests.inc, whose helpers it uses with acp_pane_tests.inc's replay.

#include "AcpRows.h"

namespace {

// "file /a/b.py 5-6", "web https://x", "none".
std::string linkText(const std::string &href, const std::string &folder = "/w") {
    const Acp::LinkTarget t = Acp::readLink(href, folder);
    switch (t.kind) {
    case Acp::LinkTarget::Kind::None: return "none";
    case Acp::LinkTarget::Kind::Web: return "web " + t.url;
    case Acp::LinkTarget::Kind::File: break;
    }
    return "file " + t.path +
           (t.line ? " " + std::to_string(t.line) + "-" + std::to_string(t.endLine) : "");
}

// A message's text, its links as [text](url).
std::string runsText(const std::string &md) {
    std::string s;
    for (const MdRun &r : Acp::messageRuns(md, "/w")) {
        CHECK(!r.image && !r.media && r.src.empty() && r.poster.empty() && r.lang != "mermaid");
        s += r.link ? "[" + r.text + "](" + r.url + ")" : r.text;
    }
    while (!s.empty() && s.back() == '\n') s.pop_back();
    return s;
}

std::string sessionUpdate(Json update) {
    return Json::object({{"jsonrpc", "2.0"},
                         {"method", "session/update"},
                         {"params", Json::object({{"sessionId", "s1"}, {"update", std::move(update)}})}})
        .dump();
}

std::string sayChunk(const std::string &text, const std::string &id = "m1",
                     const char *kind = "agent_message_chunk") {
    return sessionUpdate(Json::object({{"sessionUpdate", kind},
                                       {"messageId", id},
                                       {"content", Json::object({{"type", "text"}, {"text", text}})}}));
}

// The rows whose stamp or key is another than `before` says.
std::vector<size_t> changedRows(const std::vector<Acp::PaneItem> &before,
                                const std::vector<Acp::PaneItem> &after) {
    std::vector<size_t> out;
    for (size_t i = 0; i < after.size(); ++i)
        if (i >= before.size() || before[i].key != after[i].key || before[i].stamp != after[i].stamp)
            out.push_back(i);
    return out;
}

std::string blocksText(const std::vector<Acp::ToolBlock> &blocks) {
    static const char *const kNames[] = {"command", "arguments", "output", "error", "change",
                                         "note", "file", "edited", "more", "less"};
    std::string s;
    for (const Acp::ToolBlock &b : blocks) s += std::string(kNames[(int)b.style]) + ": " + b.text + "\n";
    return s;
}

}  // namespace

static void testAcpRows() {
    using namespace Acp;

    GROUP("acp-rows:links");
    {
        // As agy writes them.
        CHECK(linkText("file:///private/tmp/a.py#L5-L6") == "file /private/tmp/a.py 5-6");
        CHECK(linkText("file:///private/tmp/a.py") == "file /private/tmp/a.py");
        CHECK(linkText("file:///a%20b/c%23.py#L7") == "file /a b/c#.py 7-7");
        CHECK(linkText("FILE://localhost/a.py#L5C2-L6C3") == "file /a.py 5-6");
        CHECK(linkText("file:///a.py#L10-12") == "file /a.py 10-12");
        CHECK(linkText("file:///a.py#L9-L3") == "file /a.py 9-9");
        CHECK(linkText("file:///a.py#intro") == "file /a.py");
        CHECK(linkText("file:///a.py#L99999999999") == "file /a.py");
        // Paths: from the folder, whole, from home, with a compiler's lines.
        CHECK(linkText("src/a.py#L3") == "file /w/src/a.py 3-3");
        CHECK(linkText("src/a.py:12") == "file /w/src/a.py 12-12");
        CHECK(linkText("a.py:12:3") == "file /w/a.py 12-12");
        CHECK(linkText("/x/a.py") == "file /x/a.py" && linkText("~/a.py") == "file ~/a.py");
        CHECK(linkText("a.py", "") == "none");
        // The web.
        CHECK(linkText("https://example.com/a?b#c") == "web https://example.com/a?b#c");
        CHECK(linkText(" http://localhost:3000 ") == "web http://localhost:3000");
        CHECK(linkText("https:example.com") == "none" && linkText("https:///x") == "none");
        // Nothing else opens, however it is spelled.
        for (const char *bad :
             {"javascript:alert(1)", "JaVaScRiPt:alert(1)", " javascript:alert(1)",
              "java\tscript:alert(1)", "java\nscript:alert(1)", "\x01javascript:alert(1)",
              "data:text/html,<script>", "vbscript:x", "mailto:a@b.c", "tel:5551234", "ssh://host",
              "smb://host/share", "vnc://host", "x-apple.systempreferences:", "shortcuts://run",
              "mutible-conversation:toggle/1", "mutible-task:3", "about:blank", "ftp://a/b",
              "blob:https://a/b", "file://server/share/a.py", "file:////server/share",
              "//server/share", "file:a.py", "file:///a%00.py", "file:///a%0A.py", "#intro", "", " ",
              "https://a b/", "%2F%2Fserver/share"})
            CHECK(linkText(bad) == "none");
        CHECK(linkTip(readLink("file:///w/a.py#L5-L6", "/w"), "/w") == "a.py, lines 5-6");
        CHECK(linkTip(readLink("https://a.b/\xE2\x80\xAE" "c", "/w"), "/w") == "https://a.b/\\u{202E}c");
    }

    GROUP("acp-rows:messages");
    {
        CHECK(runsText("[a.py](file:///w/a.py#L5) and [x](javascript:alert(1)) `c`") ==
              "[a.py](file:///w/a.py#L5) and x c");
        // Pictures and media: a link, wherever they are, never loaded.
        CHECK(runsText("![a cat](https://evil.example/cat.png)") ==
              "[a cat](https://evil.example/cat.png)");
        CHECK(runsText("<img src=\"https://evil.example/t.gif\" width=1>") ==
              "[t.gif](https://evil.example/t.gif)");
        CHECK(runsText("![](/w/shot.png)") == "[shot.png](/w/shot.png)");
        CHECK(runsText("[![badge](https://a.b/i.svg)](https://a.b/ci)") == "[badge](https://a.b/ci)");
        CHECK(runsText("![x](data:image/png;base64,AAAA)") == "x");
        CHECK(runsText("![](data:image/png;base64,AAAA)") == "picture");
        CHECK(runsText("<video src=\"https://a.b/v.mp4\"></video>").find("](https://a.b/v.mp4)") !=
              std::string::npos);
        CHECK(runsText("| a |\n|---|\n| ![p](https://a.b/p.png) |").find("[p](https://a.b/p.png)") !=
              std::string::npos);
        // Raw HTML runs nothing, and leaves no way to.
        const std::string html = runsText(
            "<script>alert(1)</script>\n\n<a href=\"javascript:alert(2)\" onclick=\"alert(3)\">go</a>\n\n"
            "<iframe src=\"https://a.b\"></iframe>\n\n<b>bold</b>");
        CHECK(html.find("alert") == std::string::npos && html.find("iframe") == std::string::npos);
        CHECK(html.find("go") != std::string::npos && html.find("bold") != std::string::npos);
        CHECK(html.find("](") == std::string::npos);
        // A diagram stays code; a <details> has nothing to click.
        CHECK(runsText("```mermaid\ngraph TD\n```").find("graph TD") != std::string::npos);
        for (const MdRun &r : messageRuns("<details><summary>S</summary>\n\nbody\n\n</details>", "/w"))
            CHECK(r.detailsLine == -1);

        CHECK(thoughtLine("**Reading the file**\n\nIt adds two numbers.\n\n", false) ==
              "Thought: Reading the file It adds two numbers.");
        CHECK(thoughtLine("anything", true) == "Thinking…");
        CHECK(thoughtLine(" \n", false) == "Thought");
        CHECK(thoughtLine(std::string(5000, 'x'), false).size() < 230);
    }

    // Every tool call agy was recorded making, as its row and its detail say it.
    GROUP("acp-rows:replay-tools");
    {
        const auto lines = [](const std::string &fixture, size_t stop = (size_t)-1) {
            PaneReplay r;
            paneReplay(r, fixture, stop);
            CHECK(r.mismatches.empty());
            std::string s;
            for (const PaneItem &i : r.pane.items())
                if (i.tool) s += toolRow(*i.tool, r.pane.folder(), r.pane.row(i).toolState).spoken() + "\n";
            return s;
        };
        const std::string readEdit = lines("acp/read-edit.jsonl");
        CHECK(readEdit == "Read a.py, done\nEdit a.py, 4 added, 0 removed, done\n");
        const std::string deny = lines("acp/attach-deny-run.jsonl");
        CHECK(deny == "Read b.py, lines 10-12, done\nRead b.py, done\n"
                      "Edit b.py, 2 added, 2 removed, done\nEdit c.py, failed\nRun ls, done\n");
        const std::string mcp = lines("acp/session-mcp-http-acp.jsonl");
        CHECK(mcp.find("Use getDiagnostics (mutible), done\n") != std::string::npos);
        if (deny.find("Run ls") == std::string::npos || readEdit.size() < 30)
            std::printf("%s---\n%s---\n%s", readEdit.c_str(), deny.c_str(), mcp.c_str());

        PaneReplay r;
        paneReplay(r, "acp/attach-deny-run.jsonl");
        std::vector<const ToolCall *> tools;
        for (const PaneItem &i : r.pane.items())
            if (i.tool) tools.push_back(r.pane.toolOf(i.key));
        CHECK(tools.size() == 5);
        if (tools.size() == 5) {
            const std::string &w = r.pane.folder();
            // A read: its path and lines as a link, then what it read.
            const std::vector<ToolBlock> read = toolDetail(*tools[0], w, ToolState::Done, false);
            CHECK(read.size() == 2 && read[0].style == ToolBlock::Style::File &&
                  read[0].text == "b.py, lines 10-12" && read[0].path == w + "/b.py" &&
                  read[0].line == 10 && read[0].endLine == 12 &&
                  read[1].text.find("return x * 2") != std::string::npos);
            // The finished edit has the whole file, both sides, and opens it.
            const ToolRow edit = toolRow(*tools[2], w, ToolState::Done);
            CHECK(edit.opensChange && edit.changes.size() == 1 && !edit.changes[0].created);
            CHECK(tools[2]->diff()->oldText.find("def f6(x)") != std::string::npos &&
                  tools[2]->diff()->newText.find("return x * 40") != std::string::npos);
            // Denied: why, as an error, and nothing to compare.
            const ToolRow denied = toolRow(*tools[3], w, ToolState::Failed);
            CHECK(denied.problem && !denied.opensChange && denied.changes.empty());
            CHECK(blocksText(toolDetail(*tools[3], w, ToolState::Failed, false))
                      .find("error: permission check failed") != std::string::npos);
            // A command: its line, then its output without agy's own words
            // or the terminal's "\r".
            CHECK(blocksText(toolDetail(*tools[4], w, ToolState::Done, false)) ==
                  "command: ls\noutput: a.py\tb.py\n");
        }
    }

    GROUP("acp-rows:tool-shapes");
    {
        Pane p("/w");
        askPane(p);
        const auto call = [&](Json fields, const std::string &id) {
            fields.set("sessionUpdate", "tool_call");
            fields.set("toolCallId", id);
            p.receive(sessionUpdate(std::move(fields)));
        };
        const auto last = [&](bool whole = false) {
            const PaneItem i = p.items().back();
            return blocksText(toolDetail(*i.tool, "/w", p.row(i).toolState, whole));
        };
        const auto spoken = [&]() {
            const PaneItem i = p.items().back();
            return toolRow(*i.tool, "/w", p.row(i).toolState).spoken();
        };
        const auto text = [](const std::string &s) {
            return Json::array().push(Json::object(
                {{"type", "content"}, {"content", Json::object({{"type", "text"}, {"text", s}})}}));
        };
        // A command that failed says how, though the agent calls it done.
        Json run = askCommand("make test\nmake clean");
        run.set("status", "completed");
        run.set("rawOutput", Json::object({{"exit_code", 2}, {"output", "Command exited with code 2.\n\nCommand output:\nno\n"}}));
        call(run, "c1");
        CHECK(spoken() == "Run make test …, exit 2");
        CHECK(last() == "command: make test\nmake clean\noutput: no\n");
        CHECK(p.rows().back().problem);

        // Forty-one lines are shown; more are cut to twenty and twenty.
        std::string out;
        for (int i = 1; i <= 41; ++i) out += "line " + std::to_string(i) + "\n";
        Json big = askCommand("seq 41");
        big.set("status", "completed");
        big.set("content", text(out));
        call(big, "c2");
        CHECK(last().find("more") == std::string::npos && last().find("line 21\n") != std::string::npos);
        for (int i = 42; i <= 1500; ++i) out += "line " + std::to_string(i) + "\n";
        big.set("content", text(out));
        call(big, "c3");
        CHECK(last().find("line 20\nmore: 1,460 more lines\noutput: line 1481\n") != std::string::npos);
        CHECK(last(true).find("line 700\n") != std::string::npos &&
              last(true).find("less: Show less") != std::string::npos);
        // One enormous line is cut too, and all of it is a megabyte at most.
        big.set("content", text(std::string(3 << 20, 'x')));
        call(big, "c4");
        CHECK(last().size() < 3000 && last().find("more: Long lines are cut") != std::string::npos);
        CHECK(last(true).size() < (1 << 20) + 200 && last(true).find("(cut at 1 MB)") != std::string::npos);
        // Colors gone, a progress line as it ended, hidden characters shown.
        big.set("content", text("\x1b[31mred\x1b[0m\r\n10%\r50%\r100%\r\na\xE2\x80\xAE" "b\x07"));
        call(big, "c5");
        CHECK(last() == "command: seq 41\noutput: red\n100%\na\\u{202E}b\\x07\n");

        // Several files: a link each.
        Json edit = Json::object({{"kind", "edit"}, {"title", "Edit"}, {"status", "completed"}});
        edit.set("content", Json::array()
                                .push(askDiff("/w/a.py", "a\nb\n", "a\nc\nd\n"))
                                .push(Json::object({{"type", "diff"}, {"path", "b.py"}, {"newText", "x\ny"}})));
        call(edit, "e1");
        CHECK(spoken() == "Edit 2 changes in 2 files, done");
        CHECK(last() == "edited: a.py\nedited: b.py\n");
        const ToolRow two = toolRow(*p.items().back().tool, "/w", ToolState::Done);
        CHECK(!two.opensChange && two.changes.size() == 2);
        CHECK(two.changes[0].added == 2 && two.changes[0].removed == 1);
        const ToolCall &both = *p.items().back().tool;
        CHECK(changeOf(both, 1) && changeOf(both, 1)->newText == "x\ny" && !changeOf(both, 2));
        CHECK(two.changes[1].path == "/w/b.py" && two.changes[1].added == 2 &&
              two.changes[1].removed == 0 && two.changes[1].created);
        // Not made yet: the change alone, and no comparison to open.
        edit.set("status", "in_progress");
        edit.set("content", Json::array().push(askDiff("/w/a.py", "b\n", "c\n")));
        call(edit, "e2");
        CHECK(spoken() == "Edit a.py, 1 added, 1 removed, running");
        CHECK(last() == "file: a.py\nchange: - b\n+ c\n");
        CHECK(!toolRow(*p.items().back().tool, "/w", ToolState::Running).opensChange);

        // The title is the agent's word; the arguments are what it does.
        Json lie = askCommand("rm -rf build");
        lie.set("title", "Read the docs");
        lie.set("status", "in_progress");
        call(lie, "c6");
        CHECK(spoken() == "Run rm -rf build, running");
        CHECK(last() == "command: rm -rf build\nnote: (no result yet)\n");
        // MCP arguments; a permission request waiting for it.
        Json mcp = Json::object({{"name", "mcp_db_query"}, {"title", "Run mcp_db_query"}, {"kind", "other"},
                                 {"rawInput", Json::object({{"sql", "select 1"}})}});
        call(mcp, "c7");
        CHECK(spoken() == "Use query (db), pending");
        mcp.set("toolCallId", "c7");
        p.receive(askLine("9", mcp));
        CHECK(spoken() == "Use query (db), waiting for you");
        CHECK(last() == "arguments: sql: select 1\nnote: (no result yet)\n");
        // The agent goes: what never finished has stopped.
        p.exited(1, "");
        for (const PaneItem &i : p.items())
            if (i.tool) CHECK(p.row(i).toolState != ToolState::Running &&
                              p.row(i).toolState != ToolState::Waiting);
        p.started(kPaneAgy);
        const std::vector<PaneRow> kept = p.rows();
        size_t stopped = 0;
        for (const PaneRow &r : kept) {
            stopped += r.state == "stopped";
            CHECK(r.kind != PaneRow::Kind::Tool || r.tool != nullptr);   // still opens
        }
        CHECK(stopped == 3);
    }

    // Which rows a change makes again: only its own.
    GROUP("acp-rows:items");
    {
        Pane p("/w");
        askPane(p, "hello");
        p.receive(sayChunk("Let me see.\n", "t1", "agent_thought_chunk"));
        std::vector<PaneItem> a = p.items();
        CHECK(a.size() == 2 && a[1].kind == PaneRow::Kind::Thought && p.row(a[1]).live);
        p.receive(sayChunk("Hel", "m1"));
        std::vector<PaneItem> b = p.items();
        CHECK(b.size() == 3 && !p.row(b[1]).live);
        CHECK((changedRows(a, b) == std::vector<size_t>{1, 2}));   // the thought is over
        p.receive(sayChunk("lo", "m1"));
        a = p.items();
        CHECK((changedRows(b, a) == std::vector<size_t>{2}) && p.row(a[2]).text == "Hello");
        Json run = askCommand("ls");
        run.set("sessionUpdate", "tool_call");
        run.set("toolCallId", "c1");
        run.set("status", "in_progress");
        p.receive(sessionUpdate(run));
        p.receive(sayChunk("After.", "m2"));
        b = p.items();
        CHECK(b.size() == 5);
        run.set("sessionUpdate", "tool_call_update");
        run.set("status", "completed");
        p.receive(sessionUpdate(run));
        a = p.items();
        CHECK((changedRows(b, a) == std::vector<size_t>{3}));
        // What draws nothing changes no row.
        p.receive(sessionUpdate(Json::object({{"sessionUpdate", "usage_update"}, {"used", 5}, {"size", 10}})));
        CHECK(changedRows(a, p.items()).empty());
        // The next process's rows go below; the old ones keep their keys.
        p.exited(0, "");
        b = p.items();
        p.started(kPaneAgy);
        CHECK(p.items().size() == b.size());
        for (size_t i = 0; i < b.size() && i < p.items().size(); ++i) CHECK(p.items()[i].key == b[i].key);
        std::set<uint64_t> keys;
        p.receive(askInit());
        p.receive(askNew());
        std::vector<std::string> send;
        p.submit("again", send);
        p.receive(sayChunk("Yes."));
        for (const PaneItem &i : p.items()) CHECK(keys.insert(i.key).second);
        CHECK(p.rows().back().text == "Yes.");
    }

    GROUP("acp-rows:plan-and-meter");
    {
        Pane p("/w");
        askPane(p);
        CHECK(!p.planSummary().shown && !p.contextMeter().shown);
        const auto entry = [](const char *what, const char *status) {
            return Json::object({{"content", what}, {"priority", "medium"}, {"status", status}});
        };
        p.receive(sessionUpdate(Json::object(
            {{"sessionUpdate", "plan"},
             {"entries", Json::array().push(entry("Read", "completed")).push(entry("Edit", "in_progress"))
                             .push(entry("Test", "pending"))}})));
        PlanSummary s = p.planSummary();
        CHECK(s.shown && s.heading == "Plan: 1 of 3 done" && s.current == 1 && p.plan().size() == 3);
        // The next prompt ends it, until the agent sends one again.
        std::vector<std::string> send;
        p.exited(0, "");
        p.started(kPaneAgy);
        p.receive(askInit());
        p.receive(askNew());
        CHECK(p.submit("one", send));
        p.receive(sessionUpdate(Json::object(
            {{"sessionUpdate", "plan"}, {"entries", Json::array().push(entry("Read", "pending"))}})));
        CHECK(p.planSummary().shown);
        const auto endTurn = [&]() {
            Json id;
            for (const std::string &l : send) {
                Json m;
                if (Json::parse(l, m) && m["method"].asString() == "session/prompt") id = m["id"];
            }
            p.receive(Json::object({{"jsonrpc", "2.0"}, {"id", id},
                                    {"result", Json::object({{"stopReason", "end_turn"}})}}).dump());
        };
        endTurn();
        CHECK(!p.turnRunning() && p.planSummary().shown);
        CHECK(p.submit("two", send) && !p.planSummary().shown);
        // Kept after the turn while something is left; gone when all is done.
        CHECK(planSummary({{"a", "", "completed"}, {"b", "", "pending"}}, false).shown);
        CHECK(planSummary({{"a", "", "completed"}}, true).shown);
        CHECK(!planSummary({{"a", "", "completed"}}, false).shown);
        CHECK(planSummary({{"a", "", "completed"}, {"b", "", "pending"}}, true).current == 1);

        PaneReplay r;
        paneReplay(r, "acp/attach-deny-run.jsonl");
        const ContextMeter m = r.pane.contextMeter();
        CHECK(m.shown && m.text == "1%" && m.fraction > 0.014 && m.fraction < 0.015);
        CHECK(m.tip == "Context: 14,971 of 1,048,576 tokens (1%)\n"
                       "Last turn: 5,115 in, 245 out, 24,470 read from the cache, 158 thinking\n"
                       "Last turn in all: 29,830");
        CHECK(contextMeter(10, 1000000, Tokens()).text == "<1%");
        CHECK(contextMeter(0, 100, Tokens()).text == "0%" && contextMeter(500, 100, Tokens()).fraction == 1);
        CHECK(!contextMeter(-1, 100, Tokens()).shown && !contextMeter(5, 0, Tokens()).shown);
    }
}
