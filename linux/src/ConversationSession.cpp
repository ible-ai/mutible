// ConversationSession.cpp — see ConversationSession.h.
#include "ConversationSession.h"

#include "AcpProcess.h"
#include "AgentHarness.h"
#include "Settings.h"

#include <glib.h>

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

}  // namespace

ConversationSession::ConversationSession(const std::string& folder,
                                         std::function<const Settings&()> settings)
    : folder_(folder.empty() ? g_get_home_dir() : folder), settings_(std::move(settings)) {
    pane_ = std::make_unique<Acp::Pane>(folder_, MUTIBLE_VERSION);
}

ConversationSession::~ConversationSession() { close(); }

bool ConversationSession::processRunning() const { return process_ && process_->running(); }

int ConversationSession::pid() const { return process_ ? process_->pid() : pid_; }

void ConversationSession::changed() {
    if (closed_) return;
    if (onChange) onChange();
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

bool ConversationSession::submit(const std::string& text) {
    if (closed_) return false;
    std::vector<std::string> lines;
    if (!pane_->submit(text, lines)) return false;
    went(lines);
    return true;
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
