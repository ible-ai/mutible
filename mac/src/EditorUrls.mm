// EditorUrls.mm — see EditorUrls.h.
#import "EditorUrls.h"
#import "HoverHint.h"
#import "Lsp.h"
#include "TermLinks.h"

namespace {

const NSTimeInterval kRest = 0.5;   // the terminal's

BOOL CommandAlone(NSEventModifierFlags flags) {
    return (flags & (NSEventModifierFlagCommand | NSEventModifierFlagShift |
                     NSEventModifierFlagOption | NSEventModifierFlagControl)) ==
           NSEventModifierFlagCommand;
}

const NSRange kNone = {NSNotFound, 0};

}  // namespace

@implementation MCEditorUrls {
    __weak CodeTextView *_tv;
    NSPoint _pointer;        // in the window, as the last move had it
    BOOL _inside;            // the pointer is over the view
    BOOL _command;           // ⌘, and no other, is down
    NSRange _underlined;
    NSArray<NSValue *> *_drawnLines;
    BOOL _hand;
    NSRange _pressed;        // the URL the last ⌘-click opened
    NSTimer *_restTimer;
    id _flagsMonitor;
    BOOL _scrollQueued;
}

- (instancetype)initWithTextView:(CodeTextView *)tv {
    if ((self = [super init])) {
        _tv = tv;
        _underlined = _pressed = kNone;
    }
    return self;
}

- (void)dealloc {
    [_restTimer invalidate];
    if (_flagsMonitor) [NSEvent removeMonitor:_flagsMonitor];
    [[NSNotificationCenter defaultCenter] removeObserver:self];
}

- (NSRange)underlined { return _underlined; }
- (NSArray<NSValue *> *)drawnLines { return _drawnLines ?: @[]; }
- (BOOL)handShown { return _hand; }
- (NSString *)hintText { return [MCHoverHint textInView:_tv]; }

// ---------------------------------------------------------------- finding

- (NSString *)addressAtIndex:(NSUInteger)index range:(NSRange *)range {
    CodeTextView *tv = _tv;
    if (!self.onOpen || !tv.editable || index == NSNotFound) return nil;
    NSString *text = tv.string;
    TermLinks::Link link;
    const bool found = TermLinks::urlAt(
        text.length,
        [text](size_t start, size_t n, char16_t *out) {
            [text getCharacters:(unichar *)out range:NSMakeRange(start, n)];
        },
        index, link);
    if (!found) return nil;
    if (range) *range = NSMakeRange(link.start, link.length);
    return @(link.target.c_str());
}

// The URL drawn under a point of the window, where a press would reach the
// text: not under the find bar, a box or another pane over it.
- (NSString *)addressAtWindowPoint:(NSPoint)p range:(NSRange *)range {
    CodeTextView *tv = _tv;
    if (!tv.window || !tv.editable) return nil;
    NSView *hit = [tv.window.contentView.superview hitTest:p];
    if (![hit isDescendantOf:tv]) return nil;
    return [self addressAtIndex:[tv characterIndexUnderPoint:[tv convertPoint:p fromView:nil]]
                          range:range];
}

// ---------------------------------------------------------------- the mouse

- (BOOL)mouseDown:(NSEvent *)event {
    [self stopResting];
    if (!CommandAlone(event.modifierFlags)) return NO;
    CodeTextView *tv = _tv;
    NSRange range = kNone;
    const NSPoint p = [tv convertPoint:event.locationInWindow fromView:nil];
    NSString *address = [self addressAtIndex:[tv characterIndexUnderPoint:p] range:&range];
    if (!address) return NO;
    [self clear];
    // A double-click opens it once. The window server counts clicks by time
    // alone, so a quick press on another URL comes as a second click too.
    const BOOL again = event.clickCount > 1 && NSEqualRanges(range, _pressed);
    _pressed = range;
    if (!again) self.onOpen(address);
    return YES;
}

