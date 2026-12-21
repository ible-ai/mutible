// ConversationPane.mm — see ConversationPane.h.
#import "ConversationPane.h"
#import "AppSettings.h"
#import "ConversationAskBar.h"
#import "ConversationSession.h"
#import "PanelFont.h"

#include "AcpPane.h"
#include "AgentHarness.h"
#include "Settings.h"

static NSString *CPNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}
static NSColor *CPHex(unsigned rgb) {
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 0xFF) / 255.0
                               green:((rgb >> 8) & 0xFF) / 255.0
                                blue:(rgb & 0xFF) / 255.0
                               alpha:1];
}

// Inline hex like the other accents (docs/notes/ui.md): the accent, the
// error color (VS Code's testing.iconFailed) and the developer amber for a
// call that waits for the user.
static const unsigned kAccent = 0x4EA1F7;
static const unsigned kProblem = 0xF14C4C;
static const unsigned kWaiting = 0xE8A33D;
static const CGFloat kHeaderH = 30;
static const CGFloat kMaxComposerLines = 10;
static const NSTimeInterval kDrawEvery = 0.08;

// The composer: a text view that wraps, with a placeholder.
@interface MCComposerView : NSTextView
@property(nonatomic, copy) NSString *placeholder;
@property(nonatomic, strong) NSColor *placeholderColor;
@end
@implementation MCComposerView
- (void)drawRect:(NSRect)r {
    [super drawRect:r];
    if (self.string.length || !self.placeholder.length) return;
    const NSPoint o = self.textContainerOrigin;
    [self.placeholder drawAtPoint:NSMakePoint(o.x + self.textContainer.lineFragmentPadding, o.y)
                   withAttributes:@{NSFontAttributeName: self.font,
                                    NSForegroundColorAttributeName:
                                        self.placeholderColor ?: NSColor.grayColor}];
}
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
@end

// The conversation: read-only, selectable, takes the first click.
@interface MCTranscriptView : NSTextView
@end
@implementation MCTranscriptView
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
@end

@implementation MCConversationPane {
    NSTextField *_name, *_title, *_status;
    NSButton *_agentButton, *_send;
    NSView *_headLine, *_composerLine;
    NSScrollView *_scroll, *_box;
    MCTranscriptView *_transcript;
    MCComposerView *_composer;
    NSColor *_text, *_background, *_field;
    BOOL _drawScheduled;
    CFAbsoluteTime _lastDraw;
    uint64_t _drawnVersion;
    BOOL _drawnOnce;
}

- (BOOL)isFlipped { return YES; }
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }

static NSTextView *MakeTextView(Class cls, NSRect frame) {
    // TextKit 1, built by hand, as the other bars' boxes are.
    NSTextStorage *storage = [NSTextStorage new];
    NSLayoutManager *lm = [NSLayoutManager new];
    [storage addLayoutManager:lm];
    NSTextContainer *tc = [[NSTextContainer alloc] initWithSize:NSMakeSize(frame.size.width, CGFLOAT_MAX)];
    tc.widthTracksTextView = YES;
    [lm addTextContainer:tc];
    NSTextView *tv = [[cls alloc] initWithFrame:frame textContainer:tc];
    tv.richText = NO;
    tv.importsGraphics = NO;
    tv.usesFontPanel = NO;
    tv.automaticQuoteSubstitutionEnabled = NO;
    tv.automaticDashSubstitutionEnabled = NO;
    tv.automaticTextReplacementEnabled = NO;
    tv.verticallyResizable = YES;
    tv.horizontallyResizable = NO;
    tv.autoresizingMask = NSViewWidthSizable;
    tv.minSize = NSMakeSize(0, 0);
    tv.maxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
    return tv;
}

static NSScrollView *MakeScroll(NSView *doc) {
    NSScrollView *s = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 200, 100)];
    s.hasVerticalScroller = YES;
    s.autohidesScrollers = YES;
    s.borderType = NSNoBorder;
    s.drawsBackground = NO;
    s.documentView = doc;
    return s;
}

- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self = [super initWithFrame:frame])) return nil;
    self.wantsLayer = YES;
    _name = [NSTextField labelWithString:@"Antigravity"];
    _title = [NSTextField labelWithString:@""];
    _title.lineBreakMode = NSLineBreakByTruncatingTail;
    _status = [NSTextField wrappingLabelWithString:@""];
    _status.selectable = YES;
    _agentButton = [NSButton buttonWithTitle:@"Stop" target:self action:@selector(agentPressed:)];
    _agentButton.bezelStyle = NSBezelStyleRounded;
    _agentButton.controlSize = NSControlSizeSmall;
    _send = [NSButton buttonWithTitle:@"Send" target:self action:@selector(sendPressed:)];
    _send.bezelStyle = NSBezelStyleRounded;
    _send.controlSize = NSControlSizeSmall;
    _send.toolTip = @"Send (Return)";
    _headLine = [NSView new];
    _headLine.wantsLayer = YES;
    _composerLine = [NSView new];
    _composerLine.wantsLayer = YES;

    _transcript = (MCTranscriptView *)MakeTextView(MCTranscriptView.class, NSMakeRect(0, 0, 300, 100));
    _transcript.editable = NO;
    _transcript.selectable = YES;
    _transcript.drawsBackground = NO;
    _transcript.textContainerInset = NSMakeSize(10, 8);
    _scroll = MakeScroll(_transcript);

    _composer = (MCComposerView *)MakeTextView(MCComposerView.class, NSMakeRect(0, 0, 300, 24));
    _composer.allowsUndo = YES;
    _composer.textContainerInset = NSMakeSize(4, 4);
    _composer.delegate = self;
    _composer.drawsBackground = YES;
    _box = MakeScroll(_composer);
    _box.wantsLayer = YES;
    _box.layer.cornerRadius = 5;
    _box.layer.borderWidth = 1;
    _box.layer.masksToBounds = YES;

    for (NSView *v in @[_name, _title, _agentButton, _headLine, _status, _scroll, _composerLine,
                        _box, _send])
        [self addSubview:v];
    [self applyFonts];
    [self setBackground:CPHex(0x1F1F1F) text:CPHex(0xCCCCCC) field:CPHex(0x181818)];
    return self;
}

- (NSTextView *)composer { return _composer; }
- (NSTextView *)transcript { return _transcript; }
- (NSButton *)sendButton { return _send; }
- (NSButton *)agentButton { return _agentButton; }
- (NSTextField *)statusLabel { return _status; }
- (NSTextField *)titleLabel { return _title; }

- (void)setAskBar:(MCConversationAskBar *)bar {
    [_askBar removeFromSuperview];
    _askBar = bar;
    if (!bar) return;
    bar.hidden = !_asking;
    [self addSubview:bar];
    __weak MCConversationPane *weakSelf = self;
    bar.onResize = ^{ weakSelf.needsLayout = YES; };
    [bar setBackground:_background text:_text field:_field];
}

- (void)setAsking:(BOOL)asking {
    if (_asking == asking) return;
    _asking = asking;
    // Asked before the views are hidden: hiding one takes the keyboard off it.
    NSResponder *fr = self.window.firstResponder;
    NSView *from = asking ? (NSView *)_box : (NSView *)_askBar;
    const BOOL moves = [fr isKindOfClass:NSView.class] && [(NSView *)fr isDescendantOf:from];
    _askBar.hidden = !asking;
    _box.hidden = asking;
    _send.hidden = asking;
    self.needsLayout = YES;
    if (moves) [self focusComposer];
}

// The Agents panel's font size (agents.font-size), for the pane's text.
- (NSFont *)font:(CGFloat)design weight:(NSFontWeight)w {
    return MCPanelFont(FontElement::Agents, design, w);
}

- (void)applyFonts {
    _name.font = [self font:12 weight:NSFontWeightSemibold];
    _title.font = [self font:12 weight:NSFontWeightRegular];
    _status.font = [self font:11 weight:NSFontWeightRegular];
    _composer.font = [self font:13 weight:NSFontWeightRegular];
    MCPanelButton(_agentButton, FontElement::Agents, 11);
    MCPanelButton(_send, FontElement::Agents, 11);
}

- (void)setBackground:(NSColor *)background text:(NSColor *)text field:(NSColor *)field {
    _background = background;
    _text = text;
    _field = field;
    [self applyFonts];
    self.layer.backgroundColor = background.CGColor;
    NSColor *muted = [text colorWithAlphaComponent:0.6];
    NSColor *line = [text colorWithAlphaComponent:0.15];
    _name.textColor = text;
    _title.textColor = muted;
    _headLine.layer.backgroundColor = line.CGColor;
    _composerLine.layer.backgroundColor = line.CGColor;
    _composer.backgroundColor = field;
    _box.backgroundColor = field;
    _box.layer.borderColor = [CPHex(kAccent) colorWithAlphaComponent:0.6].CGColor;
    _composer.textColor = text;
    _composer.insertionPointColor = text;
    _composer.placeholderColor = [text colorWithAlphaComponent:0.4];
    _composer.typingAttributes = @{NSFontAttributeName: _composer.font,
                                   NSForegroundColorAttributeName: text};
    _transcript.insertionPointColor = text;
    [_askBar setBackground:background text:text field:field];
    _drawnOnce = NO;   // the conversation's colors too
    [self redraw];
}

