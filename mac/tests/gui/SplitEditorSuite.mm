// SplitEditorSuite.mm — `make guitest SUITES=split_editor`: two editor
// groups side by side (EditorController+Groups.mm, EditorMirror.h). Cmd+\
// in the editor splits it, the tab on show in a new group to the right
// that takes the keyboard; the same file in both groups is one document,
// its text storage laid out twice, so typing in one shows in the other and
// undo from either group takes it back; different files show in each; a
// click in the other group moves the editor there at the character
// clicked; Cmd+1 and Cmd+2 focus the groups; Ctrl+Cmd+Left and Right move
// the tab on show to the other group; closing a group's last tab closes the
// group, asking nothing when the other group still holds the file; the
// session remembers the split; the terminal keeps Cmd+\ while it has the
// keyboard; a picture in the other group (a preview) fills its group and
// stays inside it as the sidebar and the browser move the groups; each
// group's line numbers stay inside it, under the strips and over the
// terminal; and a wrapped file in a narrow group has each line's number on
// its line's first row, drawn again when the group's width changes, and
// rows that end where code breaks, never inside a name that fits a row.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "EditorMirror.h"
#import "TabStrip.h"
#import "TerminalPanel.h"
#import <Carbon/Carbon.h>
#import <objc/runtime.h>

// The bar between the groups dragged to `x` (EditorController+Groups.mm).
@interface EditorController (SplitEditorSuite)
- (void)groupBarDraggedTo:(CGFloat)x;
@end

