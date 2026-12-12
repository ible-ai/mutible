// FirstClickSuite.mm — `make guitest SUITES=first_click`: the first click
// after typing in the terminal acts, and the keyboard goes where it landed
// (round 13: walkers' first clicks after typing in the terminal seemed only
// to focus, and what they typed next went into the code file or a running
// agent). Each click is a press and release made as the hardware's are,
// handed to the view the window's hit test finds there, with NSWindow's
// own first-mouse rule for a window that is not key (Click below says why
// not through sendEvent:); keys go through the window's sendEvent:.
//   - Typed in the terminal (zsh, grid mode), then a click on a line of
//     the open file: the editor has the keyboard, the caret is on that
//     line, and the next key types there, not in the shell.
//   - Typed in the editor, then a click in the terminal: the grid has the
//     keyboard and the next keys run in the shell, the file unchanged.
//   - Typed in the terminal, then a click on the sidebar's Source Control
//     icon (an NSButton) shows its panel, and one on File Tree brings the
//     tree back; a click on the terminal strip's + opens a terminal with
//     the keyboard.
//   - With a second window key, the first click on the first's editor
//     makes it key and puts the caret where it landed (CodeTextView's
//     acceptsFirstMouse:, as VS Code's window.clickThroughInactive; it
//     only brought the window forward before), and the first clicks on
//     its terminal and its Source Control icon act too.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "SidebarIcons.h"
#import "Terminal.h"
#import "TerminalGridView.h"
#import "TerminalPanel.h"
#import <Carbon/Carbon.h>   // kVK_*

@interface MCFirstClickState : NSObject
@property(nonatomic, strong) EditorController *c, *other;
@property(nonatomic, strong) TerminalView *term;
@property(nonatomic, copy) NSString *file;
@property(nonatomic, copy) NSString *textBefore;
@property(nonatomic) NSUInteger lineStart;      // where the clicked line begins
@property(nonatomic) NSTimeInterval typedAt;    // the terminal's lastTypedAt before a step
@property(nonatomic) NSUInteger terminals;
@end
@implementation MCFirstClickState
@end

namespace {

TerminalGridView *Grid(TerminalView *t) { return [t valueForKey:@"grid"]; }

NSString *Describe(NSResponder *r) {
    return r ? NSStringFromClass(r.class) : @"(nil)";
}

// The view a click at this point of the window lands on.
NSView *HitAt(NSWindow *w, NSPoint inWindow) {
    return [w.contentView.superview hitTest:inWindow];
}

// A mouse event addressed to the window, at a point in it, with the time
// now, as the window server hands one to the app.
NSEvent *Mouse(NSWindow *w, NSEventType type, NSPoint inWindow) {
    static NSInteger number = 1000;
    return [NSEvent mouseEventWithType:type location:inWindow modifierFlags:0
                             timestamp:NSProcessInfo.processInfo.systemUptime
                          windowNumber:w.windowNumber context:nil eventNumber:++number
                            clickCount:1 pressure:type == NSEventTypeLeftMouseDown ? 1 : 0];
}

// A press and release at a point in the window, dispatched as NSWindow
// dispatches them. A mouse-down never reaches a view of a window that was
// never on screen (MultiCaretClickSuite.mm), so this does NSWindow's part
// of it: a window not key is made key (the harness records it) and the
// press goes on only when the view under it accepts the first mouse; the
// view takes the keyboard if it accepts it (NSWindow does that before
// mouseDown:, which is why NSTextView never asks for it itself); then the
// view gets the press, its release queued first, so a view that tracks
// the mouse in mouseDown: (NSTextView, NSButton) finds it there, and one
// that does not gets it next, as the window sends it. An NSButton's own
// tracking ends at once here (no mouse button is down), so a button gets
// performClick:, what its release would send. YES when the press reached
// the view.
BOOL Click(NSWindow *w, NSPoint inWindow) {
    NSView *hit = HitAt(w, inWindow);
    NSEvent *down = Mouse(w, NSEventTypeLeftMouseDown, inWindow);
    NSEvent *up = Mouse(w, NSEventTypeLeftMouseUp, inWindow);
    if (!hit) return NO;
    if (!w.isKeyWindow) {
        [w makeKeyWindow];
        if (![hit acceptsFirstMouse:down]) return NO;
    }
    if (w.firstResponder != hit && hit.acceptsFirstResponder) [w makeFirstResponder:hit];
    if ([hit isKindOfClass:NSButton.class]) {
        [(NSButton *)hit performClick:nil];
        return YES;
    }
    [NSApp postEvent:up atStart:NO];
    [hit mouseDown:down];
    NSEvent *left = [NSApp nextEventMatchingMask:NSEventMaskLeftMouseUp untilDate:nil
                                          inMode:NSDefaultRunLoopMode dequeue:YES];
    if (left) [hit mouseUp:left];
    return YES;
}

// A point in the window on the start of line `line` (0-based) of the text
// view, a little into the line's first character.
NSPoint LinePoint(NSTextView *tv, NSString *text, NSUInteger line, NSUInteger *start) {
    NSUInteger at = 0;
    for (NSUInteger i = 0; i < line; i++) {
        NSRange nl = [text rangeOfString:@"\n" options:0 range:NSMakeRange(at, text.length - at)];
        if (nl.location == NSNotFound) break;
        at = NSMaxRange(nl);
    }
    *start = at;
    NSRect r = MCGuiLineTextRect(tv, at);
    // Three points into the first character: insertion lands before it.
    NSPoint p = NSMakePoint(NSMinX(r) + 2, NSMidY(r));
    return [tv convertPoint:p toView:nil];
}

NSPoint CenterOf(NSView *v) {
    return [v convertPoint:NSMakePoint(NSMidX(v.bounds), NSMidY(v.bounds)) toView:nil];
}

// A typed key, made as the hardware makes it, through the window's
// sendEvent: to whatever has its keyboard (PreviewsSuite's PressKey:
// [NSApp sendEvent:] delivers no key to a window never on screen).
void Key(NSWindow *w, unsigned short keyCode, NSString *ch) {
    CGEventRef cg = CGEventCreateKeyboardEvent(NULL, keyCode, true);
    CGEventSetFlags(cg, (CGEventFlags)0);
    unichar c = [ch characterAtIndex:0];
    CGEventKeyboardSetUnicodeString(cg, 1, &c);
    NSEvent *e = [NSEvent eventWithCGEvent:cg];
    CFRelease(cg);
    [w sendEvent:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
                             modifierFlags:0 timestamp:e.timestamp windowNumber:w.windowNumber
                                   context:nil characters:ch charactersIgnoringModifiers:ch
                                 isARepeat:NO keyCode:keyCode]];
}

