// ConversationModes.mm — see ConversationModes.h.
#import "ConversationModes.h"
#import "Lsp.h"   // MCDiagnosticColor
#import "PanelFont.h"

static NSString *CMNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}

static const CGFloat kGap = 12;

@implementation MCConversationModesView {
    std::vector<Acp::Picker> _pickers;
    NSMutableArray<NSButton *> *_buttons;
    NSColor *_text;
}

- (instancetype)initWithFrame:(NSRect)frame {
    if ((self = [super initWithFrame:frame])) _buttons = [NSMutableArray array];
    return self;
}

- (BOOL)isFlipped { return YES; }
- (NSArray<NSButton *> *)buttons { return _buttons; }

- (void)setTextColor:(NSColor *)text {
    _text = text;
    [self draw];
}

// "Mode: Default → Plan ▾"; the model by its value alone.
static NSString *TitleOf(const Acp::Picker &p) {
    NSString *value = CMNS(p.currentName);
    if (!p.wantedName.empty()) value = [value stringByAppendingFormat:@" → %@", CMNS(p.wantedName)];
    return p.category == "model" ? value : [NSString stringWithFormat:@"%@: %@", CMNS(p.name), value];
}

static NSString *TipOf(const Acp::Picker &p) {
    if (!p.isMode) return CMNS(p.name);
    const Acp::Choice *on = p.choice(p.current);
    NSMutableString *s = [NSMutableString stringWithFormat:@"%@: %@", CMNS(p.name), CMNS(p.currentName)];
    if (on && !on->description.empty()) [s appendFormat:@". %@", CMNS(on->description)];
    if (p.seenUnasked)
        [s appendString:@"\nIt edited a file without asking you here, though it says it asks."];
    if (p.foreseen) [s appendFormat:@"\n%@.", CMNS(p.foreseenWhy)];
    if (!p.seenUnasked && !p.foreseen && p.standsOut)
        [s appendString:@"\nIt may edit files or run commands without asking you."];
    [s appendString:@"\n⇧⇥ in the box goes to the next one."];
    return s;
}

- (void)showPickers:(const std::vector<Acp::Picker> &)pickers {
    _pickers = pickers;
    while (_buttons.count > pickers.size()) {
        [_buttons.lastObject removeFromSuperview];
        [_buttons removeLastObject];
    }
    while (_buttons.count < pickers.size()) {
        NSButton *b = [NSButton buttonWithTitle:@"" target:self action:@selector(pressed:)];
        b.bordered = NO;
        b.lineBreakMode = NSLineBreakByTruncatingTail;
        b.imageHugsTitle = YES;
        b.tag = (NSInteger)_buttons.count;
        [_buttons addObject:b];
        [self addSubview:b];
    }
    [self draw];
}

- (void)draw {
    NSFont *font = MCPanelFont(FontElement::Agents, 11);
    NSColor *text = _text ?: NSColor.textColor;
    for (size_t i = 0; i < _pickers.size() && i < _buttons.count; ++i) {
        const Acp::Picker &p = _pickers[i];
        NSButton *b = _buttons[i];
        NSColor *color = p.standsOut ? MCDiagnosticColor(2) : [text colorWithAlphaComponent:0.7];
        NSMutableAttributedString *t = [[NSMutableAttributedString alloc]
            initWithString:[TitleOf(p) stringByAppendingString:@" "]
                attributes:@{NSFontAttributeName: p.standsOut
                                 ? MCPanelFont(FontElement::Agents, 11, NSFontWeightSemibold) : font,
                             NSForegroundColorAttributeName: color}];
        [t appendAttributedString:[[NSAttributedString alloc]
            initWithString:@"▾" attributes:@{NSFontAttributeName: font,
                                             NSForegroundColorAttributeName: color}]];
        if (![b.attributedTitle isEqualToAttributedString:t]) b.attributedTitle = t;
        NSString *symbol = p.standsOut ? @"exclamationmark.triangle.fill" : nil;
        b.image = symbol ? [NSImage imageWithSystemSymbolName:symbol accessibilityDescription:nil] : nil;
        b.imagePosition = symbol ? NSImageLeading : NSNoImage;
        b.symbolConfiguration = [NSImageSymbolConfiguration
            configurationWithPointSize:MCPanelPoints(FontElement::Agents, 10) weight:NSFontWeightRegular];
        b.contentTintColor = color;
        b.toolTip = TipOf(p);
        b.accessibilityLabel = TitleOf(p);
        b.accessibilityHelp = TipOf(p);
    }
    self.needsLayout = YES;
}

