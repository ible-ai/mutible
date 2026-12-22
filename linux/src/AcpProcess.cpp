// AcpProcess.cpp — see AcpProcess.h.
#include "AcpProcess.h"

#include "AntigravityGrants.h"
#include "EnvLock.h"
#include "Lsp.h"   // LspSearchDirs

#include <gio/gunixinputstream.h>
#include <gio/gunixoutputstream.h>
#include <glib-unix.h>

#include <cerrno>
#include <climits>
#include <cstdlib>
#include <csignal>
#include <cstring>

#include <sys/prctl.h>
#include <unistd.h>

namespace {

// The end of stderr kept for messages (not installed, not signed in).
constexpr size_t kErrTail = 16 * 1024;

// In the agent, between fork and exec: it gets SIGTERM if mutible dies
// without stopping it, as the language servers do.
void childSetup(gpointer) { prctl(PR_SET_PDEATHSIG, SIGTERM); }

// A write to an agent that died must fail with EPIPE, not end mutible: a
// handler that does nothing (not SIG_IGN, which programs started later
// would inherit).
void quietSigpipe() {
    static bool done = false;
    if (done) return;
    done = true;
    struct sigaction old {};
    sigaction(SIGPIPE, nullptr, &old);
    if (old.sa_handler != SIG_DFL) return;   // decided already (the language servers)
    struct sigaction sa {};
    sa.sa_handler = [](int) {};
    sigemptyset(&sa.sa_mask);
    sa.sa_flags = SA_RESTART;
    sigaction(SIGPIPE, &sa, nullptr);
}

}  // namespace

std::string AcpProcess::temporaryFolder() {
    // As start() passes the environment on: TMPDIR as it is.
    std::string tmp;
    {
        EnvLock::EnvRead env;
        const char* t = g_getenv("TMPDIR");
        tmp = t ? t : "";
    }
    const std::string grant = AntigravityGrants::tempGrant(tmp);
    char real[PATH_MAX];
    if (realpath(grant.c_str(), real)) return real;
    return grant.empty() ? "/tmp" : grant;
}

std::shared_ptr<AcpProcess> AcpProcess::start(const std::string& line, const std::string& folder,
                                               std::string* why) {
    std::shared_ptr<AcpProcess> p(new AcpProcess());
    std::string cwd = folder;
    if (cwd.empty() || !g_file_test(cwd.c_str(), G_FILE_TEST_IS_DIR)) cwd = g_get_home_dir();
    std::string shell;
    {
        EnvLock::EnvRead env;
        const char* sh = g_getenv("SHELL");
        shell = sh && *sh ? sh : "/bin/sh";
    }
    std::string path;
    for (const std::string& d : LspSearchDirs()) path += (path.empty() ? "" : ":") + d;
    GSubprocessLauncher* l;
    {
        EnvLock::EnvRead env;   // the launcher copies the environment (EnvLock.h)
        l = g_subprocess_launcher_new((GSubprocessFlags)(G_SUBPROCESS_FLAGS_STDIN_PIPE |
                                                         G_SUBPROCESS_FLAGS_STDOUT_PIPE |
                                                         G_SUBPROCESS_FLAGS_STDERR_PIPE));
    }
    g_subprocess_launcher_set_cwd(l, cwd.c_str());
    g_subprocess_launcher_setenv(l, "NO_COLOR", "1", TRUE);
    // A mutible started from a mutible terminal has that terminal's names:
    // the agent is not in a terminal of this one (the Mac's MCAcpProcess).
    for (const char* name : {"MUTIBLE_TERMINAL_ID", "MUTIBLE_PID", "MUTIBLE_NONCE"})
        g_subprocess_launcher_unsetenv(l, name);
    if (!path.empty()) g_subprocess_launcher_setenv(l, "PATH", path.c_str(), TRUE);
    g_subprocess_launcher_set_child_setup(l, childSetup, nullptr, nullptr);
    // A login shell, so the PATH the user's profile sets finds the agent;
    // the line execs, so the process is the agent itself.
    const char* argv[] = {shell.c_str(), "-l", "-c", line.c_str(), nullptr};
    GError* err = nullptr;
    p->proc_ = g_subprocess_launcher_spawnv(l, argv, &err);
    g_object_unref(l);
    if (!p->proc_) {
        if (why) *why = err ? err->message : "unknown";
        g_clear_error(&err);
        return nullptr;
    }
    quietSigpipe();
    const char* id = g_subprocess_get_identifier(p->proc_);
    p->pid_ = id ? atoi(id) : 0;
    p->inFd_ = g_unix_output_stream_get_fd(G_UNIX_OUTPUT_STREAM(g_subprocess_get_stdin_pipe(p->proc_)));
    p->outFd_ = g_unix_input_stream_get_fd(G_UNIX_INPUT_STREAM(g_subprocess_get_stdout_pipe(p->proc_)));
    p->errFd_ = g_unix_input_stream_get_fd(G_UNIX_INPUT_STREAM(g_subprocess_get_stderr_pipe(p->proc_)));
    for (int fd : {p->inFd_, p->outFd_, p->errFd_}) g_unix_set_fd_nonblocking(fd, TRUE, nullptr);
    p->running_ = true;
    p->outId_ = g_unix_fd_add(p->outFd_, (GIOCondition)(G_IO_IN | G_IO_HUP | G_IO_ERR), onOut, p.get());
    p->errId_ = g_unix_fd_add(p->errFd_, (GIOCondition)(G_IO_IN | G_IO_HUP | G_IO_ERR), onErr, p.get());
    g_subprocess_wait_async(p->proc_, nullptr, onWaited,
                            new std::weak_ptr<AcpProcess>(p));
    return p;
}

