// AgentsPanel.mm — see AgentsPanel.h.
#import "AgentsPanel.h"
#import "AgentModel.h"
#import "AppSettings.h"
#import "Appearance.h"
#import "PanelFont.h"
#import "TreeDetails.h"
#import "TerminalAttention.h"
#import "Terminal.h"
#import "TabStrip.h"
#import "AntigravityHooksOffer.h"
#import "ClaudeHooksOffer.h"
#import "UsageView.h"

#include "AgentView.h"
#include "Settings.h"

static NSColor *AHex(unsigned rgb) {
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 0xFF) / 255.0
                               green:((rgb >> 8) & 0xFF) / 255.0
                                blue:(rgb & 0xFF) / 255.0
                               alpha:1];
}
static NSString *ANS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}
static std::string AU8(NSString *s) { return s.UTF8String ? std::string(s.UTF8String) : ""; }

// Sizes as designed round 13-point names, as the tree's are, at
// agents.font-size now: a session's two lines and its row, and a row of one
// line (a file, a heading over files).
static const FontElement kPanel = FontElement::Agents;
static CGFloat TitleHeight(void) { return MCPanelHeight(kPanel, 17, 13); }
static CGFloat DetailHeight(void) { return MCPanelHeight(kPanel, 16, 11.5); }
static CGFloat SessionRowHeight(void) { return TitleHeight() + DetailHeight() + 7; }
static CGFloat FileRowHeight(void) { return MCPanelHeight(kPanel, 22, 13); }

static NSString *KeyOf(id item) {
    if ([item isKindOfClass:MCAgentFolderGroup.class])
        return [@"folder:" stringByAppendingString:((MCAgentFolderGroup *)item).folder ?: @""];
    if ([item isKindOfClass:MCAgentTask.class]) return [@"task:" stringByAppendingString:((MCAgentTask *)item).path];
    if ([item isKindOfClass:MCAgentRunning.class])
        return [NSString stringWithFormat:@"running:%ld", (long)((MCAgentRunning *)item).terminalID];
    if ([item isKindOfClass:MCAgentWork.class]) return ((MCAgentWork *)item).transcript;
    if ([item isKindOfClass:MCAgentFileGroup.class]) {
        MCAgentFileGroup *g = item;
        return [NSString stringWithFormat:@"%@#%ld", g.transcript, (long)g.place];
    }
    if ([item isKindOfClass:MCAgentFile.class]) {
        MCAgentFile *f = item;
        return [NSString stringWithFormat:@"%@#%ld#%@", f.transcript, (long)f.place, f.path];
    }
    return @"";
}

// A session's state: its conversation pane's, or its terminal's mark when
// the hooks gave one (the tab's dot), else what its transcript says (AgentView::rowState).
static AgentView::RowState StateOf(MCAgentWork *s, NSDate *now) {
    int mark = 0;
    if (s.depth == 0) {
        MCTerminalAttention *att = [MCTerminalAttention shared];
        // A conversation pane says its own state, before any hook's.
        const NSInteger pane = [att paneForSession:s.sessionId];
        TerminalView *term =
            pane ? nil : ([att terminalForSession:s.sessionId transcript:s.transcript] ?: s.terminal);
        const MCAttentionMark m = pane   ? [att markForPane:pane]
                                  : term ? [att markForTerminal:term]
                                         : MCAttentionNone;
        mark = m == MCAttentionWaiting ? 1 : m == MCAttentionDone ? 2 : 0;
    }
    // Its agent holds one of the window's terminals now (found from its
    // process): running, whatever its transcript's age, unless the mark says more.
    const bool live = [s runningAt:now] || (s.depth == 0 && s.terminal != nil);
    return AgentView::rowState(live, mark, (int)s.depth);
}

// The row's second line, from the core's words and the tree's ages.
static NSString *DetailOf(MCAgentWork *s, NSDate *now) {
    NSTimeInterval t = MAX(s.lastActivity, s.written);
    NSString *age = t > 0 ? MCCompactAge([NSDate dateWithTimeIntervalSince1970:t], now) : @"";
    // A session read only to its first prompt (the dashboard's old ones):
    // no counts, since they were not read.
    return ANS(AgentView::detailLine(StateOf(s, now), AU8(age), AU8(s.whereText),
                                     s.summaryOnly ? -1 : (int)s.filesTouched,
                                     s.summaryOnly ? -1 : (int)s.bashCommands));
}

// An agent in one of the window's terminals with no session row: its
// terminal's mark (the tab's dot), else running.
static AgentView::RowState RunningStateOf(MCAgentRunning *r) {
    const MCAttentionMark m = r.terminal ? [[MCTerminalAttention shared] markForTerminal:r.terminal]
                                         : MCAttentionNone;
    return AgentView::rowState(true, m == MCAttentionWaiting ? 1 : m == MCAttentionDone ? 2 : 0, 0);
}
static NSString *RunningDetailOf(MCAgentRunning *r) {
    return ANS(AgentView::runningDetail(RunningStateOf(r), AU8(r.agent)));
}

// A task's second line: its branch and how long ago it started.
static NSString *TaskDetailOf(MCAgentTask *t, NSDate *now) {
    NSString *age = MCCompactAge([NSDate dateWithTimeIntervalSince1970:t.started], now);
    return [NSString stringWithFormat:@"starting · %@%@", t.name,
            age.length ? [@" · " stringByAppendingString:age] : @""];
}

// ---------------------------------------------------------------- one row
@interface MCAgentRowView : NSView
@property(nonatomic, strong) id item;
@property(nonatomic, strong) NSColor *textColor;
@property(nonatomic, strong) NSDate *now;
@end

@implementation MCAgentRowView
- (BOOL)isFlipped { return YES; }

