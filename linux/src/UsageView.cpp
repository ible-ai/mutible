// UsageView.cpp — see UsageView.h.
#include "UsageView.h"

#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/wait.h>
#include <unistd.h>

#include <ctime>
#include <thread>
#include <utility>

#include "AgentHarness.h"
#include "AgentModel.h"
#include "AntigravityUsage.h"
#include "EnvLock.h"
#include "Lsp.h"   // LspSearchDirs
#include "AgentTranscript.h"
#include "ClaudeStatusLine.h"
#include "ClaudeUsage.h"
#include "StatusLineOffer.h"

// ------------------------------------------------------------------ model
struct UsageModel::Impl {
    GThreadPool* pool = nullptr;   // one thread at most, so looks run in order
    // Only on the pool's thread.
    ClaudeUsage::Scanner scanner;
    ClaudeUsage::Tally tally;
    std::string projects;
    // Only on the main loop: the look out now's callbacks.
    std::vector<std::function<void()>> running;

    struct Job {
        UsageModel* model;
        std::string projects, log;
    };
    struct Done {
        UsageModel* model;
        std::vector<std::string> lines;
    };

    static void work(gpointer data, gpointer user) {
        Job* job = static_cast<Job*>(data);
        Impl* self = static_cast<Impl*>(user);
        if (job->projects != self->projects) {
            self->scanner = ClaudeUsage::Scanner();
            self->tally.clear();
            self->projects = job->projects;
        }
        const double now = (double)time(nullptr);
        self->scanner.scan(AgentTranscript::posixFs(), job->projects, now - ClaudeUsage::kHorizon, self->tally);
        const std::vector<ClaudeUsage::Sample> samples =
            ClaudeUsage::parseLog(ClaudeStatusLine::readLog(job->log));
        const std::vector<ClaudeUsage::Entry> entries = self->tally.sorted();
        const ClaudeUsage::Forecast f = ClaudeUsage::forecast(samples, entries, now);
        auto* done = new Done{job->model, ClaudeUsage::describe(f, now)};
        delete job;
        g_idle_add(
            +[](gpointer p) -> gboolean {
                Done* d = static_cast<Done*>(p);
                d->model->finished(std::move(d->lines));
                delete d;
                return G_SOURCE_REMOVE;
            },
            done);
    }
};

UsageModel& UsageModel::shared() {
    // Never freed: the pool's thread may be reading when the app quits.
    static UsageModel* model = new UsageModel();
    return *model;
}

UsageModel::UsageModel() : impl_(new Impl) {
    impl_->pool = g_thread_pool_new(&Impl::work, impl_, 1, FALSE, nullptr);
}

void UsageModel::refresh() {
    if (last_ && g_get_monotonic_time() - last_ < 5 * G_USEC_PER_SEC && !busy_) return;
    look(nullptr);
}

void UsageModel::refreshThen(std::function<void()> done) {
    if (!done) done = [] {};
    look(std::move(done));
}

void UsageModel::look(std::function<void()> done) {
    if (done) waiting_.push_back(std::move(done));
    if (busy_) {
        again_ = true;
        return;
    }
    busy_ = true;
    again_ = false;
    impl_->running = std::move(waiting_);
    waiting_.clear();
    // Where to look, read on the main loop (the environment can change).
    auto* job = new Impl::Job{this, AgentModel::defaultProjectsDir(),
                              ClaudeStatusLine::logPath(StatusLineOffer::usageDir())};
    g_thread_pool_push(impl_->pool, job, nullptr);
}

void UsageModel::finished(std::vector<std::string> lines) {
    lines_ = std::move(lines);
    loaded_ = true;
    last_ = g_get_monotonic_time();
    busy_ = false;
    std::vector<std::function<void()>> callbacks = std::move(impl_->running);
    impl_->running.clear();
    // A copy: a listener may go while they are told.
    const std::map<int, std::function<void()>> listeners = listeners_;
    for (const auto& kv : listeners)
        if (listeners_.count(kv.first)) kv.second();
    for (auto& cb : callbacks) cb();
    if (again_ || !waiting_.empty()) look(nullptr);
}

int UsageModel::addListener(std::function<void()> fn) {
    const int id = nextListener_++;
    listeners_[id] = std::move(fn);
    return id;
}

void UsageModel::removeListener(int id) { listeners_.erase(id); }

// ------------------------------------------------------- Antigravity's figures
std::function<std::string()> AntigravityUsageModel::command;
std::function<bool()> AntigravityUsageModel::active;

