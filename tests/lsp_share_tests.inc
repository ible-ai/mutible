// lsp_share_tests.inc — the `lsp:share-*` groups of run_tests.cpp: windows
// on folders of one repository sharing a language server (LspSharing.cpp):
// which servers may be shared, the key they share under, a folder's common
// git dir, which windows a message about a file goes to, the front window
// first (Lsp::FrontFirst), the client's workspace folders, an idle window
// leaving a shared server, and the status line of a shared server.
// Included there, after lsp_idle_tests.inc.

static void testLspShare() {
    GROUP("lsp:share-servers");
    {
        // The list is data: each row a key and the program as found.
        CHECK(Lsp::shareableServers().size() >= 5);
        CHECK(Lsp::shareableServer("typescript",
                                   "/opt/homebrew/bin/typescript-language-server") != nullptr);
        CHECK(Lsp::shareableServer("typescript", "typescript-language-server")->withoutFolders);
        CHECK(Lsp::shareableServer("python", "/x/basedpyright-langserver") != nullptr);
        CHECK(Lsp::shareableServer("python", "/x/pyright-langserver") != nullptr);
        CHECK(!Lsp::shareableServer("python", "/x/pyright-langserver")->withoutFolders);
        CHECK(Lsp::shareableServer("go", "/usr/local/go/bin/gopls") != nullptr);
        CHECK(Lsp::shareableServer("rust", "/Users/me/.cargo/bin/rust-analyzer") != nullptr);
        // Left alone: clangd, pylsp, jedi, a server the settings name, a
        // second server (Ruff), and a known program under another key.
        CHECK(!Lsp::shareableServer("cpp", "/usr/bin/clangd"));
        CHECK(!Lsp::shareableServer("python", "/x/pylsp"));
        CHECK(!Lsp::shareableServer("python", "/x/jedi-language-server"));
        CHECK(!Lsp::shareableServer("python.also", "/x/ruff"));
        CHECK(!Lsp::shareableServer("elixir", "/x/elixir-ls"));
        CHECK(!Lsp::shareableServer("typescript", "/x/gopls"));
        // The name as found, not where a link leads.
        CHECK(!Lsp::shareableServer("typescript",
                                    "/opt/homebrew/lib/node_modules/typescript-language-server/lib/cli.mjs"));
    }

    GROUP("lsp:share-setting");
    {
        // lsp.share-servers, on unless the file says false; a setting, not
        // a server named "share-servers".
        CHECK(Settings().lspShareServers());
        std::vector<SettingsError> e;
        Settings off = parseSettings("lsp.share-servers = false\n", &e);
        CHECK(e.empty() && !off.lspShareServers());
        CHECK(off.lspCustomServers().empty() && off.lspCommand("share-servers").empty());
        CHECK(parseSettings("lsp.share-servers = true\n").lspShareServers());
        std::vector<SettingsError> bad;
        parseSettings("lsp.share-servers = sometimes\n", &bad);
        CHECK(bad.size() == 1);
    }

    GROUP("lsp:share-key");
    {
        auto base = [] {
            Lsp::ShareKeyInput in;
            in.key = "typescript";
            in.program = "/opt/homebrew/bin/typescript-language-server";
            in.realProgram = "/opt/homebrew/lib/node_modules/typescript-language-server/lib/cli.mjs";
            in.args = {"--stdio"};
            in.commonGitDir = "/Users/me/app/.git";
            in.typescript = "/Users/me/app/node_modules/typescript/lib";
            return in;
        };
        const std::string k = Lsp::shareKey(base());
        CHECK(!k.empty());
        // Two worktrees of the repository with the same server, settings and
        // TypeScript (a worktree's node_modules a link to the main
        // checkout's) share.
        CHECK(Lsp::shareKey(base()) == k);
        // Anything that differs is a server of its own.
        auto differs = [&](std::function<void(Lsp::ShareKeyInput &)> change) {
            Lsp::ShareKeyInput in = base();
            change(in);
            return Lsp::shareKey(in) != k;
        };
        CHECK(differs([](Lsp::ShareKeyInput &in) { in.commonGitDir = "/Users/me/other/.git"; }));
        CHECK(differs([](Lsp::ShareKeyInput &in) { in.realProgram = "/x/cli.mjs"; }));
        CHECK(differs([](Lsp::ShareKeyInput &in) { in.args = {"--stdio", "--log-level", "4"}; }));
        CHECK(differs([](Lsp::ShareKeyInput &in) { in.args = {}; }));
        // A worktree with its own, other TypeScript.
        CHECK(differs([](Lsp::ShareKeyInput &in) {
            in.typescript = "/Users/me/app-wt/node_modules/typescript/lib";
        }));
        CHECK(differs([](Lsp::ShareKeyInput &in) { in.typescript = ""; }));
        CHECK(differs([](Lsp::ShareKeyInput &in) {
            in.initializationOptions = Json::object({{"tsserver", Json::object({{"path", "/x"}})}});
        }));
        CHECK(differs([](Lsp::ShareKeyInput &in) {
            in.settings = Json::object({{"typescript", Json::object()}});
        }));
        // The folder's answer, for a server that may run the folder's code.
        CHECK(differs([](Lsp::ShareKeyInput &in) { in.consent = "allow"; }));
        CHECK(differs([](Lsp::ShareKeyInput &in) { in.consent = "deny"; }));
        // Never shared: no repository, a window over SSH, a server not on
        // the list, a program not found.
        auto none = [&](std::function<void(Lsp::ShareKeyInput &)> change) {
            Lsp::ShareKeyInput in = base();
            change(in);
            return Lsp::shareKey(in).empty();
        };
        CHECK(none([](Lsp::ShareKeyInput &in) { in.commonGitDir = ""; }));
        CHECK(none([](Lsp::ShareKeyInput &in) { in.remote = true; }));
        CHECK(none([](Lsp::ShareKeyInput &in) { in.program = "/usr/bin/clangd"; }));
        CHECK(none([](Lsp::ShareKeyInput &in) { in.key = "cpp"; }));
        CHECK(none([](Lsp::ShareKeyInput &in) { in.realProgram = ""; }));
        // gopls does not run the folder's code: the answer is not part of
        // its key (two folders that answered differently share).
        Lsp::ShareKeyInput g;
        g.key = "go";
        g.program = g.realProgram = "/Users/me/go/bin/gopls";
        g.commonGitDir = "/Users/me/app/.git";
        Lsp::ShareKeyInput g2 = g;
        g2.consent = "deny";
        CHECK(!Lsp::shareKey(g).empty() && Lsp::shareKey(g) == Lsp::shareKey(g2));
        // Python: the interpreter is in the settings, so worktrees with
        // their own .venv each get their own.
        Lsp::ShareKeyInput p;
        p.key = "python";
        p.program = p.realProgram = "/x/basedpyright-langserver";
        p.commonGitDir = "/Users/me/app/.git";
        p.settings = Lsp::pythonSettings(Lsp::PythonServer::Pyright, "/Users/me/app/.venv/bin/python");
        Lsp::ShareKeyInput p2 = p;
        p2.settings = Lsp::pythonSettings(Lsp::PythonServer::Pyright, "/Users/me/wt/.venv/bin/python");
        CHECK(Lsp::shareKey(p) != Lsp::shareKey(p2));
        p2.settings = p.settings;
        CHECK(Lsp::shareKey(p) == Lsp::shareKey(p2));
    }

    GROUP("lsp:share-retry-failed");
    {
        // Round 13, ws2: the worktree's window showed its .ts file before
        // the agent linked node_modules. Its key then had no TypeScript, so
        // it could not join the checkout's server (different keys), and
        // its own server, finding no TypeScript, refused initialize.
        Lsp::ShareKeyInput checkout;
        checkout.key = "typescript";
        checkout.program = "/opt/homebrew/bin/typescript-language-server";
        checkout.realProgram = "/opt/homebrew/lib/node_modules/typescript-language-server/lib/cli.mjs";
        checkout.args = {"--stdio"};
        checkout.commonGitDir = "/Users/me/shop/.git";
        checkout.typescript = "/Users/me/shop/node_modules/typescript/lib";
        checkout.consent = "allow";
        Lsp::ShareKeyInput before = checkout;   // the worktree, no node_modules yet
        before.typescript = "";
        CHECK(Lsp::shareKey(before) != Lsp::shareKey(checkout));
        const std::string failedWith = Lsp::startSignature(before);
        CHECK(!failedWith.empty());
        // Opened again with nothing changed: still failed, not started on
        // every file shown (a server that cannot start never spins).
        CHECK(!Lsp::retryFailedStart(failedWith, Lsp::startSignature(before)));
        // The worktree's node_modules linked to the checkout's: what it
        // would start with changed, so it is tried again, and its key is
        // now the checkout's (it joins the shared server).
        Lsp::ShareKeyInput after = before;
        after.typescript = checkout.typescript;
        CHECK(Lsp::retryFailedStart(failedWith, Lsp::startSignature(after)));
        CHECK(Lsp::shareKey(after) == Lsp::shareKey(checkout));
        // Not the repository: the signature is the same in any folder whose
        // server would start the same way, shared or not.
        Lsp::ShareKeyInput elsewhere = after;
        elsewhere.commonGitDir = "";
        CHECK(Lsp::shareKey(elsewhere).empty());
        CHECK(Lsp::startSignature(elsewhere) == Lsp::startSignature(after));
        // Anything else it starts with counts too: an option, a setting,
        // the command, the folder's answer.
        Lsp::ShareKeyInput o = before;
        o.initializationOptions = Json::object({{"tsserver", Json::object({{"path", "/x"}})}});
        CHECK(Lsp::retryFailedStart(failedWith, Lsp::startSignature(o)));
        o = before;
        o.realProgram = "/x/cli.mjs";
        CHECK(Lsp::retryFailedStart(failedWith, Lsp::startSignature(o)));
        o = before;
        o.consent = "deny";
        CHECK(Lsp::retryFailedStart(failedWith, Lsp::startSignature(o)));
        // Nothing known: never tried again by itself (a window over SSH,
        // no program found, or a failure from before signatures).
        Lsp::ShareKeyInput remote = after;
        remote.remote = true;
        CHECK(Lsp::startSignature(remote).empty());
        CHECK(!Lsp::retryFailedStart(failedWith, ""));
        CHECK(!Lsp::retryFailedStart("", Lsp::startSignature(after)));
        Lsp::ShareKeyInput none = after;
        none.realProgram = "";
        CHECK(Lsp::startSignature(none).empty());
    }

    GROUP("lsp:share-git-common-dir");
    {
        // A small disk: the main checkout, a worktree of it, a submodule,
        // a folder in no repository.
        std::set<std::string> dirs = {"/r/app/.git", "/r/app/.git/worktrees/wt",
                                      "/r/app/.git/modules/sub", "/r/app/src"};
        std::map<std::string, std::string> files = {
            {"/r/wt/.git", "gitdir: /r/app/.git/worktrees/wt\n"},
            {"/r/app/.git/worktrees/wt/commondir", "../..\n"},
            {"/r/app/sub/.git", "gitdir: ../.git/modules/sub"},
            {"/r/rel/.git", "gitdir: ../app/.git/worktrees/wt"},
        };
        std::map<std::string, std::string> links = {{"/r/link", "/r/app"}};
        Lsp::GitFs fs;
        fs.isDir = [&](const std::string &p) { return dirs.count(p) != 0; };
        fs.read = [&](const std::string &p) {
            auto it = files.find(p);
            return it == files.end() ? std::string() : it->second;
        };
        fs.realpath = [](const std::string &) { return std::string(); };   // as written
        CHECK((Lsp::gitCommonDir("/r/app", fs)) == std::string("/r/app/.git"));
        // A folder inside the checkout finds it upward.
        CHECK((Lsp::gitCommonDir("/r/app/src/deep/", fs)) == std::string("/r/app/.git"));
        // A worktree leads to the main checkout's.
        CHECK((Lsp::gitCommonDir("/r/wt", fs)) == std::string("/r/app/.git"));
        CHECK((Lsp::gitCommonDir("/r/wt/pkg/a", fs)) == std::string("/r/app/.git"));
        // A relative gitdir, from the folder holding the .git file.
        CHECK((Lsp::gitCommonDir("/r/rel", fs)) == std::string("/r/app/.git"));
        // A submodule has its own (no commondir): never the outer one's.
        CHECK((Lsp::gitCommonDir("/r/app/sub", fs)) == std::string("/r/app/.git/modules/sub"));
        CHECK(Lsp::gitCommonDir("/elsewhere/x", fs).empty());
        CHECK(Lsp::gitCommonDir("", fs).empty());
        // Resolved when the disk can say: a link to the checkout is it.
        fs.realpath = [&](const std::string &p) {
            for (const auto &[from, to] : links)
                if (p.compare(0, from.size(), from) == 0) return to + p.substr(from.size());
            return p;
        };
        dirs.insert("/r/link/.git");
        CHECK((Lsp::gitCommonDir("/r/link", fs)) == std::string("/r/app/.git"));
    }

    GROUP("lsp:share-route");
    {
        std::vector<Lsp::ShareMember> m = {{1, "/r/app", false}, {2, "/r/wt", false},
                                           {3, "/r/app/packages/ui", false}};
        // A file in one window's folder: that window's.
        CHECK((Lsp::membersForFile("/r/wt/src/a.ts", m) == std::vector<int>{2}));
        // Nested folders: the deepest.
        CHECK((Lsp::membersForFile("/r/app/packages/ui/b.ts", m) == std::vector<int>{3}));
        CHECK((Lsp::membersForFile("/r/app/c.ts", m) == std::vector<int>{1}));
        // A folder's name as the start of another's is not inside it.
        CHECK((Lsp::membersForFile("/r/wt2/a.ts", m) == std::vector<int>{1, 2, 3}));
        // The windows that have the file open come first, whatever its
        // folder (a library file opened from Go to Definition).
        m[0].holds = true;
        CHECK((Lsp::membersForFile("/r/wt/src/a.ts", m) == std::vector<int>{1}));
        m[2].holds = true;
        CHECK((Lsp::membersForFile("/r/wt/src/a.ts", m) == std::vector<int>{1, 3}));
        // No window has anything to do with it: every window.
        std::vector<Lsp::ShareMember> n = {{1, "/r/app", false}, {2, "/r/wt", false}};
        CHECK((Lsp::membersForFile("/usr/lib/node/x.d.ts", n) == std::vector<int>{1, 2}));
        CHECK(Lsp::membersForFile("/x", {}).empty());
    }

    GROUP("lsp:share-front-first");
    {
        Lsp::FrontFirst f;
        // No window in front, or the front window itself: at once.
        CHECK(f.hold(2, -1, 100) == 0);
        CHECK(f.hold(1, 1, 100) == 0);
        // A background window while nobody has used the front one: at once.
        CHECK(f.hold(2, 1, 100) == 0);
        f.sent(2, 100);
        // ...but at most once every kBackgroundGap: edits meanwhile wait and
        // go together.
        CHECK(std::fabs(f.hold(2, 1, 101) - (Lsp::FrontFirst::kBackgroundGap - 1)) < 1e-9);
        CHECK(f.holding(2));
        CHECK(f.hold(2, 1, 100 + Lsp::FrontFirst::kBackgroundGap) == 0);
        f.sent(2, 103);
        CHECK(!f.holding(2));
        // The front window used: background work waits kFrontQuiet after it.
        f.frontUsed(200);
        double w = f.hold(3, 1, 200.5);
        CHECK(std::fabs(w - (Lsp::FrontFirst::kFrontQuiet - 0.5)) < 1e-9);
        CHECK(f.hold(1, 1, 200.5) == 0);   // never the front's own
        // Used again and again (someone typing): held, but never longer
        // than kMaxHold in all.
        double t = 200.5;
        bool went = false;
        for (int i = 0; i < 100 && !went; i++) {
            t += 0.5;
            f.frontUsed(t);
            const double h = f.hold(3, 1, t);
            CHECK(h <= Lsp::FrontFirst::kMaxHold);
            if (h == 0) went = true;
        }
        CHECK(went);
        CHECK(t - 200.5 >= Lsp::FrontFirst::kMaxHold - 1e-9 &&
              t - 200.5 <= Lsp::FrontFirst::kMaxHold + 0.5 + 1e-9);
        f.sent(3, t);
        // Each window keeps its own gap.
        CHECK(f.hold(4, 1, t + 10) == 0);
        // A request waits only for the front window's quiet, never the gap.
        f.sent(5, 300);
        CHECK(f.hold(5, 1, 301) > 0);
        CHECK(f.hold(5, 1, 301, true) == 0);
        f.frontUsed(301);
        CHECK(std::fabs(f.hold(5, 1, 301.5, true) - (Lsp::FrontFirst::kFrontQuiet - 0.5)) < 1e-9);
        // A window gone is forgotten.
        f.forget(3);
        CHECK(!f.holding(3));
        // The front changing: the old front is a background window now.
        Lsp::FrontFirst g;
        g.frontUsed(10);
        CHECK(g.hold(1, 2, 10.1) > 0);
        CHECK(g.hold(2, 2, 10.1) == 0);
    }

    GROUP("lsp:share-workspace-folders");
    {
        // A server that takes folder changes: a folder added while it
        // starts goes after `initialized`, before the queued didOpen of a
        // file in it; one added once ready goes at once; removed likewise.
        FakeServer srv;
        Lsp::Client client([&](const std::string &b) { srv.take(b); });
        client.initialize("/r/app", 1);
        client.addWorkspaceFolder("/r/wt");
        client.addWorkspaceFolder("/r/wt");   // once
        client.didOpen("file:///r/wt/a.ts", "typescript", "let a = 1;");
        CHECK((client.workspaceFolders() == std::vector<std::string>{"/r/app", "/r/wt"}));
        client.receive(reply(1, "{\"capabilities\":{\"workspace\":{\"workspaceFolders\":"
                                "{\"supported\":true,\"changeNotifications\":true}}}}"));
        CHECK(client.takesWorkspaceFolders());
        CHECK((srv.methods() == std::vector<std::string>{
            "initialize", "initialized", "workspace/didChangeWorkspaceFolders",
            "textDocument/didOpen"}));
        CHECK(srv.sent[2]["params"]["event"]["added"][0]["uri"].asString() == "file:///r/wt");
        CHECK(srv.sent[2]["params"]["event"]["added"][0]["name"].asString() == "wt");
        client.addWorkspaceFolder("/r/wt3");
        CHECK(srv.sent.back()["method"].asString() == "workspace/didChangeWorkspaceFolders" &&
              srv.sent.back()["params"]["event"]["added"][0]["uri"].asString() == "file:///r/wt3");
        client.removeWorkspaceFolder("/r/wt");
        CHECK(srv.sent.back()["params"]["event"]["removed"][0]["uri"].asString() == "file:///r/wt");
        CHECK((client.workspaceFolders() == std::vector<std::string>{"/r/app", "/r/wt3"}));
        // The root stays: the server was initialized on it.
        const size_t before = srv.sent.size();
        client.removeWorkspaceFolder("/r/app");
        CHECK(srv.sent.size() == before && client.workspaceFolders().size() == 2);
        // workspace/workspaceFolders answers them all.
        client.receive(Lsp::Framer::frame(
            "{\"jsonrpc\":\"2.0\",\"id\":7,\"method\":\"workspace/workspaceFolders\"}"));
        const Json &answer = srv.sent.back();
        CHECK(answer["id"].asInt() == 7 && answer["result"].size() == 2 &&
              answer["result"][1]["uri"].asString() == "file:///r/wt3");

        // One that does not take them (typescript-language-server, at times):
        // nothing about folders is sent; the files go as they are.
        FakeServer s2;
        Lsp::Client c2([&](const std::string &b) { s2.take(b); });
        c2.initialize("/r/app", 1);
        c2.addWorkspaceFolder("/r/wt");
        c2.receive(reply(1, "{\"capabilities\":{}}"));
        c2.addWorkspaceFolder("/r/wt2");
        c2.removeWorkspaceFolder("/r/wt");
        CHECK(!c2.takesWorkspaceFolders());
        CHECK((s2.methods() == std::vector<std::string>{"initialize", "initialized"}));
        // changeNotifications as a registration id counts; false does not.
        FakeServer s3;
        Lsp::Client c3([&](const std::string &b) { s3.take(b); });
        c3.initialize("/r/app", 1);
        c3.receive(reply(1, "{\"capabilities\":{\"workspace\":{\"workspaceFolders\":"
                            "{\"supported\":true,\"changeNotifications\":\"wsf\"}}}}"));
        CHECK(c3.takesWorkspaceFolders());
        FakeServer s4;
        Lsp::Client c4([&](const std::string &b) { s4.take(b); });
        c4.initialize("/r/app", 1);
        c4.receive(reply(1, "{\"capabilities\":{\"workspace\":{\"workspaceFolders\":"
                            "{\"supported\":true,\"changeNotifications\":false}}}}"));
        CHECK(!c4.takesWorkspaceFolders());
    }

    GROUP("lsp:share-idle");
    {
        // An idle window on a shared server only leaves it: the server's
        // work, which may be the other windows', does not hold it.
        Lsp::IdleCheck c;
        c.minutes = 15;
        c.running = true;
        c.idleSeconds = 20 * 60;
        c.progress = true;
        c.pendingRequests = 3;
        CHECK(!Lsp::idleVerdict(c).stop);
        c.othersUsing = 2;
        CHECK(Lsp::idleVerdict(c).stop);
        // Its own edit going in still holds it.
        c.editInFlight = true;
        CHECK(!Lsp::idleVerdict(c).stop);
        c.editInFlight = false;
        // So does still starting.
        c.running = false;
        CHECK(!Lsp::idleVerdict(c).stop);
    }

    GROUP("lsp:share-status");
    {
        Lsp::ServerStatus ts;
        ts.name = "typescript-language-server";
        ts.state = Lsp::ServerState::Running;
        ts.main = true;
        ts.sharedWindows = 3;
        CHECK((Lsp::statusLine("TypeScript", {ts}, 1, 0).text) == std::string("typescript-language-server (shared by 3 windows): 1 error"));
        ts.sharedWindows = 1;   // the window's own (the others left)
        CHECK((Lsp::statusLine("TypeScript", {ts}, 0, 0).text) == std::string("typescript-language-server: no problems"));
    }
}