- (void)drawRect:(NSRect)dirty {
    (void)dirty;
    const NSRect b = self.bounds;
    NSColor *text = self.textColor ?: NSColor.textColor;
    NSColor *muted = AHex(0x9D9D9D);
    NSMutableParagraphStyle *ps = [NSMutableParagraphStyle new];
    ps.lineBreakMode = NSLineBreakByTruncatingTail;
    const NSStringDrawingOptions opts =
        NSStringDrawingUsesLineFragmentOrigin | NSStringDrawingTruncatesLastVisibleLine;
    const CGFloat titleH = TitleHeight(), dotY = floor(titleH / 2 + 0.5);
    const NSRect titleRect = NSMakeRect(14, 3, MAX(0, b.size.width - 16), titleH);
    const NSRect detailRect = NSMakeRect(14, 3 + titleH, MAX(0, b.size.width - 16), DetailHeight());
    if ([self.item isKindOfClass:MCAgentTask.class]) {
        MCAgentTask *t = self.item;
        // A ring, not a dot: started, its session not seen yet.
        NSBezierPath *ring =
            [NSBezierPath bezierPathWithOvalInRect:NSMakeRect(2.5, dotY + 0.5, 6, 6)];
        ring.lineWidth = 1.2;
        [AHex(0x4EA1F7) setStroke];
        [ring stroke];
        NSString *title = [t.prompt componentsSeparatedByCharactersInSet:
                               NSCharacterSet.newlineCharacterSet].firstObject;
        if (!title.length) title = t.name ?: @"";
        [title drawWithRect:titleRect
                    options:opts
                 attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13, NSFontWeightMedium),
                              NSForegroundColorAttributeName: text,
                              NSParagraphStyleAttributeName: ps}];
        [TaskDetailOf(t, self.now ?: [NSDate date])
            drawWithRect:detailRect
                 options:opts
              attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 11.5),
                           NSForegroundColorAttributeName: muted,
                           NSParagraphStyleAttributeName: ps}];
        return;
    }
    if ([self.item isKindOfClass:MCAgentRunning.class]) {
        MCAgentRunning *r = self.item;
        const AgentView::RowState state = RunningStateOf(r);
        NSColor *dot = state == AgentView::RowState::Waiting   ? MCTabStrip.waitingColor
                       : state == AgentView::RowState::Running ? AHex(0x73C991)
                                                               : AHex(0x858585);
        [dot setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(2, dotY, 7, 7)] fill];
        [r.name drawWithRect:titleRect
                     options:opts
                  attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13, NSFontWeightMedium),
                               NSForegroundColorAttributeName: text,
                               NSParagraphStyleAttributeName: ps}];
        [RunningDetailOf(r) drawWithRect:detailRect
                                 options:opts
                              attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 11.5),
                                           NSForegroundColorAttributeName: muted,
                                           NSParagraphStyleAttributeName: ps}];
        return;
    }
    if ([self.item isKindOfClass:MCAgentWork.class]) {
        MCAgentWork *s = self.item;
        // Green while it works, the tab's orange while it waits for you,
        // grey once it is done or finished.
        const AgentView::RowState state = StateOf(s, self.now ?: [NSDate date]);
        NSColor *dot = state == AgentView::RowState::Waiting   ? MCTabStrip.waitingColor
                       : state == AgentView::RowState::Running ? AHex(0x73C991)
                                                               : AHex(0x858585);
        [dot setFill];
        [[NSBezierPath bezierPathWithOvalInRect:NSMakeRect(2, dotY, 7, 7)] fill];
        [s.name drawWithRect:titleRect
                     options:opts
                  attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 13, NSFontWeightMedium),
                               NSForegroundColorAttributeName: text,
                               NSParagraphStyleAttributeName: ps}];
        [DetailOf(s, self.now ?: [NSDate date])
            drawWithRect:detailRect
                 options:opts
              attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 11.5),
                           NSForegroundColorAttributeName: muted,
                           NSParagraphStyleAttributeName: ps}];
        return;
    }
    if ([self.item isKindOfClass:MCAgentFolderGroup.class]) {
        // The dashboard's folder: its path, then how many sessions.
        MCAgentFolderGroup *g = self.item;
        NSMutableParagraphStyle *middle = [NSMutableParagraphStyle new];
        middle.lineBreakMode = NSLineBreakByTruncatingMiddle;
        NSString *title = [NSString stringWithFormat:@"%@  %lu", g.title,
                           (unsigned long)g.sessions.count];
        const CGFloat h = MCPanelHeight(kPanel, 16, 12);
        [title drawWithRect:NSMakeRect(2, floor((b.size.height - h) / 2), MAX(0, b.size.width - 4), h)
                    options:opts
                 attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 12, NSFontWeightSemibold),
                              NSForegroundColorAttributeName: text,
                              NSParagraphStyleAttributeName: middle}];
        return;
    }
    if ([self.item isKindOfClass:MCAgentFileGroup.class]) {
        MCAgentFileGroup *g = self.item;
        NSString *title = [NSString stringWithFormat:@"%@  %lu", g.title.uppercaseString,
                           (unsigned long)g.files.count];
        const CGFloat h = MCPanelHeight(kPanel, 14, 10);
        [title drawWithRect:NSMakeRect(2, floor((b.size.height - h) / 2), MAX(0, b.size.width - 4), h)
                    options:opts
                 attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 10, NSFontWeightSemibold),
                              NSForegroundColorAttributeName: muted,
                              NSKernAttributeName: @0.5,
                              NSParagraphStyleAttributeName: ps}];
        return;
    }
    if ([self.item isKindOfClass:MCAgentFile.class]) {
        MCAgentFile *f = self.item;
        NSMutableDictionary *name = [@{NSFontAttributeName: MCPanelFont(kPanel, 13),
                                       NSForegroundColorAttributeName: f.exists ? text : muted,
                                       NSParagraphStyleAttributeName: ps} mutableCopy];
        if (!f.exists) {
            name[NSStrikethroughStyleAttributeName] = @(NSUnderlineStyleSingle);
            name[NSStrikethroughColorAttributeName] = muted;
        }
        // The file's name stays in sight: a name wider than the row gives
        // way in its middle (keeping its extension), and the folder after
        // it takes what is left, giving way in its middle too.
        NSMutableParagraphStyle *middle = [NSMutableParagraphStyle new];
        middle.lineBreakMode = NSLineBreakByTruncatingMiddle;
        name[NSParagraphStyleAttributeName] = middle;
        NSString *fileName = f.path.lastPathComponent ?: @"";
        const CGFloat avail = MAX(0, b.size.width - 4);
        const CGFloat nameW = MIN(avail, ceil([fileName sizeWithAttributes:name].width) + 1);
        [fileName drawWithRect:NSMakeRect(2, 3, nameW, MCPanelHeight(kPanel, 16, 13)) options:opts attributes:name];
        NSString *dir = f.folderText;
        const CGFloat gap = 8, dirX = 2 + nameW + gap;
        if (dir.length && dirX + 20 < b.size.width - 2)
            [dir drawWithRect:NSMakeRect(dirX, 3 + MCPanelDrop(kPanel, 13, 11.5),
                                         b.size.width - 2 - dirX, MCPanelHeight(kPanel, 15, 11.5))
                      options:opts
                   attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 11.5),
                                NSForegroundColorAttributeName: muted,
                                NSParagraphStyleAttributeName: middle}];
    }
}
@end

