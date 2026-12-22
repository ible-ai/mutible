// AgentPages.mm — see AgentPages.h.
#import "AgentPages.h"
#import "EditorFont.h"
#import "AgentModel.h"
#import "AppSettings.h"
#import "Appearance.h"
#import "CompareView.h"
#import "Lsp.h"
#import "PanelFont.h"

#include "AgentEdits.h"
#include "ChangeReview.h"
#include "AgentEvidence.h"
#include "AgentTranscript.h"
#include "InlineAgent.h"
#include "AgentView.h"
#include "Settings.h"
#include "SyntaxHighlighter.h"

#include <algorithm>
#include <cstring>
#include <map>
#include <memory>

static NSColor *PHex(unsigned rgb) {
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 0xFF) / 255.0
                               green:((rgb >> 8) & 0xFF) / 255.0
                                blue:(rgb & 0xFF) / 255.0
                               alpha:1];
}
static NSString *PNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}
static std::string PU8(NSString *s) { return s.UTF8String ? std::string(s.UTF8String) : ""; }
// Whose transcript it is, by its path (AgentTranscript::formatFor): the
// agent as the page names it, and who wrote its messages.
static BOOL IsAgy(NSString *transcript) {
    return AgentTranscript::isAntigravityTranscript(PU8(transcript));
}
static NSString *AgentOf(NSString *transcript) { return IsAgy(transcript) ? @"Antigravity" : @"Claude Code"; }
static NSString *AuthorOf(NSString *transcript) { return IsAgy(transcript) ? @"Antigravity" : @"Claude"; }

static NSColor *Muted() { return PHex(0x9D9D9D); }
static NSColor *Red() { return PHex(0xF14C4C); }
static NSColor *Green() { return PHex(0x73C991); }
static NSColor *Accent() { return PHex(0x4EA1F7); }

static const size_t kExpandBytes = 1 << 20;   // a whole output, shown up to 1 MB

// The Evidence page's colors for each kind of entry (A6), from the
// settings, so light and dark themes both work: the error color is the
// diagnostics' (as Problems and the squiggles), the rest the theme's.
static NSColor *ErrorColor() { return MCDiagnosticColor(1); }
static NSColor *CommandColor() { return [[AppSettings shared] syntax:TokenStyle::Function]; }
static NSColor *ToolColor() { return [[AppSettings shared] syntax:TokenStyle::Keyword]; }
static NSColor *PeerColor() { return [[AppSettings shared] syntax:TokenStyle::Type]; }
static NSColor *HookColor() { return [[AppSettings shared] syntax:TokenStyle::Comment]; }
static NSColor *LinkColor() { return [[AppSettings shared] markdown:MarkdownColor::Link]; }
static NSColor *PromptColor() { return [[AppSettings shared] markdown:MarkdownColor::Heading]; }
static NSColor *BoxColor() { return MCColor([AppSettings shared].settings.markdownCodeBackground()); }

// Sizes below are as designed round 13-point text; agents.font-size scales
// them all, the commands and what they printed included (PanelFont.h).
static const FontElement kPanel = FontElement::Agents;
// The number column, then every entry's text.
static CGFloat EntryIndent(void) { return MCPanelWidth(kPanel, 28); }

// A text block as wide as the container whose left padding moves what it
// holds `points` right (a margin on a box would leave the box's background
// under it, MarkdownRender's MCIndentBlock).
static NSTextBlock *IndentBlock(CGFloat points) {
    NSTextBlock *b = [NSTextBlock new];
    [b setValue:100 type:NSTextBlockPercentageValueType forDimension:NSTextBlockWidth];
    [b setWidth:points type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:NSRectEdgeMinX];
    return b;
}

// A command's output box: indented to the entries' text, tinted as a
// Markdown code block, so output reads apart from what ran it.
static NSArray<NSTextBlock *> *OutputBlocks(void) {
    NSTextBlock *box = [NSTextBlock new];
    [box setValue:100 type:NSTextBlockPercentageValueType forDimension:NSTextBlockWidth];
    box.backgroundColor = BoxColor();
    [box setWidth:8 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:NSRectEdgeMinX];
    [box setWidth:8 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:NSRectEdgeMaxX];
    [box setWidth:3 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:NSRectEdgeMinY];
    [box setWidth:3 type:NSTextBlockAbsoluteValueType forLayer:NSTextBlockPadding edge:NSRectEdgeMaxY];
    return @[IndentBlock(EntryIndent()), box];
}

// The preview's Markdown page made to sit among the entries (and in the
// conversation pane): its fonts scaled from the preview's 15 points (and zoom) to `size`, and every
// paragraph moved `indent` right (by a text block around its own, so
// quotes and code boxes move whole; a table stays as wide as the page).
NSAttributedString *MCFitMarkdown(NSAttributedString *page, CGFloat indent, CGFloat size) {
    NSMutableAttributedString *s = [page mutableCopy];
    const NSRange all = NSMakeRange(0, s.length);
    const CGFloat k = size / (15 * MAX(0.25, MCZoomScale()));
    [s enumerateAttribute:NSFontAttributeName inRange:all options:0
               usingBlock:^(NSFont *f, NSRange r, BOOL *stop) {
        (void)stop;
        if (f) [s addAttribute:NSFontAttributeName value:[NSFont fontWithDescriptor:f.fontDescriptor
                                                                               size:f.pointSize * k] ?: f
                         range:r];
    }];
    if (indent > 0) {
        NSTextBlock *outer = IndentBlock(indent);
        [s enumerateAttribute:NSParagraphStyleAttributeName inRange:all options:0
                   usingBlock:^(NSParagraphStyle *ps, NSRange r, BOOL *stop) {
            (void)stop;
            NSMutableParagraphStyle *m = ps ? [ps mutableCopy] : [NSMutableParagraphStyle new];
            for (NSTextBlock *b in m.textBlocks)
                if ([b isKindOfClass:NSTextTableBlock.class]) return;
            m.textBlocks = [@[outer] arrayByAddingObjectsFromArray:m.textBlocks ?: @[]];
            [s addAttribute:NSParagraphStyleAttributeName value:m range:r];
        }];
    }
    if (s.length && ![s.string hasSuffix:@"\n"])
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n"
            attributes:[s attributesAtIndex:s.length - 1 effectiveRange:NULL]]];
    return s;
}

// ===================================================================== evidence
// One command as the page shows it (main thread).
@interface MCEvCommand : NSObject
@property(nonatomic, copy) NSString *desc, *command, *cwd, *testName, *summary, *summaryLine, *result;
@property(nonatomic) BOOL answered, isError, commandCut, isTest, summaryFailed;
@property(nonatomic) NSTimeInterval time;
@property(nonatomic) BOOL loaded;                         // head and tail read
@property(nonatomic, copy) NSArray<NSString *> *head, *tail;
@property(nonatomic) long long omitted;
@property(nonatomic) BOOL whole;
@property(nonatomic) unsigned long long bytes;
@property(nonatomic, copy) NSString *full;                // the whole output, once expanded
@property(nonatomic) BOOL fullCut;
@property(nonatomic) NSUInteger stderrLines;              // the last of head + tail that are stderr
@property(nonatomic) NSUInteger fullStderrLines;          // the same for the whole output
- (BOOL)showsAs:(MCEvCommand *)other;                    // whether the page draws them alike
@end
static BOOL Same(id a, id b) { return a == b || [a isEqual:b]; }
@implementation MCEvCommand
- (BOOL)showsAs:(MCEvCommand *)o {
    return _answered == o.answered && _isError == o.isError && _commandCut == o.commandCut &&
           _isTest == o.isTest && _summaryFailed == o.summaryFailed && _loaded == o.loaded &&
           _omitted == o.omitted && _whole == o.whole && _fullCut == o.fullCut &&
           _stderrLines == o.stderrLines && _fullStderrLines == o.fullStderrLines &&
           Same(_desc, o.desc) && Same(_command, o.command) && Same(_testName, o.testName) &&
           Same(_summary, o.summary) && Same(_result, o.result) && Same(_head, o.head) &&
           Same(_tail, o.tail) && Same(_full, o.full);
}
@end

// One file edit the Evidence page lists among the commands (main thread).
@interface MCEvEdit : NSObject
@property(nonatomic, copy) NSString *tool, *path;
@property(nonatomic) NSTimeInterval time;
@property(nonatomic) BOOL answered, isError;
- (BOOL)showsAs:(MCEvEdit *)other;
@end
@implementation MCEvEdit
- (BOOL)showsAs:(MCEvEdit *)o {
    return _answered == o.answered && _isError == o.isError && _time == o.time &&
           Same(_tool, o.tool) && Same(_path, o.path);
}
@end

// One item of the session (AgentEvidence::Entry) as the page shows it.
@interface MCEvEntry : NSObject
@property(nonatomic) AgentEvidence::EntryKind kind;
@property(nonatomic) NSTimeInterval time;
@property(nonatomic) NSUInteger index;
@property(nonatomic, copy) NSString *tool, *text, *path, *peer, *subagentType;
@property(nonatomic) BOOL textCut, answered, isError;
@property(nonatomic, copy) NSArray<NSString *> *errorLines;   // a tool's error, its first lines
- (BOOL)showsAs:(MCEvEntry *)other;
@end
@implementation MCEvEntry
- (BOOL)showsAs:(MCEvEntry *)o {
    return _kind == o.kind && _time == o.time && _textCut == o.textCut && _isError == o.isError &&
           Same(_tool, o.tool) && Same(_text, o.text) && Same(_path, o.path) && Same(_peer, o.peer) &&
           Same(_subagentType, o.subagentType) && Same(_errorLines, o.errorLines);
}
@end

static NSString *ClockTime(NSTimeInterval t) {
    if (t <= 0) return @"";
    static NSDateFormatter *f;
    if (!f) {
        f = [NSDateFormatter new];
        f.dateStyle = NSDateFormatterNoStyle;
        f.timeStyle = NSDateFormatterMediumStyle;
    }
    return [f stringFromDate:[NSDate dateWithTimeIntervalSince1970:t]];
}

// What the queue remembers of an output it read.
struct LoadedOutput {
    AgentTranscript::Output out;
    std::string full;
    bool haveFull = false, fullCut = false;
};

static NSArray<NSString *> *Lines(const std::vector<std::string> &v) {
    NSMutableArray *a = [NSMutableArray arrayWithCapacity:v.size()];
    for (const std::string &l : v) [a addObject:PNS(AgentView::clipLine(AgentEvidence::stripAnsi(l)))];
    return a;
}

// An entry on the page: what its text was made from (the command, edit, or
// entry as read, and a message's Markdown once built), and where it is.
struct ShownEntry {
    id from = nil;
    NSAttributedString *markdown = nil;
    NSRange range{0, 0};
};

@interface MCEvidenceView : NSView
@end
@implementation MCEvidenceView
- (BOOL)isFlipped { return YES; }
@end

// Where the reader is on the page (readingPlace).
struct ReadingPlace {
    bool top = true;          // at the very top: stays there
    long part = -1;
    NSUInteger offset = 0;
    CGFloat past = 0;
};

@interface MCEvidencePage () <NSTextViewDelegate>
@end