// ---------------------------------------------------------------- drawing
- (void)sessionChanged {
    if (_drawScheduled) return;
    const NSTimeInterval since = CFAbsoluteTimeGetCurrent() - _lastDraw;
    const NSTimeInterval wait = since >= kDrawEvery ? 0 : kDrawEvery - since;
    _drawScheduled = YES;
    __weak MCConversationPane *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(wait * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
                       MCConversationPane *s = weakSelf;
                       if (!s) return;
                       s->_drawScheduled = NO;
                       [s redraw];
                   });
}

- (NSAttributedString *)rowsText:(const Acp::Pane &)m {
    NSMutableAttributedString *out = [NSMutableAttributedString new];
    NSColor *text = _text ?: NSColor.textColor;
    NSColor *muted = [text colorWithAlphaComponent:0.6];
    NSFont *body = [self font:13 weight:NSFontWeightRegular];
    NSFont *label = [self font:11 weight:NSFontWeightSemibold];
    NSFont *small = [self font:12 weight:NSFontWeightRegular];
    NSFont *italic = [[NSFontManager sharedFontManager] convertFont:small toHaveTrait:NSItalicFontMask];
    auto para = ^NSMutableParagraphStyle *(CGFloat before) {
        NSMutableParagraphStyle *p = [NSMutableParagraphStyle new];
        p.paragraphSpacingBefore = before;
        p.paragraphSpacing = 2;
        return p;
    };
    auto add = ^(NSString *s, NSDictionary *attrs) {
        [out appendAttributedString:[[NSAttributedString alloc] initWithString:s attributes:attrs]];
    };
    BOOL first = YES;
    for (const Acp::PaneRow &row : m.rows()) {
        if (!first) add(@"\n", @{NSFontAttributeName: body});
        const CGFloat gap = first ? 0 : 6;
        first = NO;
        switch (row.kind) {
        case Acp::PaneRow::Kind::User: {
            add(@"You\n", @{NSFontAttributeName: label,
                            NSForegroundColorAttributeName: CPHex(kAccent),
                            NSParagraphStyleAttributeName: para(gap + 6)});
            add(CPNS(row.text), @{NSFontAttributeName: body,
                                  NSForegroundColorAttributeName: row.pending ? muted : text,
                                  NSParagraphStyleAttributeName: para(0)});
            if (row.pending)
                add([NSString stringWithFormat:@"  (%@)", CPNS(row.pendingWhy)],
                    @{NSFontAttributeName: italic, NSForegroundColorAttributeName: muted});
            break;
        }
        case Acp::PaneRow::Kind::Agent:
            add(CPNS(row.text), @{NSFontAttributeName: body,
                                  NSForegroundColorAttributeName: text,
                                  NSParagraphStyleAttributeName: para(gap)});
            break;
        case Acp::PaneRow::Kind::Tool: {
            NSColor *stateColor = row.problem ? CPHex(kProblem)
                                : row.state == "waiting for you" ? CPHex(kWaiting)
                                : row.state == "running" ? CPHex(kAccent)
                                                         : muted;
            add([NSString stringWithFormat:@"▸ %@  %@", CPNS(Acp::toolKindWord(row.toolKind)),
                                           CPNS(row.text)],
                @{NSFontAttributeName: small, NSForegroundColorAttributeName: muted,
                  NSParagraphStyleAttributeName: para(gap)});
            add([NSString stringWithFormat:@"  · %@", CPNS(row.state)],
                @{NSFontAttributeName: small, NSForegroundColorAttributeName: stateColor});
            break;
        }
        case Acp::PaneRow::Kind::Notice:
            add(CPNS(row.text), @{NSFontAttributeName: italic,
                                  NSForegroundColorAttributeName: row.problem ? CPHex(kProblem)
                                                                              : muted,
                                  NSParagraphStyleAttributeName: para(gap)});
            break;
        }
    }
    return out;
}