// ------------------------------------------------------------------ outline
@interface MCAgentsOutline : NSOutlineView
@property(nonatomic, copy) void (^onActivate)(NSInteger row);
@property(nonatomic, copy) void (^onToggle)(NSInteger row);
@property(nonatomic, copy) void (^onClick)(NSInteger row);
@property(nonatomic, copy) void (^onTab)(void);
@property(nonatomic, copy) NSMenu *(^menuFor)(NSInteger row);
@end

@implementation MCAgentsOutline
- (void)keyDown:(NSEvent *)event {
    NSEventModifierFlags m = event.modifierFlags &
        (NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption);
    NSString *ch = event.charactersIgnoringModifiers;
    unichar c = ch.length ? [ch characterAtIndex:0] : 0;
    if (!m) {
        if ((c == '\r' || c == 3) && self.onActivate) { self.onActivate(self.selectedRow); return; }
        if (c == ' ' && self.onToggle) { self.onToggle(self.selectedRow); return; }
        if ((c == '\t' || c == 25) && self.onTab) { self.onTab(); return; }
    }
    [super keyDown:event];
}
- (void)mouseDown:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    NSInteger row = [self rowAtPoint:p];
    BOOL onTriangle = row >= 0 && NSPointInRect(p, [self frameOfOutlineCellAtRow:row]);
    [super mouseDown:event];
    if (row >= 0 && !onTriangle && event.clickCount == 1 && self.onClick) self.onClick(row);
}
- (NSMenu *)menuForEvent:(NSEvent *)event {
    NSPoint p = [self convertPoint:event.locationInWindow fromView:nil];
    NSInteger row = [self rowAtPoint:p];
    if (row < 0) row = self.selectedRow;
    return self.menuFor ? self.menuFor(row) : nil;
}
@end

// -------------------------------------------------------------------- panel
@interface MCAgentsPanel () <NSOutlineViewDataSource, NSOutlineViewDelegate>
@end

@implementation MCAgentsPanel {
    NSTextField *_heading, *_summary, *_notice;
    NSButton *_hooks;
    MCUsageView *_usage;
    NSScrollView *_scroll;
    MCAgentsOutline *_outline;
    NSArray<MCAgentWork *> *_sessions;
    NSArray<MCAgentTask *> *_tasks;   // started here, no session yet
    NSArray<MCAgentRunning *> *_running;   // in the window's terminals, no session row
    NSArray<MCAgentFolderGroup *> *_folders;   // the dashboard's (model.everyFolder)
    NSMutableSet<NSString *> *_expanded;
    NSMutableSet<NSString *> *_collapsedFolders;   // the dashboard's folders start open
    NSColor *_text;
    NSDate *_now;
    NSTimer *_timer;
    id _observer;
}

- (instancetype)initWithModel:(MCAgentModel *)model {
    if ((self = [super initWithFrame:NSMakeRect(0, 0, 260, 400)])) {
        _model = model;
        _sessions = @[];
        _tasks = @[];
        _running = @[];
        _folders = @[];
        _expanded = [NSMutableSet set];
        _collapsedFolders = [NSMutableSet set];
        _now = [NSDate date];
        self.wantsLayer = YES;
        [self build];
        [self applySettings];
        __weak MCAgentsPanel *weakSelf = self;
        _observer = [NSNotificationCenter.defaultCenter
            addObserverForName:MCAgentModelDidChangeNotification object:model queue:nil
                    usingBlock:^(NSNotification *n) { (void)n; [weakSelf reload]; }];
        // A tab's dot changing changes its session's row at once, so the
        // two never disagree (a session waiting on a question writes its
        // transcript too, which alone would read "running").
        [NSNotificationCenter.defaultCenter addObserver:self
                                               selector:@selector(attentionChanged:)
                                                   name:MCTerminalAttentionDidChangeNotification
                                                 object:nil];
        [self reload];
    }
    return self;
}

- (void)attentionChanged:(NSNotification *)note {
    (void)note;
    [self reload];
}

- (void)dealloc {
    [NSNotificationCenter.defaultCenter removeObserver:self];
    if (_observer) [NSNotificationCenter.defaultCenter removeObserver:_observer];
    [_timer invalidate];
}

- (BOOL)isFlipped { return YES; }

