// agent_view_tests.inc — the `agentview:*` groups of run_tests.cpp
// (AgentView.h): the words and groupings the Agents panel, the worktrees in
// the file tree and the Evidence view show.

static void testAgentView() {
    using namespace AgentView;
    using AgentIndex::Place;

    GROUP("agentview:groups");
    {
        std::vector<AgentIndex::FileTouch> files(5);
        files[0].path = "/p/a.txt"; files[0].place = Place::Main; files[0].writes = 1;
        files[1].path = "/tmp/x/scratchpad/r.md"; files[1].place = Place::Outside; files[1].edits = 2;
        files[2].path = "/p/.claude/worktrees/agent-1/b.h"; files[2].place = Place::Worktree;
        files[2].writes = 1;
        files[3].path = "/p/refused.txt"; files[3].place = Place::Main; files[3].failed = 1;
        files[4].path = "/p/c.txt"; files[4].place = Place::Main; files[4].edits = 1;
        std::vector<FileGroup> g = groupFiles(files);
        CHECK(g.size() == 3);
        CHECK(g[0].place == Place::Main && g[0].files == std::vector<size_t>({0, 4}));
        CHECK(g[1].place == Place::Worktree && g[1].files == std::vector<size_t>({2}));
        CHECK(g[2].place == Place::Outside && g[2].files == std::vector<size_t>({1}));
        CHECK(groupFiles({}).empty());
        std::vector<AgentIndex::FileTouch> onlyFailed(1);
        onlyFailed[0].failed = 2;
        CHECK(groupFiles(onlyFailed).empty());
    }

    GROUP("agentview:folder-text");
    CHECK(folderText("/p/src/a.cpp", Place::Main, "/p", "", "", "/h") == "src");
    CHECK(folderText("/p/a.cpp", Place::Main, "/p", "", "", "/h") == "");
    CHECK(folderText("/p/.claude/worktrees/agent-1/src/x.h", Place::Worktree, "/p",
                     "/p/.claude/worktrees/agent-1", "", "/h") == "src");
    // Another session's worktree, found by its folder name.
    CHECK(folderText("/p/.claude/worktrees/agent-2/lib/y.h", Place::Worktree, "/p",
                     "/p/.claude/worktrees/agent-1", "", "/h") == "lib");
    CHECK(folderText("/p/.claude/worktrees/agent-2/y.h", Place::Worktree, "/p", "", "", "/h") == "");
    CHECK(folderText("/t/c/-p/s1/scratchpad/r.md", Place::Outside, "/p", "", "/t/c/-p/s1/scratchpad",
                     "/h") == "scratchpad");
    CHECK(folderText("/t/c/-p/s1/scratchpad/out/r.md", Place::Outside, "/p", "",
                     "/t/c/-p/s1/scratchpad", "/h") == "scratchpad/out");
    CHECK(folderText("/h/notes/x.md", Place::Outside, "/p", "", "", "/h") == "~/notes");
    CHECK(folderText("/h/x.md", Place::Outside, "/p", "", "", "/h") == "~");
    CHECK(folderText("/hx/x.md", Place::Outside, "/p", "", "", "/h") == "/hx");
    CHECK(folderText("/tmp/../tmp/x.md", Place::Outside, "/p", "", "", "/h") == "/tmp");

    GROUP("agentview:row-text");
    CHECK(countsText(3, 12) == "3 files, 12 commands");
    CHECK(countsText(1, 1) == "1 file, 1 command");
    CHECK(countsText(0, 2) == "no files, 2 commands");
    CHECK(countsText(2, 0) == "2 files, no commands");
    CHECK(countsText(0, 0) == "no files or commands");
    CHECK(detailLine(true, "5 min", "worktree-agent-a1", 3, 12) ==
          "running \xC2\xB7 5 min \xC2\xB7 worktree-agent-a1 \xC2\xB7 3 files, 12 commands");
    CHECK(detailLine(false, "", "", 0, 0) == "finished \xC2\xB7 no files or commands");

    GROUP("agentview:running");
    {
        std::vector<RunningAgent> running(3);
        running[0].terminal = 1;
        running[0].agent = "Antigravity";
        running[0].title = "Antigravity CLI \xC2\xB7 Fix the build";
        running[0].sessions = {"a1", "a2"};
        running[1].terminal = 2;
        running[1].agent = "Claude Code";
        running[1].title = "\xE2\x9C\xB3 Rename the parser";
        running[1].sessions = {"c1"};
        running[2].terminal = 3;
        running[2].agent = "Antigravity";
        running[2].title = "agy";
        CHECK(sessionsOf(running) == (std::set<std::string>{"a1", "a2", "c1"}));
        // a2 is listed (a subagent's id counts too); c1 is not, nor the third.
        CHECK(unlisted(running, {"a2", "zz"}) == (std::vector<size_t>{1, 2}));
        CHECK(unlisted(running, {"a1", "c1"}) == std::vector<size_t>{2});
        CHECK(unlisted({}, {"a1"}).empty());
        CHECK(runningName(running[0].title, "Antigravity") == "Fix the build");
        CHECK(runningName(running[1].title, "Claude Code") == "Rename the parser");
        // Claude Code's braille spinner.
        CHECK(runningName("\xE2\xA0\x82 Working", "Claude Code") == "Working");
        CHECK(runningName("agy", "Antigravity") == "Antigravity in a terminal");
        CHECK(runningName("", "Claude Code") == "Claude Code in a terminal");
        CHECK(runningName("Antigravity CLI", "Antigravity") == "Antigravity in a terminal");
        CHECK(runningName("\xC3\x84rger", "Antigravity") == "\xC3\x84rger");
        CHECK(runningDetail(RowState::Running, "Antigravity") ==
              "running \xC2\xB7 Antigravity \xC2\xB7 in a terminal, no session found");
        CHECK(runningDetail(RowState::Waiting, "Claude Code") ==
              "waiting for you \xC2\xB7 Claude Code \xC2\xB7 in a terminal, no session found");
    }

    GROUP("agentview:row-state");
    // The terminal's mark (the tab's dot) wins over the transcript's age.
    CHECK(rowState(true, 0, 0) == RowState::Running && rowState(false, 0, 0) == RowState::Finished);
    CHECK(rowState(true, 1, 0) == RowState::Waiting && rowState(false, 1, 0) == RowState::Waiting);
    CHECK(rowState(true, 2, 0) == RowState::Done && rowState(false, 2, 0) == RowState::Done);
    // A subagent's row: the mark is its parent's.
    CHECK(rowState(true, 1, 1) == RowState::Running && rowState(false, 2, 2) == RowState::Finished);
    CHECK(detailLine(RowState::Waiting, "1 min", "main", 0, 3) ==
          "waiting for you \xC2\xB7 1 min \xC2\xB7 main \xC2\xB7 no files, 3 commands");
    CHECK(detailLine(RowState::Done, "", "", 1, 0) == "done \xC2\xB7 1 file, no commands");
    CHECK(detailLine(RowState::Running, "", "", 0, 0) == detailLine(true, "", "", 0, 0));
    CHECK(std::string(stateWord(RowState::Waiting)) == "waiting" &&
          std::string(stateWord(RowState::Done)) == "done" &&
          std::string(stateWord(RowState::Running)) == "running" &&
          std::string(stateWord(RowState::Finished)) == "finished");
    CHECK(summaryLine(1, 1, 2) == "1 waiting \xC2\xB7 1 running \xC2\xB7 2 sessions");
    CHECK(summaryLine(0, 2, 3) == "2 running \xC2\xB7 3 sessions");
    CHECK(summaryLine(0, 0, 1) == "1 session" && summaryLine(0, 0, 0).empty());
    CHECK(emptyText(false, false, "/h/.claude/projects").find("Reading") == 0);
    CHECK(emptyText(true, true, "/h/.claude/projects").find("/h/.claude/projects does not exist") !=
          std::string::npos);
    CHECK(emptyText(false, true, "/h/.claude/projects") ==
          "No agent sessions have worked in this folder.");

    GROUP("agentview:dashboard");
    {
        // Counts below 0: a session read only to its first prompt.
        CHECK(detailLine(RowState::Finished, "3 d", "main", -1, -1) ==
              "finished \xC2\xB7 3 d \xC2\xB7 main");
        CHECK(emptyText(false, true, "/h/.claude/projects", "Claude Code", true) ==
              "No agent sessions are recorded on this Mac.");
        CHECK(emptyText(true, true, "/h/.claude/projects", "Claude Code", true)
                  .find("has worked on this Mac.") != std::string::npos);
        // The folder a session is listed under: its own, a worktree's
        // repository for a worktree under .claude/worktrees.
        CHECK(AgentIndex::projectFolder("/u/shop/src") == "/u/shop/src");
        CHECK(AgentIndex::projectFolder("/u/shop/.claude/worktrees/agent-a1/src") == "/u/shop");
        CHECK(AgentIndex::projectFolder("/u/shop", "/u/shop/.claude/worktrees/agent-b") == "/u/shop");
        CHECK(AgentIndex::projectFolder("/u/shop/.claude/worktrees/a/.claude/worktrees/b") == "/u/shop");
        CHECK(AgentIndex::projectFolder("/u/shop/") == "/u/shop");
        CHECK(AgentIndex::projectFolder("").empty());
        std::vector<DashboardSession> s(6);
        s[0].cwd = "/u/shop"; s[0].lastActivity = 100;
        s[1].cwd = "/u/blog"; s[1].lastActivity = 500;
        s[2].cwd = "/u/shop/.claude/worktrees/agent-x"; s[2].lastActivity = 300;
        s[3].cwd = ""; s[3].lastActivity = 900;   // no folder recorded: last
        s[4].cwd = "/u/blog"; s[4].lastActivity = 50;
        s[5].cwd = "/srv/app"; s[5].worktree = ""; s[5].lastActivity = 200;
        std::vector<FolderGroup> g = groupByFolder(s);
        CHECK(g.size() == 4);
        if (g.size() == 4) {
            CHECK(g[0].folder == "/u/blog" && g[0].sessions == std::vector<size_t>({1, 4}) &&
                  g[0].newest == 500);
            CHECK(g[1].folder == "/u/shop" && g[1].sessions == std::vector<size_t>({2, 0}));
            CHECK(g[2].folder == "/srv/app" && g[2].sessions == std::vector<size_t>({5}));
            CHECK(g[3].folder.empty() && g[3].sessions == std::vector<size_t>({3}));
        }
        CHECK(groupByFolder({}).empty());
        CHECK(folderTitle("/Users/u/Code/shop", "/Users/u") == "~/Code/shop");
        CHECK(folderTitle("/Users/u", "/Users/u/") == "~");
        CHECK(folderTitle("/Users/uu/x", "/Users/u") == "/Users/uu/x");
        CHECK(folderTitle("/srv/app", "/Users/u") == "/srv/app");
        CHECK(folderTitle("", "/Users/u") == "No folder recorded");
    }

    GROUP("agentview:worktrees");
    CHECK(worktreeBadge(3, true) == "3 ahead \xC2\xB7 modified");
    CHECK(worktreeBadge(1, false) == "1 ahead");
    CHECK(worktreeBadge(0, false) == "up to date");
    CHECK(worktreeBadge(0, true) == "modified");
    CHECK(worktreeBadge(-1, false) == "");
    CHECK(worktreeBadge(-1, true) == "modified");
    {
        std::vector<AgentIndex::Worktree> all = AgentIndex::parseWorktreeList(
            "worktree /p\nHEAD 1111\nbranch refs/heads/main\n\n"
            "worktree /p/.claude/worktrees/agent-a1\nHEAD 2222\n"
            "branch refs/heads/worktree-agent-a1\n\n");
        CHECK(mainRef(all) == "main");
        std::vector<AgentIndex::Worktree> detached = AgentIndex::parseWorktreeList(
            "worktree /p\nHEAD abcd\ndetached\n\n");
        CHECK(mainRef(detached) == "abcd");
        CHECK(mainRef({}) == "");
        // Compared with main where the branch left it, when that was found.
        CompareBase base = compareBase("main", "0123456789abcdef0123456789abcdef01234567\n");
        CHECK(base.ref == "0123456789abcdef0123456789abcdef01234567");
        CHECK(base.label == "main at the branch point (0123456)");
        CHECK(compareBase("main", "").ref == "main" && compareBase("main", "").label == "main");
        CHECK(compareBase("main", "fatal: no merge base\n").ref == "main");
        // No sessions for / or the home folder.
        CHECK(!indexesFolder("/", "/Users/me") && !indexesFolder("/Users/me", "/Users/me") &&
              !indexesFolder("/Users/me/", "/Users/me") && !indexesFolder("", "/Users/me"));
        CHECK(indexesFolder("/Users/me/code", "/Users/me") && indexesFolder("/Users", "/Users/me"));
    }
    {
        static const char nsz[] =
            "M\0src/a.cpp\0A\0src/new.h\0R087\0old/name.txt\0new/name.txt\0D\0gone.md\0";
        static const char utz[] = "notes/todo.md\0src/a.cpp\0";
        std::string ns(nsz, sizeof nsz - 1), untracked(utz, sizeof utz - 1);
        std::vector<Change> c = parseChanges(ns, untracked);
        CHECK(c.size() == 5);
        CHECK(c[0].path == "gone.md" && c[0].status == 'D');
        CHECK(c[1].path == "new/name.txt" && c[1].status == 'R' && c[1].from == "old/name.txt");
        CHECK(c[2].path == "notes/todo.md" && c[2].status == '?');
        CHECK(c[3].path == "src/a.cpp" && c[3].status == 'M');   // not repeated as untracked
        CHECK(c[4].path == "src/new.h" && c[4].status == 'A');
        CHECK(parseChanges("", "").empty());
        CHECK(parseChanges(std::string("M\0", 2), "").empty());   // cut short: nothing made up
    }

    GROUP("agentview:evidence-text");
    {
        AgentEvidence::Summary s;
        CHECK(summaryText(s) == "");
        s.found = true; s.format = "count"; s.passed = 3630; s.failed = 1;
        CHECK(summaryText(s) == "1 failed, 3,630 passed");
        s.failed = 0;
        CHECK(summaryText(s) == "3,630 passed, 0 failed");
        s.format = "pytest"; s.passed = 12; s.skipped = 1;
        CHECK(summaryText(s) == "12 passed, 1 skipped");
        s.errors = 2; s.passed = 5; s.skipped = 0;
        CHECK(summaryText(s) == "2 errors, 5 passed");
        s.errors = 1;
        CHECK(summaryText(s) == "1 error, 5 passed");
        AgentEvidence::Command c;
        CHECK(std::string(resultWord(c)) == "running");
        c.answered = true;
        CHECK(std::string(resultWord(c)) == "ok");
        c.isError = true;
        CHECK(std::string(resultWord(c)) == "error");
        CHECK(moreLinesText(1234) == "1,234 more lines");
        CHECK(moreLinesText(1) == "1 more line");
        CHECK(moreLinesText(-1) == "more lines");
        CHECK(clipLine("short") == "short");
        CHECK(clipLine(std::string(500, 'x'), 10) == std::string(10, 'x') + "\xE2\x80\xA6");
        // Never inside a character: "é" is two bytes.
        std::string accents;
        for (int i = 0; i < 10; i++) accents += "\xC3\xA9";
        std::string cut = clipLine(accents, 5);
        CHECK(cut == "\xC3\xA9\xC3\xA9\xE2\x80\xA6");
    }

    GROUP("agentview:not-found");
    CHECK(notFoundText("src/a.py", {"/Users/u/p", "/Users/u/p/.claude/worktrees/agent-1",
                                    "/private/tmp/claude-501/x/s1/scratchpad"},
                       "/Users/u") ==
          "Not found: src/a.py (looked in ~/p, ~/p/.claude/worktrees/agent-1, "
          "/private/tmp/claude-501/x/s1/scratchpad)");
    CHECK(notFoundText("x", {}, "/h") == "Not found: x");
    CHECK(notFoundText("x", {"/hx/y"}, "/h") == "Not found: x (looked in /hx/y)");
}
