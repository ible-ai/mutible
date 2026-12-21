// ConversationPicker.h — Objective-C++. The list over the box of the
// Antigravity Conversation pane while "@" or "/" is typed there
// (ConversationContext.h fills it): the folder's files, or the agent's
// commands. The keyboard stays in the box, whose Up, Down, Return, Tab and
// Esc come here through the context; a click picks a row, and the pointer
// over one selects it.
#import <Cocoa/Cocoa.h>

NS_ASSUME_NONNULL_BEGIN

@interface MCConversationPicker : NSView

// The rows, their first selected, or `keep` when it is one of them; with
// none, `message` in their place.
- (void)showRows:(NSArray<NSAttributedString *> *)rows
        selected:(NSInteger)selected
         message:(NSString *)message;
@property(nonatomic, readonly) NSInteger selected;   // -1 with no rows
- (void)moveBy:(NSInteger)rows;                      // stops at the ends
@property(nonatomic, copy, nullable) void (^onPick)(NSInteger row);
- (void)setBackground:(NSColor *)background text:(NSColor *)text;
// For up to eight rows.
@property(nonatomic, readonly) CGFloat wantedHeight;

// For the GUI checks.
@property(nonatomic, readonly) NSArray<NSString *> *rows;
@property(nonatomic, readonly) NSString *message;
@property(nonatomic, readonly) NSTableView *table;

@end

NS_ASSUME_NONNULL_END
