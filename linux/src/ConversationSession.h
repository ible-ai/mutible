// ConversationSession.h — a window's agent conversation over the Agent
// Client Protocol (the Antigravity Conversation pane, ConversationPane.h;
// the Mac's MCConversationSession, mac/src/ConversationSession.mm): the
// agent's process (AcpProcess.h) and the core's Acp::Pane, which decides
// everything else (src/AcpPane.h). One per window, made when the pane is
// first opened; the process starts then, and again with the next prompt
// after it ended or was stopped, and is stopped when the window closes.
//
// The line comes from the settings at each start, never from a name written
// here: Acp::launchLine(agent.harness's kind, agent.command), so an
// employer's build of agy under another name is what runs, as `<program>
// acp`, with `--sandbox` (AgentHarness::acpSandboxArguments) while
// agent.conversation-sandbox is on. A harness with no ACP server (Claude
// Code) leaves the pane saying it needs agent.harness = antigravity.
//
// The idle stop (agent.conversation-idle-minutes, Acp::idleVerdict): once
// the pane has had nothing to do for that long, and no message is being
// written in its box (`hasDraft`), the process is stopped to save its
// memory; the conversation stays, and the next message starts the agent
// again and goes on with it. The clock (CLOCK_BOOTTIME, so a suspend counts)
// starts again whenever the pane's `activity` moves or the user types in the
// box (`noteUse`); a settings change looks again at once (settingsChanged).
//
// Where the agent writes without asking (Acp::Pane::setGrants,
// AntigravityGrants.h): for Antigravity, each start gives the pane the temp
// folder that process gets (AcpProcess::temporaryFolder) and the rules of
// agy's settings.json (AntigravitySettingsWatch.h, read again then), and a
// change to that file gives them again, so Default is marked up front in a
// folder where it will edit without asking. Nothing about agy's start or
// settings is changed to make it ask.
//
// The mode last picked is remembered by agent (Acp::Pane::setModeMemory),
// in $XDG_STATE_HOME/mutible/conversation-modes.json, keyed by the
// harness's name, as the Mac keeps it in its defaults.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include <glib.h>

#include "AcpPane.h"

class AcpProcess;
class Settings;

class ConversationSession {
public:
    // `folder`: the conversation's working folder (the window's);
    // `settings` gives the settings as they are now.
    ConversationSession(const std::string& folder, std::function<const Settings&()> settings);
    ~ConversationSession();
    ConversationSession(const ConversationSession&) = delete;
    ConversationSession& operator=(const ConversationSession&) = delete;

    const Acp::Pane& model() const { return *pane_; }
    // After every change to it (as often as lines come: the pane coalesces
    // its drawing).
    std::function<void()> onChange;

    // Starts the agent unless one runs (the settings read now).
    void start();
    // Stops the agent (the header's Stop <name>): the conversation stays,
    // and the next prompt starts it again.
    void stop();
    // A prompt, with what goes with it (ConversationContext.h); false when
    // the pane would not take it (blank, or a turn runs).
    bool submit(const std::string& text, const std::vector<Acp::Attachment>& chips = {});
    // Brings a prompt's chips up to their files' text as it goes
    // (Acp::Pane::setLook).
    void setLook(std::function<void(std::vector<Acp::Attachment>&)> look);

    // ---- which conversation (Acp::Pane's rules, AcpPane.h)
    // The one the window had open, before anything starts; the agent starts
    // with wake (the box taking the keyboard), or with a prompt.
    void restore(const Acp::SavedSession& saved);
    void wake();
    // Both stop what the conversation on show does: the caller asks first
    // when the model's switchWarning says something. They start the agent
    // when none runs.
    void newConversation();
    void open(const Acp::SavedSession& saved);
    // The folder's past conversations: the model's `past` says how it went.
    void listPast();
    // The folder of new conversations and of listPast: the window's now.
    const std::string& folder() const { return folder_; }
    void setFolder(const std::string& folder);

    // ---- the mode and the other pickers
    void pick(const std::string& pickerId, const std::string& value);
    // Shift+Tab: the next mode, asked for a moment (0.35 s) after the last
    // press, so the ones gone past are not turned on. False when there is
    // no other.
    bool cycleMode();

    // Whether the box holds a message not sent (words, or chips the user
    // added): the agent is not stopped for being idle while it does.
    std::function<bool()> hasDraft;
    // The user did something in the pane the model does not see (typed in
    // the box): the idle clock starts again.
    void noteUse();
    // agent.conversation-idle-minutes may have changed.
    void settingsChanged();
    // The user's press on a permission request's option.
    bool answer(uint64_t askId, const std::string& optionId, const std::string& reason);
    // Stops the running turn (session/cancel), separate from stopping the
    // agent.
    void cancel();
    // The window is closing: the agent is stopped and kept until it has
    // exited, so it is reaped; nothing more is told.
    void close();

    bool processRunning() const;
    int pid() const;   // the agent's, or the last one's; 0 before any
    const std::string& launchLine() const { return launchLine_; }

private:
    void changed();
    void send(const std::vector<std::string>& lines);
    void went(const std::vector<std::string>& lines);   // written, a process if wanted, a redraw
    void startIfNeeded();
    void stopProcess();
    void line(AcpProcess* p, const std::string& text);
    void exited(AcpProcess* p, int status, const std::string& tail);
    void idleCheck();
    void disarmIdle();
    void giveGrants();
    void sendPicks();
    static gboolean idleFired(gpointer self);
    static gboolean picksFired(gpointer self);

    std::string folder_;
    std::function<const Settings&()> settings_;
    std::unique_ptr<Acp::Pane> pane_;
    std::shared_ptr<AcpProcess> process_;
    int pid_ = 0;
    bool closed_ = false;
    std::string launchLine_;
    std::function<void(std::vector<Acp::Attachment>&)> look_;
    // The idle stop.
    double lastUse_ = 0;
    uint64_t seenActivity_ = 0;
    guint idleTimer_ = 0;
    guint picksTimer_ = 0;
    // Where it writes without asking.
    bool grantsKnown_ = false;
    std::string tempFolder_;
    int watchListener_ = 0;
};
