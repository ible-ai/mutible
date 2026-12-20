// FontSizesSuite.mm — `make guitest SUITES=font_sizes`: the panels' font
// sizes (tree.font-size and the rest of Settings::FontElement, with
// workbench.font-size under them). With nothing set each panel's main text
// is its own size and the status bar 24 points high; a panel's key moves
// that panel alone, live, its rows and lines growing with the text;
// workbench.font-size moves every panel, a panel's own key winning over
// it, and auto puts a panel back; at 9 and at 20 points every label and
// button is as high as its text needs and inside the view it is in; and a
// right click on a panel opens the settings of that panel.
#import "Harness.h"
#import "AgentsPanel.h"
#import "EditorController.h"
#import "GitPanel.h"
#import "Lsp.h"
#import "PalettePanel.h"
#import "PanelFont.h"
#import "ProblemsPanel.h"
#import "ProcessesPanel.h"
#import "Search.h"
#import "TabStrip.h"

namespace {
NSView *Bar(EditorController *c) { return [c valueForKey:@"statusBar"]; }
NSOutlineView *Tree(EditorController *c) { return [c valueForKey:@"outline"]; }
MCGitPanel *Git(EditorController *c) { return [c valueForKey:@"gitPanel"]; }
MCAgentsPanel *AgentsIn(EditorController *c) { return [[c valueForKey:@"agents"] valueForKey:@"panel"]; }
MCProcessesPanel *Processes(EditorController *c) { return [c valueForKey:@"processesPanel"]; }
MCProblemsPanel *Problems(EditorController *c) { return [c valueForKey:@"problemsPanel"]; }
SearchPanel *SearchOf(EditorController *c) { return [c valueForKey:@"searchPanel"]; }

void Sizes(NSString *lines) {
    MCGuiSetSettings([@"lsp.enabled = false\n" stringByAppendingString:lines]);
}

// The labels and buttons on show under `v` that cut their text off: lower
// than a line of it, or past the edge of the view they are in (text too
// wide ends in "…", which is not cut off).
void FindClipped(NSView *v, NSMutableArray<NSString *> *out) {
    if (v.hidden) return;
    const BOOL button = [v isKindOfClass:NSButton.class];
    if (button || [v isKindOfClass:NSTextField.class]) {
        NSAttributedString *s = button ? ((NSButton *)v).attributedTitle
                                       : ((NSTextField *)v).attributedStringValue;
        NSFont *f = s.length ? [s attribute:NSFontAttributeName atIndex:0 effectiveRange:NULL] : nil;
        if (!f) f = ((NSControl *)v).font;
        const NSRect r = v.frame;
        if (s.length && f && NSWidth(r) > 0) {
            const CGFloat need = MCFontLineHeight(f);
            const NSRect room = v.superview.bounds;
            if (NSHeight(r) < need - 1.5)
                [out addObject:[NSString stringWithFormat:@"\"%@\" at %.1f pt needs %.0f, has %.1f",
                                s.string, f.pointSize, need, NSHeight(r)]];
            else if (NSMinY(r) < NSMinY(room) - 1.5 || NSMaxY(r) > NSMaxY(room) + 1.5)
                [out addObject:[NSString stringWithFormat:@"\"%@\" at %@ leaves %@", s.string,
                                NSStringFromRect(r), NSStringFromRect(room)]];
        }
        return;
    }
    for (NSView *s in v.subviews) FindClipped(s, out);
}

void CheckNothingClipped(NSView *v, NSString *what) {
    GCHECK(v != nil && v.window != nil);
    [v layoutSubtreeIfNeeded];
    NSMutableArray *bad = [NSMutableArray array];
    FindClipped(v, bad);
    for (NSString *b in bad) MCGuiNote(@"%@: %@", what, b);
    GCHECK(bad.count == 0);
    MCGuiSnapshot(v, [@"font-sizes-" stringByAppendingString:what]);
}

// A line of the panel's main text fits its first row.
void CheckRows(NSTableView *t, FontElement e, CGFloat design, NSString *what) {
    GCHECK(t.numberOfRows > 0);
    if (!t.numberOfRows) return;
    for (NSInteger row = 0; row < MIN(t.numberOfRows, 6); row++) {
        // Headings are smaller than the main text.
        const CGFloat h = NSHeight([t rectOfRow:row]),
                      need = MCFontLineHeight(MCPanelFont(e, design));
        if (h < need) MCGuiNote(@"%@ row %ld is %.0f high, its text %.0f", what, (long)row, h, need);
        GCHECK(h >= need);
    }
}

// The settings surface a menu's Adjust Settings… opens.
NSString *SurfaceOf(NSMenu *m) {
    id action = [m itemWithTitle:@"Adjust Settings…"].representedObject;
    return action ? [action valueForKey:@"surface"] : nil;
}

NSEvent *RightClick(NSWindow *w) {
    return [NSEvent mouseEventWithType:NSEventTypeRightMouseDown location:NSZeroPoint modifierFlags:0
                             timestamp:NSProcessInfo.processInfo.systemUptime
                          windowNumber:w.windowNumber context:nil eventNumber:0 clickCount:1 pressure:1];
}

MCProblem *Problem(NSString *path, NSInteger line, NSString *message) {
    MCProblem *p = [MCProblem new];
    p.path = path;
    p.line = line;
    p.severity = 1;
    p.message = p.fullMessage = message;
    p.source = @"fake";
    p.code = @"F821";
    return p;
}
}  // namespace

