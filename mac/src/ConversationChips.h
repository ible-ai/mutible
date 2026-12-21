// ConversationChips.h — Objective-C++. What goes with the next message of
// the Antigravity Conversation pane, over its box: a row of chips
// (AcpContext.h's Chip), each with an icon, a file's name and lines, what is
// to be known of it ("unsaved"), and a button that takes it off. They wrap,
// and scroll when there are more than fit. A click on one opens its file at
// its lines. Under them, a line when something could not be attached.
#import <Cocoa/Cocoa.h>

#include "AcpContext.h"

#include <vector>

NS_ASSUME_NONNULL_BEGIN

@interface MCConversationChipsView : NSView

- (void)showChips:(const std::vector<Acp::Chip> &)chips;
@property(nonatomic, copy, nullable) void (^onRemove)(uint64_t chip);
@property(nonatomic, copy, nullable) void (^onOpen)(uint64_t chip);
@property(nonatomic, copy) NSString *message;   // "" for none
- (void)setTextColor:(NSColor *)text;
// Its height at that width, 0 with nothing to show.
- (CGFloat)heightForWidth:(CGFloat)width most:(CGFloat)most;

// For the GUI checks: each chip's words ("total.py:5-6 (unsaved)") and
// tooltip, its buttons, and the message's label.
@property(nonatomic, readonly) NSArray<NSString *> *words;
@property(nonatomic, readonly) NSArray<NSString *> *tips;
@property(nonatomic, readonly) NSArray<NSButton *> *openButtons, *removeButtons;
@property(nonatomic, readonly) NSTextField *messageLabel;

@end

// A chip's icon, here and in the conversation (ConversationTranscript.mm).
NSArray<NSString *> *MCConversationChipSymbols(Acp::Attachment::Kind kind);

NS_ASSUME_NONNULL_END
