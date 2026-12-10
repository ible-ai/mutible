// WrapIndentContainer.mm — see WrapIndentContainer.h.
#import "WrapIndentContainer.h"
#import "SourceStorage.h"
#include <algorithm>
#include <cmath>
#include <vector>

// Leading whitespace read past this many characters is wider than half of
// any pane, so the indent falls back to none without reading the rest.
static const NSUInteger kMaxLeading = 4096;
// Indent's one level more, in spaces (VS Code's default tab size).
static const int kLevelColumns = 4;

static BOOL MCIsParagraphBreak(unichar c) { return c == '\n' || c == '\r' || c == 0x2029; }
// Characters read past a row's room for blanks hanging over its end.
static const NSUInteger kHangingRead = 64;

// TextKit's typesetter, which asks the container before each word break of
// a row it lays out (WrapIndentContainer.h).
@interface MCWrapTypesetter : NSATSTypesetter
@end

@implementation MCWrapTypesetter
- (BOOL)shouldBreakLineByWordBeforeCharacterAtIndex:(NSUInteger)index {
    NSTextContainer *tc = self.currentTextContainer;
    if ([tc isKindOfClass:MCWrapIndentContainer.class] &&
        ![(MCWrapIndentContainer *)tc allowsBreakBefore:index])
        return NO;
    return [super shouldBreakLineByWordBeforeCharacterAtIndex:index];
}
@end

@implementation MCWrapIndentContainer {
    WrapIndent::Mode _mode;
    // The last paragraph asked about: [_start, _end) without its break, the
    // room its indent was worked out for, and the indent.
    BOOL _known;
    NSUInteger _start, _end;
    CGFloat _room, _indent;
    // A space's width in the last font seen.
    NSFont *_font;
    CGFloat _space;
    // A character's width in the last font asked about, 0 when it is not
    // a fixed-pitch font.
    NSFont *_cellFont;
    CGFloat _cell;
    BOOL _codeBreaks;
    // The row last laid out with an end picked by rowEnd: [_rowStart,
    // _rowEnd), _rowEnd NSNotFound when TextKit breaks it alone.
    NSUInteger _rowStart, _rowEnd;
}

- (instancetype)initWithSize:(NSSize)size {
    if ((self = [super initWithSize:size])) {
        _mode = WrapIndent::Mode::None;
        _rowEnd = NSNotFound;
    }
    return self;
}

// The layout manager laying this out breaks rows through MCWrapTypesetter.
- (void)setLayoutManager:(NSLayoutManager *)layoutManager {
    [super setLayoutManager:layoutManager];
    if (layoutManager && ![layoutManager.typesetter isKindOfClass:MCWrapTypesetter.class])
        layoutManager.typesetter = [MCWrapTypesetter new];
}

- (WrapIndent::Mode)mode { return _mode; }

- (void)setMode:(WrapIndent::Mode)mode {
    if (mode == _mode) return;
    _mode = mode;
    [self layOutAgain];
}

- (BOOL)codeBreaks { return _codeBreaks; }

- (void)setCodeBreaks:(BOOL)codeBreaks {
    if (codeBreaks == _codeBreaks) return;
    _codeBreaks = codeBreaks;
    [self layOutAgain];
}

// Every line laid out again with the new rects (lazily: only what is
// asked for next is laid out).
- (void)layOutAgain {
    _known = NO;
    _rowEnd = NSNotFound;
    NSLayoutManager *lm = self.layoutManager;
    [lm textContainerChangedGeometry:self];
    if (const NSUInteger n = lm.textStorage.length)
        [lm invalidateLayoutForCharacterRange:NSMakeRange(0, n) actualCharacterRange:NULL];
}

- (BOOL)allowsBreakBefore:(NSUInteger)index {
    return _rowEnd == NSNotFound || index < _rowStart || index >= _rowEnd;
}

- (void)textDidChange { _known = NO; }

// A rectangle still (see the header): TextKit gives up non-contiguous
// layout for a container that says otherwise, and asks this one for each
// line's rect either way.
- (BOOL)isSimpleRectangularTextContainer { return YES; }

- (CGFloat)room { return MAX(0, self.size.width - 2 * self.lineFragmentPadding); }

- (CGFloat)spaceWidthIn:(NSFont *)font {
    if (!font) return 0;
    if (font != _font) {
        _font = font;
        NSGlyph g = [font glyphWithName:@"space"];
        _space = g ? [font advancementForGlyph:g].width : 0;
        if (_space <= 0) _space = [@" " sizeWithAttributes:@{NSFontAttributeName: font}].width;
    }
    return _space;
}

