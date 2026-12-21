// ConversationPlan.mm — see ConversationPlan.h.
#import "ConversationPlan.h"
#import "PanelFont.h"

#include "AcpAsk.h"   // plainlyShown

static const FontElement kPanel = FontElement::Agents;

static NSString *VNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}

@implementation MCConversationPlanView {
    NSScrollView *_scroll;
    NSTextView *_view;
    NSColor *_text;
    std::vector<Acp::PlanEntry> _plan;
    Acp::PlanSummary _summary;
    NSRange _current;
}

- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self = [super initWithFrame:frame])) return nil;
    _text = NSColor.textColor;
    _view = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 200, 20)];
    (void)_view.layoutManager;   // TextKit 1
    _view.editable = NO;
    _view.drawsBackground = NO;
    _view.textContainerInset = NSMakeSize(5, 6);
    _view.verticallyResizable = YES;
    _view.horizontallyResizable = NO;
    _view.autoresizingMask = NSViewWidthSizable;
    _view.minSize = NSMakeSize(0, 0);
    _view.maxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
    _scroll = [[NSScrollView alloc] initWithFrame:self.bounds];
    _scroll.hasVerticalScroller = YES;
    _scroll.autohidesScrollers = YES;
    _scroll.drawsBackground = NO;
    _scroll.documentView = _view;
    [self addSubview:_scroll];
    return self;
}

- (BOOL)isFlipped { return YES; }
- (NSTextView *)textView { return _view; }

- (void)layout {
    [super layout];
    _scroll.frame = self.bounds;
}

- (void)showPlan:(const std::vector<Acp::PlanEntry> &)plan summary:(const Acp::PlanSummary &)summary {
    BOOL same = plan.size() == _plan.size() && _view.textStorage.length > 0;
    for (size_t i = 0; same && i < plan.size(); ++i)
        same = plan[i].content == _plan[i].content && plan[i].status == _plan[i].status;
    if (same) return;
    _plan = plan;
    _summary = summary;
    [self redraw];
}

- (void)setTextColor:(NSColor *)text {
    _text = text;
    if (!_plan.empty()) [self redraw];
}

- (void)redraw {
    NSColor *muted = [_text colorWithAlphaComponent:0.62];
    NSFont *body = MCPanelFont(kPanel, 12);
    NSMutableAttributedString *s = [[NSMutableAttributedString alloc]
        initWithString:VNS(_summary.heading)
            attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 11, NSFontWeightSemibold),
                         NSForegroundColorAttributeName: muted}];
    NSMutableParagraphStyle *p = [NSMutableParagraphStyle new];
    p.headIndent = MCPanelWidth(kPanel, 18);
    p.tabStops = @[[[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentLeft location:p.headIndent
                                                    options:@{}]];
    p.paragraphSpacingBefore = 2;
    _current = NSMakeRange(0, 0);
    for (size_t i = 0; i < _plan.size(); ++i) {
        const Acp::PlanEntry &e = _plan[i];
        const BOOL done = e.status == "completed", now = (int)i == _summary.current &&
                                                        e.status == "in_progress";
        const std::string words = Acp::plainlyShown(e.content, true);
        NSMutableDictionary *a = [@{NSFontAttributeName: now ? MCPanelFont(kPanel, 12, NSFontWeightSemibold) : body,
                                    NSForegroundColorAttributeName: done ? muted : _text,
                                    NSParagraphStyleAttributeName: p} mutableCopy];
        const NSUInteger at = s.length + 1;
        [s appendAttributedString:[[NSAttributedString alloc]
            initWithString:[NSString stringWithFormat:@"\n%@\t%@", done ? @"✓" : now ? @"●" : @"○", VNS(words)]
                attributes:a]];
        if ((int)i == _summary.current) _current = NSMakeRange(at, s.length - at);
    }
    [_view.textStorage setAttributedString:s];
    _view.accessibilityLabel = VNS(_summary.heading);
    [_view.layoutManager ensureLayoutForTextContainer:_view.textContainer];
    [_view sizeToFit];
    if (_current.length) [_view scrollRangeToVisible:_current];
}

- (CGFloat)heightForWidth:(CGFloat)width most:(CGFloat)most {
    if (NSWidth(_scroll.frame) != width) {
        _scroll.frame = NSMakeRect(0, 0, width, MAX(1, NSHeight(_scroll.frame)));
        [_view setFrameSize:NSMakeSize(_scroll.contentSize.width, NSHeight(_view.frame))];
    }
    [_view.layoutManager ensureLayoutForTextContainer:_view.textContainer];
    const CGFloat h = ceil(NSHeight([_view.layoutManager usedRectForTextContainer:_view.textContainer]) +
                           2 * _view.textContainerInset.height);
    return MIN(h, MAX(most, 24));
}

@end

@implementation MCContextMeterView {
    NSTextField *_label;
    NSColor *_text;
    double _fraction;
}

static const CGFloat kBarW = 28, kBarH = 4;

- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self = [super initWithFrame:frame])) return nil;
    _text = NSColor.textColor;
    _label = [NSTextField labelWithString:@""];
    [self addSubview:_label];
    self.accessibilityElement = YES;
    self.accessibilityRole = NSAccessibilityLevelIndicatorRole;
    return self;
}

- (BOOL)isFlipped { return YES; }
- (NSTextField *)label { return _label; }

- (void)showMeter:(const Acp::ContextMeter &)m {
    _fraction = m.fraction;
    _label.stringValue = VNS(m.text);
    NSString *tip = VNS(m.tip);
    if (![self.toolTip isEqualToString:tip]) self.toolTip = tip;
    self.accessibilityLabel = tip;
    self.accessibilityValue = _label.stringValue;
    self.hidden = !m.shown;
    self.needsDisplay = YES;
}

- (void)setTextColor:(NSColor *)text {
    _text = text;
    _label.font = MCPanelDigitFont(kPanel, 11);
    _label.textColor = [text colorWithAlphaComponent:0.62];
    self.needsDisplay = YES;
}

- (NSSize)fittingSize {
    [_label sizeToFit];
    return NSMakeSize(kBarW + 4 + ceil(NSWidth(_label.frame)), ceil(NSHeight(_label.frame)));
}

- (void)layout {
    [super layout];
    [_label sizeToFit];
    _label.frame = NSMakeRect(kBarW + 4, round((NSHeight(self.bounds) - NSHeight(_label.frame)) / 2),
                              NSWidth(_label.frame), NSHeight(_label.frame));
}

- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    const NSRect bar = NSMakeRect(0, round((NSHeight(self.bounds) - kBarH) / 2), kBarW, kBarH);
    [[_text colorWithAlphaComponent:0.2] set];
    [[NSBezierPath bezierPathWithRoundedRect:bar xRadius:kBarH / 2 yRadius:kBarH / 2] fill];
    if (_fraction <= 0) return;
    NSRect used = bar;
    used.size.width = MAX(kBarH, round(kBarW * _fraction));
    // Amber when little is left.
    [_fraction >= 0.8 ? [NSColor colorWithSRGBRed:0.91 green:0.64 blue:0.24 alpha:1]
                      : [_text colorWithAlphaComponent:0.6] set];
    [[NSBezierPath bezierPathWithRoundedRect:used xRadius:kBarH / 2 yRadius:kBarH / 2] fill];
}

@end
