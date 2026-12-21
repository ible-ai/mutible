// antigravity_hooks_tests.inc — the `agyhooks:*` groups of run_tests.cpp
// (AntigravityHooks.h: the waiting dots from Antigravity's `agy` hooks).
// Included after attention_tests.inc. The hook inputs follow
// antigravity.google/docs/hooks (camelCase fields, toolCall {name, args},
// Stop's terminationReason); written to the docs, not recorded from agy.
// Files are written only under a scratch folder, never ~/.gemini.

#include "AntigravityHooks.h"

static std::string agyHookInput(const std::string &event, const std::string &extra) {
    return "{\"hookEventName\": \"" + event +
           "\", \"conversationId\": \"c-1\", \"rootConversationId\": \"c-1\", "
           "\"transcriptPath\": \"/h/.gemini/antigravity-cli/brain/c-1/.system_generated/logs/"
           "transcript.jsonl\", \"cwd\": \"/w\", \"workspacePaths\": [\"/w\"], "
           "\"modelName\": \"m\"" +
           (extra.empty() ? std::string() : ", " + extra) + "}";
}

static void testAntigravityHooks() {
    using namespace AntigravityHooks;
    using ClaudeHooks::Action;

    GROUP("agyhooks:input");
    {
        HookInput in;
        CHECK(parseHookInput(agyHookInput("PreToolUse",
                                          "\"toolCall\": {\"id\": \"t1\", \"name\": \"ask_question\", "
                                          "\"args\": {\"questions\": [{\"question\": \"Which DB?\", "
                                          "\"options\": [\"a\", \"b\"], \"is_multi_select\": false}]}}, "
                                          "\"stepIdx\": 3"),
                             in));
        CHECK(in.event == "PreToolUse" && in.conversationId == "c-1" && in.cwd == "/w");
        CHECK(in.tool == "ask_question" && in.question == "Which DB?");
        CHECK(in.transcriptPath.find("/brain/c-1/") != std::string::npos);
        CHECK(parseHookInput(agyHookInput("Stop", "\"terminationReason\": \"NO_TOOL_CALL\", "
                                                  "\"fullyIdle\": true, \"executionNum\": 0"),
                             in));
        CHECK(in.event == "Stop" && in.terminationReason == "NO_TOOL_CALL" && in.tool.empty());
        // Another tool's arguments are not read for a question.
        CHECK(parseHookInput(agyHookInput("PreToolUse", "\"toolCall\": {\"name\": \"run_command\", "
                                                        "\"args\": {\"question\": \"x?\"}}"),
                             in));
        CHECK(in.tool == "run_command" && in.question.empty());
        CHECK(!parseHookInput("[1]", in) && !parseHookInput("not json", in));
        // Claude Code's spelling is not agy's: nothing is read from it.
        CHECK(parseHookInput("{\"hook_event_name\": \"Stop\"}", in) && in.event.empty());
    }

    GROUP("agyhooks:decide");
    {
        HookInput in;
        auto decideFor = [&](const std::string &event, const std::string &extra) {
            parseHookInput(agyHookInput(event, extra), in);
            return decide(in);
        };
        Decision d = decideFor("PreToolUse", "\"toolCall\": {\"name\": \"ask_question\", \"args\": "
                                             "{\"questions\": [{\"question\": \"Ship it?\"}]}}");
        CHECK(d.action == Action::Waiting && d.message == "Ship it?");
        d = decideFor("PreToolUse", "\"toolCall\": {\"name\": \"ask_question\", \"args\": {}}");
        CHECK(d.action == Action::Waiting && d.message == "Antigravity has a question for you");
        CHECK(decideFor("PreToolUse", "\"toolCall\": {\"name\": \"run_command\"}").action ==
              Action::None);
        // agy 1.6's tools for asking for more permission wait for the user
        // too.
        for (const char *tool : {"ask_permission", "ask_custom_permission"}) {
            d = decideFor("PreToolUse", std::string("\"toolCall\": {\"name\": \"") + tool +
                                            "\", \"args\": {}}");
            CHECK(d.action == Action::Waiting && d.message == "Antigravity asks for permission");
        }
        CHECK(askingTools().size() == 3 && askingTools()[0] == kAskingTool &&
              isAskingTool("ask_permission") && !isAskingTool("run_command"));
        CHECK(decideFor("PostToolUse", "\"toolCall\": {\"name\": \"ask_question\"}").action ==
              Action::Clear);
        CHECK(decideFor("PreInvocation", "\"invocationNum\": 0").action == Action::Clear);
        CHECK(decideFor("Stop", "\"terminationReason\": \"NO_TOOL_CALL\"").action == Action::Done);
        CHECK(decideFor("Stop", "\"terminationReason\": \"ERROR\"").action == Action::Done);
        CHECK(decideFor("Stop", "\"terminationReason\": \"USER_CANCELED\"").action == Action::Clear);
        CHECK(decideFor("SessionStart", "").action == Action::None);
        CHECK(decideFor("PostInvocation", "").action == Action::None);
        // A subagent's loop ending, or calling its model, is not the user's
        // turn; its question still is.
        const std::string sub = "\"conversationId\": \"c-2\", \"rootConversationId\": \"c-1\"";
        parseHookInput("{\"hookEventName\": \"Stop\", " + sub + "}", in);
        CHECK(isSubagent(in) && decide(in).action == Action::None);
        parseHookInput("{\"hookEventName\": \"PreInvocation\", " + sub + "}", in);
        CHECK(decide(in).action == Action::None);
        parseHookInput("{\"hookEventName\": \"PreToolUse\", " + sub +
                           ", \"toolCall\": {\"name\": \"ask_question\"}}",
                       in);
        CHECK(decide(in).action == Action::Waiting);
        // An agy older than rootConversationId: every event is the session's.
        parseHookInput("{\"hookEventName\": \"Stop\", \"conversationId\": \"c-2\"}", in);
        CHECK(!isSubagent(in) && decide(in).action == Action::Done);
    }

    GROUP("agyhooks:notify");
    {
        Json args;
        int pid = 0;
        CHECK(notifyArgsFromHook(agyHookInput("Stop", "\"terminationReason\": \"NO_TOOL_CALL\""),
                                 "4", "321", args, pid));
        CHECK(pid == 321 && args["terminal"].asInt() == 4 && args["state"].asString() == "done" &&
              args["event"].asString() == "Stop" && args["session_id"].asString() == "c-1" &&
              args["cwd"].asString() == "/w" && !args.has("tool") && !args.has("message"));
        CHECK(notifyArgsFromHook(agyHookInput("PreToolUse",
                                              "\"toolCall\": {\"name\": \"ask_question\", \"args\": "
                                              "{\"questions\": [{\"question\": \"A\\nor B?\"}]}}"),
                                 "4", "321", args, pid));
        CHECK(args["state"].asString() == "waiting" && args["tool"].asString() == "ask_question" &&
              args["message"].asString() == "A or B?");
        // agy 1.6.1 hands its hooks transcript_full.jsonl; mutible reads
        // transcript.jsonl beside it.
        CHECK(args["transcript_path"].asString() ==
              "/h/.gemini/antigravity-cli/brain/c-1/.system_generated/logs/transcript.jsonl");
        CHECK(mutibleTranscript("/b/c/.system_generated/logs/transcript_full.jsonl") ==
              "/b/c/.system_generated/logs/transcript.jsonl");
        CHECK(mutibleTranscript("/b/c/.system_generated/logs/transcript.jsonl") ==
              "/b/c/.system_generated/logs/transcript.jsonl");
        CHECK(mutibleTranscript("") == "" && mutibleTranscript("x") == "x");
        // As agy 1.6.1 sent it (recorded 2026-12-20, paths made neutral):
        // the fields the parser reads are all there.
        CHECK(notifyArgsFromHook(
            "{\"artifactDirectoryPath\": \"/h/.gemini/antigravity-cli/brain/7bd4\", "
            "\"continuationActive\": false, \"conversationId\": \"7bd4\", \"cwd\": \"/w\", "
            "\"error\": \"\", \"executionNum\": 0, \"fullyIdle\": true, \"hookEventName\": \"Stop\", "
            "\"lastUserInput\": \"Read a.py\", \"modelName\": \"gemini-helium-high\", "
            "\"rootConversationId\": \"7bd4\", \"terminationReason\": \"NO_TOOL_CALL\", "
            "\"transcriptPath\": \"/h/.gemini/antigravity-cli/brain/7bd4/.system_generated/logs/"
            "transcript_full.jsonl\", \"workspacePaths\": [\"/w\"]}",
            "4", "321", args, pid));
        CHECK(args["state"].asString() == "done" && args["session_id"].asString() == "7bd4" &&
              args["transcript_path"].asString() ==
                  "/h/.gemini/antigravity-cli/brain/7bd4/.system_generated/logs/transcript.jsonl");
        CHECK(notifyArgsFromHook(agyHookInput("PreToolUse",
                                              "\"toolCall\": {\"name\": \"ask_permission\", "
                                              "\"args\": {}}"),
                                 "4", "321", args, pid));
        CHECK(args["state"].asString() == "waiting" && args["tool"].asString() == "ask_permission" &&
              args["message"].asString() == "Antigravity asks for permission");
        // The request is one the app takes.
        std::string err;
        CHECK(ControlChannel::validateArgs(*ControlChannel::findCommand("notify"), args, err));
        // Nothing to send: no variables, not a hook's input, an event that
        // means nothing here.
        CHECK(!notifyArgsFromHook(agyHookInput("Stop", ""), nullptr, "321", args, pid));
        CHECK(!notifyArgsFromHook(agyHookInput("Stop", ""), "4", "", args, pid));
        CHECK(!notifyArgsFromHook("garbage", "4", "321", args, pid));
        CHECK(!notifyArgsFromHook(agyHookInput("SessionStart", ""), "4", "321", args, pid));
        CHECK(std::string(kHookReply) == "{}\n");
    }

    GROUP("agyhooks:merge");
    {
        // A file not there yet: mutible's hook alone, every event.
        ClaudeHooks::MergeResult r = merge("", kCommand);
        CHECK(r.ok && r.changed && r.added.size() == 4);
        Json j;
        CHECK(Json::parse(r.text, j) && j.isObject() && j.size() == 1);
        const Json &ours = j[kHookName];
        CHECK(ours["Stop"][0]["type"].asString() == "command" &&
              ours["Stop"][0]["command"].asString() == kCommand &&
              ours["Stop"][0]["timeout"].asInt() == 10);
        CHECK(ours["PreInvocation"][0]["command"].asString() == kCommand);
        CHECK(ours["PreToolUse"][0]["matcher"].asString() == "ask_question" &&
              ours["PreToolUse"][0]["hooks"][0]["command"].asString() == kCommand);
        CHECK(ours["PostToolUse"][0]["matcher"].asString() == "ask_question");
        // A group for each tool that waits for the user, a plain name each.
        CHECK(ours["PreToolUse"].size() == 3 && ours["PostToolUse"].size() == 3);
        CHECK(ours["PreToolUse"][1]["matcher"].asString() == "ask_permission" &&
              ours["PreToolUse"][2]["matcher"].asString() == "ask_custom_permission" &&
              ours["PostToolUse"][2]["hooks"][0]["command"].asString() == kCommand);
        CHECK(installed(r.text) && !installed(""));
        CHECK(r.text.find("\n  \"mutible-waiting-dots\": {") != std::string::npos);   // two spaces
        // The user's hooks stay as they were, in their order, ours after.
        const std::string mine =
            "{\"my-linter-hook\": {\"PostToolUse\": [{\"matcher\": \"run_command\", \"hooks\": "
            "[{\"type\": \"command\", \"command\": \"./scripts/lint.sh\", \"timeout\": 10}]}]}, "
            "\"safety-gate\": {\"enabled\": false, \"PreToolUse\": [{\"matcher\": \"run_command\", "
            "\"hooks\": [{\"command\": \"./scripts/safety-check.sh\"}]}]}}";
        r = merge(mine, kCommand);
        CHECK(r.ok && r.changed && Json::parse(r.text, j));
        Json before;
        Json::parse(mine, before);
        CHECK(j.size() == 3 && j.items()[0].first == "my-linter-hook" &&
              j.items()[1].first == "safety-gate" && j.items()[2].first == kHookName);
        CHECK(j["my-linter-hook"] == before["my-linter-hook"] &&
              j["safety-gate"] == before["safety-gate"]);
        // Again: nothing changes.
        ClaudeHooks::MergeResult again = merge(r.text, kCommand);
        CHECK(again.ok && !again.changed && again.text.empty() && installed(r.text));
        // An older or partial copy of ours is replaced in its place; the
        // launcher's path counts as ours.
        const std::string partial =
            "{\"mutible-waiting-dots\": {\"Stop\": [{\"command\": \"mutible notify --from-agy-hook\"}]}, "
            "\"after\": {}}";
        CHECK(!installed(partial));
        r = merge(partial, kCommand);
        CHECK(r.ok && r.changed && r.added.size() == 3 && Json::parse(r.text, j));
        CHECK(j.items()[0].first == kHookName && j.items()[1].first == "after" &&
              j[kHookName]["PreInvocation"][0]["command"].asString() == kCommand);
        const std::string path = commandFor("/Applications/My Apps/Mutible.app/Contents/Resources/mutible");
        CHECK(path == "'/Applications/My Apps/Mutible.app/Contents/Resources/mutible' notify "
                      "--from-antigravity-hook");
        CHECK(std::string(kCommand) == "mutible notify --from-antigravity-hook");
        CHECK(commandFor("") == kCommand &&
              commandFor("/opt/mutible") == "/opt/mutible notify --from-antigravity-hook");
        CHECK(isOurCommand(path) && isOurCommand(kCommand) && !isOurCommand("mutible notify --from-hook") &&
              !isOurCommand("./scripts/lint.sh"));
        CHECK(installed(merge("", path).text));
        // The flag as mutible 1.6.37 and earlier installed it is still ours:
        // a complete hook of that spelling is installed as it is, and is not
        // rewritten (no reinstall for the rename alone).
        CHECK(isOurCommand("mutible notify --from-agy-hook") &&
              isOurCommand("'/Applications/Mutible.app/Contents/Resources/mutible' notify --from-agy-hook"));
        {
            std::string old = ControlChannel::prettyJson(configuration("mutible notify --from-agy-hook"));
            CHECK(installed(old));
            ClaudeHooks::MergeResult kept = merge(old, kCommand);
            CHECK(kept.ok && !kept.changed && kept.text.empty());
            RemoveResult gone = removeHook(old);
            CHECK(gone.ok && gone.changed && gone.empty);
        }
        // mutible 1.6.36's hook (ask_question's group alone, under the
        // launcher's path) is brought up to date in its place: the tool
        // events gain the permission tools' groups.
        Json oldHook = configuration(path)[kHookName];
        for (const char *ev : {"PreToolUse", "PostToolUse"}) {
            Json one = Json::array();
            one.push(oldHook[ev][0]);
            oldHook.set(ev, one);
        }
        Json old = Json::object();
        old.set(kHookName, oldHook);
        old.set("after", Json::object());
        const std::string oldText = ControlChannel::prettyJson(old);
        CHECK(!installed(oldText));
        r = merge(oldText, path);
        CHECK(r.ok && r.changed && r.added.size() == 2 && r.added[0] == "PreToolUse" &&
              r.added[1] == "PostToolUse" && Json::parse(r.text, j));
        CHECK(j.items()[0].first == kHookName && j.items()[1].first == "after" &&
              j[kHookName]["PreToolUse"].size() == 3 && installed(r.text));
        // Turned off by the user: theirs, so installed and left alone.
        const std::string off = "{\"mutible-waiting-dots\": {\"enabled\": false}}";
        r = merge(off, kCommand);
        CHECK(r.ok && !r.changed && installed(off));
        // Refused: not JSON, not an object, ours not an object.
        CHECK(!merge("{", kCommand).ok && !merge("[]", kCommand).ok);
        r = merge("{\"mutible-waiting-dots\": []}", kCommand);
        CHECK(!r.ok && r.error.find("not an object") != std::string::npos);
        CHECK(!installed("{") && !installed("[]"));
        // Claude Code's hooks are not agy's.
        CHECK(!installed("{\"hooks\": {\"Stop\": [{\"hooks\": [{\"command\": \"mutible notify --from-hook\"}]}]}}"));
        CHECK(configuration(kCommand).size() == 1 && events().size() == 4);
    }

    GROUP("agyhooks:remove");
    {
        const std::string mine = "{\"my-linter-hook\": {\"Stop\": [{\"command\": \"x\"}]}}";
        const std::string withOurs = merge(mine, kCommand).text;
        RemoveResult r = removeHook(withOurs);
        Json j, before;
        Json::parse(mine, before);
        CHECK(r.ok && r.changed && !r.empty && Json::parse(r.text, j) && j == before);
        r = removeHook(mine);
        CHECK(r.ok && !r.changed && r.text.empty());
        r = removeHook(merge("", kCommand).text);
        CHECK(r.ok && r.changed && r.empty && r.text == "{}\n");
        CHECK(removeHook("").ok && !removeHook("").changed);
        CHECK(!removeHook("{").ok && !removeHook("3").ok);
    }

    GROUP("agyhooks:install");
    {
        namespace fs = std::filesystem;
        std::error_code ec;
        const fs::path dir = fs::temp_directory_path() /
                             ("mutible-agyhooks-" + std::to_string((long)getpid()));
        fs::remove_all(dir, ec);
        fs::create_directories(dir, ec);
        auto read = [](const fs::path &p) {
            std::ifstream in(p, std::ios::binary);
            std::stringstream ss;
            ss << in.rdbuf();
            return ss.str();
        };
        // The global file under a scratch home: its folders made 0700.
        const std::string home = (dir / "home").string();
        const std::string file = hooksPath(AgentHarness::antigravityHome("", home + "/") + "/");
        CHECK(file == home + "/.gemini/config/hooks.json");
        // Another tool's data folder (agent.antigravity-home): config/ in it.
        CHECK(hooksPath("/Users/u/.corp-agent/") == "/Users/u/.corp-agent/config/hooks.json");
        ClaudeHooks::InstallResult r = install(file, kCommand, 1763200000);
        CHECK(r.ok && r.changed && r.backup.empty() && r.added.size() == 4 && installed(read(file)));
        struct stat st;
        CHECK(::stat(file.c_str(), &st) == 0 && (st.st_mode & 07777) == 0600);
        CHECK(::stat((home + "/.gemini").c_str(), &st) == 0 && (st.st_mode & 07777) == 0700);
        CHECK(::stat((home + "/.gemini/config").c_str(), &st) == 0 && (st.st_mode & 07777) == 0700);
        r = install(file, kCommand, 1763200000);
        CHECK(r.ok && !r.changed && r.backup.empty());
        // Undo when only ours was there: backed up, then the file goes.
        UninstallResult u = uninstall(file, 1763200000);
        CHECK(u.ok && u.changed && u.removedFile && !u.backup.empty() && !fs::exists(file) &&
              installed(read(u.backup)));
        u = uninstall(file, 1763200000);   // nothing there: nothing to do
        CHECK(u.ok && !u.changed && u.backup.empty());
        // The user's file: backed up byte for byte, mode kept, theirs kept;
        // undo gives back their hooks.
        const fs::path mine = dir / "hooks.json";
        const std::string original = "{\"reminder\": {\"PreInvocation\": [{\"type\": \"command\", "
                                     "\"command\": \"./remind.sh\"}]}}";
        { std::ofstream(mine) << original; }
        ::chmod(mine.c_str(), 0640);
        r = install(mine.string(), kCommand, 1763200000);
        CHECK(r.ok && r.changed && read(r.backup) == original);
        CHECK(::stat(mine.c_str(), &st) == 0 && (st.st_mode & 07777) == 0640);
        CHECK(installed(read(mine)) && read(mine).find("./remind.sh") != std::string::npos);
        u = uninstall(mine.string(), 1763200000);
        Json j, before;
        Json::parse(original, before);
        CHECK(u.ok && u.changed && !u.removedFile && Json::parse(read(mine), j) && j == before);
        CHECK(u.backup != r.backup && installed(read(u.backup)));
        // A file merge refuses is left as it was, with no backup.
        const fs::path broken = dir / "broken.json";
        { std::ofstream(broken) << "{\"mutible-waiting-dots\": 1}"; }
        r = install(broken.string(), kCommand, 1763200000);
        CHECK(!r.ok && r.refused && r.backup.empty() &&
              read(broken) == "{\"mutible-waiting-dots\": 1}");
        // A symlinked file stays a link through install and undo.
        const fs::path real = dir / "dotfiles-hooks.json";
        const fs::path link = dir / "linked" / "hooks.json";
        fs::create_directories(link.parent_path(), ec);
        fs::create_symlink(real, link, ec);
        r = install(link.string(), kCommand, 1763200000);
        CHECK(r.ok && r.changed && fs::is_symlink(link) && installed(read(real)));
        u = uninstall(link.string(), 1763200000);
        CHECK(u.ok && u.changed && !u.removedFile && fs::is_symlink(link) && read(real) == "{}\n");
        fs::remove_all(dir, ec);
    }

    GROUP("agyhooks:board");
    {
        // agy's events on the board: a question waits through other tools
        // and model calls, its own PostToolUse answers it; PreInvocation
        // clears a done mark.
        Attention::Board b;
        const Attention::Session s{"c-1", "", "/w"};
        b.apply(4, Action::Waiting, "Ship it?", s, 1, "PreToolUse", "ask_question");
        CHECK(!b.apply(4, Action::Clear, "", s, 2, "PreInvocation", ""));
        CHECK(!b.apply(4, Action::Clear, "", s, 3, "PostToolUse", "run_command"));
        CHECK(b.mark(4) == Attention::Mark::Waiting && b.message(4) == "Ship it?");
        CHECK(b.apply(4, Action::Clear, "", s, 4, "PostToolUse", "ask_question"));
        CHECK(b.mark(4) == Attention::Mark::None);
        b.apply(4, Action::Done, "", s, 5, "Stop", "");
        CHECK(b.mark(4) == Attention::Mark::Done);
        CHECK(b.apply(4, Action::Clear, "", s, 6, "PreInvocation", ""));
        CHECK(b.mark(4) == Attention::Mark::None);
    }

    GROUP("agyhooks:command-line");
    {
        auto parse = [](std::vector<std::string> a) {
            return ControlChannel::parseCommandLine(a, "/w", "/Users/me",
                                                    [](const std::string &) { return false; });
        };
        ControlChannel::CliCommand c = parse({"notify", "--from-antigravity-hook"});
        CHECK(c.error.empty() && c.cmd == "notify" && c.fromHook && c.fromAntigravityHook);
        // The old spelling, in hooks mutible 1.6.37 and earlier installed.
        ControlChannel::CliCommand o = parse({"notify", "--from-agy-hook"});
        CHECK(o.error.empty() && o.cmd == "notify" && o.fromHook && o.fromAntigravityHook);
        CHECK(!parse({"notify", "--from-hook"}).fromAntigravityHook);
        CHECK(!parse({"notify", "--from-agy-hook", "--terminal", "3"}).error.empty());
        CHECK(!parse({"notify", "--from-antigravity-hook", "--terminal", "3"}).error.empty());
        CHECK(ControlChannel::usageText("notify").find("--from-antigravity-hook") != std::string::npos);
        CHECK(ControlChannel::usageText("notify").find("--from-agy-hook") != std::string::npos);
    }
}
