// TitlebarDoubleClick.mm — the title bar's double-click (TitlebarDoubleClick.h).
#import "TitlebarDoubleClick.h"

MCTitlebarAction MCTitlebarActionForPreference(id action, BOOL miniaturize) {
    if (![action isKindOfClass:NSString.class])
        return miniaturize ? MCTitlebarActionMinimize : MCTitlebarActionZoom;
    if ([action isEqualToString:@"Maximize"]) return MCTitlebarActionZoom;
    if ([action isEqualToString:@"Minimize"]) return MCTitlebarActionMinimize;
    if ([action isEqualToString:@"None"]) return MCTitlebarActionNone;
    // "Fill", and whatever else is written there: AppKit fills (macOS 27.2
    // filled for "Zoom", not a word System Settings writes).
    return MCTitlebarActionFill;
}

MCTitlebarAction MCTitlebarDoubleClickAction(void) {
    NSUserDefaults *d = [NSUserDefaults standardUserDefaults];
    return MCTitlebarActionForPreference([d objectForKey:@"AppleActionOnDoubleClick"],
                                         [d boolForKey:@"AppleMiniaturizeOnDoubleClick"]);
}

MCTitlebarAction MCTitlebarPerformDoubleClick(NSWindow *w) {
    const MCTitlebarAction action = MCTitlebarDoubleClickAction();
    switch (action) {
    case MCTitlebarActionZoom:
        [w performZoom:nil];
        break;
    case MCTitlebarActionFill: {
        // The Window menu's Fill (macOS 15 and later) is AppKit's
        // _zoomFill:, what its own title bar sends; before that, Zoom.
        SEL fill = NSSelectorFromString(@"_zoomFill:");
        if ([w respondsToSelector:fill])
            [NSApp sendAction:fill to:w from:nil];
        else
            [w performZoom:nil];
        break;
    }
    case MCTitlebarActionMinimize:
        [w performMiniaturize:nil];
        break;
    case MCTitlebarActionNone:
        break;
    }
    return action;
}

// A view a double-click leaves to the title bar: one a press there would
// drag the window by (what AppKit asks of the views under a transparent
// title bar; the tab strips, buttons and panes say NO), and no control
// other than a label.
static BOOL IsEmptyBar(NSView *v) {
    if (!v.mouseDownCanMoveWindow) return NO;
    if ([v isKindOfClass:NSControl.class]) {
        if (![v isKindOfClass:NSTextField.class]) return NO;
        NSTextField *f = (NSTextField *)v;
        if (f.editable || f.selectable) return NO;
    }
    return YES;
}

BOOL MCTitlebarIsEmptyAt(NSWindow *w, NSPoint p) {
    // AppKit's own title bar handles its double-click itself.
    if (!w.titlebarAppearsTransparent) return NO;
    if (!(w.styleMask & NSWindowStyleMaskTitled) || (w.styleMask & NSWindowStyleMaskFullScreen))
        return NO;
    const NSRect layout = w.contentLayoutRect;
    if (NSIsEmptyRect(layout) || p.y < NSMaxY(layout) || p.y > NSHeight(w.frame)) return NO;
    NSView *content = w.contentView;
    NSView *hit = [content.superview hitTest:p];
    // The traffic lights and anything else of AppKit's are not the content's.
    if (!hit || ![hit isDescendantOf:content]) return NO;
    return IsEmptyBar(hit);
}

@implementation MCTitlebarWindow
- (void)sendEvent:(NSEvent *)e {
    // The second press of a double-click, as AppKit's own title bar takes
    // it, before a view's mouseDown: (which could start a window drag that
    // swallows the release). A Control-click is a right click.
    if (e.type == NSEventTypeLeftMouseDown && e.clickCount == 2 &&
        !(e.modifierFlags & NSEventModifierFlagControl) &&
        MCTitlebarIsEmptyAt(self, e.locationInWindow)) {
        MCTitlebarPerformDoubleClick(self);
        return;
    }
    [super sendEvent:e];
}
@end
