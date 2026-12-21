// ConversationTranscript.mm — see ConversationTranscript.h.
#import "ConversationTranscript.h"
#import "AgentPages.h"   // MCFitMarkdown
#import "AppSettings.h"
#import "ConversationChips.h"   // MCConversationChipSymbols
#import "ConversationSession.h"
#import "EditorFont.h"
#import "Lsp.h"          // MCDiagnosticColor
#import "PanelFont.h"
#import "SourceStorage.h"

#include "AcpRows.h"
#include "MarkdownPage.h"
#include "Settings.h"

#include <functional>
#include <memory>
#include <set>

static const FontElement kPanel = FontElement::Agents;

static NSString *TNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}

// What a click does. The value of every link in the view.
typedef NS_ENUM(NSInteger, MCRowClick) { MCRowToggle, MCRowWhole, MCRowChange, MCRowOpen };
@interface MCConversationLink : NSObject {
@public
    Acp::LinkTarget target;   // MCRowOpen
}
@property(nonatomic) MCRowClick click;
@property(nonatomic) uint64_t key;                // its row
@property(nonatomic) size_t index;                // MCRowChange: of the edit's changes
@property(nonatomic, copy, nullable) NSString *label;   // for VoiceOver; nil: its text
@property(nonatomic) BOOL opens, open;            // it opens and closes the row; it is open
@end
@implementation MCConversationLink
@end

// A link as an accessibility element.
@interface MCConversationLinkElement : NSAccessibilityElement
@property(nonatomic, weak) MCConversationTranscript *view;
@property(nonatomic) NSUInteger at;
@end
@implementation MCConversationLinkElement
- (BOOL)accessibilityPerformPress {
    [self.view clickLinkAt:self.at];
    return self.view != nil;
}
@end

namespace {

// A row as it is in the text.
struct Shown {
    uint64_t key = 0, stamp = 0;
    bool open = false, whole = false, first = false;
    NSUInteger length = 0;                         // of all of it
    NSUInteger head = 0;                           // of what is before the pieces
    std::vector<MarkdownPage::Piece> pieces;       // a message's, an open thought's
    std::vector<NSUInteger> pieceLengths;
};

}  // namespace

// Text kept on one line, where it fits one (a chip): its icon would stay at
// a line's end without it. The value tells one from the next.
static NSAttributedStringKey const kOneLine = @"MCConversationOneLine";

@interface MCConversationTranscript () <NSLayoutManagerDelegate>
@end

@implementation MCConversationTranscript {
    std::vector<Shown> _rows;
    std::set<uint64_t> _open, _whole;              // rows opened, and shown whole
    NSColor *_text;
    BOOL _dark;
    uint64_t _drawnVersion;
    BOOL _drawn;
    BOOL _mouseDown, _updateWanted;
    MCConversationLink *_clicked;                  // while the mouse was down
    // While the text is edited: the character at the view's top, and the
    // selection's ends, moved along with every edit.
    NSUInteger _top, _selStart, _selEnd;
    BOOL _above;                                   // an edit was above the view's top
    NSMutableDictionary<NSString *, NSImage *> *_icons;
}

+ (instancetype)transcriptWithFrame:(NSRect)frame {
    // TextKit 1 with the preview's layout manager: it draws a table's rows
    // and inline code's background right (SourceStorage.h, holdsPage).
    NSTextStorage *storage = [NSTextStorage new];
    MCGapLayoutManager *lm = [MCGapLayoutManager new];
    lm.holdsPage = YES;
    [storage addLayoutManager:lm];
    NSTextContainer *tc = [[NSTextContainer alloc] initWithSize:NSMakeSize(frame.size.width, CGFLOAT_MAX)];
    tc.widthTracksTextView = YES;
    [lm addTextContainer:tc];
    MCConversationTranscript *tv = [[self alloc] initWithFrame:frame textContainer:tc];
    lm.delegate = tv;
    tv.editable = NO;
    tv.selectable = YES;
    tv.richText = YES;
    tv.importsGraphics = NO;
    tv.usesFontPanel = NO;
    tv.drawsBackground = NO;
    tv.automaticLinkDetectionEnabled = NO;
    tv.automaticDataDetectionEnabled = NO;
    tv.displaysLinkToolTips = NO;
    tv.textContainerInset = NSMakeSize(8, 8);
    tv.verticallyResizable = YES;
    tv.horizontallyResizable = NO;
    tv.autoresizingMask = NSViewWidthSizable;
    tv.minSize = NSMakeSize(0, 0);
    tv.maxSize = NSMakeSize(CGFLOAT_MAX, CGFLOAT_MAX);
    // Links keep the page's colors; only the pointer changes.
    tv.linkTextAttributes = @{NSCursorAttributeName: NSCursor.pointingHandCursor};
    tv.accessibilityLabel = @"Conversation";
    tv->_icons = [NSMutableDictionary dictionary];
    tv->_text = NSColor.textColor;
    return tv;
}

- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }

- (BOOL)layoutManager:(NSLayoutManager *)lm shouldBreakLineByWordBeforeCharacterAtIndex:(NSUInteger)at {
    (void)lm;
    NSTextStorage *ts = self.textStorage;
    if (at == 0 || at >= ts.length) return YES;
    id here = [ts attribute:kOneLine atIndex:at effectiveRange:NULL];
    return !here || ![here isEqual:[ts attribute:kOneLine atIndex:at - 1 effectiveRange:NULL]];
}

