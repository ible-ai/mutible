// TitlebarDoubleClickSuite.mm — `make guitest SUITES=titlebar_double_click`:
// a double-click on the empty title bar does what System Settings > Desktop
// & Dock > "Double-click a window's title bar to" says (TitlebarDoubleClick.h).
// It did nothing with mutible's own title bar: AppKit leaves a transparent
// title bar's double-click to the app.
//   - The preference as AppKit reads it: AppleActionOnDoubleClick's
//     Maximize, Minimize, None, Fill and any other word; without it,
//     AppleMiniaturizeOnDoubleClick; and the app's own reading of the
//     scratch world's defaults, where AppKit's registered default rules.
//   - With the custom title bar (titlebar.opacity), a file open and a
//     terminal: every spot of the bar from the traffic lights to the right
//     edge, over the sidebar and over the editor, is empty bar (the title
//     view and its label); the traffic lights are not, nor are the
//     sidebar's icon row and the tab strip just below the bar.
//     With the editor hidden the terminal's bar is at the top of the
//     right side, still under the title bar, which stays empty over it.
//   - A double-click (an NSEvent with clickCount 2 through the window's
//     sendEvent:) on the title, at the bar's left and right ends, and over
//     the sidebar does the preference's action: Zoom (performZoom:, and a
//     second double-click zooms back), Minimize (performMiniaturize:),
//     Fill (the Window menu's _zoomFill:), Do Nothing. A single click, a
//     Control double-click and a double-click on the tab strip do none.
//   - With the system's title bar (no titlebar.* key) the bar is AppKit's,
//     which handles its own double-click: mutible takes none.
// The window actions are recorded, not run (no window may reach the screen,
// and Minimize and Fill go through the Dock and the window manager); Zoom
// runs, and where the window's frame changes offscreen it is checked too.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "SidebarIcons.h"
#import "TabStrip.h"
#import "TerminalPanel.h"
#import "TitlebarDoubleClick.h"
#import <objc/runtime.h>

@interface MCTitlebarClickState : NSObject
@property(nonatomic, strong) EditorController *c;
@property(nonatomic, strong) NSMutableArray<NSString *> *calls;   // the window actions, in order
@property(nonatomic, strong) NSMutableDictionary<NSString *, NSValue *> *olds;   // selector: IMP
@property(nonatomic, copy) NSDictionary *argumentDomain;   // the harness's, put back at the end
@property(nonatomic) NSRect frameBefore;
@end
@implementation MCTitlebarClickState
@end

namespace {

NSString *Describe(NSView *v) { return v ? NSStringFromClass(v.class) : @"(nil)"; }

NSView *HitAt(NSWindow *w, NSPoint p) { return [w.contentView.superview hitTest:p]; }

// The bar's middle height, in window coordinates.
CGFloat BarY(NSWindow *w) {
    return floor((NSMaxY(w.contentLayoutRect) + NSHeight(w.frame)) / 2);
}

// A left press made as the window server hands one over, at a point in the
// window, its click count and modifiers given.
NSEvent *Press(NSWindow *w, NSPoint p, NSInteger clicks, NSEventModifierFlags mods) {
    static NSInteger number = 5000;
    return [NSEvent mouseEventWithType:NSEventTypeLeftMouseDown location:p modifierFlags:mods
                             timestamp:NSProcessInfo.processInfo.systemUptime
                          windowNumber:w.windowNumber context:nil eventNumber:++number
                            clickCount:clicks pressure:1];
}

// A double-click's second press at the point, through the window's
// sendEvent: as NSApp hands it over (the first press is an ordinary click).
void DoubleClick(NSWindow *w, NSPoint p, NSEventModifierFlags mods = 0) {
    [w sendEvent:Press(w, p, 2, mods)];
}

// Sets AppleActionOnDoubleClick (nil: removes it) for this process only, in
// the argument domain over the harness's own entries, as `-key value` on the
// command line would; AppleMiniaturizeOnDoubleClick likewise.
void SetPreference(MCTitlebarClickState *s, id action, id miniaturize) {
    NSMutableDictionary *d = [s.argumentDomain mutableCopy] ?: [NSMutableDictionary dictionary];
    if (action) d[@"AppleActionOnDoubleClick"] = action;
    if (miniaturize) d[@"AppleMiniaturizeOnDoubleClick"] = miniaturize;
    [[NSUserDefaults standardUserDefaults] setVolatileDomain:d forName:NSArgumentDomain];
}

// Records NSWindow's `name` on the suite's window instead of running it
// (`run`: runs it as well); other windows run it as before.
void Record(MCTitlebarClickState *s, NSString *name, BOOL run) {
    SEL sel = NSSelectorFromString(name);
    Method m = class_getInstanceMethod(NSWindow.class, sel);
    if (!m) return;
    IMP old = method_getImplementation(m);
    s.olds[name] = [NSValue valueWithPointer:(const void *)old];
    __weak MCTitlebarClickState *weak = s;
    method_setImplementation(m, imp_implementationWithBlock(^(NSWindow *w, id sender) {
        MCTitlebarClickState *st = weak;
        const BOOL ours = st && w == st.c.window;
        if (ours) [st.calls addObject:name];
        if (!ours || run) ((void (*)(id, SEL, id))old)(w, sel, sender);
    }));
}

void PutBack(MCTitlebarClickState *s) {
    for (NSString *name in s.olds) {
        Method m = class_getInstanceMethod(NSWindow.class, NSSelectorFromString(name));
        method_setImplementation(m, (IMP)s.olds[name].pointerValue);
    }
    [s.olds removeAllObjects];
}

NSString *Calls(MCTitlebarClickState *s) { return [s.calls componentsJoinedByString:@" "]; }

}  // namespace

