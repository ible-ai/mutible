// EditorMirror.mm — see EditorMirror.h.
#import "SourceStorage.h"
#import "EditorMirror.h"
#import "WrapIndentContainer.h"
#import "AppSettings.h"
#include "LineIndex.h"
#include <vector>

// The editor gutter's fold lane (Gutter.mm), right of the numbers.
static const CGFloat kMirrorFoldLane = 14;
static const NSUInteger kMirrorMinDigits = 3;

// ---------------------------------------------------------------- the views
@interface MCMirrorTextView : NSTextView
@property(nonatomic, copy) void (^onPress)(NSEvent *event);
@end

@implementation MCMirrorTextView
- (BOOL)acceptsFirstResponder { return NO; }
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (void)mouseDown:(NSEvent *)event {
    if (self.onPress) self.onPress(event);
}
- (void)rightMouseDown:(NSEvent *)event {
    if (self.onPress) self.onPress(event);
}
- (void)otherMouseDown:(NSEvent *)event {
    if (self.onPress) self.onPress(event);
}
// Read-only: nothing to offer but what the focused editor will.
- (NSMenu *)menuForEvent:(NSEvent *)event { return nil; }
@end

@interface MCMirrorPictureView : NSImageView
@property(nonatomic, copy) void (^onPress)(NSEvent *event);
@property(nonatomic, strong) NSColor *background;   // the editor's
@end

@implementation MCMirrorPictureView
- (instancetype)initWithFrame:(NSRect)frame {
    if ((self = [super initWithFrame:frame])) {
        // macOS 14 stopped clipping a view to its bounds by default: a
        // picture taken wider than the group (the browser opened beside
        // it) was drawn over the editor next to it.
        if (@available(macOS 14, *)) self.clipsToBounds = YES;
    }
    return self;
}
- (BOOL)acceptsFirstResponder { return NO; }
// A press in a window that is not key acts at once too, as in the text.
- (BOOL)acceptsFirstMouse:(NSEvent *)event { return YES; }
- (BOOL)isFlipped { return YES; }
- (void)mouseDown:(NSEvent *)event {
    if (self.onPress) self.onPress(event);
}
- (void)rightMouseDown:(NSEvent *)event {
    if (self.onPress) self.onPress(event);
}
// Drawn at the top left over the editor's background, at its own size, or
// smaller to fit a group narrower than when it was taken (the sidebar or
// the browser moved the bar since): the whole width of the page shows,
// and nothing of the window behind it.
- (void)drawRect:(NSRect)dirty {
    if (self.background) {
        [self.background setFill];
        NSRectFillUsingOperation(dirty, NSCompositingOperationSourceOver);
    }
    NSImage *img = self.image;
    if (!img) return;
    const NSSize s = img.size;
    const CGFloat W = NSWidth(self.bounds);
    const CGFloat scale = s.width > W && s.width > 0 ? W / s.width : 1;
    [img drawInRect:NSMakeRect(0, 0, floor(s.width * scale), floor(s.height * scale))
           fromRect:NSZeroRect
          operation:NSCompositingOperationSourceOver fraction:1 respectFlipped:YES hints:nil];
}
// A group resized redraws the picture whole, at its new scale.
- (void)setFrameSize:(NSSize)size {
    const BOOL changed = !NSEqualSizes(size, self.frame.size);
    [super setFrameSize:size];
    if (changed) self.needsDisplay = YES;
}
@end

// The line numbers, on the scroll view as its vertical ruler.
@interface MCMirrorGutter : NSRulerView
@property(nonatomic, strong) NSFont *font;
@property(nonatomic, strong) NSColor *numberColor;
@property(nonatomic, assign) CGFloat laneWidth;
- (void)storageChanged;
- (void)eachLabelIn:(NSRect)inView do:(void (^)(NSUInteger line, CGFloat baseline))block;
@end

