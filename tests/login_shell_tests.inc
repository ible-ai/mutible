// login_shell_tests.inc — the `login-shell:*` groups of run_tests.cpp: the
// login shell's PATH (src/LoginShell.h), which the Mac searches after its
// fixed list, so a server only a shell profile puts on PATH (keg-only
// rustup's rust-analyzer) is found when mutible starts from the Dock.
// Included there.
#include "LoginShell.h"
#include "ProcessEnv.h"
#include <chrono>
#include <sys/stat.h>
#include <unistd.h>

namespace {

// A stand-in for the user's shell in a scratch folder: `body` runs with sh,
// then the -c script it was given (its last argument).
std::string fakeShell(const std::string &dir, const std::string &name, const std::string &body) {
    const std::string path = dir + "/" + name;
    std::ofstream f(path);
    f << "#!/bin/sh\n" << body << "\n";
    f.close();
    chmod(path.c_str(), 0755);
    return path;
}

long long msSince(std::chrono::steady_clock::time_point t0) {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0)
        .count();
}

}  // namespace

static void testLoginShell() {
    GROUP("login-shell:command");
    {
        std::vector<std::string> zsh = LoginShell::command("/bin/zsh");
        CHECK(zsh.size() == 5);
        CHECK(zsh[0] == "/bin/zsh" && zsh[1] == "-l" && zsh[2] == "-i" && zsh[3] == "-c");
        // The script prints PATH between the markers.
        CHECK(zsh[4].find(LoginShell::kMarker) != std::string::npos);
        CHECK(zsh[4].find("/usr/bin/printenv PATH") != std::string::npos);
        CHECK(LoginShell::command("/opt/homebrew/bin/fish")[1] == "-l");
        // tcsh takes -l only on its own.
        std::vector<std::string> tcsh = LoginShell::command("/bin/tcsh");
        CHECK(tcsh.size() == 4 && tcsh[1] == "-i" && tcsh[2] == "-c");
        CHECK(LoginShell::command("/bin/csh")[1] == "-i");
        // No $SHELL, or not a full path: the fallback.
        CHECK(LoginShell::command("")[0] == "/bin/zsh");
        CHECK(LoginShell::command("bash", "/bin/bash")[0] == "/bin/bash");
    }

    GROUP("login-shell:parse");
    {
        const std::string m = LoginShell::kMarker;
        // A profile that greets, and a .zlogout that says goodbye.
        CHECK(LoginShell::parsePath("Welcome!\n" + m + "\n/opt/homebrew/opt/rustup/bin:/usr/bin\n" + m +
                                    "\nbye\n") ==
              std::optional<std::string>("/opt/homebrew/opt/rustup/bin:/usr/bin"));
        CHECK(LoginShell::parsePath(m + "\r\n/a:/b\r\n" + m) == std::optional<std::string>("/a:/b"));
        CHECK(!LoginShell::parsePath(""));
        CHECK(!LoginShell::parsePath("noise only\n"));
        CHECK(!LoginShell::parsePath(m + "\n/a:/b\n"));        // cut off before the second
        CHECK(!LoginShell::parsePath(m + "\n\n" + m + "\n"));  // an empty PATH
        CHECK(!LoginShell::parsePath(m + "\n/a\n/b\n" + m));   // two lines
    }

    GROUP("login-shell:folders");
    {
        using V = std::vector<std::string>;
        CHECK(LoginShell::folders("/opt/homebrew/opt/rustup/bin:/usr/bin::.:bin:/usr/bin/:/bin") ==
              V({"/opt/homebrew/opt/rustup/bin", "/usr/bin", "/bin"}));
        CHECK(LoginShell::folders("") == V());
        CHECK(LoginShell::folders("/") == V({"/"}));
        CHECK(LoginShell::foldersNotIn({"/a", "/b", "/c", "/b"}, {"/b", "/x"}) == V({"/a", "/c"}));
        CHECK(LoginShell::foldersNotIn({}, {"/b"}) == V());
    }

    GROUP("login-shell:ask");
    {
        char tmpl[] = "/tmp/mc-login-shell-XXXXXX";
        const char *made = mkdtemp(tmpl);
        CHECK(made != nullptr);
        if (!made) return;
        const std::string dir = made;
        ProcessEnv::Snapshot base;
        base.entries = {"PATH=/mc-login/bin:/usr/bin:/bin", "HOME=" + dir};
        ProcessEnv::Block env(base, {{LoginShell::kResolvingVariable, std::string("1")}});

        // A profile that talks before and after, and sees the variable.
        const std::string chatty = fakeShell(
            dir, "chatty",
            "echo \"hello from the profile ($" + std::string(LoginShell::kResolvingVariable) +
                ")\"\n"
                "for a; do last=$a; done\n"
                "/bin/sh -c \"$last\"\n"
                "echo goodbye");
        LoginShell::Answer a = LoginShell::ask(LoginShell::command(chatty), env.envp(), 5000);
        CHECK(a.path == std::optional<std::string>("/mc-login/bin:/usr/bin:/bin"));
        CHECK(!a.timedOut && a.error.empty());

        // The shell it was given is run with -l -i -c.
        const std::string argsFile = dir + "/args";
        const std::string recorder = fakeShell(
            dir, "recorder", "printf '%s\\n' \"$1\" \"$2\" \"$3\" > '" + argsFile +
                                 "'\nfor a; do last=$a; done\n/bin/sh -c \"$last\"");
        a = LoginShell::ask(LoginShell::command(recorder), env.envp(), 5000);
        CHECK(a.path.has_value());
        {
            std::ifstream f(argsFile);
            std::stringstream ss;
            ss << f.rdbuf();
            CHECK(ss.str() == "-l\n-i\n-c\n");
        }

        // A profile that hangs: the timeout ends it, and nothing is found.
        const std::string hangs = fakeShell(dir, "hangs", "sleep 30");
        auto t0 = std::chrono::steady_clock::now();
        a = LoginShell::ask(LoginShell::command(hangs), env.envp(), 300);
        CHECK(a.timedOut && !a.path);
        CHECK(msSince(t0) < 3000);

        // A profile that leaves a program running with the shell's output
        // open: the marker decides, not the pipe's end.
        const std::string leaves = fakeShell(dir, "leaves",
                                             "sleep 5 &\n"
                                             "for a; do last=$a; done\n"
                                             "/bin/sh -c \"$last\"");
        t0 = std::chrono::steady_clock::now();
        a = LoginShell::ask(LoginShell::command(leaves), env.envp(), 5000);
        CHECK(a.path == std::optional<std::string>("/mc-login/bin:/usr/bin:/bin"));
        CHECK(msSince(t0) < 3000);

        // Prints nothing useful and ends: no PATH, no timeout.
        const std::string quiet = fakeShell(dir, "quiet", "echo nothing here");
        a = LoginShell::ask(LoginShell::command(quiet), env.envp(), 5000);
        CHECK(!a.path && !a.timedOut);

        // No such shell.
        a = LoginShell::ask({dir + "/missing", "-l", "-i", "-c", "true"}, env.envp(), 1000);
        CHECK(!a.path && !a.error.empty());

        for (const char *n : {"chatty", "recorder", "hangs", "leaves", "quiet", "args"})
            unlink((dir + "/" + n).c_str());
        rmdir(dir.c_str());
    }
}