@implementation MCEvidencePage {
    NSString *_name;
    __weak MCAgentModel *_model;
    dispatch_queue_t _queue;
    std::unique_ptr<AgentEvidence::Reader> _reader;          // on _queue
    std::map<std::string, LoadedOutput> _outputs;           // on _queue, by output key
    std::map<size_t, bool> _wantFull;                        // on _queue
    MCEvidenceView *_view;
    NSTextField *_titleLabel, *_infoLabel;
    NSScrollView *_scroll;       // the page's only one
    NSTextView *_commandsView;   // everything under the two lines at the top
    NSArray<MCEvCommand *> *_commands;
    NSArray<MCEvEdit *> *_edits;
    NSArray<MCEvEntry *> *_entries;
    std::map<std::string, std::vector<std::string>> _errorLines;   // on _queue, by tool use id
    // Markdown built for entries (by index, with the text it was built
    // from), those still to build, and the final message's.
    NSMutableDictionary<NSNumber *, NSAttributedString *> *_mdCache;
    NSMutableDictionary<NSNumber *, NSString *> *_mdCacheText;
    NSMutableIndexSet *_mdPending;
    BOOL _mdScheduled;
    CGFloat _mdWidth;
    CFAbsoluteTime _mdLastRender;
    NSAttributedString *_finalPage;
    NSString *_finalPageText;
    // What the text view holds: the parts above the commands, then a part an
    // entry, each with what it was made from (renderParts).
    NSAttributedString *_head;
    std::vector<ShownEntry> _shown;
    BOOL _redraw;                // every part again (new colors, sizes, a folder)
    BOOL _subagent, _drawnSubagent;
    NSString *_cwd, *_final, *_info;
    NSInteger _lastTest;
    BOOL _updating, _again, _closed;
    id _observer;
}

- (instancetype)initWithTranscript:(NSString *)transcript name:(NSString *)name
                             model:(MCAgentModel *)model {
    if ((self = [super init])) {
        _transcript = [transcript copy];
        _name = [name copy] ?: transcript.lastPathComponent;
        _model = model;
        _queue = dispatch_queue_create("mutible.evidence", DISPATCH_QUEUE_SERIAL);
        _reader.reset(new AgentEvidence::Reader(PU8(transcript)));
        _commands = @[];
        _entries = @[];
        _mdCache = [NSMutableDictionary dictionary];
        _mdCacheText = [NSMutableDictionary dictionary];
        _mdPending = [NSMutableIndexSet indexSet];
        _lastTest = -1;
        [self build];
        [self pageApplySettings];
        __weak MCEvidencePage *weakSelf = self;
        _observer = [NSNotificationCenter.defaultCenter
            addObserverForName:MCAgentModelDidChangeNotification object:model queue:nil
                    usingBlock:^(NSNotification *n) { (void)n; [weakSelf update]; }];
        [self update];
    }
    return self;
}

- (void)dealloc {
    if (_observer) [NSNotificationCenter.defaultCenter removeObserver:_observer];
}

// ---- MCEditorPage
- (NSString *)pageTitle { return [NSString stringWithFormat:@"Evidence: %@", _name]; }
- (NSString *)pageKind { return @"evidence"; }
- (NSString *)pageKey { return [@"evidence:" stringByAppendingString:_transcript]; }
- (NSView *)pageView { return _view; }
- (NSView *)pageFocusView { return _commandsView; }
- (void)pageClosed {
    _closed = YES;
    [NSObject cancelPreviousPerformRequestsWithTarget:self];
    if (_observer) [NSNotificationCenter.defaultCenter removeObserver:_observer];
    _observer = nil;
}

- (NSTextField *)label {
    NSTextField *l = [NSTextField labelWithString:@""];
    l.lineBreakMode = NSLineBreakByTruncatingTail;
    l.selectable = YES;
    return l;
}

- (NSTextView *)textViewIn:(NSScrollView *)scroll {
    NSTextView *tv = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 400, 100)];
    tv.editable = NO;
    tv.selectable = YES;
    tv.richText = YES;
    tv.drawsBackground = NO;
    tv.usesFontPanel = NO;
    tv.usesFindBar = YES;
    tv.incrementalSearchingEnabled = YES;
    tv.textContainerInset = NSMakeSize(6, 6);
    tv.minSize = NSMakeSize(0, 0);
    tv.maxSize = NSMakeSize(FLT_MAX, FLT_MAX);
    tv.verticallyResizable = YES;
    tv.horizontallyResizable = NO;
    tv.autoresizingMask = NSViewWidthSizable;
    tv.textContainer.widthTracksTextView = YES;
    tv.layoutManager.allowsNonContiguousLayout = YES;
    scroll.hasVerticalScroller = YES;
    // The scroll bar stays. With scroll bars that take room (a mouse, no
    // trackpad), one that came and went with the text's height gave the
    // wrapped rows a new width, and under non-contiguous layout the new
    // width's height is only what is laid out: the text no longer reached
    // past the page and could not be scrolled to its commands. Overlay
    // scroll bars take no room either way.
    scroll.autohidesScrollers = NO;
    scroll.drawsBackground = NO;
    scroll.documentView = tv;
    return tv;
}

- (void)build {
    _view = [[MCEvidenceView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)];
    _view.wantsLayer = YES;
    _view.postsFrameChangedNotifications = YES;
    __weak MCEvidencePage *weakSelf = self;
    [NSNotificationCenter.defaultCenter addObserverForName:NSViewFrameDidChangeNotification
                                                    object:_view queue:nil
                                                usingBlock:^(NSNotification *n) {
        (void)n;
        [weakSelf layout];
    }];
    _titleLabel = [self label];
    _infoLabel = [self label];
    _infoLabel.textColor = Muted();
    [_view addSubview:_titleLabel];
    [_view addSubview:_infoLabel];

    _scroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    _commandsView = [self textViewIn:_scroll];
    _commandsView.delegate = self;
    _commandsView.linkTextAttributes = @{NSCursorAttributeName: NSCursor.pointingHandCursor,
                                         NSForegroundColorAttributeName: Accent()};
    [_view addSubview:_scroll];
    _view.menu = MCAdjustSettingsMenu(@"agents", _view);
    [self layout];
}

- (void)layout {
    const CGFloat W = _view.bounds.size.width, H = _view.bounds.size.height, pad = 12;
    const CGFloat titleH = MCPanelHeight(kPanel, 20, 14), infoH = MCPanelHeight(kPanel, 16, 11.5);
    _titleLabel.frame = NSMakeRect(pad, 10, W - 2 * pad, titleH);
    _infoLabel.frame = NSMakeRect(pad, 11 + titleH, W - 2 * pad, infoH);
    const CGFloat top = 11 + titleH + infoH + 5;
    _scroll.frame = NSMakeRect(pad - 6, top, W - 2 * pad + 6, MAX(0, H - top - 4));
    if (_mdCache.count || _finalPage) {
        [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(widthSettled) object:nil];
        [self performSelector:@selector(widthSettled) withObject:nil afterDelay:0.3];
    }
}

- (void)pageApplySettings {
    AppSettings *cfg = [AppSettings shared];
    _view.layer.backgroundColor = [cfg background:Surface::Editor].CGColor;
    NSColor *text = [cfg text:Surface::Editor];
    _titleLabel.textColor = text;
    _titleLabel.font = MCPanelFont(kPanel, 14, NSFontWeightSemibold);
    _infoLabel.font = MCPanelFont(kPanel, 11.5);
    _commandsView.linkTextAttributes = @{NSCursorAttributeName: NSCursor.pointingHandCursor,
                                         NSForegroundColorAttributeName: LinkColor()};
    [self layout];
    // New colors or sizes: everything is drawn again in them.
    [self forgetMarkdown];
    _redraw = YES;
    [self render];
}

- (void)forgetMarkdown {
    [_mdCache removeAllObjects];
    [_mdCacheText removeAllObjects];
    _finalPage = nil;
}

// The page's width settled at a new size: Markdown (its tables) laid out
// for it again, once, not at every step of a resize.
- (void)widthSettled {
    if (_closed || fabs(_commandsView.textContainer.size.width - _mdWidth) < 24) return;
    [self forgetMarkdown];
    [self render];
}

- (NSColor *)textColor { return [[AppSettings shared] text:Surface::Editor]; }

// ------------------------------------------------------------- reading
- (void)update {
    if (_closed) return;
    if (_updating) { _again = YES; return; }
    _updating = YES;
    __weak MCEvidencePage *weakSelf = self;
    dispatch_async(_queue, ^{
        MCEvidencePage *s = weakSelf;
        if (!s) return;
        [s readOnQueue];
    });
}

static std::string OutputKey(const AgentEvidence::Command &c) {
    return c.toolUseId + "@" + std::to_string(c.output.offset) + "+" +
           std::to_string(c.output.length);
}

