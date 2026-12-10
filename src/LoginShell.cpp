// LoginShell.cpp — see LoginShell.h.
#include "LoginShell.h"

#include <algorithm>
#include <cerrno>
#include <chrono>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#include <poll.h>
#include <set>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

namespace LoginShell {

const char* const kMarker = "_MUTIBLE_LOGIN_PATH_";
const char* const kResolvingVariable = "MUTIBLE_RESOLVING_ENVIRONMENT";

std::vector<std::string> command(const std::string& shell, const std::string& fallback) {
    const std::string sh = !shell.empty() && shell[0] == '/' ? shell : fallback;
    const std::size_t slash = sh.rfind('/');
    const std::string name = slash == std::string::npos ? sh : sh.substr(slash + 1);
    // echo and a full path to printenv work alike in sh, bash, zsh, fish,
    // csh and nu, where `printf '%s' "$PATH"` would not (fish keeps PATH
    // as a list).
    const std::string script =
        std::string("echo ") + kMarker + "; /usr/bin/printenv PATH; echo " + kMarker;
    if (name == "csh" || name == "tcsh") return {sh, "-i", "-c", script};
    return {sh, "-l", "-i", "-c", script};
}

std::optional<std::string> parsePath(const std::string& output) {
    const std::string marker = kMarker;
    const std::size_t a = output.find(marker);
    if (a == std::string::npos) return std::nullopt;
    const std::size_t from = a + marker.size();
    const std::size_t b = output.find(marker, from);
    if (b == std::string::npos) return std::nullopt;
    std::string path = output.substr(from, b - from);
    const char* space = " \t\r\n";
    const std::size_t first = path.find_first_not_of(space);
    if (first == std::string::npos) return std::nullopt;
    path = path.substr(first, path.find_last_not_of(space) - first + 1);
    // One line: a profile that printed between the markers (it cannot, as
    // they come from one command line) or a PATH with a newline in it.
    if (path.find('\n') != std::string::npos) return std::nullopt;
    return path;
}

std::vector<std::string> folders(const std::string& path) {
    std::vector<std::string> out;
    std::set<std::string> seen;
    std::size_t start = 0;
    while (start <= path.size()) {
        const std::size_t colon = path.find(':', start);
        std::string d = path.substr(start, colon == std::string::npos ? std::string::npos : colon - start);
        while (d.size() > 1 && d.back() == '/') d.pop_back();
        if (!d.empty() && d[0] == '/' && seen.insert(d).second) out.push_back(d);
        if (colon == std::string::npos) break;
        start = colon + 1;
    }
    return out;
}

std::vector<std::string> foldersNotIn(const std::vector<std::string>& login,
                                      const std::vector<std::string>& known) {
    std::set<std::string> have(known.begin(), known.end());
    std::vector<std::string> out;
    for (const std::string& d : login)
        if (have.insert(d).second) out.push_back(d);
    return out;
}

Answer ask(const std::vector<std::string>& argv, char* const* envp, int timeoutMs) {
    Answer answer;
    if (argv.empty()) {
        answer.error = "no shell";
        return answer;
    }
    int fds[2];
    if (pipe(fds) != 0) {
        answer.error = std::string("pipe: ") + std::strerror(errno);
        return answer;
    }
    fcntl(fds[0], F_SETFD, FD_CLOEXEC);
    fcntl(fds[1], F_SETFD, FD_CLOEXEC);
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, fds[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    // A session of its own: an interactive shell with no terminal does not
    // take over the one mutible was started from (make run), and killing
    // its process group kills what its profile started.
    short flags = 0;
#ifdef POSIX_SPAWN_SETSID
    flags |= POSIX_SPAWN_SETSID;
#else
    posix_spawnattr_setpgroup(&attr, 0);
    flags |= POSIX_SPAWN_SETPGROUP;
#endif
#ifdef POSIX_SPAWN_CLOEXEC_DEFAULT
    flags |= POSIX_SPAWN_CLOEXEC_DEFAULT;
#endif
    // Signals as a shell expects them, whatever the app ignores or blocks.
    sigset_t none, dflt;
    sigemptyset(&none);
    sigemptyset(&dflt);
    for (int s : {SIGPIPE, SIGINT, SIGQUIT, SIGTERM, SIGHUP, SIGCHLD, SIGTSTP, SIGTTIN, SIGTTOU})
        sigaddset(&dflt, s);
    posix_spawnattr_setsigmask(&attr, &none);
    posix_spawnattr_setsigdefault(&attr, &dflt);
    flags |= POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF;
    posix_spawnattr_setflags(&attr, flags);
    std::vector<char*> args;
    for (const std::string& a : argv) args.push_back(const_cast<char*>(a.c_str()));
    args.push_back(nullptr);
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, args[0], &fa, &attr, args.data(), envp);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);
    close(fds[1]);
    if (rc != 0) {
        close(fds[0]);
        answer.error = argv[0] + ": " + std::strerror(rc);
        return answer;
    }

    using Clock = std::chrono::steady_clock;
    const Clock::time_point deadline = Clock::now() + std::chrono::milliseconds(timeoutMs);
    auto left = [&]() {
        return (int)std::chrono::duration_cast<std::chrono::milliseconds>(deadline - Clock::now()).count();
    };
    std::string out;
    // Read until the closing marker, or until the shell and everything that
    // holds the pipe are gone. A program the profile leaves running may hold
    // it open after the shell ends, so the marker, not the end, decides.
    for (;;) {
        const int ms = left();
        if (ms <= 0) {
            answer.timedOut = true;
            break;
        }
        struct pollfd p = {fds[0], POLLIN, 0};
        const int r = poll(&p, 1, ms);
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) continue;   // the deadline is checked above
        char buf[4096];
        const ssize_t n = read(fds[0], buf, sizeof buf);
        if (n < 0 && errno == EINTR) continue;
        if (n <= 0) break;
        if (out.size() < (1u << 20)) out.append(buf, (std::size_t)n);
        answer.path = parsePath(out);
        if (answer.path) break;
    }
    close(fds[0]);
    answer.path = parsePath(out);
    // The shell ends right after the marker (a second at most is allowed
    // for a .zlogout); one that does not, or that never printed it, is
    // killed with its process group.
    const Clock::time_point exitBy =
        std::min(deadline, Clock::now() + std::chrono::milliseconds(1000));
    int status = 0;
    bool gone = false;
    for (;;) {
        const pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid || (w < 0 && errno != EINTR)) {
            gone = true;
            break;
        }
        if (answer.timedOut || Clock::now() >= exitBy) break;
        usleep(10000);
    }
    if (!gone) {
        if (!answer.path) answer.timedOut = true;
        kill(-pid, SIGKILL);
        kill(pid, SIGKILL);
        while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {
        }
    }
    return answer;
}

}  // namespace LoginShell
