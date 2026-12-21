// antigravity_review_tests.inc — the `agyreview:*` groups of run_tests.cpp
// (AntigravityReview.h: agy's edits reviewed through a PreToolUse hook, and
// IdeLink's MCP server answering agy's MCP client). Included after
// antigravity_hooks_tests.inc.
//
// The fixtures are agy 1.6.1's own traffic, recorded 2026-12-20 in a
// scratch folder with a probe script (paths made neutral):
// tests/fixtures/antigravity/acp holds `agy acp` sessions, one JSON object
// a line, {"t", "dir": "c2a" | "a2c", "msg"}: read-edit (a read, then an
// edit allowed at session/request_permission), attach-deny-run (an unsaved
// copy and a line range attached, an edit allowed, a new file denied, `ls`
// allowed), ide-mcp-acp and ide-mcp-server (agy acp --ide-mcp-port, both
// ends), session-mcp-http-* (an HTTP MCP server given in session/new).
// tests/fixtures/antigravity/hooks holds three runs with a workspace
// PreToolUse hook on edit_file, each as the ACP side and the hook's own
// log ({"in"} then {"out"}): review-deny (35 s, then deny),
// review-overwrite ("allow" with Replacement overwritten),
// review-auto-approve.

#include "AntigravityReview.h"
#include "IdeLink.h"

static std::vector<Json> agyReviewFixture(const std::string &name) {
    std::ifstream f("tests/fixtures/antigravity/" + name, std::ios::binary);
    std::vector<Json> rows;
    std::string line;
    while (std::getline(f, line)) {
        Json j;
        if (!line.empty() && Json::parse(line, j)) rows.push_back(j);
    }
    return rows;
}

// The ACP side's messages from agy, in order.
static std::vector<Json> agyFromAgent(const std::vector<Json> &rows) {
    std::vector<Json> out;
    for (const Json &r : rows)
        if (r["dir"].asString() == "a2c") out.push_back(r["msg"]);
    return out;
}

// The first diff of a tool call's update with that status ("completed"),
// or of a permission request's tool call (status "").
struct AgyDiff {
    bool found = false;
    std::string path, oldText, newText, tool;
    Json rawInput;
};
static AgyDiff agyDiff(const std::vector<Json> &msgs, const std::string &file,
                       const std::string &status) {
    AgyDiff d;
    for (const Json &m : msgs) {
        const Json *tc = nullptr;
        if (status.empty() && m["method"].asString() == "session/request_permission")
            tc = &m["params"]["toolCall"];
        else if (!status.empty() && m["method"].asString() == "session/update" &&
                 m["params"]["update"]["status"].asString() == status)
            tc = &m["params"]["update"];
        if (!tc) continue;
        for (const Json &c : (*tc)["content"].elements()) {
            const std::string path = c["path"].asString();
            if (c["type"].asString() != "diff" || path.size() < file.size() ||
                path.compare(path.size() - file.size(), file.size(), file) != 0)
                continue;
            d.found = true;
            d.path = path;
            d.oldText = c["oldText"].asString();
            d.newText = c["newText"].asString();
            d.tool = (*tc)["name"].asString();
            d.rawInput = (*tc)["rawInput"];
            return d;
        }
    }
    return d;
}

