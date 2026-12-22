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
// Not here yet (linux/PARITY.md, the pane's part 2): the idle stop, the
// forecast of where the agent writes without asking, modes and models, and
// past conversations.
#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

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
    // A prompt; false when the pane would not take it (a turn runs).
    bool submit(const std::string& text);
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

    std::string folder_;
    std::function<const Settings&()> settings_;
    std::unique_ptr<Acp::Pane> pane_;
    std::shared_ptr<AcpProcess> process_;
    int pid_ = 0;
    bool closed_ = false;
    std::string launchLine_;
};
