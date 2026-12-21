// ConversationAskBar.mm — see ConversationAskBar.h.
#import "ConversationAskBar.h"
#import "Keymap.h"
#import "PanelFont.h"

static NSString *ABNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}
static NSColor *ABHex(unsigned rgb) {
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 0xFF) / 255.0
                               green:((rgb >> 8) & 0xFF) / 255.0
                                blue:(rgb & 0xFF) / 255.0
                               alpha:1];
}
// The amber of a call that waits (ConversationPane.mm), the diff's red and
// green, and the comparison's Accept green (docs/notes/ui.md).
static const unsigned kAmber = 0xE8A33D, kRemoved = 0xF14C4C, kAdded = 0x73C991, kAllow = 0x2E7D4F;
static const CGFloat kPad = 10, kGap = 6;

@interface MCAskCodeView : NSTextView
@end
@implementation MCAskCodeView
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
@end

@implementation MCConversationAskBar {
    NSTextField *_headline, *_more, *_detail, *_warning, *_note, *_reason, *_rest;
    NSScrollView *_scroll;
    MCAskCodeView *_code;
    NSMutableArray<NSButton *> *_options;
    std::vector<Acp::AskButton> _buttons;
    NSString *_codeText, *_agent;
    BOOL _isEdit;
    NSColor *_text;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
- (BOOL)acceptsFirstResponder { return YES; }

// Holding the keyboard itself it takes nothing but Tab, to the reason.
- (void)keyDown:(NSEvent *)e {
    if (e.keyCode == 48 /* Tab */) {
        [self.window makeFirstResponder:_reason];
        return;
    }
    if (e.keyCode == 53 /* Esc */) return;   // never an answer
    [super keyDown:e];
}

- (NSTextField *)label {
    NSTextField *f = [NSTextField wrappingLabelWithString:@""];
    f.selectable = YES;
    [self addSubview:f];
    return f;
}

- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self = [super initWithFrame:frame])) return nil;
    self.wantsLayer = YES;
    self.layer.cornerRadius = 5;
    self.layer.borderWidth = 1;
    self.layer.masksToBounds = YES;
    _options = [NSMutableArray array];
    _codeText = @"";
    _agent = @"";
    _headline = [self label];
    _more = [self label];
    _detail = [self label];
    _warning = [self label];
    _note = [self label];
    _rest = [NSTextField labelWithString:@""];
    _rest.lineBreakMode = NSLineBreakByTruncatingTail;
    _rest.hidden = YES;
    [self addSubview:_rest];

    NSTextStorage *storage = [NSTextStorage new];
    NSLayoutManager *lm = [NSLayoutManager new];
    [storage addLayoutManager:lm];
    NSTextContainer *tc = [[NSTextContainer alloc] initWithSize:NSMakeSize(200, CGFLOAT_MAX)];
    tc.widthTracksTextView = YES;
    [lm addTextContainer:tc];
    _code = [[MCAskCodeView alloc] initWithFrame:NSMakeRect(0, 0, 200, 20) textContainer:tc];
    _code.editable = NO;
    _code.selectable = YES;
    _code.richText = NO;
    _code.usesFontPanel = NO;
    _code.verticallyResizable = YES;
    _code.horizontallyResizable = NO;
    _code.autoresizingMask = NSViewWidthSizable;
    _code.minSize = NSMakeSize(0, 0);
    _code.maxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
    _code.textContainerInset = NSMakeSize(4, 4);
    _scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 200, 20)];
    // Always there when there is more than fits, so what is below is not
    // missed (arrange:total:place:, with a line that says so).
    _scroll.hasVerticalScroller = NO;
    _scroll.scrollerStyle = NSScrollerStyleLegacy;
    _scroll.borderType = NSNoBorder;
    _scroll.documentView = _code;
    [self addSubview:_scroll];

    _reason = [NSTextField textFieldWithString:@""];
    _reason.delegate = self;
    _reason.lineBreakMode = NSLineBreakByTruncatingTail;
    _reason.usesSingleLineMode = YES;
    [self addSubview:_reason];

    _changeButton = [self button:@"Show Change" action:@selector(changePressed:)];
    _changeButton.toolTip = @"Show the whole file before and after, in a tab beside the pane";
    _stopButton = [self button:@"Stop Turn" action:@selector(stopPressed:)];
    _stopButton.toolTip = @"Stop the turn; nothing that waits is allowed";
    return self;
}