- (void)build {
    __weak MCAgentsPanel *weakSelf = self;
    _heading = [NSTextField labelWithString:@""];
    [self addSubview:_heading];
    _summary = [NSTextField labelWithString:@""];
    _summary.textColor = AHex(0x9D9D9D);
    _summary.alignment = NSTextAlignmentRight;
    _summary.lineBreakMode = NSLineBreakByTruncatingTail;
    [self addSubview:_summary];
    _hooks = [NSButton buttonWithTitle:@"" target:self action:@selector(offerHooks:)];
    _hooks.bordered = NO;
    _hooks.alignment = NSTextAlignmentLeft;
    _hooks.toolTip = @"Adds a hook to Claude Code's settings, after showing you what it adds, so "
                      "a terminal's tab gets an orange dot while its session waits for you.";
    [self addSubview:_hooks];
    _usage = [[MCUsageView alloc] initWithFrame:NSMakeRect(0, 0, 240, 80)];
    _usage.onHeightChange = ^{ [weakSelf layoutPanel]; };
    [self addSubview:_usage];
    _notice = [NSTextField wrappingLabelWithString:@""];
    _notice.textColor = AHex(0x9D9D9D);
    _notice.selectable = YES;
    [self addSubview:_notice];

    _scroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    _scroll.hasVerticalScroller = YES;
    _scroll.autohidesScrollers = YES;
    _scroll.drawsBackground = NO;
    _scroll.automaticallyAdjustsContentInsets = NO;
    _outline = [[MCAgentsOutline alloc] initWithFrame:NSZeroRect];
    NSTableColumn *col = [[NSTableColumn alloc] initWithIdentifier:@"agents"];
    col.resizingMask = NSTableColumnAutoresizingMask;
    [_outline addTableColumn:col];
    _outline.outlineTableColumn = col;
    _outline.headerView = nil;
    _outline.backgroundColor = NSColor.clearColor;
    _outline.intercellSpacing = NSMakeSize(0, 0);
    _outline.indentationPerLevel = 12;
    _outline.style = NSTableViewStylePlain;
    _outline.columnAutoresizingStyle = NSTableViewLastColumnOnlyAutoresizingStyle;
    // Expanding a session added file rows that widened the column past the
    // pane, so every title's "…" was drawn off screen; the column is kept
    // at the list's width (layoutPanel), as the Processes panel's is.
    _outline.autoresizesOutlineColumn = NO;
    _outline.dataSource = self;
    _outline.delegate = self;
    _outline.onActivate = ^(NSInteger row) { [weakSelf activateRow:row]; };
    _outline.onToggle = ^(NSInteger row) { [weakSelf toggleRow:row]; };
    _outline.onClick = ^(NSInteger row) { [weakSelf clickRow:row]; };
    _outline.onTab = ^{
        MCAgentsPanel *s = weakSelf;
        if (s.onTab) s.onTab();
    };
    _outline.menuFor = ^NSMenu *(NSInteger row) { return [weakSelf menuForRow:row]; };
    _scroll.documentView = _outline;
    [self addSubview:_scroll];
    // A scroll bar that comes or goes (rows added, legacy scrollers) changes
    // the width the list shows.
    _scroll.contentView.postsFrameChangedNotifications = YES;
    [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(clipResized:)
                                               name:NSViewFrameDidChangeNotification
                                             object:_scroll.contentView];
}

- (void)clipResized:(NSNotification *)n {
    (void)n;
    [self fitColumn];
}

- (NSMenu *)menuForEvent:(NSEvent *)event {
    (void)event;
    NSMenu *menu = MCAdjustSettingsMenu(@"agents", self);
    if (self.model.everyFolder) return menu;   // the dashboard has no folder to start a task in
    // Where the tasks are listed: New Agent Task (the window's command, a
    // nil target; round 13's walkers found it only in the Edit menu).
    [menu insertItem:[[NSMenuItem alloc] initWithTitle:@"New Agent Task…"
                                                action:NSSelectorFromString(@"newAgentTask:")
                                         keyEquivalent:@""]
             atIndex:0];
    [menu insertItem:[NSMenuItem separatorItem] atIndex:1];
    return menu;
}

- (void)applySettings {
    AppSettings *cfg = [AppSettings shared];
    self.layer.backgroundColor = [cfg background:Surface::Sidebar].CGColor;
    _text = [cfg text:Surface::Sidebar];
    // agents.font-size; the rows read it as they are drawn.
    _heading.attributedStringValue = [[NSAttributedString alloc]
        initWithString:@"AGENTS"
            attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 10, NSFontWeightSemibold),
                         NSForegroundColorAttributeName: AHex(0x9D9D9D),
                         NSKernAttributeName: @0.6}];
    _summary.font = MCPanelFont(kPanel, 11);
    _notice.font = MCPanelFont(kPanel, 12);
    [self setHooksTitle];
    [_usage applySettingsWithTextColor:_text];
    [self layoutPanel];
    [_outline reloadData];
    [self restoreExpansion];
}

- (void)resizeSubviewsWithOldSize:(NSSize)old {
    (void)old;
    [self layoutPanel];
}

- (void)layoutPanel {
    const CGFloat W = self.bounds.size.width, H = self.bounds.size.height, pad = 10;
    const CGFloat headW = MCPanelWidth(kPanel, 60), headH = MCPanelHeight(kPanel, 16, 11);
    const CGFloat hooksH = MCPanelHeight(kPanel, 18, 12);
    _heading.frame = NSMakeRect(pad, 10, headW + 4, headH);
    _summary.frame = NSMakeRect(pad + headW, 10, MAX(0, W - 2 * pad - headW), headH);
    _hooks.frame = NSMakeRect(pad - 2, 14 + headH, MAX(0, W - 2 * pad + 2), hooksH);
    const CGFloat usageTop = 16 + headH + (_hooks.hidden ? 0 : hooksH + 2);
    const CGFloat usageW = MAX(40, W - 2 * pad);
    // At most half of what is left, scrolling past that, so large text
    // never takes the sessions' room.
    const CGFloat usageH = _usage.hidden ? 0 : MIN([_usage heightForWidth:usageW], MAX(60, floor((H - usageTop) / 2)));
    _usage.frame = NSMakeRect(pad, usageTop + 4, usageW, usageH);
    const CGFloat top = usageTop + 4 + usageH + 6;
    _notice.preferredMaxLayoutWidth = MAX(40, W - 2 * pad);
    const CGFloat noticeH =
        ceil([_notice.cell cellSizeForBounds:NSMakeRect(0, 0, usageW, 10000)].height) + 2;
    _notice.frame = NSMakeRect(pad, top + 2, usageW, MAX(80, noticeH));
    _scroll.frame = NSMakeRect(0, top, W, MAX(0, H - top));
    [self fitColumn];
}

