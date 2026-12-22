// ConversationPane.mm — see ConversationPane.h.
#import "ConversationPane.h"
#import "AppSettings.h"
#import "ConversationAskBar.h"
#import "ConversationChips.h"
#import "ConversationContext.h"
#import "ConversationModes.h"
#import "ConversationPicker.h"
#import "ConversationPlan.h"
#import "ConversationSession.h"
#import "ConversationTranscript.h"
#import "Lsp.h"   // MCDiagnosticColor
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

static const unsigned kAccent = 0x4EA1F7;   // inline hex like the other accents (docs/notes/ui.md)
static const CGFloat kHeaderH = 30;
static const CGFloat kMaxComposerLines = 10;
static const NSTimeInterval kDrawEvery = 0.08;

static NSArray<NSPasteboardType> *TakenTypes(void) {
    return @[NSPasteboardTypeFileURL, NSPasteboardTypePNG, NSPasteboardTypeTIFF];
}

// The composer: a text view that wraps, with a placeholder. Files and
// pictures pasted or dropped there become chips (ConversationContext.h).
@interface MCComposerView : NSTextView
@property(nonatomic, copy) NSString *placeholder;
@property(nonatomic, strong) NSColor *placeholderColor;
@property(nonatomic, weak) MCConversationPane *pane;
@end
@implementation MCComposerView
- (void)paste:(id)sender {
    if (![self.pane.context take:NSPasteboard.generalPasteboard dropped:NO]) [super paste:sender];
}
- (BOOL)validateUserInterfaceItem:(id<NSValidatedUserInterfaceItem>)item {
    if (item.action == @selector(paste:) &&
        [MCConversationContext canTake:NSPasteboard.generalPasteboard dropped:NO])
        return YES;
    return [super validateUserInterfaceItem:item];
}
- (NSArray<NSPasteboardType> *)acceptableDragTypes {
    return [[super acceptableDragTypes] ?: @[] arrayByAddingObjectsFromArray:TakenTypes()];
}
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info {
    const NSDragOperation op = [self.pane draggingEntered:info];
    return op != NSDragOperationNone ? op : [super draggingEntered:info];
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info {
    const NSDragOperation op = [self.pane draggingUpdated:info];
    return op != NSDragOperationNone ? op : [super draggingUpdated:info];
}
- (void)draggingExited:(id<NSDraggingInfo>)info {
    [self.pane draggingExited:info];
    [super draggingExited:info];
}
- (BOOL)prepareForDragOperation:(id<NSDraggingInfo>)info {
    return [self.pane prepareForDragOperation:info] || [super prepareForDragOperation:info];
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    return [self.pane performDragOperation:info] || [super performDragOperation:info];
}
- (BOOL)becomeFirstResponder {
    const BOOL took = [super becomeFirstResponder];
    // A conversation from before a restart, wanted now.
    if (took) [self.pane.session wake];
    return took;
}
- (BOOL)resignFirstResponder {
    const BOOL gone = [super resignFirstResponder];
    if (gone) [self.pane.context composerLeft];
    return gone;
}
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

// The box's border, over it: a scroll view's own layer loses its border when
// AppKit next displays it with a background.
@interface MCBoxEdge : NSView
@end
@implementation MCBoxEdge
- (NSView *)hitTest:(NSPoint)p { (void)p; return nil; }
@end

@implementation MCConversationPane {
    MCBoxEdge *_edge;
    NSTextField *_name, *_title, *_status;
    NSButton *_agentButton, *_menuButton, *_send;
    NSView *_headLine, *_composerLine;
    NSScrollView *_scroll, *_box;
    MCConversationTranscript *_transcript;
    MCConversationPlanView *_plan;
    MCConversationModesView *_modes;
    MCContextMeterView *_meter;
    MCComposerView *_composer;
    NSColor *_text, *_background, *_field;
    BOOL _drawScheduled, _planShown, _dropping;
    CFAbsoluteTime _lastDraw;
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
    _agentButton = [NSButton buttonWithTitle:@"Start" target:self action:@selector(agentPressed:)];
    _agentButton.bezelStyle = NSBezelStyleRounded;
    _agentButton.controlSize = NSControlSizeSmall;
    _menuButton = [NSButton buttonWithTitle:@"" target:self action:@selector(menuPressed:)];
    _menuButton.bordered = NO;
    _menuButton.image = [NSImage imageWithSystemSymbolName:@"ellipsis" accessibilityDescription:nil];
    _menuButton.imagePosition = NSImageOnly;
    _send = [NSButton buttonWithTitle:@"Send" target:self action:@selector(sendPressed:)];
    _send.bezelStyle = NSBezelStyleRounded;
    _send.controlSize = NSControlSizeSmall;
    _send.toolTip = @"Send (Return)";
    _headLine = [NSView new];
    _headLine.wantsLayer = YES;
    _meter = [[MCContextMeterView alloc] initWithFrame:NSZeroRect];
    _meter.hidden = YES;
    _plan = [[MCConversationPlanView alloc] initWithFrame:NSZeroRect];
    _plan.hidden = YES;
    _modes = [[MCConversationModesView alloc] initWithFrame:NSZeroRect];
    __weak MCConversationPane *weakSelf = self;
    _modes.onPick = ^(const std::string &picker, const std::string &value) {
        [weakSelf.session pick:picker value:value];
        [weakSelf redraw];
    };
    _composerLine = [NSView new];
    _composerLine.wantsLayer = YES;

    _transcript = [MCConversationTranscript transcriptWithFrame:NSMakeRect(0, 0, 300, 100)];
    _scroll = MakeScroll(_transcript);

    _composer = (MCComposerView *)MakeTextView(MCComposerView.class, NSMakeRect(0, 0, 300, 24));
    _composer.allowsUndo = YES;
    _composer.textContainerInset = NSMakeSize(4, 4);
    _composer.delegate = self;
    _composer.drawsBackground = YES;
    _composer.pane = self;
    _box = MakeScroll(_composer);
    _box.wantsLayer = YES;
    _box.layer.cornerRadius = 5;
    _box.layer.masksToBounds = YES;
    _edge = [MCBoxEdge new];
    _edge.wantsLayer = YES;
    _edge.layer.cornerRadius = 5;

    for (NSView *v in @[_name, _title, _meter, _agentButton, _menuButton, _headLine, _status, _scroll, _plan,
                        _composerLine, _box, _edge, _send, _modes])
        [self addSubview:v];
    [self registerForDraggedTypes:TakenTypes()];
    [self applyFonts];
    [self setBackground:CPHex(0x1F1F1F) text:CPHex(0xCCCCCC) field:CPHex(0x181818)];
    return self;
}

- (NSTextView *)composer { return _composer; }
- (MCConversationTranscript *)transcript { return _transcript; }
- (MCConversationPlanView *)planView { return _plan; }
- (MCConversationModesView *)modesView { return _modes; }
- (MCContextMeterView *)meterView { return _meter; }
- (void)setSession:(MCConversationSession *)session {
    _session = session;
    _transcript.session = session;
}
- (NSButton *)sendButton { return _send; }
- (NSButton *)agentButton { return _agentButton; }
- (NSButton *)menuButton { return _menuButton; }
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

- (void)setContext:(MCConversationContext *)context {
    [_context.chipsView removeFromSuperview];
    [_context.picker removeFromSuperview];
    _context = context;
    if (!context) return;
    [self addSubview:context.chipsView positioned:NSWindowBelow relativeTo:_box];
    [self addSubview:context.picker];   // over the conversation
    [context setBackground:_background text:_text];
}

- (void)setAsking:(BOOL)asking {
    if (_asking == asking) return;
    _asking = asking;
    // Asked before the views are hidden: hiding one takes the keyboard off it.
    NSResponder *fr = self.window.firstResponder;
    NSView *from = asking ? (NSView *)_box : (NSView *)_askBar;
    const BOOL moves = [fr isKindOfClass:NSView.class] && [(NSView *)fr isDescendantOf:from];
    _askBar.hidden = !asking;
    _box.hidden = _edge.hidden = asking;
    _send.hidden = asking;
    _context.chipsView.hidden = asking;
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
    _menuButton.symbolConfiguration =
        [NSImageSymbolConfiguration configurationWithPointSize:MCPanelPoints(FontElement::Agents, 13)
                                                        weight:NSFontWeightRegular];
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
    [self drawBoxBorder];
    _composer.textColor = text;
    _composer.insertionPointColor = text;
    _composer.placeholderColor = [text colorWithAlphaComponent:0.4];
    _composer.typingAttributes = @{NSFontAttributeName: _composer.font,
                                   NSForegroundColorAttributeName: text};
    [_transcript setTextColorOfRows:text];
    [_plan setTextColor:text];
    [_meter setTextColor:text];
    [_modes setTextColor:text];
    _menuButton.contentTintColor = muted;
    [_context setBackground:background text:text];
    [_askBar setBackground:background text:text field:field];
    [self redraw];
    self.needsLayout = YES;
}

// ---------------------------------------------------------------- drawing
- (void)sessionChanged {
    if (_drawScheduled) return;
    const NSTimeInterval since = CFAbsoluteTimeGetCurrent() - _lastDraw;
    // A draw that takes long (a table of thousands of rows streaming in) is
    // made less often, so typing keeps its share of the main thread.
    const NSTimeInterval every = MIN(MAX(kDrawEvery, 4 * _transcript.lastUpdateMilliseconds / 1000), 1.0);
    const NSTimeInterval wait = since >= every ? 0 : every - since;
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
    // One button says Stop, the turn's: stopping the agent is in the menu.
    _agentButton.hidden = running;
    _agentButton.toolTip = [@"Start " stringByAppendingString:agentName];
    _menuButton.toolTip = @"New Conversation, Open Past Conversation…";
    _menuButton.accessibilityLabel = [agentName stringByAppendingString:@" menu"];
    const BOOL turn = m.turnRunning() || !m.canSubmit();
    _send.title = turn ? @"Stop" : @"Send";
    _send.toolTip = turn ? @"Stop this turn; what it has done stays" : @"Send (Return)";
    _send.accessibilityLabel = turn ? @"Stop the turn" : @"Send";
    MCPanelButton(_send, FontElement::Agents, 11);
    _composer.placeholder = [NSString stringWithFormat:
        @"Ask %@. Return sends; Shift Return adds a line.", agentName];
    _composer.needsDisplay = YES;
    NSString *status = CPNS(m.status());
    if (![_status.stringValue isEqualToString:status]) {
        _status.stringValue = status;
        self.needsLayout = YES;
    }
    _status.textColor = m.statusIsProblem() ? MCDiagnosticColor(1)
                                            : [(_text ?: NSColor.textColor) colorWithAlphaComponent:0.6];
    _status.hidden = status.length == 0;
    [_meter showMeter:m.contextMeter()];
    [_modes showPickers:m.pickers()];
    const Acp::PlanSummary plan = m.planSummary();
    if (plan.shown) [_plan showPlan:m.plan() summary:plan];
    _planShown = plan.shown;
    [_context sessionChanged];
    self.needsLayout = YES;   // the title's, the meter's and the plan's sizes
    [_transcript update];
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
    const BOOL atEnd = _transcript.atEnd;
    const NSRect was = _scroll.frame;
    [self placeViews];
    if (atEnd && !NSEqualRects(_scroll.frame, was)) {
        [_transcript.layoutManager ensureLayoutForTextContainer:_transcript.textContainer];
        [_transcript scrollToEnd];
    }
}

- (void)placeViews {
    const NSRect b = self.bounds;
    const CGFloat W = NSWidth(b), H = NSHeight(b);
    // Header: the name, the title, the agent's Start, or its menu.
    [_agentButton sizeToFit];
    const NSSize ab = _agentButton.frame.size;
    _menuButton.frame = NSMakeRect(W - 6 - kHeaderH, 0, kHeaderH, kHeaderH);
    _agentButton.frame = NSMakeRect(NSMinX(_menuButton.frame) - 2 - ab.width,
                                    round((kHeaderH - ab.height) / 2), ab.width, ab.height);
    [_name sizeToFit];
    const CGFloat nw = ceil(NSWidth(_name.frame)), nh = ceil(NSHeight(_name.frame));
    _name.frame = NSMakeRect(10, round((kHeaderH - nh) / 2), nw, nh);
    CGFloat right = _agentButton.hidden ? NSMinX(_menuButton.frame) - 2 : NSMinX(_agentButton.frame) - 8;
    if (!_meter.hidden) {
        const NSSize ms = _meter.fittingSize;
        _meter.frame = NSMakeRect(right - ms.width, 0, ms.width, kHeaderH);
        _meter.needsLayout = YES;
        right -= ms.width + 8;
    }
    // Too narrow for both, the title goes before the agent's name.
    _name.hidden = _title.stringValue.length && right - (10 + nw + 8) < 80;
    const CGFloat tx = _name.hidden ? 10 : 10 + nw + 8;
    _title.frame = NSMakeRect(tx, round((kHeaderH - nh) / 2), MAX(0, right - tx), nh);
    _headLine.frame = NSMakeRect(0, kHeaderH, W, 1);
    CGFloat y = kHeaderH + 1;
    if (!_status.hidden) {
        const CGFloat sw = MAX(40, W - 20);
        _status.preferredMaxLayoutWidth = sw;
        const CGFloat sh = ceil([_status sizeThatFits:NSMakeSize(sw, CGFLOAT_MAX)].height);
        _status.frame = NSMakeRect(10, y + 6, sw, sh);
        y += sh + 10;
    }
    // The pickers at the very foot, so the mode shows whatever is over them.
    const CGFloat modesH = [_modes heightForWidth:MAX(40, W - 20)];
    const CGFloat foundation = modesH > 0 ? H - 6 - modesH : H - 4;
    _modes.hidden = modesH <= 0;
    _modes.frame = NSMakeRect(10, foundation, MAX(40, W - 20), modesH);
    // The composer over them, or the request's bar in its place.
    _plan.hidden = !_planShown || _asking;
    if (_asking) {
        const CGFloat barW = MAX(40, W - 20);
        const CGFloat barH = [_askBar heightForWidth:barW most:MAX(MIN(H - y - 14, 220), (H - y) * 0.6)];
        const CGFloat barY = MAX(y + 4, foundation - 6 - barH);
        _askBar.frame = NSMakeRect(10, barY, barW, barH);
        _composerLine.frame = NSMakeRect(0, barY - 10, W, 1);
        _scroll.frame = NSMakeRect(0, y, W, MAX(0, barY - 10 - y));
        return;
    }
    [_send sizeToFit];
    const NSSize sb = _send.frame.size;
    const CGFloat boxW = MAX(40, W - 20 - sb.width - 8);
    const CGFloat boxH = MIN([self composerHeightForWidth:boxW], MAX(24, (foundation - y) / 2));
    const CGFloat boxY = foundation - 6 - boxH;
    _box.frame = _edge.frame = NSMakeRect(10, boxY, boxW, boxH);
    _send.frame = NSMakeRect(W - 10 - sb.width, boxY + boxH - sb.height - 1, sb.width, sb.height);
    // The chips over the box, and the list of "@" or "/" over them.
    CGFloat foot = boxY - 10;
    MCConversationChipsView *chips = _context.chipsView;
    const CGFloat chipsW = MAX(40, W - 20);
    const CGFloat chipsH = [chips heightForWidth:chipsW most:round((foot - y) * 0.35)];
    chips.hidden = chipsH <= 0;
    CGFloat over = boxY - 4;
    if (chipsH > 0) {
        chips.frame = NSMakeRect(10, boxY - 6 - chipsH, chipsW, chipsH);
        chips.needsLayout = YES;
        foot = boxY - 6 - chipsH - 8;
        over = NSMinY(chips.frame) - 4;
    }
    MCConversationPicker *picker = _context.picker;
    const CGFloat listH = MIN(picker.wantedHeight, MAX(0, over - y - 4));
    picker.frame = NSMakeRect(10, over - listH, chipsW, listH);
    if (!_plan.hidden) {
        const CGFloat planH = [_plan heightForWidth:W most:round((foot - y) * 0.35)];
        foot -= planH;
        _plan.frame = NSMakeRect(0, foot + 1, W, planH - 1);
    }
    _composerLine.frame = NSMakeRect(0, foot, W, 1);
    _scroll.frame = NSMakeRect(0, y, W, MAX(0, foot - y));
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
    if (_context ? [_context submit:[text copy]] : [session submit:[text copy]]) {
        [_transcript scrollToEnd];   // to what was sent, wherever the reader was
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

// The header's menu. New and Open Past are the window's commands.
- (NSMenu *)agentMenu {
    NSMenu *m = [NSMenu new];
    [m addItemWithTitle:@"New Conversation" action:@selector(newConversation:) keyEquivalent:@""];
    [m addItemWithTitle:@"Open Past Conversation…" action:@selector(openPastConversation:)
          keyEquivalent:@""];
    if (!self.session.processRunning) return m;
    [m addItem:[NSMenuItem separatorItem]];
    const std::string name = self.session ? self.session.model.agent().name : "";
    NSMenuItem *stop = [m addItemWithTitle:[@"Stop " stringByAppendingString:name.empty() ? @"Antigravity"
                                                                                          : CPNS(name)]
                                    action:@selector(agentPressed:) keyEquivalent:@""];
    stop.target = self;
    stop.toolTip = @"End its process. The conversation stays, and the next message starts it again.";
    return m;
}

- (void)menuPressed:(id)sender {
    (void)sender;
    NSMenu *m = [self agentMenu];
    [m popUpMenuPositioningItem:nil
                     atLocation:NSMakePoint(NSMaxX(_menuButton.frame) - m.size.width,
                                            NSMaxY(_menuButton.frame))
                         inView:self];
}

- (BOOL)hasDraft {
    return [_composer.string stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]
               .length > 0 ||
           _context.hasOwnChips;
}

- (void)textDidChange:(NSNotification *)note {
    (void)note;
    [self.session noteUse];   // the idle clock starts again
    _composer.needsDisplay = YES;
    self.needsLayout = YES;
    [_context composerChanged:YES];
}

- (void)textViewDidChangeSelection:(NSNotification *)note {
    (void)note;
    // Typing moves the caret before textDidChange: says the text did.
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(caretMoved) object:nil];
    [self performSelector:@selector(caretMoved) withObject:nil afterDelay:0
                  inModes:@[NSRunLoopCommonModes]];
}
- (void)caretMoved { [_context composerChanged:NO]; }

// ---- files and pictures dropped anywhere on the pane
- (NSDragOperation)draggingEntered:(id<NSDraggingInfo>)info {
    if (_asking || !_context || ![MCConversationContext canTake:info.draggingPasteboard dropped:YES])
        return NSDragOperationNone;
    const NSDragOperation mask = info.draggingSourceOperationMask;
    for (NSDragOperation op : {NSDragOperationCopy, NSDragOperationGeneric, NSDragOperationLink}) {
        if (!(mask & op)) continue;
        [self setDropping:YES];
        return op;
    }
    return NSDragOperationNone;
}
- (NSDragOperation)draggingUpdated:(id<NSDraggingInfo>)info { return [self draggingEntered:info]; }
- (void)draggingExited:(id<NSDraggingInfo>)info {
    (void)info;
    [self setDropping:NO];
}
- (BOOL)prepareForDragOperation:(id<NSDraggingInfo>)info {
    return [self draggingEntered:info] != NSDragOperationNone;
}
- (BOOL)performDragOperation:(id<NSDraggingInfo>)info {
    [self setDropping:NO];
    if (_asking || ![_context take:info.draggingPasteboard dropped:YES]) return NO;
    [self focusComposer];
    return YES;
}
// The box's border says where it goes.
- (void)setDropping:(BOOL)dropping {
    if (dropping == _dropping) return;
    _dropping = dropping;
    [self drawBoxBorder];
}
- (void)drawBoxBorder {
    _edge.layer.borderWidth = _dropping ? 2 : 1;
    _edge.layer.borderColor = [CPHex(kAccent) colorWithAlphaComponent:_dropping ? 1 : 0.6].CGColor;
}

// Return sends, Shift or Option+Return adds a line, Shift+Tab goes to the
// next mode, Esc clears the box (never stops the agent).
- (BOOL)textView:(NSTextView *)tv doCommandBySelector:(SEL)sel {
    if (tv != _composer) return NO;
    // The list of "@" or "/" has Up, Down, Return, Tab and Esc while it is
    // there; Shift or Option+Return is still a new line.
    const BOOL newline = sel == @selector(insertNewline:) &&
        (NSApp.currentEvent.modifierFlags & (NSEventModifierFlagShift | NSEventModifierFlagOption));
    if (!newline && [_context takesCommand:sel]) return YES;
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
    if (sel == @selector(insertBacktab:)) {
        if (![self.session cycleMode]) NSBeep();
        [self redraw];
        return YES;
    }
    if (sel == @selector(cancelOperation:)) {
        // AppKit makes this of Command+. too, which is the turn's Stop.
        if (NSApp.currentEvent.type == NSEventTypeKeyDown &&
            (NSApp.currentEvent.modifierFlags & NSEventModifierFlagCommand))
            return YES;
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
BOOL MCConversationAvailable(void) {
    return !AgentHarness::acpArguments([AppSettings shared].settings.agentKind()).empty();
}

BOOL MCConversationValidateMenuItem(NSMenuItem *item) {
    const BOOL available = MCConversationAvailable();
    item.title = available ? @"Antigravity Conversation"
                           : @"Antigravity Conversation (needs agent.harness = antigravity)";
    return available;
}