AntigravityUsageModel& AntigravityUsageModel::shared() {
    // Never freed: a run's thread may still be out when the app quits.
    static AntigravityUsageModel* model = new AntigravityUsageModel();
    return *model;
}

std::string AntigravityUsageModel::programName() {
    return AgentHarness::programName(AgentHarness::Kind::Antigravity, command ? command() : "");
}

void AntigravityUsageModel::refresh() {
    if (busy_) return;
    const std::string line = AntigravityUsage::shellLine(command ? command() : "");
    if (last_ && g_get_monotonic_time() - last_ < (gint64)(AntigravityUsage::kMinInterval * G_USEC_PER_SEC) &&
        line == lastLine_)
        return;
    look(nullptr);
}

void AntigravityUsageModel::refreshThen(std::function<void()> done) {
    look(done ? std::move(done) : [] {});
}

int AntigravityUsageModel::addListener(std::function<void()> fn) {
    const int id = nextListener_++;
    listeners_[id] = std::move(fn);
    return id;
}

void AntigravityUsageModel::removeListener(int id) { listeners_.erase(id); }

namespace {

// How long agy may take to answer before it is stopped.
const int kUsageTimeoutSeconds = 30;

struct UsageRun {
    std::vector<std::string> lines;
    std::string tip;
};

// On a thread of its own: runs the line through the user's login shell and
// reads what it says. `program` names it in the messages.
UsageRun runUsage(const std::string& shell, const std::string& line, const std::string& program,
                  const std::vector<std::string>& environ, const std::string& cwd) {
    UsageRun out;
    std::vector<const char*> av = {shell.c_str(), "-l", "-c", line.c_str(), nullptr};
    std::vector<const char*> ev;
    for (const std::string& e : environ) ev.push_back(e.c_str());
    ev.push_back(nullptr);
    GPid pid = 0;
    int outFd = -1, errFd = -1;
    GError* gerr = nullptr;
    if (!g_spawn_async_with_pipes(cwd.c_str(), const_cast<char**>(av.data()), const_cast<char**>(ev.data()),
                                  (GSpawnFlags)(G_SPAWN_DO_NOT_REAP_CHILD | G_SPAWN_STDIN_FROM_DEV_NULL),
                                  nullptr, nullptr, &pid, nullptr, &outFd, &errFd, &gerr)) {
        out.lines = {std::string("Antigravity's usage could not be read: ") + (gerr ? gerr->message : "")};
        g_clear_error(&gerr);
        return out;
    }
    for (int fd : {outFd, errFd}) fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
    std::string output, errText;
    bool outOpen = true, errOpen = true, timedOut = false;
    const gint64 deadline = g_get_monotonic_time() + (gint64)kUsageTimeoutSeconds * G_USEC_PER_SEC;
    // Both pipes drained at once, so a chatty stderr cannot hold agy up.
    while (outOpen || errOpen) {
        if (g_get_monotonic_time() > deadline) {
            timedOut = true;
            kill(pid, SIGKILL);
            break;
        }
        struct pollfd fds[2];
        int n = 0, iOut = -1, iErr = -1;
        if (outOpen) { iOut = n; fds[n++] = {outFd, POLLIN, 0}; }
        if (errOpen) { iErr = n; fds[n++] = {errFd, POLLIN, 0}; }
        poll(fds, (nfds_t)n, 100);
        char buf[16384];
        if (iOut >= 0 && fds[iOut].revents) {
            const ssize_t r = read(outFd, buf, sizeof buf);
            if (r > 0) output.append(buf, (size_t)r);
            else if (r == 0 || errno != EAGAIN) outOpen = false;
        }
        if (iErr >= 0 && fds[iErr].revents) {
            const ssize_t r = read(errFd, buf, sizeof buf);
            if (r > 0 && errText.size() < 65536) errText.append(buf, (size_t)r);
            else if (r == 0 || (r < 0 && errno != EAGAIN)) errOpen = false;
        }
    }
    ::close(outFd);
    ::close(errFd);
    int status = 0;
    waitpid(pid, &status, 0);
    g_spawn_close_pid(pid);
    if (timedOut) {
        out.lines = {"Antigravity's usage could not be read: " + program + " did not answer within " +
                     std::to_string(kUsageTimeoutSeconds) + " seconds."};
        return out;
    }
    const int code = WIFEXITED(status) ? WEXITSTATUS(status) : 128 + WTERMSIG(status);
    AntigravityUsage::Report report;
    if (AntigravityUsage::parse(output, report, program) || code == 0) {
        // agy's answer, or what it said was wrong with it.
        out.lines = AntigravityUsage::describe(report, (double)time(nullptr));
        out.tip = report.description;
    } else {
        out.lines = {AntigravityUsage::failureLine(code, errText, program)};
    }
    return out;
}

}  // namespace

