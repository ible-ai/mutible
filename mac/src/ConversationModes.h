// ConversationModes.h — Objective-C++. The pickers under the Antigravity
// Conversation pane's composer (ConversationPane.h): the mode, always
// first, then the model and whatever else the agent offers to set
// (AcpModes.h makes them from its own lists). Each opens a menu of the
// agent's choices in its words.
//
// The mode is always on show while the agent runs, under a permission
// request too. One that does not ask before every edit and command is drawn
// in the warning color with a triangle, and says so when pointed at; so is
// one that says it asks but was seen editing without asking, or that the
// agent's own settings say will edit files in the folder without asking
// (Picker::foreseen: the tooltip, and its menu item's, gives the reason). While
// a change is on its way the row says both, "Default → Plan".
//
// They wrap onto as many lines as they need, so a narrow pane never hides
// one.
#import <Cocoa/Cocoa.h>

#include "AcpModes.h"

NS_ASSUME_NONNULL_BEGIN

@interface MCConversationModesView : NSView
// The user's pick from a menu.
@property(nonatomic, copy, nullable) void (^onPick)
    (const std::string &pickerId, const std::string &value);
- (void)showPickers:(const std::vector<Acp::Picker> &)pickers;
- (void)setTextColor:(NSColor *)text;
- (CGFloat)heightForWidth:(CGFloat)width;   // 0 with nothing to pick

// For the GUI checks: the buttons, in order, and what one's menu holds.
@property(nonatomic, readonly) NSArray<NSButton *> *buttons;
- (NSMenu *)menuOfButton:(NSInteger)index;
@end

NS_ASSUME_NONNULL_END