// Types a line of plain characters (US layout), and Return, into whatever
// has the window's keyboard.
void Type(NSWindow *w, NSString *text, BOOL enter) {
    static NSDictionary<NSString *, NSNumber *> *codes = @{
        @"a": @(kVK_ANSI_A), @"b": @(kVK_ANSI_B), @"c": @(kVK_ANSI_C), @"d": @(kVK_ANSI_D),
        @"e": @(kVK_ANSI_E), @"f": @(kVK_ANSI_F), @"g": @(kVK_ANSI_G), @"h": @(kVK_ANSI_H),
        @"i": @(kVK_ANSI_I), @"j": @(kVK_ANSI_J), @"k": @(kVK_ANSI_K), @"l": @(kVK_ANSI_L),
        @"m": @(kVK_ANSI_M), @"n": @(kVK_ANSI_N), @"o": @(kVK_ANSI_O), @"p": @(kVK_ANSI_P),
        @"q": @(kVK_ANSI_Q), @"r": @(kVK_ANSI_R), @"s": @(kVK_ANSI_S), @"t": @(kVK_ANSI_T),
        @"u": @(kVK_ANSI_U), @"v": @(kVK_ANSI_V), @"w": @(kVK_ANSI_W), @"x": @(kVK_ANSI_X),
        @"y": @(kVK_ANSI_Y), @"z": @(kVK_ANSI_Z), @"0": @(kVK_ANSI_0), @"1": @(kVK_ANSI_1),
        @"2": @(kVK_ANSI_2), @"3": @(kVK_ANSI_3), @"4": @(kVK_ANSI_4), @"5": @(kVK_ANSI_5),
        @" ": @(kVK_Space), @"-": @(kVK_ANSI_Minus),
    };
    for (NSUInteger i = 0; i < text.length; i++) {
        NSString *ch = [text substringWithRange:NSMakeRange(i, 1)];
        NSNumber *code = codes[ch];
        if (!code) { MCGuiNote(@"no key code for \"%@\"", ch); continue; }
        Key(w, (unsigned short)code.integerValue, ch);
    }
    if (enter) Key(w, kVK_Return, @"\r");
}

}  // namespace