AcpProcess::~AcpProcess() {
    *alive_ = false;
    for (guint id : {outId_, errId_, inId_, killId_})
        if (id) g_source_remove(id);
    // A process still running when its owner lets go is stopped: nothing
    // would read it any more.
    if (proc_ && running_) g_subprocess_force_exit(proc_);
    if (proc_) g_object_unref(proc_);   // closes the pipes
}

// ------------------------------------------------------------ writing

void AcpProcess::sendLine(const std::string& line) {
    if (!running_ || inFd_ < 0 || closeAfter_) return;
    pendingOut_ += line;
    if (line.empty() || line.back() != '\n') pendingOut_ += '\n';
    flush();
}

void AcpProcess::flush() {
    while (inFd_ >= 0 && !pendingOut_.empty()) {
        const ssize_t n = write(inFd_, pendingOut_.data(), pendingOut_.size());
        if (n > 0) {
            pendingOut_.erase(0, (size_t)n);
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) {
            // Full: the rest when it has room.
            if (!inId_) inId_ = g_unix_fd_add(inFd_, G_IO_OUT, onIn, this);
            return;
        }
        // The agent closed its input or went: nothing more goes.
        pendingOut_.clear();
        break;
    }
    if (pendingOut_.empty() && inId_) {
        g_source_remove(inId_);
        inId_ = 0;
    }
    if (pendingOut_.empty() && closeAfter_ && inFd_ >= 0) {
        g_output_stream_close(g_subprocess_get_stdin_pipe(proc_), nullptr, nullptr);
        inFd_ = -1;
    }
}

gboolean AcpProcess::onIn(gint, GIOCondition, gpointer self) {
    AcpProcess* p = static_cast<AcpProcess*>(self);
    p->inId_ = 0;
    p->flush();
    return G_SOURCE_REMOVE;   // flush adds it again when the pipe is full again
}

void AcpProcess::closeInput() {
    if (inFd_ < 0) return;
    closeAfter_ = true;
    flush();
}

void AcpProcess::stop() {
    if (!running_ || !proc_) return;
    g_subprocess_send_signal(proc_, SIGTERM);
    if (killId_) return;
    std::weak_ptr<AcpProcess>* weak = new std::weak_ptr<AcpProcess>(shared_from_this());
    killId_ = g_timeout_add_full(
        G_PRIORITY_DEFAULT, 2000,
        +[](gpointer data) -> gboolean {
            if (auto p = static_cast<std::weak_ptr<AcpProcess>*>(data)->lock()) {
                p->killId_ = 0;
                if (p->running_) g_subprocess_force_exit(p->proc_);
            }
            return G_SOURCE_REMOVE;
        },
        weak, +[](gpointer data) { delete static_cast<std::weak_ptr<AcpProcess>*>(data); });
}