// --------------------------------------------------------------- the look
- (NSColor *)muted { return [_text colorWithAlphaComponent:0.62]; }
// A color readable on the pane, dark or light.
- (NSColor *)dark:(unsigned)dark light:(unsigned)light {
    const unsigned rgb = _dark ? dark : light;
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 0xFF) / 255.0 green:((rgb >> 8) & 0xFF) / 255.0
                                blue:(rgb & 0xFF) / 255.0 alpha:1];
}
- (NSColor *)accent { return [self dark:0x4EA1F7 light:0x0F62B5]; }
- (NSColor *)waiting { return [self dark:0xE8A33D light:0x8F5300]; }
- (NSColor *)added { return [self dark:0x73C991 light:0x2E7D32]; }
- (NSColor *)removed { return [self dark:0xF27C7C light:0xB3261E]; }

// Where a row's words start, past its two icons; what it opens starts there.
static CGFloat ChevronWidth() { return MCPanelWidth(kPanel, 13); }
static CGFloat IconWidth() { return MCPanelWidth(kPanel, 20); }
static CGFloat Indent() { return ChevronWidth() + IconWidth(); }

// The gap above a row: rows of thoughts and tool calls sit together.
static const CGFloat kGap = 8;

- (NSAttributedString *)icon:(NSArray<NSString *> *)names width:(CGFloat)width size:(CGFloat)size
                       color:(NSColor *)color {
    const CGFloat points = MCPanelPoints(kPanel, size);
    NSString *key = [NSString stringWithFormat:@"%@ %.1f %.1f %@", names.firstObject ?: @"", width, points, color];
    NSImage *image = _icons[key];
    if (!image) {
        NSImage *symbol = nil;
        for (NSString *n in names) {
            symbol = [NSImage imageWithSystemSymbolName:n accessibilityDescription:nil];
            if (symbol) break;
        }
        symbol = [symbol imageWithSymbolConfiguration:
            [NSImageSymbolConfiguration configurationWithPointSize:points weight:NSFontWeightRegular]];
        const NSSize s = symbol ? symbol.size : NSMakeSize(1, points);
        image = [NSImage imageWithSize:NSMakeSize(width, ceil(s.height)) flipped:NO
                        drawingHandler:^BOOL(NSRect r) {
            const NSRect at = NSMakeRect(floor((NSWidth(r) - 4 - s.width) / 2), 0, s.width, s.height);
            [symbol drawInRect:at];
            [color set];
            NSRectFillUsingOperation(r, NSCompositingOperationSourceIn);
            return YES;
        }];
        _icons[key] = image;
    }
    NSTextAttachment *a = [[NSTextAttachment alloc] initWithData:nil ofType:nil];
    a.image = image;
    NSFont *f = MCPanelFont(kPanel, 12);
    a.bounds = NSMakeRect(0, round((f.capHeight - image.size.height) / 2), image.size.width,
                          image.size.height);
    return [NSAttributedString attributedStringWithAttachment:a];
}

- (NSAttributedString *)chevronOpen:(BOOL)open shown:(BOOL)shown {
    return [self icon:shown ? @[open ? @"chevron.down" : @"chevron.right"] : @[] width:ChevronWidth()
                 size:8 color:self.muted];
}

static NSArray<NSString *> *SymbolsOf(Acp::ToolKind kind, bool mcp) {
    if (mcp) return @[@"puzzlepiece.extension", @"puzzlepiece", @"wrench.and.screwdriver"];
    switch (kind) {
    case Acp::ToolKind::Read: return @[@"doc.text"];
    case Acp::ToolKind::Edit: return @[@"pencil"];
    case Acp::ToolKind::Delete: return @[@"trash"];
    case Acp::ToolKind::Move: return @[@"arrow.right.doc.on.clipboard", @"arrow.right"];
    case Acp::ToolKind::Search: return @[@"magnifyingglass"];
    case Acp::ToolKind::Execute: return @[@"terminal"];
    case Acp::ToolKind::Think: return @[@"lightbulb"];
    case Acp::ToolKind::Fetch: return @[@"globe"];
    case Acp::ToolKind::SwitchMode: return @[@"arrow.left.arrow.right"];
    case Acp::ToolKind::Other: break;
    }
    return @[@"wrench.and.screwdriver", @"hammer"];
}

// An unseen block round a box, for the room about it: a box's own margin is
// drawn in its color.
static NSTextBlock *Spaced(CGFloat left, CGFloat above, CGFloat below) {
    NSTextBlock *b = [NSTextBlock new];
    [b setValue:100 type:NSTextBlockPercentageValueType forDimension:NSTextBlockWidth];
    [b setWidth:left type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:NSRectEdgeMinX];
    [b setWidth:above type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:NSRectEdgeMinY];
    [b setWidth:below type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:NSRectEdgeMaxY];
    return b;
}
static NSTextBlock *Box(NSColor *color, CGFloat x, CGFloat y) {
    NSTextBlock *b = [NSTextBlock new];
    [b setValue:100 type:NSTextBlockPercentageValueType forDimension:NSTextBlockWidth];
    b.backgroundColor = color;
    for (NSRectEdge e : {NSRectEdgeMinX, NSRectEdgeMaxX})
        [b setWidth:x type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:e];
    for (NSRectEdge e : {NSRectEdgeMinY, NSRectEdgeMaxY})
        [b setWidth:y type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:e];
    return b;
}