// On _queue: the commands, then each output's ends, published in two steps
// so the list shows at once and the outputs fill in. The first has the
// outputs read before, so a page already open never goes back to "Reading
// the output…".
- (void)readOnQueue {
    const AgentTranscript::Fs fs = AgentTranscript::posixFs();
    _reader->update(fs);
    const AgentEvidence::Evidence &ev = _reader->evidence();
    const std::string transcript = PU8(_transcript);

    auto make = [&](BOOL withOutputs) {
        NSMutableArray<MCEvCommand *> *cmds = [NSMutableArray arrayWithCapacity:ev.commands.size()];
        for (size_t i = 0; i < ev.commands.size(); i++) {
            const AgentEvidence::Command &c = ev.commands[i];
            MCEvCommand *m = [MCEvCommand new];
            m.desc = PNS(c.description);
            m.command = PNS(c.command);
            m.commandCut = c.commandCut;
            m.cwd = PNS(c.cwd.empty() ? ev.cwd : c.cwd);
            m.answered = c.answered;
            m.isError = c.isError;
            m.result = @(AgentView::resultWord(c));
            m.time = c.time;
            m.isTest = c.test != AgentEvidence::TestTool::None;
            m.testName = PNS(AgentEvidence::testToolName(c.test));
            m.summary = PNS(AgentView::summaryText(c.summary));
            m.summaryLine = PNS(c.summary.line);
            m.summaryFailed = c.summary.found && (c.summary.failed > 0 || c.summary.errors > 0);
            const std::string key = OutputKey(c);
            auto it = _outputs.find(key);
            if (c.answered && (withOutputs || it != _outputs.end())) {
                const bool live = c.inBackground;   // still being written: read it again
                if (withOutputs && (it == _outputs.end() || live)) {
                    LoadedOutput lo;
                    if (it != _outputs.end()) lo = it->second;
                    if (!c.persistedPath.empty()) {
                        lo.out = AgentTranscript::readTextFile(fs, c.persistedPath, 20, 20);
                        lo.out.persistedPath = c.persistedPath;
                    } else if (!c.output.empty()) {
                        lo.out = AgentTranscript::readOutput(fs, transcript, c.output, 20, 20);
                        if (!lo.out.persistedPath.empty()) {
                            std::string p = lo.out.persistedPath;
                            lo.out = AgentTranscript::readTextFile(fs, p, 20, 20);
                            lo.out.persistedPath = p;
                        }
                    }
                    it = _outputs.insert_or_assign(key, lo).first;
                }
                LoadedOutput &lo = it->second;
                if (withOutputs && _wantFull[i] && !lo.haveFull) {
                    bool cut = false;
                    if (!lo.out.persistedPath.empty()) {
                        std::string data;
                        fs.read(lo.out.persistedPath, 0, kExpandBytes + 1, &data);
                        cut = data.size() > kExpandBytes;
                        if (cut) data.resize(AgentView::clipLine(data, kExpandBytes).size() - 3);
                        lo.full = data;
                    } else {
                        lo.full = AgentTranscript::readOutputText(fs, transcript, c.output,
                                                                  kExpandBytes, &cut);
                    }
                    lo.full = AgentEvidence::stripAnsi(lo.full);
                    lo.haveFull = true;
                    lo.fullCut = cut;
                }
                m.loaded = YES;
                m.head = Lines(lo.out.head);
                m.tail = Lines(lo.out.tail);
                m.omitted = lo.out.omitted;
                m.whole = lo.out.whole;
                m.bytes = lo.out.bytes;
                if (!c.stderrText.empty()) {
                    // stderr comes last in the output: its lines in the tail.
                    std::vector<std::string> shown;
                    if (lo.out.whole) shown = lo.out.head;
                    shown.insert(shown.end(), lo.out.tail.begin(), lo.out.tail.end());
                    for (std::string &l : shown) l = AgentEvidence::stripAnsi(l);
                    size_t n = AgentEvidence::stderrLineCount(shown, c.stderrText);
                    if (!lo.out.whole) n = std::min(n, lo.out.tail.size());
                    m.stderrLines = n;
                }
                if (_wantFull[i] && lo.haveFull) {
                    m.full = PNS(lo.full);
                    m.fullCut = lo.fullCut;
                    if (!c.stderrText.empty() && !lo.fullCut) {
                        std::vector<std::string> last;
                        size_t end = lo.full.size();
                        while (end > 0 && last.size() < 200) {
                            size_t nl = lo.full.rfind('\n', end - 1);
                            size_t from = nl == std::string::npos ? 0 : nl + 1;
                            last.insert(last.begin(), lo.full.substr(from, end - from));
                            if (nl == std::string::npos) break;
                            end = nl;
                        }
                        m.fullStderrLines = AgentEvidence::stderrLineCount(last, c.stderrText);
                    }
                }
            } else if (!c.answered) {
                m.loaded = YES;   // nothing to read yet
            }
            [cmds addObject:m];
        }
        return cmds;
    };

    NSMutableArray<MCEvEdit *> *edits = [NSMutableArray arrayWithCapacity:ev.edits.size()];
    for (const AgentEvidence::FileEdit &fe : ev.edits) {
        MCEvEdit *e = [MCEvEdit new];
        e.tool = PNS(fe.tool);
        e.path = PNS(fe.path);
        e.time = fe.time;
        e.answered = fe.answered;
        e.isError = fe.isError;
        [edits addObject:e];
    }
    // The session item by item; a tool's error has its first lines read.
    NSMutableArray<MCEvEntry *> *entries = [NSMutableArray arrayWithCapacity:ev.entries.size()];
    for (const AgentEvidence::Entry &en : ev.entries) {
        MCEvEntry *e = [MCEvEntry new];
        e.kind = en.kind;
        e.time = en.time;
        e.index = en.index;
        e.tool = PNS(en.tool);
        e.text = PNS(en.text);
        e.textCut = en.textCut;
        e.path = PNS(en.path);
        e.peer = PNS(en.peer);
        e.subagentType = PNS(en.subagentType);
        e.answered = en.answered;
        e.isError = en.isError;
        if (en.isError && !en.output.empty() && !en.toolUseId.empty()) {
            auto it = _errorLines.find(en.toolUseId);
            if (it == _errorLines.end()) {
                AgentTranscript::Output o =
                    AgentTranscript::readOutput(fs, transcript, en.output, 6, 0, 8 * 1024);
                std::vector<std::string> lines;
                for (std::string l : o.head) {
                    for (const char *tag : {"<tool_use_error>", "</tool_use_error>"}) {
                        size_t at;
                        while ((at = l.find(tag)) != std::string::npos) l.erase(at, std::strlen(tag));
                    }
                    lines.push_back(AgentView::clipLine(AgentEvidence::stripAnsi(l)));
                }
                while (!lines.empty() && lines.back().empty()) lines.pop_back();
                it = _errorLines.emplace(en.toolUseId, lines).first;
            }
            NSMutableArray *el = [NSMutableArray array];
            for (const std::string &l : it->second) [el addObject:PNS(l)];
            e.errorLines = el;
        }
        [entries addObject:e];
    }
    const BOOL subagent = ev.subagent;
    NSString *final = PNS(ev.finalMessage);
    if (ev.finalCut) final = [final stringByAppendingString:@"…"];
    NSMutableArray *versions = [NSMutableArray array];
    for (const std::string &v : ev.versions) [versions addObject:PNS(v)];
    NSString *cwd = PNS(ev.cwd);
    NSInteger lastTest = ev.lastTest;
    int bad = ev.badLines;

    NSArray *first = make(NO);
    __weak MCEvidencePage *weakSelf = self;
    void (^publish)(NSArray *, BOOL) = ^(NSArray *cmds, BOOL done) {
        dispatch_async(dispatch_get_main_queue(), ^{
            MCEvidencePage *s = weakSelf;
            if (!s) return;
            s->_edits = edits;
            s->_entries = entries;
            s->_subagent = subagent;
            // agy's lines name no folder: its session's, from the model.
            NSString *folder = cwd.length ? cwd
                : ([s->_model sessionForTranscript:s->_transcript].cwd ?: @"");
            [s showCommands:cmds final:final cwd:folder versions:versions lastTest:lastTest
                   badLines:bad outputs:done];
        });
    };
    publish(first, NO);
    publish(make(YES), YES);
}

- (void)showCommands:(NSArray<MCEvCommand *> *)cmds final:(NSString *)final cwd:(NSString *)cwd
            versions:(NSArray<NSString *> *)versions lastTest:(NSInteger)lastTest
            badLines:(int)bad outputs:(BOOL)done {
    _commands = cmds;
    _final = final;
    if (!Same(cwd, _cwd) || _subagent != _drawnSubagent) _redraw = YES;   // in what entries say
    _drawnSubagent = _subagent;
    _cwd = cwd;
    _lastTest = lastTest;
    NSMutableArray<NSString *> *info = [NSMutableArray array];
    if (cwd.length) [info addObject:[cwd stringByAbbreviatingWithTildeInPath]];
    NSUInteger tests = 0;
    for (MCEvCommand *c in cmds) if (c.isTest) tests++;
    [info addObject:[NSString stringWithFormat:@"%lu %@, %lu %@", (unsigned long)cmds.count,
                     cmds.count == 1 ? @"command" : @"commands", (unsigned long)tests,
                     tests == 1 ? @"test run" : @"test runs"]];
    if (_edits.count)
        [info addObject:[NSString stringWithFormat:@"%lu file %@", (unsigned long)_edits.count,
                         _edits.count == 1 ? @"edit" : @"edits"]];
    NSUInteger messages = 0;
    for (MCEvEntry *e in _entries)
        if (e.kind == AgentEvidence::EntryKind::Message) messages++;
    if (messages)
        [info addObject:[NSString stringWithFormat:@"%lu %@ from %@", (unsigned long)messages,
                         messages == 1 ? @"message" : @"messages", AuthorOf(_transcript)]];
    if (versions.count)
        [info addObject:[NSString stringWithFormat:@"%@ %@", AgentOf(_transcript),
                         [versions componentsJoinedByString:@", "]]];
    if (bad > 0)
        [info addObject:[NSString stringWithFormat:@"%d unreadable %@ skipped", bad,
                         bad == 1 ? @"line" : @"lines"]];
    _info = [info componentsJoinedByString:@"  ·  "];
    if (done) {
        _loaded = YES;
        _outputsLoaded = YES;
    } else {
        _loaded = YES;
    }
    [self render];
    if (done) {
        _updating = NO;
        if (_again) {
            _again = NO;
            [self update];
        }
    }
    if (self.onUpdate) self.onUpdate();
}

// ------------------------------------------------------------- drawing
- (NSString *)finalMessageText { return _final ?: @""; }

- (NSString *)lastTestText {
    return _loaded ? [self lastTest:NSColor.textColor].string : @"";
}

- (NSUInteger)commandCount { return _commands.count; }

- (NSTextView *)commandsView { return _commandsView; }

- (void)render {
    _titleLabel.stringValue = _name ?: @"";
    _infoLabel.stringValue = _info ?: @"";
    [self renderParts];
}

// The top of the page: the final message whole, the last test command, and
// the heading over the commands.
- (NSAttributedString *)headText:(NSColor *)text {
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    if (!_loaded) {
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:@"Reading the transcript…"
            attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13),
                         NSForegroundColorAttributeName: Muted()}]];
        return s;
    }
    auto heading = [&](NSString *title, CGFloat before) {
        NSMutableParagraphStyle *ps = [NSMutableParagraphStyle new];
        ps.paragraphSpacingBefore = before;
        ps.paragraphSpacing = 5;
        [s appendAttributedString:[[NSAttributedString alloc]
            initWithString:[title stringByAppendingString:@"\n"]
                attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 10.5, NSFontWeightSemibold),
                             NSForegroundColorAttributeName: Muted(), NSKernAttributeName: @0.6,
                             NSParagraphStyleAttributeName: ps}]];
    };
    heading(@"FINAL MESSAGE", 0);
    // In the preview's look (it is Markdown), built again only when it or
    // the page's width changed.
    const CGFloat width = MAX(120, _commandsView.textContainer.size.width - 12);
    if (_final.length && self.markdown) {
        if (!_finalPage || ![_finalPageText isEqualToString:_final]) {
            NSAttributedString *page = self.markdown(_final, width);
            _finalPage = page ? MCFitMarkdown(page, 0, MCPanelPoints(kPanel, 13)) : nil;
            _finalPageText = _final;
            _mdWidth = _commandsView.textContainer.size.width;
        }
    } else {
        _finalPage = nil;
    }
    [s appendAttributedString:_finalPage ?: [[NSAttributedString alloc]
        initWithString:[_final.length ? _final : @"(The session has no reply with text yet.)"
                           stringByAppendingString:@"\n"]
            attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13),
                         NSForegroundColorAttributeName: _final.length ? text : Muted()}]];
    heading(@"LAST TEST COMMAND", 18);
    [s appendAttributedString:[self lastTest:text]];
    [s appendAttributedString:[[NSAttributedString alloc]
        initWithString:@"\n" attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13)}]];
    heading(@"COMMANDS", 18);
    if (!_entries.count)
        [s appendAttributedString:[[NSAttributedString alloc]
            initWithString:@"This session has nothing to show yet."
                attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13),
                             NSForegroundColorAttributeName: Muted()}]];
    return s;
}

