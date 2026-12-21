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

Pane::Pane(std::string cwd, std::string clientVersion)
    : cwd_(std::move(cwd)), clientVersion_(std::move(clientVersion)),
      client_(std::make_unique<Client>("mutible", clientVersion_)) {}

const Conversation *Pane::conversation() const {
    return sessionId_.empty() ? nullptr : client_->session(sessionId_);
}

void Pane::note(PaneRow row) {
    const Conversation *c = conversation();
    notes_.push_back({c ? c->entries().size() : 0, (++noteCount_ << 1) | 1, std::move(row)});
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
    if (pending_.text.empty()) return;
    note(promptRow(pending_));
    notice(why, true);
    pending_ = Prompt();
}

PaneRow Pane::promptRow(const Prompt &p) const {
    PaneRow r;
    r.kind = PaneRow::Kind::User;
    r.text = p.text;
    const std::string name = agent_.name.empty() ? "The agent" : agent_.name;
    for (const Attachment &a : p.chips) r.chips.push_back(chipOf(a, cwd_, name, capabilities()));
    return r;
}

std::string Pane::sendPrompt(Prompt p) {
    if (look_ && !p.chips.empty()) look_(p.chips);
    std::vector<std::string> unsent;
    const std::string line = client_->prompt(
        sessionId_, promptBlocks(p.text, p.chips, client_->agent(), agent_.name, &unsent));
    if (line.empty()) return line;
    state_ = State::Running;
    for (const std::string &why : unsent) notice(why, true);
    return line;
}

const std::vector<Command> &Pane::commands() const {
    static const std::vector<Command> none;
    const Conversation *c = conversation();
    return c ? c->commands() : none;
}

// A denial's reason whose turn did not end by itself (stopped, failed, the
// agent gone): shown as typed and not sent.
void Pane::dropDenial() {
    if (denial_.empty()) return;
    note(promptRow({denial_, {}}));
    notice("Not sent.", false);
    denial_.clear();
}