static NSMutableParagraphStyle *Para(CGFloat before) {
    NSMutableParagraphStyle *p = [NSMutableParagraphStyle new];
    p.paragraphSpacingBefore = before;
    return p;
}

// ------------------------------------------------------------ making rows
- (MCConversationLink *)link:(MCRowClick)click key:(uint64_t)key {
    MCConversationLink *l = [MCConversationLink new];
    l.click = click;
    l.key = key;
    return l;
}

- (NSAttributedString *)promptRow:(const Acp::PaneRow &)row first:(BOOL)first {
    NSTextBlock *box = Box([self.accent colorWithAlphaComponent:_dark ? 0.16 : 0.10], 10, 6);
    NSMutableParagraphStyle *p = Para(0);
    p.textBlocks = @[Spaced(0, first ? 0 : kGap + 4, 2), box];
    NSMutableAttributedString *s = [[NSMutableAttributedString alloc]
        initWithString:TNS(row.text)
            attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13),
                         NSForegroundColorAttributeName: row.pending ? self.muted : _text,
                         NSParagraphStyleAttributeName: p}];
    if (row.pending)
        [s appendAttributedString:[[NSAttributedString alloc]
            initWithString:[NSString stringWithFormat:@"  (%@)", TNS(row.pendingWhy)]
                attributes:@{NSFontAttributeName: [self italic:12],
                             NSForegroundColorAttributeName: self.muted,
                             NSParagraphStyleAttributeName: p}]];
    [self addChips:row.chips to:s style:p];
    [s appendAttributedString:[[NSAttributedString alloc]
        initWithString:@"\n" attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13),
                                          NSParagraphStyleAttributeName: p}]];
    return s;
}

// What went with a prompt, on a line of its own under it: each opens its
// file at its lines.
- (void)addChips:(const std::vector<Acp::Chip> &)chips to:(NSMutableAttributedString *)s
           style:(NSParagraphStyle *)box {
    if (chips.empty()) return;
    NSMutableParagraphStyle *p = [box mutableCopy];
    p.paragraphSpacingBefore = 4;
    p.lineSpacing = 2;
    const NSUInteger start = s.length ? s.length + 1 : 0;
    NSFont *font = MCPanelFont(kPanel, 11.5);
    if (s.length)
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n"
            attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13), NSParagraphStyleAttributeName: box}]];
    for (const Acp::Chip &c : chips) {
        if (s.length > start)
            [s appendAttributedString:[[NSAttributedString alloc] initWithString:@"   "
                attributes:@{NSFontAttributeName: font}]];
        const NSUInteger at = s.length;
        const BOOL opens = c.target.kind != Acp::LinkTarget::Kind::None;
        NSColor *color = opens ? self.accent : self.muted;
        [s appendAttributedString:[self icon:MCConversationChipSymbols(c.kind) width:MCPanelWidth(kPanel, 18)
                                        size:10.5 color:color]];
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:TNS(c.label)
            attributes:@{NSForegroundColorAttributeName: color}]];
        if (!c.note.empty())
            [s appendAttributedString:[[NSAttributedString alloc]
                initWithString:TNS(" (" + c.note + ")")
                    attributes:@{NSForegroundColorAttributeName: c.problem ? self.waiting : self.muted}]];
        const NSRange r = NSMakeRange(at, s.length - at);
        [s addAttributes:@{NSFontAttributeName: font, NSToolTipAttributeName: TNS(c.tip),
                           kOneLine: @(at - start)} range:r];
        if (!opens) continue;
        MCConversationLink *link = [self link:MCRowOpen key:0];
        link->target = c.target;
        link.label = TNS(c.spoken());
        [s addAttribute:NSLinkAttributeName value:link range:r];
    }
    [s addAttribute:NSParagraphStyleAttributeName value:p range:NSMakeRange(start, s.length - start)];
}

- (NSFont *)italic:(CGFloat)size {
    NSFont *f = MCPanelFont(kPanel, size);
    return [[NSFontManager sharedFontManager] convertFont:f toHaveTrait:NSItalicFontMask] ?: f;
}

- (NSAttributedString *)noticeRow:(const Acp::PaneRow &)row first:(BOOL)first {
    return [[NSAttributedString alloc]
        initWithString:[TNS(row.text) stringByAppendingString:@"\n"]
            attributes:@{NSFontAttributeName: [self italic:12],
                         NSForegroundColorAttributeName: row.problem ? MCDiagnosticColor(1) : self.muted,
                         NSParagraphStyleAttributeName: Para(first ? 0 : kGap)}];
}

- (NSAttributedString *)thoughtHead:(const Acp::PaneRow &)row key:(uint64_t)key open:(BOOL)open
                              first:(BOOL)first {
    MCConversationLink *link = [self link:MCRowToggle key:key];
    link.opens = YES;
    link.open = open;
    NSString *line = TNS(Acp::thoughtLine(row.text, row.live));
    link.label = line;
    if (open && !row.live) line = @"Thought";
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    [s appendAttributedString:[self chevronOpen:open shown:YES]];
    [s appendAttributedString:[self icon:@[@"lightbulb"] width:IconWidth() size:11 color:self.muted]];
    [s appendAttributedString:[[NSAttributedString alloc] initWithString:line]];
    NSMutableParagraphStyle *p = Para(first ? 0 : kGap);
    p.lineBreakMode = NSLineBreakByTruncatingTail;
    [s addAttributes:@{NSFontAttributeName: MCPanelFont(kPanel, 12),
                       NSForegroundColorAttributeName: self.muted,
                       NSLinkAttributeName: link}
               range:NSMakeRange(0, s.length)];
    [s appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n"
        attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 12)}]];
    [s addAttribute:NSParagraphStyleAttributeName value:p range:NSMakeRange(0, s.length)];
    return s;
}