- (NSAttributedString *)lastTest:(NSColor *)text {
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    NSFont *mono = MCPanelMonoFont(kPanel, 12.5, NSFontWeightRegular);
    NSFont *body = MCPanelFont(kPanel, 13);
    auto add = [&](NSString *str, NSFont *f, NSColor *c) {
        [s appendAttributedString:[[NSAttributedString alloc]
            initWithString:str attributes:@{NSFontAttributeName: f, NSForegroundColorAttributeName: c}]];
    };
    if (_lastTest < 0 || _lastTest >= (NSInteger)_commands.count) {
        add(@"No test command was run.", body, Muted());
    } else {
        MCEvCommand *c = _commands[(NSUInteger)_lastTest];
        if (c.summary.length) {
            add(c.summary, MCPanelFont(kPanel, 15, NSFontWeightSemibold),
                c.summaryFailed ? Red() : Green());
            add(@"\n", body, text);
        }
        NSString *result = !c.answered ? @"still running"
                         : c.isError   ? @"the command reported an error"
                                       : @"the command reported no error";
        add(result, body, !c.answered ? Muted() : c.isError ? Red() : text);
        if (!c.summary.length && c.answered) add(@"\nno test summary found in its output", body, Muted());
        add(@"\n", body, text);
        if (c.desc.length) {
            add(c.desc, body, text);
            add(@"\n", body, text);
        }
        NSString *cmd = c.command.length > 300
            ? [[c.command substringToIndex:300] stringByAppendingString:@"…"] : c.command;
        add([@"$ " stringByAppendingString:cmd ?: @""], mono, Muted());
        if (c.summaryLine.length && ![c.summaryLine isEqualToString:c.summary]) {
            add(@"\n", body, text);
            add(c.summaryLine, mono, Muted());
        }
    }
    return s;
}

- (NSAttributedString *)blockFor:(MCEvCommand *)c index:(NSUInteger)i color:(NSColor *)text {
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    NSFont *body = MCPanelFont(kPanel, 13);
    NSFont *bold = MCPanelFont(kPanel, 13, NSFontWeightSemibold);
    NSFont *mono = MCPanelMonoFont(kPanel, 12.5, NSFontWeightRegular);
    NSFont *small = MCPanelFont(kPanel, 11.5);
    NSMutableParagraphStyle *ps = [NSMutableParagraphStyle new];
    ps.headIndent = EntryIndent();
    ps.firstLineHeadIndent = 0;
    ps.paragraphSpacingBefore = 0;
    ps.tabStops = @[[[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentLeft location:EntryIndent() options:@{}]];
    NSMutableParagraphStyle *indented = [ps mutableCopy];
    indented.firstLineHeadIndent = EntryIndent();
    NSMutableParagraphStyle *first = [ps mutableCopy];
    first.paragraphSpacingBefore = 14;
    auto add = [&](NSString *str, NSDictionary *attrs) {
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:str ?: @"" attributes:attrs]];
    };
    auto link = [&](NSString *title, NSString *action) {
        add(title, @{NSFontAttributeName: small, NSParagraphStyleAttributeName: first,
                     NSLinkAttributeName: [NSURL URLWithString:[NSString stringWithFormat:
                         @"mutible-evidence://%@/%lu", action, (unsigned long)i]]});
    };
    // The heading line: number, description, marks, Open in Terminal.
    add([NSString stringWithFormat:@"%lu\t", (unsigned long)i + 1],
        @{NSFontAttributeName: small, NSForegroundColorAttributeName: Muted(),
          NSParagraphStyleAttributeName: first});
    add(c.desc.length ? c.desc : @"(no description)",
        @{NSFontAttributeName: c.desc.length ? bold : body,
          NSForegroundColorAttributeName: c.desc.length ? text : Muted(),
          NSParagraphStyleAttributeName: first});
    if (c.isTest) {
        add(@"   ", @{NSFontAttributeName: small, NSParagraphStyleAttributeName: first});
        add([NSString stringWithFormat:@" TEST %@ ", c.testName ?: @""],
            @{NSFontAttributeName: MCPanelFont(kPanel, 10.5, NSFontWeightBold),
              NSForegroundColorAttributeName: PHex(0x1E1E1E),
              NSBackgroundColorAttributeName: PHex(0xE2C08D),
              NSParagraphStyleAttributeName: first});
    }
    NSString *word = c.result ?: @"";
    add(@"   ", @{NSFontAttributeName: small, NSParagraphStyleAttributeName: first});
    add(word, @{NSFontAttributeName: MCPanelFont(kPanel, 11.5, NSFontWeightSemibold),
                NSForegroundColorAttributeName: !c.answered ? Muted() : c.isError ? Red() : Green(),
                NSParagraphStyleAttributeName: first});
    add(@"   ", @{NSFontAttributeName: small, NSParagraphStyleAttributeName: first});
    link(@"Open in Terminal", @"terminal");
    add(@"\n", @{NSFontAttributeName: body, NSParagraphStyleAttributeName: first});

    // The command.
    NSString *cmd = c.command ?: @"";
    if (c.commandCut) cmd = [cmd stringByAppendingString:@" …(cut)"];
    add([@"$ " stringByAppendingString:cmd],
        @{NSFontAttributeName: MCPanelMonoFont(kPanel, 12.5, NSFontWeightMedium),
          NSForegroundColorAttributeName: CommandColor(), NSParagraphStyleAttributeName: indented});
    add(@"\n", @{NSFontAttributeName: mono, NSParagraphStyleAttributeName: indented});
    if (c.isTest && c.answered) {
        NSString *sum = c.summary.length ? c.summary : @"no test summary found in its output";
        add(sum, @{NSFontAttributeName: bold,
                   NSForegroundColorAttributeName: !c.summary.length ? Muted()
                                                 : c.summaryFailed ? Red() : Green(),
                   NSParagraphStyleAttributeName: indented});
        add(@"\n", @{NSFontAttributeName: body, NSParagraphStyleAttributeName: indented});
    }

    // The output: its ends, or all of it once expanded, in a box of its
    // own; stderr and a failed command's exit line in the error color.
    NSMutableParagraphStyle *boxed = [NSMutableParagraphStyle new];
    boxed.textBlocks = OutputBlocks();
    NSDictionary *outAttrs = @{NSFontAttributeName: mono, NSForegroundColorAttributeName: text,
                               NSParagraphStyleAttributeName: boxed};
    NSDictionary *errAttrs = @{NSFontAttributeName: mono, NSForegroundColorAttributeName: ErrorColor(),
                               NSParagraphStyleAttributeName: boxed};
    NSDictionary *noteAttrs = @{NSFontAttributeName: small, NSForegroundColorAttributeName: Muted(),
                                NSParagraphStyleAttributeName: boxed};
    const NSUInteger shownLines = c.head.count + c.tail.count;
    NSUInteger lineNo = 0;
    auto outLine = [&](NSString *l, NSUInteger stderrFrom) {
        const BOOL exitLine = lineNo == 0 && c.isError && [l hasPrefix:@"Exit code "];
        NSDictionary *a = exitLine || lineNo >= stderrFrom ? errAttrs : outAttrs;
        add(l, a);
        add(@"\n", a);
        lineNo++;
    };
    if (!c.answered) {
        add(@"(no result yet)\n", @{NSFontAttributeName: small, NSForegroundColorAttributeName: Muted(),
                                    NSParagraphStyleAttributeName: indented});
    } else if (!c.loaded) {
        add(@"Reading the output…\n", @{NSFontAttributeName: small,
                                        NSForegroundColorAttributeName: Muted(),
                                        NSParagraphStyleAttributeName: indented});
    } else if (c.full) {
        // The whole output: its last stderr lines found from its end.
        NSString *full = [c.full hasSuffix:@"\n"] ? c.full : [c.full stringByAppendingString:@"\n"];
        NSUInteger split = full.length;
        if (c.fullStderrLines && full.length) {
            NSRange search = NSMakeRange(0, full.length - 1);   // past the last line's end
            NSUInteger found = 0;
            for (;;) {
                const NSRange nl = [full rangeOfString:@"\n" options:NSBackwardsSearch range:search];
                if (nl.location == NSNotFound) { split = 0; break; }
                if (++found == c.fullStderrLines) { split = nl.location + 1; break; }
                search = NSMakeRange(0, nl.location);
            }
        }
        // A big one is indented rather than boxed: a text block over many
        // thousands of paragraphs makes TextKit's layout of it slow.
        NSMutableDictionary *fullAttrs = [outAttrs mutableCopy], *fullErr = [errAttrs mutableCopy];
        if (full.length > 64 * 1024) {
            NSMutableParagraphStyle *plain = [NSMutableParagraphStyle new];
            plain.headIndent = plain.firstLineHeadIndent = EntryIndent() + 8;
            fullAttrs[NSParagraphStyleAttributeName] = fullErr[NSParagraphStyleAttributeName] = plain;
        }
        add([full substringToIndex:split], fullAttrs);
        if (split < full.length) add([full substringFromIndex:split], fullErr);
        if (c.fullCut) add(@"(cut at 1 MB)\n", noteAttrs);
        add(@"Show less", @{NSFontAttributeName: small, NSParagraphStyleAttributeName: indented,
                            NSLinkAttributeName: [NSURL URLWithString:[NSString stringWithFormat:
                                @"mutible-evidence://less/%lu", (unsigned long)i]]});
        add(@"\n", @{NSFontAttributeName: small, NSParagraphStyleAttributeName: indented});
    } else if (!c.head.count && !c.tail.count) {
        add(@"(no output)\n", @{NSFontAttributeName: small, NSForegroundColorAttributeName: Muted(),
                                NSParagraphStyleAttributeName: indented});
    } else {
        const NSUInteger stderrFrom = shownLines - MIN(c.stderrLines, shownLines);
        for (NSString *l in c.head) outLine(l, stderrFrom);
        if (!c.whole) {
            add([NSString stringWithFormat:@"⋯ %@  ", PNS(AgentView::moreLinesText(c.omitted))], noteAttrs);
            add(@"Show all", @{NSFontAttributeName: small, NSParagraphStyleAttributeName: boxed,
                               NSLinkAttributeName: [NSURL URLWithString:[NSString stringWithFormat:
                                   @"mutible-evidence://expand/%lu", (unsigned long)i]]});
            add(@"\n", @{NSFontAttributeName: small, NSParagraphStyleAttributeName: boxed});
        }
        for (NSString *l in c.tail) outLine(l, stderrFrom);
    }
    return s;
}

