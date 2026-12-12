// LoginShell.h — pure C++ (POSIX; `ask` starts a process). The PATH the
// user's own shell has, learned by asking it once.
//
// Why (2026-12-10, the round 13 comparison): an app started from the Dock
// or Finder gets launchd's short PATH (/usr/bin:/bin:/usr/sbin:/sbin), and
// the folders a shell profile adds (Homebrew's keg-only rustup, a toolchain
// manager of the user's own) are on no fixed list. rust-analyzer installed
// with `brew install rustup` was "not installed" for mutible, even after
// the folder went into ~/.zshrc and mutible was started again; VS Code
// found it, because it asks the login shell for its environment at
// startup. This does the same for PATH: the shell is run as a login,
// interactive shell (`$SHELL -l -i -c`, so .zprofile, .zshrc,
// .bash_profile and the like all run), prints PATH between two markers,
// and whatever else the profile prints is ignored. It runs in a session of
// its own (no terminal to take over), with stdin from /dev/null, stderr
// thrown away, and a timeout, after which its process group is killed.
//
// The apps search these folders after their own fixed list, so what was
// found before is found still, and run servers with them on PATH
// (rust-analyzer runs cargo).
#pragma once
#include <optional>
#include <string>
#include <vector>

namespace LoginShell {

// Printed before and after PATH.
extern const char* const kMarker;
// Set to 1 in the asked shell's environment, so a profile can skip slow
// work (as VSCODE_RESOLVING_ENVIRONMENT does for VS Code).
extern const char* const kResolvingVariable;

// The program and arguments that make `shell` (the user's $SHELL) print its
// PATH as a login, interactive shell. A shell that is empty or not an
// absolute path is replaced by `fallback`. csh and tcsh take -l only on its
// own, so they get -i -c.
std::vector<std::string> command(const std::string& shell, const std::string& fallback = "/bin/zsh");

// The PATH printed between the first two markers of `output`, without the
// line ends around it; nullopt when the markers are not both there or the
// PATH is empty.
std::optional<std::string> parsePath(const std::string& output);

// `path`'s folders in order, each once, absolute ones only (an empty entry
// or "." would mean the current folder), without a trailing slash.
std::vector<std::string> folders(const std::string& path);

// The folders of `login` that are not in `known`, in login's order.
std::vector<std::string> foldersNotIn(const std::vector<std::string>& login,
                                      const std::vector<std::string>& known);

struct Answer {
    std::optional<std::string> path;   // what parsePath found
    bool timedOut = false;             // killed after the timeout
    std::string error;                 // could not start it
};

// Runs `argv` (from command) with the environment `envp` and reads its
// output for at most `timeoutMs`. Blocks: never on a thread that draws.
// The caller adds kResolvingVariable to envp.
Answer ask(const std::vector<std::string>& argv, char* const* envp, int timeoutMs);

}  // namespace LoginShell