@implementation MCMirrorGutter {
    __weak NSTextView *_tv;
    __weak NSTextStorage *_observed;
    LineIndex _index;
    NSUInteger _digits;
}

- (instancetype)initWithTextView:(NSTextView *)tv {
    NSScrollView *scroll = tv.enclosingScrollView;
    if ((self = [super initWithScrollView:scroll orientation:NSVerticalRuler])) {
        _tv = tv;
        _laneWidth = 26;
        self.clientView = tv;
        self.reservedThicknessForMarkers = 0;
        self.reservedThicknessForAccessoryView = 0;
        self.wantsLayer = YES;
        // A ruler sits on its scroll view, which is no clip view, and since
        // macOS 14 nothing clips a view to its bounds by default: the
        // numbers of lines scrolled past the edges were drawn over the tab
        // strip above the group and the terminal below it, which sit under
        // this group's views (it is made at the first split).
        if (@available(macOS 14, *)) self.clipsToBounds = YES;
        tv.usesRuler = NO;
        scroll.verticalRulerView = self;
        scroll.hasVerticalRuler = YES;
        scroll.rulersVisible = YES;
        scroll.contentView.postsBoundsChangedNotifications = YES;
        [[NSNotificationCenter defaultCenter]
            addObserver:self selector:@selector(redraw:)
                   name:NSViewBoundsDidChangeNotification object:scroll.contentView];
        // The text laid out again at another width (the groups' bar
        // dragged, the sidebar, the window): without this the rows moved
        // under numbers that stayed where they were. The editor's gutter
        // watches its text view the same way.
        [[NSNotificationCenter defaultCenter]
            addObserver:self selector:@selector(redraw:)
                   name:NSViewFrameDidChangeNotification object:tv];
        [self storageChanged];
    }
    return self;
}

- (void)dealloc { [[NSNotificationCenter defaultCenter] removeObserver:self]; }

- (BOOL)isFlipped { return YES; }
- (BOOL)isOpaque { return NO; }
- (void)redraw:(NSNotification *)note { self.needsDisplay = YES; }

- (void)reindex {
    NSString *s = _tv.textStorage.string;
    std::vector<unichar> buf(s.length);
    if (s.length) [s getCharacters:buf.data() range:NSMakeRange(0, s.length)];
    _index.reset(reinterpret_cast<const char16_t *>(buf.data()), buf.size());
    [self updateThickness];
}

// The storage under the view changed (shared, copied, emptied).
- (void)storageChanged {
    NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
    NSTextStorage *ts = _tv.textStorage;
    if (_observed != ts) {
        if (_observed)
            [nc removeObserver:self name:NSTextStorageDidProcessEditingNotification
                        object:_observed];
        _observed = ts;
        if (ts)
            [nc addObserver:self selector:@selector(storageEdited:)
                       name:NSTextStorageDidProcessEditingNotification object:ts];
    }
    [self reindex];
    self.needsDisplay = YES;
}

- (void)storageEdited:(NSNotification *)note {
    NSTextStorage *ts = note.object;
    self.needsDisplay = YES;   // attributes too: a new font moves every row
    if (!(ts.editedMask & NSTextStorageEditedCharacters)) return;
    const NSRange er = ts.editedRange;
    const NSInteger delta = ts.changeInLength;
    const NSUInteger oldLen = (NSUInteger)((NSInteger)er.length - delta);
    if (er.location + oldLen > _index.length() ||
        _index.length() + er.length - oldLen != ts.length) {
        [self reindex];
    } else {
        std::vector<unichar> buf(er.length);
        NSString *s = ts.string;
        if (er.length) [s getCharacters:buf.data() range:er];
        _index.edit(er.location, oldLen, reinterpret_cast<const char16_t *>(buf.data()),
                    buf.size(), er.location ? [s characterAtIndex:er.location - 1] : 0,
                    NSMaxRange(er) < s.length ? [s characterAtIndex:NSMaxRange(er)] : 0);
        [self updateThickness];
    }
    self.needsDisplay = YES;
}

