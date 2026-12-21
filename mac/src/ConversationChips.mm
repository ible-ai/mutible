// ConversationChips.mm — see ConversationChips.h.
#import "ConversationChips.h"
#import "PanelFont.h"

static const FontElement kPanel = FontElement::Agents;
static const CGFloat kGap = 5;      // between chips, and between their rows
static const CGFloat kPad = 6;      // inside a chip's ends

static NSString *HNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}

NSArray<NSString *> *MCConversationChipSymbols(Acp::Attachment::Kind kind) {
    switch (kind) {
    case Acp::Attachment::Kind::Folder: return @[@"folder"];
    case Acp::Attachment::Kind::Image: return @[@"photo"];
    case Acp::Attachment::Kind::File: break;
    }
    return @[@"doc.text"];
}

static NSImage *Symbol(NSArray<NSString *> *names, CGFloat points, NSFontWeight weight) {
    for (NSString *n in names)
        if (NSImage *i = [NSImage imageWithSystemSymbolName:n accessibilityDescription:nil])
            return [i imageWithSymbolConfiguration:
                [NSImageSymbolConfiguration configurationWithPointSize:points weight:weight]];
    return nil;
}

// A button that works at the first click and never takes the keyboard from
// the box.
@interface MCChipButton : NSButton
@property(nonatomic) uint64_t chip;
@end
@implementation MCChipButton
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
- (BOOL)acceptsFirstResponder { return NSApp.isFullKeyboardAccessEnabled; }
@end

@interface MCChipView : NSView
@property(nonatomic, strong) MCChipButton *open, *remove;
@property(nonatomic) CGFloat wants;
@end
@implementation MCChipView
- (BOOL)isFlipped { return YES; }
- (void)layout {
    [super layout];
    const CGFloat w = NSWidth(self.bounds), h = NSHeight(self.bounds);
    const CGFloat x = h;   // the remove button's square
    self.open.frame = NSMakeRect(kPad, 0, MAX(0, w - kPad - x), h);
    self.remove.frame = NSMakeRect(w - x, 0, x, h);
}
@end

@interface MCChipsDocument : NSView
@end
@implementation MCChipsDocument
- (BOOL)isFlipped { return YES; }
@end

@implementation MCConversationChipsView {
    NSScrollView *_scroll;
    MCChipsDocument *_doc;
    NSMutableArray<MCChipView *> *_chips;
    std::vector<Acp::Chip> _shown;
    NSColor *_text;
}

- (BOOL)isFlipped { return YES; }

- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self = [super initWithFrame:frame])) return nil;
    _text = NSColor.textColor;
    _chips = [NSMutableArray array];
    _message = @"";
    _doc = [[MCChipsDocument alloc] initWithFrame:NSZeroRect];
    _scroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    _scroll.hasVerticalScroller = YES;
    _scroll.autohidesScrollers = YES;
    _scroll.drawsBackground = NO;
    _scroll.borderType = NSNoBorder;
    _scroll.documentView = _doc;
    [self addSubview:_scroll];
    _messageLabel = [NSTextField wrappingLabelWithString:@""];
    _messageLabel.selectable = NO;
    _messageLabel.hidden = YES;
    [self addSubview:_messageLabel];
    self.accessibilityElement = YES;
    self.accessibilityRole = NSAccessibilityGroupRole;
    self.accessibilityLabel = @"Attached to the next message";
    return self;
}

