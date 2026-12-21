// attention_tests.inc — the `hooks:*` and `attention:*` groups of
// run_tests.cpp (ClaudeHooks.h, AttentionBoard.h: spec feature 7, "Waiting
// for you" on the right terminal tab), kept in their own file and included
// there.
#include "AttentionBoard.h"
#include "ClaudeHooks.h"

static void testClaudeHooks() {
    using namespace ClaudeHooks;

    GROUP("hooks:events");
    {
        CHECK(actionFor("Notification") == Action::Waiting);
        CHECK(actionFor("Stop") == Action::Done);
        CHECK(actionFor("UserPromptSubmit") == Action::Clear);
        CHECK(actionFor("PostToolUse") == Action::Clear);
        CHECK(actionFor("SubagentStop") == Action::None);
        CHECK(actionFor("PreToolUse") == Action::None);   // by its tool: decide()
        CHECK(actionFor("PermissionRequest") == Action::Waiting);
        CHECK(actionFor("") == Action::None && actionFor("stop") == Action::None);
        for (Action a : {Action::Waiting, Action::Done, Action::Clear})
            CHECK(actionNamed(actionName(a)) == a);
        CHECK(actionNamed("Waiting") == Action::None && std::string(actionName(Action::None)).empty());
    }

    GROUP("hooks:input");
    {
        HookInput in;
        CHECK(parseHookInput(R"({"session_id":"abc","transcript_path":"/h/.claude/projects/x/abc.jsonl",
            "cwd":"/w","hook_event_name":"Notification","message":"Claude needs your permission to use Bash",
            "notification_type":"permission_prompt","something_new":{"x":[1]}})", in));
        CHECK(in.event == "Notification" && in.sessionId == "abc" && in.cwd == "/w" &&
              in.transcriptPath == "/h/.claude/projects/x/abc.jsonl" &&
              in.message == "Claude needs your permission to use Bash");
        CHECK(parseHookInput("{}", in) && in.event.empty());
        CHECK(parseHookInput(R"({"hook_event_name":7,"message":null})", in) && in.event.empty());
        CHECK(!parseHookInput("", in) && !parseHookInput("[]", in) && !parseHookInput("{", in));
        CHECK(!parseHookInput("\xff", in));
    }

    GROUP("hooks:notify-args");
    {
        Json a;
        int pid = 0;
        const std::string stop = R"({"hook_event_name":"Stop","session_id":"s1","cwd":"/w",
                                     "transcript_path":"/t/s1.jsonl"})";
        CHECK(notifyArgsFromHook(stop, "3", "4242", a, pid));
        CHECK(pid == 4242 && a["terminal"].asInt() == 3 && a["state"].asString() == "done" &&
              a["event"].asString() == "Stop" && a["session_id"].asString() == "s1" &&
              a["transcript_path"].asString() == "/t/s1.jsonl" && a["cwd"].asString() == "/w" &&
              !a.has("message"));
        // What a request carries is what the protocol accepts.
        std::string err;
        CHECK(ControlChannel::validateArgs(*ControlChannel::findCommand("notify"), a, err));
        // The variables missing or wrong: nothing to do, quietly.
        CHECK(!notifyArgsFromHook(stop, nullptr, "4242", a, pid));
        CHECK(!notifyArgsFromHook(stop, "3", nullptr, a, pid));
        CHECK(!notifyArgsFromHook(stop, "", "", a, pid));
        CHECK(!notifyArgsFromHook(stop, "x3", "4242", a, pid));
        CHECK(!notifyArgsFromHook(stop, "3", "-1", a, pid));
        CHECK(!notifyArgsFromHook(stop, "3", "12345678901", a, pid));
        CHECK(!notifyArgsFromHook(stop, "0", "4242", a, pid));
        // `echo '{}' | mutible notify --from-hook`, garbage, other events.
        CHECK(!notifyArgsFromHook("{}", "3", "4242", a, pid));
        CHECK(!notifyArgsFromHook("not json", "3", "4242", a, pid));
        CHECK(!notifyArgsFromHook(R"({"hook_event_name":"PreToolUse"})", "3", "4242", a, pid));
        CHECK(!notifyArgsFromHook(R"({"hook_event_name":"PreToolUse","tool_name":"Bash"})", "3",
                                  "4242", a, pid));
        // A message is cleaned as a note is: one line, at most 500 characters.
        std::string longMsg(900, 'x');
        CHECK(notifyArgsFromHook(R"({"hook_event_name":"Notification","message":"Allow\n\u202eBash?)" +
                                     longMsg + "\"}",
                                 "12", "7", a, pid));
        const std::string m = a["message"].asString();
        CHECK(a["state"].asString() == "waiting" && m.find('\n') == std::string::npos &&
              m.compare(0, 12, "Allow Bash?x") == 0 && m.size() < 520);
        CHECK(parsePositive("123456789") == 123456789 && parsePositive("1234567890") == 0 &&
              parsePositive("") == 0 && parsePositive(nullptr) == 0 && parsePositive("1 ") == 0);
    }

    GROUP("hooks:decide");
    {
        // What Claude Code 2.1.341 sends (seen with `claude -p --settings`):
        // PermissionRequest names the tool, Stop carries the reply.
        HookInput in;
        CHECK(parseHookInput(R"({"hook_event_name":"PermissionRequest","tool_name":"Bash",
            "tool_input":{"command":"touch x"},"permission_suggestions":[]})", in));
        CHECK(in.tool == "Bash" && in.question.empty() && !in.hasLastReply);
        Decision d = decide(in, "");
        CHECK(d.action == Action::Waiting && d.message == "Claude needs your permission to use Bash");
        CHECK(parseHookInput(R"({"hook_event_name":"PreToolUse","tool_name":"AskUserQuestion",
            "tool_use_id":"toolu_1","tool_input":{"questions":[{"question":"Which database?",
            "header":"DB","options":[{"label":"Postgres"},{"label":"SQLite"}],"multiSelect":false},
            {"question":"Second?"}]}})", in));
        CHECK(in.tool == "AskUserQuestion" && in.question == "Which database?");
        d = decide(in, "");
        CHECK(d.action == Action::Waiting && d.message == "Which database?");
        CHECK(parseHookInput(R"({"hook_event_name":"PreToolUse","tool_name":"AskUserQuestion",
            "tool_input":{}})", in));
        CHECK(decide(in, "").message == "Claude has a question for you");
        CHECK(parseHookInput(R"({"hook_event_name":"PreToolUse","tool_name":"ExitPlanMode"})", in));
        d = decide(in, "");
        CHECK(d.action == Action::Waiting && d.message == "Claude has a plan for you to approve");
        CHECK(parseHookInput(R"({"hook_event_name":"PreToolUse","tool_name":"Bash"})", in));
        CHECK(decide(in, "").action == Action::None);
        CHECK(isAskingTool("AskUserQuestion") && isAskingTool("ExitPlanMode") &&
              !isAskingTool("Bash") && !isAskingTool(""));
        // Stop: a question at the end of the reply waits; anything else is done.
        CHECK(parseHookInput(R"({"hook_event_name":"Stop","stop_hook_active":false,
            "last_assistant_message":"Should I use red or blue?","background_tasks":[]})", in));
        CHECK(in.hasLastReply && in.lastReply == "Should I use red or blue?");
        d = decide(in, in.lastReply);
        CHECK(d.action == Action::Waiting && d.message == "Should I use red or blue?");
        d = decide(in, "Done: the tests pass.");
        CHECK(d.action == Action::Done && d.message.empty());
        CHECK(decide(in, "").action == Action::Done);
        CHECK(parseHookInput(R"({"hook_event_name":"Notification","message":"Claude is waiting for your input",
            "notification_type":"idle_prompt"})", in));
        CHECK(in.notificationType == "idle_prompt");
        d = decide(in, "");
        CHECK(d.action == Action::Waiting && d.message == "Claude is waiting for your input");
        for (const char *ev : {"UserPromptSubmit", "PostToolUse"}) {
            in = HookInput();
            in.event = ev;
            CHECK(decide(in, "").action == Action::Clear);
        }
        in = HookInput();
        in.event = "SubagentStop";
        CHECK(decide(in, "Which?").action == Action::None);
    }

    GROUP("hooks:question-at-end");
    {
        CHECK(questionAtEnd("Should I use red or blue?") == "Should I use red or blue?");
        CHECK(questionAtEnd("I fixed it.\n\nWant me to add a test too?\n") ==
              "Want me to add a test too?");
        // The last paragraph only: a question earlier, then a statement, is done.
        CHECK(questionAtEnd("Is it the cache?\n\nIt was the cache; fixed.").empty());
        CHECK(questionAtEnd("Fixed. Is that all? Yes.").empty());
        CHECK(questionAtEnd("").empty() && questionAtEnd("\n\n  \n").empty());
        // Emphasis, quotes and brackets around the end.
        CHECK(questionAtEnd("**Which one do you want?**") == "Which one do you want?");
        CHECK(questionAtEnd("Shall I go ahead (and push)?)") == "Shall I go ahead (and push)?)");
        CHECK(questionAtEnd("He asked \xE2\x80\x9C" "ready?\xE2\x80\x9D") ==
              "He asked \xE2\x80\x9C" "ready?\xE2\x80\x9D");
        CHECK(!questionAtEnd("\xE3\x81\xA9\xE3\x81\xA1\xE3\x82\x89\xEF\xBC\x9F").empty());
        // A question, then its choices: in its paragraph or the next.
        CHECK(questionAtEnd("Which approach?\n1. Rewrite it\n2. Patch it") == "Which approach?");
        CHECK(questionAtEnd("Two ways:\n\nWhich do you prefer?\n\n- A: fast\n- B: safe\n") ==
              "Which do you prefer?");
        CHECK(questionAtEnd("Notes:\n\n- one\n- two").empty());
        // Open questions as a list, the last one asking.
        CHECK(!questionAtEnd("Before I start:\n- Which branch?\n- May I push?").empty());
        // A code block at the end is not a question, even with ? inside.
        CHECK(questionAtEnd("Run this:\n\n```sh\nls ?\n```").empty());
        CHECK(questionAtEnd("Run this:\n\n```\nwhy?\n\nreally?\n```\n").empty());
        CHECK(questionAtEnd("```\ncode\n```\n\nDoes that look right?") == "Does that look right?");
        // A long paragraph: its end, from a sentence's start.
        std::string longer(300, 'x');
        std::string q = questionAtEnd("First " + longer + ". Then a long one here. Which should I take?");
        CHECK(q == "Then a long one here. Which should I take?");
        // No sentence starts near the end: from a word's start, after "…".
        std::string words;
        for (int i = 0; i < 80; i++) words += "word ";
        q = questionAtEnd(words + "ok?");
        CHECK(q.size() <= 210 && q.size() > 150 && q.rfind("\xE2\x80\xA6word ", 0) == 0 &&
              q.compare(q.size() - 8, 8, "word ok?") == 0);
        CHECK(questionAtEnd(longer + " " + longer + " ok?") == "\xE2\x80\xA6ok?");
        // Lines of a paragraph are one line in the tooltip.
        CHECK(questionAtEnd("I can do it now\nor after the release.\nWhich is better?") ==
              "I can do it now or after the release. Which is better?");
    }

    GROUP("hooks:transcript-reply");
    {
        auto line = [](const std::string &type, const std::string &content) {
            return R"({"type":")" + type + R"(","message":{"role":")" + type +
                   R"(","content":)" + content + "}}\n";
        };
        const std::string prompt = line("user", R"("Pick a color")");
        const std::string text = line("assistant", R"([{"type":"text","text":"Red or blue?"}])");
        const std::string think = line("assistant", R"([{"type":"thinking","thinking":"hmm"}])");
        const std::string tool = line("assistant",
                                      R"([{"type":"tool_use","id":"t","name":"Bash","input":{}}])");
        const std::string result = line("user", R"([{"type":"tool_result","tool_use_id":"t"}])");
        const std::string other = R"({"type":"system","subtype":"stop_hook_summary"})" "\n";
        CHECK(lastReplyInTranscript(prompt + text) == "Red or blue?");
        CHECK(lastReplyInTranscript(prompt + think + text + other) == "Red or blue?");
        CHECK(lastReplyInTranscript(prompt + text + think) == "Red or blue?");
        CHECK(lastReplyInTranscript(prompt + text + tool).empty());
        CHECK(lastReplyInTranscript(prompt + tool + result).empty());   // not written yet
        CHECK(lastReplyInTranscript(text + prompt).empty());
        CHECK(lastReplyInTranscript(tool + result + text) == "Red or blue?");
        // The first line cut by the tail, a subagent's line, and garbage.
        CHECK(lastReplyInTranscript(text.substr(5) + text + "{not json\n") == "Red or blue?");
        const std::string side = R"({"type":"assistant","isSidechain":true,"message":{"content":[{"type":"text","text":"sub?"}]}})" "\n";
        CHECK(lastReplyInTranscript(text + side) == "Red or blue?");
        CHECK(lastReplyInTranscript("").empty());
    }

    GROUP("hooks:stop-reply");
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path dir = fs::temp_directory_path() /
                             ("mutible-hooks-stop-" + std::to_string((long)getpid()));
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        const fs::path t = dir / "s.jsonl";
        {
            std::ofstream out(t, std::ios::binary);
            out << std::string(300 * 1024, ' ') << "\n"
                << R"({"type":"user","message":{"role":"user","content":"go"}})" "\n"
                << R"({"type":"assistant","message":{"role":"assistant","content":[{"type":"text","text":"Done. Push it now?"}]}})" "\n";
        }
        CHECK(readTail(t.string(), 100).size() == 100);
        CHECK(readTail((dir / "none").string(), 100).empty() && readTail("", 10).empty());
        Json a;
        int pid = 0;
        // Without last_assistant_message (an older Claude Code): the
        // transcript's end says the reply asked.
        const std::string stop = R"({"hook_event_name":"Stop","session_id":"s","transcript_path":")" +
                                 t.string() + R"("})";
        CHECK(notifyArgsFromHook(stop, "3", "7", a, pid));
        CHECK(a["state"].asString() == "waiting" && a["message"].asString() == "Done. Push it now?");
        // With it, it wins over the transcript.
        const std::string stop2 = R"({"hook_event_name":"Stop","transcript_path":")" + t.string() +
                                  R"(","last_assistant_message":"All done."})";
        CHECK(notifyArgsFromHook(stop2, "3", "7", a, pid));
        CHECK(a["state"].asString() == "done" && !a.has("message") && !a.has("tool"));
        // A tool event carries its tool; the protocol takes it.
        CHECK(notifyArgsFromHook(R"({"hook_event_name":"PostToolUse","tool_name":"AskUserQuestion"})",
                                 "3", "7", a, pid));
        CHECK(a["state"].asString() == "clear" && a["tool"].asString() == "AskUserQuestion");
        std::string err;
        CHECK(ControlChannel::validateArgs(*ControlChannel::findCommand("notify"), a, err));
        CHECK(notifyArgsFromHook(R"({"hook_event_name":"PreToolUse","tool_name":"AskUserQuestion",
            "tool_input":{"questions":[{"question":"Which?\nOne line"}]}})", "3", "7", a, pid));
        CHECK(a["state"].asString() == "waiting" && a["tool"].asString() == "AskUserQuestion" &&
              a["message"].asString() == "Which? One line");
        CHECK(notifyArgsFromHook(R"({"hook_event_name":"UserPromptSubmit","tool_name":"x"})", "3",
                                 "7", a, pid));
        CHECK(!a.has("tool"));
        fs::remove_all(dir, ec);
    }

    GROUP("hooks:configuration");
    {
        Json c = configuration();
        CHECK(c.isObject() && c.size() == 1 && c["hooks"].size() == events().size());
        for (const std::string &ev : events()) {
            const Json &list = c["hooks"][ev];
            CHECK(list.isArray() && list.size() == 1 && runsOurCommand(list[0]));
            CHECK(list[0]["hooks"][0]["type"].asString() == "command" &&
                  list[0]["hooks"][0]["command"].asString() == kCommand);
            if (ev == "PreToolUse") {
                // Only for the tools that ask: every other call stays hook-free.
                CHECK(list[0]["matcher"].asString() == kAskingTools);
                CHECK(list[0].items()[0].first == "matcher");
            } else {
                CHECK(!list[0].has("matcher") && actionFor(ev) != Action::None);
            }
        }
        CHECK(events().size() == 6 && events()[4] == "PreToolUse" &&
              events()[5] == "PermissionRequest");
        // A merge into nothing is the configuration itself.
        MergeResult r = merge("");
        CHECK(r.ok && r.changed && r.added == events());
        Json back;
        CHECK(Json::parse(r.text, back) && back == c);
    }

    GROUP("hooks:merge");
    {
        // The user's settings and hooks of their own, in an order of theirs.
        const std::string mine = R"({
  "model": "opus",
  "hooks": {
    "Stop": [
      {
        "hooks": [
          {
            "type": "command",
            "command": "say done"
          }
        ]
      }
    ],
    "PreToolUse": [
      {
        "matcher": "Bash",
        "hooks": [
          {
            "type": "command",
            "command": "~/bin/check.sh",
            "timeout": 30
          }
        ]
      }
    ]
  },
  "cleanupPeriodDays": 30,
  "ratio": 0.1,
  "name": "Grüße \"quoted\" \\ / \u0001",
  "env": {}
})";
        MergeResult r = merge(mine);
        CHECK(r.ok && r.changed);
        CHECK((r.added == std::vector<std::string>{"Stop", "PreToolUse", "Notification",
                                                   "UserPromptSubmit", "PostToolUse",
                                                   "PermissionRequest"}));
        Json before, after;
        CHECK(Json::parse(mine, before) && Json::parse(r.text, after));
        // Every top-level key in its place, every value but hooks untouched.
        CHECK(after.size() == before.size());
        for (size_t i = 0; i < before.items().size(); i++) {
            CHECK(after.items()[i].first == before.items()[i].first);
            if (before.items()[i].first != "hooks")
                CHECK(after.items()[i].second == before.items()[i].second);
        }
        CHECK(after["ratio"].asNumber() == 0.1 && r.text.find("0.1,") != std::string::npos);
        // The user's hooks first and unchanged; ours after theirs.
        const Json &h = after["hooks"];
        CHECK(h.items()[0].first == "Stop" && h.items()[1].first == "PreToolUse");
        CHECK(h["Stop"].size() == 2 && h["Stop"][0] == before["hooks"]["Stop"][0] &&
              runsOurCommand(h["Stop"][1]));
        // The user's PreToolUse entry first and as it was; ours, with its
        // own matcher, after it.
        CHECK(h["PreToolUse"].size() == 2 && h["PreToolUse"][0] == before["hooks"]["PreToolUse"][0] &&
              runsOurCommand(h["PreToolUse"][1]) &&
              h["PreToolUse"][1]["matcher"].asString() == kAskingTools);
        for (const std::string &ev : events()) {
            int ours = 0;
            for (size_t i = 0; i < h[ev].size(); i++) ours += runsOurCommand(h[ev][i]);
            CHECK(ours == 1);
        }
        // Two-space indents, as Claude Code writes the file.
        CHECK(r.text.rfind("{\n  \"model\": \"opus\",\n  \"hooks\": {\n    \"Stop\": [", 0) == 0 && r.text.back() == '\n');
        // Twice changes nothing.
        MergeResult again = merge(r.text);
        CHECK(again.ok && !again.changed && again.added.empty() && again.text.empty());
        // A command spelled with the launcher's whole path counts as ours.
        MergeResult spelled = merge(R"({"hooks":{"Notification":[{"hooks":[{"type":"command",
            "command":"/opt/homebrew/bin/mutible notify --from-hook"}]}]}})");
        CHECK(spelled.ok && spelled.changed &&
              (spelled.added == std::vector<std::string>{"Stop", "UserPromptSubmit", "PostToolUse",
                                                         "PreToolUse", "PermissionRequest"}));
        // The hooks as mutible wrote them until 2026-12-10, the four events:
        // not installed, and an install adds only the two new ones, so the
        // offer asks again and shows just those.
        const std::string four = configuration(kCommand, {"Notification", "Stop",
                                                          "UserPromptSubmit", "PostToolUse"})
                                     .dump();
        CHECK(!installed(four) && partlyInstalled(four));
        CHECK(!partlyInstalled("{}") && !partlyInstalled("") && !partlyInstalled("[1]") &&
              !partlyInstalled(merge("").text));
        MergeResult up = merge(four);
        CHECK(up.ok && up.changed &&
              (up.added == std::vector<std::string>{"PreToolUse", "PermissionRequest"}));
        CHECK(installed(up.text));
        // A PreToolUse entry of ours with a matcher the user changed is ours.
        CHECK(installed(R"({"hooks":{"Notification":[{"hooks":[{"type":"command","command":"mutible notify --from-hook"}]}],
            "Stop":[{"hooks":[{"type":"command","command":"mutible notify --from-hook"}]}],
            "UserPromptSubmit":[{"hooks":[{"type":"command","command":"mutible notify --from-hook"}]}],
            "PostToolUse":[{"hooks":[{"type":"command","command":"mutible notify --from-hook"}]}],
            "PreToolUse":[{"matcher":"AskUserQuestion","hooks":[{"type":"command","command":"mutible notify --from-hook"}]}],
            "PermissionRequest":[{"hooks":[{"type":"command","command":"mutible notify --from-hook"}]}]}})"));
        // An event list that has ours among other entries keeps all of them.
        Json s;
        CHECK(Json::parse(spelled.text, s) && s["hooks"]["Notification"].size() == 1);
    }

    GROUP("hooks:merge-refuses");
    {
        // What cannot be merged without losing something is left alone.
        CHECK(!merge("{ \"model\": ").ok);
        CHECK(!merge("[]").ok);
        CHECK(!merge("\"x\"").ok);
        CHECK(!merge(R"({"hooks": []})").ok);
        CHECK(!merge(R"({"hooks": {"Stop": {}}})").ok);
        MergeResult r = merge(R"({"hooks": {"Stop": "say done"}})");
        CHECK(!r.ok && r.error.find("Stop") != std::string::npos && r.text.empty());
        // A list of another event's of the wrong type is not ours to judge.
        CHECK(merge(R"({"hooks": {"Custom": 3}})").ok);
        // Blank is a file not written yet.
        CHECK(merge(" \n\t").ok && merge(" \n\t").changed);
        CHECK(merge("{}").ok && merge("{}").changed);
    }

    GROUP("hooks:symlink");
    {
        // `hooks --install` writes a settings.json that is a symlink (into a
        // dotfiles folder) through the link: the link stays one.
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path dir = fs::temp_directory_path() /
                             ("mutible-hooks-" + std::to_string((long)getpid()));
        fs::remove_all(dir, ec);
        fs::create_directories(dir / "dotfiles", ec);
        fs::create_directories(dir / "claude", ec);
        auto read = [](const fs::path &p) {
            std::ifstream in(p, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        };
        const fs::path real = dir / "dotfiles" / "settings.json";
        { std::ofstream(real) << "{}"; }
        ::chmod(real.c_str(), 0640);
        const fs::path link = dir / "claude" / "settings.json";
        fs::create_symlink("../dotfiles/settings.json", link, ec);
        std::string err;
        CHECK(!ec && writeSettingsFile(link.string(), "{\"a\": 1}", 0600, err));
        CHECK(fs::is_symlink(link) && read(real) == "{\"a\": 1}");
        struct stat st;
        CHECK(::stat(real.c_str(), &st) == 0 && (st.st_mode & 07777) == 0640);
        int temporaries = 0;
        for (const auto &e : fs::directory_iterator(dir / "dotfiles"))
            if (e.path().filename().string().find(".mutible-") != std::string::npos) temporaries++;
        CHECK(temporaries == 0);
        // A dangling link: the file it names is made, with the mode asked.
        const fs::path later = dir / "dotfiles" / "later.json", dangling = dir / "claude" / "later.json";
        fs::create_symlink(later, dangling, ec);
        CHECK(!ec && writeTarget(dangling.string()) == later.string());
        CHECK(writeSettingsFile(dangling.string(), "{}", 0600, err));
        CHECK(fs::is_symlink(dangling) && read(later) == "{}");
        CHECK(::stat(later.c_str(), &st) == 0 && (st.st_mode & 07777) == 0600);
        // A plain file is replaced; a loop and a folder are refused.
        const fs::path plain = dir / "plain.json";
        CHECK(writeTarget(plain.string()) == plain.string());
        CHECK(writeSettingsFile(plain.string(), "x", 0600, err) && read(plain) == "x");
        fs::create_symlink("loop2", dir / "loop1", ec);
        fs::create_symlink("loop1", dir / "loop2", ec);
        CHECK(writeTarget((dir / "loop1").string()).empty());
        CHECK(!writeSettingsFile((dir / "loop1").string(), "x", 0600, err) && !err.empty());
        CHECK(!writeSettingsFile((dir / "claude").string(), "x", 0600, err) &&
              err.find("plain file") != std::string::npos);
        // A hard link (AG-D5): both names see the new text, still one file,
        // its mode kept; a shorter text leaves nothing of the longer one.
        const fs::path original = dir / "dotfiles" / "hard.json", other = dir / "claude" / "hard.json";
        { std::ofstream(original) << "{\"hooks\": {\"Stop\": []}, \"padding\": \"xxxxxxxxxxxx\"}"; }
        ::chmod(original.c_str(), 0604);
        fs::create_hard_link(original, other, ec);
        CHECK(!ec && writeSettingsFile(other.string(), "{\"b\": 2}\n", 0600, err));
        CHECK(read(original) == "{\"b\": 2}\n" && read(other) == "{\"b\": 2}\n");
        CHECK(fs::hard_link_count(original, ec) == 2 && fs::equivalent(original, other, ec));
        CHECK(::stat(other.c_str(), &st) == 0 && (st.st_mode & 07777) == 0604);
        fs::remove_all(dir, ec);
    }

    GROUP("hooks:command");
    {
        CHECK(commandFor("") == kCommand);
        CHECK(commandFor("/Applications/Mutible.app/Contents/Resources/mutible") ==
              "/Applications/Mutible.app/Contents/Resources/mutible notify --from-hook");
        CHECK(commandFor("/Users/a b/Mini'Code.app/mutible") ==
              "'/Users/a b/Mini'\\''Code.app/mutible' notify --from-hook");
        // Any of these spellings counts as installed, so a second press
        // after a move to Homebrew adds nothing.
        Json e = configuration(commandFor("/x y/mutible"), {})["hooks"]["Stop"][0];
        CHECK(runsOurCommand(e));
        Json some = configuration(kCommand, {"Stop", "PostToolUse"});
        CHECK(some["hooks"].size() == 2 && some["hooks"].has("Stop") &&
              some["hooks"].has("PostToolUse") && !some["hooks"].has("Notification"));
        MergeResult r = merge("{}", commandFor("/opt/m/mutible"));
        CHECK(r.ok && r.changed && r.added.size() == 6 &&
              r.text.find("/opt/m/mutible notify --from-hook") != std::string::npos);
        CHECK(installed(r.text) && !installed("{}") && !installed("[1]") && !installed(""));
        CHECK(eventList({"A"}) == "A" && eventList({"A", "B"}) == "A and B" &&
              eventList({"A", "B", "C"}) == "A, B, and C" && eventList({}).empty());
        CHECK(settingsPath("/c/cfg/", "/h") == "/c/cfg/settings.json");
        CHECK(settingsPath(nullptr, "/h") == "/h/.claude/settings.json");
        CHECK(settingsPath("", "/h") == "/h/.claude/settings.json");
    }

    GROUP("hooks:install");
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path dir = fs::temp_directory_path() /
                             ("mutible-hooks-install-" + std::to_string((long)getpid()));
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        auto read = [](const fs::path &p) {
            std::ifstream in(p, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        };
        // A file not there yet: its folder made 0700, the file 0600, no backup.
        const fs::path fresh = dir / "new" / "settings.json";
        InstallResult r = install(fresh.string(), kCommand, 1763200000);
        CHECK(r.ok && r.changed && r.backup.empty() && r.added.size() == 6);
        CHECK(installed(read(fresh)));
        struct stat st;
        CHECK(::stat(fresh.c_str(), &st) == 0 && (st.st_mode & 07777) == 0600);
        CHECK(::stat((dir / "new").c_str(), &st) == 0 && (st.st_mode & 07777) == 0700);
        // Again: nothing changes, nothing is backed up.
        InstallResult again = install(fresh.string(), kCommand, 1763200000);
        CHECK(again.ok && !again.changed && again.backup.empty());
        int files = 0;
        for (const auto &e : fs::directory_iterator(dir / "new")) (void)e, files++;
        CHECK(files == 1);
        // A file with the user's own settings: backed up first, byte for byte,
        // twice at the same second without overwriting the first backup.
        const fs::path mine = dir / "settings.json";
        const std::string original = "{\"model\": \"opus\", \"hooks\": {\"Stop\": []}}";
        { std::ofstream(mine) << original; }
        ::chmod(mine.c_str(), 0640);
        InstallResult b = install(mine.string(), kCommand, 1763200000);
        CHECK(b.ok && b.changed && !b.backup.empty() && read(b.backup) == original);
        CHECK(b.backup.find("settings.json.mutible-backup-") != std::string::npos);
        CHECK(::stat(mine.c_str(), &st) == 0 && (st.st_mode & 07777) == 0640);
        CHECK(read(mine).find("\"model\": \"opus\"") != std::string::npos && installed(read(mine)));
        { std::ofstream(mine) << original; }
        InstallResult b2 = install(mine.string(), kCommand, 1763200000);
        CHECK(b2.ok && b2.changed && b2.backup != b.backup && read(b.backup) == original &&
              read(b2.backup) == original);
        // A file merge refuses is left as it was, with no backup.
        const fs::path broken = dir / "broken.json";
        { std::ofstream(broken) << "{ \"model\": "; }
        InstallResult bad = install(broken.string(), kCommand, 1763200000);
        CHECK(!bad.ok && bad.refused && bad.error.find("left alone") != std::string::npos);
        CHECK(read(broken) == "{ \"model\": ");
        int backups = 0;
        for (const auto &e : fs::directory_iterator(dir))
            if (e.path().filename().string().rfind("broken.json.mutible-backup-", 0) == 0) backups++;
        CHECK(backups == 0);
        // A folder where the file should be.
        fs::create_directories(dir / "folder.json", ec);
        InstallResult folder = install((dir / "folder.json").string(), kCommand, 1763200000);
        CHECK(!folder.ok && !folder.refused && folder.error.find("plain file") != std::string::npos);
        fs::remove_all(dir, ec);
    }

    GROUP("hooks:starts-claude");
    {
        for (const char *yes : {"claude", "claude --continue", "  claude -p 'hi'", "exec claude",
                                "FOO=1 claude", "env -i FOO=1 claude", "command claude",
                                "~/.local/bin/claude", "/opt/homebrew/bin/claude --resume x",
                                "'claude'", "nohup claude > log", "exec -a cc claude",
                                "time claude; ls", "caffeinate -i claude"})
            CHECK(startsClaude(yes));
        for (const char *no : {"", "ls", "claudette", "echo claude", "vim claude.md",
                               "ls | claude", "git commit -m claude", "cat ~/.claude/x",
                               "FOO=claude", "exec", "cd claude && ls"})
            CHECK(!startsClaude(no));
        CHECK(isClaudeProgramPath("/Users/a/.local/share/claude/versions/2.1.319"));
        CHECK(isClaudeProgramPath("/opt/homebrew/bin/claude"));
        CHECK(!isClaudeProgramPath("/usr/local/bin/node") && !isClaudeProgramPath("/bin/zsh") &&
              !isClaudeProgramPath(""));
    }

    GROUP("hooks:offer");
    {
        CHECK(shouldOffer(false, false, false, false));
        CHECK(!shouldOffer(true, false, false, false));    // Not Now, kept
        CHECK(!shouldOffer(false, true, false, false));    // already installed
        CHECK(!shouldOffer(false, false, true, false));    // offered this launch
        CHECK(!shouldOffer(false, false, false, true));    // a bar is up
    }
}