// Puts the page's text in step with what was read, a part at a time: only
// the parts that changed are written again, so a session at work (read
// again every two seconds) leaves the reader's place, their selection, and
// the rest of the layout alone.
- (void)renderParts {
    NSColor *text = [self textColor];
    NSAttributedString *head = [self headText:text];
    const size_t n = _loaded ? _entries.count : 0;
    const bool whole = _redraw || _shown.empty() || _shown.size() > n;
    std::vector<size_t> stale;   // the entries drawn again, in order
    std::vector<ShownEntry> shown(n);
    for (size_t i = 0; i < n; i++) {
        MCEvEntry *e = _entries[i];
        shown[i].from = [self sourceOf:e];
        shown[i].markdown = [self builtMarkdownFor:e index:i];
        if (!whole && i < _shown.size()) {
            const ShownEntry &was = _shown[i];
            shown[i].range = was.range;
            if (was.markdown == shown[i].markdown && [was.from class] == [shown[i].from class] &&
                (was.from == shown[i].from || [was.from showsAs:shown[i].from]))
                continue;
        }
        stale.push_back(i);
    }
    _mdLastRender = CFAbsoluteTimeGetCurrent();
    const bool headChanged = whole || ![head isEqualToAttributedString:_head];
    if (!headChanged && stale.empty()) {
        _shown.swap(shown);
        return;
    }

    const ReadingPlace place = [self readingPlace];
    NSTextStorage *ts = _commandsView.textStorage;
    if (whole || stale.size() > 100) {
        NSMutableAttributedString *all = [head mutableCopy];
        size_t next = 0;
        for (size_t i = 0; i < n; i++) {
            const bool again = next < stale.size() && stale[next] == i;
            if (again) next++;
            NSAttributedString *block = again ? [self entryBlock:_entries[i] index:i color:text]
                                              : [ts attributedSubstringFromRange:shown[i].range];
            shown[i].range = NSMakeRange(all.length, block.length);
            [all appendAttributedString:block];
        }
        [ts setAttributedString:all];
    } else {
        // From the last to the first, so the places before stay good.
        [ts beginEditing];
        for (size_t k = stale.size(); k-- > 0;) {
            const size_t i = stale[k];
            NSAttributedString *block = [self entryBlock:_entries[i] index:i color:text];
            const bool added = i >= _shown.size();
            // New entries go at the end, each in front of the ones after it.
            const NSUInteger end = _shown.empty() ? ts.length : NSMaxRange(_shown.back().range);
            [ts replaceCharactersInRange:added ? NSMakeRange(end, 0) : shown[i].range
                    withAttributedString:block];
            shown[i].range.length = block.length;
        }
        if (headChanged)
            [ts replaceCharactersInRange:NSMakeRange(0, _head.length) withAttributedString:head];
        [ts endEditing];
        NSUInteger at = head.length;
        for (ShownEntry &e : shown) {
            e.range.location = at;
            at += e.range.length;
        }
    }
    _head = head;
    _shown.swap(shown);
    _redraw = NO;
    [self goToReadingPlace:place];
}

// What an entry's text is made from: the command or the edit it names, or
// the entry itself.
- (id)sourceOf:(MCEvEntry *)e {
    using K = AgentEvidence::EntryKind;
    if (e.kind == K::Command && e.index < _commands.count) return _commands[e.index];
    if (e.kind == K::Edit && e.index < _edits.count) return _edits[e.index];
    return e;
}

// The part at the top of the view (-1 the head), how far into it the first
// line on show begins, and how much of that line is scrolled away.
- (ReadingPlace)readingPlace {
    ReadingPlace p;
    NSClipView *clip = _scroll.contentView;
    if (NSMinY(clip.bounds) <= 0.5 || !_commandsView.textStorage.length) return p;
    NSLayoutManager *lm = _commandsView.layoutManager;
    // Asking can lay out lines above the view, and AppKit then scrolls to
    // keep what it shows in place: ask again from where that left it.
    CGFloat y = 0;
    NSUInteger glyph = 0;
    for (int tries = 0; tries < 4; tries++) {
        y = NSMinY(clip.bounds) - _commandsView.textContainerInset.height;
        glyph = [lm glyphIndexForPoint:NSMakePoint(0, y) inTextContainer:_commandsView.textContainer];
        if (NSMinY(clip.bounds) - _commandsView.textContainerInset.height == y) break;
    }
    NSRange line = NSMakeRange(glyph, 0);
    const NSRect r = [lm lineFragmentRectForGlyphAtIndex:glyph effectiveRange:&line];
    const NSUInteger at = [lm characterIndexForGlyphAtIndex:line.location];
    p.top = false;
    p.past = y - NSMinY(r);
    p.offset = at;
    for (size_t i = 0; i < _shown.size(); i++)
        if (NSLocationInRange(at, _shown[i].range)) {
            p.part = (long)i;
            p.offset = at - _shown[i].range.location;
            break;
        }
    return p;
}

- (void)goToReadingPlace:(const ReadingPlace &)p {
    NSClipView *clip = _scroll.contentView;
    if (p.top) {
        [clip scrollToPoint:NSMakePoint(0, 0)];
        [_scroll reflectScrolledClipView:clip];
        return;
    }
    const NSUInteger length = _commandsView.textStorage.length;
    const NSRange part = p.part >= 0 && (size_t)p.part < _shown.size()
        ? _shown[(size_t)p.part].range : NSMakeRange(0, _head.length);
    const NSUInteger at = part.location + MIN(p.offset, part.length ? part.length - 1 : 0);
    if (at >= length) return;
    NSLayoutManager *lm = _commandsView.layoutManager;
    const NSUInteger glyph = [lm glyphIndexForCharacterAtIndex:at];
    const NSRect r = [lm lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL];
    const CGFloat y = NSMinY(r) + MIN(p.past, NSHeight(r)) + _commandsView.textContainerInset.height;
    // Layout is not contiguous: without the lines to show laid out, the view
    // is still shorter than the place, and the clip view goes back up.
    [lm ensureLayoutForBoundingRect:NSMakeRect(0, NSMinY(r), NSWidth(clip.bounds), NSHeight(clip.bounds))
                    inTextContainer:_commandsView.textContainer];
    [_commandsView sizeToFit];
    [clip scrollToPoint:NSMakePoint(0, MAX(0, y))];
    [_scroll reflectScrolledClipView:clip];
}

// The paragraph style every entry's first line has: its text at the
// entries' indent, a gap above (smaller for a one-line entry).
static NSParagraphStyle *EntryStyle(CGFloat before) {
    NSMutableParagraphStyle *ps = [NSMutableParagraphStyle new];
    ps.headIndent = EntryIndent();
    ps.paragraphSpacingBefore = before;
    ps.tabStops = @[[[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentLeft location:EntryIndent()
                                                     options:@{}]];
    return ps;
}

- (NSString *)shownPath:(NSString *)path {
    return _cwd.length && [path hasPrefix:[_cwd stringByAppendingString:@"/"]]
        ? [path substringFromIndex:_cwd.length + 1] : [path stringByAbbreviatingWithTildeInPath];
}

// One item of the session, by its kind.
- (NSAttributedString *)entryBlock:(MCEvEntry *)e index:(NSUInteger)i color:(NSColor *)text {
    using K = AgentEvidence::EntryKind;
    switch (e.kind) {
    case K::Command:
        return e.index < _commands.count ? [self blockFor:_commands[e.index] index:e.index color:text]
                                         : [NSAttributedString new];
    case K::Edit:
        return e.index < _edits.count ? [self editBlock:_edits[e.index] index:e.index color:text]
                                      : [NSAttributedString new];
    case K::Prompt: case K::Message: case K::SentMessage: case K::ReceivedMessage:
        return [self messageBlock:e index:i color:text];
    default:
        return [self lineBlock:e index:i color:text];
    }
}

// What was asked, what Claude said, a message to or from another session:
// who, when, then the Markdown.
- (NSAttributedString *)messageBlock:(MCEvEntry *)e index:(NSUInteger)i color:(NSColor *)text {
    using K = AgentEvidence::EntryKind;
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    NSParagraphStyle *ps = EntryStyle(16);
    NSString *who;
    NSColor *whoColor;
    switch (e.kind) {
    case K::Prompt:
        who = _subagent ? @"The parent agent asked" : @"You asked";
        whoColor = PromptColor();
        break;
    case K::SentMessage:
        who = [NSString stringWithFormat:@"→ Message to %@", e.peer.length ? e.peer : @"another session"];
        whoColor = PeerColor();
        break;
    case K::ReceivedMessage:
        who = [NSString stringWithFormat:@"← Message from %@", e.peer.length ? e.peer : @"another session"];
        whoColor = PeerColor();
        break;
    default:
        who = AuthorOf(_transcript);
        whoColor = text;
        break;
    }
    auto add = [&](NSString *str, NSDictionary *attrs) {
        NSMutableDictionary *a = [attrs mutableCopy];
        a[NSParagraphStyleAttributeName] = ps;
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:str ?: @"" attributes:a]];
    };
    add(@"\t", @{NSFontAttributeName: MCPanelFont(kPanel, 11.5)});
    add(who, @{NSFontAttributeName: MCPanelFont(kPanel, 12.5, NSFontWeightSemibold),
               NSForegroundColorAttributeName: whoColor});
    NSString *when = ClockTime(e.time);
    if (when.length)
        add([@"   " stringByAppendingString:when],
            @{NSFontAttributeName: MCPanelFont(kPanel, 11.5), NSForegroundColorAttributeName: Muted()});
    add(@"\n", @{NSFontAttributeName: MCPanelFont(kPanel, 11.5)});
    [s appendAttributedString:[self markdownFor:e index:i color:text]];
    return s;
}

static NSString *MarkdownOf(MCEvEntry *e) {
    return e.textCut ? [e.text stringByAppendingString:@"\n\n*(cut here: the rest is in the transcript)*"]
                     : e.text ?: @"";
}

- (NSAttributedString *)builtMarkdownFor:(MCEvEntry *)e index:(NSUInteger)i {
    NSAttributedString *hit = _mdCache[@(i)];
    return hit && [_mdCacheText[@(i)] isEqualToString:MarkdownOf(e)] ? hit : nil;
}

// An entry's Markdown, as built; until its turn (or with no builder), its
// text plain at the entries' indent.
- (NSAttributedString *)markdownFor:(MCEvEntry *)e index:(NSUInteger)i color:(NSColor *)text {
    NSString *md = MarkdownOf(e);
    NSAttributedString *hit = [self builtMarkdownFor:e index:i];
    if (hit) return hit;
    if (self.markdown) {
        [_mdPending addIndex:i];
        [self scheduleMarkdown];
    }
    NSMutableParagraphStyle *ps = [NSMutableParagraphStyle new];
    ps.headIndent = ps.firstLineHeadIndent = EntryIndent();
    ps.paragraphSpacingBefore = 4;
    return [[NSAttributedString alloc]
        initWithString:[md stringByAppendingString:@"\n"]
            attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13),
                         NSForegroundColorAttributeName: text, NSParagraphStyleAttributeName: ps}];
}

- (void)scheduleMarkdown {
    if (_mdScheduled) return;
    _mdScheduled = YES;
    __weak MCEvidencePage *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{ [weakSelf buildMarkdownSlice]; });
}

// Builds pending entries' Markdown for about 12 ms, then lets the window
// draw: a long session's messages fill in over a few turns, never one
// stall. The page is shown again when all are built (and every 0.3 s on
// the way).
- (void)buildMarkdownSlice {
    _mdScheduled = NO;
    if (_closed || !self.markdown) return;
    const CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
    const CGFloat width = MAX(120, _commandsView.textContainer.size.width - 12 - EntryIndent());
    _mdWidth = _commandsView.textContainer.size.width;
    BOOL built = NO;
    while (_mdPending.count && CFAbsoluteTimeGetCurrent() - t0 < 0.012) {
        const NSUInteger i = _mdPending.firstIndex;
        [_mdPending removeIndex:i];
        if (i >= _entries.count) continue;
        NSString *md = MarkdownOf(_entries[i]);
        if ([_mdCacheText[@(i)] isEqualToString:md] && _mdCache[@(i)]) continue;
        NSAttributedString *page = self.markdown(md, width);
        if (!page) continue;
        _mdCache[@(i)] = MCFitMarkdown(page, EntryIndent(), MCPanelPoints(kPanel, 13));
        _mdCacheText[@(i)] = md;
        built = YES;
    }
    if (_mdPending.count) [self scheduleMarkdown];
    if (built && (!_mdPending.count || CFAbsoluteTimeGetCurrent() - _mdLastRender > 0.3)) {
        [self renderParts];
        if (self.onUpdate) self.onUpdate();
    }
}

