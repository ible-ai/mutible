// agent_harness_tests.inc — the `harness:*` groups of run_tests.cpp
// (AgentHarness.h, and what the other agent files take from it: the
// settings, the lines typed into a terminal, the inline agent's stream for
// Antigravity, and its @-mentions). Included after agent_task_tests.inc,
// whose agentTaskShellOutput it uses.
//
// tests/fixtures/antigravity/stream holds agy's stream-json: read.jsonl
// recorded from agy 1.1.22 (`agy --output-format stream-json --sandbox -p
// "Read a.py and say what it prints. Change nothing."`, its folder's path
// made neutral), denied.jsonl from the same version with --mode
// accept-edits ("Change a.py to print hello instead of hi, then run
// python3 a.py to check it.": edit_file went through, run_command was
// refused, since -p cannot ask), denyrule.jsonl from agy 1.6.1 with
// --mode accept-edits and the bar's deny rules in --settings ("Append the
// line '# one' to the end of a.py using your file editing tools, then
// reply DONE.": edit_file refused by the rule, the answer says so), the
// others written in their shapes.

#include "ClaudeHooks.h"

// The line run by /bin/sh with `input` on its stdin, as MCAgentRun runs
// the inline agent's line with the prompt written to it.
static std::string harnessShellWithInput(const std::string &line, const std::string &input,
                                         const std::string &dir) {
    const std::string file = dir + "/stdin.txt";
    std::ofstream(file, std::ios::binary) << input;
    const std::string out = agentTaskShellOutput("/bin/sh -c " + RunFile::shellQuote(line) + " < " +
                                                 RunFile::shellQuote(file));
    unlink(file.c_str());
    return out;
}