void AntigravityUsageModel::look(std::function<void()> done) {
    if (done) waiting_.push_back(std::move(done));
    if (busy_) return;   // the run out now calls them, or asks again for them
    busy_ = true;
    last_ = g_get_monotonic_time();
    runs_++;
    std::vector<std::function<void()>> callbacks = std::move(waiting_);
    waiting_.clear();
    // What to run and how, read on the main loop (the settings and the
    // environment can change).
    const std::string cmd = command ? command() : std::string();
    const std::string line = AntigravityUsage::shellLine(cmd);
    lastLine_ = line;
    const std::string program = programName();
    const char* sh = g_getenv("SHELL");
    const std::string shell = sh && *sh ? sh : "/bin/sh";
    std::string path;
    for (const std::string& d : LspSearchDirs()) path += d + ":";
    gchar** env;
    {
        EnvLock::EnvRead lock;
        path += g_getenv("PATH") ? g_getenv("PATH") : "/usr/bin:/bin";
        env = g_environ_setenv(g_get_environ(), "NO_COLOR", "1", TRUE);
    }
    env = g_environ_setenv(env, "PATH", path.c_str(), TRUE);
    std::vector<std::string> environ;
    for (gchar** e = env; e && *e; e++) environ.push_back(*e);
    g_strfreev(env);
    const std::string cwd = g_get_home_dir() ? g_get_home_dir() : "/";
    struct Done {
        AntigravityUsageModel* model;
        UsageRun run;
        std::vector<std::function<void()>> callbacks;
    };
    std::thread([this, shell, line, program, environ, cwd, callbacks = std::move(callbacks)]() mutable {
        auto* d = new Done{this, runUsage(shell, line, program, environ, cwd), std::move(callbacks)};
        g_idle_add(
            +[](gpointer p) -> gboolean {
                std::unique_ptr<Done> d(static_cast<Done*>(p));
                AntigravityUsageModel* m = d->model;
                m->lines_ = std::move(d->run.lines);
                m->tip_ = std::move(d->run.tip);
                m->loaded_ = true;
                m->busy_ = false;
                // A copy: a listener may go while they are told.
                const std::map<int, std::function<void()>> listeners = m->listeners_;
                for (const auto& kv : listeners)
                    if (m->listeners_.count(kv.first)) kv.second();
                for (auto& cb : d->callbacks) cb();
                if (!m->waiting_.empty()) m->look(nullptr);
                return G_SOURCE_REMOVE;
            },
            d);
    }).detach();
}

// ------------------------------------------------------------------ view
UsageView::UsageView() : self_(std::make_shared<UsageView*>(this)) {
    root_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    gtk_widget_add_css_class(root_, "minicode-usage");
    gtk_widget_set_margin_start(root_, 10);
    gtk_widget_set_margin_end(root_, 10);
    gtk_widget_set_margin_bottom(root_, 6);
    GtkWidget* heading = gtk_label_new("PLAN USAGE");
    gtk_label_set_xalign(GTK_LABEL(heading), 0);
    gtk_widget_add_css_class(heading, "minicode-procs-heading");
    gtk_box_append(GTK_BOX(root_), heading);
    text_ = gtk_label_new("");
    gtk_label_set_wrap(GTK_LABEL(text_), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(text_), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_xalign(GTK_LABEL(text_), 0);
    gtk_label_set_selectable(GTK_LABEL(text_), TRUE);
    gtk_widget_set_focusable(text_, FALSE);   // selectable with the mouse, never a Tab stop
    gtk_widget_add_css_class(text_, "minicode-usage-text");
    gtk_box_append(GTK_BOX(root_), text_);
    action_ = gtk_button_new();
    actionLabel_ = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(actionLabel_), 0);
    gtk_label_set_ellipsize(GTK_LABEL(actionLabel_), PANGO_ELLIPSIZE_END);
    gtk_button_set_child(GTK_BUTTON(action_), actionLabel_);
    gtk_widget_add_css_class(action_, "flat");
    gtk_widget_add_css_class(action_, "minicode-usage-action");
    gtk_widget_set_margin_top(action_, 2);
    // Through the shared handle: the button may outlive the view.
    g_signal_connect_data(
        action_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
            if (UsageView* v = **static_cast<std::shared_ptr<UsageView*>*>(p)) v->act();
        }),
        new std::shared_ptr<UsageView*>(self_),
        [](gpointer p, GClosure*) { delete static_cast<std::shared_ptr<UsageView*>*>(p); }, (GConnectFlags)0);
    gtk_box_append(GTK_BOX(root_), action_);
    installed_ = StatusLineOffer::installed();
    setActionTitle();
    listener_ = UsageModel::shared().addListener([this] { showLines(); });
    agyListener_ = AntigravityUsageModel::shared().addListener([this] { showLines(); });
    showLines();
}