- (NSButton *)button:(NSString *)title action:(SEL)action {
    NSButton *b = [NSButton buttonWithTitle:title target:self action:action];
    b.bezelStyle = NSBezelStyleRounded;
    b.controlSize = NSControlSizeSmall;
    MCPanelButton(b, FontElement::Agents, 11);
    [self addSubview:b];
    return b;
}

- (NSTextField *)reasonField { return _reason; }
- (NSTextField *)headlineLabel { return _headline; }
- (NSTextField *)detailLabel { return _detail; }
- (NSTextField *)warningLabel { return _warning; }
- (NSTextField *)noteLabel { return _note; }
- (NSTextField *)moreLabel { return _more; }
- (NSTextField *)restLabel { return _rest; }
- (NSTextView *)codeView { return _code; }
- (NSScrollView *)codeScroll { return _scroll; }
- (NSArray<NSButton *> *)optionButtons { return _options; }

- (NSString *)reason { return _reason.stringValue; }
- (void)setReason:(NSString *)reason {
    _reason.stringValue = reason ?: @"";
    [self titleButtons];
}
- (NSString *)more { return _more.stringValue; }
- (void)setMore:(NSString *)more { [self set:_more to:more]; }
- (NSString *)note { return _note.stringValue; }
- (void)setNote:(NSString *)note { [self set:_note to:note]; }
- (BOOL)offersChange { return !_changeButton.hidden; }
- (void)setOffersChange:(BOOL)offers {
    if (_changeButton.hidden == !offers) return;
    _changeButton.hidden = !offers;
    [self resized];
}

- (void)set:(NSTextField *)label to:(NSString *)text {
    label.hidden = text.length == 0;
    if ([label.stringValue isEqualToString:text ?: @""]) return;
    label.stringValue = text ?: @"";
    [self resized];
}

- (void)resized {
    self.needsLayout = YES;
    if (self.onResize) self.onResize();
}

- (void)showText:(const Acp::AskText &)text
          isEdit:(BOOL)isEdit
           agent:(NSString *)agent {
    _agent = [agent copy];
    [self set:_headline to:ABNS(text.headline)];
    [self set:_detail to:ABNS(text.detail)];
    [self set:_warning to:ABNS(text.warning)];
    _reason.placeholderString =
        [NSString stringWithFormat:@"Reason to deny (optional), sent to %@", agent];
    NSString *code = ABNS(text.code);
    if (![code isEqualToString:_codeText] || isEdit != _isEdit) {
        _codeText = code;
        _isEdit = isEdit;
        [self drawCode];
        [_code scrollRangeToVisible:NSMakeRange(0, 0)];
    }
    _scroll.hidden = code.length == 0;
    const NSUInteger lines = [code componentsSeparatedByString:@"\n"].count;
    _rest.stringValue = lines > 1
        ? [NSString stringWithFormat:@"Scroll to see all %lu lines.", (unsigned long)lines]
        : @"Scroll to see all of it.";
    _buttons = text.buttons;
    for (NSButton *b in _options) [b removeFromSuperview];
    [_options removeAllObjects];
    for (const Acp::AskButton &b : _buttons) {
        NSButton *made = [self button:ABNS(b.title) action:@selector(optionPressed:)];
        made.tag = (NSInteger)_options.count;
        made.enabled = b.allows ? _canAllow : _canDeny;
        if (b.allows && b.primary) made.bezelColor = ABHex(kAllow);
        [_options addObject:made];
    }
    [self titleButtons];
    [self resized];
}

- (void)setCanAllow:(BOOL)can {
    _canAllow = can;
    [self enableButtons];
}
- (void)setCanDeny:(BOOL)can {
    _canDeny = can;
    [self enableButtons];
}
- (void)enableButtons {
    for (NSUInteger i = 0; i < _options.count; i++)
        _options[i].enabled = _buttons[i].allows ? _canAllow : _canDeny;
}

// A button's words with its key. A reason typed is for denying: Deny says
// so with Return beside it, and Allow keeps no key (ConversationAsk.h).
- (NSString *)titleOf:(const Acp::AskButton &)b {
    const BOOL reason = self.hasReason;
    NSString *title = ABNS(b.title), *key = @"";
    if (b.primary && b.allows && !reason) key = MCKeymapGlyphs(@"mutible.conversation.allow");
    if (b.primary && !b.allows) {
        key = reason ? @"⏎" : MCKeymapGlyphs(@"mutible.conversation.deny");
        if (reason) title = [title stringByAppendingString:@" with Reason"];
    }
    return key.length ? [NSString stringWithFormat:@"%@  %@", title, key] : title;
}