- (void)mouseMoved:(NSEvent *)event {
    _inside = YES;
    _pointer = event.locationInWindow;
    _command = CommandAlone(event.modifierFlags);
    [self stopResting];
    // NSTextView set its own pointer for the move: the hand goes up again.
    if (_command || _underlined.location != NSNotFound) [self update];
    if (event.modifierFlags & NSEventModifierFlagCommand) return;
    if (!self.onOpen || !_tv.editable) return;
    __weak MCEditorUrls *weakSelf = self;
    _restTimer = [NSTimer timerWithTimeInterval:kRest repeats:NO block:^(NSTimer *t) {
        (void)t;
        [weakSelf pointerRested];
    }];
    [[NSRunLoop currentRunLoop] addTimer:_restTimer forMode:NSRunLoopCommonModes];
}

- (void)pointerLeft {
    _inside = NO;
    [self stopResting];
    [self clear];
}

- (BOOL)cursorUpdate {
    if (_hand) [[NSCursor pointingHandCursor] set];
    return _hand;
}

- (void)keyDown { [self stopResting]; }

- (void)modifiersChanged:(NSEventModifierFlags)flags {
    _command = CommandAlone(flags);
    if (flags & NSEventModifierFlagCommand) [self stopResting];
    if (_inside || _underlined.location != NSNotFound) [self update];
}

// The URL under the pointer while ⌘ is held, underlined, with the hand.
- (void)update {
    NSRange range = kNone;
    if (!_command || !_inside || ![self addressAtWindowPoint:_pointer range:&range]) {
        [self clear];
        return;
    }
    if (!NSEqualRanges(range, _underlined)) {
        [self redrawDrawnLines];
        _underlined = range;
        CodeTextView *tv = _tv;
        for (NSValue *line in [self linesUnder:range])
            [tv setNeedsDisplayInRect:line.rectValue avoidAdditionalLayout:YES];
    }
    _hand = YES;
    [[NSCursor pointingHandCursor] set];
}

- (void)clear {
    if (_underlined.location != NSNotFound) {
        _underlined = kNone;
        [self redrawDrawnLines];
    }
    [self lowerHand];
}

- (void)redrawDrawnLines {
    CodeTextView *tv = _tv;
    for (NSValue *line in _drawnLines)
        [tv setNeedsDisplayInRect:line.rectValue avoidAdditionalLayout:YES];
    _drawnLines = nil;
}

- (void)lowerHand {
    if (!_hand) return;
    _hand = NO;
    // The text's own pointer, unless another view's has taken over.
    if (_inside) [[NSCursor IBeamCursor] set];
    [_tv.window invalidateCursorRectsForView:_tv];
}

- (void)textChanged {
    if (_underlined.location == NSNotFound && !_restTimer && !self.hintText) return;
    _underlined = kNone;
    [_restTimer invalidate];
    _restTimer = nil;
    [self lowerHand];
    // What is drawn goes as the turn ends: a view marked or taken out here
    // would have TextKit lay out text its storage is still editing.
    __weak MCEditorUrls *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        MCEditorUrls *s = weakSelf;
        if (!s) return;
        if (s->_underlined.location == NSNotFound) [s redrawDrawnLines];
        if (!s->_restTimer) [s stopResting];
    });
}

// ---------------------------------------------------------------- the rest

- (void)stopResting {
    [_restTimer invalidate];
    _restTimer = nil;
    [MCHoverHint hideInView:_tv];
}

- (void)pointerRested {
    [_restTimer invalidate];
    _restTimer = nil;
    if (!_inside || _command || ![self addressAtWindowPoint:_pointer range:NULL]) return;
    CodeTextView *tv = _tv;
    [MCHoverHint showText:@(TermLinks::restHint(true, "").c_str()) inView:tv
                atPointer:[tv convertPoint:_pointer fromView:nil]];
}

// ---------------------------------------------------------------- the window