MC_GUI_SUITE(first_click) {
    MCFirstClickState *s = [MCFirstClickState new];

    MCGuiStep(@"a file open in the editor, a terminal beneath it", ^{
        MCGuiSetSettings(@"lsp.enabled = false\n");
        s.c = MCGuiController();
        MCGuiSetKeyWindow(s.c.window);
        NSMutableString *text = [NSMutableString string];
        for (int i = 1; i <= 12; i++) [text appendFormat:@"line %d of the clicked file\n", i];
        s.file = MCGuiProjectFile(@"clicked.txt");
        MCGuiWriteFile(s.file, text);
        [s.c openFileAtPath:s.file];
        [s.c newTerminal:nil];
        s.term = [s.c valueForKey:@"terminal"];
        GCHECK(s.term != nil && !s.term.lineMode);
        GCHECK_EQ_STR(s.c.textView.string, text);
    });
    MCGuiWait(@"the shell's prompt", 20, ^BOOL { return s.term.atPrompt && !s.term.busy; });

    // ---- terminal, then a click in the editor
    MCGuiStep(@"typed in the terminal", ^{
        [s.term focusInput];
        GCHECK(s.c.window.firstResponder == Grid(s.term));
        Type(s.c.window, @"echo typed-one", YES);
    });
    MCGuiWait(@"the shell ran it", 10, ^BOOL {
        return s.term.atPrompt && [[s.term recentText:4] containsString:@"\ntyped-one"];
    });
    MCGuiStep(@"the first click on line 5 of the file: the editor has the keyboard, the caret there", ^{
        NSTextView *tv = s.c.textView;
        s.textBefore = tv.string;
        NSUInteger start = 0;
        NSPoint p = LinePoint(tv, tv.string, 4, &start);
        s.lineStart = start;
        NSView *hit = HitAt(s.c.window, p);
        GCHECK(hit == tv);
        if (hit != tv) MCGuiNote(@"the click at %@ lands on %@", NSStringFromPoint(p), Describe(hit));
        s.typedAt = s.term.lastTypedAt;
        Click(s.c.window, p);
    });
    MCGuiStep(@"the keyboard and the caret are in the editor", ^{
        NSTextView *tv = s.c.textView;
        GCHECK(s.c.window.firstResponder == tv);
        if (s.c.window.firstResponder != tv)
            MCGuiNote(@"first responder: %@", Describe(s.c.window.firstResponder));
        GCHECK(tv.selectedRange.location == s.lineStart && tv.selectedRange.length == 0);
        if (tv.selectedRange.location != s.lineStart)
            MCGuiNote(@"caret at %@, line 5 starts at %lu", NSStringFromRange(tv.selectedRange),
                      (unsigned long)s.lineStart);
        Type(s.c.window, @"zz", NO);
    });
    MCGuiStep(@"the next keys typed in the file, not the shell", ^{
        NSTextView *tv = s.c.textView;
        NSString *want = [s.textBefore stringByReplacingCharactersInRange:NSMakeRange(s.lineStart, 0)
                                                               withString:@"zz"];
        GCHECK_EQ_STR(tv.string, want);
        GCHECK(s.term.lastTypedAt == s.typedAt);
        GCHECK(![[s.term recentText:2] containsString:@"zz"]);
    });

    // ---- editor, then a click in the terminal
    MCGuiStep(@"the first click in the terminal after typing in the editor: the grid has the keyboard", ^{
        s.textBefore = s.c.textView.string;
        TerminalGridView *grid = Grid(s.term);
        NSPoint p = CenterOf(grid);
        NSView *hit = HitAt(s.c.window, p);
        GCHECK(hit == grid);
        if (hit != grid) MCGuiNote(@"the click at %@ lands on %@", NSStringFromPoint(p), Describe(hit));
        Click(s.c.window, p);
    });
    MCGuiStep(@"the next keys go to the shell", ^{
        GCHECK(s.c.window.firstResponder == Grid(s.term));
        if (s.c.window.firstResponder != Grid(s.term))
            MCGuiNote(@"first responder: %@", Describe(s.c.window.firstResponder));
        Type(s.c.window, @"echo typed-two", YES);
    });
    MCGuiWait(@"the shell ran it", 10, ^BOOL {
        return s.term.atPrompt && [[s.term recentText:4] containsString:@"\ntyped-two"];
    });
    MCGuiStep(@"the file unchanged", ^{ GCHECK_EQ_STR(s.c.textView.string, s.textBefore); });

    // ---- buttons, after typing in the terminal
    MCGuiStep(@"typed in the terminal, then the first click on Source Control shows it", ^{
        Type(s.c.window, @"echo typed-three", NO);
        NSArray<NSButton *> *buttons = s.c.sidebarHost.iconBar.buttons;
        GCHECK(buttons.count == 4);
        if (buttons.count < 4) return;
        NSButton *b = buttons[MCSidebarPanelSourceControl];
        NSPoint p = CenterOf(b);
        NSView *hit = HitAt(s.c.window, p);
        GCHECK(hit == b);
        if (hit != b) MCGuiNote(@"the click at %@ lands on %@", NSStringFromPoint(p), Describe(hit));
        Click(s.c.window, p);
    });
    MCGuiWait(@"Source Control on show", 5, ^BOOL { return s.c.gitPanelVisible; });
    MCGuiStep(@"the first click on File Tree brings the tree back", ^{
        NSButton *b = s.c.sidebarHost.iconBar.buttons[MCSidebarPanelTree];
        Click(s.c.window, CenterOf(b));
    });
    MCGuiWait(@"the tree on show", 5, ^BOOL {
        return !s.c.gitPanelVisible && s.c.sidebarHost.content == s.c.sidebarScroll;
    });
    MCGuiStep(@"the command line still waits in the shell; the terminal strip's + clicked", ^{
        MCTerminalPanel *panel = [s.c valueForKey:@"terminalPanel"];
        s.terminals = panel.terminals.count;
        NSView *buttons = [panel valueForKey:@"buttons"];
        // The + is the left half of the two buttons.
        NSPoint p = [buttons convertPoint:NSMakePoint(NSWidth(buttons.bounds) / 4,
                                                      NSMidY(buttons.bounds))
                                   toView:nil];
        NSView *hit = HitAt(s.c.window, p);
        GCHECK(hit == buttons);
        if (hit != buttons) MCGuiNote(@"the click at %@ lands on %@", NSStringFromPoint(p), Describe(hit));
        Click(s.c.window, p);
    });
    MCGuiWait(@"a new terminal", 5, ^BOOL {
        MCTerminalPanel *panel = [s.c valueForKey:@"terminalPanel"];
        return panel.terminals.count == s.terminals + 1;
    });
    MCGuiStep(@"the new terminal has the keyboard", ^{
        TerminalView *t = [s.c valueForKey:@"terminal"];
        GCHECK(t != s.term);
        GCHECK(s.c.window.firstResponder == Grid(t));
        if (s.c.window.firstResponder != Grid(t))
            MCGuiNote(@"first responder: %@", Describe(s.c.window.firstResponder));
    });

    // ---- the first click into a window that is not key
    MCGuiStep(@"a second window is key", ^{
        NSString *folder = [MCGuiScratch() stringByAppendingPathComponent:@"first-click-other"];
        [[NSFileManager defaultManager] createDirectoryAtPath:folder withIntermediateDirectories:YES
                                                   attributes:nil error:nil];
        NSUInteger before = MCGuiControllers().count;
        [(id<NSApplicationDelegate>)NSApp.delegate application:NSApp
                                                      openURLs:@[[NSURL fileURLWithPath:folder]]];
        GCHECK(MCGuiControllers().count == before + 1);
        s.other = MCGuiController();
        GCHECK(s.other != s.c);
        MCGuiSetKeyWindow(s.other.window);
        GCHECK(!s.c.window.isKeyWindow);
    });
    MCGuiStep(@"the first click on line 8 of the first window's file: made key, the caret there", ^{
        NSTextView *tv = s.c.textView;
        NSUInteger start = 0;
        NSPoint p = LinePoint(tv, tv.string, 7, &start);
        s.lineStart = start;
        const BOOL reached = Click(s.c.window, p);
        GCHECK(reached);
        if (!reached) MCGuiNote(@"%@ refuses the first mouse", Describe(HitAt(s.c.window, p)));
    });
    MCGuiStep(@"the first window asked to be key, the editor has its keyboard and the caret", ^{
        NSTextView *tv = s.c.textView;
        GCHECK(MCGuiWindowMadeKey() == s.c.window);
        GCHECK(s.c.window.firstResponder == tv);
        GCHECK(tv.selectedRange.location == s.lineStart);
        if (tv.selectedRange.location != s.lineStart)
            MCGuiNote(@"caret at %@, line 8 starts at %lu", NSStringFromRange(tv.selectedRange),
                      (unsigned long)s.lineStart);
        MCGuiSetKeyWindow(s.other.window);
    });
    MCGuiStep(@"the first click on the first window's terminal: it has the keyboard", ^{
        TerminalView *t = [s.c valueForKey:@"terminal"];
        GCHECK(Click(s.c.window, CenterOf(Grid(t))));
    });
    MCGuiStep(@"the grid has the first window's keyboard; the first click on its Source Control icon", ^{
        TerminalView *t = [s.c valueForKey:@"terminal"];
        GCHECK(MCGuiWindowMadeKey() == s.c.window);
        GCHECK(s.c.window.firstResponder == Grid(t));
        MCGuiSetKeyWindow(s.other.window);
        NSButton *b = s.c.sidebarHost.iconBar.buttons[MCSidebarPanelSourceControl];
        GCHECK(Click(s.c.window, CenterOf(b)));
        GCHECK(MCGuiWindowMadeKey() == s.c.window);
    });
    MCGuiWait(@"Source Control on show in the first window", 5, ^BOOL { return s.c.gitPanelVisible; });
    MCGuiStep(@"the second window closed", ^{
        [s.c toggleSourceControl:nil];
        [s.other.window performClose:nil];
        MCGuiSetKeyWindow(nil);
    });
}
