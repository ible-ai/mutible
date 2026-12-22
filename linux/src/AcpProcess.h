// AcpProcess.h — an agent's Agent Client Protocol server as a child process
// (the GTK port's form of the Mac's MCAcpProcess, mac/src/AcpProcess.mm).
// Starts the line Acp::launchLine gives (`exec <program> acp ...`) with the
// user's login shell (`$SHELL -l -c`, as the inline agent's run), in a
// folder, with pipes for stdin, stdout and stderr, under the inline agent's
// environment (NO_COLOR, and the PATH the language servers are found on).
// Its stdout is read on the GLib main loop, framed into lines
// (Acp::LineSplitter) and handed out in order; lines written to its stdin
// wait in a buffer while the pipe is full, so a long prompt never blocks the
// main loop. A mutible started in a mutible terminal does not hand that
// terminal's MUTIBLE_TERMINAL_ID, MUTIBLE_PID and MUTIBLE_NONCE on. It
// knows nothing of the protocol: the owner
// (ConversationSession.h) feeds each line to the core and sends back what
// that gives.
//
// The agent gets SIGTERM if mutible dies without stopping it
// (PR_SET_PDEATHSIG, as the language servers); `stop` sends SIGTERM, then
// SIGKILL two seconds later. `onExit` comes once, on the main loop, after
// the last line of stdout was handed out.
#pragma once

#include <gio/gio.h>

#include <functional>
#include <memory>
#include <string>

#include "AcpClient.h"

class AcpProcess : public std::enable_shared_from_this<AcpProcess> {
public:
    // `line` is a whole shell line (Acp::launchLine); `folder` the agent's
    // working folder (the home folder when it is not one). Null, with the
    // reason in *why, when it could not be started.
    static std::shared_ptr<AcpProcess> start(const std::string& line, const std::string& folder,
                                             std::string* why);
    // The temp folder an agent started now is granted (agy writes there
    // without asking): AntigravityGrants::tempGrant of TMPDIR as start()
    // passes it on, symlinks resolved.
    static std::string temporaryFolder();
    ~AcpProcess();
    AcpProcess(const AcpProcess&) = delete;
    AcpProcess& operator=(const AcpProcess&) = delete;

    // Each line it writes to stdout, whole, without its newline, in order.
    std::function<void(const std::string& line)> onLine;
    // Once, after the last line: the exit status (a signal as 128 + its
    // number) and the end of what it wrote on stderr.
    std::function<void(int status, const std::string& stderrTail)> onExit;

    // One line to its stdin (a "\n" is added when it lacks one). Ignored
    // after the input was closed or the agent ended.
    void sendLine(const std::string& line);
    // Closes its stdin once what was sent before has gone: an ACP agent
    // ends then.
    void closeInput();
    // SIGTERM, then SIGKILL two seconds later if it is still running.
    void stop();

    bool running() const { return running_; }
    int pid() const { return pid_; }
    int droppedLines() const { return split_.dropped(); }
    const std::string& stderrTail() const { return errTail_; }

private:
    AcpProcess() = default;
    void readOut();
    void readErr();
    void flush();
    void finishIfDone();
    static gboolean onOut(gint fd, GIOCondition c, gpointer self);
    static gboolean onErr(gint fd, GIOCondition c, gpointer self);
    static gboolean onIn(gint fd, GIOCondition c, gpointer self);
    static void onWaited(GObject* source, GAsyncResult* res, gpointer data);

    GSubprocess* proc_ = nullptr;
    int pid_ = 0;
    int inFd_ = -1, outFd_ = -1, errFd_ = -1;
    guint outId_ = 0, errId_ = 0, inId_ = 0, killId_ = 0;
    std::string pendingOut_;          // written to stdin when it has room
    bool closeAfter_ = false;         // close stdin once pendingOut_ has gone
    bool running_ = false, outDone_ = false, exited_ = false, reported_ = false;
    int status_ = 0;
    Acp::LineSplitter split_;
    std::string errTail_;
    // Cleared as the object goes, so a timer or a wait finishing later does
    // nothing.
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};