// The continuation indent of the paragraph holding `index`, for the room
// a line has now; remembered until the text or the room changes.
- (CGFloat)paragraphIndentAt:(NSUInteger)index {
    if (_mode == WrapIndent::Mode::None) return 0;
    NSTextStorage *ts = self.layoutManager.textStorage;
    NSString *s = ts.string;
    const NSUInteger n = s.length;
    if (!n || index > n) return 0;
    const CGFloat room = [self room];
    if (_known && room == _room && index >= _start && index <= _end) return _indent;
    NSUInteger start = 0, end = 0, contentsEnd = 0;
    [s getParagraphStart:&start end:&end contentsEnd:&contentsEnd
                forRange:NSMakeRange(MIN(index, n - 1), 0)];
    if (index == n && n && MCIsParagraphBreak([s characterAtIndex:n - 1])) start = contentsEnd = n;
    CGFloat indent = 0;
    if (start < n) {
        const NSUInteger count = MIN(contentsEnd - start, kMaxLeading);
        std::vector<unichar> chars(count);
        if (count) [s getCharacters:chars.data() range:NSMakeRange(start, count)];
        const char16_t *c = reinterpret_cast<const char16_t *>(chars.data());
        const size_t blank = WrapIndent::leadingLength(c, count);
        if (blank < kMaxLeading && blank < contentsEnd - start) {
            const CGFloat space = [self spaceWidthIn:[ts attribute:NSFontAttributeName atIndex:start
                                                     effectiveRange:NULL]];
            NSParagraphStyle *ps = [ts attribute:NSParagraphStyleAttributeName atIndex:start
                                  effectiveRange:NULL] ?: [NSParagraphStyle defaultParagraphStyle];
            std::vector<double> stops;
            for (NSTextTab *t in ps.tabStops) stops.push_back(t.location);
            const double level = kLevelColumns * space;
            const double leading =
                WrapIndent::leadingWidth(c, blank, space, stops, ps.defaultTabInterval, room);
            indent = WrapIndent::continuationIndent(leading, _mode, level, room);
        }
    }
    _known = YES;
    _start = start;
    _end = contentsEnd;
    _room = room;
    _indent = indent;
    return indent;
}

- (CGFloat)continuationIndentAt:(NSUInteger)index { return [self paragraphIndentAt:index]; }

// The width of each character of `font` when it is a fixed-pitch font,
// else 0.
- (CGFloat)cellWidthIn:(NSFont *)font {
    if (!font) return 0;
    if (font != _cellFont) {
        _cellFont = font;
        _cell = font.isFixedPitch ? [self spaceWidthIn:font] : 0;
    }
    return _cell;
}

// Whether characters [start, start + length), plain ASCII in a fixed-pitch
// font, lay out one cell each: no kern (an inlay hint's gap) and one plain
// glyph each (no fold hiding them, no fold's pill). Source is in one font
// (displaySourceEditable's, and the other group's copy of a tab's text);
// the storage puts another only on characters the font lacks, never
// ASCII in a fixed-pitch font, so the font is not read again here.
- (BOOL)plainCellsFrom:(NSUInteger)start length:(NSUInteger)length {
    if (length == 0) return YES;
    NSLayoutManager *lm = self.layoutManager;
    NSTextStorage *ts = lm.textStorage;
    const NSRange range = NSMakeRange(start, length);
    if ([ts isKindOfClass:MCSourceStorage.class]) {
        if ([(MCSourceStorage *)ts hasGapAfterCharactersIn:range]) return NO;
    } else {
        __block BOOL kerned = NO;
        [ts enumerateAttribute:NSKernAttributeName inRange:range options:0
                    usingBlock:^(id kern, NSRange, BOOL *stop) {
            if (kern && [kern doubleValue] != 0) kerned = *stop = YES;
        }];
        if (kerned) return NO;
    }
    NSGlyphProperty smallProps[512];
    NSUInteger smallChars[512];
    std::vector<NSGlyphProperty> largeProps;
    std::vector<NSUInteger> largeChars;
    NSGlyphProperty *props = smallProps;
    NSUInteger *chars = smallChars;
    if (length > 512) {
        largeProps.resize(length);
        largeChars.resize(length);
        props = largeProps.data();
        chars = largeChars.data();
    }
    const NSUInteger g0 = [lm glyphIndexForCharacterAtIndex:start];
    const NSUInteger got = [lm getGlyphsInRange:NSMakeRange(g0, length) glyphs:NULL
                                     properties:props characterIndexes:chars bidiLevels:NULL];
    if (got != length) return NO;
    const NSGlyphProperty odd = NSGlyphPropertyNull | NSGlyphPropertyControlCharacter |
                                NSGlyphPropertyNonBaseCharacter;
    for (NSUInteger k = 0; k < length; k++)
        if (chars[k] != start + k || (props[k] & odd)) return NO;
    return YES;
}

