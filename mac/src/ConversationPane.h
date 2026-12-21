// ConversationPane.h — Objective-C++. The Antigravity Conversation pane
// (View > Antigravity Conversation, Control+Command+I, VS Code's Open Chat
// key): a conversation with the agent over the Agent Client Protocol,
// beside the editor in the browser pane's place, so the editor stays free
// for what the agent touches. EditorController+Conversation.mm puts it
// there; MCConversationSession (ConversationSession.h) holds the process
// and the core's Acp::Pane, which says what to draw.
//
// Top to bottom: a header (the agent's name, the conversation's title, and
// Start or Stop for the agent itself), a status line when there is
// something to say (starting, working, not installed, not signed in,
// waiting for an answer), the conversation as plain text
// (the user's prompts, the agent's messages, one line per tool call with
// its state, notices such as "Stopped."), and the composer: a box that
// grows to ten lines, Return sends, Shift or Option+Return adds a line, Esc
// clears it; while a turn runs, Send is Stop, which cancels the turn.
// Drawing follows the agent at most every 80 ms, as the inline agent's bar
// does. While a permission request waits, its bar (ConversationAskBar.h)
// takes the composer's place; what was typed there stays. Markdown,
// thoughts and attachments come in later PRs
// (.grades/agy-editor-connection.md, "Phase 2 plan (option A)").
#import <Cocoa/Cocoa.h>

@class MCConversationAskBar, MCConversationSession;

NS_ASSUME_NONNULL_BEGIN

@interface MCConversationPane : NSView <NSTextViewDelegate>

// The session it draws and drives; set once, by the window.
@property(nonatomic, weak, nullable) MCConversationSession *session;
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
- (void)setBackground:(NSColor *)background text:(NSColor *)text field:(NSColor *)field;

// For the GUI checks.
@property(nonatomic, readonly) NSTextView *composer;
@property(nonatomic, readonly) NSTextView *transcript;
@property(nonatomic, readonly) NSButton *sendButton;    // Send, or Stop while a turn runs
@property(nonatomic, readonly) NSButton *agentButton;   // Start or Stop the agent
@property(nonatomic, readonly) NSTextField *statusLabel;
@property(nonatomic, readonly) NSTextField *titleLabel;
// Send's press: the composer's text to the session (cleared when taken),
// or Stop.
- (void)sendPressed:(nullable id)sender;
- (void)agentPressed:(nullable id)sender;

@end

// View > Antigravity Conversation's item, validated: its title, and whether
// it is on. The pane needs a harness with an ACP server (Antigravity); with
// Claude Code the item says it needs agent.harness = antigravity and is off.
BOOL MCConversationValidateMenuItem(NSMenuItem *item);

NS_ASSUME_NONNULL_END