- (void)redraw {
    _lastDraw = CFAbsoluteTimeGetCurrent();
    MCConversationSession *session = self.session;
    if (!session) return;
    const Acp::Pane &m = session.model;
    NSString *agentName = m.agent().name.empty() ? @"Antigravity" : CPNS(m.agent().name);
    _name.stringValue = agentName;
    _title.stringValue = CPNS(m.title());
    _title.toolTip = _title.stringValue.length ? _title.stringValue : nil;
    const BOOL running = session.processRunning;
    _agentButton.title = running ? @"Stop" : @"Start";
    _agentButton.toolTip = [NSString stringWithFormat:running ? @"Stop %@ (its process)"
                                                               : @"Start %@",
                                                      agentName];
    MCPanelButton(_agentButton, FontElement::Agents, 11);
    const BOOL turn = m.turnRunning() || !m.canSubmit();
    _send.title = turn ? @"Stop" : @"Send";
    _send.toolTip = turn ? @"Stop the turn" : @"Send (Return)";
    MCPanelButton(_send, FontElement::Agents, 11);
    _composer.placeholder = [NSString stringWithFormat:
        @"Ask %@. Return sends; Shift Return adds a line.", agentName];
    _composer.needsDisplay = YES;
    NSString *status = CPNS(m.status());
    if (![_status.stringValue isEqualToString:status]) {
        _status.stringValue = status;
        self.needsLayout = YES;
    }
    _status.textColor = m.statusIsProblem() ? CPHex(kProblem)
                                            : [(_text ?: NSColor.textColor) colorWithAlphaComponent:0.6];
    _status.hidden = status.length == 0;
    if (_drawnOnce && m.version() == _drawnVersion) return;
    _drawnOnce = YES;
    _drawnVersion = m.version();
    // Kept at the end while it was there, as a terminal keeps its last line.
    NSClipView *clip = _scroll.contentView;
    const BOOL atEnd = NSMaxY(clip.bounds) >= NSHeight(_transcript.frame) - 8;
    [_transcript.textStorage setAttributedString:[self rowsText:m]];
    if (atEnd) [_transcript scrollRangeToVisible:NSMakeRange(_transcript.string.length, 0)];
}

// ----------------------------------------------------------------- layout
- (CGFloat)composerHeightForWidth:(CGFloat)width {
    NSLayoutManager *lm = _composer.layoutManager;
    NSTextContainer *tc = _composer.textContainer;
    const NSSize inset = _composer.textContainerInset;
    (void)width;
    [lm ensureLayoutForTextContainer:tc];
    const CGFloat line = [lm defaultLineHeightForFont:_composer.font];
    const CGFloat h = MIN(MAX(ceil([lm usedRectForTextContainer:tc].size.height), line),
                          line * kMaxComposerLines);
    return h + 2 * inset.height;
}

// The conversation stays at its end when the place it has gets smaller (a
// request's bar, a longer draft), if it was there.
- (void)layout {
    [super layout];
    NSClipView *clip = _scroll.contentView;
    const BOOL atEnd = NSMaxY(clip.bounds) >= NSHeight(_transcript.frame) - 8;
    [self placeViews];
    if (atEnd) [_transcript scrollRangeToVisible:NSMakeRange(_transcript.string.length, 0)];
}