- (NSAttributedString *)counts:(const Acp::ToolChange &)c {
    NSFont *f = MCPanelDigitFont(kPanel, 12);
    NSMutableAttributedString *s = [[NSMutableAttributedString alloc]
        initWithString:[NSString stringWithFormat:@"  +%lld", (long long)c.added]
            attributes:@{NSFontAttributeName: f, NSForegroundColorAttributeName: self.added}];
    [s appendAttributedString:[[NSAttributedString alloc]
        initWithString:[NSString stringWithFormat:@" −%lld", (long long)c.removed]
            attributes:@{NSFontAttributeName: f, NSForegroundColorAttributeName: self.removed}]];
    return s;
}

- (NSAttributedString *)toolRow:(const Acp::PaneRow &)row key:(uint64_t)key open:(BOOL)open
                          whole:(BOOL)whole first:(BOOL)first {
    const std::string &folder = self.session.model.folder();
    const Acp::ToolRow t = Acp::toolRow(*row.tool, folder, row.toolState);
    NSFont *body = MCPanelFont(kPanel, 12);
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    auto add = [&](NSString *text, NSFont *font, NSColor *color) {
        [s appendAttributedString:[[NSAttributedString alloc]
            initWithString:text attributes:@{NSFontAttributeName: font,
                                             NSForegroundColorAttributeName: color}]];
    };
    [s appendAttributedString:[self chevronOpen:open shown:!t.opensChange]];
    [s appendAttributedString:[self icon:SymbolsOf(row.toolKind, t.mcp) width:IconWidth() size:11
                                   color:self.muted]];
    add([TNS(t.verb) stringByAppendingString:@" "], MCPanelFont(kPanel, 12, NSFontWeightMedium), self.muted);
    add(TNS(t.subject), t.command ? MCPanelMonoFont(kPanel, 11.5) : body, _text);
    if (!t.lines.empty()) add([@", " stringByAppendingString:TNS(t.lines)], body, self.muted);
    if (t.changes.size() == 1) [s appendAttributedString:[self counts:t.changes[0]]];
    NSColor *state = t.problem                               ? MCDiagnosticColor(1)
                     : t.state == Acp::ToolState::Waiting    ? self.waiting
                     : t.state == Acp::ToolState::Running    ? self.accent
                                                             : self.muted;
    add([@"  " stringByAppendingString:TNS(t.word)],
        t.state == Acp::ToolState::Waiting ? MCPanelFont(kPanel, 12, NSFontWeightSemibold) : body, state);
    MCConversationLink *link = [self link:t.opensChange ? MCRowChange : MCRowToggle key:key];
    link.opens = !t.opensChange;
    link.open = open;
    link.label = TNS(t.spoken());
    [s addAttribute:NSLinkAttributeName value:link range:NSMakeRange(0, s.length)];
    if (t.opensChange)
        [s addAttribute:NSToolTipAttributeName value:@"Show the file before and after this edit"
                  range:NSMakeRange(0, s.length)];
    add(@"\n", body, _text);
    NSMutableParagraphStyle *p = Para(first ? 0 : kGap);
    p.headIndent = Indent();
    [s addAttribute:NSParagraphStyleAttributeName value:p range:NSMakeRange(0, s.length)];
    if (open && !t.opensChange)
        [self addDetail:Acp::toolDetail(*row.tool, folder, row.toolState, whole) row:t key:key to:s];
    return s;
}

