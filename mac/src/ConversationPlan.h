// ConversationPlan.h — Objective-C++. Two small views of the Antigravity
// Conversation pane (ConversationPane.h): the agent's plan as a checklist
// over the composer, and the context meter in the header. What they say is
// the core's (AcpRows.h: PlanSummary, ContextMeter).
#import <Cocoa/Cocoa.h>

#include <vector>

#include "AcpRows.h"

NS_ASSUME_NONNULL_BEGIN

// "Plan: 2 of 5 done", then a line per step: a check, a dot for the one in
// progress, or a circle. Selectable; scrolls when the plan is long, to the
// step in progress.
@interface MCConversationPlanView : NSView
- (void)showPlan:(const std::vector<Acp::PlanEntry> &)plan summary:(const Acp::PlanSummary &)summary;
- (void)setTextColor:(NSColor *)text;
- (CGFloat)heightForWidth:(CGFloat)width most:(CGFloat)most;
@property(nonatomic, readonly) NSTextView *textView;   // for the GUI checks
@end

// How full the agent's context is: a short bar and "12%", the counts and
// the last turn's tokens in its tooltip and for VoiceOver.
@interface MCContextMeterView : NSView
- (void)showMeter:(const Acp::ContextMeter &)meter;
- (void)setTextColor:(NSColor *)text;
- (NSSize)fittingSize;
@property(nonatomic, readonly) NSTextField *label;     // for the GUI checks
@end

NS_ASSUME_NONNULL_END