namespace {

NSString *Dir(void) { return [MCGuiScratch() stringByAppendingPathComponent:@"split-editor"]; }
NSString *F(NSString *rel) { return [Dir() stringByAppendingPathComponent:rel]; }

NSArray<MCTab *> *TabsOf(EditorController *c) { return [c valueForKey:@"tabs"]; }
MCTab *Active(EditorController *c) { return [c valueForKey:@"activeTab"]; }
MCEditorMirror *Mirror(EditorController *c) { return [c valueForKey:@"mirror"]; }
NSArray<MCTab *> *Parked(EditorController *c) { return [c valueForKey:@"parkedTabs"]; }
MCTab *ParkedActive(EditorController *c) { return [c valueForKey:@"parkedActive"]; }
CodeTextView *Editor(EditorController *c) { return [c valueForKey:@"textView"]; }
MCTabStrip *Strip(EditorController *c) { return [c valueForKey:@"tabStrip"]; }
MCTabStrip *ParkedStrip(EditorController *c) { return [c valueForKey:@"parkedStrip"]; }

NSString *Names(NSArray<MCTab *> *tabs) {
    NSMutableArray *names = [NSMutableArray array];
    for (MCTab *t in tabs) [names addObject:t.currentPath.lastPathComponent ?: @"?"];
    return [names componentsJoinedByString:@" "];
}

// Both groups as "left | right", the one with the keyboard starred.
NSString *Layout(EditorController *c) {
    if (![c editorSplit]) return Names(TabsOf(c));
    NSString *shown = Names([c groupTabs]), *parked = Names(Parked(c));
    const BOOL left = [c focusedGroup] == 0;
    return left ? [NSString stringWithFormat:@"*%@ | %@", shown, parked]
                : [NSString stringWithFormat:@"%@ | *%@", parked, shown];
}

NSString *Text(NSString *rel) {
    return [NSString stringWithContentsOfFile:F(rel) encoding:NSUTF8StringEncoding error:nil];
}

void Type(EditorController *c, NSString *text, NSUInteger at) {
    CodeTextView *tv = Editor(c);
    MCGuiUndoGroup(tv.undoManager, ^{
        tv.selectedRange = NSMakeRange(at, 0);
        [tv insertText:text replacementRange:NSMakeRange(at, 0)];
    });
}

// Cmd+\ as the key monitor gets it.
void SplitKey(EditorController *c) {
    MCGuiSendKeyToApp(c.window, kVK_ANSI_Backslash, NSEventModifierFlagCommand, @"\\", @"\\");
}

// A press on a character of the group without the keyboard (a window
// never on screen gets no mouse-down through sendEvent:).
void PressOtherGroup(EditorController *c, NSUInteger character) {
    MCEditorMirror *m = Mirror(c);
    const NSRect box = [m windowRectOfCharacter:character];
    const NSPoint at = NSMakePoint(NSMinX(box) + 1, NSMidY(box));
    const NSTimeInterval now = NSProcessInfo.processInfo.systemUptime;
    NSEvent *down = [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:at
                                  modifierFlags:0 timestamp:now
                                   windowNumber:c.window.windowNumber context:nil
                                    eventNumber:0 clickCount:1 pressure:1];
    [m.textView mouseDown:down];
}

// How opaque the right side's drawing is at a point of the picture view.
CGFloat PictureAlphaAt(EditorController *c, NSPoint inPicture) {
    NSImageView *pv = Mirror(c).pictureView;
    NSView *area = c.rightArea;
    const NSPoint p = [pv convertPoint:inPicture toView:area];
    const NSRect r = NSMakeRect(floor(p.x), floor(p.y), 1, 1);
    NSBitmapImageRep *rep = [area bitmapImageRepForCachingDisplayInRect:r];
    [area cacheDisplayInRect:r toBitmapImageRep:rep];
    return [rep colorAtX:0 y:0].alphaComponent;
}

// The other group's picture as the space around it changes (reported on
// 1.6.28): hiding the sidebar widened the group past the picture, which
// left a strip of nothing (black on screen); the browser opened beside the
// groups narrowed it, and the picture went on drawing over the editor.
void CheckPictureFollowsTheGroups(EditorController *c) {
    MCEditorMirror *m = Mirror(c);
    NSImageView *pv = m.pictureView;
    NSScrollView *es = Editor(c).enclosingScrollView;
    const CGFloat before = NSWidth(pv.frame);
    [c toggleSidebarVisibility:nil];
    [c.window layoutIfNeeded];
    MCGuiNote(@"picture %@ in %@", NSStringFromSize(pv.image.size), NSStringFromRect(pv.frame));
    GCHECK(NSWidth(pv.frame) > before + 50 && NSWidth(pv.frame) > pv.image.size.width + 50);
    GCHECK(NSIntersectionRect(pv.frame, es.frame).size.width < 1);
    // Past the picture's right edge: the editor's background, not a hole.
    const NSPoint strip = NSMakePoint(NSWidth(pv.frame) - 10, NSHeight(pv.frame) / 2);
    const CGFloat alpha = PictureAlphaAt(c, strip);
    MCGuiNote(@"alpha beside the picture %.2f", alpha);
    GCHECK(alpha > 0.9);
    [c toggleSidebarVisibility:nil];
    [c openBrowserTab:nil];
    [c.window layoutIfNeeded];
    NSView *browser = [c valueForKey:@"browser"];
    MCGuiNote(@"picture %@ in %@, editor %@, browser %@", NSStringFromSize(pv.image.size),
              NSStringFromRect(pv.frame), NSStringFromRect(es.frame),
              NSStringFromRect(browser.frame));
    GCHECK(NSWidth(pv.frame) < pv.image.size.width);   // narrower than it was taken
    GCHECK(NSIntersectionRect(pv.frame, es.frame).size.width < 1);
    GCHECK(NSIntersectionRect(pv.frame, browser.frame).size.width < 1);
    GCHECK(NSIntersectionRect(es.frame, browser.frame).size.width < 1);
    if (@available(macOS 14, *)) GCHECK(pv.clipsToBounds);   // drawn inside its group only
    MCGuiSnapshot(c.window.contentView, @"split-editor-picture-beside-browser");
    [c toggleBrowser:nil];
    [c.window layoutIfNeeded];
    GCHECK(browser.hidden);
}

BOOL Overlaps(NSRect a, NSRect b) {
    const NSRect i = NSIntersectionRect(a, b);
    return NSWidth(i) >= 0.5 && NSHeight(i) >= 0.5;
}

// A group's line numbers (reported 2026-12-04): the left group's were drawn
// over the tab strips and the terminal. A ruler is on its scroll view,
// which does not clip, and since macOS 14 no view clips to its bounds by
// default; the other group's views are made at the first split, so they
// sit over the first strip and a terminal opened before. Each gutter is
// inside its own scroll view, clear of both strips and the terminal, and
// drawn inside its bounds only.
void CheckGutterInsideItsGroup(EditorController *c, NSString *which, NSScrollView *scroll) {
    NSRulerView *g = scroll.verticalRulerView;
    MCTerminalPanel *panel = [c valueForKey:@"terminalPanel"];
    const NSRect gr = [g convertRect:g.bounds toView:nil];
    const NSRect sr = [scroll convertRect:scroll.bounds toView:nil];
    const NSRect strip = [Strip(c) convertRect:Strip(c).bounds toView:nil];
    const NSRect parked = [ParkedStrip(c) convertRect:ParkedStrip(c).bounds toView:nil];
    const NSRect tr = [panel convertRect:panel.bounds toView:nil];
    BOOL clips = YES;
    if (@available(macOS 14, *)) clips = g.clipsToBounds;
    MCGuiNote(@"%@ gutter %@ (shown %d, clips %d) in scroll %@; strips %@ %@, terminal %@",
              which, NSStringFromRect(gr), scroll.rulersVisible && !g.hiddenOrHasHiddenAncestor,
              clips, NSStringFromRect(sr), NSStringFromRect(strip), NSStringFromRect(parked),
              NSStringFromRect(tr));
    GCHECK(g != nil && scroll.rulersVisible && !g.hiddenOrHasHiddenAncestor);
    GCHECK(NSWidth(gr) > 10 && NSHeight(gr) > 50);
    GCHECK(NSContainsRect(NSInsetRect(sr, -0.5, -0.5), gr));
    GCHECK(!Overlaps(gr, strip) && !Overlaps(gr, parked));
    GCHECK(!panel.hidden && NSHeight(tr) > 50 && !Overlaps(gr, tr));
    GCHECK(clips);
}

// The folder's session as sessions.json holds it (SessionStore.h).
NSDictionary *SavedSession(EditorController *c) { return [c storedSession]; }

// ------------------------------------------- a wrapped file in a narrow group
// Reported on 1.6.31: Cmd+\ with a Rust file in both groups, word wrap on.
// In the narrow group the numbers of empty lines sat on the next line's
// (an empty line's number was put where TextKit places its break, the
// foot of the row, not on a baseline), the numbers stayed where they were
// when the group's width changed (the other group's gutter never heard of
// it), and rows were cut inside a name ("self.account", then "s") or held
// a line's indentation alone, TextKit breaking only where Unicode allows,
// never at the '.' or '(' of "self.accounts.insert(id,".

// The times `v` is asked to draw again while `body` runs. needsDisplay
// cannot say: in a window that is not on screen (the harness orders none
// in) and has been drawn once, AppKit keeps no such request and the flag
// reads NO whatever was asked (a TextKit program on macOS 27: a ruler
// asked by its frame observer read NO, 4 requests counted here, and 0
// without the observer).
static NSView *gAskWatched;
static NSUInteger gAsks;
static IMP gAskWhole, gAskRect;
static void AskWhole(id self, SEL cmd, BOOL flag) {
    if (self == gAskWatched && flag) gAsks++;
    ((void (*)(id, SEL, BOOL))gAskWhole)(self, cmd, flag);
}
static void AskRect(id self, SEL cmd, NSRect r) {
    if (self == gAskWatched && !NSIsEmptyRect(r)) gAsks++;
    ((void (*)(id, SEL, NSRect))gAskRect)(self, cmd, r);
}
static NSUInteger RedrawAsksDuring(NSView *v, void (^body)(void)) {
    Method whole = class_getInstanceMethod(object_getClass(v), @selector(setNeedsDisplay:));
    Method rect = class_getInstanceMethod(object_getClass(v), @selector(setNeedsDisplayInRect:));
    gAskWatched = v;
    gAsks = 0;
    gAskWhole = method_setImplementation(whole, (IMP)AskWhole);
    gAskRect = method_setImplementation(rect, (IMP)AskRect);
    body();
    method_setImplementation(whole, gAskWhole);
    method_setImplementation(rect, gAskRect);
    gAskWatched = nil;
    return gAsks;
}

// The rows of a text view's text (character ranges), all of it laid out.
NSArray<NSValue *> *Rows(NSTextView *tv) {
    NSLayoutManager *lm = tv.layoutManager;
    const NSUInteger n = tv.string.length;
    [lm ensureLayoutForCharacterRange:NSMakeRange(0, n)];
    const NSRange glyphs = [lm glyphRangeForCharacterRange:NSMakeRange(0, n) actualCharacterRange:NULL];
    NSMutableArray<NSValue *> *out = [NSMutableArray array];
    [lm enumerateLineFragmentsForGlyphRange:glyphs
                                 usingBlock:^(NSRect, NSRect, NSTextContainer *, NSRange g, BOOL *) {
        [out addObject:[NSValue valueWithRange:[lm characterRangeForGlyphRange:g
                                                              actualGlyphRange:NULL]]];
    }];
    return out;
}

BOOL IsWordChar(unichar ch) { return ch < 128 && (isalnum(ch) || ch == '_'); }

// How many rows of `tv` cut a name in two (one that fits a row: the file's
// longest is 17 characters) or hold nothing but blanks on a line that has
// text, each named in a note; and how many rows wrapped lines have past
// their first.
NSUInteger BadRows(NSTextView *tv, NSString *which, NSUInteger *continuations) {
    NSString *s = tv.string;
    NSCharacterSet *blank = NSCharacterSet.whitespaceAndNewlineCharacterSet;
    NSUInteger bad = 0, more = 0;
    for (NSValue *v in Rows(tv)) {
        const NSRange r = v.rangeValue;
        const NSRange line = [s lineRangeForRange:NSMakeRange(r.location, 0)];
        if (r.location > line.location) more++;
        if (r.location > line.location && IsWordChar([s characterAtIndex:r.location - 1]) &&
            r.location < s.length && IsWordChar([s characterAtIndex:r.location])) {
            MCGuiNote(@"%@: a row cuts a name: \"%@\" | \"%@\"", which,
                      [s substringWithRange:NSMakeRange(line.location, r.location - line.location)],
                      [s substringWithRange:r]);
            bad++;
        }
        if ([s substringWithRange:r].length &&
            [[s substringWithRange:r] stringByTrimmingCharactersInSet:blank].length == 0 &&
            [[s substringWithRange:line] stringByTrimmingCharactersInSet:blank].length > 0) {
            MCGuiNote(@"%@: a row of blanks alone on \"%@\"", which, [s substringWithRange:line]);
            bad++;
        }
    }
    if (continuations) *continuations = more;
    return bad;
}

// The other group's line numbers against its rows: each line's number on
// its line's first row, at the same height in the row as every other
// line's (an empty line's too), each below the one before by a row at
// least. Returns how many are not.
NSUInteger NumbersOffTheirRows(MCEditorMirror *m) {
    NSTextView *tv = m.textView;
    NSLayoutManager *lm = tv.layoutManager;
    NSString *s = tv.string;
    [lm ensureLayoutForCharacterRange:NSMakeRange(0, s.length)];
    NSMutableDictionary<NSNumber *, NSNumber *> *labels = [NSMutableDictionary dictionary];
    [m eachLineNumberIn:NSMakeRect(0, 0, NSWidth(tv.bounds), 1e7)
                     do:^(NSUInteger line, CGFloat baseline) { labels[@(line)] = @(baseline); }];
    const NSPoint o = tv.textContainerOrigin;
    NSUInteger line = 0, start = 0, off = 0;
    CGFloat inRow = -1, previous = -1;
    while (start < s.length) {
        const NSRange para = [s lineRangeForRange:NSMakeRange(start, 0)];
        const NSRect row = NSOffsetRect(
            [lm lineFragmentRectForGlyphAtIndex:[lm glyphIndexForCharacterAtIndex:start]
                                 effectiveRange:NULL], o.x, o.y);
        NSNumber *at = labels[@(line)];
        const CGFloat b = at ? at.doubleValue : -1;
        if (inRow < 0 && at) inRow = b - NSMinY(row);
        const BOOL onRow = at && b > NSMinY(row) && b <= NSMaxY(row) &&
                           fabs((b - NSMinY(row)) - inRow) < 0.5;
        const BOOL below = previous < 0 || b >= previous + NSHeight(row) - 0.5;
        if (!onRow || !below) {
            MCGuiNote(@"line %lu (\"%@\"): its number's baseline at %.1f, its first row %@, "
                      @"the number before at %.1f, the numbers' height in a row %.1f",
                      (unsigned long)line + 1,
                      [[s substringWithRange:para] stringByTrimmingCharactersInSet:
                                                       NSCharacterSet.newlineCharacterSet],
                      b, NSStringFromRect(row), previous, inRow);
            off++;
        }
        previous = b;
        line++;
        start = NSMaxRange(para);
    }
    return off;
}

// The room a row of the other group has, in points.
CGFloat MirrorRoom(MCEditorMirror *m) {
    NSTextContainer *tc = m.textView.textContainer;
    return tc.size.width - 2 * tc.lineFragmentPadding;
}

// The bar between the groups dragged so the other group (the left one)
// gives a row `room` points.
void SetMirrorRoom(EditorController *c, CGFloat room) {
    MCEditorMirror *m = Mirror(c);
    for (int pass = 0; pass < 2; pass++) {
        const CGFloat width = NSWidth(m.scrollView.frame) + room - MirrorRoom(m);
        [c groupBarDraggedTo:NSMinX(m.scrollView.frame) + width];
        [c.window layoutIfNeeded];
    }
}

NSString *const kRust =
    @"use std::collections::HashMap;\n"
    @"\n"
    @"#[derive(Debug, Clone, PartialEq)]\n"
    @"pub struct Account {\n"
    @"    pub id: u32,\n"
    @"    pub owner: String,\n"
    @"    pub balance: i64,\n"
    @"}\n"
    @"\n"
    @"#[derive(Debug)]\n"
    @"pub enum BankError {\n"
    @"    NotFound(u32),\n"
    @"    InsufficientFunds { needed: i64, available: i64 },\n"
    @"}\n"
    @"\n"
    @"pub struct Bank {\n"
    @"    accounts: HashMap<u32, Account>,\n"
    @"    next_id: u32,\n"
    @"}\n"
    @"\n"
    @"impl Bank {\n"
    @"    pub fn new() -> Self {\n"
    @"        Bank { accounts: HashMap::new(), next_id: 1 }\n"
    @"    }\n"
    @"\n"
    @"    pub fn open(&mut self, owner: &str, initial_deposit: i64) -> u32 {\n"
    @"        let id = self.next_id;\n"
    @"        self.next_id += 1;\n"
    @"        let account = Account { id, owner: owner.to_string(), balance: initial_deposit };\n"
    @"        self.accounts.insert(id, account);\n"
    @"        id\n"
    @"    }\n"
    @"\n"
    @"    pub fn withdraw(&mut self, id: u32, amount: i64) -> Result<i64, BankError> {\n"
    @"        let account = self.accounts.get_mut(&id).ok_or(BankError::NotFound(id))?;\n"
    @"        if account.balance < amount {\n"
    @"            return Err(BankError::InsufficientFunds { needed: amount, available: account.balance });\n"
    @"        }\n"
    @"        account.balance -= amount;\n"
    @"        Ok(account.balance)\n"
    @"    }\n"
    @"}\n";

NSString *const kA = @"def one():\n    return 1\n\n\ndef two():\n    return 2\n";
NSString *const kB = @"bravo\nline 2\n";
NSString *const kC = @"charlie\n";
NSString *const kM = @"# Title\n\n> a quote\n\n```\ncode\n```\n\n| a | b |\n|---|---|\n| 1 | 2 |\n";

}  // namespace