- (BOOL)markdownBuilt {
    if (!self.markdown) return YES;
    if (_mdPending.count) return NO;
    using K = AgentEvidence::EntryKind;
    for (NSUInteger i = 0; i < _entries.count; i++) {
        const K k = _entries[i].kind;
        if ((k == K::Prompt || k == K::Message || k == K::SentMessage || k == K::ReceivedMessage) &&
            !(_mdCache[@(i)] && [_mdCacheText[@(i)] isEqualToString:MarkdownOf(_entries[i])]))
            return NO;
    }
    return YES;
}

// A tool call, a subagent started, a task ending, a hook: one line, with
// a tool's error or a hook's words under it.
- (NSAttributedString *)lineBlock:(MCEvEntry *)e index:(NSUInteger)i color:(NSColor *)text {
    using K = AgentEvidence::EntryKind;
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    NSParagraphStyle *ps = EntryStyle(8);
    NSFont *small = MCPanelFont(kPanel, 11.5);
    NSFont *label = MCPanelFont(kPanel, 12, NSFontWeightSemibold);
    NSFont *mono = MCPanelMonoFont(kPanel, 12.5, NSFontWeightRegular);
    auto add = [&](NSString *str, NSDictionary *attrs) {
        NSMutableDictionary *a = [attrs mutableCopy];
        if (!a[NSParagraphStyleAttributeName]) a[NSParagraphStyleAttributeName] = ps;
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:str ?: @"" attributes:a]];
    };
    add(@"\t", @{NSFontAttributeName: small});
    NSArray<NSString *> *under = nil;
    NSColor *underColor = Muted();
    switch (e.kind) {
    case K::Subagent:
        add(@"Subagent", @{NSFontAttributeName: label, NSForegroundColorAttributeName: PeerColor()});
        add(@"  ", @{NSFontAttributeName: small});
        add(e.text.length ? e.text : @"(no description)",
            @{NSFontAttributeName: MCPanelFont(kPanel, 13), NSForegroundColorAttributeName: text});
        if (e.subagentType.length)
            add([NSString stringWithFormat:@"  %@", e.subagentType],
                @{NSFontAttributeName: small, NSForegroundColorAttributeName: Muted()});
        break;
    case K::Notification:
        add([e.tool isEqualToString:@"command"] ? [@"Ran " stringByAppendingString:e.text ?: @""] : e.text,
            @{NSFontAttributeName: MCPanelFont(kPanel, 12),
              NSForegroundColorAttributeName: e.isError ? ErrorColor() : Muted()});
        break;
    case K::Hook:
        add(e.tool.length ? [@"Hook " stringByAppendingString:e.tool] : @"Hook",
            @{NSFontAttributeName: label, NSForegroundColorAttributeName: HookColor()});
        under = [e.text componentsSeparatedByString:@"\n"];
        if (under.count > 6) under = [[under subarrayWithRange:NSMakeRange(0, 6)] arrayByAddingObject:@"…"];
        underColor = e.isError ? ErrorColor() : Muted();
        break;
    default:   // a tool call
        add(e.tool, @{NSFontAttributeName: label, NSForegroundColorAttributeName: ToolColor()});
        if (e.path.length) {
            add(@"  ", @{NSFontAttributeName: small});
            add([self shownPath:e.path],
                @{NSFontAttributeName: MCPanelMonoFont(kPanel, 12.5, NSFontWeightRegular),
                  NSLinkAttributeName: [NSURL URLWithString:[NSString stringWithFormat:
                      @"mutible-evidence://open/%lu", (unsigned long)i]]});
        }
        if (e.text.length)
            add([@"  " stringByAppendingString:e.text],
                @{NSFontAttributeName: mono, NSForegroundColorAttributeName: Muted()});
        if (e.isError) {
            add(@"   error", @{NSFontAttributeName: MCPanelFont(kPanel, 11.5, NSFontWeightSemibold),
                               NSForegroundColorAttributeName: ErrorColor()});
            under = e.errorLines;
            underColor = ErrorColor();
        }
        break;
    }
    NSString *when = ClockTime(e.time);
    if (when.length)
        add([@"   " stringByAppendingString:when],
            @{NSFontAttributeName: small, NSForegroundColorAttributeName: Muted()});
    add(@"\n", @{NSFontAttributeName: small});
    if (under.count) {
        NSMutableParagraphStyle *ups = [NSMutableParagraphStyle new];
        ups.headIndent = ups.firstLineHeadIndent = EntryIndent();
        for (NSString *l in under)
            add([l stringByAppendingString:@"\n"],
                @{NSFontAttributeName: mono, NSForegroundColorAttributeName: underColor,
                  NSParagraphStyleAttributeName: ups});
    }
    return s;
}

- (NSUInteger)entryCount { return _entries.count; }

- (NSString *)entryKind:(NSUInteger)index {
    return index < _entries.count ? @(AgentEvidence::entryKindName(_entries[index].kind)) : @"";
}

- (NSRange)entryRange:(NSUInteger)index {
    return index < _shown.size() ? _shown[index].range : NSMakeRange(NSNotFound, 0);
}

// One file edit: the tool's word, the file (a link to its page), the time.
- (NSAttributedString *)editBlock:(MCEvEdit *)e index:(NSUInteger)i color:(NSColor *)text {
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    NSFont *small = MCPanelFont(kPanel, 11.5);
    NSMutableParagraphStyle *ps = [NSMutableParagraphStyle new];
    ps.headIndent = EntryIndent();
    ps.paragraphSpacingBefore = 8;
    ps.tabStops = @[[[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentLeft location:EntryIndent() options:@{}]];
    auto add = [&](NSString *str, NSDictionary *attrs) {
        NSMutableDictionary *a = [attrs mutableCopy];
        a[NSParagraphStyleAttributeName] = ps;
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:str ?: @"" attributes:a]];
    };
    NSString *word = [e.tool isEqualToString:@"Write"] ? @"Wrote"
                   : [e.tool isEqualToString:@"NotebookEdit"] ? @"Edited a cell of" : @"Edited";
    add(@"\t", @{NSFontAttributeName: small});
    add([word stringByAppendingString:@" "],
        @{NSFontAttributeName: MCPanelFont(kPanel, 12, NSFontWeightSemibold),
          NSForegroundColorAttributeName: ToolColor()});
    NSString *shown = [self shownPath:e.path];
    add(shown, @{NSFontAttributeName: MCPanelMonoFont(kPanel, 12.5, NSFontWeightRegular),
                 NSLinkAttributeName: [NSURL URLWithString:[NSString stringWithFormat:
                     @"mutible-evidence://file/%lu", (unsigned long)i]]});
    if (e.answered && e.isError)
        add(@"   refused", @{NSFontAttributeName: MCPanelFont(kPanel, 11.5, NSFontWeightSemibold),
                             NSForegroundColorAttributeName: Red()});
    NSString *when = ClockTime(e.time);
    if (when.length)
        add([@"   " stringByAppendingString:when],
            @{NSFontAttributeName: small, NSForegroundColorAttributeName: Muted()});
    add(@"\n", @{NSFontAttributeName: small});
    return s;
}

- (NSUInteger)editCount { return _edits.count; }

- (NSString *)editText:(NSUInteger)index {
    if (index >= _edits.count) return @"";
    return [self editBlock:_edits[index] index:index color:NSColor.textColor].string;
}

- (void)openEdit:(NSUInteger)index {
    if (index < _edits.count && self.onShowFileChanges) self.onShowFileChanges(_edits[index].path);
}

- (NSString *)commandText:(NSUInteger)index {
    if (index >= _commands.count) return @"";
    return [self blockFor:_commands[index] index:index color:NSColor.textColor].string;
}

// ------------------------------------------------------------- actions
- (NSMenu *)textView:(NSTextView *)tv menu:(NSMenu *)menu forEvent:(NSEvent *)event
             atIndex:(NSUInteger)charIndex {
    (void)event; (void)charIndex;
    MCAddAdjustSettingsItem(menu, @"agents", tv);
    return menu;
}

- (BOOL)textView:(NSTextView *)tv clickedOnLink:(id)link atIndex:(NSUInteger)charIndex {
    (void)tv; (void)charIndex;
    NSURL *url = [link isKindOfClass:NSURL.class] ? link : [NSURL URLWithString:[link description]];
    if (![url.scheme isEqualToString:@"mutible-evidence"]) {
        // A link in a message: a web address, or a file named from the
        // session's folder.
        NSString *href = [link isKindOfClass:NSURL.class] ? [link absoluteString] : [link description];
        if (!href.length || !self.onOpenLink) return NO;
        if (url.scheme.length && ![url.scheme isEqualToString:@"file"]) {
            if (![url.scheme isEqualToString:@"http"] && ![url.scheme isEqualToString:@"https"]) return YES;
            self.onOpenLink(href, YES);
            return YES;
        }
        NSString *path = url.scheme.length ? url.path : (href.stringByRemovingPercentEncoding ?: href);
        const NSRange hash = [path rangeOfString:@"#"];
        if (hash.location != NSNotFound) path = [path substringToIndex:hash.location];
        if (!path.length) return YES;
        if (!path.isAbsolutePath && _cwd.length) path = [_cwd stringByAppendingPathComponent:path];
        self.onOpenLink(path.stringByStandardizingPath, NO);
        return YES;
    }
    NSUInteger i = (NSUInteger)url.lastPathComponent.integerValue;
    if ([url.host isEqualToString:@"expand"]) [self expandCommand:i];
    else if ([url.host isEqualToString:@"less"]) [self collapseCommand:i];
    else if ([url.host isEqualToString:@"terminal"]) [self openCommandInTerminal:i];
    else if ([url.host isEqualToString:@"file"]) [self openEdit:i];
    else if ([url.host isEqualToString:@"open"] && i < _entries.count && _entries[i].path.length &&
             self.onOpenLink)
        self.onOpenLink(_entries[i].path, NO);
    return YES;
}

- (void)expandCommand:(NSUInteger)index {
    if (index >= _commands.count) return;
    dispatch_async(_queue, ^{ self->_wantFull[index] = true; });
    [self update];
}

- (void)collapseCommand:(NSUInteger)index {
    if (index >= _commands.count) return;
    dispatch_async(_queue, ^{ self->_wantFull[index] = false; });
    _commands[index].full = nil;
    for (ShownEntry &e : _shown)
        if (e.from == _commands[index]) e.from = nil;   // drawn again
    [self render];
}

- (BOOL)isExpanded:(NSUInteger)index {
    return index < _commands.count && _commands[index].full != nil;
}

- (void)openCommandInTerminal:(NSUInteger)index {
    if (index >= _commands.count || !self.onOpenInTerminal) return;
    MCEvCommand *c = _commands[index];
    self.onOpenInTerminal(c.command ?: @"", c.cwd.length ? c.cwd : _cwd);
}

@end