// What an opened call shows, under its line.
- (void)addDetail:(const std::vector<Acp::ToolBlock> &)blocks row:(const Acp::ToolRow &)row
              key:(uint64_t)key to:(NSMutableAttributedString *)out {
    using Style = Acp::ToolBlock::Style;
    NSFont *mono = MCPanelMonoFont(kPanel, 11.5);
    NSFont *small = MCPanelFont(kPanel, 11.5);
    NSColor *tint = MCColor([AppSettings shared].settings.markdownCodeBackground());
    NSColor *linkColor = [[AppSettings shared] markdown:MarkdownColor::Link];
    NSTextBlock *indent = Spaced(Indent(), 0, 0);
    NSTextBlock *askedIn = Spaced(Indent(), 4, 0), *saidIn = Spaced(Indent(), 4, 2);
    // One box for the output's parts, one for what was asked.
    NSTextBlock *asked = Box(tint, 8, 4), *said = Box(tint, 8, 4);
    for (const Acp::ToolBlock &b : blocks) {
        NSString *text = TNS(b.text);
        NSMutableParagraphStyle *p = Para(0);
        NSFont *font = mono;
        NSColor *color = _text;
        MCConversationLink *link = nil;
        NSAttributedString *after = nil;
        switch (b.style) {
        case Style::Command:
            text = [@"$ " stringByAppendingString:text];
            p.textBlocks = @[askedIn, asked];
            break;
        case Style::Arguments:
            p.textBlocks = @[askedIn, asked];
            break;
        case Style::Error:
            color = MCDiagnosticColor(1);
            [[fallthrough]];
        case Style::Output:
        case Style::Change:
            // A box is drawn whole however little of it shows, so a very
            // long text goes without one (as on the Evidence page).
            p.textBlocks = b.text.size() > (64u << 10) ? @[indent] : @[saidIn, said];
            break;
        case Style::Note:
            font = [self italic:11.5];
            color = self.muted;
            p.textBlocks = @[indent];
            p.paragraphSpacingBefore = 3;
            break;
        case Style::File:
            link = [self link:MCRowOpen key:key];
            link->target.kind = Acp::LinkTarget::Kind::File;
            link->target.path = b.path;
            link->target.line = b.line;
            link->target.endLine = b.endLine;
            break;
        case Style::Edited:
            link = [self link:MCRowChange key:key];
            link.index = b.index;
            if (b.index < row.changes.size()) after = [self counts:row.changes[b.index]];
            break;
        case Style::More:
            text = [text stringByAppendingString:@"  Show all"];
            [[fallthrough]];
        case Style::Less:
            link = [self link:MCRowWhole key:key];
            break;
        }
        if (link) {
            font = small;
            color = linkColor;
            p.textBlocks = b.style == Style::More || b.style == Style::Less ? @[saidIn, said] : @[indent];
            p.paragraphSpacingBefore = 3;
            p.paragraphSpacing = b.style == Style::More ? 3 : 0;
        }
        NSMutableDictionary *attrs = [@{NSFontAttributeName: font, NSForegroundColorAttributeName: color,
                                        NSParagraphStyleAttributeName: p} mutableCopy];
        const NSUInteger start = out.length;
        if (link) attrs[NSLinkAttributeName] = link;
        [out appendAttributedString:[[NSAttributedString alloc] initWithString:text attributes:attrs]];
        if (b.style == Style::Change) [self colorChange:out from:start];
        if (after) [out appendAttributedString:after];
        [out appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n"
            attributes:@{NSFontAttributeName: font}]];
        [out addAttribute:NSParagraphStyleAttributeName value:p range:NSMakeRange(start, out.length - start)];
    }
}

- (void)colorChange:(NSMutableAttributedString *)s from:(NSUInteger)start {
    NSString *all = s.string;
    for (NSUInteger at = start; at < all.length;) {
        const NSRange line = [all lineRangeForRange:NSMakeRange(at, 0)];
        const unichar c = [all characterAtIndex:at];
        if (c == '+' || c == '-')
            [s addAttribute:NSForegroundColorAttributeName value:c == '+' ? self.added : self.removed
                      range:line];
        at = NSMaxRange(line);
    }
}

// One Markdown piece of a message, or of an open thought (`dim`).
- (NSAttributedString *)piece:(const std::vector<MdRun> &)runs from:(size_t)from to:(size_t)to
                          gap:(CGFloat)gap dim:(BOOL)dim {
    ++_piecesBuilt;
    id<MCConversationTranscriptHost> host = self.host;
    NSAttributedString *page = host ? [host conversationMarkdown:runs from:from to:to]
                                    : [NSAttributedString new];
    NSMutableAttributedString *s = [MCFitMarkdown(page, dim ? Indent() : 0,
                                                  MCPanelPoints(kPanel, dim ? 12 : 13)) mutableCopy];
    const NSRange all = NSMakeRange(0, s.length);
    if (dim) [s addAttribute:NSForegroundColorAttributeName value:self.muted range:all];
    // Every link the renderer made is read again, and is ours or gone.
    const std::string &folder = self.session.model.folder();
    [s enumerateAttribute:NSLinkAttributeName inRange:all options:0
               usingBlock:^(id value, NSRange r, BOOL *stop) {
        (void)stop;
        if (!value) return;
        NSString *href = [value isKindOfClass:NSURL.class] ? [(NSURL *)value absoluteString]
                         : [value isKindOfClass:NSString.class] ? value : @"";
        [s removeAttribute:NSLinkAttributeName range:r];
        [s removeAttribute:NSToolTipAttributeName range:r];
        const Acp::LinkTarget t = Acp::readLink(href.UTF8String ?: "", folder);
        if (t.kind == Acp::LinkTarget::Kind::None) return;
        MCConversationLink *link = [self link:MCRowOpen key:0];
        link->target = t;
        [s addAttribute:NSLinkAttributeName value:link range:r];
        [s addAttribute:NSToolTipAttributeName value:TNS(Acp::linkTip(t, folder)) range:r];
    }];
    if (gap > 0 && s.length) {
        const NSRange line = [s.string paragraphRangeForRange:NSMakeRange(0, 0)];
        NSParagraphStyle *ps = [s attribute:NSParagraphStyleAttributeName atIndex:0 effectiveRange:NULL];
        NSMutableParagraphStyle *p = ps ? [ps mutableCopy] : [NSMutableParagraphStyle new];
        if (!p.textBlocks.count) {
            p.paragraphSpacingBefore = MAX(gap, p.paragraphSpacingBefore);
            [s addAttribute:NSParagraphStyleAttributeName value:p range:line];
        }
    }
    return s;
}

