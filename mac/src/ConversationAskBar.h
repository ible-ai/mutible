// ConversationAskBar.h — Objective-C++. The bar that takes the composer's
// place in the Antigravity Conversation pane while a permission request
// waits: what the agent wants to do, all of the command, the arguments or
// the change when it cannot be shown in its file (in a box that scrolls,
// never cut), an unsaved file's warning, a field for a denial's reason, and
// a button per option the agent offered, with the keys on the two that have
// one. Everything it says is the core's (Acp::AskText, AcpAsk.h); what a
// press does is MCConversationAsk's (ConversationAsk.h).
//
// The keyboard: the bar can hold it (it takes it over from the composer it
// covers, never from anywhere else), and so can its reason field, where
// Return denies with the reason typed and Command+Delete deletes it.
#import <Cocoa/Cocoa.h>

#include "AcpAsk.h"

NS_ASSUME_NONNULL_BEGIN

@interface MCConversationAskBar : NSView <NSTextFieldDelegate>

// What to show. `isEdit` colors the code's "- " and "+ " lines.
- (void)showText:(const Acp::AskText &)text isEdit:(BOOL)isEdit agent:(NSString *)agent;
// Whether the buttons that allow, and those that deny, take a press.
@property(nonatomic) BOOL canAllow, canDeny;
// A button's words with its key ("Allow  ⌘⏎"), as the bar has them now.
- (NSString *)titleOf:(const Acp::AskButton &)button;
// "1 more request waits."; "" for none.
@property(nonatomic, copy) NSString *more;
// A line about the last press ("a.py was not saved, so nothing was
// allowed."); "" for none.
@property(nonatomic, copy) NSString *note;
// Show Change is offered (the change is, or can be, in the comparison tab).
@property(nonatomic) BOOL offersChange;
// The reason typed so far; cleared with "".
@property(nonatomic, copy) NSString *reason;
@property(nonatomic, readonly) BOOL hasReason;   // not blank

@property(nonatomic, copy, nullable) void (^onOption)(const std::string &optionId);
@property(nonatomic, copy, nullable) void (^onReasonReturn)(void);
@property(nonatomic, copy, nullable) void (^onReasonChange)(void);
@property(nonatomic, copy, nullable) void (^onShowChange)(void);
@property(nonatomic, copy, nullable) void (^onStop)(void);
// Its height would be another (the pane lays out again).
@property(nonatomic, copy, nullable) void (^onResize)(void);

- (void)setBackground:(NSColor *)background text:(NSColor *)text field:(NSColor *)field;
// The height it wants at that width, at most `most`: the box of code gives
// way and scrolls.
- (CGFloat)heightForWidth:(CGFloat)width most:(CGFloat)most;

// For the keys and the GUI checks.
@property(nonatomic, readonly) NSTextField *reasonField;
@property(nonatomic, readonly) NSTextField *headlineLabel, *detailLabel, *warningLabel, *noteLabel,
    *moreLabel;
// "Scroll to see all 204 lines.", under a box that does not show them all.
@property(nonatomic, readonly) NSTextField *restLabel;
@property(nonatomic, readonly) NSTextView *codeView;
@property(nonatomic, readonly) NSScrollView *codeScroll;
// The options' buttons, in order; then Show Change and Stop Turn.
@property(nonatomic, readonly) NSArray<NSButton *> *optionButtons;
@property(nonatomic, readonly) NSButton *changeButton, *stopButton;

@end

NS_ASSUME_NONNULL_END
