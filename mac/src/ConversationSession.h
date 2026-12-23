// ConversationSession.h — Objective-C++. A window's agent conversation over
// the Agent Client Protocol (the Antigravity Conversation pane,
// ConversationPane.h): the agent's process (MCAcpProcess) and the core's
// Acp::Pane, which decides everything else (AcpPane.h). One per window, made
// when the pane is first opened; the process starts then, and again with
// the next prompt after it ended or was stopped, and is stopped when the
// window closes.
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
// again and goes on with it. The clock starts again whenever the pane's
// `activity` moves or the user types in the box (`noteUse`). The check is
// a dispatch_after held weakly with a token, as language servers' is
// (Lsp+Idle.mm), and a settings change looks again at once.
//
// Where the agent writes without asking (Acp::Pane::setGrants,
// AntigravityGrants.h): for Antigravity, each start gives the pane the temp
// folder that process gets (MCAcpProcess temporaryFolder) and the rules of
// agy's settings.json (MCAntigravitySettingsWatch, read again then), and a
// change to that file gives them again, so Default is marked up front in a
// folder where it will edit without asking. Nothing about agy's start or
// settings is changed to make it ask.
#import <Foundation/Foundation.h>

#include "AcpPane.h"

NS_ASSUME_NONNULL_BEGIN

@interface MCConversationSession : NSObject

// `folder`: the conversation's working folder (the window's).
- (instancetype)initWithFolder:(NSString *)folder;
- (instancetype)init NS_UNAVAILABLE;

// The model the pane draws. Valid while the session lives.
- (const Acp::Pane &)model;
// After every change to it, on the main thread (as often as lines come:
// the pane coalesces its drawing).
@property(nonatomic, copy, nullable) void (^onChange)(void);

// Starts the agent unless one runs (the settings read now).
- (void)start;
// Stops it (closing its input, then SIGTERM, then SIGKILL): the user's Stop.
- (void)stop;
// A prompt: sent now, or when the agent it starts (if none runs) is ready.
// NO when refused (blank, or a turn running).
- (BOOL)submit:(NSString *)text;
- (BOOL)submit:(NSString *)text chips:(const std::vector<Acp::Attachment> &)chips;
// Brings a prompt's chips up to their files' text as it goes, on the main
// thread (Acp::Pane::setLook).
@property(nonatomic, copy, nullable) void (^look)(std::vector<Acp::Attachment> &chips);
// The user's press on an option of the permission request with that number
// (Acp::Pane::answer). NO, and nothing sent, when it is not the one waiting
// any more. `reason`, with a denial, is the next prompt.
- (BOOL)answer:(uint64_t)ask option:(const std::string &)optionId reason:(NSString *)reason;
// ---- which conversation (Acp::Pane's rules, AcpPane.h)
// The one the window had open, before anything starts; the agent starts
// with wake, or with a prompt.
- (void)restore:(const Acp::SavedSession &)saved;
- (void)wake;
// Both stop what the conversation on show does: ask first when the model's
// switchWarning says something. They start the agent when none runs.
- (void)newConversation;
// The folder of new conversations and of listPast: the window's now.
@property(nonatomic, copy) NSString *folder;
- (void)open:(const Acp::SavedSession &)saved;
// The folder's past conversations: the model's `past` says how it went.
- (void)listPast;

// ---- the mode and the other pickers
- (void)pick:(const std::string &)pickerId value:(const std::string &)value;
// Shift+Tab: the next mode, asked for a moment after the last press, so the
// ones gone past are not turned on.
- (BOOL)cycleMode;

// Whether the box holds a message not sent (words, or chips the user
// added): the agent is not stopped for being idle while it does.
@property(nonatomic, copy, nullable) BOOL (^hasDraft)(void);
// The user did something in the pane the model does not see (typed in the
// box): the idle clock starts again.
- (void)noteUse;

// Stops the running turn (session/cancel), or takes back a waiting prompt.
- (void)cancel;
// The window is closing: the agent is stopped and nothing more is said.
- (void)close;

// For the GUI checks: the process's id (0 when none has started) and
// whether it runs (a process whose exit has not been handled yet counts:
// the pane shows Start and why at once).
@property(nonatomic, readonly) pid_t pid;
@property(nonatomic, readonly) BOOL processRunning;
// The shell line the last start ran, "" before any.
@property(nonatomic, readonly, copy) NSString *launchLine;

@end

NS_ASSUME_NONNULL_END