// One column exactly as wide as what the list shows, so a row's text ends
// in "…" at the pane's edge, expanded or not.
- (void)fitColumn {
    NSTableColumn *col = _outline.tableColumns.firstObject;
    const CGFloat colW = MAX(60, _scroll.contentSize.width);
    if (fabs(col.width - colW) > 0.5) col.width = colW;
}

- (void)setHooksTitle {
    NSMutableParagraphStyle *ps = [NSMutableParagraphStyle new];
    ps.lineBreakMode = NSLineBreakByTruncatingTail;
    _hooks.attributedTitle = [[NSAttributedString alloc]
        initWithString:@"Show which session is waiting on you…"
            attributes:@{NSFontAttributeName: MCPanelFont(kPanel, 12),
                         NSForegroundColorAttributeName: AHex(0x4EA1F7),
                         NSParagraphStyleAttributeName: ps}];
}

- (NSButton *)hooksButton { return _hooks; }
- (MCUsageView *)usageView { return _usage; }

// The line shows only while the hooks are missing; the file is small and
// read on each reload (the model's changes and the 30 s timer). It offers
// the agent's own (agent.harness, AgentHarness.h): Claude Code's settings,
// or Antigravity's hooks file (AntigravityHooksOffer.h). The plan usage
// shows for both (UsageView.h: Claude Code's forecast, or Antigravity's figures).
- (void)updateHooksLine {
    const AgentHarness::Kind kind = [AppSettings shared].settings.agentKind();
    const AgentHarness::Info &agent = AgentHarness::info(kind);
    const BOOL antigravity = kind == AgentHarness::Kind::Antigravity;
    const BOOL hide = !agent.hooks ||
                      (antigravity ? MCAntigravityHooksInstalled() : MCClaudeHooksInstalled());
    const BOOL hideUsage = !agent.planUsage;
    _hooks.toolTip = antigravity
        ? @"Adds a hook to Antigravity's hooks file, after showing you what it adds, so a "
           "terminal's tab gets a green dot when its Antigravity session has finished and an "
           "orange one while it asks you a question or for more permission. Antigravity has no "
           "event for the prompt it shows before running a tool, so that wait shows no dot."
        : @"Adds a hook to Claude Code's settings, after showing you what it adds, so "
           "a terminal's tab gets an orange dot while its session waits for you.";
    if (_hooks.hidden == hide && _usage.hidden == hideUsage) return;
    _hooks.hidden = hide;
    _usage.hidden = hideUsage;
    [self layoutPanel];
}

- (void)offerHooks:(id)sender {
    (void)sender;
    __weak MCAgentsPanel *weakSelf = self;
    void (^after)(BOOL) = ^(BOOL installed) {
        (void)installed;
        [weakSelf updateHooksLine];
    };
    if ([AppSettings shared].settings.agentKind() == AgentHarness::Kind::Antigravity)
        MCInstallAntigravityHooks(self.window, after);
    else
        MCInstallClaudeHooks(self.window, after);
}

- (void)viewDidMoveToWindow {
    [super viewDidMoveToWindow];
    [_timer invalidate];
    _timer = nil;
    if (!self.window) return;
    [self layoutPanel];
    [self.model refresh];
    __weak MCAgentsPanel *weakSelf = self;
    _timer = [NSTimer scheduledTimerWithTimeInterval:30 repeats:YES block:^(NSTimer *t) {
        (void)t;
        [weakSelf reload];
    }];
}

- (void)focusList {
    if (_outline.selectedRow < 0 && _outline.numberOfRows > 0)
        [_outline selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
    [self.window makeFirstResponder:_outline];
}

- (NSOutlineView *)outline { return _outline; }
- (NSString *)noticeText { return _notice.hidden ? @"" : _notice.stringValue; }
- (NSString *)summaryText { return _summary.stringValue ?: @""; }

// ----------------------------------------------------------------- rows
- (void)reload {
    _now = [NSDate date];
    NSString *selected = _outline.selectedRow >= 0 ? KeyOf([_outline itemAtRow:_outline.selectedRow]) : nil;
    _sessions = self.model.sessions ?: @[];
    _tasks = [self.model pendingTasks] ?: @[];
    _running = self.model.running ?: @[];
    _folders = self.model.everyFolder ? (self.model.folderGroups ?: @[]) : @[];
    [_outline reloadData];
    [self restoreExpansion];
    if (selected) {
        for (NSInteger r = 0; r < _outline.numberOfRows; r++)
            if ([KeyOf([_outline itemAtRow:r]) isEqualToString:selected]) {
                [_outline selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)r]
                      byExtendingSelection:NO];
                break;
            }
    }
    int waiting = 0, running = 0, total = 0;
    NSMutableArray<MCAgentWork *> *all = [_sessions mutableCopy];
    while (all.count) {
        MCAgentWork *s = all.lastObject;
        [all removeLastObject];
        total++;
        const AgentView::RowState state = StateOf(s, _now);
        if (state == AgentView::RowState::Waiting) waiting++;
        if (state == AgentView::RowState::Running) running++;
        [all addObjectsFromArray:s.subagents];
    }
    for (MCAgentRunning *r in _running) {
        total++;
        const AgentView::RowState state = RunningStateOf(r);
        if (state == AgentView::RowState::Waiting) waiting++;
        if (state == AgentView::RowState::Running) running++;
    }
    NSString *starting = _tasks.count
        ? [NSString stringWithFormat:@"%lu starting · ", (unsigned long)_tasks.count] : @"";
    _summary.stringValue = total == 0 ? (_tasks.count ? [starting substringToIndex:starting.length - 3] : @"")
        : [starting stringByAppendingString:ANS(AgentView::summaryLine(waiting, running, total))];
    // Whose folder it names: the harness's (Antigravity's sessions show
    // beside Claude Code's, AgentModel.h).
    const AgentHarness::Kind kind = [AppSettings shared].settings.agentKind();
    const BOOL agy = kind == AgentHarness::Kind::Antigravity;
    _notice.stringValue = ANS(AgentView::emptyText(
        agy ? self.model.antigravityMissing : self.model.projectsMissing, self.model.loaded,
        AU8([agy ? self.model.antigravityDir : self.model.projectsDir stringByAbbreviatingWithTildeInPath]),
        AgentHarness::info(kind).name, self.model.everyFolder));
    _notice.hidden = _sessions.count + _tasks.count + _running.count > 0;
    _scroll.hidden = _sessions.count + _tasks.count + _running.count == 0;
    [self updateHooksLine];
    if (!_usage.hidden) [_usage refresh];
}