static void testNotifyCommandLine() {
    using namespace ControlChannel;
    GROUP("hooks:command-line");
    auto parse = [](std::vector<std::string> a) {
        return parseCommandLine(a, "/w", "/Users/me", [](const std::string &) { return false; });
    };
    CliCommand c = parse({"notify", "--from-hook"});
    CHECK(c.error.empty() && c.cmd == "notify" && c.fromHook && c.output == Output::None);
    c = parse({"notify", "--terminal", "3", "--state", "waiting", "--message", "Allow\n Bash?"});
    CHECK(c.error.empty() && !c.fromHook && c.args["terminal"].asInt() == 3 &&
          c.args["state"].asString() == "waiting" && c.args["message"].asString() == "Allow Bash?");
    std::string err;
    CHECK(validateArgs(*findCommand("notify"), c.args, err));
    CHECK(parse({"notify", "--terminal=2", "--state=clear", "--pid", "9"}).pid == 9);
    CHECK(!parse({"notify"}).error.empty());
    CHECK(!parse({"notify", "--terminal", "3"}).error.empty());
    CHECK(!parse({"notify", "--state", "done"}).error.empty());
    CHECK(!parse({"notify", "--terminal", "3", "--state", "busy"}).error.empty());
    CHECK(!parse({"notify", "--terminal", "x", "--state", "done"}).error.empty());
    CHECK(!parse({"notify", "--from-hook", "--terminal", "3"}).error.empty());
    CHECK(!parse({"notify", "--from-hook", "extra"}).error.empty());
    // A hook's command never starts mutible.
    CHECK(!launchesApp("notify"));
    c = parse({"hooks", "--print"});
    CHECK(c.error.empty() && c.hooksAction == "print" && c.cmd.empty());
    CHECK(parse({"hooks", "--install"}).hooksAction == "install");
    CHECK(!parse({"hooks"}).error.empty());
    CHECK(!parse({"hooks", "--print", "--install"}).error.empty());
    CHECK(!parse({"hooks", "--remove"}).error.empty());
    CHECK(!parse({"hooks", "--print", "x"}).error.empty());
    CHECK(isSubcommand("notify") && isSubcommand("hooks"));
    CHECK(parse({"hooks", "-h"}).help && usageText("hooks").find("--install") != std::string::npos);
    CHECK(usageText().find("mutible notify --from-hook") != std::string::npos);
}