- (CGFloat)digitWidth {
    return _font ? [@"8" sizeWithAttributes:@{NSFontAttributeName: _font}].width : 8;
}

// As the editor gutter measures itself: the lanes and three digits at least.
- (void)updateThickness {
    NSUInteger digits = 1;
    for (size_t n = _index.lineCount(); n >= 10; n /= 10) digits++;
    digits = MAX(digits, kMirrorMinDigits);
    const CGFloat width = ceil(_laneWidth + digits * [self digitWidth]);
    _digits = digits;
    if (self.ruleThickness != width) {
        // Never inside a storage edit: the scroll view tiles at once.
        dispatch_async(dispatch_get_main_queue(), ^{ self.ruleThickness = width; });
    }
}

- (void)setFont:(NSFont *)font {
    _font = font;
    [self updateThickness];
}
- (void)setLaneWidth:(CGFloat)w {
    _laneWidth = w;
    [self updateThickness];
}

- (void)drawHashMarksAndLabelsInRect:(NSRect)rect {}

// Each line number beside `inView` (a rect of the text view): the line,
// from 0, and the baseline its number sits on, in the text view. A line's
// number is on its first row, on the baseline its text has there. An empty
// line's only glyph is its break, whose place is no baseline (TextKit puts
// it at the foot of the row, which drew an empty line's number 5 points
// low at the editor's size, nearly on the next number: reported on
// 1.6.31), so it takes the baseline of the line of text before it, as the
// editor's gutter does (Gutter.mm).
- (void)eachLabelIn:(NSRect)inView do:(void (^)(NSUInteger line, CGFloat baseline))block {
    NSTextView *tv = _tv;
    NSLayoutManager *lm = tv.layoutManager;
    NSTextContainer *tc = tv.textContainer;
    if (!tv || !lm || !tc) return;
    if (_index.length() != tv.textStorage.length) [self reindex];
    const NSPoint origin = tv.textContainerOrigin;
    const NSRect inContainer = NSMakeRect(0, NSMinY(inView) - origin.y, tc.size.width,
                                          NSHeight(inView));
    const NSRange glyphs = [lm glyphRangeForBoundingRect:inContainer inTextContainer:tc];
    NSString *text = tv.textStorage.string;
    const NSUInteger n = text.length;
    __block CGFloat textBaseline =
        [lm defaultBaselineOffsetForFont:_font ?: [NSFont userFixedPitchFontOfSize:0]];
    LineIndex &index = _index;
    [lm enumerateLineFragmentsForGlyphRange:glyphs
                                 usingBlock:^(NSRect rect, NSRect used, NSTextContainer *c,
                                              NSRange range, BOOL *stop) {
        (void)used; (void)c; (void)stop;
        const NSUInteger ch = [lm characterIndexForGlyphAtIndex:range.location];
        if (ch > n || !index.isLineStart(ch)) return;   // a wrapped line's continuation
        const unichar first = ch < n ? [text characterAtIndex:ch] : '\n';
        if (first != '\n' && first != '\r' && first != 0x2029)
            textBaseline = [lm locationForGlyphAtIndex:range.location].y;
        block(index.lineOf(ch), origin.y + NSMinY(rect) + textBaseline);
    }];
    // The empty last line after a final break.
    const NSRect extra = lm.extraLineFragmentRect;
    if (NSHeight(extra) > 0 && lm.extraLineFragmentTextContainer == tc &&
        NSMinY(extra) + origin.y < NSMaxY(inView) && NSMaxY(extra) + origin.y > NSMinY(inView))
        block(index.lineCount() - 1, origin.y + NSMinY(extra) + textBaseline);
}