MC_GUI_SUITE(font_sizes) {
    __block EditorController *c = nil;
    __block NSRect wasFrame = NSZeroRect;
    __block CGFloat treeRow = 0;
    NSString *dir = MCGuiProjectFile(@"fontsizes");

    MCGuiStep(@"nothing set: each panel at its own size", ^{
        MCGuiWriteFile([dir stringByAppendingPathComponent:@"gypsy.txt"], @"a gypsy moth\nand one more\n");
        c = MCGuiController();
        wasFrame = c.window.frame;
        NSRect f = wasFrame;
        f.size = NSMakeSize(1200, 800);
        [c.window setFrame:f display:NO];
        Sizes(@"");
        const FontElement all[] = {FontElement::Tree, FontElement::Git, FontElement::Search,
                                   FontElement::Agents, FontElement::Processes, FontElement::Problems,
                                   FontElement::Palette, FontElement::Hints, FontElement::Statusbar,
                                   FontElement::Tabs};
        for (FontElement e : all) {
            GCHECK(!MCPanelResized(e));
            GCHECK(MCPanelFont(e, 12.5).pointSize == 12.5);
            GCHECK(MCPanelHeight(e, 22, 13) == 22);
        }
        GCHECK(NSHeight(Bar(c).frame) == 24);
        GCHECK([(NSTextField *)[c valueForKey:@"statusLabel"] font].pointSize == 11);
        treeRow = Tree(c).numberOfRows ? NSHeight([Tree(c) rectOfRow:0]) : 0;
        GCHECK(treeRow > 0);
        Sizes(@"statusbar.font-size = 20\n");
    });

    // ---- one key moves its own panel, and only that
    MCGuiWait(@"statusbar.font-size = 20: a higher bar", 10, ^BOOL {
        return NSHeight(Bar(c).frame) == MCPanelHeight(FontElement::Statusbar, 24, 11) &&
               NSHeight(Bar(c).frame) > 24;
    });
    MCGuiStep(@"the bar's text is 20 points and whole, the tree and the tabs as they were", ^{
        GCHECK([(NSTextField *)[c valueForKey:@"statusLabel"] font].pointSize == 20);
        CheckNothingClipped(Bar(c), @"statusbar-20");
        GCHECK(NSHeight([Tree(c) rectOfRow:0]) == treeRow);
        GCHECK(MCTabStripFont().pointSize == 12);
        // What is over the bar starts where the bar ends.
        for (NSView *v in Bar(c).superview.subviews)
            if (!v.hidden && v != Bar(c) && [v isKindOfClass:NSSplitView.class])
                GCHECK(NSMinY(v.frame) >= NSMaxY(Bar(c).frame) - 0.5);
        Sizes(@"tree.font-size = 20\n");
    });
    MCGuiWait(@"tree.font-size = 20: higher rows", 10, ^BOOL {
        return NSHeight([Tree(c) rectOfRow:0]) > treeRow;
    });
    MCGuiStep(@"the tree's names are 20 points, the status bar back at 24", ^{
        MCGuiNote(@"tree rows: %.0f with nothing set, %.0f at 20 points (rowHeight %.0f)", treeRow,
                  NSHeight([Tree(c) rectOfRow:0]), Tree(c).rowHeight);
        GCHECK(NSHeight([Tree(c) rectOfRow:0]) == MCPanelHeight(FontElement::Tree, 24, 13, 18));
        CheckRows(Tree(c), FontElement::Tree, 13, @"tree");
        GCHECK(NSHeight(Bar(c).frame) == 24);
        MCGuiSnapshot(Tree(c), @"font-sizes-tree-20");
        Sizes(@"");
        GCHECK(NSHeight([Tree(c) rectOfRow:0]) == treeRow);
        GCHECK(Tree(c).rowSizeStyle == NSTableViewRowSizeStyleMedium);
    });

    // ---- workbench.font-size, under each panel's own key
    MCGuiStep(@"workbench.font-size reaches every panel but the one with its own key", ^{
        Sizes(@"workbench.font-size = 16\ngit.font-size = 10\nproblems.font-size = auto\n");
        GCHECK(MCPanelSize(FontElement::Tree) == 16 && MCPanelSize(FontElement::Agents) == 16);
        GCHECK(MCPanelSize(FontElement::Git) == 10);
        GCHECK(MCPanelSize(FontElement::Tabs) == 16 && MCTabStripFont().pointSize == 16);
        Sizes(@"workbench.font-size = auto\n");
        GCHECK(!MCPanelResized(FontElement::Tree) && !MCPanelResized(FontElement::Git));
    });

    // ---- 9 and 20 points, each panel on show
    for (NSNumber *size in @[@9, @20]) {
        NSString *lines = [NSString stringWithFormat:@"workbench.font-size = %@\n", size];
        NSString *tag = size.stringValue;
        MCGuiStep([NSString stringWithFormat:@"workbench.font-size = %@: the tree and the status bar", size], ^{
            Sizes(lines);
            CheckRows(Tree(c), FontElement::Tree, 13, @"tree");
            CheckNothingClipped(Bar(c), [@"statusbar-" stringByAppendingString:tag]);
            [c toggleSourceControl:nil];
        });
        MCGuiWait(@"Source Control is on show", 15, ^BOOL { return Git(c).window != nil; });
        MCGuiStep(@"Source Control, whole", ^{
            CheckNothingClipped(Git(c), [@"git-" stringByAppendingString:tag]);
            [c toggleAgents:nil];
            GCHECK(AgentsIn(c).window != nil);
            CheckNothingClipped(AgentsIn(c), [@"agents-" stringByAppendingString:tag]);
            [c toggleProcesses:nil];
            GCHECK(Processes(c).window != nil);
            CheckNothingClipped(Processes(c), [@"processes-" stringByAppendingString:tag]);
            [c toggleProcesses:nil];   // the tree again
            GCHECK(Processes(c).window == nil || Processes(c).hiddenOrHasHiddenAncestor);
        });
        MCGuiStep(@"Problems, its rows holding their text", ^{
            [c toggleProblems:nil];
            NSString *path = [dir stringByAppendingPathComponent:@"gypsy.txt"];
            MCProblem *heading = Problem(path, 0, @"");
            heading.heading = YES;
            heading.errors = 2;
            [Problems(c) setRows:@[heading, Problem(path, 0, @"a gypsy moth is not a word"),
                                   Problem(path, 1, @"and one more")]
                          counts:@"2 errors" root:c.rootPath];
            CheckRows(Problems(c).table, FontElement::Problems, 12, @"problems");
            CheckNothingClipped(Problems(c), [@"problems-" stringByAppendingString:tag]);
            [c toggleProblems:nil];
        });
        MCGuiStep(@"the palette: its field, and whole rows in the window", ^{
            MCPaletteContext *context = [MCPaletteContext new];
            MCPalettePick *pick = [MCPalettePick new];
            NSMutableArray *labels = [NSMutableArray array];
            for (int i = 0; i < 40; i++) [labels addObject:[NSString stringWithFormat:@"gypsy %d", i]];
            pick.labels = labels;
            context.pick = pick;
            context.root = c.rootPath;
            MCShowPalette(c.window, @"", context);
            NSView *palette = MCCommandPaletteIn(c.window);
            GCHECK(palette != nil);
            NSTextField *field = MCCommandPaletteField(palette);
            GCHECK(field.font.pointSize == MCPanelPoints(FontElement::Palette, 14));
            CheckNothingClipped(palette, [@"palette-" stringByAppendingString:tag]);
            GCHECK(NSMinY(field.superview.frame) >= 0);
            // Live: another size while it is open, then this one again.
            Sizes(@"palette.font-size = 13\n");
            GCHECK(field.font.pointSize == 14);
            Sizes(lines);
            GCHECK(field.font.pointSize == MCPanelPoints(FontElement::Palette, 14));
            GCHECK(MCCommandPaletteLabels(palette).count == 40);
            [(NSTextView *)field.currentEditor doCommandBySelector:@selector(cancelOperation:)];
            GCHECK(MCCommandPaletteIn(c.window) == nil);
        });
        MCGuiStep(@"the hints panel takes the size as its base", ^{
            [c toggleHints:nil];
            NSView *panel = [c valueForKey:@"hintsPanel"];
            GCHECK(!panel.hidden);
            const NSRect f = panel.frame;
            GCHECK(NSMinX(f) >= 0 && NSMaxX(f) <= NSWidth(panel.superview.bounds));
            GCHECK(NSMinY(f) >= NSHeight(Bar(c).frame));
            NSTextView *tv = [c valueForKey:@"hintsTextView"];
            __block CGFloat largest = 0;
            [tv.textStorage enumerateAttribute:NSFontAttributeName
                                       inRange:NSMakeRange(0, tv.textStorage.length) options:0
                                    usingBlock:^(NSFont *font, NSRange, BOOL *) {
                largest = MAX(largest, font.pointSize);
            }];
            MCGuiNote(@"hints at %@: text up to %.1f pt", tag, largest);
            GCHECK(size.intValue == 9 ? largest < 12 : largest >= 18);
            MCGuiSnapshot(panel, [@"font-sizes-hints-" stringByAppendingString:tag]);
            [c toggleHints:nil];
        });
        MCGuiStep(@"Find in Folder searches", ^{
            [c openSearch:nil];
            SearchPanel *p = SearchOf(c);
            [p setScope:dir];
            p.field.stringValue = @"gypsy";
            [p runSearch:nil];
        });
        MCGuiWait(@"its rows are there", 10, ^BOOL {
            return !SearchOf(c).busy && SearchOf(c).table.numberOfRows >= 2;
        });
        MCGuiStep(@"its rows hold their text, its fields and labels whole", ^{
            SearchPanel *p = SearchOf(c);
            CheckRows(p.table, FontElement::Search, 13, @"search");
            CheckNothingClipped(p.window.contentView, [@"search-" stringByAppendingString:tag]);
            [p.window close];
        });
    }

    // ---- a panel's right click opens its own settings
    MCGuiStep(@"each panel's menu adjusts that panel", ^{
        Sizes(@"");
        GCHECK(NSHeight(Bar(c).frame) == 24);
        NSEvent *e = RightClick(c.window);
        GCHECK_EQ_STR(SurfaceOf(Bar(c).menu), @"statusbar");
        GCHECK_EQ_STR(SurfaceOf([AgentsIn(c) menuForEvent:e]), @"agents");
        GCHECK_EQ_STR(SurfaceOf([Processes(c) menuForEvent:e]), @"processes");
        GCHECK_EQ_STR(SurfaceOf([Git(c) menuForEvent:e]), @"git");
        NSMenu *problems = nil;
        for (NSView *v in Problems(c).subviews)
            if (SurfaceOf(v.menu)) problems = v.menu;
        GCHECK_EQ_STR(SurfaceOf(problems), @"problems");
        GCHECK_EQ_STR(SurfaceOf(SearchOf(c).table.menu), @"search");
        [c.window setFrame:wasFrame display:NO];
    });
}