UsageView::~UsageView() {
    *self_ = nullptr;
    UsageModel::shared().removeListener(listener_);
    AntigravityUsageModel::shared().removeListener(agyListener_);
}

std::string UsageView::actionTitle() const { return gtk_label_get_text(GTK_LABEL(actionLabel_)); }
std::string UsageView::forecastText() const { return gtk_label_get_text(GTK_LABEL(text_)); }

void UsageView::setActionTitle() {
    gtk_label_set_text(GTK_LABEL(actionLabel_), installed_ ? "Stop logging plan usage…"
                                                           : "Log plan usage from Claude Code's status line…");
    gtk_widget_set_tooltip_text(
        action_, installed_
                     ? "Puts Claude Code's status line back as it was before mutible changed it, after asking."
                     : "Changes Claude Code's status line, after showing you how, so it notes the plan usage "
                       "Claude Code reports; your own status line keeps running.");
}

void UsageView::showLines() {
    // The harness is Antigravity: agy's own figures, and no status line to log.
    const bool agy = AntigravityUsageModel::isActive();
    if (gtk_widget_get_visible(action_) == agy) gtk_widget_set_visible(action_, !agy);
    if (agy) {
        const AntigravityUsageModel& m = AntigravityUsageModel::shared();
        std::string text;
        if (m.loaded()) {
            for (size_t i = 0; i < m.lines().size(); i++) text += (i ? "\n" : "") + m.lines()[i];
        } else {
            text = "Asking " + AntigravityUsageModel::programName() + " for the plan's usage…";
        }
        fit_ = m.tip();   // agy's description of its limits, the text's tooltip
        gtk_widget_set_tooltip_text(text_, fit_.empty() ? nullptr : fit_.c_str());
        if (text != forecastText()) gtk_label_set_text(GTK_LABEL(text_), text.c_str());
        return;
    }
    std::vector<std::string> shown;
    std::string fit;
    for (const std::string& l : UsageModel::shared().lines()) {
        if (l.rfind("Fit: ", 0) == 0) fit = l;
        else shown.push_back(l);
    }
    std::string text;
    if (UsageModel::shared().loaded()) {
        for (size_t i = 0; i < shown.size(); i++) text += (i ? "\n" : "") + shown[i];
    } else {
        text = "Reading Claude Code's transcripts…";
    }
    fit_ = fit;
    gtk_widget_set_tooltip_text(text_, fit.empty() ? nullptr : fit.c_str());
    if (text != forecastText()) gtk_label_set_text(GTK_LABEL(text_), text.c_str());
}

void UsageView::refresh() {
    if (AntigravityUsageModel::isActive()) {
        showLines();
        AntigravityUsageModel::shared().refresh();
        return;
    }
    showLines();   // the harness may have changed since
    const bool installed = StatusLineOffer::installed();
    if (installed != installed_) {
        installed_ = installed;
        setActionTitle();
    }
    UsageModel::shared().refresh();
}

void UsageView::act() {
    GtkRoot* root = gtk_widget_get_root(root_);
    GtkWindow* parent = root && GTK_IS_WINDOW(root) ? GTK_WINDOW(root) : nullptr;
    std::shared_ptr<UsageView*> self = self_;
    auto after = [self](bool installed) {
        UsageView* v = *self;
        if (!v) return;
        v->installed_ = installed;
        v->setActionTitle();
        UsageModel::shared().refreshThen(nullptr);
    };
    if (installed_) StatusLineOffer::uninstall(parent, after);
    else StatusLineOffer::install(parent, after);
}
