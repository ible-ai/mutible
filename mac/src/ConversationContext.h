// ConversationContext.h — Objective-C++. What the next message of the
// Antigravity Conversation pane carries besides its words: the chips over
// its box (ConversationChips.h) and how they come there. The core
// (AcpContext.h) says what a chip is, what it says and what is sent for it;
// this follows the editor's selection, reads files' text through the window
// (MCConversationContextHost), takes drops and pastes, and runs the list
// under "@" and "/" (ConversationPicker.h).
//
// Nothing goes that is not on show as a chip: submit: brings the chips up
// to date, shows them, and sends those.
#import <Cocoa/Cocoa.h>

#include "AcpContext.h"

@class MCConversationChipsView, MCConversationPane, MCConversationPicker, MCConversationSession;

NS_ASSUME_NONNULL_BEGIN

// The window's part (EditorController+Conversation.mm).
@protocol MCConversationContextHost <NSObject>
// The active editor's selection, path "" when nothing on show has text.
- (Acp::Draft::Selection)conversationSelection;
// A file chip's text now: the unsaved text of any window's tab, else, for a
// chip with lines, the saved text. Not read when neither is needed.
- (Acp::FileText)conversationTextOf:(const Acp::Attachment &)a;
// The folder "@" lists, nil in a window with none (or over SSH).
- (nullable NSString *)conversationListsFolder;
- (NSArray<NSString *> *)recentTabPaths;
- (void)openConversationLink:(const Acp::LinkTarget &)target;
@end

@interface MCConversationContext : NSObject

- (instancetype)initWithSession:(MCConversationSession *)session
                           host:(id<MCConversationContextHost>)host;
- (instancetype)init NS_UNAVAILABLE;

@property(nonatomic, weak, nullable) MCConversationPane *pane;   // sets itself on it
@property(nonatomic, readonly) MCConversationChipsView *chipsView;
@property(nonatomic, readonly) MCConversationPicker *picker;     // hidden when there is no list

// ---- from the window
// The selection, or which file is on show, may have changed: the chip
// follows now, and files' texts a moment later.
- (void)editorChanged;
// The user's own: Option+K (lines 0 for the whole file), a file or folder.
- (void)addFile:(NSString *)path first:(int)first last:(int)last;
- (void)sessionChanged;   // the agent may have said what it takes

// ---- from the pane
// The message with the chips on show. NO when it was refused.
- (BOOL)submit:(NSString *)text;
// The user added chips of their own (a file, lines, a picture) that have
// not gone yet.
@property(nonatomic, readonly) BOOL hasOwnChips;
// The box's text or caret changed (`typed`: the text did); its keys, before
// the box has them.
- (void)composerChanged:(BOOL)typed;
- (BOOL)takesCommand:(SEL)command;
- (void)composerLeft;   // the keyboard went elsewhere
// Files or a picture on a pasteboard; NO when it has none for us. A paste
// takes text first, a drop a picture.
+ (BOOL)canTake:(NSPasteboard *)pb dropped:(BOOL)dropped;
- (BOOL)take:(NSPasteboard *)pb dropped:(BOOL)dropped;
- (void)setBackground:(NSColor *)background text:(NSColor *)text;

@end

NS_ASSUME_NONNULL_END