// The amber of a call that waits, darker on a light pane.
- (NSColor *)amber {
    NSColor *c = [_text colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    const BOOL dark = !c || (0.299 * c.redComponent + 0.587 * c.greenComponent + 0.114 * c.blueComponent) > 0.5;
    return dark ? [NSColor colorWithSRGBRed:0xE8 / 255.0 green:0xA3 / 255.0 blue:0x3D / 255.0 alpha:1]
                : [NSColor colorWithSRGBRed:0x8F / 255.0 green:0x53 / 255.0 blue:0 alpha:1];
}

static bool Alike(const Acp::Chip &a, const Acp::Chip &b) {
    return a.id == b.id && a.kind == b.kind && a.label == b.label && a.note == b.note &&
           a.tip == b.tip && a.problem == b.problem;
}

- (void)showChips:(const std::vector<Acp::Chip> &)chips {
    bool same = chips.size() == _shown.size();
    for (size_t i = 0; same && i < chips.size(); ++i) same = Alike(chips[i], _shown[i]);
    if (same) return;
    _shown = chips;
    [self make];
}

- (void)setTextColor:(NSColor *)text {
    _text = text;
    [self make];
}

- (void)setMessage:(NSString *)message {
    _message = [message copy];
    _messageLabel.stringValue = message;
    _messageLabel.hidden = message.length == 0;
    self.needsLayout = YES;
}

- (void)make {
    for (MCChipView *v in _chips) [v removeFromSuperview];
    [_chips removeAllObjects];
    _messageLabel.font = MCPanelFont(kPanel, 11);
    _messageLabel.textColor = self.amber;
    NSColor *muted = [_text colorWithAlphaComponent:0.62];
    for (const Acp::Chip &c : _shown) {
        MCChipView *v = [[MCChipView alloc] initWithFrame:NSZeroRect];
        v.wantsLayer = YES;
        v.layer.cornerRadius = 4;
        v.layer.borderWidth = 1;
        v.layer.borderColor = [_text colorWithAlphaComponent:0.22].CGColor;
        v.layer.backgroundColor = [_text colorWithAlphaComponent:0.07].CGColor;

        NSMutableParagraphStyle *p = [NSMutableParagraphStyle new];
        p.lineBreakMode = NSLineBreakByTruncatingMiddle;
        NSMutableAttributedString *t = [[NSMutableAttributedString alloc]
            initWithString:[@" " stringByAppendingString:HNS(c.label)]
                attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 11.5),
                             NSForegroundColorAttributeName: _text}];
        if (!c.note.empty())
            [t appendAttributedString:[[NSAttributedString alloc]
                initWithString:[@"  " stringByAppendingString:HNS(c.note)]
                    attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 10.5),
                                 NSForegroundColorAttributeName: c.problem ? self.amber : muted}]];
        [t addAttribute:NSParagraphStyleAttributeName value:p range:NSMakeRange(0, t.length)];
        MCChipButton *open = [MCChipButton buttonWithTitle:@"" target:self action:@selector(openPressed:)];
        open.chip = c.id;
        open.bordered = NO;
        open.image = Symbol(MCConversationChipSymbols(c.kind), MCPanelPoints(kPanel, 10.5), NSFontWeightRegular);
        open.imagePosition = NSImageLeft;
        open.contentTintColor = muted;
        open.attributedTitle = t;
        open.toolTip = HNS(c.tip);
        open.accessibilityLabel = HNS(c.spoken());
        open.accessibilityHelp = HNS(c.tip);
        [open sizeToFit];
        v.open = open;
        MCChipButton *off = [MCChipButton buttonWithTitle:@"" target:self action:@selector(removePressed:)];
        off.chip = c.id;
        off.bordered = NO;
        off.image = Symbol(@[@"xmark"], MCPanelPoints(kPanel, 8), NSFontWeightSemibold);
        off.imagePosition = NSImageOnly;
        off.contentTintColor = muted;
        off.toolTip = @"Do not send this";
        off.accessibilityLabel = [@"Remove " stringByAppendingString:HNS(c.label)];
        v.remove = off;
        [v addSubview:open];
        [v addSubview:off];
        v.wants = ceil(NSWidth(open.frame)) + kPad + 2;   // and the remove button's square
        [_doc addSubview:v];
        [_chips addObject:v];
    }
    self.needsLayout = YES;
}

- (CGFloat)chipHeight { return MCPanelHeight(kPanel, 20, 11.5); }

// Puts the chips in their rows (`place`), and says how high they are.
- (CGFloat)flow:(CGFloat)width place:(BOOL)place {
    const CGFloat h = [self chipHeight];
    CGFloat x = 0, y = 0;
    for (MCChipView *v in _chips) {
        const CGFloat w = MIN(v.wants + h, width);
        if (x > 0 && x + w > width) {
            x = 0;
            y += h + kGap;
        }
        if (place) v.frame = NSMakeRect(x, y, w, h);
        x += w + kGap;
    }
    return _chips.count ? y + h : 0;
}

- (CGFloat)messageHeight:(CGFloat)width {
    if (_messageLabel.hidden) return 0;
    _messageLabel.preferredMaxLayoutWidth = width;
    return ceil([_messageLabel sizeThatFits:NSMakeSize(width, CGFLOAT_MAX)].height);
}

- (CGFloat)heightForWidth:(CGFloat)width most:(CGFloat)most {
    const CGFloat chips = [self flow:width place:NO], said = [self messageHeight:width];
    if (!chips && !said) return 0;
    return MIN(chips + (chips && said ? kGap : 0) + said, MAX(most, [self chipHeight]));
}

- (void)layout {
    [super layout];
    const CGFloat W = NSWidth(self.bounds), H = NSHeight(self.bounds);
    const CGFloat said = [self messageHeight:W];
    const CGFloat chipsH = MAX(0, H - (said ? said + (_chips.count ? kGap : 0) : 0));
    _scroll.frame = NSMakeRect(0, 0, W, chipsH);
    _doc.frame = NSMakeRect(0, 0, W, [self flow:W place:YES]);
    _messageLabel.frame = NSMakeRect(0, H - said, W, said);
}

- (void)openPressed:(MCChipButton *)b {
    if (self.onOpen) self.onOpen(b.chip);
}
- (void)removePressed:(MCChipButton *)b {
    if (self.onRemove) self.onRemove(b.chip);
}

- (NSArray<NSString *> *)words {
    NSMutableArray *a = [NSMutableArray array];
    for (const Acp::Chip &c : _shown) [a addObject:HNS(c.spoken())];
    return a;
}
- (NSArray<NSString *> *)tips {
    NSMutableArray *a = [NSMutableArray array];
    for (const Acp::Chip &c : _shown) [a addObject:HNS(c.tip)];
    return a;
}
- (NSArray<NSButton *> *)openButtons { return [_chips valueForKey:@"open"]; }
- (NSArray<NSButton *> *)removeButtons { return [_chips valueForKey:@"remove"]; }

@end