- (void)drawRect:(NSRect)dirty {
    NSTextView *tv = _tv;
    NSFont *font = _font;
    if (!tv || !font) return;
    NSDictionary *attrs = @{NSFontAttributeName: font,
                            NSForegroundColorAttributeName: _numberColor ?: NSColor.grayColor};
    const CGFloat right = NSWidth(self.bounds) - kMirrorFoldLane;
    [self eachLabelIn:[self convertRect:dirty toView:tv] do:^(NSUInteger line, CGFloat baseline) {
        NSString *label = [NSString stringWithFormat:@"%lu", (unsigned long)line + 1];
        const CGFloat y = [self convertPoint:NSMakePoint(0, baseline) fromView:tv].y;
        const CGFloat w = [label sizeWithAttributes:attrs].width;
        [label drawAtPoint:NSMakePoint(right - w, y - font.ascender) withAttributes:attrs];
    }];
}
@end

// ---------------------------------------------------------------- the mirror
@implementation MCEditorMirror {
    NSTextStorage *_own;          // its own text, when not sharing
    MCGapLayoutManager *_layout;  // held here: a storage holds it only while on it
    NSTextContainer *_box;
    MCMirrorTextView *_tv;
    MCMirrorPictureView *_picture;
    MCMirrorGutter *_gutter;
    BOOL _lineNumbers;
}

- (instancetype)initInView:(NSView *)host {
    if ((self = [super init])) {
        const NSRect frame = NSMakeRect(0, 0, 400, 400);
        _scrollView = [[PanelScrollView alloc] initWithFrame:frame];
        _scrollView.hasVerticalScroller = YES;
        _scrollView.hasHorizontalScroller = YES;
        _scrollView.autohidesScrollers = YES;
        _scrollView.automaticallyAdjustsContentInsets = NO;
        _own = [NSTextStorage new];
        _layout = [MCGapLayoutManager new];
        // It reads no far positions: only what it shows is laid out.
        _layout.allowsNonContiguousLayout = YES;
        [_own addLayoutManager:_layout];
        // Wrapped lines under their indentation, as in the editor.
        _box = [[MCWrapIndentContainer alloc] initWithSize:NSMakeSize(NSWidth(frame), CGFLOAT_MAX)];
        [_layout addTextContainer:_box];
        _tv = [[MCMirrorTextView alloc] initWithFrame:frame textContainer:_box];
        _tv.editable = NO;
        _tv.selectable = NO;
        _tv.richText = YES;
        _tv.drawsBackground = NO;
        _tv.textContainerInset = NSMakeSize(8, 8);   // the editor's
        _tv.minSize = NSMakeSize(0, 0);
        _tv.maxSize = NSMakeSize(FLT_MAX, FLT_MAX);
        _tv.verticallyResizable = YES;
        _tv.autoresizingMask = NSViewWidthSizable;
        _tv.linkTextAttributes = @{};
        _scrollView.documentView = _tv;
        _gutter = [[MCMirrorGutter alloc] initWithTextView:_tv];
        _lineNumbers = YES;
        [self setWraps:YES];
        _picture = [[MCMirrorPictureView alloc] initWithFrame:frame];
        _picture.hidden = YES;
        __weak MCEditorMirror *weakSelf = self;
        _tv.onPress = ^(NSEvent *e) { [weakSelf pressed:e inPicture:NO]; };
        _picture.onPress = ^(NSEvent *e) { [weakSelf pressed:e inPicture:YES]; };
        _scrollView.hidden = YES;
        [host addSubview:_scrollView];
        [host addSubview:_picture];
    }
    return self;
}

- (NSTextView *)textView { return _tv; }
- (NSImageView *)pictureView { return _picture; }
- (BOOL)showsPicture { return _picture.image != nil; }

- (NSTextStorage *)sharedStorage {
    NSTextStorage *s = _layout.textStorage;
    return s == _own ? nil : s;
}

- (void)pressed:(NSEvent *)e inPicture:(BOOL)picture {
    NSUInteger c = NSNotFound;
    if (!picture) {
        const NSPoint p = [_tv convertPoint:e.locationInWindow fromView:nil];
        c = [_tv characterIndexForInsertionAtPoint:p];
        if (c > _tv.textStorage.length) c = _tv.textStorage.length;
    }
    if (self.onPress) self.onPress(e, c);
}