// ================================================================ a session's file
// One change as the page shows it (main thread).
@interface MCFileChange : NSObject
@property(nonatomic) AgentEdits::Tool tool;
@property(nonatomic, copy) NSString *oldText, *putText;   // what it replaced, and put in
@property(nonatomic) NSTimeInterval time;
@property(nonatomic) BOOL replaceAll, refused, answered, created;
@property(nonatomic) NSInteger part, parts;
@property(nonatomic) AgentEdits::Standing standing;
@end
@implementation MCFileChange
@end

static std::u16string U16Of(NSString *s) {
    std::u16string out(s.length, u'\0');
    if (s.length) [s getCharacters:(unichar *)out.data() range:NSMakeRange(0, s.length)];
    return out;
}

@interface MCSessionFilePage () <NSTextViewDelegate>
@end

@implementation MCSessionFilePage {
    NSString *_name;
    __weak MCAgentModel *_model;
    dispatch_queue_t _queue;
    MCEvidenceView *_view;
    NSTextField *_titleLabel, *_infoLabel;
    NSScrollView *_scroll;
    NSTextView *_text;
    NSArray<MCFileChange *> *_changes;
    NSString *_before, *_now, *_why, *_summary;
    BOOL _existedBefore, _existsNow, _updating, _again, _closed;
    NSInteger _standing, _gone, _unreadable;
    id _observer;
}

- (instancetype)initWithTranscript:(NSString *)transcript sessionName:(NSString *)name
                              file:(NSString *)path model:(MCAgentModel *)model {
    if ((self = [super init])) {
        _transcript = [transcript copy];
        _path = [path copy];
        _name = name.length ? [name copy] : transcript.lastPathComponent;
        _model = model;
        _queue = dispatch_queue_create("mutible.session-file", DISPATCH_QUEUE_SERIAL);
        _changes = @[];
        [self build];
        [self pageApplySettings];
        __weak MCSessionFilePage *weakSelf = self;
        _observer = [NSNotificationCenter.defaultCenter
            addObserverForName:MCAgentModelDidChangeNotification object:model queue:nil
                    usingBlock:^(NSNotification *n) { (void)n; [weakSelf update]; }];
        [self update];
    }
    return self;
}

- (void)dealloc {
    if (_observer) [NSNotificationCenter.defaultCenter removeObserver:_observer];
}

// ---- MCEditorPage
- (NSString *)pageTitle {
    return [NSString stringWithFormat:@"%@, changed by %@", _path.lastPathComponent, _name];
}
- (NSString *)pageKind { return @"session-file"; }
- (NSString *)pageKey {
    return [NSString stringWithFormat:@"session-file:%@#%@", _transcript, _path];
}
- (NSView *)pageView { return _view; }
- (NSView *)pageFocusView { return _text; }
- (void)pageClosed {
    _closed = YES;
    if (_observer) [NSNotificationCenter.defaultCenter removeObserver:_observer];
    _observer = nil;
}

- (void)build {
    _view = [[MCEvidenceView alloc] initWithFrame:NSMakeRect(0, 0, 600, 400)];
    _view.wantsLayer = YES;
    _view.postsFrameChangedNotifications = YES;
    __weak MCSessionFilePage *weakSelf = self;
    [NSNotificationCenter.defaultCenter addObserverForName:NSViewFrameDidChangeNotification
                                                    object:_view queue:nil
                                                usingBlock:^(NSNotification *n) {
        (void)n;
        [weakSelf layout];
    }];
    _titleLabel = [NSTextField labelWithString:@""];
    _titleLabel.lineBreakMode = NSLineBreakByTruncatingMiddle;
    _titleLabel.selectable = YES;
    _infoLabel = [NSTextField labelWithString:@""];
    _infoLabel.textColor = Muted();
    _infoLabel.lineBreakMode = NSLineBreakByTruncatingMiddle;
    _infoLabel.selectable = YES;
    [_view addSubview:_titleLabel];
    [_view addSubview:_infoLabel];
    _scroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    _text = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 400, 100)];
    _text.editable = NO;
    _text.selectable = YES;
    _text.richText = YES;
    _text.drawsBackground = NO;
    _text.usesFontPanel = NO;
    _text.usesFindBar = YES;
    _text.incrementalSearchingEnabled = YES;
    _text.textContainerInset = NSMakeSize(6, 6);
    _text.minSize = NSMakeSize(0, 0);
    _text.maxSize = NSMakeSize(FLT_MAX, FLT_MAX);
    _text.verticallyResizable = YES;
    _text.horizontallyResizable = NO;
    _text.autoresizingMask = NSViewWidthSizable;
    _text.textContainer.widthTracksTextView = YES;
    _text.layoutManager.allowsNonContiguousLayout = YES;
    _text.delegate = self;
    _text.linkTextAttributes = @{NSCursorAttributeName: NSCursor.pointingHandCursor,
                                 NSForegroundColorAttributeName: Accent()};
    _scroll.hasVerticalScroller = YES;
    _scroll.autohidesScrollers = NO;   // stays, as the Evidence page's (textViewIn:)
    _scroll.drawsBackground = NO;
    _scroll.documentView = _text;
    [_view addSubview:_scroll];
    _view.menu = MCAdjustSettingsMenu(@"agents", _view);
    [self layout];
}

- (void)layout {
    const CGFloat W = _view.bounds.size.width, H = _view.bounds.size.height, pad = 12;
    const CGFloat titleH = MCPanelHeight(kPanel, 20, 14), infoH = MCPanelHeight(kPanel, 16, 11.5);
    _titleLabel.frame = NSMakeRect(pad, 10, W - 2 * pad, titleH);
    _infoLabel.frame = NSMakeRect(pad, 11 + titleH, W - 2 * pad, infoH);
    const CGFloat top = 11 + titleH + infoH + 5;
    _scroll.frame = NSMakeRect(pad - 6, top, W - 2 * pad + 6, MAX(0, H - top - 4));
}

- (void)pageApplySettings {
    AppSettings *cfg = [AppSettings shared];
    _view.layer.backgroundColor = [cfg background:Surface::Editor].CGColor;
    _titleLabel.textColor = [cfg text:Surface::Editor];
    _titleLabel.font = MCPanelFont(kPanel, 14, NSFontWeightSemibold);
    _infoLabel.font = MCPanelFont(kPanel, 11.5);
    [self layout];
    [self render];
}

- (NSTextView *)textView { return _text; }
- (NSUInteger)changeCount { return _changes.count; }

// ------------------------------------------------------------- reading
- (void)update {
    if (_closed) return;
    if (_updating) { _again = YES; return; }
    _updating = YES;
    NSString *transcript = _transcript, *path = _path;
    __weak MCSessionFilePage *weakSelf = self;
    dispatch_async(_queue, ^{
        // The transcript once from the start, each edit's input once, the
        // file as it is: all off the main thread (an input can be megabytes).
        const AgentTranscript::Fs fs = AgentTranscript::posixFs();
        AgentEdits::FileHistory h = AgentEdits::collect(fs, PU8(transcript), PU8(path));
        NSData *data = [NSData dataWithContentsOfFile:path];
        NSString *now = data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
        const bool exists = now != nil;
        AgentEdits::Result r = AgentEdits::analyze(h.changes, exists ? PU8(now) : "", exists);
        NSMutableArray<MCFileChange *> *changes = [NSMutableArray array];
        for (const AgentEdits::Change &c : r.changes) {
            MCFileChange *m = [MCFileChange new];
            m.tool = c.tool;
            m.oldText = PNS(c.oldText);
            m.putText = PNS(c.newText);
            m.time = c.time;
            m.replaceAll = c.replaceAll;
            m.refused = c.refused;
            m.answered = c.answered;
            m.created = c.created;
            m.part = c.part;
            m.parts = c.parts;
            m.standing = c.standing;
            [changes addObject:m];
        }
        NSString *before = r.rebuilt ? PNS(r.before) : nil;
        NSString *why = PNS(r.why);
        const BOOL existedBefore = r.existedBefore;
        const NSInteger standing = r.standing, gone = r.gone, unreadable = h.unreadable;
        dispatch_async(dispatch_get_main_queue(), ^{
            MCSessionFilePage *s = weakSelf;
            if (!s) return;
            s->_changes = changes;
            s->_before = before;
            s->_now = now;
            s->_existsNow = exists;
            s->_existedBefore = existedBefore;
            s->_why = why;
            s->_standing = standing;
            s->_gone = gone;
            s->_unreadable = unreadable;
            s->_loaded = YES;
            [s render];
            s->_updating = NO;
            if (s->_again) {
                s->_again = NO;
                [s update];
            }
            if (s.onUpdate) s.onUpdate();
        });
    });
}

- (BOOL)rebuilt { return _before != nil; }

// ------------------------------------------------------------- drawing
// What picks a file's syntax colors: its extension in lower case, or the
// whole name when it has none (Makefile, Dockerfile).
static std::string SyntaxExtension(NSString *path) {
    NSString *ext = path.pathExtension.lowercaseString;
    return PU8(ext.length ? ext : path.lastPathComponent);
}

static NSString *CountLines(NSString *s) {
    __block NSUInteger n = 0;
    [s enumerateLinesUsingBlock:^(NSString *line, BOOL *stop) { (void)line; (void)stop; n++; }];
    return [NSString stringWithFormat:@"%lu line%@", (unsigned long)n, n == 1 ? @"" : @"s"];
}

- (NSAttributedString *)summaryFor:(NSColor *)text {
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    NSFont *body = MCPanelFont(kPanel, 13);
    NSFont *small = MCPanelFont(kPanel, 11.5);
    auto add = [&](NSString *str, NSDictionary *attrs) {
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:str ?: @"" attributes:attrs]];
    };
    // A call with no result yet may be waiting at Claude Code's permission
    // prompt: not made yet, so not counted as a change (AgentEdits::analyze
    // leaves it out too).
    NSUInteger counted = 0, refused = 0, waiting = 0;
    for (MCFileChange *c in _changes) {
        if (c.refused) refused++;
        else if (!c.answered) waiting++;
        else counted++;
    }
    if (!_changes.count) {
        add(_unreadable ? @"The session's edits of this file could not be read from its transcript."
                        : @"This session did not change this file.",
            @{NSFontAttributeName: body, NSForegroundColorAttributeName: Muted()});
        add(@"\n", @{NSFontAttributeName: body});
    } else {
        NSString *what = [NSString stringWithFormat:@"%lu %@", (unsigned long)counted,
                          counted == 1 ? @"change" : @"changes"];
        NSString *standing = _gone == 0 && _standing == (NSInteger)counted
            ? (counted == 1 ? @"still in the file" : @"all still in the file")
            : [NSString stringWithFormat:@"%ld still in the file, %ld changed since", (long)_standing,
               (long)_gone];
        add([NSString stringWithFormat:@"%@, %@", what, standing],
            @{NSFontAttributeName: MCPanelFont(kPanel, 13, NSFontWeightSemibold),
              NSForegroundColorAttributeName: _gone ? PHex(0xE8A33D) : text});
        if (refused)
            add([NSString stringWithFormat:@"; %lu refused and not made", (unsigned long)refused],
                @{NSFontAttributeName: body, NSForegroundColorAttributeName: Muted()});
        if (waiting)
            add([NSString stringWithFormat:@"; %lu with no result yet and not counted", (unsigned long)waiting],
                @{NSFontAttributeName: body, NSForegroundColorAttributeName: Muted()});
        add(@"\n", @{NSFontAttributeName: body});
    }
    if (_before) {
        NSString *line = !_existedBefore
            ? [NSString stringWithFormat:@"The session made this file; it has %@ now.",
               CountLines(_now ?: @"")]
            : [NSString stringWithFormat:@"Before the session it had %@; now %@.", CountLines(_before),
               CountLines(_now ?: @"")];
        add(line, @{NSFontAttributeName: body, NSForegroundColorAttributeName: text});
        add(@"   ", @{NSFontAttributeName: small});
        add(@"Compare Before and Now", @{NSFontAttributeName: small,
            NSLinkAttributeName: [NSURL URLWithString:@"mutible-session-file://compare"]});
    } else if (_why.length && _changes.count) {
        add(_why, @{NSFontAttributeName: body, NSForegroundColorAttributeName: Muted()});
    }
    if (_existsNow) {
        add(@"   ", @{NSFontAttributeName: small});
        add(@"Open the File", @{NSFontAttributeName: small,
            NSLinkAttributeName: [NSURL URLWithString:@"mutible-session-file://open"]});
    }
    if (_unreadable && _changes.count)
        add([NSString stringWithFormat:@"\n%ld more could not be read from the transcript.",
             (long)_unreadable], @{NSFontAttributeName: small, NSForegroundColorAttributeName: Muted()});
    add(@"\n", @{NSFontAttributeName: body});
    return s;
}