- (void)viewMovedToWindow {
    NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
    [nc removeObserver:self];
    if (_flagsMonitor) {
        [NSEvent removeMonitor:_flagsMonitor];
        _flagsMonitor = nil;
    }
    [self pointerLeft];
    CodeTextView *tv = _tv;
    NSWindow *window = tv.window;
    if (!window) return;
    // ⌘ pressed or let go with the pointer still: flagsChanged: goes to the
    // first responder only, which may be the tree or the terminal.
    __weak MCEditorUrls *weakSelf = self;
    _flagsMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskFlagsChanged
                                                          handler:^NSEvent *(NSEvent *e) {
        [weakSelf modifiersChanged:e.modifierFlags];
        return e;
    }];
    // ⌘ let go while another window or app is in front (⌘Tab) never
    // arrives, and no move does until this window is key again.
    [nc addObserver:self selector:@selector(windowResignedKey:)
               name:NSWindowDidResignKeyNotification object:window];
    // A scroll moves the text under a pointer that has not moved.
    NSClipView *clip = tv.enclosingScrollView.contentView;
    if (clip) {
        clip.postsBoundsChangedNotifications = YES;
        [nc addObserver:self selector:@selector(scrolled:)
                   name:NSViewBoundsDidChangeNotification object:clip];
    }
}

- (void)windowResignedKey:(NSNotification *)note {
    (void)note;
    _command = NO;
    [self pointerLeft];
}

- (void)scrolled:(NSNotification *)note {
    (void)note;
    if (_scrollQueued || !(_command || _restTimer || _underlined.location != NSNotFound ||
                           self.hintText))
        return;
    // Not here: a scroll can come from the layout itself.
    _scrollQueued = YES;
    __weak MCEditorUrls *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        MCEditorUrls *s = weakSelf;
        if (!s) return;
        s->_scrollQueued = NO;
        [s stopResting];
        [s update];
    });
}

// ---------------------------------------------------------------- drawing

// One point under each piece of the range, a piece a line fragment (a
// wrapped URL has several), where a squiggle's foot goes. Read from the
// line fragments: enumerateRectsForRange: gives what a selection would
// fill, one rect for all the rows between the first and the last.
- (NSArray<NSValue *> *)linesUnder:(NSRange)range {
    NSMutableArray<NSValue *> *lines = [NSMutableArray array];
    CodeTextView *tv = _tv;
    NSLayoutManager *lm = tv.layoutManager;
    if (NSMaxRange(range) > tv.string.length) return lines;
    const NSPoint origin = tv.textContainerOrigin;
    const NSRange glyphs = [lm glyphRangeForCharacterRange:range actualCharacterRange:NULL];
    [lm enumerateLineFragmentsForGlyphRange:glyphs
                                 usingBlock:^(NSRect row, NSRect used, NSTextContainer *box, NSRange inRow,
                                              BOOL *stop) {
        (void)stop;
        const NSRect r = [lm boundingRectForGlyphRange:NSIntersectionRange(inRow, glyphs) inTextContainer:box];
        const CGFloat a = NSMinX(r), b = MIN(NSMaxX(r), NSMaxX(used));
        if (b > a)
            [lines addObject:[NSValue valueWithRect:NSMakeRect(origin.x + a, origin.y + NSMaxY(row) - 2,
                                                               b - a, 1)]];
    }];
    return lines;
}

- (void)drawInRect:(NSRect)dirty {
    if (_underlined.location == NSNotFound) return;
    CodeTextView *tv = _tv;
    _drawnLines = [self linesUnder:_underlined];
    // In the URL's own color, as an underline of the text's would be.
    NSColor *ink = _underlined.location < tv.textStorage.length
        ? [tv.textStorage attribute:NSForegroundColorAttributeName atIndex:_underlined.location
                     effectiveRange:NULL] : nil;
    [ink ?: [NSColor textColor] set];
    for (NSValue *line in _drawnLines)
        if (NSIntersectsRect(line.rectValue, dirty))
            NSRectFillUsingOperation(line.rectValue, NSCompositingOperationSourceOver);
}
@end