// ------------------------------------------------------- the text's edits
// `r` of the text becomes `with`; what is kept across an update moves along.
- (void)replace:(NSRange)r with:(NSAttributedString *)with {
    if (!r.length && !with.length) return;
    const NSUInteger n = with.length;
    auto moved = [&](NSUInteger p) -> NSUInteger {
        if (p <= r.location) return p;
        if (p >= NSMaxRange(r)) return p + n - r.length;
        return r.location + MIN(p - r.location, n);
    };
    if (r.location < _top) _above = YES;
    _top = moved(_top);
    _selStart = moved(_selStart);
    _selEnd = moved(_selEnd);
    [self.textStorage replaceCharactersInRange:r withAttributedString:with];
}

// Row `item` into the text at `at`, in place of `old` (its length 0 for a
// new one). Returns it as it now is.
- (Shown)put:(const Acp::PaneItem &)item over:(const Shown &)old at:(NSUInteger)at {
    const Acp::PaneRow row = self.session.model.row(item);
    ++_rowsBuilt;
    Shown now;
    now.key = item.key;
    now.stamp = item.stamp;
    now.first = at == 0;
    now.open = _open.count(item.key) > 0;
    now.whole = _whole.count(item.key) > 0;
    using Kind = Acp::PaneRow::Kind;
    NSAttributedString *head = nil;
    BOOL paged = NO;
    switch (row.kind) {
    case Kind::User: head = [self promptRow:row first:now.first]; break;
    case Kind::Notice: head = [self noticeRow:row first:now.first]; break;
    case Kind::Tool:
        head = [self toolRow:row key:item.key open:now.open whole:now.whole first:now.first];
        break;
    case Kind::Thought:
        head = [self thoughtHead:row key:item.key open:now.open first:now.first];
        paged = now.open;
        break;
    case Kind::Agent: paged = YES; break;
    }
    if (head) [self replace:NSMakeRange(at, old.head) with:head];
    now.head = now.length = head.length;
    size_t kept = 0;
    if (paged) {
        const std::vector<MdRun> runs = Acp::messageRuns(row.text, self.session.model.folder());
        now.pieces = MarkdownPage::split(runs);
        // A piece is made again from the first that differs: text comes at
        // the end.
        if (old.first == now.first)
            while (kept < now.pieces.size() && kept < old.pieces.size() &&
                   MarkdownPage::alike(old.pieces[kept], now.pieces[kept])) {
                now.pieceLengths.push_back(old.pieceLengths[kept]);
                now.length += old.pieceLengths[kept];
                ++kept;
            }
        NSMutableAttributedString *rest = [NSMutableAttributedString new];
        for (size_t i = kept; i < now.pieces.size(); ++i) {
            NSAttributedString *p = [self piece:runs from:now.pieces[i].begin to:now.pieces[i].end
                                            gap:i || now.first || head ? 0 : kGap dim:head != nil];
            now.pieceLengths.push_back(p.length);
            [rest appendAttributedString:p];
        }
        const NSUInteger from = at + now.length, was = at + now.head + (old.length - old.head);
        [self replace:NSMakeRange(from, was - from) with:rest];
        now.length += rest.length;
    } else if (old.length > old.head) {
        [self replace:NSMakeRange(at + now.head, old.length - old.head) with:[NSAttributedString new]];
    }
    return now;
}

- (void)update {
    MCConversationSession *session = self.session;
    if (!session) return;
    if (_mouseDown) {   // a drag selects by places in the text as it was
        _updateWanted = YES;
        return;
    }
    const Acp::Pane &model = session.model;
    if (_drawn && model.version() == _drawnVersion) return;
    _drawn = YES;
    _drawnVersion = model.version();
    [self editRows:^{ [self matchRows:model.items()]; } following:self.atEnd];
}

// The rows made to be `items`: the same rows stay, the changed are put
// again, the gone are taken out.
- (void)matchRows:(const std::vector<Acp::PaneItem> &)items {
    std::vector<Shown> now;
    now.reserve(items.size());
    NSUInteger at = 0;
    size_t old = 0;
    for (const Acp::PaneItem &item : items) {
        size_t found = old;
        while (found < _rows.size() && _rows[found].key != item.key) ++found;
        if (found < _rows.size()) {
            NSUInteger gone = 0;
            for (; old < found; ++old) gone += _rows[old].length;
            [self replace:NSMakeRange(at, gone) with:[NSAttributedString new]];
            const Shown &was = _rows[old++];
            if (was.stamp == item.stamp && was.first == (at == 0) &&
                was.open == (_open.count(item.key) > 0) && was.whole == (_whole.count(item.key) > 0))
                now.push_back(was);
            else
                now.push_back([self put:item over:was at:at]);
        } else {
            now.push_back([self put:item over:Shown() at:at]);
        }
        at += now.back().length;
    }
    [self replace:NSMakeRange(at, self.textStorage.length - at) with:[NSAttributedString new]];
    _rows = std::move(now);
}