- (NSString *)summaryText {
    return [self summaryFor:NSColor.textColor].string ?: @"";
}

- (NSAttributedString *)blockFor:(MCFileChange *)c index:(NSUInteger)i color:(NSColor *)text {
    NSMutableAttributedString *s = [NSMutableAttributedString new];
    NSFont *body = MCPanelFont(kPanel, 13);
    NSFont *bold = MCPanelFont(kPanel, 13, NSFontWeightSemibold);
    NSFont *small = MCPanelFont(kPanel, 11.5);
    NSFont *mono = MCMonoFont(12.5, NSFontWeightRegular);   // a diff keeps its size, as the review page's
    NSMutableParagraphStyle *first = [NSMutableParagraphStyle new];
    first.paragraphSpacingBefore = 16;
    first.headIndent = EntryIndent();
    first.tabStops = @[[[NSTextTab alloc] initWithTextAlignment:NSTextAlignmentLeft location:EntryIndent() options:@{}]];
    NSMutableParagraphStyle *indented = [first mutableCopy];
    indented.paragraphSpacingBefore = 0;
    indented.firstLineHeadIndent = EntryIndent();
    auto add = [&](NSString *str, NSDictionary *attrs) {
        [s appendAttributedString:[[NSAttributedString alloc] initWithString:str ?: @"" attributes:attrs]];
    };
    NSString *what;
    switch (c.tool) {
    case AgentEdits::Tool::Write: what = c.created ? @"Made the file" : @"Rewrote the whole file"; break;
    case AgentEdits::Tool::NotebookEdit: what = @"Changed a notebook cell"; break;
    case AgentEdits::Tool::MultiEdit:
        what = [NSString stringWithFormat:@"Edit, part %ld of %ld", (long)c.part + 1, (long)c.parts];
        break;
    case AgentEdits::Tool::Edit: what = c.replaceAll ? @"Edit, every place" : @"Edit"; break;
    }
    add([NSString stringWithFormat:@"%lu\t", (unsigned long)i + 1],
        @{NSFontAttributeName: small, NSForegroundColorAttributeName: Muted(),
          NSParagraphStyleAttributeName: first});
    add(what, @{NSFontAttributeName: bold, NSForegroundColorAttributeName: text,
                NSParagraphStyleAttributeName: first});
    NSString *when = ClockTime(c.time);
    if (when.length)
        add([@"   " stringByAppendingString:when],
            @{NSFontAttributeName: small, NSForegroundColorAttributeName: Muted(),
              NSParagraphStyleAttributeName: first});
    add(@"\n", @{NSFontAttributeName: body, NSParagraphStyleAttributeName: first});
    NSString *note = nil;
    NSColor *noteColor = Muted();
    if (c.refused) {
        note = [NSString stringWithFormat:@"Refused: %@ reported an error and did not make this change.",
                AgentOf(_transcript)];
        noteColor = Red();
    } else if (c.standing == AgentEdits::Standing::Gone) {
        note = c.tool == AgentEdits::Tool::Write
            ? @"No longer what the file holds: something changed it since."
            : @"No longer in the file: something changed this text since.";
        noteColor = PHex(0xE8A33D);
    } else if (!c.answered) {
        note = [NSString stringWithFormat:@"No result yet in the transcript: %@ may be waiting for "
                                          @"permission, so this is not counted as made.",
                AgentOf(_transcript)];
    }
    if (note)
        add([note stringByAppendingString:@"\n"],
            @{NSFontAttributeName: small, NSForegroundColorAttributeName: noteColor,
              NSParagraphStyleAttributeName: indented});
    // The change as a small diff: old lines red, new green, changed words
    // marked (InlineAgent::pendingDiff, as the inline agent's bar shows one),
    // in the file's syntax colors as the review and compare pages are. Each
    // side is colored as written (an edit's text is a piece of the file, so
    // a piece starting inside a string or comment colors as code).
    NSColor *red = Red(), *green = Green();
    const std::u16string a = U16Of(c.oldText ?: @""), b = U16Of(c.putText ?: @"");
    const std::string ext = SyntaxExtension(_path);
    const auto oldSyntax = ChangeReview::syntaxByLine(a, ext), newSyntax = ChangeReview::syntaxByLine(b, ext);
    AppSettings *cfg = [AppSettings shared];
    for (const InlineAgent::DiffLine &d : InlineAgent::pendingDiff(a, b, 2, 200)) {
        NSString *lineBody = [NSString stringWithCharacters:(const unichar *)d.text.data()
                                                     length:d.text.size()];
        NSString *line = nil;
        NSColor *fg = text, *bg = nil, *strong = nil;
        switch (d.kind) {
        case InlineAgent::DiffLine::Gap:
            line = d.more ? [NSString stringWithFormat:@"  ⋯ %zu more line%@", d.more,
                                                       d.more == 1 ? @"" : @"s"]
                          : @"  ⋯";
            fg = Muted();
            break;
        case InlineAgent::DiffLine::Context:
            line = [@"  " stringByAppendingString:lineBody];
            break;
        case InlineAgent::DiffLine::Removed:
            line = [@"- " stringByAppendingString:lineBody];
            bg = [red colorWithAlphaComponent:0.18];
            strong = [red colorWithAlphaComponent:0.45];
            break;
        case InlineAgent::DiffLine::Added:
            line = [@"+ " stringByAppendingString:lineBody];
            bg = [green colorWithAlphaComponent:0.18];
            strong = [green colorWithAlphaComponent:0.45];
            break;
        }
        NSMutableDictionary *attrs = [@{NSFontAttributeName: mono, NSForegroundColorAttributeName: fg,
                                        NSParagraphStyleAttributeName: indented} mutableCopy];
        if (bg) attrs[NSBackgroundColorAttributeName] = bg;
        NSMutableAttributedString *l = [[NSMutableAttributedString alloc]
            initWithString:[line stringByAppendingString:@"\n"] attributes:attrs];
        const NSUInteger at = line.length - lineBody.length;
        const bool oldSide = d.kind == InlineAgent::DiffLine::Removed;
        const int ln = (oldSide ? d.oldLine : d.newLine) - 1;
        const auto &sides = oldSide ? oldSyntax : newSyntax;
        if (d.kind != InlineAgent::DiffLine::Gap && ln >= 0 && (size_t)ln < sides.size())
            for (const SideBySide::Span &sp : sides[(size_t)ln])
                if (sp.start + sp.length <= lineBody.length)
                    [l addAttribute:NSForegroundColorAttributeName
                              value:[cfg syntax:(TokenStyle)sp.style]
                              range:NSMakeRange(at + sp.start, sp.length)];
        for (const auto &w : d.words)
            if (d.kind != InlineAgent::DiffLine::Gap && w.first + w.second <= lineBody.length)
                [l addAttribute:NSBackgroundColorAttributeName value:strong
                          range:NSMakeRange(at + w.first, w.second)];
        [s appendAttributedString:l];
    }
    return s;
}

- (NSString *)changeText:(NSUInteger)index {
    if (index >= _changes.count) return @"";
    return [self blockFor:_changes[index] index:index color:NSColor.textColor].string;
}

- (void)render {
    NSColor *text = [[AppSettings shared] text:Surface::Editor];
    _titleLabel.stringValue = [self pageTitle];
    _infoLabel.stringValue = [_path stringByAbbreviatingWithTildeInPath] ?: @"";
    const NSPoint origin = _scroll.contentView.bounds.origin;
    NSMutableAttributedString *all = [NSMutableAttributedString new];
    if (!_loaded) {
        [all appendAttributedString:[[NSAttributedString alloc] initWithString:@"Reading the transcript…"
            attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13),
                         NSForegroundColorAttributeName: Muted()}]];
    } else {
        [all appendAttributedString:[self summaryFor:text]];
        for (NSUInteger i = 0; i < _changes.count; i++)
            [all appendAttributedString:[self blockFor:_changes[i] index:i color:text]];
    }
    [_text.textStorage setAttributedString:all];
    [_scroll.contentView scrollToPoint:origin];
    [_scroll reflectScrolledClipView:_scroll.contentView];
}

// ------------------------------------------------------------- actions
- (MCComparison *)beforeAndNow {
    if (!_before) return nil;
    MCComparison *c = [MCComparison new];
    c.title = [NSString stringWithFormat:@"%@: before %@ and now", _path.lastPathComponent, _name];
    c.leftLabel = _existedBefore ? [NSString stringWithFormat:@"Before the session: %@",
                                    _path.lastPathComponent]
                                 : @"Before the session: no file";
    c.rightLabel = [@"Now: " stringByAppendingString:_path.lastPathComponent];
    c.leftText = _before;
    c.rightText = _now ?: @"";
    c.path = _path;
    return c;
}

- (void)compareBeforeAndNow {
    MCComparison *c = [self beforeAndNow];
    if (!c) { NSBeep(); return; }
    [c prepare];
    if (self.onShowComparison) self.onShowComparison(c);
}

- (NSMenu *)textView:(NSTextView *)tv menu:(NSMenu *)menu forEvent:(NSEvent *)event
             atIndex:(NSUInteger)charIndex {
    (void)event; (void)charIndex;
    MCAddAdjustSettingsItem(menu, @"agents", tv);
    return menu;
}

- (BOOL)textView:(NSTextView *)tv clickedOnLink:(id)link atIndex:(NSUInteger)charIndex {
    (void)tv; (void)charIndex;
    NSURL *url = [link isKindOfClass:NSURL.class] ? link : [NSURL URLWithString:[link description]];
    if (![url.scheme isEqualToString:@"mutible-session-file"]) return NO;
    if ([url.host isEqualToString:@"compare"]) [self compareBeforeAndNow];
    else if ([url.host isEqualToString:@"open"] && self.onOpenFile) self.onOpenFile(_path);
    return YES;
}

@end
