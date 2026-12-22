// AcpPane.cpp — see AcpPane.h.
#include "AcpPane.h"

#include <algorithm>
#include <cctype>
#include <cmath>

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

// session/list answers in pages; this many conversations are plenty.
constexpr int kListPages = 10;
constexpr size_t kListMost = 500;

std::string quoted(const std::string &title) {
    return title.empty() ? "The conversation" : "“" + title + "”";
}

// "...: why." without a second period.
std::string because(const std::string &why) {
    if (why.empty()) return ".";
    return ": " + why + (why.back() == '.' ? "" : ".");
}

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
    for (const Attachment &a : p.chips)
        r.chips.push_back(chipOf(a, folder(), named(), capabilities()));
    return r;
}

std::string Pane::sendPrompt(Prompt p) {
    if (look_ && !p.chips.empty()) look_(p.chips);
    // Calls before this turn (a replayed history among them) are not judged.
    if (const Conversation *c = conversation()) turnTools_ = c->tools().size();
    std::vector<std::string> unsent;
    const std::string line = client_->prompt(
        sessionId_, promptBlocks(p.text, p.chips, client_->agent(), agent_.name, &unsent));
    if (line.empty()) return line;
    state_ = State::Running;
    used_ = true;
    turnDone_ = false;
    unused_.erase(sessionId_);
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
    // The conversation on show goes on in this process, unless another was
    // asked for.
    if (target_.kind == Target::Kind::New && !sessionId_.empty() && used_) {
        target_.saved = saved();
        target_.kind = Target::Kind::Continue;
    }
    target_.asked = false;
    wake_ = false;
    picks_.clear();
    asked_ = Pick();
    mode_.clear();
    unused_.clear();
    askedCalls_.clear();
    judgedCalls_.clear();
    turnTools_ = 0;
    listRequest_ = 0;
    history_ = std::move(past);
    notes_.clear();
    client_ = std::make_unique<Client>("mutible", clientVersion_);
    agent_ = agent;
    forecastFor_.clear();
    sessionId_.clear();
    failure_.clear();
    state_ = State::Starting;
    processRunning_ = true;
    stopping_ = false;
    resting_ = false;
    denial_.clear();
    ++starts_;
    ++version_;
    ++activity_;
    return {client_->initialize()};
}

void Pane::couldNotStart(const PaneAgent &agent, const std::string &why) {
    agent_ = agent;
    forecastFor_.clear();
    processRunning_ = false;
    state_ = State::Failed;
    failure_ = agent.program + " could not be started: " + why;
    wake_ = false;
    dropPending("Not sent.");
    if (past_.state == PastList::State::Loading) past_ = {PastList::State::Failed, {}, failure_};
    ++version_;
}

