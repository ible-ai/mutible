// EditorLinksSuite.mm — `make guitest SUITES=editor_links`: web addresses
// in the editor's text (EditorUrls.h), GTK's suite of the same name on the
// Mac:
//   - the pointer resting on a URL shows "⌘-click to open" beside it, never
//     on plain text, and nothing is underlined without ⌘;
//   - ⌘ pressed over it, the pointer still, underlines exactly the URL
//     (after an emoji, accents, and CJK on its line, and not the full stop
//     after it) and shows the pointing hand; ⌘ let go, ⇧ added, the pointer
//     gone, the window no longer key, an edit, and a scroll each take both
//     away;
//   - a plain click on it places the caret and opens nothing; ⌘-click loads
//     it in the browser pane, the keyboard in the editor, the selection and
//     several carets as they were; a double ⌘-click opens it once, and a
//     quick ⌘-click on the next URL opens that one; ⌘-click on a word opens
//     nothing;
//   - a URL on several wrapped rows, one below a closed fold, one far into a
//     line of a million characters (bounded in CPU), and one at the end of a
//     300,001-line file in large-file mode;
//   - the split editor's group without the keyboard opens one at its first
//     ⌘-click; a Markdown page has none of this;
//   - in a Python file under the scripted server, ⌘-click on a name still
//     goes to its definition, and the comment's URL is opened with no
//     definition asked, nor hover information when the pointer rests on it.
// The pages are files, so nothing is served and nothing off the Mac loads.
#import "Harness.h"
#import "Browser.h"
#import "BrowserPages.h"
#import "ControlServer.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "EditorMirror.h"
#import "EditorUrls.h"
#import "FoldView.h"
#import "Lsp.h"
#import "MultiCaretView.h"
#include <objc/runtime.h>