static void testAttentionBoard() {
    using namespace Attention;
    using ClaudeHooks::Action;

    GROUP("attention:marks");
    {
        Board b;
        Session s1{"s1", "/t/s1.jsonl", "/w"};
        CHECK(b.mark(2) == Mark::None && b.waitingCount() == 0 && !b.session(2));
        CHECK(b.apply(2, Action::Waiting, "Claude needs your permission to use Bash", s1, 10));
        CHECK(b.mark(2) == Mark::Waiting && b.message(2) == "Claude needs your permission to use Bash");
        CHECK(b.waitingCount() == 1);
        // The same again changes nothing on show; a new message does.
        CHECK(!b.apply(2, Action::Waiting, "Claude needs your permission to use Bash", s1, 11));
        CHECK(b.apply(2, Action::Waiting, "Claude is waiting for your input", s1, 12));
        // Approving: PostToolUse clears it.
        CHECK(b.apply(2, Action::Clear, "", s1, 13) && b.mark(2) == Mark::None &&
              b.message(2).empty() && b.waitingCount() == 0);
        CHECK(!b.apply(2, Action::Clear, "", s1, 14));
        CHECK(b.apply(2, Action::Done, "", s1, 15) && b.mark(2) == Mark::Done);
        CHECK(b.waitingCount() == 0);
        // Typing clears either mark, once.
        CHECK(b.typed(2) && b.mark(2) == Mark::None && !b.typed(2));
        CHECK(!b.typed(99));
        // An event that means nothing changes nothing, but records the session.
        Session s2{"s2", "/t/s2.jsonl", "/w"};
        CHECK(!b.apply(5, Action::None, "", s2, 16) && b.session(5) &&
              b.session(5)->sessionId == "s2");
        CHECK(!b.apply(0, Action::Waiting, "x", s2, 17) && b.waitingCount() == 0);
        // A closed terminal is forgotten.
        b.apply(3, Action::Waiting, "", s2, 18);
        CHECK(b.waitingCount() == 1 && b.forget(3) && b.waitingCount() == 0 && !b.forget(3));
        CHECK(strongest(Mark::Done, Mark::Waiting) == Mark::Waiting &&
              strongest(Mark::None, Mark::Done) == Mark::Done &&
              strongest(Mark::None, Mark::None) == Mark::None);
    }

    GROUP("attention:what-clears");
    {
        // Round 13: two sessions, one asks. The mark comes from the hook
        // that asked, and only an answer takes it away.
        Board b;
        Session s1{"s1", "/t/s1.jsonl", "/w"}, s2{"s2", "/t/s2.jsonl", "/w"};
        // AskUserQuestion in terminal 1; terminal 2 works on.
        CHECK(b.apply(1, Action::Waiting, "Which database?", s1, 1, "PreToolUse", "AskUserQuestion"));
        CHECK(!b.apply(2, Action::Clear, "", s2, 1, "PostToolUse", "Bash"));
        CHECK(b.mark(1) == Mark::Waiting && b.waitingCount() == 1);
        // Another tool of the same session finishing (a parallel call, a
        // subagent's) is no answer.
        CHECK(!b.apply(1, Action::Clear, "", s1, 2, "PostToolUse", "Bash"));
        CHECK(b.mark(1) == Mark::Waiting && b.message(1) == "Which database?");
        // Claude Code's own idle Notification a minute on keeps the question.
        CHECK(!b.apply(1, Action::Waiting, "Claude is waiting for your input", s1, 60, "Notification", ""));
        CHECK(b.message(1) == "Which database?");
        // The answer: the question tool's own PostToolUse.
        CHECK(b.apply(1, Action::Clear, "", s1, 61, "PostToolUse", "AskUserQuestion"));
        CHECK(b.mark(1) == Mark::None && b.waitingCount() == 0);

        // A permission prompt: cleared by that tool's PostToolUse.
        CHECK(b.apply(1, Action::Waiting, "Claude needs your permission to use Bash", s1, 70,
                      "PermissionRequest", "Bash"));
        CHECK(!b.apply(1, Action::Clear, "", s1, 71, "PostToolUse", "Read"));
        CHECK(b.apply(1, Action::Clear, "", s1, 72, "PostToolUse", "Bash") && b.mark(1) == Mark::None);

        // A reply ending in a question: the session is idle, so no tool's
        // PostToolUse (a background subagent's) answers it; the prompt does.
        CHECK(b.apply(1, Action::Waiting, "Red or blue?", s1, 80, "Stop", ""));
        CHECK(!b.apply(1, Action::Clear, "", s1, 81, "PostToolUse", "Bash"));
        CHECK(!b.apply(1, Action::Waiting, "Claude is waiting for your input", s1, 140, "Notification", ""));
        CHECK(b.mark(1) == Mark::Waiting && b.message(1) == "Red or blue?");
        CHECK(b.apply(1, Action::Clear, "", s1, 150, "UserPromptSubmit", "") && b.mark(1) == Mark::None);

        // A Stop that did not ask: done, distinct from waiting.
        CHECK(b.apply(1, Action::Done, "", s1, 160, "Stop", "") && b.mark(1) == Mark::Done &&
              b.waitingCount() == 0);
        // The idle Notification after it is still Claude Code's "waiting".
        CHECK(b.apply(1, Action::Waiting, "Claude is waiting for your input", s1, 220, "Notification", ""));
        CHECK(b.mark(1) == Mark::Waiting);
        // A waiting mark from Notification alone clears on any PostToolUse,
        // as before (Claude Code's permission prompt message, no tool named).
        CHECK(b.apply(1, Action::Clear, "", s1, 221, "PostToolUse", "Bash") && b.mark(1) == Mark::None);
        // Typing answers anything, and forgets what set the mark.
        b.apply(1, Action::Waiting, "Which?", s1, 230, "PreToolUse", "AskUserQuestion");
        CHECK(b.typed(1) && b.mark(1) == Mark::None);
        b.apply(1, Action::Waiting, "", s1, 231, "Notification", "");
        CHECK(b.apply(1, Action::Clear, "", s1, 232, "PostToolUse", "Bash"));
        // The five-argument form (`notify --state`, the Linux app) as before.
        b.apply(2, Action::Waiting, "m", s2, 240);
        CHECK(b.apply(2, Action::Clear, "", s2, 241) && b.mark(2) == Mark::None);
    }

    GROUP("attention:sessions");
    {
        Board b;
        b.apply(1, Action::Clear, "", {"s1", "/t/s1.jsonl", "/w"}, 1);
        b.apply(2, Action::Done, "", {"s2", "/t/s2.jsonl", "/w"}, 2);
        CHECK(b.terminalFor("s1", "") == 1 && b.terminalFor("s2", "/t/s2.jsonl") == 2);
        CHECK(b.terminalFor("", "/t/s1.jsonl") == 1);
        CHECK(b.terminalFor("nope", "/t/s2.jsonl") == 2);   // by the transcript
        CHECK(b.terminalFor("nope", "") == 0 && b.terminalFor("", "") == 0);
        // Resumed in terminal 4: the newest naming wins.
        b.apply(4, Action::Clear, "", {"s1", "/t/s1.jsonl", "/w2"}, 3);
        CHECK(b.terminalFor("s1", "") == 4);
        // A notify without a session keeps the one known.
        b.apply(4, Action::Waiting, "m", {}, 4);
        CHECK(b.session(4) && b.session(4)->cwd == "/w2");
        // A new session in the same terminal replaces it.
        b.apply(4, Action::Clear, "", {"s9", "/t/s9.jsonl", "/w2"}, 5);
        CHECK(b.terminalFor("s1", "") == 1 && b.terminalFor("s9", "") == 4);
        b.forget(1);
        CHECK(b.terminalFor("s1", "") == 0);
    }

    GROUP("attention:next");
    {
        Board b;
        std::vector<int> order{1, 2, 3, 4, 5};
        CHECK(b.nextWaiting(order, 1) == 0);
        b.apply(2, Action::Waiting, "", {}, 1);
        b.apply(4, Action::Waiting, "", {}, 1);
        b.apply(5, Action::Done, "", {}, 1);
        CHECK(b.nextWaiting(order, 1) == 2);
        CHECK(b.nextWaiting(order, 2) == 4);
        CHECK(b.nextWaiting(order, 4) == 2);   // around
        CHECK(b.nextWaiting(order, 5) == 2);
        CHECK(b.nextWaiting(order, 0) == 2);   // from nowhere: the first
        CHECK(b.nextWaiting(order, 77) == 2);
        b.typed(4);
        CHECK(b.nextWaiting(order, 2) == 2);   // the only one, itself
        CHECK(b.nextWaiting({}, 2) == 0);
    }

    GROUP("attention:panes");
    {
        Board b;
        const int p = kFirstPane + 1;
        CHECK(isPane(p) && !isPane(7) && !b.pane(7, Mark::Waiting, "", {}, 1));
        const Attention::Session s{"s1", "", "/w"};
        CHECK(!b.pane(p, Mark::None, "", s, 1) && b.paneFor("s1") == p && b.paneFor("") == 0);
        CHECK(b.terminalFor("s1", "") == 0);        // no terminal to go to
        CHECK(b.pane(p, Mark::Waiting, "ls", s, 2) && b.message(p) == "ls" && b.waitingCount() == 1);
        CHECK(!b.pane(p, Mark::Waiting, "ls", s, 3));   // the same again
        CHECK(!b.seen(p) && b.mark(p) == Mark::Waiting);   // looking does not answer
        CHECK(b.pane(p, Mark::Waiting, "make", s, 3));  // the next request
        CHECK(b.pane(p, Mark::None, "", s, 4) && b.waitingCount() == 0);
        CHECK(b.pane(p, Mark::Done, "", s, 5) && b.mark(p) == Mark::Done);
        CHECK(b.seen(p) && b.mark(p) == Mark::None && !b.seen(p));
        CHECK(!b.pane(p, Mark::Done, "", s, 6) && b.mark(p) == Mark::None);   // seen stays seen
        b.pane(p, Mark::None, "", s, 7);
        CHECK(b.pane(p, Mark::Done, "", s, 8));         // another turn
        // The same session waiting in a terminal, by its hook: once.
        b.pane(p, Mark::Waiting, "", s, 9);
        b.apply(3, Action::Waiting, "", s, 9);
        CHECK(b.waitingCount() == 1 && b.terminalFor("s1", "") == 3 && b.paneFor("s1") == p);
        b.apply(3, Action::Done, "", s, 10);
        CHECK(b.waitingCount() == 1);
        CHECK(b.nextWaiting({3, p}, 3) == p);
        // Another conversation in the pane.
        b.pane(p, Mark::None, "", {"s2", "", "/w"}, 11);
        CHECK(b.paneFor("s1") == 0 && b.paneFor("s2") == p);
        b.pane(p, Mark::Waiting, "", {"s2", "", "/w"}, 12);
        CHECK(b.waitingCount() == 1 && b.forget(p) && b.waitingCount() == 0);
    }

    GROUP("attention:session-roots");
    {
        std::vector<std::string> m{"/r/src/a.mm", "/r/.claude/worktrees/agent-1/src/a.mm",
                                   "/tmp/claude-501/x/s1/scratchpad/src/a.mm"};
        std::vector<bool> k = preferSessionMatches(m, {"/r/.claude/worktrees/agent-1"});
        CHECK((k == std::vector<bool>{false, true, false}));
        k = preferSessionMatches(m, {"/tmp/claude-501/x/s1/scratchpad/", "/r/.claude/worktrees/agent-1"});
        CHECK((k == std::vector<bool>{false, true, true}));
        // Nothing under the session's roots: every match stays.
        k = preferSessionMatches(m, {"/elsewhere", ""});
        CHECK((k == std::vector<bool>{true, true, true}));
        CHECK((preferSessionMatches(m, {}) == std::vector<bool>{true, true, true}));
        // A root is a folder, not a prefix of a name.
        k = preferSessionMatches({"/r/.claude/worktrees/agent-10/a"}, {"/r/.claude/worktrees/agent-1"});
        CHECK((k == std::vector<bool>{true}));
    }
}