- (void)titleButtons {
    for (NSUInteger i = 0; i < _options.count; i++) {
        NSString *whole = [self titleOf:_buttons[i]];
        if ([_options[i].title isEqualToString:whole]) continue;
        _options[i].title = whole;
        _options[i].toolTip = whole;
        MCPanelButton(_options[i], FontElement::Agents, 11);
        [self resized];
    }
}

- (BOOL)hasReason {
    return [_reason.stringValue stringByTrimmingCharactersInSet:
                NSCharacterSet.whitespaceAndNewlineCharacterSet].length > 0;
}

- (void)drawCode {
    NSFont *font = MCPanelMonoFont(FontElement::Agents, 12);
    NSColor *text = _text ?: NSColor.textColor;
    NSMutableAttributedString *s = [[NSMutableAttributedString alloc]
        initWithString:_codeText
            attributes:@{NSFontAttributeName: font, NSForegroundColorAttributeName: text}];
    if (_isEdit) {
        [_codeText enumerateSubstringsInRange:NSMakeRange(0, _codeText.length)
                                      options:NSStringEnumerationByLines
                                   usingBlock:^(NSString *line, NSRange r, NSRange, BOOL *) {
            if ([line hasPrefix:@"- "])
                [s addAttribute:NSForegroundColorAttributeName value:ABHex(kRemoved) range:r];
            else if ([line hasPrefix:@"+ "])
                [s addAttribute:NSForegroundColorAttributeName value:ABHex(kAdded) range:r];
        }];
    }
    [_code.textStorage setAttributedString:s];
}

- (void)setBackground:(NSColor *)background text:(NSColor *)text field:(NSColor *)field {
    _text = text;
    self.layer.backgroundColor =
        ([background blendedColorWithFraction:0.10 ofColor:ABHex(kAmber)] ?: background).CGColor;
    self.layer.borderColor = [ABHex(kAmber) colorWithAlphaComponent:0.7].CGColor;
    _headline.font = MCPanelFont(FontElement::Agents, 13, NSFontWeightSemibold);
    for (NSTextField *f in @[_more, _detail, _warning, _note, _rest])
        f.font = MCPanelFont(FontElement::Agents, 11);
    _reason.font = MCPanelFont(FontElement::Agents, 12);
    _headline.textColor = text;
    _more.textColor = _detail.textColor = [text colorWithAlphaComponent:0.7];
    _warning.textColor = _note.textColor = _rest.textColor = ABHex(kAmber);
    _reason.textColor = text;
    _reason.backgroundColor = field;
    _scroll.backgroundColor = field;
    _code.backgroundColor = field;
    for (NSButton *b in _options) MCPanelButton(b, FontElement::Agents, 11);
    MCPanelButton(_changeButton, FontElement::Agents, 11);
    MCPanelButton(_stopButton, FontElement::Agents, 11);
    [self drawCode];
    [self resized];
}

// ----------------------------------------------------------------- layout
- (NSArray<NSButton *> *)shownButtons {
    NSMutableArray *all = [_options mutableCopy];
    if (!_changeButton.hidden) [all addObject:_changeButton];
    [all addObject:_stopButton];
    return all;
}

// The buttons in rows, from `top`; their bottom.
- (CGFloat)flowButtonsAt:(CGFloat)top width:(CGFloat)w place:(BOOL)place {
    CGFloat x = kPad, y = top, row = 0;
    for (NSButton *b in [self shownButtons]) {
        [b sizeToFit];
        const NSSize s = b.frame.size;
        const CGFloat bw = MIN(s.width, w);
        if (x > kPad && x + bw > kPad + w) {
            x = kPad;
            y += row + 4;
            row = 0;
        }
        if (place) b.frame = NSMakeRect(x, y, bw, s.height);
        x += bw + 6;
        row = MAX(row, s.height);
    }
    return y + row;
}

- (CGFloat)codeHeightForWidth:(CGFloat)w {
    NSTextContainer *tc = _code.textContainer;
    if (NSWidth(_code.frame) != w) [_code setFrameSize:NSMakeSize(w, NSHeight(_code.frame))];
    [_code.layoutManager ensureLayoutForTextContainer:tc];
    return ceil([_code.layoutManager usedRectForTextContainer:tc].size.height) +
           2 * _code.textContainerInset.height;
}