- (void)restoreExpansion {
    // Expanding a row adds rows below it, so walk while the count grows.
    for (NSInteger r = 0; r < _outline.numberOfRows; r++) {
        id item = [_outline itemAtRow:r];
        const BOOL want = [item isKindOfClass:MCAgentFolderGroup.class]
                              ? ![_collapsedFolders containsObject:KeyOf(item)]
                              : [_expanded containsObject:KeyOf(item)];
        if (want && ![_outline isItemExpanded:item]) [_outline expandItem:item];
    }
}

- (NSArray *)childrenOf:(id)item {
    if (!item)
        return [[(NSArray *)_tasks arrayByAddingObjectsFromArray:_running]
            arrayByAddingObjectsFromArray:self.model.everyFolder ? (NSArray *)_folders : (NSArray *)_sessions];
    if ([item isKindOfClass:MCAgentFolderGroup.class]) return ((MCAgentFolderGroup *)item).sessions;
    if ([item isKindOfClass:MCAgentWork.class]) {
        MCAgentWork *s = item;
        return [(NSArray *)s.groups arrayByAddingObjectsFromArray:(NSArray *)s.subagents];
    }
    if ([item isKindOfClass:MCAgentFileGroup.class]) return ((MCAgentFileGroup *)item).files;
    return @[];
}

- (NSInteger)outlineView:(NSOutlineView *)ov numberOfChildrenOfItem:(id)item {
    (void)ov;
    return (NSInteger)[self childrenOf:item].count;
}
- (id)outlineView:(NSOutlineView *)ov child:(NSInteger)i ofItem:(id)item {
    (void)ov;
    return [self childrenOf:item][(NSUInteger)i];
}
- (BOOL)outlineView:(NSOutlineView *)ov isItemExpandable:(id)item {
    (void)ov;
    return [self childrenOf:item].count > 0;
}
- (CGFloat)outlineView:(NSOutlineView *)ov heightOfRowByItem:(id)item {
    (void)ov;
    return [item isKindOfClass:MCAgentWork.class] || [item isKindOfClass:MCAgentTask.class] ||
                   [item isKindOfClass:MCAgentRunning.class]
               ? SessionRowHeight()
               : FileRowHeight();
}
- (NSView *)outlineView:(NSOutlineView *)ov viewForTableColumn:(NSTableColumn *)col item:(id)item {
    (void)col;
    MCAgentRowView *v = [ov makeViewWithIdentifier:@"agent" owner:self];
    if (!v) {
        v = [[MCAgentRowView alloc] initWithFrame:NSZeroRect];
        v.identifier = @"agent";
    }
    v.item = item;
    v.textColor = _text;
    v.now = _now;
    if ([item isKindOfClass:MCAgentFile.class]) {
        MCAgentFile *f = item;
        v.toolTip = [NSString stringWithFormat:@"%@\n%ld %@, %ld %@%@%@\nClick: what the session changed", f.path, (long)f.writes,
                     f.writes == 1 ? @"write" : @"writes", (long)f.edits,
                     f.edits == 1 ? @"edit" : @"edits",
                     f.failed ? [NSString stringWithFormat:@", %ld refused", (long)f.failed] : @"",
                     f.exists ? @"" : @"\nNo longer on disk"];
    } else if ([item isKindOfClass:MCAgentTask.class]) {
        MCAgentTask *t = item;
        v.toolTip = [NSString stringWithFormat:@"%@\nWorktree: %@ (branch %@)\n%s's session shows "
                                               @"here once it starts\nClick: its terminal",
                     t.prompt ?: @"", [t.path stringByAbbreviatingWithTildeInPath], t.name,
                     AgentHarness::info([AppSettings shared].settings.agentKind()).name];
    } else if ([item isKindOfClass:MCAgentRunning.class]) {
        MCAgentRunning *r = item;
        v.toolTip = [NSString stringWithFormat:@"%@\n%@ runs in one of %@ terminals%@; "
                                               @"its recorded session was not found yet\nClick: its terminal",
                     r.name, r.agent, self.model.everyFolder ? @"mutible's" : @"this window's",
                     r.pid > 0 ? [NSString stringWithFormat:@" (process %d)", r.pid] : @""];
    } else if ([item isKindOfClass:MCAgentFolderGroup.class]) {
        MCAgentFolderGroup *g = item;
        v.toolTip = g.folder.length ? [NSString stringWithFormat:@"%@\nThe sessions that worked here, newest first",
                                                                 g.folder]
                                    : @"Sessions whose transcripts name no folder";
    } else if ([item isKindOfClass:MCAgentWork.class]) {
        MCAgentWork *s = item;
        NSMutableArray *tip = [NSMutableArray arrayWithObject:s.name ?: @""];
        if (s.agent) [tip addObject:[s.agent stringByAppendingString:@" session"]];
        if (s.cwd) [tip addObject:[s.cwd stringByAbbreviatingWithTildeInPath]];
        if (s.worktreePath) [tip addObject:[@"Worktree: " stringByAppendingString:
                                               [s.worktreePath stringByAbbreviatingWithTildeInPath]]];
        if (s.versions.count)
            [tip addObject:[@"Claude Code " stringByAppendingString:
                               [s.versions componentsJoinedByString:@", "]]];
        if (s.badLines)
            [tip addObject:[NSString stringWithFormat:@"%ld unreadable lines skipped", (long)s.badLines]];
        if (s.summaryOnly)
            [tip addObject:@"Not at work for two days: only its first prompt was read, so its files "
                           @"are not listed until it is at work again (Evidence reads it all)"];
        [tip addObject:@"Return or click: the commands it ran (Evidence)"];
        v.toolTip = [tip componentsJoinedByString:@"\n"];
    } else {
        v.toolTip = nil;
    }
    [v setNeedsDisplay:YES];
    return v;
}
- (void)outlineViewItemDidExpand:(NSNotification *)n {
    [_expanded addObject:KeyOf(n.userInfo[@"NSObject"])];
    [_collapsedFolders removeObject:KeyOf(n.userInfo[@"NSObject"])];
    [self fitColumn];
}
- (void)outlineViewItemDidCollapse:(NSNotification *)n {
    id item = n.userInfo[@"NSObject"];
    [_expanded removeObject:KeyOf(item)];
    if ([item isKindOfClass:MCAgentFolderGroup.class]) [_collapsedFolders addObject:KeyOf(item)];
}