// Runs `edit`, the view then at its end when `following`, else with the
// same text at its top, and the same text selected.
- (void)editRows:(void (^)(void))edit following:(BOOL)following {
    const CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
    NSLayoutManager *lm = self.layoutManager;
    NSClipView *clip = self.enclosingScrollView.contentView;
    const NSPoint origin = self.textContainerOrigin;
    const CGFloat y = NSMinY(clip.bounds) - origin.y;
    auto lineTop = [&](NSUInteger ch) -> CGFloat {
        if (!self.textStorage.length) return 0;
        const NSUInteger g = [lm glyphIndexForCharacterAtIndex:MIN(ch, self.textStorage.length - 1)];
        return NSMinY([lm lineFragmentRectForGlyphAtIndex:g effectiveRange:NULL]);
    };
    _top = 0;
    if (self.textStorage.length && y > 0)
        _top = [lm characterIndexForGlyphAtIndex:[lm glyphIndexForPoint:NSMakePoint(0, y)
                                                        inTextContainer:self.textContainer]];
    const CGFloat before = lineTop(_top);
    const NSRange sel = self.selectedRange;
    _selStart = sel.location;
    _selEnd = NSMaxRange(sel);
    _above = NO;
    edit();
    const NSRange want = NSMakeRange(_selStart, _selEnd - _selStart);
    if (!NSEqualRanges(self.selectedRange, want)) self.selectedRange = want;
    [lm ensureLayoutForTextContainer:self.textContainer];
    [self sizeToFit];
    if (following) {
        [self scrollToEnd];
    } else if (_above) {
        const CGFloat by = lineTop(_top) - before;
        if (by != 0) [self scrollPoint:NSMakePoint(0, NSMinY(clip.bounds) + by)];
    }
    _lastUpdateMilliseconds = (CFAbsoluteTimeGetCurrent() - t0) * 1000;
}