// Everything from the top, the box of code in what `total` leaves it (all
// of its own height when `total` is 0). Returns the height used.
- (CGFloat)arrange:(CGFloat)width total:(CGFloat)total place:(BOOL)place {
    const CGFloat w = MAX(40, width - 2 * kPad);
    // What the rest takes, without the code.
    CGFloat others = kPad;
    NSMutableArray<NSNumber *> *heights = [NSMutableArray array];
    NSArray<NSTextField *> *above = @[_headline, _more, _detail], *below = @[_warning, _note];
    for (NSTextField *f in [above arrayByAddingObjectsFromArray:below]) {
        const CGFloat h = f.hidden ? 0 : ceil([f sizeThatFits:NSMakeSize(w, CGFLOAT_MAX)].height);
        [heights addObject:@(h)];
        if (!f.hidden) others += h + kGap;
    }
    const CGFloat reasonH = ceil(_reason.intrinsicContentSize.height);
    others += reasonH + kGap + [self flowButtonsAt:0 width:w place:NO] + kPad;
    CGFloat codeH = 0, restH = 0;
    if (!_scroll.hidden) {
        const CGFloat natural = [self codeHeightForWidth:w];
        codeH = natural;
        if (total > 0 && natural > total - others - kGap) {
            // It scrolls, with a line under it that says there is more.
            restH = ceil(_rest.intrinsicContentSize.height);
            const CGFloat least = 3 * MCFontLineHeight(MCPanelMonoFont(FontElement::Agents, 12)) + 8;
            codeH = MIN(natural, MAX(least, total - others - 2 * kGap - restH));
            others += restH + kGap;
        }
        others += codeH + kGap;
    }
    if (!place) return others;
    _rest.hidden = restH == 0;
    CGFloat y = kPad;
    for (NSUInteger i = 0; i < heights.count; i++) {
        if (i == above.count && codeH > 0) {
            _scroll.hasVerticalScroller = restH > 0;
            _scroll.frame = NSMakeRect(kPad, y, w, codeH);
            [_scroll tile];
            [_code setFrameSize:NSMakeSize(_scroll.contentSize.width, NSHeight(_code.frame))];
            y += codeH + kGap;
            if (restH > 0) {
                _rest.frame = NSMakeRect(kPad, y, w, restH);
                y += restH + kGap;
            }
        }
        NSTextField *f = i < above.count ? above[i] : below[i - above.count];
        if (f.hidden) continue;
        f.frame = NSMakeRect(kPad, y, w, heights[i].doubleValue);
        y += heights[i].doubleValue + kGap;
    }
    _reason.frame = NSMakeRect(kPad, y, w, reasonH);
    y += reasonH + kGap;
    return [self flowButtonsAt:y width:w place:YES] + kPad;
}

- (CGFloat)heightForWidth:(CGFloat)width most:(CGFloat)most {
    const CGFloat natural = [self arrange:width total:0 place:NO];
    return natural <= most ? natural : [self arrange:width total:most place:NO];
}

- (void)layout {
    [super layout];
    [self arrange:NSWidth(self.bounds) total:NSHeight(self.bounds) place:YES];
}

// ----------------------------------------------------------------- input
- (void)optionPressed:(NSButton *)sender {
    if (sender.tag < 0 || (size_t)sender.tag >= _buttons.size() ) return;
    const Acp::AskButton &b = _buttons[(size_t)sender.tag];
    if (!(b.allows ? _canAllow : _canDeny)) return;
    const std::string option = b.optionId;
    if (self.onOption) self.onOption(option);
}
- (void)changePressed:(id)sender {
    (void)sender;
    if (self.onShowChange) self.onShowChange();
}
- (void)stopPressed:(id)sender {
    (void)sender;
    if (self.onStop) self.onStop();
}

- (void)controlTextDidChange:(NSNotification *)note {
    (void)note;
    [self titleButtons];
    if (self.onReasonChange) self.onReasonChange();
}

// Return denies with the reason typed, and does nothing without one. Esc
// clears the reason, then hands the keyboard back to the bar.
- (BOOL)control:(NSControl *)control textView:(NSTextView *)tv doCommandBySelector:(SEL)sel {
    (void)control;
    if (sel == @selector(insertNewline:)) {
        if ([self hasReason] && self.onReasonReturn) self.onReasonReturn();
        return YES;
    }
    if (sel == @selector(cancelOperation:)) {
        if (tv.string.length) {
            tv.string = @"";
            self.reason = @"";
            if (self.onReasonChange) self.onReasonChange();
        } else {
            [self.window makeFirstResponder:self];
        }
        return YES;
    }
    return NO;
}

@end