// ---------------------------------------------------------------- actions
- (void)activateRow:(NSInteger)row {
    if (row < 0) return;
    id item = [_outline itemAtRow:row];
    if ([item isKindOfClass:MCAgentTask.class]) {
        MCAgentTask *t = item;
        TerminalView *term = t.terminal;
        if (term && term.window) MCRevealTerminal(term);
        else if (self.onCompareWorktree) self.onCompareWorktree(t.path);
    } else if ([item isKindOfClass:MCAgentRunning.class]) {
        TerminalView *term = ((MCAgentRunning *)item).terminal;
        if (term && term.window) MCRevealTerminal(term);
        else NSBeep();
    } else if ([item isKindOfClass:MCAgentWork.class]) {
        MCAgentWork *s = item;
        if (self.onShowEvidence) self.onShowEvidence(s.transcript, s.name);
    } else if ([item isKindOfClass:MCAgentFile.class]) {
        MCAgentFile *f = item;
        if (!f.exists) { NSBeep(); return; }
        MCAgentWork *s = [self sessionOfFile:item];
        if (self.onShowFileChanges && s) self.onShowFileChanges(f.path, s.transcript, s.name);
        else if (self.onOpenFile) self.onOpenFile(f.path);
    } else {
        [self toggleRow:row];
    }
}

// The session a file row is under (file, then its group, then the session).
- (MCAgentWork *)sessionOfFile:(id)file {
    for (id up = [_outline parentForItem:file]; up; up = [_outline parentForItem:up])
        if ([up isKindOfClass:MCAgentWork.class]) return up;
    return nil;
}

- (void)toggleRow:(NSInteger)row {
    if (row < 0) return;
    id item = [_outline itemAtRow:row];
    if (![self childrenOf:item].count) return;
    if ([_outline isItemExpanded:item]) [_outline collapseItem:item];
    else [_outline expandItem:item];
}

- (void)clickRow:(NSInteger)row {
    id item = [_outline itemAtRow:row];
    if ([item isKindOfClass:MCAgentFileGroup.class] || [item isKindOfClass:MCAgentFolderGroup.class])
        [self toggleRow:row];
    else [self activateRow:row];
}

- (NSArray<NSString *> *)rowDescriptions {
    NSMutableArray *out = [NSMutableArray array];
    for (NSInteger r = 0; r < _outline.numberOfRows; r++) {
        id item = [_outline itemAtRow:r];
        if ([item isKindOfClass:MCAgentTask.class]) {
            MCAgentTask *t = item;
            [out addObject:[NSString stringWithFormat:@"T %@ | %@", t.name, TaskDetailOf(t, _now)]];
        } else if ([item isKindOfClass:MCAgentRunning.class]) {
            MCAgentRunning *x = item;
            [out addObject:[NSString stringWithFormat:@"R %s %@ | %@",
                            AgentView::stateWord(RunningStateOf(x)), x.name, RunningDetailOf(x)]];
        } else if ([item isKindOfClass:MCAgentWork.class]) {
            MCAgentWork *s = item;
            [out addObject:[NSString stringWithFormat:@"S %ld %s %@ | %@", (long)s.depth,
                            AgentView::stateWord(StateOf(s, _now)), s.name,
                            DetailOf(s, _now)]];
        } else if ([item isKindOfClass:MCAgentFolderGroup.class]) {
            MCAgentFolderGroup *g = item;
            [out addObject:[NSString stringWithFormat:@"D %@ | %lu", g.title, (unsigned long)g.sessions.count]];
        } else if ([item isKindOfClass:MCAgentFileGroup.class]) {
            [out addObject:[@"G " stringByAppendingString:((MCAgentFileGroup *)item).title]];
        } else if ([item isKindOfClass:MCAgentFile.class]) {
            MCAgentFile *f = item;
            [out addObject:[NSString stringWithFormat:@"F %@%@", f.path, f.exists ? @"" : @" (missing)"]];
        }
    }
    return out;
}

// ------------------------------------------------------------ the menu
- (NSMenuItem *)item:(NSString *)title in:(NSMenu *)m run:(void (^)(void))block {
    NSMenuItem *it = [m addItemWithTitle:title action:@selector(runMenuBlock:) keyEquivalent:@""];
    it.target = self;
    it.representedObject = [block copy];
    return it;
}
- (void)runMenuBlock:(NSMenuItem *)sender {
    void (^block)(void) = sender.representedObject;
    if (block) block();
}