void Pane::unavailable(const std::string &harnessName) {
    unavailableHarness_ = harnessName;
    processRunning_ = false;
    state_ = State::Unavailable;
    wake_ = false;
    dropPending("Not sent.");
    if (past_.state == PastList::State::Loading) past_ = {PastList::State::Failed, {}, status()};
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
    const State was = state_;
    const size_t asking = asksWaiting();
    Received got = client_->receive(line);
    out = got.send;
    for (const Event &e : got.events) {
        switch (e.type) {
        case Event::Type::Initialized:
            if (past_.state == PastList::State::Loading) listPast(out);
            askForSession(out);
            break;
        case Event::Type::SessionReady:
            if (e.method == "session/new") unused_.insert(e.sessionId);
            if (target_.asked && e.request == target_.request) sessionReady(e, out);
            break;
        case Event::Type::SessionsListed:
            if (e.request == listRequest_) listed(out);
            break;
        case Event::Type::Updated:
            if (e.sessionId == sessionId_) {
                modeMoved();
                judgeTools();
            }
            break;
        case Event::Type::PermissionAsked:
            if (const Permission *p = client_->permission(e.requestId))
                askedCalls_.insert(p->toolCallId);
            break;
        case Event::Type::Answered:
            if (!asked_.id.empty() && e.request == asked_.request) pickAnswered(true, "", out);
            break;
        case Event::Type::TurnEnded: {
            if (e.sessionId != sessionId_) break;
            if (state_ == State::Running) state_ = State::Ready;
            const Conversation *c = conversation();
            if (!c) break;
            turnDone_ = c->stopReason() != "cancelled";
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
            if (e.method == "initialize") {
                if (state_ == State::Starting) sessionRefused(e.message, e.code);
            } else if (e.method == "session/new" || e.method == "session/load" ||
                       e.method == "session/resume") {
                if (target_.asked && e.request == target_.request) sessionFailed(e, out);
            } else if (e.method == "session/list") {
                if (e.request != listRequest_) break;
                listRequest_ = 0;
                past_.state = past_.sessions.empty() ? PastList::State::Failed
                                                     : PastList::State::Ready;
                past_.message = named() + " could not list its conversations" + because(e.message);
            } else if (e.method == "session/set_mode" ||
                       e.method == "session/set_config_option") {
                if (!asked_.id.empty() && e.request == asked_.request)
                    pickAnswered(false, e.message, out);
            } else if (e.method != "session/prompt") {
                // session/prompt's failure ended its turn, said above.
                notice(e.message, true);
            }
            break;
        default:
            break;
        }
    }
    if (state_ != was || asksWaiting() != asking) ++activity_;
    ++version_;
    return out;
}

void Pane::exited(int status, const std::string &stderrTail) {
    if (!processRunning_) return;
    processRunning_ = false;
    const std::string why = agent_.program + " ended";
    client_->agentExited(why);
    dropDenial();
    // A conversation that was on its way in place of one on show is not
    // gone back to by itself.
    if (target_.asked && state_ != State::Starting) target_ = Target();
    target_.asked = false;
    picks_.clear();
    asked_ = Pick();
    const std::string line = lastLine(stderrTail);
    if (state_ == State::NotSignedIn || state_ == State::Failed) {
        // Said already, when the session was refused (and the port ended
        // it for that).
    } else if (stopping_ && resting_) {
        // Stopped for having nothing to do: nothing was lost, and a prompt
        // sent while it ended waits for the next start (needsProcess).
        state_ = State::Resting;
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
        turnDone_ = turnDone_ || wasRunning;
        state_ = State::Failed;
        failure_ = why + " (status " + std::to_string(status) + ")" +
                   (line.empty() ? "" : ": " + line);
        if (wasRunning || conversation()) notice(failure_ + ".", true);
        dropPending("Not sent.");
    }
    listRequest_ = 0;
    if (past_.state == PastList::State::Loading && !wake_)
        past_ = {PastList::State::Failed, {}, this->status()};
    ++version_;
    ++activity_;
}

void Pane::stopping() {
    if (!processRunning_) return;
    stopping_ = true;
    ++version_;
}

bool Pane::canRest() const {
    return processRunning_ && !stopping_ && state_ == State::Ready && !sessionId_.empty() &&
           !target_.asked && !wake_ && pending_.text.empty() && denial_.empty() &&
           !picksWaiting() && listRequest_ == 0 && asksWaiting() == 0;
}

bool Pane::stoppingIdle(double minutes) {
    if (!canRest()) return false;
    resting_ = true;
    restMinutes_ = minutes;
    stopping();
    return true;
}

bool Pane::submit(const std::string &text, const std::vector<Attachment> &chips,
                  std::vector<std::string> &send) {
    if (trimmed(text).empty() || !canSubmit()) return false;
    // It goes at once when a session is ready and set as the user picked;
    // else once the session on its way, or the next start's, is.
    pending_ = {text, chips};
    for (std::string &line : sendPicks()) send.push_back(std::move(line));
    sendPending(send);
    ++version_;
    ++activity_;
    return true;
}

std::vector<std::string> Pane::cancel() {
    std::vector<std::string> out;
    ++activity_;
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

// ---- which conversation

const std::string &Pane::named() const {
    static const std::string someone = "The agent";
    return agent_.name.empty() ? someone : agent_.name;
}

bool Pane::usable() const {
    return processRunning_ && !stopping_ &&
           (state_ == State::Starting || state_ == State::Ready || state_ == State::Running);
}

void Pane::sendPending(std::vector<std::string> &send) {
    // Not into a process that is ending: the next one's session takes it.
    if (pending_.text.empty() || state_ != State::Ready || !processRunning_ || stopping_ ||
        target_.asked || picksWaiting())
        return;
    const std::string line = sendPrompt(pending_);
    if (line.empty()) {
        dropPending("Not sent.");
        return;
    }
    pending_ = Prompt();
    send.push_back(line);
}

void Pane::clearRows() {
    history_.clear();
    notes_.clear();
}

void Pane::leave(std::vector<std::string> &send) {
    if (state_ == State::Running && processRunning_)
        for (std::string &line : client_->cancel(sessionId_)) send.push_back(std::move(line));
    pending_ = Prompt();
    denial_.clear();
    picks_.clear();
    turnDone_ = false;
}

void Pane::restore(const SavedSession &saved) {
    if (state_ != State::Idle || saved.empty()) return;
    target_ = Target();
    target_.kind = Target::Kind::Open;
    target_.saved = saved;
    ++version_;
}

void Pane::wake() {
    if (processRunning_ || wake_) return;
    wake_ = true;
    ++version_;
    ++activity_;
}

SavedSession Pane::saved() const {
    if (target_.kind != Target::Kind::New) return target_.saved;
    if (sessionId_.empty() || !used_ || target_.asked) return {};
    return {sessionId_, title(), folder()};
}

std::string Pane::switchWarning() const {
    if (state_ == State::Running && processRunning_)
        return named() + (firstAsk() ? " waits for your answer in this conversation. Leaving it "
                                       "stops the turn."
                                     : " is still working in this conversation. Leaving it stops "
                                       "the turn.");
    if (!pending_.text.empty()) return "Your message has not been sent yet. Leaving drops it.";
    return "";
}

void Pane::newConversation(std::vector<std::string> &send) {
    ++version_;
    ++activity_;
    if (usable() && !sessionId_.empty() && !used_ && !target_.asked && pending_.text.empty()) {
        clearRows();   // it is one already
        return;
    }
    leave(send);
    target_ = Target();
    if (usable()) {
        if (state_ == State::Starting) clearRows();
        if (client_->initialized()) askForSession(send);
        return;
    }
    clearRows();
    sessionId_.clear();
    savedTitle_.clear();
    folder_.clear();
    keptMode_.clear();
    used_ = false;
    if (!processRunning_) state_ = State::Idle;
    wake_ = true;
}

void Pane::openPast(const SavedSession &saved, std::vector<std::string> &send) {
    if (saved.empty()) return;
    const bool shown = saved.id == sessionId_ && !target_.asked;
    if (usable() && shown) return;
    ++version_;
    ++activity_;
    const AgentInfo *can = usable() ? capabilities() : nullptr;
    if (can && !can->loadSession && !can->resumeSession) {
        notice(named() + " cannot open its past conversations.", true);
        return;
    }
    leave(send);
    target_ = Target();
    target_.kind = shown ? Target::Kind::Continue : Target::Kind::Open;
    target_.saved = saved;
    if (!usable()) wake_ = true;
    else if (client_->initialized()) askForSession(send);
}

void Pane::askForSession(std::vector<std::string> &send) {
    const AgentInfo &can = client_->agent();
    const std::string cwd = target_.saved.cwd.empty() ? cwd_ : target_.saved.cwd;
    using Kind = Target::Kind;
    if (target_.kind != Kind::New && !can.loadSession && !can.resumeSession) {
        notice(named() + " cannot go back to " +
                   (target_.kind == Kind::Continue ? "the conversation above" : "that conversation") +
                   ", so this is a new one.",
               false);
        target_ = Target();
    }
    target_.resumed = target_.kind == Kind::Continue ? can.resumeSession : !can.loadSession;
    const std::string &id = target_.saved.id;
    send.push_back(target_.kind == Kind::New ? client_->newSession(cwd_)
                   : target_.resumed         ? client_->resumeSession(id, cwd)
                                             : client_->loadSession(id, cwd));
    target_.asked = true;
    target_.request = client_->lastRequest();
}

void Pane::sessionReady(const Event &e, std::vector<std::string> &send) {
    using Kind = Target::Kind;
    const Target was = target_;
    target_ = Target();
    // What was on show goes, but for a conversation that goes on (nothing is
    // replayed) or could not (the new one is below it).
    const bool goesOn = was.kind == Kind::Continue && was.resumed;
    if (!goesOn && (was.kind != Kind::New || !sessionId_.empty())) clearRows();
    ++shown_;
    sessionId_ = e.sessionId;
    folder_ = was.kind == Kind::New || was.saved.cwd.empty() ? cwd_ : was.saved.cwd;
    savedTitle_ = was.saved.title;
    used_ = was.kind != Kind::New;
    turnDone_ = false;
    picks_.clear();
    asked_ = Pick();
    const Conversation *c = conversation();
    state_ = c && c->running() ? State::Running : State::Ready;
    mode_ = c ? modeOf(*c) : "";
    turnTools_ = c ? c->tools().size() : 0;
    if (was.kind == Kind::Open && was.resumed)
        notice(named() + " does not send the earlier messages of this conversation, so they are "
                         "not shown.",
               false);
    // The mode: the last one picked for a new conversation, the one a
    // restart lost for the same one, the agent's own for a past one.
    const std::string want = was.kind == Kind::New        ? (readMode_ ? readMode_() : "")
                             : was.kind == Kind::Continue ? keptMode_
                                                          : "";
    keptMode_ = want == mode_ ? want : "";
    if (!want.empty() && want != mode_) {
        for (const Picker &p : pickers()) {
            if (!p.isMode) continue;
            if (p.choice(want)) {
                wantPick(p.id, want, false);
            } else {
                notice(named() + " no longer offers the mode used last, " + want +
                           ". This conversation starts in " + p.currentName + ".",
                       false);
            }
        }
    }
    for (std::string &line : sendPicks()) send.push_back(std::move(line));
    sendPending(send);
}

void Pane::sessionFailed(const Event &e, std::vector<std::string> &send) {
    using Kind = Target::Kind;
    const Target was = target_;
    target_.asked = false;
    if (state_ == State::Starting) {
        // Not signed in, it is tried again by the next start.
        if (was.kind == Kind::New || e.code == kAuthRequired || mentionsSignIn(e.message)) {
            sessionRefused(e.message, e.code);
            return;
        }
        // Gone, or refused: said, and a new conversation in its place. What
        // was typed was for the old one.
        dropPending("Not sent.");
        notice((was.kind == Kind::Continue ? "The conversation could not go on"
                                           : quoted(was.saved.title) + " could not be opened") +
                   because(e.message) + " This is a new conversation.",
               true);
        target_ = Target();
        askForSession(send);
        return;
    }
    target_ = Target();
    dropPending("Not sent.");
    notice((was.kind == Kind::New ? "A new conversation could not be started"
                                  : quoted(was.saved.title) + " could not be opened") +
               because(e.message),
           true);
}

// ---- past conversations

void Pane::listPast(std::vector<std::string> &send) {
    ++version_;
    ++activity_;
    past_ = PastList();
    past_.state = PastList::State::Loading;
    listPages_ = 0;
    listRequest_ = 0;
    if (!usable()) {
        wake_ = true;
        return;
    }
    if (!client_->initialized()) return;   // asked for then
    const AgentInfo &can = client_->agent();
    if (!can.listSessions || !(can.loadSession || can.resumeSession)) {
        past_.state = PastList::State::Unsupported;
        past_.message = named() + " does not offer its past conversations.";
        return;
    }
    send.push_back(client_->listSessions(cwd_));
    listRequest_ = client_->lastRequest();
}

void Pane::listed(std::vector<std::string> &send) {
    listRequest_ = 0;
    for (const SessionSummary &s : client_->listed()) {
        if (unused_.count(s.sessionId) || past_.sessions.size() >= kListMost) continue;
        bool known = false;
        for (const SessionSummary &o : past_.sessions) known = known || o.sessionId == s.sessionId;
        if (!known) past_.sessions.push_back(s);
    }
    if (!client_->listCursor().empty() && ++listPages_ < kListPages &&
        past_.sessions.size() < kListMost) {
        send.push_back(client_->listSessions(cwd_, client_->listCursor()));
        listRequest_ = client_->lastRequest();
        return;
    }
    std::stable_sort(past_.sessions.begin(), past_.sessions.end(),
                     [](const SessionSummary &a, const SessionSummary &b) {
                         return a.updatedAt > b.updatedAt;
                     });
    past_.state = PastList::State::Ready;
    if (past_.sessions.empty()) past_.message = "No past conversations in this folder.";
}

// ---- the mode and the other pickers

std::string Pane::wantedOf(const std::string &pickerId) const {
    for (const Pick &p : picks_)
        if (p.id == pickerId) return p.value;
    return asked_.id == pickerId ? asked_.value : "";
}

std::vector<Picker> Pane::pickers() const {
    const Conversation *c = conversation();
    if (!c || !processRunning_) return {};
    std::vector<Picker> out = pickersOf(*c);
    for (Picker &p : out) {
        if (p.isMode) {
            p.actedUnasked = unasked_;
            const AntigravityGrants::Forecast f = forecast();
            if (f.unasked) {
                for (const Choice &c : p.choices)
                    if (modeAsks(c) && (f.everyMode || c.id == AntigravityGrants::kReviewMode))
                        p.foreseenUnasked.push_back(c.id);
                p.foreseenWhy = f.reason;
            }
            const Choice *on = p.choice(p.current);
            auto among = [&](const std::vector<std::string> &ids) {
                return on && std::find(ids.begin(), ids.end(), on->id) != ids.end();
            };
            p.seenUnasked = among(unasked_) && modeAsks(*on);
            p.foreseen = among(p.foreseenUnasked);
            p.standsOut = p.standsOut || p.seenUnasked || p.foreseen;
        }
        const std::string want = wantedOf(p.id);
        if (want.empty() || want == p.current) continue;
        p.wantedName = p.nameOf(want);
        const Choice *w = p.choice(want);
        if (p.isMode && w && !p.asks(*w)) p.standsOut = true;
    }
    return out;
}

void Pane::setGrants(const EditGrants &grants,
                     std::function<std::string(const std::string &)> resolve) {
    resolve_ = std::move(resolve);
    forecastFor_.clear();
    if (grants == grants_) return;
    grants_ = grants;
    ++version_;
}

AntigravityGrants::Forecast Pane::forecast() const {
    if (!grants_.known) return {};
    const std::string &f = folder();
    if (f.empty()) return {};
    if (forecastFor_ != f) {
        AntigravityGrants::Inputs in;
        in.folder = resolve_ ? resolve_(f) : f;
        if (in.folder.empty()) in.folder = f;
        in.tempDir = grants_.tempDir;
        in.home = grants_.home;
        in.rules = grants_.rules;
        in.agentName = agent_.name.empty() ? "Antigravity" : agent_.name;
        forecast_ = AntigravityGrants::foresee(in);
        forecastFor_ = f;
    }
    return forecast_;
}

void Pane::wantPick(const std::string &id, const std::string &value, bool byUser) {
    for (size_t i = picks_.size(); i-- > 0;)
        if (picks_[i].id == id) picks_.erase(picks_.begin() + (std::ptrdiff_t)i);
    if (asked_.id == id && asked_.value == value) {
        asked_.byUser = asked_.byUser || byUser;
        return;
    }
    Pick p;
    p.id = id;
    p.value = value;
    p.byUser = byUser;
    picks_.push_back(p);
}

bool Pane::pick(const std::string &pickerId, const std::string &value,
                std::vector<std::string> &send) {
    if (!usable() || target_.asked) return false;
    for (const Picker &p : pickers()) {
        if (p.id != pickerId || !p.choice(value)) continue;
        if (p.isMode && p.current == value && wantedOf(p.id).empty()) {
            keptMode_ = value;   // on already, and now the user's own choice
            if (writeMode_) writeMode_(value);
            return true;
        }
        wantPick(p.id, value, true);
        for (std::string &line : sendPicks()) send.push_back(std::move(line));
        ++version_;
        ++activity_;
        return true;
    }
    return false;
}

bool Pane::cycleMode() {
    if (!usable() || target_.asked) return false;
    for (const Picker &p : pickers()) {
        if (!p.isMode || p.choices.size() < 2) continue;
        const std::string want = wantedOf(p.id);
        wantPick(p.id, nextValue(p, want.empty() ? p.current : want), true);
        ++version_;
        ++activity_;
        return true;
    }
    return false;
}

std::vector<std::string> Pane::sendPicks() {
    std::vector<std::string> out;
    // One at a time: the answers then say in turn what is on.
    while (usable() && asked_.id.empty() && !picks_.empty() && !target_.asked) {
        const Pick next = picks_.front();
        picks_.erase(picks_.begin());
        ++version_;
        for (const Picker &p : pickersOf(*conversation())) {
            if (p.id != next.id || p.current == next.value || !p.choice(next.value)) continue;
            out.push_back(p.fromModes ? client_->setMode(sessionId_, next.value)
                                      : client_->setConfigOption(sessionId_, p.id, next.value));
            asked_ = next;
            asked_.request = client_->lastRequest();
        }
    }
    return out;
}

// The agent said which mode is on. One nobody here asked for is said in the
// conversation: the user may be looking away from the picker.
void Pane::modeMoved() {
    const Conversation *c = conversation();
    if (!c) return;
    const std::string now = modeOf(*c);
    if (now == mode_) return;
    const bool first = mode_.empty();
    mode_ = now;
    for (const Picker &p : pickers()) {
        if (!p.isMode || first || (asked_.id == p.id && asked_.value == now)) continue;
        keptMode_.clear();
        const Choice *on = p.choice(now);
        notice(named() + " changed the mode to " + p.currentName + ".", !on || !asks(*on));
    }
}

bool Pane::asks(const Choice &mode) const {
    return std::find(unasked_.begin(), unasked_.end(), mode.id) == unasked_.end() &&
           modeAsks(mode);
}

namespace {

// `path` inside `folder` (both absolute; /private/var and /var are one).
bool inFolder(std::string path, std::string folder) {
    auto plain = [](std::string &p) {
        if (p.rfind("/private/", 0) == 0) p = p.substr(8);
        while (p.size() > 1 && p.back() == '/') p.pop_back();
    };
    if (path.empty() || folder.empty()) return false;
    if (path[0] != '/') return true;   // relative: from the folder
    plain(path);
    plain(folder);
    return path.size() > folder.size() && path.compare(0, folder.size(), folder) == 0 &&
           path[folder.size()] == '/' && path.find("/../") == std::string::npos;
}

}  // namespace

void Pane::judgeTools() {
    // Only a turn of ours: a history replayed by session/load is not judged.
    const Conversation *c = conversation();
    if (!c || !c->running()) return;
    const std::vector<ToolCall> &tools = c->tools();
    for (size_t i = turnTools_; i < tools.size(); ++i) {
        const ToolCall &t = tools[i];
        if (!t.finished() || !judgedCalls_.insert(t.id).second) continue;
        if (t.status != ToolStatus::Completed || askedCalls_.count(t.id)) continue;
        const char *verb = t.kind == ToolKind::Edit     ? "edited"
                           : t.kind == ToolKind::Delete ? "deleted"
                           : t.kind == ToolKind::Move   ? "moved"
                                                        : nullptr;
        if (!verb) continue;
        // Its files: the changes' and the locations'. None named: counted.
        std::vector<std::string> files;
        for (const ToolContent &k : t.content)
            if (k.type == ToolContent::Type::Diff) files.push_back(k.diff.path);
        for (const Location &l : t.locations) files.push_back(l.path);
        // A file in the folder; else one the agent's temp grant covers
        // (agy writes there unasked wherever the folder is), but not in its
        // own data folder, where Plan writes its plan unasked.
        std::string inside, granted;
        for (const std::string &f : files) {
            if (inside.empty() && inFolder(f, folder())) inside = f;
            else if (granted.empty() && grants_.known && !grants_.tempDir.empty() &&
                     AntigravityGrants::within(f, grants_.tempDir) &&
                     !(!grants_.ownDir.empty() && AntigravityGrants::within(f, grants_.ownDir)))
                granted = f;
        }
        if (inside.empty()) inside = granted;
        if (!files.empty() && inside.empty()) continue;
        for (const Picker &p : pickersOf(*c)) {
            const Choice *on = p.isMode ? p.choice(p.current) : nullptr;
            if (!on || !asks(*on)) continue;
            unasked_.push_back(on->id);
            notice(named() + " " + verb + " " +
                       (inside.empty() ? std::string("a file") : shownPath(inside, folder())) +
                       " without asking you. In " + p.currentName +
                       " mode it does not ask before every edit, so the mode is marked.",
                   true);
        }
    }
}

void Pane::pickAnswered(bool ok, const std::string &message, std::vector<std::string> &send) {
    modeMoved();
    const Pick was = asked_;
    asked_ = Pick();
    for (const Picker &p : pickers()) {
        if (p.id != was.id) continue;
        if (ok && p.current == was.value) {
            if (!p.isMode) break;
            keptMode_ = was.value;
            if (was.byUser && writeMode_) writeMode_(was.value);
        } else if (!ok || p.isMode) {
            notice((p.isMode ? "The mode" : p.name) + " could not be changed to " +
                       p.nameOf(was.value) + because(message) +
                       (p.isMode ? " It is still " + p.currentName + "." : ""),
                   true);
            picks_.clear();
            dropPending("Not sent.");
        }
    }
    for (std::string &line : sendPicks()) send.push_back(std::move(line));
    sendPending(send);
}

PaneNews Pane::news() const {
    if (firstAsk()) return PaneNews::Waiting;
    if (state_ == State::Running && processRunning_) return PaneNews::Working;
    return turnDone_ ? PaneNews::Done : PaneNews::None;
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
    *out = makeAsk(*p, idOf(*p), agent_.name, folder());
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
    ++activity_;
    // No turn to wait for (a request outside one): the reason goes now.
    if (!denial_.empty() && state_ == State::Ready) {
        const std::string text = std::move(denial_);
        denial_.clear();
        submit(text, send);
    }
    return true;
}

std::string Pane::status() const {
    const std::string &name = named();
    const std::string &program = agent_.program.empty() ? name : agent_.program;
    if (switching() && target_.kind == Target::Kind::Open)
        return "Opening " + (target_.saved.title.empty() ? "the conversation"
                                                         : quoted(target_.saved.title)) + "…";
    if (switching() && state_ != State::Starting) return "Starting a new conversation…";
    switch (state_) {
    case State::Idle:
        if (target_.kind == Target::Kind::Open && !wake_)
            return "Click in the box, or send a message, to open this conversation again.";
        return "";
    case State::Ready:
        return "";
    case State::Starting:
        return "Starting " + program + "…";
    case State::Running:
        if (firstAsk()) return name + " waits for your answer.";
        return name + " is working…";
    case State::Stopped:
        return name + " stopped. Send a message to start it again.";
    case State::Resting:
        return name + " was stopped after " + idleSpan(restMinutes_) +
               " with nothing to do, to save memory. Your next message starts it again, and "
               "the conversation goes on.";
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
    if (c) return c->title().empty() ? savedTitle_ : c->title();
    return target_.kind == Target::Kind::New ? "" : target_.saved.title;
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

// The rows but the prompts not sent yet. An entry's key is its session's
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
        i.key = ((uint64_t)shown_ << 32) | (k << 1);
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
    if (!pending_.text.empty()) {
        std::string why = "waiting for " + (agent_.name.empty() ? "the agent" : agent_.name) +
                          " to start";
        if (switching() && state_ != State::Starting) why = "waiting for the conversation to open";
        else if (state_ == State::Ready) why = "waiting for the setting below to change";
        add(pendingRow_, pending_, why, ~(uint64_t)0);
    }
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
        const ToolRow line = toolRow(*t, folder(), r.toolState);
        r.state = line.word;
        r.problem = line.problem;
    } else if (item.entry) {
        r.text = item.entry->text;
        for (const Attached &a : item.entry->attachments) r.chips.push_back(chipOf(a, folder()));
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

// ---- stopping an idle agent

IdleVerdict idleVerdict(const IdleCheck &c) {
    IdleVerdict v;
    if (!(c.minutes > 0)) return v;   // never (a NaN too)
    const double limit = c.minutes * 60;
    if (c.idleSeconds < limit) {
        v.checkAfter = limit - std::max(0.0, c.idleSeconds);
        return v;
    }
    if (!c.canRest || c.draft) {
        v.checkAfter = std::min(kIdleBusyRecheck, limit);
        return v;
    }
    v.stop = true;
    return v;
}

std::string idleSpan(double minutes) {
    if (!(minutes > 0)) return "a while";
    if (minutes < 1) {
        const long seconds = std::max(1L, std::lround(minutes * 60));
        return seconds == 1 ? "a second" : std::to_string(seconds) + " seconds";
    }
    if (minutes < 120) {
        const long m = std::lround(minutes);
        return m == 1 ? "a minute" : std::to_string(m) + " minutes";
    }
    const long h = std::lround(minutes / 60);
    return h == 1 ? "an hour" : std::to_string(h) + " hours";
}

}  // namespace Acp