MC_GUI_SUITE(split_editor) {
    __block EditorController *c = nil;
    __block TerminalView *term = nil;

    MCGuiStep(@"a folder of files, a window of its own, two tabs", ^{
        MCGuiWriteFile(F(@"a.py"), kA);
        MCGuiWriteFile(F(@"b.txt"), kB);
        MCGuiWriteFile(F(@"c.txt"), kC);
        const NSUInteger before = MCGuiControllers().count;
        [(id<NSApplicationDelegate>)NSApp.delegate application:NSApp
                                                      openURLs:@[[NSURL fileURLWithPath:Dir()]]];
        c = MCGuiController();
        GCHECK(MCGuiControllers().count == before + 1);
        MCGuiSetKeyWindow(c.window);
        [c openFileAtPath:F(@"b.txt") from:EditorTabs::OpenFrom::Other];
        [c openFileAtPath:F(@"a.py") from:EditorTabs::OpenFrom::Other];
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py");
        GCHECK(![c editorSplit]);
        [c.window makeFirstResponder:Editor(c)];
    });

    MCGuiStep(@"Cmd+\\ in the editor: the file in a group to the right, with the keyboard", ^{
        SplitKey(c);
        GCHECK([c editorSplit]);
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *a.py");
        GCHECK([Active(c).currentPath isEqualToString:F(@"a.py")]);
        GCHECK(ParkedActive(c) == Active(c));   // one document, shown twice
        GCHECK(TabsOf(c).count == 2);
        GCHECK(c.window.firstResponder == Editor(c));
        // The other group lays out the editor's own storage.
        MCEditorMirror *m = Mirror(c);
        GCHECK(m.sharedStorage == Editor(c).textStorage);
        GCHECK_EQ_STR(m.textView.string, kA);
        GCHECK(!m.scrollView.hidden && !ParkedStrip(c).hidden && !Strip(c).hidden);
        // Side by side: the other group on the left, the editor on the right.
        const NSRect left = [m.scrollView convertRect:m.scrollView.bounds toView:nil];
        NSScrollView *es = Editor(c).enclosingScrollView;
        const NSRect right = [es convertRect:es.bounds toView:nil];
        MCGuiNote(@"left %@, right %@", NSStringFromRect(left), NSStringFromRect(right));
        GCHECK(NSMaxX(left) <= NSMinX(right) + 1 && NSWidth(left) > 100 && NSWidth(right) > 100);
        GCHECK(ParkedStrip(c).items.count == 2 && Strip(c).items.count == 1);
        MCGuiSnapshot(c.window.contentView, @"split-editor-same-file");
    });

    MCGuiStep(@"typing in one group shows in the other at once", ^{
        Type(c, @"# hello\n", 0);
        GCHECK([Editor(c).string hasPrefix:@"# hello\n"]);
        GCHECK_EQ_STR(Mirror(c).textView.string, Editor(c).string);
        GCHECK(Active(c).dirty);
        // Both strips show the unsaved dot.
        GCHECK(Strip(c).items.firstObject.dirty);
        GCHECK(ParkedStrip(c).items[1].dirty);
    });

    MCGuiStep(@"Cmd+1: the left group takes the keyboard, the same document", ^{
        GCHECK(MCGuiPerformMenuKey(c.window, kVK_ANSI_1, NSEventModifierFlagCommand, nil, nil));
        GCHECK([c focusedGroup] == 0);
        GCHECK_EQ_STR(Layout(c), @"*b.txt a.py | a.py");
        GCHECK([Active(c).currentPath isEqualToString:F(@"a.py")]);
        GCHECK(Mirror(c).sharedStorage == Editor(c).textStorage);
        GCHECK(c.window.firstResponder == Editor(c));
        GCHECK(Strip(c).items.count == 2 && ParkedStrip(c).items.count == 1);
    });

    MCGuiStep(@"undo from the other group takes the typing back in both", ^{
        [Editor(c).undoManager undo];
        GCHECK_EQ_STR(Editor(c).string, kA);
        GCHECK_EQ_STR(Mirror(c).textView.string, kA);
        GCHECK(!Active(c).dirty);
        [Editor(c).undoManager redo];
        GCHECK([Mirror(c).textView.string hasPrefix:@"# hello\n"]);
        [Editor(c).undoManager undo];
        GCHECK(!Active(c).dirty);
    });

    MCGuiStep(@"different files: b.txt here, a.py still in the other group", ^{
        [c selectTabAtIndex:0];
        GCHECK([Active(c).currentPath isEqualToString:F(@"b.txt")]);
        GCHECK_EQ_STR(Editor(c).string, kB);
        MCEditorMirror *m = Mirror(c);
        GCHECK(m.sharedStorage == nil);   // its own copy now
        GCHECK_EQ_STR(m.textView.string, kA);
        // Its copy keeps the editor's colors: `def` is not plain.
        NSColor *plain = [[AppSettings shared] text:Surface::Editor];
        NSColor *def = [m.textView.textStorage attribute:NSForegroundColorAttributeName
                                                 atIndex:0 effectiveRange:NULL];
        GCHECK(def && ![def isEqual:plain]);
        Type(c, @"edited ", 0);
        GCHECK_EQ_STR(m.textView.string, kA);   // the other file's group is untouched
        GCHECK_EQ_STR(ParkedActive(c).currentPath.lastPathComponent, @"a.py");
        MCGuiSnapshot(c.window.contentView, @"split-editor-two-files");
    });

    MCGuiStep(@"a click in the other group: the editor goes there, caret where clicked", ^{
        const NSUInteger at = [kA rangeOfString:@"two"].location;
        PressOtherGroup(c, at);
        GCHECK([c focusedGroup] == 1);
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *a.py");
        GCHECK([Active(c).currentPath isEqualToString:F(@"a.py")]);
        GCHECK_EQ_STR(Editor(c).string, kA);
        MCGuiNote(@"selection %@, wanted %lu", NSStringFromRange(Editor(c).selectedRange),
                  (unsigned long)at);
        GCHECK(Editor(c).selectedRange.location == at && Editor(c).selectedRange.length == 0);
        GCHECK(c.window.firstResponder == Editor(c));
        // The group it left shows b.txt, edits and all.
        GCHECK_EQ_STR(Mirror(c).textView.string, [@"edited " stringByAppendingString:kB]);
        GCHECK([ParkedActive(c).currentPath isEqualToString:F(@"b.txt")]);
    });

    MCGuiStep(@"Cmd+1 and Cmd+2 go back and forth, each group its own file", ^{
        GCHECK(MCGuiPerformMenuKey(c.window, kVK_ANSI_1, NSEventModifierFlagCommand, nil, nil));
        GCHECK([c focusedGroup] == 0 && [Active(c).currentPath isEqualToString:F(@"b.txt")]);
        GCHECK_EQ_STR(Editor(c).string, [@"edited " stringByAppendingString:kB]);
        GCHECK(Active(c).dirty);
        GCHECK(MCGuiPerformMenuKey(c.window, kVK_ANSI_2, NSEventModifierFlagCommand, nil, nil));
        GCHECK([c focusedGroup] == 1 && [Active(c).currentPath isEqualToString:F(@"a.py")]);
        GCHECK(c.window.firstResponder == Editor(c));
    });

    MCGuiStep(@"a file opened goes in the group with the keyboard", ^{
        [c openFileAtPath:F(@"c.txt") from:EditorTabs::OpenFrom::Other];
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *a.py c.txt");
        GCHECK(TabsOf(c).count == 3);
        // A file of the other group's opened here joins this group too.
        [c openFileAtPath:F(@"b.txt") from:EditorTabs::OpenFrom::Other];
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *a.py c.txt b.txt");
        GCHECK(TabsOf(c).count == 3);
        GCHECK(Active(c).dirty);   // the same document, unsaved edit and all
        GCHECK([Editor(c).string hasPrefix:@"edited "]);
    });

    MCGuiStep(@"closing a tab the other group also holds asks nothing", ^{
        const NSUInteger alerts = MCGuiAlertsShown().count;
        [c.window makeFirstResponder:Editor(c)];
        [c closeFocused:nil];   // Cmd+W
        GCHECK(MCGuiAlertsShown().count == alerts);
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *a.py c.txt");
        MCTab *b = [c tabForPath:F(@"b.txt")];
        GCHECK(b && b.dirty);   // still open, unsaved, in the left group
    });

    MCGuiStep(@"Ctrl+Cmd+Left moves the tab on show to the left group", ^{
        [c selectTabAtIndex:1];   // c.txt
        GCHECK([Active(c).currentPath isEqualToString:F(@"c.txt")]);
        [c.window makeFirstResponder:Editor(c)];
        MCGuiSendKeyToApp(c.window, kVK_LeftArrow,
                          NSEventModifierFlagCommand | NSEventModifierFlagControl |
                              NSEventModifierFlagFunction | NSEventModifierFlagNumericPad,
                          [NSString stringWithFormat:@"%C", (unichar)NSLeftArrowFunctionKey],
                          [NSString stringWithFormat:@"%C", (unichar)NSLeftArrowFunctionKey]);
        GCHECK([c focusedGroup] == 0);
        // After the left group's tab on show, as VS Code moves an editor.
        GCHECK_EQ_STR(Layout(c), @"*b.txt c.txt a.py | a.py");
        GCHECK([Active(c).currentPath isEqualToString:F(@"c.txt")]);
        GCHECK_EQ_STR(Editor(c).string, kC);
    });

    MCGuiStep(@"closing the right group's last tab closes the group", ^{
        GCHECK(MCGuiPerformMenuKey(c.window, kVK_ANSI_2, NSEventModifierFlagCommand, nil, nil));
        GCHECK([c focusedGroup] == 1 && [Active(c).currentPath isEqualToString:F(@"a.py")]);
        const NSUInteger alerts = MCGuiAlertsShown().count;
        [c closeFocused:nil];
        GCHECK(MCGuiAlertsShown().count == alerts);
        GCHECK(![c editorSplit]);
        GCHECK_EQ_STR(Layout(c), @"b.txt c.txt a.py");
        GCHECK(Mirror(c).sharedStorage == nil);   // off the editor's storage
        GCHECK(Mirror(c).scrollView.hidden && ParkedStrip(c).hidden);
        GCHECK([Active(c).currentPath isEqualToString:F(@"c.txt")]);
        GCHECK_EQ_STR(Editor(c).string, kC);
        // The editor has the whole slot again.
        NSScrollView *es = Editor(c).enclosingScrollView;
        GCHECK(NSWidth(es.frame) > NSWidth(c.rightArea.bounds) - 2);
    });

    MCGuiStep(@"Ctrl+Cmd+Right with one group: the tab moves to a new group on the right", ^{
        [c.window makeFirstResponder:Editor(c)];
        MCGuiSendKeyToApp(c.window, kVK_RightArrow,
                          NSEventModifierFlagCommand | NSEventModifierFlagControl |
                              NSEventModifierFlagFunction | NSEventModifierFlagNumericPad,
                          [NSString stringWithFormat:@"%C", (unichar)NSRightArrowFunctionKey],
                          [NSString stringWithFormat:@"%C", (unichar)NSRightArrowFunctionKey]);
        GCHECK([c editorSplit]);
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *c.txt");
        GCHECK_EQ_STR(Editor(c).string, kC);
        GCHECK([ParkedActive(c).currentPath isEqualToString:F(@"a.py")] ||
               [ParkedActive(c).currentPath isEqualToString:F(@"b.txt")]);
        GCHECK(Mirror(c).textView.string.length > 0);
    });

    MCGuiStep(@"a Markdown file in both groups: its preview in one, its source in the other", ^{
        MCGuiWriteFile(F(@"m.md"), kM);
        [c openFileAtPath:F(@"m.md") from:EditorTabs::OpenFrom::Other];
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *c.txt m.md");
        if (Active(c).previewMode) [c togglePreview:nil];   // a Markdown file opens rendered
        GCHECK(!Active(c).previewMode && Editor(c).editable);
        [c splitEditor:nil];   // already split: shown in the other group too
        GCHECK_EQ_STR(Layout(c), @"*b.txt a.py m.md | c.txt m.md");
        GCHECK(Mirror(c).sharedStorage == Editor(c).textStorage);
        [c togglePreview:nil];
        GCHECK(Active(c).previewMode && !Editor(c).editable);
        // The other group let go of the storage before the page went in,
        // and still shows the source (never the page's text blocks).
        GCHECK(Mirror(c).sharedStorage == nil);
        GCHECK_EQ_STR(Mirror(c).textView.string, kM);
        [c togglePreview:nil];
        GCHECK(!Active(c).previewMode && Editor(c).editable);
    });
    MCGuiWait(@"the source shared again", 5, ^BOOL {
        return Mirror(c).sharedStorage == Editor(c).textStorage;
    });
    MCGuiStep(@"a preview left behind shows as it was, live again once clicked", ^{
        [c togglePreview:nil];
        GCHECK(Active(c).previewMode);
        GCHECK(MCGuiPerformMenuKey(c.window, kVK_ANSI_2, NSEventModifierFlagCommand, nil, nil));
        GCHECK([c focusedGroup] == 1 && [Active(c).currentPath isEqualToString:F(@"m.md")]);
        // One document in both: the preview comes along, and the left group
        // shows what the editor showed there, as a picture.
        GCHECK(Mirror(c).showsPicture);
        GCHECK(Active(c).previewMode && !Editor(c).editable);
        [c selectTabAtIndex:0];   // c.txt here
        GCHECK([Active(c).currentPath isEqualToString:F(@"c.txt")]);
        GCHECK(Mirror(c).showsPicture);   // m.md's page, as a picture
        MCGuiSnapshot(c.window.contentView, @"split-editor-preview-picture");
        CheckPictureFollowsTheGroups(c);
        // Back in the left group, m.md's page is live, in preview.
        GCHECK(MCGuiPerformMenuKey(c.window, kVK_ANSI_1, NSEventModifierFlagCommand, nil, nil));
        GCHECK([c focusedGroup] == 0 && [Active(c).currentPath isEqualToString:F(@"m.md")]);
        GCHECK(Active(c).previewMode && !Editor(c).editable);
        [c togglePreview:nil];
        // Closed in the left group: the right keeps it, so nothing is asked.
        [c closeTab:Active(c) prompt:YES];
        GCHECK_EQ_STR(Layout(c), @"*b.txt a.py | c.txt m.md");
        GCHECK(MCGuiPerformMenuKey(c.window, kVK_ANSI_2, NSEventModifierFlagCommand, nil, nil));
        [c closeTab:Active(c) prompt:YES];   // c.txt
        [c selectTabAtIndex:0];
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *m.md");
        [c closeTab:Active(c) prompt:NO];    // m.md, now only here: the group closes
        GCHECK(![c editorSplit]);
        [c openFileAtPath:F(@"c.txt") from:EditorTabs::OpenFrom::Other];
        [c moveEditorToNextGroup:nil];
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *c.txt");
    });

    MCGuiStep(@"a document closed for good (its file trashed, a server done with it) goes from both groups", ^{
        MCGuiWriteFile(F(@"gone.txt"), @"gone\n");
        [c openFileAtPath:F(@"gone.txt") from:EditorTabs::OpenFrom::Other];
        // In the left group too, after its tab on show, with the keyboard.
        const BOOL afterA = [ParkedActive(c).currentPath isEqualToString:F(@"a.py")];
        [c splitEditor:nil];
        GCHECK_EQ_STR(Layout(c), afterA ? @"*b.txt a.py gone.txt | c.txt gone.txt"
                                        : @"*b.txt gone.txt a.py | c.txt gone.txt");
        [c closeTabEverywhere:[c tabForPath:F(@"gone.txt")] prompt:NO];
        GCHECK_EQ_STR(Layout(c), @"*b.txt a.py | c.txt");
        GCHECK([c tabForPath:F(@"gone.txt")] == nil);
        GCHECK(MCGuiPerformMenuKey(c.window, kVK_ANSI_2, NSEventModifierFlagCommand, nil, nil));
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *c.txt");
    });

    MCGuiStep(@"the session remembers both groups and which had the keyboard", ^{
        [c saveSession];
        NSDictionary *s = SavedSession(c);
        MCGuiNote(@"session: %@", s);
        NSDictionary *g = s[@"groups"];
        GCHECK([g isKindOfClass:NSDictionary.class]);
        GCHECK(([g[@"groups"] isEqual:@[@[F(@"b.txt"), F(@"a.py")], @[F(@"c.txt")]]]));
        GCHECK([g[@"focused"] intValue] == 1);
        GCHECK([s[@"files"] count] == 3);
        NSString *leftShown = ParkedActive(c).currentPath;
        // b.txt's edit is kept from the backup; the rest come back from disk.
        [c dropAllTabs];
        GCHECK(![c editorSplit] && TabsOf(c).count == 0);
        [c restoreSession];
        GCHECK([c editorSplit]);
        GCHECK_EQ_STR(Layout(c), @"b.txt a.py | *c.txt");
        GCHECK([Active(c).currentPath isEqualToString:F(@"c.txt")]);
        GCHECK_EQ_STR(ParkedActive(c).currentPath, leftShown);
        GCHECK(Mirror(c).textView.string.length > 0);
        GCHECK_EQ_STR(Mirror(c).textView.string,
                      [leftShown isEqualToString:F(@"a.py")] ? kA : Text(@"b.txt"));
    });

    MCGuiStep(@"the terminal keeps Cmd+\\ while it has the keyboard", ^{
        [c newTerminal:nil];
        MCTerminalPanel *panel = [c valueForKey:@"terminalPanel"];
        term = panel.activeTerminal;
        GCHECK(term != nil);
        [term focusInput];
        const NSUInteger before = [panel terminalsInTab:(NSUInteger)panel.selectedTab].count;
        NSString *layout = Layout(c);
        SplitKey(c);
        GCHECK([panel terminalsInTab:(NSUInteger)panel.selectedTab].count == before + 1);
        GCHECK_EQ_STR(Layout(c), layout);   // the editor as it was
    });

    MCGuiStep(@"with the terminal open, each group's line numbers stay inside the group", ^{
        GCHECK([c editorSplit] && [c focusedGroup] == 1);
        GCHECK(!Mirror(c).showsPicture);
        [c.window layoutIfNeeded];
        CheckGutterInsideItsGroup(c, @"left (other group)", Mirror(c).scrollView);
        CheckGutterInsideItsGroup(c, @"right (editor)", Editor(c).enclosingScrollView);
        [c focusFirstEditorGroup:nil];
        GCHECK([c focusedGroup] == 0 && !Mirror(c).showsPicture);
        [c.window layoutIfNeeded];
        CheckGutterInsideItsGroup(c, @"left (editor)", Editor(c).enclosingScrollView);
        CheckGutterInsideItsGroup(c, @"right (other group)", Mirror(c).scrollView);
        MCGuiSnapshot(c.window.contentView, @"split-editor-gutters-with-terminal");
    });

    MCGuiStep(@"a wrapped Rust file in both groups: the other group's numbers on their rows", ^{
        MCGuiWriteFile(F(@"bank.rs"), kRust);
        [c openFileAtPath:F(@"bank.rs") from:EditorTabs::OpenFrom::Other];
        [c splitEditor:nil];   // in the other group too, which takes the keyboard
        [c.window layoutIfNeeded];
        MCEditorMirror *m = Mirror(c);
        GCHECK([c editorSplit] && [c focusedGroup] == 1);
        GCHECK(ParkedActive(c) == Active(c) && m.sharedStorage == Editor(c).textStorage);
        GCHECK(MCEditorWordWrap() && Editor(c).textContainer.widthTracksTextView);
        GCHECK(m.textView.textContainer.widthTracksTextView);
        GCHECK_EQ_STR(m.textView.string, kRust);
        // A narrow group: 36 characters to a row (a continuation of line 37
        // has 24, past its 12 of indentation, more than the longest name).
        NSFont *font = [m.textView.textStorage attribute:NSFontAttributeName atIndex:0
                                          effectiveRange:NULL];
        const CGFloat cell = [@"0" sizeWithAttributes:@{NSFontAttributeName: font}].width;
        const CGFloat room = 36 * cell + cell / 2;
        SetMirrorRoom(c, room + 40);
        // The group made narrower: its numbers are drawn again, for rows
        // that have moved.
        NSRulerView *gutter = m.scrollView.verticalRulerView;
        const CGFloat wider = MirrorRoom(m);
        const NSUInteger asks = RedrawAsksDuring(gutter, ^{ SetMirrorRoom(c, room); });
        MCGuiNote(@"a cell %.2f: the other group's rows %.1f, then %.1f (wanted %.1f); "
                  @"its gutter asked to draw again %lu times",
                  cell, wider, MirrorRoom(m), room, (unsigned long)asks);
        GCHECK(fabs(MirrorRoom(m) - room) < 2 && wider - MirrorRoom(m) > 20);
        GCHECK(asks > 0);
        NSUInteger more = 0;
        GCHECK(BadRows(m.textView, @"the other group", &more) == 0);
        MCGuiNote(@"the other group: %lu rows past lines' first", (unsigned long)more);
        GCHECK(more >= 8);   // lines 13, 23, 26, 29, 30, 34, 35 and 37 wrap at least
        GCHECK(NumbersOffTheirRows(m) == 0);
        // Line 30, cut as "self.account" and "s" before: whole names, its
        // first row not its indentation alone.
        NSString *s = m.textView.string;
        const NSRange line30 = [s rangeOfString:@"        self.accounts.insert(id, account);\n"];
        GCHECK(line30.location != NSNotFound);
        for (NSValue *v in Rows(m.textView))
            if (v.rangeValue.location == line30.location) {
                NSString *first = [s substringWithRange:v.rangeValue];
                MCGuiNote(@"line 30's first row: \"%@\"", first);
                GCHECK([first hasPrefix:@"        self.accounts."]);
            }
        // The editor's group, wider, breaks the same way.
        GCHECK(BadRows(Editor(c), @"the editor", &more) == 0);
        GCHECK(more >= 2);
        MCGuiSnapshot(c.window.contentView, @"split-editor-wrapped-rust");
    });

    MCGuiStep(@"tidy up: the window closes", ^{
        MCTerminalPanel *panel = [c valueForKey:@"terminalPanel"];
        [panel closeAll];
        for (MCTab *t in [TabsOf(c) copy]) t.dirty = NO;
        // Everywhere: bank.rs is in both groups, and closeTab: takes only
        // one group's copy of it.
        for (MCTab *t in [TabsOf(c) copy]) [c closeTabEverywhere:t prompt:NO];
        GCHECK(![c editorSplit] && TabsOf(c).count == 0);
        [c.window performClose:nil];
        MCGuiSetKeyWindow(nil);
    });
    MCGuiWait(@"gone", 10, ^BOOL { return ![MCGuiControllers() containsObject:c]; });
}
