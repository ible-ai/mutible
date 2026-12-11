// lsp_idle_tests.inc — the `lsp:idle-*` groups of run_tests.cpp: a
// window's language servers stopping while the window goes unused
// (Lsp::idleVerdict), lsp.idle-minutes and lsp.<server>.idle-minutes
// (Settings::lspIdleMinutes), the paused server's diagnostics kept under
// Lsp::keptDiagnosticsId (DiagnosticStore::renameServer) until the next
// run replaces them or settles (Lsp::dropKeptDiagnostics), and the status
// line of a paused server. Included there, after lsp_clangd_tests.inc.

static void testLspIdle() {
    GROUP("lsp:idle-verdict");
    {
        Lsp::IdleCheck c;
        c.minutes = 15;
        c.running = true;
        // Used a minute ago: looked at again when the fifteen are up.
        c.idleSeconds = 60;
        Lsp::IdleVerdict v = Lsp::idleVerdict(c);
        CHECK(!v.stop && std::fabs(v.checkAfter - 14 * 60) < 1e-9);
        // Fifteen minutes and nothing going on: it stops, and that is all.
        c.idleSeconds = 15 * 60;
        v = Lsp::idleVerdict(c);
        CHECK(v.stop && v.checkAfter < 0);
        c.idleSeconds = 3 * 3600;
        CHECK(Lsp::idleVerdict(c).stop);
        // A clock that went back counts as just used.
        c.idleSeconds = -5;
        v = Lsp::idleVerdict(c);
        CHECK(!v.stop && std::fabs(v.checkAfter - 15 * 60) < 1e-9);

        // Never while it is busy: indexing, a request out, an edit going in,
        // or still starting. Looked at again in kIdleBusyRecheck.
        auto busy = [&](std::function<void(Lsp::IdleCheck &)> make) {
            Lsp::IdleCheck b;
            b.minutes = 15;
            b.running = true;
            b.idleSeconds = 20 * 60;
            make(b);
            Lsp::IdleVerdict w = Lsp::idleVerdict(b);
            return !w.stop && w.checkAfter == Lsp::kIdleBusyRecheck;
        };
        CHECK(busy([](Lsp::IdleCheck &b) { b.progress = true; }));
        CHECK(busy([](Lsp::IdleCheck &b) { b.pendingRequests = 1; }));
        CHECK(busy([](Lsp::IdleCheck &b) { b.editInFlight = true; }));
        CHECK(busy([](Lsp::IdleCheck &b) { b.running = false; }));
        // Fewer minutes than the recheck (a check's fraction of a minute):
        // looked at again within them.
        Lsp::IdleCheck f;
        f.minutes = 0.02;
        f.running = true;
        f.progress = true;
        f.idleSeconds = 5;
        v = Lsp::idleVerdict(f);
        CHECK(!v.stop && std::fabs(v.checkAfter - 1.2) < 1e-9);
        f.progress = false;
        CHECK(Lsp::idleVerdict(f).stop);

        // 0 is never: no stop and nothing to look at again.
        Lsp::IdleCheck n;
        n.running = true;
        n.idleSeconds = 1e9;
        n.minutes = 0;
        v = Lsp::idleVerdict(n);
        CHECK(!v.stop && v.checkAfter < 0);
        n.minutes = -1;
        CHECK(!Lsp::idleVerdict(n).stop);
        n.minutes = std::nan("");
        CHECK(!Lsp::idleVerdict(n).stop);
    }

    GROUP("lsp:idle-settings");
    {
        Settings d = parseSettings("");
        CHECK(d.lspIdleMinutes("python") == 15 && d.lspIdleMinutes("typescript") == 15);
        CHECK(d.lspIdleMinutes("python.also") == 15 && d.lspIdleMinutes("yaml") == 15);
        // Indexing again costs minutes: never, unless their own line says.
        CHECK(d.lspIdleMinutes("rust") == 0 && d.lspIdleMinutes("cpp") == 0);
        std::vector<SettingsError> e;
        Settings s = parseSettings("lsp.idle-minutes = 30\n"
                                   "lsp.rust.idle-minutes = 120  # a big crate\n"
                                   "lsp.python.idle-minutes = 0.5\n"
                                   "lsp.typescript.idle-minutes = 0\n",
                                   &e);
        CHECK(e.empty());
        for (const SettingsError &x : e) std::printf("    line %d: %s\n", x.line, x.message.c_str());
        CHECK(s.lspIdleMinutes("go") == 30 && s.lspIdleMinutes("cpp") == 0);
        CHECK(s.lspIdleMinutes("rust") == 120);
        CHECK(s.lspIdleMinutes("python") == 0.5 && s.lspIdleMinutes("python.also") == 0.5);
        CHECK(s.lspIdleMinutes("typescript") == 0);
        // Not a command: lsp.rust stays unset, and no "not a built-in
        // server" for a name of the user's own.
        CHECK(s.lspCommand("rust").empty() && s.lspCommand("rust.idle-minutes").empty());
        CHECK(s.lspCustomServers().empty());
        std::vector<SettingsError> e2;
        Settings y = parseSettings("lsp.yaml.idle-minutes = 5\n", &e2);
        CHECK(e2.empty() && y.lspIdleMinutes("yaml") == 5);
        // Bad values say so on their line.
        std::vector<SettingsError> e3;
        parseSettings("lsp.idle-minutes = soon\n"
                      "lsp.idle-minutes = -1\n"
                      "lsp.go.idle-minutes = 20000\n"
                      "lsp.Go!.idle-minutes = 3\n",
                      &e3);
        CHECK(e3.size() == 4);
        CHECK(e3.size() == 4 && e3[0].line == 1 && e3[3].line == 4);
        CHECK(!e3.empty() && e3[0].message.find("minutes") != std::string::npos);
    }

    GROUP("lsp:idle-kept");
    {
        // A paused server's sets are kept under its key's "#idle" id: the
        // file's marks and Problems still show them.
        CHECK(Lsp::keptDiagnosticsId("python") == "python#idle");
        CHECK(Lsp::keptDiagnosticsId("python.also") == "python.also#idle");
        auto diag = [](const std::string &message) {
            Lsp::Diagnostic d;
            d.message = message;
            return d;
        };
        Lsp::DiagnosticStore st;
        st.publish("file:///a.py", "python#1", {diag("one"), diag("two")}, nullptr, "pyright");
        st.publish("file:///b.py", "python#1", {diag("three")}, nullptr, "pyright");
        st.publish("file:///a.py", "python.also#2", {diag("ruff's")}, nullptr, "ruff");
        const uint64_t g = st.generation("file:///a.py");
        CHECK(st.renameServer("python#1", "python#idle"));
        CHECK(st.generation("file:///a.py") > g);
        CHECK(!st.find("file:///a.py", "python#1") && !st.find("file:///b.py", "python#1"));
        const Lsp::DiagnosticStore::Set *kept = st.find("file:///a.py", "python#idle");
        CHECK(kept && kept->list.size() == 2 && kept->list[0].source == "pyright");
        CHECK(st.find("file:///b.py", "python#idle"));
        CHECK(st.find("file:///a.py", "python.also#2"));   // another server's stays its own
        CHECK(st.merged("file:///a.py").size() == 3);
        CHECK(!st.renameServer("python#1", "python#idle"));   // nothing of it left
        CHECK(!st.renameServer("python#idle", "python#idle"));
        // Paused again before its next run replaced them: the newer set wins,
        // never two of one server's.
        st.publish("file:///a.py", "python#3", {diag("newer")}, nullptr, "pyright");
        CHECK(st.renameServer("python#3", "python#idle"));
        CHECK(st.forUri("file:///a.py").size() == 2);
        kept = st.find("file:///a.py", "python#idle");
        CHECK(kept && kept->list.size() == 1 && kept->list[0].message == "newer");
        // The next run's publish takes their place (the app erases the kept
        // set for that file first), and the rest go once it has settled.
        CHECK(st.erase("file:///a.py", "python#idle"));
        st.publish("file:///a.py", "python#4", {diag("fresh")}, nullptr, "pyright");
        CHECK(st.merged("file:///a.py").size() == 2);
        CHECK(!Lsp::dropKeptDiagnostics(0, false));
        CHECK(!Lsp::dropKeptDiagnostics(Lsp::kKeptGrace - 1, false));
        CHECK(!Lsp::dropKeptDiagnostics(Lsp::kKeptGrace + 60, true));   // still indexing
        CHECK(Lsp::dropKeptDiagnostics(Lsp::kKeptGrace, false));
        CHECK(st.eraseServer("python#idle") && !st.has("file:///b.py"));
    }

    GROUP("lsp:idle-status");
    {
        Lsp::ServerStatus based;
        based.name = "basedpyright";
        based.main = true;
        based.state = Lsp::ServerState::Paused;
        // Paused, not "not installed" or "crashed", and gray.
        Lsp::StatusLine line = Lsp::statusLine("Python", {based}, 0, 0);
        CHECK(line.text == "basedpyright paused while the window is idle");
        CHECK(line.dot == Lsp::StatusDot::Gray);
        // The problems still shown are as last checked.
        line = Lsp::statusLine("Python", {based}, 2, 1);
        CHECK(line.text ==
              "basedpyright paused while the window is idle: 2 errors, 1 warning when last checked");
        Lsp::ServerStatus ruff;
        ruff.name = "ruff";
        ruff.state = Lsp::ServerState::Paused;
        CHECK(Lsp::statusLine("Python", {based, ruff}, 1, 0).text ==
              "basedpyright + ruff paused while the window is idle: 1 error when last checked");
        // A running one keeps the counts; the paused one only says so.
        ruff.state = Lsp::ServerState::Running;
        line = Lsp::statusLine("Python", {based, ruff}, 1, 0);
        CHECK(line.text == "basedpyright paused while the window is idle \xC2\xB7 ruff: 1 error");
        CHECK(line.dot == Lsp::StatusDot::Green);
    }
}