static void testAgentHarness() {
    using namespace AgentHarness;

    GROUP("harness:choice");
    {
        Choice c = Choice::ClaudeCode;
        CHECK(parseChoice("auto", c) && c == Choice::Auto);
        CHECK(parseChoice(" Claude ", c) && c == Choice::ClaudeCode);
        CHECK(parseChoice("claude-code", c) && c == Choice::ClaudeCode);
        CHECK(parseChoice("ANTIGRAVITY", c) && c == Choice::Antigravity);
        CHECK(parseChoice("agy", c) && c == Choice::Antigravity);
        CHECK(!parseChoice("gemini", c) && c == Choice::Antigravity);   // left as it was
        CHECK(std::string(choiceName(Choice::Auto)) == "auto");
        CHECK(std::string(choiceName(Choice::Antigravity)) == "antigravity");
        // The program a line runs, past what only wraps it.
        CHECK(programOf("agy") == "agy");
        CHECK(programOf("FOO=1 /opt/bin/agy --model x") == "agy");
        CHECK(programOf("exec env -i HOME=/x caffeinate -i ~/.local/bin/agy -c") == "agy");
        CHECK(programOf("'/Applications/My Tools/claude' --model opus") == "claude");
        CHECK(programOf("  ").empty());
        CHECK(kindOfCommand("agy --model gemini-3") == Kind::Antigravity);
        CHECK(kindOfCommand("claude") == Kind::ClaudeCode);
        // Anything else is Claude Code, as everything was before.
        CHECK(kindOfCommand("/usr/local/bin/my-wrapper") == Kind::ClaudeCode);
        CHECK(kindOfCommand("antigravity") == Kind::ClaudeCode);   // the IDE's launcher, not the CLI
        CHECK(resolve(Choice::Auto, "agy") == Kind::Antigravity);
        CHECK(resolve(Choice::Antigravity, "my-wrapper") == Kind::Antigravity);
        CHECK(resolve(Choice::ClaudeCode, "agy") == Kind::ClaudeCode);
        CHECK(std::string(defaultProgram(Choice::Antigravity)) == "agy");
        CHECK(std::string(defaultProgram(Choice::Auto)) == "claude");
        // What each can do; the UI hides what Antigravity cannot (the IDE
        // link). agy 1.6 brought its plan usage and a read-only bar.
        const Info &cc = info(Kind::ClaudeCode), &ag = info(Kind::Antigravity);
        CHECK(cc.ideLink && cc.hooks && cc.transcripts && cc.planUsage && cc.inlineReadOnly);
        CHECK(!ag.ideLink && ag.hooks && ag.transcripts && ag.planUsage && ag.inlineReadOnly);
        CHECK(std::string(ag.name) == "Antigravity" && std::string(ag.program) == "agy");
        CHECK(transcriptRoot(Kind::ClaudeCode, "/Users/me/") == "/Users/me/.claude/projects");
        CHECK(transcriptRoot(Kind::Antigravity, "/Users/me") ==
              "/Users/me/.gemini/antigravity-cli/brain");
    }

    GROUP("harness:settings");
    {
        std::vector<SettingsError> e;
        Settings d = parseSettings("", &e);
        CHECK(e.empty() && d.agentHarness() == Choice::Auto);
        CHECK(d.agentCommand() == "claude" && d.developCommand() == "claude");
        CHECK(d.agentKind() == Kind::ClaudeCode && d.developKind() == Kind::ClaudeCode);
        // auto goes by the command.
        Settings a = parseSettings("agent.command = agy --model x\n", &e);
        CHECK(e.empty() && a.agentKind() == Kind::Antigravity);
        CHECK(a.developKind() == Kind::ClaudeCode);   // develop.command is still claude
        // antigravity with no command: agy for both.
        Settings g = parseSettings("agent.harness = antigravity\n", &e);
        CHECK(e.empty() && g.agentHarness() == Choice::Antigravity);
        CHECK(g.agentCommand() == "agy" && g.developCommand() == "agy");
        CHECK(g.agentKind() == Kind::Antigravity && g.developKind() == Kind::Antigravity);
        // A wrapper named anything is Antigravity when the setting says so.
        Settings w = parseSettings("agent.harness = antigravity\nagent.command = ~/bin/work-agent\n", &e);
        CHECK(w.agentCommand() == "~/bin/work-agent" && w.agentKind() == Kind::Antigravity);
        Settings bad = parseSettings("agent.harness = gemini\n", &e);
        CHECK(e.size() == 1 && e[0].message.find("not auto, claude, or antigravity") != std::string::npos);
        CHECK(bad.agentHarness() == Choice::Auto);
        CHECK(std::string(Settings::defaultFileText()).find("\n# agent.harness = auto\n") !=
              std::string::npos);
    }

    GROUP("harness:lines");
    {
        // Claude Code's lines are as they were.
        CHECK(inlineShellLine(Kind::ClaudeCode, " claude ") ==
              std::string("exec claude ") + InlineAgent::kPrintFlags);
        CHECK(std::string(InlineAgent::kPrintFlags).find("--tools Read,Grep,Glob") != std::string::npos);
        CHECK(AgentTask::startCommand("claude", "/w", "fix it", "/t/p.txt") == "cd /w && claude 'fix it'");
        CHECK(ChangeRequest::startCommand("claude", "/s", "/t/r.txt") ==
              "cd /s && claude \"$(cat /t/r.txt)\"");
        CHECK(ChangeRequest::resumeCommand("claude", "/s") == "cd /s && claude --continue");
        // agy takes its first prompt after -i (bare words are refused) and
        // the bar's prompt as -p's value.
        CHECK(AgentTask::startCommand("agy", "/w", "fix it", "/t/p.txt", Kind::Antigravity) ==
              "cd /w && agy -i 'fix it'");
        CHECK(AgentTask::startCommand("agy --model m", "/w", "two\nlines", "/t/p.txt",
                                      Kind::Antigravity) ==
              "cd /w && agy --model m -i \"$(cat /t/p.txt)\"");
        CHECK(ChangeRequest::startCommand("agy", "/s", "/t/r.txt", Kind::Antigravity) ==
              "cd /s && agy -i \"$(cat /t/r.txt)\"");
        CHECK(ChangeRequest::cloneThenStartCommand("", "agy", "/s", "/t/r.txt", Kind::Antigravity)
                  .find("&& cd /s && agy -i \"$(cat /t/r.txt)\"") != std::string::npos);
        CHECK(ChangeRequest::resumeCommand("agy", "/s", Kind::Antigravity) == "cd /s && agy --continue");
        const std::string agyLine = inlineShellLine(Kind::Antigravity, "agy");
        CHECK(agyLine ==
              "exec agy --output-format stream-json --sandbox --settings "
              "'{\"permissions\":{\"deny\":[\"write_file(*)\",\"command(*)\",\"mcp(*)\"]}}' "
              "-p \"$(cat)\"");
        CHECK(agyLine == "exec agy " + inlineFlags(Kind::Antigravity));
        CHECK(agyLine.find("--dangerously-skip-permissions") == std::string::npos);
        CHECK(agyLine.find("--mode") == std::string::npos);
        // The bar's prompt: Claude Code's as it is (it has no write tools);
        // Antigravity's, whose write tools are refused but still offered,
        // asks it to change nothing. Both runs are held to reading, so the
        // bar says nothing more.
        CHECK(inlinePrompt(Kind::ClaudeCode, "q") == "q");
        const std::string ap = inlinePrompt(Kind::Antigravity, "q");
        CHECK(ap.rfind("q\n\n", 0) == 0 && ap.find("create, edit and delete no file") != std::string::npos);
        CHECK(inlineNote(Kind::ClaudeCode).empty() && inlineNote(Kind::Antigravity).empty());
        // Seeing it in a terminal.
        CHECK(startsAgent(Kind::Antigravity, "agy -i 'go'"));
        CHECK(startsAgent(Kind::Antigravity, "NO_COLOR=1 exec /Users/me/.local/bin/agy"));
        CHECK(!startsAgent(Kind::Antigravity, "claude"));
        CHECK(!startsAgent(Kind::ClaudeCode, "agy"));
        CHECK(startsAgent(Kind::ClaudeCode, "claude --continue"));
        CHECK(ClaudeHooks::startsClaude("env -u X claude") && !ClaudeHooks::startsClaude("agy"));
        CHECK(isAgentProgramPath(Kind::Antigravity, "/Users/me/.local/bin/agy"));
        CHECK(!isAgentProgramPath(Kind::Antigravity, "/Users/me/.local/share/claude/versions/2.1.341"));
        CHECK(ClaudeHooks::isClaudeProgramPath("/Users/me/.local/share/claude/versions/2.1.341"));
        CHECK(!ClaudeHooks::isClaudeProgramPath("/Users/me/.local/bin/agy"));
    }

    GROUP("harness:shell");
    // Through /bin/sh, printf standing in for agy: the task's first prompt
    // is one argument after -i, and the bar's prompt, written to stdin, is
    // one argument after -p, nothing in either run.
    if (access("/bin/sh", X_OK) == 0) {
        char tmpl[] = "/tmp/mc-harness-XXXXXX";
        const char *dir = mkdtemp(tmpl);
        CHECK(dir != nullptr);
        const std::string d = dir ? dir : "/tmp";
        const std::string file = d + "/prompt.txt";
        for (const std::string &p : {std::string("Fix it's \"bug\" $(touch " + d + "/pwned) `id` !"),
                                     std::string("two lines\nwith $(touch " + d + "/pwned2)")}) {
            std::ofstream(file) << p;
            const std::string line =
                AgentTask::startCommand("printf '[%s]'", d, p, file, Kind::Antigravity);
            const std::string got = agentTaskShellOutput(line);
            if (got != "[-i][" + p + "]") std::printf("  line: %s\n  printed: %s\n", line.c_str(), got.c_str());
            CHECK(got == "[-i][" + p + "]");
            const std::string bar =
                harnessShellWithInput(inlineShellLine(Kind::Antigravity, "printf '[%s]'"), p, d);
            const std::string rules =
                "{\"permissions\":{\"deny\":[\"write_file(*)\",\"command(*)\",\"mcp(*)\"]}}";
            CHECK(bar == "[--output-format][stream-json][--sandbox][--settings][" + rules + "][-p][" +
                             p + "]");
            // The user's own rules, quotes and all, reach agy as one word.
            const std::string theirs =
                "{\"permissions\": {\"deny\": [\"read_file(it's/.env)\"]}}";
            const std::string withTheirs = harnessShellWithInput(
                inlineShellLine(Kind::Antigravity, "printf '[%s]'", theirs), p, d);
            CHECK(withTheirs == "[--output-format][stream-json][--sandbox][--settings][" +
                                    inlineSettings(theirs) + "][-p][" + p + "]");
        }
        struct stat st;
        CHECK(stat((d + "/pwned").c_str(), &st) != 0);
        CHECK(stat((d + "/pwned2").c_str(), &st) != 0);
        unlink(file.c_str());
        rmdir(d.c_str());
    }

    GROUP("harness:inline-settings");
    {
        // mutible's deny rules, then the user's deny and ask rules from
        // agy's settings.json (each once); their allow rules are not
        // carried, and anything unreadable is no rules of theirs.
        const std::string ours =
            "{\"permissions\":{\"deny\":[\"write_file(*)\",\"command(*)\",\"mcp(*)\"]}}";
        CHECK(inlineSettings("") == ours && inlineSettings("{") == ours &&
              inlineSettings("[]") == ours && inlineSettings("{\"enableTelemetry\": false}") == ours);
        CHECK(inlineSettings("{\"permissions\": {\"deny\": \"x\"}}") == ours);
        const std::string got = inlineSettings(
            "{\"enableTelemetry\": false, \"permissions\": {\"allow\": [\"command(npm test)\"], "
            "\"deny\": [\"read_file(.env)\", \"command(*)\", 3], \"ask\": [\"read_file(~/.ssh)\"]}}");
        CHECK(got == "{\"permissions\":{\"deny\":[\"write_file(*)\",\"command(*)\",\"mcp(*)\","
                     "\"read_file(.env)\"],\"ask\":[\"read_file(~/.ssh)\"]}}");
        CHECK(got.find("npm test") == std::string::npos);
        CHECK(inlineSettings("\xEF\xBB\xBF{\"permissions\": {\"deny\": [\"read_file(.env)\"]}}") ==
              "{\"permissions\":{\"deny\":[\"write_file(*)\",\"command(*)\",\"mcp(*)\","
              "\"read_file(.env)\"]}}");
        // Claude Code's line takes no agy settings.
        CHECK(inlineShellLine(Kind::ClaudeCode, "claude", "{\"permissions\": {}}") ==
              std::string("exec claude ") + InlineAgent::kPrintFlags);
    }

    GROUP("harness:mention");
    {
        using IdeLink::MentionLines;
        MentionLines none, one, range;
        one.start = one.end = 42;
        range.start = 40;
        range.end = 45;
        // Claude Code's are unchanged.
        CHECK(IdeLink::mentionText(Kind::ClaudeCode, "/p/src/a.ts", "/p", range) == "@src/a.ts#L40-45");
        CHECK(IdeLink::mentionText(Kind::Antigravity, "/p/src/a.ts", "/p", range) ==
              "@src/a.ts (lines 40-45)");
        CHECK(IdeLink::mentionText(Kind::Antigravity, "/p/src/a.ts", "/p", one) == "@src/a.ts (line 42)");
        CHECK(IdeLink::mentionText(Kind::Antigravity, "/p/src/a.ts", "/p", none) == "@src/a.ts");
        CHECK(IdeLink::mentionText(Kind::Antigravity, "/elsewhere/b.md", "/p", none) == "@/elsewhere/b.md");
        CHECK(IdeLink::mentionText(Kind::Antigravity, "/p/my notes/a.md", "/p", one) ==
              "@\"my notes/a.md\" (line 42)");
        // A # is no trouble to agy's prompt; a quote is.
        CHECK(IdeLink::mentionText(Kind::Antigravity, "/p/c#/x.cs", "/p", none) == "@c#/x.cs");
        CHECK(IdeLink::mentionText(Kind::ClaudeCode, "/p/c#/x.cs", "/p", none).empty());
        CHECK(IdeLink::mentionText(Kind::Antigravity, "/p/a\"b", "/p", none).empty());
        CHECK(IdeLink::mentionText(Kind::Antigravity, "", "/p", none).empty());
    }

    GROUP("harness:stream");
    {
        using InlineAgent::Stream;
        auto slurp = [](const char *path) {
            std::ifstream f(path, std::ios::binary);
            std::stringstream ss;
            ss << f.rdbuf();
            return ss.str();
        };
        const std::string edit = slurp("tests/fixtures/antigravity/stream/edit.jsonl");
        const std::string answer = slurp("tests/fixtures/antigravity/stream/answer.jsonl");
        const std::string error = slurp("tests/fixtures/antigravity/stream/error.jsonl");
        const std::string read = slurp("tests/fixtures/antigravity/stream/read.jsonl");
        const std::string denied = slurp("tests/fixtures/antigravity/stream/denied.jsonl");
        CHECK(!edit.empty() && !answer.empty() && !error.empty() && !read.empty() &&
              !denied.empty());
        const std::string want =
            "<<<<<<< SEARCH\n    return x * 2\n=======\n    return x * 3\n>>>>>>> REPLACE\n";
        // A byte at a time: the first step's text, the tool step as the
        // activity, then the edit's step in its place.
        {
            Stream st(Kind::Antigravity);
            CHECK(st.kind() == Kind::Antigravity);
            std::vector<std::string> texts, acts;
            for (char c : edit)
                if (st.feed(std::string(1, c))) {
                    texts.push_back(st.text());
                    acts.push_back(st.activity());
                }
            st.finish();
            CHECK(st.sawJson() && st.done() && !st.failed());
            CHECK(st.reply() == want);
            CHECK(std::find(texts.begin(), texts.end(), "I'll look at ") != texts.end());
            CHECK(std::find(texts.begin(), texts.end(), "I'll look at the helper first.\n") != texts.end());
            CHECK(std::find(acts.begin(), acts.end(), "Reading util.py") != acts.end());
            CHECK(std::find(texts.begin(), texts.end(), "<<<<<<< SEARCH\n    return x") != texts.end());
            CHECK(st.text() == want && st.activity().empty());
            CHECK(InlineAgent::parseReply(st.reply()).edits.size() == 1);
            CHECK(InlineAgent::preview(st.text()) == "Edit 1, in place of 1 line:\n    return x * 3");
        }
        // In one piece; in pieces of a line or more.
        {
            Stream st(Kind::Antigravity);
            CHECK(st.feed(edit));
            CHECK(st.reply() == want && st.done());
            Stream st2(Kind::Antigravity);
            for (size_t i = 0; i < edit.size(); i += 97) st2.feed(edit.substr(i, 97));
            CHECK(st2.reply() == want);
        }
        // A step's DONE line carries its last piece, added like the rest:
        // the bar shows the whole answer before the result comes.
        {
            Stream st(Kind::Antigravity);
            st.feed(answer.substr(0, answer.find("{\"event\":\"result\"")));
            CHECK(st.text() == "It doubles its argument.\n" && !st.done());
            st.finish();
            CHECK(st.reply() == "It doubles its argument.\n");
            CHECK(st.error() == "Antigravity stopped before it finished its answer.");
            Stream all(Kind::Antigravity);
            all.feed(answer);
            CHECK(all.done() && all.reply() == "It doubles its argument.\n" && all.error().empty());
            // A last piece that happens to start with the text so far is
            // still a piece, not the whole text again.
            Stream again(Kind::Antigravity);
            again.feed("{\"event\":\"step_update\",\"step_update\":{\"step_index\":1,\"state\":"
                       "\"ACTIVE\",\"step_type\":\"agent_response\",\"text_delta\":\"ab\"}}\n"
                       "{\"event\":\"step_update\",\"step_update\":{\"step_index\":1,\"state\":"
                       "\"DONE\",\"step_type\":\"agent_response\",\"text_delta\":\"abc\"}}\n");
            CHECK(again.text() == "ababc");
        }
        // agy 1.1.22's own run: a response step with no text (it only
        // called a tool), read_file with Path named in the bar, then the
        // answer in seven pieces, the last on the DONE line; every text
        // the bar showed is a start of the answer, and the last is all of
        // it, the result's response too.
        {
            const std::string whole =
                "[a.py](file:///Users/user/Code/demo/a.py) prints:\n\n```\nhi\n```\n\nNo files were "
                "changed.\n";
            Stream st(Kind::Antigravity);
            std::vector<std::string> texts, acts;
            for (char c : read)
                if (st.feed(std::string(1, c))) {
                    texts.push_back(st.text());
                    acts.push_back(st.activity());
                }
            st.finish();
            CHECK(st.done() && !st.failed() && st.error().empty());
            CHECK(std::find(acts.begin(), acts.end(), "Reading a.py") != acts.end());
            bool prefixes = !texts.empty();
            for (const std::string &t : texts) prefixes = prefixes && whole.compare(0, t.size(), t) == 0;
            CHECK(prefixes);
            CHECK(st.text() == whole && st.reply() == whole && st.activity().empty());
            // Cut before the result: the bar still has the whole answer.
            Stream cut(Kind::Antigravity);
            cut.feed(read.substr(0, read.find("{\"event\":\"result\"")));
            cut.finish();
            CHECK(cut.reply() == whole && !cut.done());
        }
        // agy 1.1.22's edit and refused command: edit_file named as a
        // change, the refused step (state ERROR) clears the activity, and
        // a result with no response and denied_actions is a failure that
        // says what was refused, not "gave no answer".
        {
            Stream st(Kind::Antigravity);
            std::vector<std::string> acts;
            for (char c : denied)
                if (st.feed(std::string(1, c))) acts.push_back(st.activity());
            st.finish();
            CHECK(std::find(acts.begin(), acts.end(), "Reading a.py") != acts.end());
            CHECK(std::find(acts.begin(), acts.end(), "Changing a.py") != acts.end());
            CHECK(std::find(acts.begin(), acts.end(), "Running python3 a.py") != acts.end());
            CHECK(st.activity().empty());
            CHECK(st.done() && st.failed());
            CHECK(st.denied() == std::vector<std::string>{"command"});
            CHECK(st.error() == "Antigravity gave no answer: it was not allowed to run a command, "
                                "which it cannot ask about when the bar runs it.");
            // With an answer besides, the answer stands.
            Stream withText(Kind::Antigravity);
            withText.feed(
                "{\"event\":\"result\",\"result\":{\"status\":\"SUCCESS\",\"response\":\"Done.\","
                "\"denied_actions\":[{\"action\":\"command\"},{\"action\":\"browser\"}]}}\n");
            CHECK(!withText.failed() && withText.reply() == "Done." && withText.denied().size() == 2);
            Stream two(Kind::Antigravity);
            two.feed("{\"event\":\"result\",\"result\":{\"status\":\"SUCCESS\",\"response\":\"\","
                     "\"denied_actions\":[{\"action\":\"command\"},{\"action\":\"browser\"}]}}\n");
            CHECK(two.failed() && two.error() == "Antigravity gave no answer: it was not allowed to "
                                                 "run a command and use browser, which it cannot ask "
                                                 "about when the bar runs it.");
        }
        // agy 1.6.1's edit refused by the bar's deny rules: the change is
        // named while it is tried, the refused step (ERROR) clears it, and
        // the answer that says so is the reply, with nothing to apply.
        {
            const std::string denyrule = slurp("tests/fixtures/antigravity/stream/denyrule.jsonl");
            CHECK(!denyrule.empty());
            Stream st(Kind::Antigravity);
            std::vector<std::string> acts;
            for (char c : denyrule)
                if (st.feed(std::string(1, c))) acts.push_back(st.activity());
            st.finish();
            CHECK(std::find(acts.begin(), acts.end(), "Reading a.py") != acts.end());
            CHECK(std::find(acts.begin(), acts.end(), "Changing a.py") != acts.end());
            CHECK(st.activity().empty() && st.done() && !st.failed() && st.denied().empty());
            CHECK(st.reply().rfind("I could not edit [a.py](file:///Users/user/Code/demo/a.py)", 0) == 0 &&
                  st.reply().find("Matches user-configured deny rule.") != std::string::npos);
            CHECK(InlineAgent::parseReply(st.reply()).edits.empty());
        }
        // An error result: its message, not the JSON.
        {
            Stream st(Kind::Antigravity);
            st.feed(error);
            CHECK(st.done() && st.failed());
            CHECK(st.error() == "You have used all your AI credits for now");
            Stream s2(Kind::Antigravity);
            s2.feed("{\"event\":\"result\",\"result\":{\"status\":\"CANCELED\"}}\n");
            CHECK(s2.failed() && s2.error() == "Antigravity stopped: the run was canceled.");
            Stream s3(Kind::Antigravity);
            s3.feed("{\"event\":\"result\",\"result\":{\"status\":\"ERROR\",\"error\":\"bad model\"}}\n");
            CHECK(s3.failed() && s3.error() == "bad model");
            Stream s4(Kind::Antigravity);
            s4.feed("{\"event\":\"result\",\"result\":{\"status\":\"INVALID\"}}\n");
            CHECK(s4.failed() && s4.error() == "Antigravity reported an error (INVALID).");
        }
        // Tools by their own names and parameters (an object, or JSON in a
        // string); a change or a command is named too, since nothing holds
        // agy to reading.
        {
            auto act = [](const std::string &name, const std::string &params) {
                Stream st(Kind::Antigravity);
                st.feed("{\"event\":\"step_update\",\"step_update\":{\"step_index\":4,\"state\":\"ACTIVE\","
                        "\"step_type\":\"tool\",\"tool_info\":{\"name\":\"" + name +
                        "\",\"parameters\":" + params + "}}}\n");
                return st.activity();
            };
            CHECK(act("grep_search", "{\"Query\":\"parseReply\",\"SearchPath\":\"/p\"}") ==
                  "Searching for parseReply");
            CHECK(act("find_by_name", "{\"Pattern\":\"*.py\"}") == "Looking for *.py");
            CHECK(act("list_dir", "{\"DirectoryPath\":\"/p/src\"}") == "Listing src");
            CHECK(act("view_file", "\"{\\\"AbsolutePath\\\":\\\"/p/a.cpp\\\"}\"") == "Reading a.cpp");
            CHECK(act("read_file", "{\"Path\":\"/p/b.py\"}") == "Reading b.py");
            CHECK(act("read_file", "{\"path\":\"/p/c.py\"}") == "Reading c.py");
            CHECK(act("sed_file", "{\"Path\":\"/p/d.py\"}") == "Changing d.py");
            CHECK(act("replace_file_content", "{\"TargetFile\":\"/p/a.cpp\"}") == "Changing a.cpp");
            CHECK(act("run_command", "{\"CommandLine\":\"make test\"}") == "Running make test");
            CHECK(act("mcp_thing", "{}") == "Using mcp_thing");
            // The tool's name only on the step.
            Stream st(Kind::Antigravity);
            st.feed("{\"event\":\"step_update\",\"step_update\":{\"step_index\":2,\"state\":\"ACTIVE\","
                    "\"step_type\":\"tool\",\"tool_name\":\"view_file\"}}\n");
            CHECK(st.activity() == "Reading a file");
            st.feed("{\"event\":\"step_update\",\"step_update\":{\"step_index\":2,\"state\":\"DONE\","
                    "\"step_type\":\"tool\",\"tool_name\":\"view_file\"}}\n");
            CHECK(st.activity().empty());
        }
        // Each reads only its own: Claude Code's lines say nothing to an
        // Antigravity stream (so the output as it came is the reply), and
        // the other way round.
        {
            Stream st(Kind::Antigravity);
            st.feed(slurp("tests/fixtures/claude/stream/answer.jsonl"));
            st.finish();
            CHECK(!st.sawJson());
            Stream cc;
            cc.feed(answer);
            cc.finish();
            CHECK(!cc.sawJson() && cc.reply() == answer);
            // A plain-text stand-in is the reply, as for Claude Code.
            Stream plain(Kind::Antigravity);
            plain.feed("just text\n");
            plain.finish();
            CHECK(!plain.sawJson() && plain.reply() == "just text\n");
        }
    }
}
