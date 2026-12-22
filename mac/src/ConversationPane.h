// ConversationPane.h — Objective-C++. The Antigravity Conversation pane
// (View > Antigravity Conversation, Control+Command+I, VS Code's Open Chat
// key): a conversation with the agent over the Agent Client Protocol,
// beside the editor in the browser pane's place, so the editor stays free
// for what the agent touches. EditorController+Conversation.mm puts it
// there; MCConversationSession (ConversationSession.h) holds the process
// and the core's Acp::Pane, which says what to draw.
//
// Top to bottom: a header (the agent's name, the conversation's title, how
// full its context is, Start while the agent does not run, and a menu: New
// Conversation, Open Past Conversation…, and Stop Antigravity while it does;
// "Stop" by the box is the turn's), a status
// line when there is something to say (starting, working, not installed,
// not signed in, waiting for an answer), the conversation
// (ConversationTranscript.h: the user's prompts in tinted boxes, the
// agent's messages as Markdown, one line per thought and per tool call,
// which a click opens, and notices such as "Stopped."), the agent's plan as
// a checklist when it sends one (ConversationPlan.h), what goes with the next
// message as chips (ConversationContext.h; "@" and "/" in the box list files
// and the agent's commands over it), and the composer: a box that grows to
// ten lines, Return sends, Shift or Option+Return adds a line, Esc clears
// it; while a turn runs, Send is Stop, which cancels the turn), and under it
// the mode and the other pickers (ConversationModes.h), Shift+Tab in the box
// going to the next mode. A conversation the window had open before a
// restart is opened again when its box gets the keyboard. Drawing follows the agent at most every 80 ms, as the inline
// agent's bar does, and less often when a draw takes long. While a
// permission request waits, its bar (ConversationAskBar.h) takes the
// composer's place and the plan's, over the pickers, so the mode stays on
// show; what was typed there stays.
#import <Cocoa/Cocoa.h>

@class MCContextMeterView, MCConversationAskBar, MCConversationContext, MCConversationModesView,
    MCConversationPlanView,
    MCConversationSession, MCConversationTranscript;

NS_ASSUME_NONNULL_BEGIN

@interface MCConversationPane : NSView <NSTextViewDelegate>

// The session it draws and drives; set once, by the window.
@property(nonatomic, weak, nullable) MCConversationSession *session;
// The next message's chips, set once by the window (its `pane`).
@property(nonatomic, strong, nullable) MCConversationContext *context;
// The session changed: draws again, at most every 80 ms.
- (void)sessionChanged;
// Draws now (the checks, and showing the pane).
- (void)redraw;
// The permission request's bar, set once by the window, and whether it is
// in the composer's place. The keyboard goes with the place: from the
// composer to the bar, and from the bar to the composer, never from
// anywhere else.
@property(nonatomic, strong, nullable) MCConversationAskBar *askBar;
@property(nonatomic) BOOL asking;
// The keyboard to the composer, or to the bar in its place.
- (void)focusComposer;
// Whether the keyboard is in the pane (the composer, the conversation, a button).
- (BOOL)hasKeyboard;
// The box holds a message not sent: words, or chips the user added (the
// editor's selection's own chip is not one). The agent is not stopped for
// being idle meanwhile (ConversationSession.h).
- (BOOL)hasDraft;
- (void)setBackground:(NSColor *)background text:(NSColor *)text field:(NSColor *)field;

// For the GUI checks.
@property(nonatomic, readonly) NSTextView *composer;
@property(nonatomic, readonly) MCConversationTranscript *transcript;
@property(nonatomic, readonly) MCConversationPlanView *planView;
@property(nonatomic, readonly) MCContextMeterView *meterView;
@property(nonatomic, readonly) NSButton *sendButton;    // Send, or Stop while a turn runs
@property(nonatomic, readonly) NSButton *agentButton;   // Start, while the agent does not run
@property(nonatomic, readonly) NSButton *menuButton;    // the conversation's menu
@property(nonatomic, readonly) MCConversationModesView *modesView;
- (NSMenu *)agentMenu;
@property(nonatomic, readonly) NSTextField *statusLabel;
@property(nonatomic, readonly) NSTextField *titleLabel;
// Send's press: the composer's text to the session (cleared when taken),
// or Stop.
- (void)sendPressed:(nullable id)sender;
// Starts the agent, or stops it when it runs.
- (void)agentPressed:(nullable id)sender;

@end

// View > Antigravity Conversation's item, validated: its title, and whether
// it is on. The pane needs a harness with an ACP server (Antigravity); with
// Claude Code the item says it needs agent.harness = antigravity and is off.
BOOL MCConversationValidateMenuItem(NSMenuItem *item);
// Whether the harness set now has an ACP server for the pane.
BOOL MCConversationAvailable(void);

NS_ASSUME_NONNULL_END