MC_GUI_SUITE(titlebar_double_click) {
    MCTitlebarClickState *s = [MCTitlebarClickState new];
    s.calls = [NSMutableArray array];
    s.olds = [NSMutableDictionary dictionary];

    MCGuiStep(@"the preference, read as AppKit reads it", ^{
        GCHECK(MCTitlebarActionForPreference(@"Maximize", NO) == MCTitlebarActionZoom);
        GCHECK(MCTitlebarActionForPreference(@"Minimize", NO) == MCTitlebarActionMinimize);
        GCHECK(MCTitlebarActionForPreference(@"None", NO) == MCTitlebarActionNone);
        GCHECK(MCTitlebarActionForPreference(@"Fill", NO) == MCTitlebarActionFill);
        GCHECK(MCTitlebarActionForPreference(@"Zoom", NO) == MCTitlebarActionFill);
        // The new key wins over the old one, as in AppKit.
        GCHECK(MCTitlebarActionForPreference(@"Maximize", YES) == MCTitlebarActionZoom);
        GCHECK(MCTitlebarActionForPreference(nil, NO) == MCTitlebarActionZoom);
        GCHECK(MCTitlebarActionForPreference(nil, YES) == MCTitlebarActionMinimize);
        GCHECK(MCTitlebarActionForPreference(@1, NO) == MCTitlebarActionZoom);
        // The scratch world sets neither key: AppKit's registered default
        // decides ("Maximize", Zoom, on macOS 27.2).
        NSUserDefaults *d = [NSUserDefaults standardUserDefaults];
        id registered = [d volatileDomainForName:NSRegistrationDomain][@"AppleActionOnDoubleClick"];
        MCGuiNote(@"AppKit's registered AppleActionOnDoubleClick: %@", registered ?: @"(none)");
        GCHECK(MCTitlebarDoubleClickAction() ==
               MCTitlebarActionForPreference(registered, [d boolForKey:@"AppleMiniaturizeOnDoubleClick"]));
        s.argumentDomain = [d volatileDomainForName:NSArgumentDomain] ?: @{};
    });

    MCGuiStep(@"the custom title bar, a file open and a terminal: every spot of the bar is empty", ^{
        MCGuiSetSettings(@"lsp.enabled = false\ntitlebar.opacity = 1.0\n");
        s.c = MCGuiController();
        MCGuiSetKeyWindow(s.c.window);
        NSString *file = MCGuiProjectFile(@"bar.txt");
        MCGuiWriteFile(file, @"one\ntwo\n");
        [s.c openFileAtPath:file];
        [s.c newTerminal:nil];
        [s.c layoutContainer];
        NSWindow *w = s.c.window;
        GCHECK(w.titlebarAppearsTransparent);
        GCHECK(!s.c.titlebarView.hidden);
        const CGFloat W = NSWidth(w.frame), y = BarY(w);
        GCHECK(NSMaxY(w.contentLayoutRect) < NSHeight(w.frame));
        const CGFloat sidebarMid = NSWidth(s.c.sidebarHost.frame) / 2;
        GCHECK(sidebarMid > 75);
        for (NSNumber *x in @[@75, @(sidebarMid), @(W / 2), @(W - 40), @(W - 10)]) {
            const NSPoint p = NSMakePoint(x.doubleValue, y);
            NSView *hit = HitAt(w, p);
            const BOOL empty = MCTitlebarIsEmptyAt(w, p);
            GCHECK(empty);
            GCHECK(hit == s.c.titlebarView || hit == s.c.titleLabel);
            if (!empty || (hit != s.c.titlebarView && hit != s.c.titleLabel))
                MCGuiNote(@"the bar at x=%@ lands on %@", x, Describe(hit));
        }
        // The close button is AppKit's.
        GCHECK(!MCTitlebarIsEmptyAt(w, NSMakePoint(20, y)));
        // Just under the bar: the sidebar's icon row and the tab strip.
        const CGFloat under = NSMaxY(w.contentLayoutRect) - 6;
        NSView *icons = HitAt(w, NSMakePoint(sidebarMid, under));
        NSView *tabs = HitAt(w, NSMakePoint(NSWidth(s.c.sidebarHost.frame) + 300, under));
        MCGuiNote(@"under the bar: %@ over the sidebar, %@ over the editor", Describe(icons), Describe(tabs));
        GCHECK([icons isDescendantOf:s.c.sidebarHost]);
        GCHECK([tabs isDescendantOf:s.c.tabStrip]);
        GCHECK(!MCTitlebarIsEmptyAt(w, NSMakePoint(sidebarMid, under)));
        GCHECK(!MCTitlebarIsEmptyAt(w, NSMakePoint(NSWidth(s.c.sidebarHost.frame) + 300, under)));
        // The window's right edge is AppKit's resize border.
        GCHECK(!MCTitlebarIsEmptyAt(w, NSMakePoint(W - 2, y)));
    });

    MCGuiStep(@"the editor hidden, the terminal at the top: the bar over it is still empty", ^{
        NSWindow *w = s.c.window;
        s.c.editorHidden = YES;
        [s.c relayoutRightArea];
        const CGFloat x = NSWidth(s.c.sidebarHost.frame) + 300;
        NSView *top = HitAt(w, NSMakePoint(x, NSMaxY(w.contentLayoutRect) - 6));
        MCGuiNote(@"under the bar over the right side: %@", Describe(top));
        // The terminal's drag bar, at the top of the right side.
        GCHECK(top && ![top isDescendantOf:s.c.titlebarView] &&
               ([top isDescendantOf:s.c.terminalPanel] || [top isKindOfClass:NSClassFromString(@"DragBar")]));
        GCHECK(!MCTitlebarIsEmptyAt(w, NSMakePoint(x, NSMaxY(w.contentLayoutRect) - 6)));
        GCHECK(MCTitlebarIsEmptyAt(w, NSMakePoint(x, BarY(w))));
        s.c.editorHidden = NO;
        [s.c revealEditor];
        [s.c relayoutRightArea];
        GCHECK([HitAt(w, NSMakePoint(x, NSMaxY(w.contentLayoutRect) - 6)) isDescendantOf:s.c.tabStrip]);
    });

    MCGuiStep(@"Zoom: a double-click on the title zooms, a second zooms back", ^{
        Record(s, @"performZoom:", YES);
        Record(s, @"performMiniaturize:", NO);
        Record(s, @"_zoomFill:", NO);
        SetPreference(s, @"Maximize", nil);
        NSWindow *w = s.c.window;
        s.frameBefore = w.frame;
        const NSPoint title = [s.c.titleLabel convertPoint:NSMakePoint(NSMidX(s.c.titleLabel.bounds),
                                                                        NSMidY(s.c.titleLabel.bounds))
                                                   toView:nil];
        GCHECK(HitAt(w, title) == s.c.titleLabel);
        DoubleClick(w, title);
        GCHECK_EQ_STR(Calls(s), @"performZoom:");
        const NSRect zoomed = w.frame;
        MCGuiNote(@"the frame %@, zoomed %@", NSStringFromRect(s.frameBefore), NSStringFromRect(zoomed));
        if (!NSEqualRects(zoomed, s.frameBefore)) {
            DoubleClick(w, NSMakePoint(75, BarY(w)));
            GCHECK_EQ_STR(Calls(s), @"performZoom: performZoom:");
            GCHECK(NSEqualRects(w.frame, s.frameBefore));
            if (!NSEqualRects(w.frame, s.frameBefore))
                MCGuiNote(@"zoomed back to %@", NSStringFromRect(w.frame));
        } else {
            MCGuiNote(@"zoom left an offscreen window's frame as it was; the call is the check");
        }
        if (!NSEqualRects(w.frame, s.frameBefore)) [w setFrame:s.frameBefore display:NO];
        [s.c layoutContainer];
    });

    MCGuiStep(@"Minimize, Fill, Do Nothing, at the bar's ends and over the sidebar", ^{
        NSWindow *w = s.c.window;
        const CGFloat y = BarY(w), W = NSWidth(w.frame);
        [s.calls removeAllObjects];
        SetPreference(s, @"Minimize", nil);
        DoubleClick(w, NSMakePoint(W - 10, y));
        GCHECK_EQ_STR(Calls(s), @"performMiniaturize:");

        [s.calls removeAllObjects];
        SetPreference(s, @"Fill", nil);
        DoubleClick(w, NSMakePoint(NSWidth(s.c.sidebarHost.frame) / 2, y));
        NSString *fill = [w respondsToSelector:NSSelectorFromString(@"_zoomFill:")] ? @"_zoomFill:"
                                                                                     : @"performZoom:";
        GCHECK_EQ_STR(Calls(s), fill);
        if ([fill isEqualToString:@"performZoom:"] && !NSEqualRects(w.frame, s.frameBefore))
            [w setFrame:s.frameBefore display:NO];

        [s.calls removeAllObjects];
        SetPreference(s, @"None", nil);
        DoubleClick(w, NSMakePoint(W / 2, y));
        GCHECK_EQ_STR(Calls(s), @"");
    });

    MCGuiStep(@"a single click, a Control double-click and the tab strip's double-click do none", ^{
        NSWindow *w = s.c.window;
        const CGFloat y = BarY(w);
        [s.calls removeAllObjects];
        SetPreference(s, @"Maximize", nil);
        [w sendEvent:Press(w, NSMakePoint(NSWidth(w.frame) / 2, y), 1, 0)];
        // A Control-click is a right click: the title bar's path menu
        // (Open Parent Folder) answers it. Its menu would pop up and wait
        // for a choice no one makes offscreen, so the menu is asked for
        // here and none is given; what matters is that the double-click
        // went to it and not to the zoom.
        MCKeyboardWindow *kw = [w isKindOfClass:[MCKeyboardWindow class]] ? (MCKeyboardWindow *)w : nil;
        NSMenu *(^titleMenu)(NSEvent *) = kw.titleMenuForEvent;
        __block int menuAsked = 0;
        kw.titleMenuForEvent = ^NSMenu *(NSEvent *) { menuAsked++; return nil; };
        DoubleClick(w, NSMakePoint(NSWidth(w.frame) / 2, y), NSEventModifierFlagControl);
        kw.titleMenuForEvent = titleMenu;
        GCHECK(kw != nil);
        GCHECK(menuAsked >= 1);
        // The tab strip keeps its own double-click (it opens an untitled
        // tab on its empty part, keeps a preview tab on a tab).
        DoubleClick(w, NSMakePoint(NSWidth(s.c.sidebarHost.frame) + 300,
                                   NSMaxY(w.contentLayoutRect) - 6));
        GCHECK_EQ_STR(Calls(s), @"");
        if (!NSEqualRects(w.frame, s.frameBefore)) [w setFrame:s.frameBefore display:NO];
    });

    MCGuiStep(@"the system's title bar is AppKit's: mutible takes none of its double-clicks", ^{
        MCGuiSetSettings(@"lsp.enabled = false\n");
        NSWindow *w = s.c.window;
        GCHECK(!w.titlebarAppearsTransparent);
        [s.calls removeAllObjects];
        const CGFloat y = BarY(w);
        for (NSNumber *x in @[@75, @(NSWidth(w.frame) / 2), @(NSWidth(w.frame) - 10)])
            GCHECK(!MCTitlebarIsEmptyAt(w, NSMakePoint(x.doubleValue, y)));
        MCGuiNote(@"the system's bar at its middle lands on %@",
                  Describe(HitAt(w, NSMakePoint(NSWidth(w.frame) / 2, y))));
        PutBack(s);
        [[NSUserDefaults standardUserDefaults] setVolatileDomain:s.argumentDomain
                                                         forName:NSArgumentDomain];
        if (!NSEqualRects(w.frame, s.frameBefore)) [w setFrame:s.frameBefore display:NO];
        TerminalView *t = s.c.terminalPanel.activeTerminal;
        if (t) GCHECK([s.c.terminalPanel closeTerminal:t]);
        MCGuiSetKeyWindow(nil);
    });
}