- (NSMenu *)menuForRow:(NSInteger)row {
    NSMenu *m = [NSMenu new];
    m.autoenablesItems = NO;
    id item = row >= 0 && row < _outline.numberOfRows ? [_outline itemAtRow:row] : nil;
    __weak MCAgentsPanel *weakSelf = self;
    NSFileManager *fm = NSFileManager.defaultManager;
    if ([item isKindOfClass:MCAgentTask.class]) {
        MCAgentTask *t = item;
        __weak TerminalView *weakTerm = t.terminal;
        if (t.terminal.window) [self item:@"Show Terminal" in:m run:^{ MCRevealTerminal(weakTerm); }];
        const BOOL there = [fm fileExistsAtPath:t.path];
        [self item:@"Compare with Main…" in:m run:^{
            MCAgentsPanel *p = weakSelf;
            if (p.onCompareWorktree) p.onCompareWorktree(t.path);
        }].enabled = there;
        [self item:@"Open Worktree in New Window" in:m run:^{
            MCAgentsPanel *p = weakSelf;
            if (p.onOpenFolderInNewWindow) p.onOpenFolderInNewWindow(t.path);
        }].enabled = there;
        [self item:@"Copy Worktree Path" in:m run:^{
            [NSPasteboard.generalPasteboard clearContents];
            [NSPasteboard.generalPasteboard setString:t.path forType:NSPasteboardTypeString];
        }];
    } else if ([item isKindOfClass:MCAgentWork.class]) {
        MCAgentWork *s = item;
        [self item:@"Show Evidence" in:m run:^{ [weakSelf activateRow:row]; }];
        // The terminal its session runs in, as its hooks told us (R7.4).
        TerminalView *term = [[MCTerminalAttention shared] terminalForSession:s.sessionId
                                                                   transcript:s.transcript]
                                 ?: s.terminal;
        __weak TerminalView *weakTerm = term;
        if (term)
            [self item:@"Show Terminal" in:m run:^{ MCRevealTerminal(weakTerm); }];
        // A session of the harness the pane talks to. One that is busy
        // elsewhere (a terminal) would be written by two at once.
        if (s.depth == 0 && s.sessionId.length && self.canOpenInConversation &&
            self.canOpenInConversation(s)) {
            const BOOL here = [[MCTerminalAttention shared] paneForSession:s.sessionId] != 0;
            NSMenuItem *open = [self item:here ? @"Show Conversation" : @"Open in Conversation" in:m
                                      run:^{
                MCAgentsPanel *p = weakSelf;
                if (p.onOpenInConversation) p.onOpenInConversation(s);
            }];
            open.enabled = here || ![s runningAt:[NSDate date]];
            if (!open.enabled) open.toolTip = @"It is at work elsewhere, or was in the last two minutes.";
        }
        // The dashboard asks git about no folder's worktrees.
        if (s.worktreePath.length && [fm fileExistsAtPath:s.worktreePath] && !self.model.everyFolder)
            [self item:@"Compare with Main…" in:m run:^{
                MCAgentsPanel *p = weakSelf;
                if (p.onCompareWorktree) p.onCompareWorktree(s.worktreePath);
            }];
        if (s.worktreePath.length && [fm fileExistsAtPath:s.worktreePath])
            [self item:@"Open Worktree in New Window" in:m run:^{
                MCAgentsPanel *p = weakSelf;
                if (p.onOpenFolderInNewWindow) p.onOpenFolderInNewWindow(s.worktreePath);
            }];
        if (s.scratchpad.length && [NSFileManager.defaultManager fileExistsAtPath:s.scratchpad])
            [self item:@"Reveal Scratchpad in Finder" in:m run:^{
                [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:
                    @[[NSURL fileURLWithPath:s.scratchpad]]];
            }];
        [self item:@"Reveal Transcript in Finder" in:m run:^{
            [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:
                @[[NSURL fileURLWithPath:s.transcript]]];
        }];
        [self item:@"Copy Transcript Path" in:m run:^{
            [NSPasteboard.generalPasteboard clearContents];
            [NSPasteboard.generalPasteboard setString:s.transcript forType:NSPasteboardTypeString];
        }];
    } else if ([item isKindOfClass:MCAgentFolderGroup.class]) {
        MCAgentFolderGroup *g = item;
        const BOOL there = g.folder.length && [fm fileExistsAtPath:g.folder];
        NSString *folder = g.folder;
        [self item:@"Open Folder in New Window" in:m run:^{
            MCAgentsPanel *p = weakSelf;
            if (p.onOpenFolderInNewWindow) p.onOpenFolderInNewWindow(folder);
        }].enabled = there;
        [self item:@"Reveal in Finder" in:m run:^{
            [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:folder]]];
        }].enabled = there;
        [self item:@"Copy Path" in:m run:^{
            [NSPasteboard.generalPasteboard clearContents];
            [NSPasteboard.generalPasteboard setString:folder forType:NSPasteboardTypeString];
        }].enabled = g.folder.length > 0;
    } else if ([item isKindOfClass:MCAgentRunning.class]) {
        MCAgentRunning *x = item;
        __weak TerminalView *weakTerm = x.terminal;
        [self item:@"Show Terminal" in:m run:^{ MCRevealTerminal(weakTerm); }].enabled =
            x.terminal.window != nil;
    } else if ([item isKindOfClass:MCAgentFile.class]) {
        MCAgentFile *f = item;
        [self item:@"Show What the Session Changed" in:m run:^{ [weakSelf activateRow:row]; }].enabled =
            f.exists;
        [self item:@"Open" in:m run:^{
            MCAgentsPanel *p = weakSelf;
            if (p.onOpenFile) p.onOpenFile(f.path);
        }].enabled = f.exists;
        [self item:@"Reveal in Finder" in:m run:^{
            [NSWorkspace.sharedWorkspace activateFileViewerSelectingURLs:@[[NSURL fileURLWithPath:f.path]]];
        }].enabled = f.exists;
        [self item:@"Copy Path" in:m run:^{
            [NSPasteboard.generalPasteboard clearContents];
            [NSPasteboard.generalPasteboard setString:f.path forType:NSPasteboardTypeString];
        }];
    }
    MCAddAdjustSettingsItem(m, @"agents", _outline);
    return m;
}

@end
