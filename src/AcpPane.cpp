// AcpPane.cpp — see AcpPane.h.
#include "AcpPane.h"

#include <cctype>

namespace Acp {

namespace {

std::string lower(std::string s) {
    for (char &c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

std::string trimmed(const std::string &s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) ++a;
    while (b > a && std::isspace((unsigned char)s[b - 1])) --b;
    return s.substr(a, b - a);
}

// The last line of a stderr text with something on it, at most 200 bytes
// (cut at a character's start).
std::string lastLine(const std::string &text) {
    size_t end = text.size();
    while (end > 0) {
        size_t start = text.rfind('\n', end - 1);
        start = start == std::string::npos ? 0 : start + 1;
        std::string line = trimmed(text.substr(start, end - start));
        if (!line.empty()) {
            if (line.size() > 200) {
                size_t cut = 200;
                while (cut > 0 && ((unsigned char)line[cut] & 0xC0) == 0x80) --cut;
                line = line.substr(0, cut) + "…";
            }
            return line;
        }
        if (start == 0) break;
        end = start - 1;
    }
    return "";
}

// ACP's error code for "authentication required" (the schema's
// AUTH_REQUIRED).
constexpr int64_t kAuthRequired = -32000;

}  // namespace

bool mentionsSignIn(const std::string &text) {
    const std::string t = lower(text);
    for (const char *w : {"auth", "sign in", "signin", "sign-in", "log in", "login",
                          "logged in", "credential"})
        if (t.find(w) != std::string::npos) return true;
    return false;
}

std::string toolKindWord(ToolKind kind) {
    switch (kind) {
    case ToolKind::Read: return "Read";
    case ToolKind::Edit: return "Edit";
    case ToolKind::Delete: return "Delete";
    case ToolKind::Move: return "Move";
    case ToolKind::Search: return "Search";
    case ToolKind::Execute: return "Run";
    case ToolKind::Think: return "Think";
    case ToolKind::Fetch: return "Fetch";
    case ToolKind::SwitchMode: return "Mode";
    case ToolKind::Other: break;
    }
    return "Tool";
}

std::string toolStateWord(const ToolCall &tool, bool waiting) {
    if (waiting && !tool.finished()) return "waiting for you";
    switch (tool.status) {
    case ToolStatus::Pending: return "pending";
    case ToolStatus::InProgress: return "running";
    case ToolStatus::Completed: return "done";
    case ToolStatus::Failed: return "failed";
    }
    return "";
}

Pane::Pane(std::string cwd, std::string clientVersion)
    : cwd_(std::move(cwd)), clientVersion_(std::move(clientVersion)),
      client_(std::make_unique<Client>("mutible", clientVersion_)) {}

const Conversation *Pane::conversation() const {
    return sessionId_.empty() ? nullptr : client_->session(sessionId_);
}

void Pane::note(PaneRow row) {
    const Conversation *c = conversation();
    notes_.push_back({c ? c->entries().size() : 0, std::move(row)});
}

void Pane::notice(const std::string &text, bool problem) {
    PaneRow r;
    r.kind = PaneRow::Kind::Notice;
    r.text = text;
    r.problem = problem;
    note(std::move(r));
}

// A prompt that was waiting for a process that never made a session: it
// shows where it was typed, with why it was not sent, and the user may
// send it again.
void Pane::dropPending(const std::string &why) {
    if (pending_.empty()) return;
    PaneRow r;
    r.kind = PaneRow::Kind::User;
    r.text = pending_;
    note(std::move(r));
    notice(why, true);
    pending_.clear();
}

// A denial's reason whose turn did not end by itself (stopped, failed, the
// agent gone): shown as typed and not sent.
void Pane::dropDenial() {
    if (denial_.empty()) return;
    PaneRow r;
    r.kind = PaneRow::Kind::User;
    r.text = denial_;
    note(std::move(r));
    notice("Not sent.", false);
    denial_.clear();
}

std::vector<std::string> Pane::started(const PaneAgent &agent) {
    // What the last process showed stays, above what this one shows.
    history_ = liveRows();
    notes_.clear();
    client_ = std::make_unique<Client>("mutible", clientVersion_);
    agent_ = agent;
    sessionId_.clear();
    failure_.clear();
    state_ = State::Starting;
    processRunning_ = true;
    stopping_ = false;
    denial_.clear();
    ++starts_;
    ++version_;
    return {client_->initialize()};
}

void Pane::couldNotStart(const PaneAgent &agent, const std::string &why) {
    agent_ = agent;
    processRunning_ = false;
    state_ = State::Failed;
    failure_ = agent.program + " could not be started: " + why;
    dropPending("Not sent.");
    ++version_;
}

void Pane::unavailable(const std::string &harnessName) {
    unavailableHarness_ = harnessName;
    processRunning_ = false;
    state_ = State::Unavailable;
    dropPending("Not sent.");
    ++version_;
}

void Pane::sessionRefused(const std::string &message, int64_t code) {
    if (code == kAuthRequired || mentionsSignIn(message)) {
        state_ = State::NotSignedIn;
        failure_ = message;
    } else {
        state_ = State::Failed;
        failure_ = agent_.name + " refused to start a conversation: " + message;
    }
    dropPending("Not sent.");
}

std::vector<std::string> Pane::receive(const std::string &line) {
    std::vector<std::string> out;
    if (!processRunning_) return out;
    Received got = client_->receive(line);
    out = got.send;
    for (const Event &e : got.events) {
        switch (e.type) {
        case Event::Type::Initialized:
            out.push_back(client_->newSession(cwd_));
            break;
        case Event::Type::SessionReady:
            if (!sessionId_.empty() || state_ != State::Starting) break;
            sessionId_ = e.sessionId;
            state_ = State::Ready;
            if (!pending_.empty()) {
                const std::string sent =
                    client_->prompt(sessionId_, Json::array().push(textBlock(pending_)));
                pending_.clear();
                if (!sent.empty()) {
                    out.push_back(sent);
                    state_ = State::Running;
                }
            }
            break;
        case Event::Type::TurnEnded: {
            if (e.sessionId != sessionId_) break;
            if (state_ == State::Running) state_ = State::Ready;
            const Conversation *c = conversation();
            if (!c) break;
            if (!c->error().empty()) notice(c->error(), true);
            else if (c->stopReason() == "cancelled") notice("Stopped.", false);
            else if (c->stopReason() == "max_tokens" || c->stopReason() == "max_turn_requests")
                notice("Stopped: the reply reached its length limit.", false);
            else if (c->stopReason() == "refusal") notice(agent_.name + " refused.", false);
            if (denial_.empty()) break;
            // The turn a call was denied in is over: the reason is the next.
            if (!c->error().empty() || c->stopReason() == "cancelled" || state_ != State::Ready) {
                dropDenial();
                break;
            }
            {
                const std::string text = std::move(denial_);
                denial_.clear();
                submit(text, out);
            }
            break;
        }
        case Event::Type::Failed:
            if (e.method == "initialize" || e.method == "session/new") {
                if (state_ == State::Starting) sessionRefused(e.message, e.code);
            } else if (e.method != "session/prompt") {
                // session/prompt's failure ended its turn, said above.
                notice(e.message, true);
            }
            break;
        default:
            break;
        }
    }
    ++version_;
    return out;
}

void Pane::exited(int status, const std::string &stderrTail) {
    if (!processRunning_) return;
    processRunning_ = false;
    const std::string why = agent_.program + " ended";
    client_->agentExited(why);
    dropDenial();
    const std::string line = lastLine(stderrTail);
    if (state_ == State::NotSignedIn || state_ == State::Failed) {
        // Said already, when the session was refused (and the port ended
        // it for that).
    } else if (stopping_) {
        if (state_ == State::Running) notice("Stopped.", false);
        state_ = State::Stopped;
        dropPending("Not sent.");
    } else if (state_ == State::Starting && status == 127) {
        state_ = State::NotInstalled;
        failure_ = line;
        dropPending("Not sent.");
    } else if (state_ == State::Starting && mentionsSignIn(stderrTail)) {
        state_ = State::NotSignedIn;
        failure_ = line;
        dropPending("Not sent.");
    } else {
        const bool wasRunning = state_ == State::Running;
        state_ = State::Failed;
        failure_ = why + " (status " + std::to_string(status) + ")" +
                   (line.empty() ? "" : ": " + line);
        if (wasRunning || conversation()) notice(failure_ + ".", true);
        dropPending("Not sent.");
    }
    ++version_;
}

void Pane::stopping() {
    if (!processRunning_) return;
    stopping_ = true;
    ++version_;
}

bool Pane::submit(const std::string &text, std::vector<std::string> &send) {
    if (trimmed(text).empty() || !canSubmit()) return false;
    if (state_ == State::Ready && processRunning_) {
        const std::string line =
            client_->prompt(sessionId_, Json::array().push(textBlock(text)));
        if (line.empty()) return false;
        send.push_back(line);
        state_ = State::Running;
    } else {
        // Starting, or no process (never started, stopped, failed): it goes
        // once the session the next start makes is ready.
        pending_ = text;
    }
    ++version_;
    return true;
}

std::vector<std::string> Pane::cancel() {
    std::vector<std::string> out;
    if (!pending_.empty()) {
        pending_.clear();
        ++version_;
        return out;
    }
    if (state_ != State::Running || !processRunning_) return out;
    out = client_->cancel(sessionId_);
    dropDenial();
    ++version_;
    return out;
}

const Permission *Pane::firstAsk() const {
    if (!processRunning_ || stopping_ || sessionId_.empty()) return nullptr;
    for (const Permission &p : client_->permissions())
        if (p.sessionId == sessionId_) return &p;
    return nullptr;
}

bool Pane::ask(Ask *out) const {
    const Permission *p = firstAsk();
    if (!p) return false;
    *out = makeAsk(*p, idOf(*p), agent_.name, cwd_);
    return true;
}

uint64_t Pane::askId() const {
    const Permission *p = firstAsk();
    return p ? idOf(*p) : 0;
}

size_t Pane::asksWaiting() const {
    if (!firstAsk()) return 0;
    size_t n = 0;
    for (const Permission &p : client_->permissions()) n += p.sessionId == sessionId_;
    return n;
}

bool Pane::answer(uint64_t askId, const std::string &optionId, const std::string &reason,
                  std::vector<std::string> &send) {
    const Permission *p = firstAsk();
    if (!p || idOf(*p) != askId) return false;
    bool denies = false;
    for (const Choice &o : p->options)
        if (o.id == optionId) denies = o.description.rfind("reject", 0) == 0;
    const std::string line = client_->answerPermission(p->number, optionId);
    if (line.empty()) return false;
    send.push_back(line);
    const std::string next = denies ? denialPrompt(reason) : "";
    if (!next.empty()) denial_ += (denial_.empty() ? "" : "\n") + next;
    ++version_;
    // No turn to wait for (a request outside one): the reason goes now.
    if (!denial_.empty() && state_ == State::Ready) {
        const std::string text = std::move(denial_);
        denial_.clear();
        submit(text, send);
    }
    return true;
}

std::string Pane::status() const {
    const std::string &name = agent_.name.empty() ? std::string("The agent") : agent_.name;
    const std::string &program = agent_.program.empty() ? name : agent_.program;
    switch (state_) {
    case State::Idle:
    case State::Ready:
        return "";
    case State::Starting:
        return "Starting " + program + "…";
    case State::Running:
        if (firstAsk()) return name + " waits for your answer.";
        return name + " is working…";
    case State::Stopped:
        return name + " stopped. Send a message to start it again.";
    case State::NotInstalled:
        return program + " is not installed, or not on your login shell's PATH. Get it from " +
               agent_.installHint + ", or name it in agent.command.";
    case State::NotSignedIn:
        return name + " is not signed in. Run " + program +
               " once in a terminal to sign in, then send your message again.";
    case State::Failed:
        return failure_ + (failure_.empty() || failure_.back() == '.' ? "" : ".") +
               " Send a message to start it again.";
    case State::Unavailable:
        return "The conversation pane needs agent.harness = antigravity: " +
               unavailableHarness_ + " has no Agent Client Protocol server of its own.";
    }
    return "";
}

bool Pane::statusIsProblem() const {
    return state_ == State::NotInstalled || state_ == State::NotSignedIn ||
           state_ == State::Failed || state_ == State::Unavailable;
}

std::string Pane::title() const {
    const Conversation *c = conversation();
    return c ? c->title() : "";
}

std::vector<PaneRow> Pane::liveRows() const {
    std::vector<PaneRow> out = history_;
    const Conversation *c = conversation();
    const size_t n = c ? c->entries().size() : 0;
    auto notesAt = [&](size_t i, bool orLater) {
        for (const Note &note : notes_)
            if (note.at == i || (orLater && note.at > i)) out.push_back(note.row);
    };
    for (size_t i = 0; i < n; ++i) {
        notesAt(i, false);
        const Entry &e = c->entries()[i];
        PaneRow r;
        switch (e.type) {
        case Entry::Type::User:
            r.kind = PaneRow::Kind::User;
            r.text = e.text;
            break;
        case Entry::Type::Agent:
            if (trimmed(e.text).empty()) continue;
            r.kind = PaneRow::Kind::Agent;
            r.text = e.text;
            break;
        case Entry::Type::Thought:
            continue;
        case Entry::Type::Tool: {
            const ToolCall *t = c->tool(e.toolCallId);
            if (!t) continue;
            bool waiting = false;
            for (const Permission &p : client_->permissions())
                if (p.toolCallId == t->id) waiting = true;
            r.kind = PaneRow::Kind::Tool;
            r.text = !t->title.empty() ? t->title : !t->name.empty() ? t->name : "Tool call";
            r.toolKind = t->kind;
            r.state = toolStateWord(*t, waiting);
            r.problem = t->status == ToolStatus::Failed;
            break;
        }
        }
        out.push_back(std::move(r));
    }
    notesAt(n, true);
    return out;
}

std::vector<PaneRow> Pane::rows() const {
    std::vector<PaneRow> out = liveRows();
    if (!pending_.empty()) {
        PaneRow r;
        r.kind = PaneRow::Kind::User;
        r.text = pending_;
        r.pending = true;
        r.pendingWhy = "waiting for " + (agent_.name.empty() ? "the agent" : agent_.name) + " to start";
        out.push_back(std::move(r));
    }
    if (!denial_.empty()) {
        PaneRow r;
        r.kind = PaneRow::Kind::User;
        r.text = denial_;
        r.pending = true;
        r.pendingWhy = "sent when this turn ends";
        out.push_back(std::move(r));
    }
    return out;
}

}  // namespace Acp