static void testAntigravityReview() {
    using namespace AntigravityReview;

    const auto denyHook = agyReviewFixture("hooks/review-deny-hook.jsonl");
    const auto overwriteHook = agyReviewFixture("hooks/review-overwrite-hook.jsonl");
    const auto autoHook = agyReviewFixture("hooks/review-auto-approve-hook.jsonl");
    const auto denyAcp = agyFromAgent(agyReviewFixture("hooks/review-deny-acp.jsonl"));
    const auto overwriteAcp = agyFromAgent(agyReviewFixture("hooks/review-overwrite-acp.jsonl"));
    const auto autoAcp = agyFromAgent(agyReviewFixture("hooks/review-auto-approve-acp.jsonl"));
    const auto readEdit = agyFromAgent(agyReviewFixture("acp/read-edit.jsonl"));
    const auto attach = agyFromAgent(agyReviewFixture("acp/attach-deny-run.jsonl"));
    const auto mcpServer = agyReviewFixture("acp/ide-mcp-server.jsonl");

    GROUP("agyreview:fixtures");
    {
        CHECK(denyHook.size() == 2 && overwriteHook.size() == 2 && autoHook.size() == 2);
        CHECK(!denyAcp.empty() && !overwriteAcp.empty() && !autoAcp.empty());
        CHECK(!readEdit.empty() && !attach.empty() && !mcpServer.empty());
    }
    if (denyHook.size() < 2 || overwriteHook.size() < 2 || autoHook.size() < 2) return;

    GROUP("agyreview:parse");
    {
        // The hook's stdin as agy 1.6.1 sent it.
        const Json in = denyHook.empty() ? Json() : denyHook[0]["in"];
        ProposedEdit e = parseHookInput(in.dump());
        CHECK(e.kind == ProposedEdit::Replace && e.tool == "edit_file");
        CHECK(e.path == "/private/tmp/agy-probe/work3/a.py");
        CHECK(e.target == "def add(a, b):\n    return a + b");
        CHECK(e.replacement == "def add(a, b):\n    return a + b\n\n\ndef sub(a, b):\n    return a - b");
        CHECK(!e.allowMultiple && !e.toolCallId.empty());
        CHECK(e.conversationId == in["conversationId"].asString() && e.cwd == "/private/tmp/agy-probe/work3");
        // Another event, another tool, a relative path, bad JSON: none.
        Json other = in;
        other.set("hookEventName", "PostToolUse");
        CHECK(parseHookInput(other.dump()).kind == ProposedEdit::None);
        CHECK(fromToolCall("read_file", Json::object({{"Path", "/w/a.py"}})).kind == ProposedEdit::None);
        CHECK(fromToolCall("edit_file", Json::object({{"Path", "a.py"}, {"Target", "x"}, {"Replacement", "y"}}))
                  .kind == ProposedEdit::None);
        CHECK(fromToolCall("edit_file", Json::object({{"Path", "/w/a.py"}, {"Target", ""}, {"Replacement", "y"}}))
                  .kind == ProposedEdit::None);
        CHECK(parseHookInput("not json").kind == ProposedEdit::None);
        // Arguments in any case; write_file's Append.
        ProposedEdit w = fromToolCall("write_file", Json::object({{"path", "/w/c.py"}, {"content", "x\n"}, {"Append", true}}));
        CHECK(w.kind == ProposedEdit::Write && w.content == "x\n" && w.append);
        ProposedEdit m = fromToolCall("edit_file", Json::object({{"Path", "/w/a.py"}, {"Target", "a"}, {"Replacement", "b"}, {"AllowMultiple", true}}));
        CHECK(m.kind == ProposedEdit::Replace && m.allowMultiple);
    }

    GROUP("agyreview:apply-recorded");
    {
        // agy asks with the hunk alone; the completed call's diff is the
        // whole file. The hunk applied to the old file gives the new.
        for (const auto *msgs : {&readEdit, &attach}) {
            const std::string file = msgs == &readEdit ? "/a.py" : "/b.py";
            AgyDiff asked = agyDiff(*msgs, file, "");
            AgyDiff done = agyDiff(*msgs, file, "completed");
            CHECK(asked.found && done.found && asked.tool == "edit_file");
            ProposedEdit e = fromToolCall(asked.tool, asked.rawInput);
            CHECK(e.kind == ProposedEdit::Replace && e.path == done.path);
            CHECK(asked.oldText == e.target && asked.newText == e.replacement);
            Applied a = apply(e, done.oldText, true);
            CHECK(a.ok && a.after == done.newText);
            CHECK(done.oldText.substr(a.start, a.end - a.start) == e.target);
        }
        // A new file: write_file's diff has no oldText.
        AgyDiff created = agyDiff(attach, "/c.py", "");
        CHECK(created.found && created.tool == "write_file" && created.oldText.empty());
        ProposedEdit w = fromToolCall(created.tool, created.rawInput);
        Applied a = apply(w, "", false);
        CHECK(w.kind == ProposedEdit::Write && a.ok && a.after == created.newText);
    }

    GROUP("agyreview:apply");
    {
        ProposedEdit e = fromToolCall("edit_file", Json::object({{"Path", "/w/a.py"}, {"Target", "x"}, {"Replacement", "y"}}));
        CHECK(!apply(e, "abc", true).ok);                       // not there
        CHECK(!apply(e, "x x", true).ok);                       // twice
        CHECK(apply(e, "x x", true).error == "the target appears 2 times in the file");
        CHECK(!apply(e, "", false).ok);                         // no file
        e.allowMultiple = true;
        CHECK(apply(e, "x x", true).after == "y y");
        Applied one = apply(e, "axb", true);
        CHECK(one.ok && one.after == "ayb" && one.start == 1 && one.end == 2);
        ProposedEdit w = fromToolCall("write_file", Json::object({{"Path", "/w/a.py"}, {"Content", "new\n"}}));
        CHECK(apply(w, "old\n", true).after == "new\n");
        w.append = true;
        CHECK(apply(w, "old\n", true).after == "old\nnew\n");
        CHECK(apply(w, "", false).after == "new\n");
        CHECK(!apply(ProposedEdit(), "x", true).ok);
    }

    GROUP("agyreview:reply-recorded");
    {
        auto parse = [](const std::string &s) {
            Json j;
            CHECK(Json::parse(s, j));
            return j;
        };
        // Rejected: refused with a reason. agy waited 35 s for the hook,
        // asked nothing over ACP, and the model was told why.
        {
            ProposedEdit e = parseHookInput(denyHook[0]["in"].dump());
            Json r = parse(reply(Verdict::Reject, e, "def add(a, b):\n    return a + b\n"));
            CHECK(r["decision"].asString() == "deny" && r["reason"].asString() == kRejectedReason);
            CHECK(denyHook[1]["out"]["decision"].asString() == "deny");
            CHECK(denyHook[1]["t"].asNumber() >= 35);
            bool asked = false;
            std::string said;
            for (const Json &m : denyAcp) {
                asked = asked || m["method"].asString() == "session/request_permission";
                const Json &u = m["params"]["update"];
                if (u["sessionUpdate"].asString() == "agent_message_chunk") said += u["content"]["text"].asString();
            }
            CHECK(!asked && said.find("denied by pre-tool hook") != std::string::npos);
        }
        // Accepted: auto_approve runs it without agy's prompt.
        {
            ProposedEdit e = parseHookInput(autoHook[0]["in"].dump());
            CHECK(reply(Verdict::Accept, e, "") == autoHook[1]["out"].dump());
            bool asked = false;
            for (const Json &m : autoAcp) asked = asked || m["method"].asString() == "session/request_permission";
            CHECK(!asked);
            AgyDiff done = agyDiff(autoAcp, "/a.py", "completed");
            CHECK(done.found && apply(e, done.oldText, true).after == done.newText);
        }
        // Kept with a change inside the hunk: Replacement overwritten, as
        // the recorded hook did, and the file came out as kept. That run
        // answered "allow", and agy still asked over ACP: only
        // auto_approve skips the prompt.
        {
            ProposedEdit e = parseHookInput(overwriteHook[0]["in"].dump());
            AgyDiff done = agyDiff(overwriteAcp, "/a.py", "completed");
            CHECK(done.found);
            Json r = parse(reply(Verdict::AcceptEdited, e, done.oldText, done.newText));
            CHECK(r["decision"].asString() == "auto_approve");
            CHECK(r["overwrite"]["Replacement"].asString() ==
                  overwriteHook[1]["out"]["overwrite"]["Replacement"].asString());
            CHECK(!r["overwrite"].has("Target"));
            ProposedEdit kept = e;
            kept.replacement = r["overwrite"]["Replacement"].asString();
            CHECK(apply(kept, done.oldText, true).after == done.newText);
            bool asked = false;
            for (const Json &m : overwriteAcp) asked = asked || m["method"].asString() == "session/request_permission";
            CHECK(asked && overwriteHook[1]["out"]["decision"].asString() == "allow");
        }
    }

    GROUP("agyreview:reply");
    {
        const std::string before = "one\ntwo\nthree\n";
        ProposedEdit e = fromToolCall("edit_file", Json::object({{"Path", "/w/a.txt"}, {"Target", "two"}, {"Replacement", "2"}}));
        CHECK(reply(Verdict::Pass, e, before) == "{}");
        CHECK(reply(Verdict::Accept, ProposedEdit(), before) == "{}");
        CHECK(reply(Verdict::Reject, e, before, "", "Not now.") == R"({"decision":"deny","reason":"Not now."})");
        // Kept as proposed: an accept; kept as it was: a refusal.
        CHECK(reply(Verdict::AcceptEdited, e, before, "one\n2\nthree\n") == R"({"decision":"auto_approve"})");
        {
            Json r;
            CHECK(Json::parse(reply(Verdict::AcceptEdited, e, before, before), r) && r["decision"].asString() == "deny");
            // A change outside the hunk: the whole file as Target.
            CHECK(Json::parse(reply(Verdict::AcceptEdited, e, before, "ONE\n2\nthree\n"), r));
            CHECK(r["decision"].asString() == "auto_approve" && r["overwrite"]["Target"].asString() == before &&
                  r["overwrite"]["Replacement"].asString() == "ONE\n2\nthree\n" &&
                  !r["overwrite"]["AllowMultiple"].asBool(true));
            // Inside it: Replacement alone.
            CHECK(Json::parse(reply(Verdict::AcceptEdited, e, before, "one\nTWO!\nthree\n"), r));
            CHECK(r["overwrite"]["Replacement"].asString() == "TWO!" && !r["overwrite"].has("Target"));
            // A target agy would not find: agy's own error, not ours.
            ProposedEdit gone = e;
            gone.target = "four";
            CHECK(reply(Verdict::AcceptEdited, gone, before, "x") == "{}");
            // Every occurrence: always the whole file.
            ProposedEdit many = fromToolCall("edit_file", Json::object({{"Path", "/w/a.txt"}, {"Target", "o"}, {"Replacement", "0"}, {"AllowMultiple", true}}));
            CHECK(Json::parse(reply(Verdict::AcceptEdited, many, before, "0ne\ntwo\nthree\n"), r));
            CHECK(r["overwrite"]["Target"].asString() == before);
            // write_file: Content; an append keeps appending when it can.
            ProposedEdit w = fromToolCall("write_file", Json::object({{"Path", "/w/a.txt"}, {"Content", "new\n"}}));
            CHECK(Json::parse(reply(Verdict::AcceptEdited, w, "", "newer\n"), r));
            CHECK(r["overwrite"]["Content"].asString() == "newer\n");
            w.append = true;
            CHECK(Json::parse(reply(Verdict::AcceptEdited, w, before, before + "more\n"), r));
            CHECK(r["overwrite"]["Content"].asString() == "more\n");
            CHECK(Json::parse(reply(Verdict::AcceptEdited, w, before, "zero\n" + before + "new\n"), r));
            CHECK(r["decision"].asString() == "deny" && r["reason"].asString().find("/w/a.txt") != std::string::npos);
        }
    }

    GROUP("agyreview:mcp");
    {
        // agy's MCP client, as recorded at --ide-mcp-port, against
        // IdeLink's server: server/discover is not found (agy then
        // initializes), the version agy asks for is answered, its tools
        // are listed and called (the `_meta` agy adds is no trouble).
        using namespace IdeLink;
        McpServer server("mutible", "test");
        std::vector<std::string> sent;
        server.send = [&](const std::string &t) { sent.push_back(t); };
        for (const char *name : {"getDiagnostics", "getCurrentSelection", "getOpenEditors"}) {
            Tool t;
            t.name = name;
            t.inputSchema = objectSchema({});
            const std::string answer = std::string(name) + " answered";
            t.run = [answer](const Json &, std::function<void(ToolResult)> respond) {
                respond(ToolResult::text(answer));
            };
            server.addTool(t);
        }
        std::map<std::string, Json> byMethod;
        size_t requests = 0;
        for (const Json &row : mcpServer) {
            if (row["dir"].asString() != "agy2ide") continue;
            const Json &m = row["msg"];
            const size_t was = sent.size();
            server.handle(m.dump());
            if (!m.has("id")) {
                CHECK(sent.size() == was);
                continue;
            }
            requests++;
            Json r;
            CHECK(sent.size() == was + 1 && Json::parse(sent.back(), r));
            CHECK(r["id"] == m["id"]);
            const std::string method = m["method"].asString();
            byMethod[method == "tools/call" ? "tools/call " + m["params"]["name"].asString() : method] = r;
        }
        CHECK(requests == 6);
        CHECK(byMethod["server/discover"]["error"]["code"].asInt() == -32601);
        CHECK(byMethod["initialize"]["result"]["protocolVersion"].asString() == "2025-11-25");
        CHECK(byMethod["tools/list"]["result"]["tools"].size() == 3);
        CHECK(byMethod["tools/call getCurrentSelection"]["result"]["content"][0]["text"].asString() ==
              "getCurrentSelection answered");
        CHECK(byMethod["tools/call getOpenEditors"]["result"]["content"][0]["text"].asString() ==
              "getOpenEditors answered");
        CHECK(!byMethod["tools/call getDiagnostics"]["result"]["isError"].asBool(false));
        // Before initialize, a method the server has is still refused.
        McpServer fresh("mutible", "test");
        fresh.send = [&](const std::string &t) { sent.push_back(t); };
        fresh.handle(R"({"jsonrpc":"2.0","id":1,"method":"tools/list"})");
        Json r;
        CHECK(Json::parse(sent.back(), r) && r["error"]["code"].asInt() == -32002);
        fresh.handle(R"({"jsonrpc":"2.0","id":2,"method":"server/discover","params":{}})");
        CHECK(Json::parse(sent.back(), r) && r["error"]["code"].asInt() == -32601);
    }
}