namespace {

const NSEventModifierFlags kCmd = NSEventModifierFlagCommand;

NSString *Dir() { return [MCGuiScratch() stringByAppendingPathComponent:@"editor-links"]; }
NSString *F(NSString *name) { return [Dir() stringByAppendingPathComponent:name]; }
NSString *PageUrl(NSString *name) { return [@"file://" stringByAppendingString:F(name)]; }

CodeTextView *Editor(EditorController *c) { return [c valueForKey:@"textView"]; }
NSRange Find(CodeTextView *tv, NSString *s) { return [tv.string rangeOfString:s]; }

// A character's box in the view, laid out.
NSRect BoxOf(CodeTextView *tv, NSUInteger i) {
    __block NSRect box = NSZeroRect;
    [tv enumerateRectsForRange:NSMakeRange(i, 1) block:^(NSRect r) {
        if (NSIsEmptyRect(box)) box = r;
    }];
    return box;
}

// The middle of a character, in the window.
NSPoint PointOf(CodeTextView *tv, NSUInteger i) {
    const NSRect box = BoxOf(tv, i);
    return [tv convertPoint:NSMakePoint(NSMidX(box), NSMidY(box)) toView:nil];
}

NSEvent *Mouse(NSWindow *w, NSEventType type, NSPoint p, NSEventModifierFlags flags, NSInteger clicks) {
    return [NSEvent mouseEventWithType:type location:p modifierFlags:flags
                             timestamp:NSProcessInfo.processInfo.systemUptime
                          windowNumber:w.windowNumber context:nil eventNumber:0 clickCount:clicks
                              pressure:type == NSEventTypeLeftMouseDown ? 1 : 0];
}

// The pointer leaving the view, as its tracking area reports it: NSTextView's
// mouseExited: asks the event for its trackingArea, which any other type of
// event throws at.
NSEvent *Exited(NSWindow *w, NSEventModifierFlags flags) {
    return [NSEvent enterExitEventWithType:NSEventTypeMouseExited location:NSZeroPoint
                             modifierFlags:flags timestamp:NSProcessInfo.processInfo.systemUptime
                              windowNumber:w.windowNumber context:nil eventNumber:0
                            trackingNumber:0 userData:NULL];
}

void Move(CodeTextView *tv, NSUInteger i, NSEventModifierFlags flags) {
    [tv mouseMoved:Mouse(tv.window, NSEventTypeMouseMoved, PointOf(tv, i), flags, 0)];
}

// A press and release on a character, as NSWindow hands them out
// (FirstClickSuite's Click says why not through sendEvent:): the view found
// there takes the keyboard, then the press, its release queued first for a
// view that tracks the mouse.
void ClickAt(CodeTextView *tv, NSUInteger i, NSEventModifierFlags flags, NSInteger clicks) {
    NSWindow *w = tv.window;
    const NSPoint p = PointOf(tv, i);
    NSView *hit = [w.contentView.superview hitTest:p];
    GCHECK([hit isDescendantOf:tv]);
    if (w.firstResponder != hit && hit.acceptsFirstResponder) [w makeFirstResponder:hit];
    [NSApp postEvent:Mouse(w, NSEventTypeLeftMouseUp, p, flags, clicks) atStart:NO];
    [hit mouseDown:Mouse(w, NSEventTypeLeftMouseDown, p, flags, clicks)];
    NSEvent *left = [NSApp nextEventMatchingMask:NSEventMaskLeftMouseUp untilDate:nil
                                          inMode:NSDefaultRunLoopMode dequeue:YES];
    if (left) [hit mouseUp:left];
}

// ⌘ (or none) pressed or let go with the pointer still, through the app as
// the keyboard's event comes.
void Modifiers(NSWindow *w, NSEventModifierFlags flags) {
    [NSApp sendEvent:[NSEvent keyEventWithType:NSEventTypeFlagsChanged location:NSZeroPoint
                                 modifierFlags:flags
                                     timestamp:NSProcessInfo.processInfo.systemUptime
                                  windowNumber:w.windowNumber context:nil characters:@""
                   charactersIgnoringModifiers:@"" isARepeat:NO keyCode:55]];
}

// The last cursor `block` set, nil for none; the real one is the user's, so
// it is only recorded (TerminalLinksSuite).
NSCursor *CursorSetBy(void (^block)(void)) {
    Method set = class_getInstanceMethod(NSCursor.class, @selector(set));
    IMP old = method_getImplementation(set);
    __block NSCursor *last = nil;
    method_setImplementation(set, imp_implementationWithBlock(^(NSCursor *cursor) { last = cursor; }));
    block();
    method_setImplementation(set, old);
    return last;
}

// The view drawn now, as a screen would have it.
void Draw(CodeTextView *tv) {
    const NSRect r = tv.visibleRect;
    [tv cacheDisplayInRect:r toBitmapImageRep:[tv bitmapImageRepForCachingDisplayInRect:r]];
}

BOOL Nothing(CodeTextView *tv) {
    return tv.urls.underlined.location == NSNotFound && !tv.urls.handShown;
}

// Opens `file`, shown as source and laid out.
BOOL ShowSource(EditorController *c, NSString *file) {
    const BOOL shown = [c showFile:file];
    [c.window layoutIfNeeded];
    [c.window makeFirstResponder:Editor(c)];
    return shown && Editor(c).editable;
}

BOOL PaneShows(EditorController *c, NSString *title) {
    BrowserView *b = [c browserPane];
    return b && c.browserVisible && !b.agentPageShown && [b.userProbe.title isEqualToString:title] &&
           !b.userProbe.loading;
}

}  // namespace