- (void)setTextColorOfRows:(NSColor *)text {
    _text = text;
    NSColor *c = [text colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    _dark = !c || (0.299 * c.redComponent + 0.587 * c.greenComponent + 0.114 * c.blueComponent) > 0.5;
    [_icons removeAllObjects];
    self.insertionPointColor = text;
    self.typingAttributes = @{NSFontAttributeName: MCPanelFont(kPanel, 4)};
    if (!self.session || !_drawn) return;
    [self editRows:^{
        // Every row again, in place, so what is selected and open stays.
        for (Shown &r : self->_rows) {
            r.stamp = ~(uint64_t)0;
            r.pieces.clear();
            r.pieceLengths.clear();
        }
        [self matchRows:self.session.model.items()];
    } following:self.atEnd];
}

- (BOOL)atEnd {
    NSClipView *clip = self.enclosingScrollView.contentView;
    return !clip || NSMaxY(clip.bounds) >= NSMaxY(self.frame) - 8;
}

- (void)scrollToEnd {
    NSClipView *clip = self.enclosingScrollView.contentView;
    if (!clip) return;
    [self scrollPoint:NSMakePoint(0, MAX(0, NSMaxY(self.frame) - NSHeight(clip.bounds)))];
}

// ---------------------------------------------------------------- clicks
- (void)mouseDown:(NSEvent *)e {
    _mouseDown = YES;
    [super mouseDown:e];   // until the button is up
    _mouseDown = NO;
    MCConversationLink *link = _clicked;
    _clicked = nil;
    if (link) [self act:link];
    if (_updateWanted) {
        _updateWanted = NO;
        [self update];
    }
}

- (void)clickedOnLink:(id)link atIndex:(NSUInteger)index {
    (void)index;
    if (![link isKindOfClass:MCConversationLink.class]) return;   // never AppKit's to open
    if (_mouseDown) _clicked = link;
    else [self act:link];
}

- (void)act:(MCConversationLink *)link {
    std::set<uint64_t> *in = link.click == MCRowToggle ? &_open : link.click == MCRowWhole ? &_whole : nullptr;
    if (in) {
        if (!in->insert(link.key).second) in->erase(link.key);
        if (!self.session) return;
        // What was clicked stays where it is, at the end or not.
        [self editRows:^{ [self matchRows:self.session.model.items()]; } following:NO];
        return;
    }
    if (link.click == MCRowOpen) {
        [self.host openConversationLink:link->target];
        return;
    }
    const Acp::ToolCall *tool = self.session.model.toolOf(link.key);
    const Acp::Diff *change = tool ? Acp::changeOf(*tool, link.index) : nullptr;
    const Acp::ToolRow row = tool ? Acp::toolRow(*tool, self.session.model.folder(), Acp::ToolState::Done)
                                  : Acp::ToolRow();
    if (change && link.index < row.changes.size())
        [self.host openConversationChange:*change path:row.changes[link.index].path key:link.key
                                    index:link.index];
}

- (NSUInteger)characterAt:(NSEvent *)e {
    const NSPoint p = [self convertPoint:e.locationInWindow fromView:nil], o = self.textContainerOrigin;
    if (!self.textStorage.length) return NSNotFound;
    CGFloat part = 0;
    const NSUInteger g = [self.layoutManager glyphIndexForPoint:NSMakePoint(p.x - o.x, p.y - o.y)
                                                inTextContainer:self.textContainer
                                 fractionOfDistanceThroughGlyph:&part];
    return part > 0 && part < 1 ? [self.layoutManager characterIndexForGlyphAtIndex:g] : NSNotFound;
}

// Copying, and a link's place: nothing that would hand agent text to
// another program.
- (NSMenu *)menuForEvent:(NSEvent *)e {
    NSMenu *m = [NSMenu new];
    const NSUInteger at = [self characterAt:e];
    MCConversationLink *link = at == NSNotFound ? nil
        : [self.textStorage attribute:NSLinkAttributeName atIndex:at effectiveRange:NULL];
    if ([link isKindOfClass:MCConversationLink.class] && link.click == MCRowOpen) {
        NSMenuItem *open = [m addItemWithTitle:@"Open Link" action:@selector(openMenuLink:) keyEquivalent:@""];
        NSMenuItem *copy = [m addItemWithTitle:@"Copy Link" action:@selector(copyMenuLink:) keyEquivalent:@""];
        for (NSMenuItem *i in @[open, copy]) {
            i.target = self;
            i.representedObject = link;
        }
        [m addItem:NSMenuItem.separatorItem];
    }
    [m addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@""];
    [m addItemWithTitle:@"Select All" action:@selector(selectAll:) keyEquivalent:@""];
    return m;
}
- (void)openMenuLink:(NSMenuItem *)item { [self act:item.representedObject]; }
- (void)copyMenuLink:(NSMenuItem *)item {
    MCConversationLink *link = item.representedObject;
    const Acp::LinkTarget &t = link->target;
    NSPasteboard *pb = NSPasteboard.generalPasteboard;
    [pb clearContents];
    [pb setString:TNS(t.kind == Acp::LinkTarget::Kind::Web ? t.url : t.path) forType:NSPasteboardTypeString];
}

// The text alone, without the icons.
- (NSArray<NSPasteboardType> *)writablePasteboardTypes { return @[NSPasteboardTypeString]; }
- (BOOL)writeSelectionToPasteboard:(NSPasteboard *)pb type:(NSPasteboardType)type {
    if (![type isEqualToString:NSPasteboardTypeString]) return NO;
    NSMutableString *s = [NSMutableString string];
    for (NSValue *v in self.selectedRanges)
        [s appendString:[self.textStorage.string substringWithRange:v.rangeValue]];
    [s replaceOccurrencesOfString:@"\uFFFC" withString:@"" options:0 range:NSMakeRange(0, s.length)];
    return [pb setString:s forType:NSPasteboardTypeString];
}

// ---------------------------------------------------------- accessibility
// The rows and links that do something, each with what it says and, when it
// opens and closes, which it is. The text around them is the view's own.
- (NSArray *)accessibilityChildren {
    NSMutableArray *out = [NSMutableArray array];
    NSTextStorage *ts = self.textStorage;
    [ts enumerateAttribute:NSLinkAttributeName inRange:NSMakeRange(0, ts.length) options:0
                usingBlock:^(MCConversationLink *link, NSRange r, BOOL *stop) {
        (void)stop;
        if (![link isKindOfClass:MCConversationLink.class]) return;
        MCConversationLinkElement *e = [MCConversationLinkElement new];
        e.view = self;
        e.at = r.location;
        e.accessibilityParent = self;
        const BOOL opensRow = link.click != MCRowOpen;
        e.accessibilityRole = opensRow ? NSAccessibilityButtonRole : NSAccessibilityLinkRole;
        e.accessibilityLabel = link.label
            ?: [[ts.string substringWithRange:r] stringByReplacingOccurrencesOfString:@"\uFFFC" withString:@""];
        if (link.opens) {
            e.accessibilityExpanded = link.open;
            e.accessibilityHelp = link.open ? @"Closes it" : @"Shows what it holds";
        } else if (link.click == MCRowChange) {
            e.accessibilityHelp = @"Shows the file before and after this edit";
        }
        const NSRect box = [self.layoutManager
            boundingRectForGlyphRange:[self.layoutManager glyphRangeForCharacterRange:r actualCharacterRange:NULL]
                      inTextContainer:self.textContainer];
        const NSRect mine = NSOffsetRect(box, self.textContainerOrigin.x, self.textContainerOrigin.y);
        e.accessibilityFrame = [self.window convertRectToScreen:[self convertRect:mine toView:nil]];
        [out addObject:e];
    }];
    // Frames are where the rows are now; asked again after a scroll or an edit.
    return out;
}

// ------------------------------------------------------------- the checks
- (NSUInteger)rowCount { return _rows.size(); }
- (NSRange)rangeOfRow:(NSUInteger)row {
    NSUInteger at = 0;
    for (NSUInteger i = 0; i < row && i < _rows.size(); ++i) at += _rows[i].length;
    return NSMakeRange(at, row < _rows.size() ? _rows[row].length : 0);
}
- (NSString *)textOfRow:(NSUInteger)row {
    return [[self.textStorage.string substringWithRange:[self rangeOfRow:row]]
        stringByReplacingOccurrencesOfString:@"\uFFFC" withString:@""];
}
- (NSArray<NSValue *> *)linksOfRow:(NSUInteger)row {
    NSMutableArray *out = [NSMutableArray array];
    [self.textStorage enumerateAttribute:NSLinkAttributeName inRange:[self rangeOfRow:row] options:0
                              usingBlock:^(id link, NSRange r, BOOL *stop) {
        (void)stop;
        if (link) [out addObject:[NSValue valueWithRange:r]];
    }];
    return out;
}
- (void)clickLinkAt:(NSUInteger)index {
    if (index >= self.textStorage.length) return;
    id link = [self.textStorage attribute:NSLinkAttributeName atIndex:index effectiveRange:NULL];
    if (link) [self clickedOnLink:link atIndex:index];
}

@end