std::vector<std::string> Pane::started(const PaneAgent &agent) {
    // What the last process showed stays, above what this one shows.
    std::vector<Past> past;
    for (const PaneItem &i : sessionItems()) {
        Past p{i.key, row(i), nullptr};
        if (i.tool) p.call = std::make_shared<const ToolCall>(*i.tool);
        p.row.tool = p.call.get();
        past.push_back(std::move(p));
    }
    history_ = std::move(past);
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
            if (!pending_.text.empty()) {
                Prompt p = std::move(pending_);
                pending_ = Prompt();
                const std::string sent = sendPrompt(std::move(p));
                if (!sent.empty()) out.push_back(sent);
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

bool Pane::submit(const std::string &text, const std::vector<Attachment> &chips,
                  std::vector<std::string> &send) {
    if (trimmed(text).empty() || !canSubmit()) return false;
    if (state_ == State::Ready && processRunning_) {
        const std::string line = sendPrompt({text, chips});
        if (line.empty()) return false;
        send.push_back(line);
    } else {
        // Starting, or no process (never started, stopped, failed): it goes
        // once the session the next start makes is ready.
        pending_ = {text, chips};
    }
    ++version_;
    return true;
}

std::vector<std::string> Pane::cancel() {
    std::vector<std::string> out;
    if (!pending_.text.empty()) {
        pending_ = Prompt();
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

const std::vector<PlanEntry> &Pane::plan() const {
    static const std::vector<PlanEntry> none;
    const Conversation *c = conversation();
    return c ? c->plan() : none;
}

PlanSummary Pane::planSummary() const {
    const Conversation *c = conversation();
    PlanSummary s = Acp::planSummary(plan(), turnRunning());
    // An earlier turn's plan is over with the next prompt.
    s.shown = s.shown && c && c->planTurn() == c->turns();
    return s;
}

ContextMeter Pane::contextMeter() const {
    const Conversation *c = conversation();
    return c ? Acp::contextMeter(c->contextUsed(), c->contextSize(), c->lastTurnTokens())
             : ContextMeter();
}

// The rows but the prompts not sent yet. An entry's key is its process's
// count and its place, which it keeps; a notice's is odd.
std::vector<PaneItem> Pane::sessionItems() const {
    std::vector<PaneItem> out;
    const Conversation *c = conversation();
    const size_t n = c ? c->entries().size() : 0;
    out.reserve(history_.size() + n + notes_.size() + 2);
    auto made = [&](uint64_t key, const PaneRow &row) {
        PaneItem i;
        i.kind = row.kind;
        i.key = key;
        i.made = &row;
        i.tool = row.tool;
        out.push_back(i);
    };
    for (const Past &p : history_) made(p.key, p.row);
    size_t note = 0;   // they are in the order of their places
    auto notesTo = [&](size_t at) {
        for (; note < notes_.size() && notes_[note].at <= at; ++note)
            made(notes_[note].key, notes_[note].row);
    };
    for (size_t k = 0; k < n; ++k) {
        notesTo(k);
        const Entry &e = c->entries()[k];
        PaneItem i;
        i.entry = &e;
        i.key = ((uint64_t)starts_ << 32) | (k << 1);
        i.live = c->running() && e.turn == c->turns();
        uint64_t version = e.version;
        switch (e.type) {
        case Entry::Type::User:
            i.kind = PaneRow::Kind::User;
            i.live = false;
            break;
        case Entry::Type::Agent:
        case Entry::Type::Thought:
            if (e.text.find_first_not_of(" \t\r\n") == std::string::npos) continue;
            i.kind = e.type == Entry::Type::Agent ? PaneRow::Kind::Agent : PaneRow::Kind::Thought;
            i.live = i.live && k + 1 == n && e.type == Entry::Type::Thought;
            break;
        case Entry::Type::Tool:
            i.tool = c->tool(e.toolCallId);
            if (!i.tool) continue;
            i.kind = PaneRow::Kind::Tool;
            for (const Permission &p : client_->permissions())
                if (p.toolCallId == i.tool->id) i.waiting = true;
            version = i.tool->version;
            break;
        }
        i.stamp = version << 2 | (i.waiting ? 2 : 0) | (i.live ? 1 : 0);
        out.push_back(i);
    }
    notesTo((size_t)-1);
    return out;
}

std::vector<PaneItem> Pane::items() const {
    std::vector<PaneItem> out = sessionItems();
    auto add = [&](PaneRow &into, const Prompt &p, const std::string &why, uint64_t key) {
        into = promptRow(p);
        into.pending = true;
        into.pendingWhy = why;
        PaneItem i;
        i.kind = into.kind;
        i.key = key;
        i.stamp = version_;   // short, and there for a moment
        i.made = &into;
        out.push_back(i);
    };
    if (!pending_.text.empty())
        add(pendingRow_, pending_,
            "waiting for " + (agent_.name.empty() ? "the agent" : agent_.name) + " to start",
            ~(uint64_t)0);
    if (!denial_.empty())
        add(denialRow_, {denial_, {}}, "sent when this turn ends", ~(uint64_t)0 - 1);
    return out;
}

PaneRow Pane::row(const PaneItem &item) const {
    if (item.made) return *item.made;
    PaneRow r;
    r.kind = item.kind;
    r.live = item.live;
    if (const ToolCall *t = item.tool) {
        r.tool = t;
        r.toolKind = t->kind;
        r.text = !t->title.empty() ? t->title : !t->name.empty() ? t->name : "Tool call";
        r.toolState = toolStateOf(*t, item.waiting, item.live);
        const ToolRow line = toolRow(*t, cwd_, r.toolState);
        r.state = line.word;
        r.problem = line.problem;
    } else if (item.entry) {
        r.text = item.entry->text;
        for (const Attached &a : item.entry->attachments) r.chips.push_back(chipOf(a, cwd_));
    }
    return r;
}

std::vector<PaneRow> Pane::rows() const {
    std::vector<PaneRow> out;
    for (const PaneItem &i : items()) out.push_back(row(i));
    return out;
}

const ToolCall *Pane::toolOf(uint64_t key) const {
    for (const PaneItem &i : sessionItems())
        if (i.key == key) return i.tool;
    return nullptr;
}

}  // namespace Acp