// ------------------------------------------------------------ reading

gboolean AcpProcess::onOut(gint, GIOCondition, gpointer self) {
    AcpProcess* p = static_cast<AcpProcess*>(self);
    // The owner may let go of the process from a line's handler.
    std::shared_ptr<AcpProcess> keep = p->shared_from_this();
    p->readOut();
    if (!p->outDone_) return G_SOURCE_CONTINUE;
    p->outId_ = 0;
    p->finishIfDone();
    return G_SOURCE_REMOVE;
}

void AcpProcess::readOut() {
    char buf[65536];
    std::shared_ptr<bool> alive = alive_;
    while (!outDone_) {
        const ssize_t n = read(outFd_, buf, sizeof buf);
        if (n > 0) {
            for (const std::string& line : split_.feed(buf, (size_t)n)) {
                if (onLine) onLine(line);
                if (!*alive) return;
            }
            continue;
        }
        if (n < 0 && errno == EINTR) continue;
        if (n < 0 && errno == EAGAIN) return;
        // End of its output: a last line without a newline.
        outDone_ = true;
        const std::string last = split_.finish();
        if (!last.empty() && onLine) onLine(last);
    }
}

gboolean AcpProcess::onErr(gint, GIOCondition, gpointer self) {
    AcpProcess* p = static_cast<AcpProcess*>(self);
    p->readErr();
    if (p->errFd_ >= 0) return G_SOURCE_CONTINUE;
    p->errId_ = 0;
    return G_SOURCE_REMOVE;
}

void AcpProcess::readErr() {
    char buf[16384];
    while (errFd_ >= 0) {
        const ssize_t n = read(errFd_, buf, sizeof buf);
        if (n > 0) {
            errTail_.append(buf, (size_t)n);
            if (errTail_.size() > kErrTail) errTail_.erase(0, errTail_.size() - kErrTail);
            continue;
        }
        if (n < 0 && (errno == EINTR)) continue;
        if (n < 0 && errno == EAGAIN) return;
        errFd_ = -1;   // its end; the stream closes the descriptor
    }
}

void AcpProcess::onWaited(GObject* source, GAsyncResult* res, gpointer data) {
    std::unique_ptr<std::weak_ptr<AcpProcess>> weak(static_cast<std::weak_ptr<AcpProcess>*>(data));
    g_subprocess_wait_finish(G_SUBPROCESS(source), res, nullptr);
    std::shared_ptr<AcpProcess> p = weak->lock();
    if (!p) return;
    GSubprocess* s = G_SUBPROCESS(source);
    if (g_subprocess_get_if_exited(s)) p->status_ = g_subprocess_get_exit_status(s);
    else if (g_subprocess_get_if_signaled(s)) p->status_ = 128 + g_subprocess_get_term_sig(s);
    else p->status_ = 1;
    p->exited_ = true;
    p->running_ = false;
    if (p->killId_) {
        g_source_remove(p->killId_);
        p->killId_ = 0;
    }
    // What it wrote before it went, read now; a program it left behind
    // holding the pipe open does not keep the end from coming.
    std::shared_ptr<bool> alive = p->alive_;
    p->readOut();
    if (!*alive) return;
    p->readErr();
    p->outDone_ = true;
    if (p->outId_) {
        g_source_remove(p->outId_);
        p->outId_ = 0;
    }
    p->finishIfDone();
}

void AcpProcess::finishIfDone() {
    if (!outDone_ || !exited_ || reported_) return;
    reported_ = true;
    inFd_ = -1;
    pendingOut_.clear();
    if (inId_) {
        g_source_remove(inId_);
        inId_ = 0;
    }
    std::shared_ptr<AcpProcess> keep = shared_from_this();
    if (onExit) {
        auto exit = onExit;
        exit(status_, errTail_);
    }
}