- (void)layoutInRect:(NSRect)rect hidden:(BOOL)hidden {
    const BOOL picture = _picture.image != nil;
    _scrollView.frame = rect;
    _picture.frame = rect;
    _scrollView.hidden = hidden || picture;
    _picture.hidden = hidden || !picture;
    _scrollView.rulersVisible = _lineNumbers && !picture;
}

// What it shows as text is always source (the editor's storage, or a
// tab's own text), so wrapped lines go on under their indentation and end
// where code breaks, as in the editor.
- (void)setWraps:(BOOL)wraps {
    if ([_box isKindOfClass:MCWrapIndentContainer.class]) {
        ((MCWrapIndentContainer *)_box).mode = [AppSettings shared].settings.wrappingIndent();
        ((MCWrapIndentContainer *)_box).codeBreaks = YES;
    }
    _gutter.needsDisplay = YES;
    // Wrapping, the vertical scroll bar stays and there is no horizontal
    // one. With scroll bars that take room (a mouse, no trackpad), one that
    // came and went with the text's height gave the rows a new width, and
    // under non-contiguous layout the new width's height is only what is
    // laid out: the text fit, the bar went, the rows widened, the text grew
    // past the pane, the bar came back, and so on for good inside
    // drawRect: (a wrapped file in a narrow other group hung the app).
    // Overlay scroll bars take no room either way.
    _scrollView.hasHorizontalScroller = !wraps;
    _scrollView.autohidesScrollers = !wraps;
    if (wraps) {
        _tv.horizontallyResizable = NO;
        _box.widthTracksTextView = YES;
        _box.size = NSMakeSize(NSWidth(_tv.frame), CGFLOAT_MAX);
    } else {
        _box.widthTracksTextView = NO;
        _box.size = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
        _tv.horizontallyResizable = YES;
    }
}

// The layout manager onto `storage`. Never replaceTextStorage: here, which
// would carry the editor's own layout manager along with it.
- (void)moveLayoutTo:(NSTextStorage *)storage {
    NSTextStorage *now = _layout.textStorage;
    if (now == storage) return;
    _tv.selectedRange = NSMakeRange(0, 0);
    [now removeLayoutManager:_layout];
    [storage addLayoutManager:_layout];
    [_gutter storageChanged];
    _tv.needsDisplay = YES;
}

- (void)forgetPicture {
    if (!_picture.image) return;
    _picture.image = nil;
    _picture.hidden = YES;
    _scrollView.hidden = NO;
    _scrollView.rulersVisible = _lineNumbers;
}

- (void)shareStorage:(NSTextStorage *)storage wraps:(BOOL)wraps {
    [self forgetPicture];
    [self setWraps:wraps];
    if (_own.length) [_own setAttributedString:[NSAttributedString new]];
    _layout.holdsPage = NO;
    _layout.allowsNonContiguousLayout = YES;
    [self moveLayoutTo:storage];
}

- (void)showText:(NSAttributedString *)text wraps:(BOOL)wraps {
    [self forgetPicture];
    [self setWraps:wraps];
    [self moveLayoutTo:_own];
    // A copy of a rendered page: its tables need layout from the top
    // (MCGapLayoutManager finds their rows by what is laid out).
    __block BOOL table = NO;
    [text enumerateAttribute:NSParagraphStyleAttributeName
                     inRange:NSMakeRange(0, text.length)
                     options:0
                  usingBlock:^(NSParagraphStyle *ps, NSRange, BOOL *stop) {
        if ([ps.textBlocks.lastObject isKindOfClass:NSTextTableBlock.class]) table = *stop = YES;
    }];
    _layout.holdsPage = YES;
    _layout.allowsNonContiguousLayout = !table;
    [_own setAttributedString:text ?: [NSAttributedString new]];
    [_gutter storageChanged];
}