// The row starting at `index` in rect `r` (its indent applied), narrowed
// to end just past the place WrapIndent::rowEnd picks, which is kept for
// the typesetter; as it was where TextKit is left to break the row.
- (NSRect)codeRow:(NSRect)r atIndex:(NSUInteger)index {
    NSTextStorage *ts = self.layoutManager.textStorage;
    NSString *s = ts.string;
    const NSUInteger len = s.length;
    const CGFloat pad = self.lineFragmentPadding;
    const CGFloat room = NSWidth(r) - 2 * pad;
    if (index >= len || room <= 0) return r;
    const CGFloat cell =
        [self cellWidthIn:[ts attribute:NSFontAttributeName atIndex:index effectiveRange:NULL]];
    if (cell <= 0) return r;
    const NSUInteger n = MIN(len - index, (NSUInteger)(room / cell) + 1 + kHangingRead);
    unichar small[512];
    std::vector<unichar> large;
    unichar *buf = small;
    if (n > 512) {
        large.resize(n);
        buf = large.data();
    }
    [s getCharacters:buf range:NSMakeRange(index, n)];
    const char16_t *c = reinterpret_cast<const char16_t *>(buf);
    // Tabs only in a paragraph's indentation, which starts at the
    // container's edge (as for the continuation's indent).
    const NSUInteger lead = WrapIndent::leadingLength(c, n);
    CGFloat leadWidth = lead * cell;
    if (std::find(c, c + lead, u'\t') != c + lead) {
        if (NSMinX(r) > 0.5 || (index > 0 && !MCIsParagraphBreak([s characterAtIndex:index - 1])))
            return r;
        NSParagraphStyle *ps = [ts attribute:NSParagraphStyleAttributeName atIndex:index
                              effectiveRange:NULL] ?: [NSParagraphStyle defaultParagraphStyle];
        std::vector<double> stops;
        for (NSTextTab *t in ps.tabStops) stops.push_back(t.location);
        leadWidth = WrapIndent::leadingWidth(c, lead, cell, stops, ps.defaultTabInterval);
    }
    if (leadWidth > room) return r;
    const NSUInteger fit = lead + (NSUInteger)((room - leadWidth) / cell + 0.001);
    // Plain ASCII through the room, and the blanks hanging past it, up to
    // the first character after them; anything else is TextKit's.
    for (NSUInteger i = 0; i < n; i++) {
        const unichar ch = buf[i];
        if (MCIsParagraphBreak(ch)) break;
        if (ch == '\t' ? i >= lead : (ch < 0x20 || ch > 0x7E)) return r;
        if (i >= fit && ch != ' ' && ch != '\t') break;
    }
    const size_t end = WrapIndent::rowEnd(c, n, fit, index + n == len);
    if (end == WrapIndent::kWholeRow || end == 0) return r;
    if (![self plainCellsFrom:index length:MIN(end, fit)]) return r;
    _rowStart = index;
    _rowEnd = index + end;
    // Room for the row's text and half a cell more: the next character
    // does not fit, so TextKit breaks there when no word break is left
    // to it (the typesetter refuses those before it).
    if (end <= fit) {
        const CGFloat width = leadWidth + (end - lead) * cell + cell / 2;
        if (width < room) r.size.width = width + 2 * pad;
    }
    return r;
}

- (NSRect)lineFragmentRectForProposedRect:(NSRect)proposedRect
                                  atIndex:(NSUInteger)characterIndex
                         writingDirection:(NSWritingDirection)baseWritingDirection
                            remainingRect:(NSRect *)remainingRect {
    NSRect r = [super lineFragmentRectForProposedRect:proposedRect atIndex:characterIndex
                                     writingDirection:baseWritingDirection
                                        remainingRect:remainingRect];
    _rowEnd = NSNotFound;
    // No wrapping (an endless container).
    if (self.size.width > 1e6) return r;
    r = [self indentRow:r atIndex:characterIndex];
    return _codeBreaks ? [self codeRow:r atIndex:characterIndex] : r;
}

// A continuation set in by its paragraph's indent (mode); a paragraph's
// first line as it was.
- (NSRect)indentRow:(NSRect)r atIndex:(NSUInteger)characterIndex {
    if (_mode == WrapIndent::Mode::None || characterIndex == 0) return r;
    NSString *s = self.layoutManager.textStorage.string;
    if (characterIndex > s.length || MCIsParagraphBreak([s characterAtIndex:characterIndex - 1]))
        return r;
    const CGFloat indent = [self paragraphIndentAt:characterIndex];
    if (indent <= 0 || indent >= NSWidth(r)) return r;
    r.origin.x += indent;
    r.size.width -= indent;
    return r;
}

@end