MC_GUI_SUITE(editor_links) {
    __block EditorController *c = nil;
    __block CodeTextView *tv = nil;
    __block NSRange url = {NSNotFound, 0};
    __block NSString *original = nil;
    // What a click opened, for the steps that need no page: the window's own
    // opener is put back after them.
    __block void (^windowOpener)(NSString *) = nil;
    NSMutableArray<NSString *> *opened = [NSMutableArray array];

    MCGuiStep(@"a window of the suite's own on a text file of links", ^{
        for (NSString *name in @[@"Linked", @"Other", @"Split"])
            MCGuiWriteFile(F([name.lowercaseString stringByAppendingString:@".html"]),
                           [NSString stringWithFormat:@"<html><head><title>%@</title></head>"
                                                      @"<body>%@</body></html>\n", name, name]);
        original = [NSString stringWithFormat:
            @"plain words here\n"
            @"\U0001F680 café été 参 %@. Then more\n"
            @"next %@\n", PageUrl(@"linked.html"), PageUrl(@"other.html")];
        MCGuiWriteFile(F(@"links.txt"), original);
        [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:Dir()];
        c = MCGuiController();
        MCGuiSetKeyWindow(c.window);
        NSRect f = c.window.frame;
        f.size.width = MAX(NSWidth(f), 1200);
        [c.window setFrame:f display:NO];
        GCHECK(ShowSource(c, F(@"links.txt")));
        tv = Editor(c);
        url = Find(tv, PageUrl(@"linked.html"));
        GCHECK(url.location != NSNotFound && tv.urls.onOpen != nil);
        NSRange span;
        GCHECK_EQ_STR([tv.urls addressAtIndex:url.location + 3 range:&span], PageUrl(@"linked.html"));
        GCHECK(NSEqualRanges(span, url));
    });

    // ------------------------------------------------------------ the rest
    MCGuiStep(@"the pointer comes to rest on the URL", ^{ Move(tv, url.location + 8, 0); });
    MCGuiWait(@"the hint shows", 10, ^BOOL { return tv.urls.hintText != nil; });
    MCGuiStep(@"it says how, with no underline; off the URL it goes", ^{
        GCHECK_EQ_STR(tv.urls.hintText, @"⌘-click to open");
        GCHECK(Nothing(tv));
        Move(tv, 2, 0);
        GCHECK(tv.urls.hintText == nil);
        [tv.urls pointerRested];
        GCHECK(tv.urls.hintText == nil);          // plain words
        Move(tv, NSMaxRange(url), 0);
        [tv.urls pointerRested];
        GCHECK(tv.urls.hintText == nil);          // the full stop
        Move(tv, url.location, 0);
        [tv.urls pointerRested];
        GCHECK_EQ_STR(tv.urls.hintText, @"⌘-click to open");
    });

    // --------------------------------------------------------------- ⌘ held
    MCGuiStep(@"⌘ pressed, the pointer still: the URL underlined, and the hand", ^{
        NSCursor *cursor = CursorSetBy(^{ Modifiers(c.window, kCmd); });
        GCHECK(tv.urls.hintText == nil);
        GCHECK(NSEqualRanges(tv.urls.underlined, url));
        GCHECK(tv.urls.handShown && cursor == NSCursor.pointingHandCursor);
        Draw(tv);
        GCHECK(tv.urls.drawnLines.count == 1);
        const NSRect line = tv.urls.drawnLines.firstObject.rectValue;
        const NSRect first = BoxOf(tv, url.location), last = BoxOf(tv, NSMaxRange(url) - 1);
        MCGuiNote(@"underline %@ for %@ to %@", NSStringFromRect(line), NSStringFromRect(first),
                  NSStringFromRect(last));
        GCHECK(fabs(NSMinX(line) - NSMinX(first)) < 1 && fabs(NSMaxX(line) - NSMaxX(last)) < 1);
        GCHECK(NSMinY(line) > NSMidY(first) && NSMaxY(line) <= NSMaxY(first));
        // Drawn, never put in the text.
        GCHECK([tv.textStorage attribute:NSUnderlineStyleAttributeName atIndex:url.location
                          effectiveRange:NULL] == nil);
        MCGuiSnapshot(tv.enclosingScrollView, @"editor-links-underline");
    });
    MCGuiStep(@"⌘ let go: both go", ^{
        NSCursor *cursor = CursorSetBy(^{ Modifiers(c.window, 0); });
        GCHECK(Nothing(tv) && cursor == NSCursor.IBeamCursor);
        Draw(tv);
        GCHECK(tv.urls.drawnLines.count == 0);
        // ⇧⌘-click is the carets' column: no link is offered.
        Modifiers(c.window, kCmd | NSEventModifierFlagShift);
        GCHECK(Nothing(tv));
        Modifiers(c.window, 0);
    });
    MCGuiStep(@"and so do they as the pointer moves off, leaves, or the window is no longer key", ^{
        Move(tv, url.location + 4, kCmd);
        GCHECK(NSEqualRanges(tv.urls.underlined, url) && tv.urls.handShown);
        Move(tv, 2, kCmd);
        GCHECK(Nothing(tv));
        Move(tv, url.location + 4, kCmd);
        [tv mouseExited:Exited(c.window, kCmd)];
        GCHECK(Nothing(tv));
        Move(tv, url.location + 4, kCmd);
        GCHECK(tv.urls.handShown);
        [[NSNotificationCenter defaultCenter] postNotificationName:NSWindowDidResignKeyNotification
                                                            object:c.window];
        GCHECK(Nothing(tv));
    });
    MCGuiStep(@"and as the text changes", ^{
        Move(tv, url.location + 4, kCmd);
        GCHECK(tv.urls.handShown);
        MCGuiUndoGroup(tv.undoManager, ^{ [tv insertText:@"x" replacementRange:NSMakeRange(0, 0)]; });
        GCHECK(Nothing(tv));
        [tv.undoManager undo];
        GCHECK_EQ_STR(tv.string, original);
        Move(tv, 2, 0);
    });

    // ---------------------------------------------------------------- clicks
    MCGuiStep(@"a plain click on the URL only places the caret", ^{
        windowOpener = tv.urls.onOpen;
        tv.urls.onOpen = ^(NSString *address) { [opened addObject:address]; };
        tv.selectedRange = NSMakeRange(0, 0);
        ClickAt(tv, url.location + 8, 0, 1);
        GCHECK(tv.selectedRange.length == 0 && NSLocationInRange(tv.selectedRange.location, url));
        GCHECK(opened.count == 0);
    });
    MCGuiStep(@"⌘-click on a word opens nothing", ^{
        ClickAt(tv, 7, kCmd, 1);
        GCHECK(opened.count == 0);
    });
    MCGuiStep(@"⌘-click on a URL: the selection stays, a double-click opens it once", ^{
        const NSRange next = Find(tv, PageUrl(@"other.html"));
        tv.selectedRange = NSMakeRange(6, 5);
        ClickAt(tv, url.location + 8, kCmd, 1);
        ClickAt(tv, url.location + 8, kCmd, 2);
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(6, 5)));
        GCHECK(opened.count == 1);
        GCHECK_EQ_STR(opened.lastObject, PageUrl(@"linked.html"));
        // A quick one on another URL: the window server calls it a second
        // click, wherever it lands.
        ClickAt(tv, next.location + 8, kCmd, 2);
        GCHECK(opened.count == 2);
        GCHECK_EQ_STR(opened.lastObject, PageUrl(@"other.html"));
        // Several carets stay as they are.
        NSArray<NSValue *> *carets = @[ [NSValue valueWithRange:NSMakeRange(2, 0)],
                                        [NSValue valueWithRange:NSMakeRange(9, 0)] ];
        [tv.multiCarets setCaretRanges:carets];
        GCHECK(tv.multiCaretActive);
        ClickAt(tv, url.location + 8, kCmd, 1);
        GCHECK(opened.count == 3);
        GCHECK(tv.multiCaretActive && [tv.multiCarets.caretRanges isEqualToArray:carets]);
        [tv.multiCarets clear];
        tv.selectedRange = NSMakeRange(6, 5);
        tv.urls.onOpen = windowOpener;
        ClickAt(tv, url.location + 8, kCmd, 1);
    });
    MCGuiWait(@"the page is in the browser pane", 20, ^BOOL { return PaneShows(c, @"Linked"); });
    MCGuiStep(@"the keyboard and the selection stayed in the editor", ^{
        GCHECK(c.window.firstResponder == tv);
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(6, 5)));
        GCHECK(![c browserPane].hasAgentPage);
        GCHECK_EQ_STR(tv.string, original);
        [c toggleBrowser:nil];
        GCHECK(!c.browserVisible);
    });

    // ------------------------------------------------- the split editor
    MCGuiStep(@"the group without the keyboard: its first ⌘-click opens", ^{
        MCGuiWriteFile(F(@"split.txt"), [NSString stringWithFormat:@"one\ntwo %@ end\n", PageUrl(@"split.html")]);
        GCHECK(ShowSource(c, F(@"split.txt")));
        tv.selectedRange = NSMakeRange(1, 0);
        [c splitEditor:nil];
        [c.window layoutIfNeeded];
        GCHECK([c editorSplit]);
        MCEditorMirror *m = [c valueForKey:@"mirror"];
        const NSInteger focused = [c focusedGroup];
        const NSRange r = [m.textView.string rangeOfString:PageUrl(@"split.html")];
        GCHECK(r.location != NSNotFound);
        if (r.location == NSNotFound) return;
        const NSRect box = [m windowRectOfCharacter:r.location + 10];
        [m.textView mouseDown:Mouse(c.window, NSEventTypeLeftMouseDown,
                                    NSMakePoint(NSMidX(box), NSMidY(box)), kCmd, 1)];
        GCHECK([c focusedGroup] != focused);
        GCHECK(c.window.firstResponder == tv);
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(1, 0)));
    });
    MCGuiWait(@"its page is in the pane", 20, ^BOOL { return PaneShows(c, @"Split"); });
    MCGuiStep(@"one group and no pane again", ^{
        [c toggleBrowser:nil];
        // The tab closes in the group with the keyboard, which goes with it.
        while ([c editorSplit]) {
            const NSUInteger before = [c groupTabs].count;
            [c closeFocused:nil];
            if ([c groupTabs].count == before) break;
        }
        GCHECK(![c editorSplit]);
        tv.urls.onOpen = ^(NSString *address) { [opened addObject:address]; };
    });

    // ------------------------------------------------ rows, folds, pages
    NSString *longUrl = [@"https://x.y/" stringByPaddingToLength:600 withString:@"path/to/a-page/" startingAtIndex:0];
    longUrl = [longUrl stringByAppendingString:@"end"];
    MCGuiStep(@"a URL on several wrapped rows", ^{
        MCGuiWriteFile(F(@"wrapped.txt"), [NSString stringWithFormat:@"see %@ there\nlast\n", longUrl]);
        GCHECK(ShowSource(c, F(@"wrapped.txt")));
        const NSRange r = Find(tv, longUrl);
        Move(tv, NSMaxRange(r) - 2, kCmd);
        GCHECK(NSEqualRanges(tv.urls.underlined, r));
        Draw(tv);
        // One line under each row the URL is on, the rows between its first
        // and its last too.
        NSMutableSet<NSNumber *> *rows = [NSMutableSet set], *under = [NSMutableSet set];
        for (NSUInteger i = r.location; i < NSMaxRange(r); i++)
            [rows addObject:@(round(NSMaxY(BoxOf(tv, i)) - 2))];
        for (NSValue *line in tv.urls.drawnLines) [under addObject:@(round(NSMinY(line.rectValue)))];
        MCGuiNote(@"%lu rows, %lu lines", (unsigned long)rows.count, (unsigned long)tv.urls.drawnLines.count);
        GCHECK(rows.count > 3 && [rows isEqualToSet:under] && tv.urls.drawnLines.count == rows.count);
        GCHECK(NSMinY(BoxOf(tv, NSMaxRange(r) - 2)) > NSMinY(BoxOf(tv, r.location)));
        MCGuiSnapshot(tv.enclosingScrollView, @"editor-links-wrapped");
        [opened removeAllObjects];
        ClickAt(tv, NSMaxRange(r) - 2, kCmd, 1);
        GCHECK_EQ_STR(opened.lastObject, longUrl);
        Modifiers(c.window, 0);
    });
    MCGuiStep(@"a file with a fold above its URL", ^{
        MCGuiWriteFile(F(@"folded.py"),
                       @"def f():\n    # https://x.y/hidden\n    a = 1\n    return a\n\n# https://x.y/below\n");
        GCHECK(ShowSource(c, F(@"folded.py")));
    });
    MCGuiWait(@"its region", 10, ^BOOL { return [tv.folds lineStartsRegion:0]; });
    MCGuiStep(@"folded, ⌘-click opens the URL below", ^{
        const NSRange below = Find(tv, @"https://x.y/below");
        const CGFloat before = NSMinY(BoxOf(tv, below.location));
        tv.selectedRange = NSMakeRange(0, 0);
        GCHECK([tv.folds foldAll]);
        GCHECK(NSMinY(BoxOf(tv, below.location)) < before);
        Move(tv, below.location + 9, kCmd);
        GCHECK(NSEqualRanges(tv.urls.underlined, below));
        [opened removeAllObjects];
        ClickAt(tv, below.location + 9, kCmd, 1);
        GCHECK_EQ_STR(opened.lastObject, @"https://x.y/below");
        GCHECK([tv.folds lineStartsFold:0]);
        Modifiers(c.window, 0);
    });
    MCGuiStep(@"a Markdown page has links of its own", ^{
        MCGuiWriteFile(F(@"page.md"), @"# A page\n\nhttps://x.y/page\n");
        GCHECK([c showFile:F(@"page.md")]);
        GCHECK(!tv.editable);
        const NSRange r = Find(tv, @"https://x.y/page");
        if (r.location != NSNotFound) {
            GCHECK([tv.urls addressAtIndex:r.location + 3 range:NULL] == nil);
            Move(tv, r.location + 3, kCmd);
            GCHECK(Nothing(tv));
            Modifiers(c.window, 0);
        }
    });

    // ------------------------------------------------------ long and large
    MCGuiStep(@"a URL in the middle of a line of a million characters", ^{
        NSMutableString *line = [NSMutableString string];
        while (line.length < 500000) [line appendString:@"café \U0001F680 mot "];
        [line appendString:@"https://x.y/far"];
        while (line.length < 1000000) [line appendString:@" encore"];
        MCGuiWriteFile(F(@"long.txt"), line);
        GCHECK(ShowSource(c, F(@"long.txt")));
        const NSRange r = Find(tv, @"https://x.y/far");
        [tv scrollRangeToVisible:r];
        Move(tv, r.location + 5, kCmd);
        GCHECK(NSEqualRanges(tv.urls.underlined, r));
        [opened removeAllObjects];
        ClickAt(tv, r.location + 5, kCmd, 1);
        GCHECK_EQ_STR(opened.lastObject, @"https://x.y/far");
        Modifiers(c.window, 0);
        // Finding it reads its neighbourhood, not the line (200 reads of the
        // line would be 400 MB).
        const double t0 = MCGuiThreadCpuMs();
        for (NSUInteger i = 0; i < 200; i++) [tv.urls addressAtIndex:r.location + i % r.length range:NULL];
        const double ms = MCGuiThreadCpuMs() - t0;
        MCGuiNote(@"200 lookups in a line of %lu characters: %.1f ms of CPU", (unsigned long)line.length, ms);
        GCHECK_TIME(ms, 60, @"200 lookups in a line of a million characters");
    });
    MCGuiStep(@"a file of 300,001 lines, in large-file mode", ^{
        NSMutableString *text = [NSMutableString string];
        for (int i = 0; i < 300000; i++) [text appendString:@"a line\n"];
        [text appendString:@"last https://x.y/large."];
        MCGuiWriteFile(F(@"large.txt"), text);
        GCHECK(ShowSource(c, F(@"large.txt")));
        GCHECK([[[c valueForKey:@"activeTab"] valueForKey:@"largeFile"] boolValue]);
        // Scrolled to its end in the turn that shows it. Until 2026-12-21
        // the line numbers widened for six digits only as this turn ended
        // (Gutter's updateThicknessLater), and with non-contiguous layout
        // the narrower text's estimates moved the last line 13,000 points
        // with the text's height, just below the pane, for good; now they
        // are as wide as the text needs before it is laid out
        // (settleThickness). large_file checks the editor's own jumps.
        const NSRange r = [tv.string rangeOfString:@"https://x.y/large" options:NSBackwardsSearch];
        [tv scrollRangeToVisible:r];
    });
    MCGuiWait(@"its end is on show", 10, ^BOOL {
        const NSRange r = [tv.string rangeOfString:@"https://x.y/large" options:NSBackwardsSearch];
        return NSContainsRect(tv.visibleRect, NSInsetRect(BoxOf(tv, r.location), 1, 1));
    });
    MCGuiStep(@"its URL is a link as any other, and a scroll takes the underline from under the pointer", ^{
        const NSRange r = [tv.string rangeOfString:@"https://x.y/large" options:NSBackwardsSearch];
        MCGuiNote(@"the URL at %@, the pane %@", NSStringFromRect(BoxOf(tv, r.location)),
                  NSStringFromRect(tv.visibleRect));
        [opened removeAllObjects];
        ClickAt(tv, r.location + 5, kCmd, 1);
        GCHECK_EQ_STR(opened.lastObject, @"https://x.y/large");
        Move(tv, r.location + 5, kCmd);
        GCHECK(NSEqualRanges(tv.urls.underlined, r));
        [tv scrollRangeToVisible:NSMakeRange(0, 0)];
    });
    MCGuiWait(@"it goes", 10, ^BOOL { return Nothing(tv); });
    MCGuiStep(@"⌘ let go", ^{ Modifiers(c.window, 0); });

    // ------------------------------------------------- go to definition
    MCGuiStep(@"a Python file under the scripted server", ^{
        NSString *cmd = MCGuiFakeLsp(@"links", @{@"rules": @[
            @{@"method": @"textDocument/definition", @"result":
                @{@"uri": @"${uri}", @"range": @{@"start": @{@"line": @0, @"character": @4},
                                                 @"end": @{@"line": @0, @"character": @10}}}},
            @{@"method": @"textDocument/hover", @"result":
                @{@"contents": @{@"kind": @"plaintext", @"value": @"a helper"}}},
        ]}, nil, nil);
        MCGuiSetSettings([NSString stringWithFormat:
            @"lsp.enabled = true\nlsp.python = %@\nlsp.python.also = off\n", cmd]);
        MCGuiWriteFile(F(@"code.py"),
                       @"def helper(): pass\n\n# see https://x.y/docs for it\nhelper()\n");
        GCHECK(ShowSource(c, F(@"code.py")));
    });
    MCGuiWait(@"the server has it", 20, ^BOOL {
        return MCGuiFakeLspReceived(@"links", @"textDocument/didOpen").count > 0;
    });
    MCGuiStep(@"the pointer rests on the comment's URL, then ⌘-click opens it", ^{
        tv.selectedRange = NSMakeRange(2, 0);
        const NSRange r = Find(tv, @"https://x.y/docs");
        [opened removeAllObjects];
        Move(tv, r.location + 9, 0);
    });
    MCGuiWait(@"the hint shows", 10, ^BOOL { return tv.urls.hintText != nil; });
    MCGuiStep(@"⌘-click", ^{
        ClickAt(tv, Find(tv, @"https://x.y/docs").location + 9, kCmd, 1);
        GCHECK_EQ_STR(opened.lastObject, @"https://x.y/docs");
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(2, 0)));
    });
    MCGuiPause(0.6);   // negative: no request of the server's follows
    MCGuiStep(@"no definition and no hover were asked; then ⌘-click on a name", ^{
        GCHECK(MCGuiFakeLspReceived(@"links", @"textDocument/definition").count == 0);
        GCHECK(MCGuiFakeLspReceived(@"links", @"textDocument/hover").count == 0);
        [opened removeAllObjects];
        ClickAt(tv, [tv.string rangeOfString:@"helper()" options:NSBackwardsSearch].location + 2, kCmd, 1);
        GCHECK(opened.count == 0);
    });
    MCGuiWait(@"its definition is selected", 10, ^BOOL {
        return NSEqualRanges(tv.selectedRange, NSMakeRange(4, 6));
    });
    MCGuiStep(@"and the pointer resting on it", ^{
        GCHECK(MCGuiFakeLspReceived(@"links", @"textDocument/definition").count == 1);
        Move(tv, [tv.string rangeOfString:@"helper()" options:NSBackwardsSearch].location + 2, 0);
    });
    MCGuiWait(@"asks the server about it", 10, ^BOOL {
        return MCGuiFakeLspReceived(@"links", @"textDocument/hover").count == 1;
    });
    MCGuiStep(@"close", ^{
        GCHECK(tv.urls.hintText == nil);
        [tv mouseExited:Exited(c.window, 0)];
        tv.urls.onOpen = windowOpener;
        windowOpener = nil;
        [c.window close];
        c = nil;
        tv = nil;
        MCGuiSetKeyWindow(nil);
        MCGuiSetSettings(@"lsp.enabled = false\n");
    });
}