// Left to right, onto another line when one does not fit.
- (CGFloat)placeIn:(CGFloat)width move:(BOOL)move {
    if (!_buttons.count) return 0;
    const CGFloat lineH = MCPanelHeight(FontElement::Agents, 18, 11);
    CGFloat x = 0, y = 0;
    for (NSButton *b in _buttons) {
        const CGFloat w = MIN(ceil(b.intrinsicContentSize.width) + 2, width);
        if (x > 0 && x + w > width) {
            x = 0;
            y += lineH;
        }
        if (move) b.frame = NSMakeRect(x, y, w, lineH);
        x += w + kGap;
    }
    return y + lineH;
}

- (CGFloat)heightForWidth:(CGFloat)width { return [self placeIn:width move:NO]; }

- (void)layout {
    [super layout];
    [self placeIn:NSWidth(self.bounds) move:YES];
}

// The agent's choices, each with what it says of it underneath.
- (NSMenu *)menuOfButton:(NSInteger)index {
    NSMenu *m = [NSMenu new];
    m.autoenablesItems = NO;
    if (index < 0 || (size_t)index >= _pickers.size()) return m;
    const Acp::Picker &p = _pickers[(size_t)index];
    m.title = CMNS(p.name);
    for (const Acp::Choice &c : p.choices) {
        NSMenuItem *it = [m addItemWithTitle:CMNS(c.name) action:@selector(chosen:) keyEquivalent:@""];
        it.target = self;
        it.representedObject = @[CMNS(p.id), CMNS(c.id)];
        it.state = c.id == p.current ? NSControlStateValueOn : NSControlStateValueOff;
        if (p.isMode && !p.asks(c)) {
            NSImage *image = [NSImage imageWithSystemSymbolName:@"exclamationmark.triangle"
                                       accessibilityDescription:@"Does not always ask"];
            it.image = image;
            for (const std::string &id : p.foreseenUnasked)
                if (id == c.id) it.toolTip = [CMNS(p.foreseenWhy) stringByAppendingString:@"."];
        }
        if (c.description.empty()) continue;
        NSMutableAttributedString *t = [[NSMutableAttributedString alloc]
            initWithString:CMNS(c.name) attributes:@{NSFontAttributeName: [NSFont menuFontOfSize:0]}];
        [t appendAttributedString:[[NSAttributedString alloc]
            initWithString:[@"\n" stringByAppendingString:CMNS(c.description)]
                attributes:@{NSFontAttributeName: [NSFont menuFontOfSize:NSFont.smallSystemFontSize],
                             NSForegroundColorAttributeName: NSColor.secondaryLabelColor}]];
        it.attributedTitle = t;
    }
    return m;
}

- (void)pressed:(NSButton *)b {
    NSMenu *m = [self menuOfButton:b.tag];
    NSMenuItem *on = nil;
    for (NSMenuItem *it in m.itemArray)
        if (it.state == NSControlStateValueOn) on = it;
    [m popUpMenuPositioningItem:on atLocation:NSMakePoint(0, 0) inView:b];
}

- (void)chosen:(NSMenuItem *)item {
    NSArray<NSString *> *v = item.representedObject;
    if (self.onPick && v.count == 2) self.onPick(v[0].UTF8String ?: "", v[1].UTF8String ?: "");
}

@end