- (void)keepCopyOfSharedText {
    NSTextStorage *shared = self.sharedStorage;
    if (!shared) return;
    CGFloat offset = 0;
    const NSUInteger top = [self topCharacter:&offset];
    NSAttributedString *copy = [[NSAttributedString alloc] initWithAttributedString:shared];
    [self moveLayoutTo:_own];
    [_own setAttributedString:copy];
    [_gutter storageChanged];
    [self scrollToCharacter:top offset:offset];
}

- (void)showPicture:(NSImage *)picture {
    [self moveLayoutTo:_own];
    if (_own.length) [_own setAttributedString:[NSAttributedString new]];
    _picture.image = picture;
    _picture.needsDisplay = YES;
}

- (void)clear {
    [self forgetPicture];
    [self moveLayoutTo:_own];
    if (_own.length) [_own setAttributedString:[NSAttributedString new]];
    [_gutter storageChanged];
}

- (NSUInteger)topCharacter:(CGFloat *)offset {
    if (offset) *offset = 0;
    const NSUInteger n = _tv.textStorage.length;
    if (n == 0 || _picture.image) return 0;
    const NSRect visible = _tv.visibleRect;
    NSUInteger top = [_tv characterIndexForInsertionAtPoint:
                          NSMakePoint(NSMinX(visible) + 20, NSMinY(visible) + 1)];
    if (top >= n) top = n - 1;
    const NSRect r = [self rectOfCharacter:top];
    if (offset && !NSIsEmptyRect(r)) *offset = NSMinY(r) - NSMinY(visible);
    return top;
}

// A character's box in the text view's coordinates.
- (NSRect)rectOfCharacter:(NSUInteger)c {
    const NSUInteger n = _tv.textStorage.length;
    if (n == 0) return NSZeroRect;
    if (c >= n) c = n - 1;
    const NSRange g = [_layout glyphRangeForCharacterRange:NSMakeRange(c, 1)
                                      actualCharacterRange:NULL];
    [_layout ensureLayoutForGlyphRange:g];
    NSRect r = [_layout boundingRectForGlyphRange:g inTextContainer:_box];
    const NSPoint o = _tv.textContainerOrigin;
    return NSOffsetRect(r, o.x, o.y);
}

- (void)scrollToCharacter:(NSUInteger)c offset:(CGFloat)offset {
    if (_tv.textStorage.length == 0) {
        [_tv scrollPoint:NSZeroPoint];
        return;
    }
    const NSRect r = [self rectOfCharacter:c];
    [_tv scrollPoint:NSMakePoint(0, MAX(0, NSMinY(r) - offset))];
    _gutter.needsDisplay = YES;
}

- (void)eachLineNumberIn:(NSRect)rect do:(void (^)(NSUInteger line, CGFloat baseline))block {
    [_gutter eachLabelIn:rect do:block];
}

- (NSRect)windowRectOfCharacter:(NSUInteger)c {
    if (c > _tv.textStorage.length) return NSZeroRect;
    return [_tv convertRect:[self rectOfCharacter:c] toView:nil];
}

- (void)applyBackground:(NSColor *)background gutterBackground:(NSColor *)gutterBackground
            numberColor:(NSColor *)numberColor font:(NSFont *)font
            lineNumbers:(BOOL)lineNumbers laneWidth:(CGFloat)laneWidth {
    _scrollView.panelColor = background;
    _picture.background = background;
    _picture.needsDisplay = YES;
    _gutter.layer.backgroundColor = gutterBackground.CGColor;
    _gutter.numberColor = numberColor;
    _gutter.laneWidth = laneWidth;
    _gutter.font = font;
    _lineNumbers = lineNumbers;
    _scrollView.rulersVisible = lineNumbers && !_picture.image;
    _gutter.needsDisplay = YES;
}
@end
