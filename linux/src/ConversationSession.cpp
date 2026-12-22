// ConversationSession.cpp — see ConversationSession.h.
#include "ConversationSession.h"

#include "AcpProcess.h"
#include "AgentHarness.h"
#include "AntigravitySettingsWatch.h"
#include "Json.h"
#include "Settings.h"

#include <glib.h>
#include <glib/gstdio.h>

#include <climits>
#include <cstdlib>
#include <ctime>
#include <set>

#ifndef MUTIBLE_VERSION
#define MUTIBLE_VERSION ""
#endif

namespace {

// Agents stopped as their window closed, kept until they have exited, so
// each is reaped and none is left behind for the window's sake.
std::set<std::shared_ptr<AcpProcess>>& ending() {
    static auto* set = new std::set<std::shared_ptr<AcpProcess>>();
    return *set;
}

// The idle clock: a suspend counts as time gone.
double idleNow() {
    struct timespec t {};
    clock_gettime(CLOCK_BOOTTIME, &t);
    return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

std::string resolved(const std::string& path) {
    char real[PATH_MAX];
    return realpath(path.c_str(), real) ? std::string(real) : path;
}

// Shift+Tab's pause before the mode is asked for.
constexpr guint kCycleSettlesMs = 350;

std::string modesPath() { return std::string(g_get_user_state_dir()) + "/mutible/conversation-modes.json"; }

std::string rememberedMode(const std::string& agent) {
    gchar* text = nullptr;
    gsize len = 0;
    if (!g_file_get_contents(modesPath().c_str(), &text, &len, nullptr)) return "";
    Json j;
    const bool ok = Json::parse(std::string(text, len), j);
    g_free(text);
    return ok ? j[agent].asString() : std::string();
}

void rememberMode(const std::string& agent, const std::string& mode) {
    Json j = Json::object();
    gchar* text = nullptr;
    gsize len = 0;
    if (g_file_get_contents(modesPath().c_str(), &text, &len, nullptr)) {
        Json old;
        if (Json::parse(std::string(text, len), old) && old.isObject()) j = old;
        g_free(text);
    }
    if (j[agent].asString() == mode) return;
    j.set(agent, Json(mode));
    const std::string dir = std::string(g_get_user_state_dir()) + "/mutible";
    g_mkdir_with_parents(dir.c_str(), 0700);
    const std::string out = j.dump() + "\n";
    g_file_set_contents(modesPath().c_str(), out.data(), (gssize)out.size(), nullptr);
}

}  // namespace

ConversationSession::ConversationSession(const std::string& folder,
                                         std::function<const Settings&()> settings)
    : folder_(folder.empty() ? g_get_home_dir() : folder), settings_(std::move(settings)) {
    pane_ = std::make_unique<Acp::Pane>(folder_, MUTIBLE_VERSION);
    lastUse_ = idleNow();
    // By the harness's name, as the settings say at the time.
    auto agentName = [this] { return std::string(AgentHarness::info(settings_().agentKind()).name); };
    pane_->setModeMemory([agentName] { return rememberedMode(agentName()); },
                         [agentName](const std::string& mode) { rememberMode(agentName(), mode); });
}

ConversationSession::~ConversationSession() { close(); }

bool ConversationSession::processRunning() const { return process_ && process_->running(); }

int ConversationSession::pid() const { return process_ ? process_->pid() : pid_; }

void ConversationSession::changed() {
    if (closed_) return;
    if (pane_->activity() != seenActivity_) {
        seenActivity_ = pane_->activity();
        lastUse_ = idleNow();
    }
    if (!idleTimer_) idleCheck();
    if (onChange) onChange();
}

// ------------------------------------------------------------ the idle stop

void ConversationSession::noteUse() { lastUse_ = idleNow(); }

void ConversationSession::disarmIdle() {
    if (idleTimer_) g_source_remove(idleTimer_);
    idleTimer_ = 0;
}

void ConversationSession::settingsChanged() {
    if (closed_) return;
    disarmIdle();
    idleCheck();
}

gboolean ConversationSession::idleFired(gpointer selfp) {
    auto* self = static_cast<ConversationSession*>(selfp);
    self->idleTimer_ = 0;
    self->idleCheck();
    return G_SOURCE_REMOVE;
}

void ConversationSession::idleCheck() {
    if (closed_ || !processRunning()) return;
    Acp::IdleCheck c;
    c.minutes = settings_().conversationIdleMinutes();
    c.idleSeconds = idleNow() - lastUse_;
    c.canRest = pane_->canRest();
    c.draft = hasDraft && hasDraft();
    const Acp::IdleVerdict v = Acp::idleVerdict(c);
    if (v.stop) {
        if (!pane_->stoppingIdle(c.minutes)) return;
        process_->closeInput();
        process_->stop();
        if (onChange) onChange();
        return;
    }
    if (v.checkAfter < 0) return;
    disarmIdle();
    const double after = v.checkAfter < 0.05 ? 0.05 : v.checkAfter;
    idleTimer_ = g_timeout_add((guint)(after * 1000), idleFired, this);
}

// ------------------------------------------------------------ where it writes unasked

void ConversationSession::giveGrants() {
    Acp::EditGrants g;
    if (grantsKnown_) {
        g.known = true;
        g.tempDir = tempFolder_;
        g.ownDir = resolved(AntigravitySettingsWatch::folder());
        g.home = g_get_home_dir();
        g.rules = AntigravitySettingsWatch::rules();
    }
    pane_->setGrants(g, resolved);
}

void ConversationSession::send(const std::vector<std::string>& lines) {
    if (!process_) return;
    for (const std::string& l : lines) process_->sendLine(l);
}

void ConversationSession::start() {
    if (closed_ || process_) return;
    const Settings& s = settings_();
    const AgentHarness::Kind kind = s.agentKind();
    const AgentHarness::Info& info = AgentHarness::info(kind);
    const Acp::PaneAgent agent{info.name, AgentHarness::programName(kind, s.agentCommand()),
                               info.installHint};
    std::vector<std::string> extra;
    if (s.conversationSandbox()) extra = AgentHarness::acpSandboxArguments(kind);
    launchLine_ = Acp::launchLine(kind, s.agentCommand(), extra);
    if (launchLine_.empty()) {
        pane_->unavailable(info.name);
        changed();
        return;
    }
    std::string why;
    std::shared_ptr<AcpProcess> p = AcpProcess::start(launchLine_, folder_, &why);
    if (!p) {
        pane_->couldNotStart(agent, why.empty() ? "unknown" : why);
        changed();
        return;
    }
    process_ = p;
    pid_ = p->pid();
    AcpProcess* raw = p.get();
    p->onLine = [this, raw](const std::string& text) { line(raw, text); };
    p->onExit = [this, raw](int status, const std::string& tail) { exited(raw, status, tail); };
    grantsKnown_ = kind == AgentHarness::Kind::Antigravity;
    tempFolder_ = grantsKnown_ ? AcpProcess::temporaryFolder() : std::string();
    if (grantsKnown_) {
        if (!watchListener_)
            watchListener_ = AntigravitySettingsWatch::listen([this] {
                if (closed_ || !grantsKnown_) return;
                giveGrants();
                changed();
            });
        AntigravitySettingsWatch::reread();
    }
    giveGrants();
    send(pane_->started(agent));
    changed();
}

void ConversationSession::line(AcpProcess* p, const std::string& text) {
    if (closed_ || p != process_.get()) return;
    send(pane_->receive(text));
    // The session could not be made (not signed in, refused): the process
    // goes, and the next prompt starts another.
    if (pane_->wantsStop()) stopProcess();
    changed();
}

void ConversationSession::exited(AcpProcess* p, int status, const std::string& tail) {
    if (closed_ || p != process_.get()) return;
    // Kept alive until this returns: the process is still in its handler.
    std::shared_ptr<AcpProcess> keep = process_;
    process_.reset();
    disarmIdle();
    pane_->exited(status, tail);
    // A conversation asked for while the last process was ending.
    startIfNeeded();
    changed();
}

void ConversationSession::startIfNeeded() {
    if (pane_->needsProcess()) start();
}

void ConversationSession::went(const std::vector<std::string>& lines) {
    send(lines);
    startIfNeeded();
    changed();
}

void ConversationSession::stopProcess() {
    if (!process_ || !process_->running()) return;
    pane_->stopping();
    process_->closeInput();
    process_->stop();
}

void ConversationSession::stop() {
    if (closed_) return;
    stopProcess();
    changed();
}

bool ConversationSession::submit(const std::string& text, const std::vector<Acp::Attachment>& chips) {
    if (closed_) return false;
    std::vector<std::string> lines;
    if (!pane_->submit(text, chips, lines)) return false;
    went(lines);
    return true;
}

void ConversationSession::setLook(std::function<void(std::vector<Acp::Attachment>&)> look) {
    look_ = std::move(look);
    if (!look_) pane_->setLook(nullptr);
    else pane_->setLook([this](std::vector<Acp::Attachment>& chips) { if (look_) look_(chips); });
}

// ------------------------------------------------------------ which conversation

void ConversationSession::restore(const Acp::SavedSession& saved) {
    pane_->restore(saved);
    changed();
}

void ConversationSession::wake() {
    if (closed_ || process_ || pane_->state() != Acp::Pane::State::Idle) return;
    pane_->wake();
    went({});
}

void ConversationSession::setFolder(const std::string& folder) {
    if (folder.empty() || folder == folder_) return;
    folder_ = folder;
    pane_->setFolder(folder_);
}

void ConversationSession::newConversation() {
    if (closed_) return;
    std::vector<std::string> lines;
    pane_->newConversation(lines);
    went(lines);
}

void ConversationSession::open(const Acp::SavedSession& saved) {
    if (closed_) return;
    std::vector<std::string> lines;
    pane_->openPast(saved, lines);
    went(lines);
}

void ConversationSession::listPast() {
    if (closed_) return;
    std::vector<std::string> lines;
    pane_->listPast(lines);
    went(lines);
}

// ------------------------------------------------------------ the pickers

void ConversationSession::pick(const std::string& pickerId, const std::string& value) {
    if (closed_) return;
    std::vector<std::string> lines;
    pane_->pick(pickerId, value, lines);
    went(lines);
}

gboolean ConversationSession::picksFired(gpointer selfp) {
    auto* self = static_cast<ConversationSession*>(selfp);
    self->picksTimer_ = 0;
    self->sendPicks();
    return G_SOURCE_REMOVE;
}

bool ConversationSession::cycleMode() {
    if (closed_ || !pane_->cycleMode()) return false;
    if (picksTimer_) g_source_remove(picksTimer_);
    picksTimer_ = g_timeout_add(kCycleSettlesMs, picksFired, this);
    changed();
    return true;
}

void ConversationSession::sendPicks() {
    if (!closed_) went(pane_->sendPicks());
}

bool ConversationSession::answer(uint64_t askId, const std::string& optionId,
                                 const std::string& reason) {
    if (closed_) return false;
    std::vector<std::string> lines;
    if (!pane_->answer(askId, optionId, reason, lines)) return false;
    send(lines);
    changed();
    return true;
}

void ConversationSession::cancel() {
    if (closed_) return;
    send(pane_->cancel());
    changed();
}

void ConversationSession::close() {
    if (closed_) return;
    closed_ = true;
    onChange = nullptr;
    hasDraft = nullptr;
    disarmIdle();
    if (picksTimer_) g_source_remove(picksTimer_);
    picksTimer_ = 0;
    if (watchListener_) AntigravitySettingsWatch::unlisten(watchListener_);
    watchListener_ = 0;
    std::shared_ptr<AcpProcess> p = process_;
    process_.reset();
    if (!p) return;
    p->onLine = nullptr;
    if (!p->running()) return;
    // Kept until it has exited, so it is reaped; then let go.
    ending().insert(p);
    AcpProcess* raw = p.get();
    p->onExit = [raw](int, const std::string&) {
        for (auto it = ending().begin(); it != ending().end(); ++it)
            if (it->get() == raw) {
                // Not erased under its own handler: a moment later.
                std::shared_ptr<AcpProcess>* held = new std::shared_ptr<AcpProcess>(*it);
                ending().erase(it);
                g_idle_add(+[](gpointer data) -> gboolean {
                    delete static_cast<std::shared_ptr<AcpProcess>*>(data);
                    return G_SOURCE_REMOVE;
                }, held);
                break;
            }
    };
    p->closeInput();
    p->stop();
}