- (void)placeViews {
    const NSRect b = self.bounds;
    const CGFloat W = NSWidth(b), H = NSHeight(b);
    // Header: the name, the title, the agent's own Start or Stop.
    [_agentButton sizeToFit];
    const NSSize ab = _agentButton.frame.size;
    _agentButton.frame = NSMakeRect(W - 8 - ab.width, round((kHeaderH - ab.height) / 2), ab.width,
                                    ab.height);
    [_name sizeToFit];
    const CGFloat nw = ceil(NSWidth(_name.frame)), nh = ceil(NSHeight(_name.frame));
    _name.frame = NSMakeRect(10, round((kHeaderH - nh) / 2), nw, nh);
    const CGFloat tx = 10 + nw + 8;
    _title.frame = NSMakeRect(tx, round((kHeaderH - nh) / 2), MAX(0, NSMinX(_agentButton.frame) - 8 - tx),
                              nh);
    _headLine.frame = NSMakeRect(0, kHeaderH, W, 1);
    CGFloat y = kHeaderH + 1;
    if (!_status.hidden) {
        const CGFloat sw = MAX(40, W - 20);
        _status.preferredMaxLayoutWidth = sw;
        const CGFloat sh = ceil([_status sizeThatFits:NSMakeSize(sw, CGFLOAT_MAX)].height);
        _status.frame = NSMakeRect(10, y + 6, sw, sh);
        y += sh + 10;
    }
    // The composer at the foot, or the request's bar in its place.
    if (_asking) {
        const CGFloat barW = MAX(40, W - 20);
        const CGFloat barH = [_askBar heightForWidth:barW most:MAX(MIN(H - y - 14, 220), (H - y) * 0.6)];
        const CGFloat barY = MAX(y + 4, H - 10 - barH);
        _askBar.frame = NSMakeRect(10, barY, barW, barH);
        _composerLine.frame = NSMakeRect(0, barY - 10, W, 1);
        _scroll.frame = NSMakeRect(0, y, W, MAX(0, barY - 10 - y));
        return;
    }
    [_send sizeToFit];
    const NSSize sb = _send.frame.size;
    const CGFloat boxW = MAX(40, W - 20 - sb.width - 8);
    const CGFloat boxH = MIN([self composerHeightForWidth:boxW], MAX(24, (H - y) / 2));
    const CGFloat boxY = H - 10 - boxH;
    _box.frame = NSMakeRect(10, boxY, boxW, boxH);
    _send.frame = NSMakeRect(W - 10 - sb.width, boxY + boxH - sb.height - 1, sb.width, sb.height);
    _composerLine.frame = NSMakeRect(0, boxY - 10, W, 1);
    _scroll.frame = NSMakeRect(0, y, W, MAX(0, boxY - 10 - y));
}

// ----------------------------------------------------------------- input
- (void)focusComposer {
    [self.window makeFirstResponder:_asking ? (NSResponder *)_askBar : _composer];
}

- (BOOL)hasKeyboard {
    NSResponder *fr = self.window.firstResponder;
    return [fr isKindOfClass:NSView.class] && [(NSView *)fr isDescendantOf:self];
}

- (void)sendPressed:(id)sender {
    (void)sender;
    MCConversationSession *session = self.session;
    if (!session || _asking) return;
    const Acp::Pane &m = session.model;
    if (m.turnRunning() || !m.canSubmit()) {
        [session cancel];
        return;
    }
    NSString *text = _composer.string;
    if (![text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length)
        return;
    if ([session submit:[text copy]]) {
        _composer.string = @"";
        [self textDidChange:[NSNotification notificationWithName:NSTextDidChangeNotification
                                                          object:_composer]];
    }
    [self redraw];
}

- (void)agentPressed:(id)sender {
    (void)sender;
    MCConversationSession *session = self.session;
    if (session.processRunning) [session stop];
    else [session start];
    [self redraw];
}

- (void)textDidChange:(NSNotification *)note {
    (void)note;
    _composer.needsDisplay = YES;
    self.needsLayout = YES;
}

// Return sends, Shift or Option+Return adds a line, Esc clears the box
// (never stops the agent).
- (BOOL)textView:(NSTextView *)tv doCommandBySelector:(SEL)sel {
    if (tv != _composer) return NO;
    if (sel == @selector(insertNewline:)) {
        const NSEventModifierFlags f = NSApp.currentEvent.modifierFlags;
        if (!(f & (NSEventModifierFlagShift | NSEventModifierFlagOption))) {
            MCConversationSession *session = self.session;
            // While a turn runs Return does nothing; Stop is the button.
            if (session && session.model.canSubmit()) [self sendPressed:nil];
            return YES;
        }
        sel = @selector(insertLineBreak:);
    }
    if (sel == @selector(insertLineBreak:) || sel == @selector(insertNewlineIgnoringFieldEditor:)) {
        [tv insertText:@"\n" replacementRange:tv.selectedRange];
        return YES;
    }
    if (sel == @selector(cancelOperation:)) {
        if (tv.string.length) {
            [tv setSelectedRange:NSMakeRange(0, tv.string.length)];
            [tv insertText:@"" replacementRange:tv.selectedRange];
        }
        return YES;
    }
    return NO;
}

@end

// The menu item's title and whether it is on: the pane needs a harness with
// an ACP server (Antigravity); with Claude Code it says so and is off.
BOOL MCConversationValidateMenuItem(NSMenuItem *item) {
    const Settings &s = [AppSettings shared].settings;
    const AgentHarness::Kind kind = s.agentKind();
    const BOOL available = !AgentHarness::acpArguments(kind).empty();
    item.title = available ? @"Antigravity Conversation"
                           : @"Antigravity Conversation (needs agent.harness = antigravity)";
    return available;
}
