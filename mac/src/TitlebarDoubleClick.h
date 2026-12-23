// TitlebarDoubleClick.h — a double-click on an empty part of mutible's
// own title bar does what System Settings > Desktop & Dock > "Double-click
// a window's title bar to" says: Zoom, Fill, Minimize, or nothing.
//
// AppKit does this itself only for a title bar it draws: with
// titlebarAppearsTransparent (mutible's custom title bar, any titlebar.*
// key or a see-through window) the click lands on the content view's
// titlebarView and titleLabel, and AppKit's own double-click recognizer
// (on the window's frame view) declines to start, so nothing happened.
// MCTitlebarWindow catches the double-click in sendEvent:, before any view
// sees it, when it lands on an empty part of the bar: a view that lets a
// press drag the window (mouseDownCanMoveWindow), not a control, though
// a plain label (the title) counts as empty. A tab, button or field keeps
// its own double-click. The system's own title bar is left to AppKit.
#import <Cocoa/Cocoa.h>
#import "Browser.h"   // MCKeyboardWindow

typedef NS_ENUM(NSInteger, MCTitlebarAction) {
    MCTitlebarActionNone,       // "Do Nothing"
    MCTitlebarActionZoom,       // "Zoom": performZoom:, and back
    MCTitlebarActionFill,       // "Fill" (macOS 15 and later): the Window menu's Fill
    MCTitlebarActionMinimize,   // "Minimize": performMiniaturize:
};

// The action for the system's preference as AppKit reads it:
// AppleActionOnDoubleClick ("Maximize" is Zoom, "Minimize", "None", "Fill";
// AppKit fills for any other word), else the older
// AppleMiniaturizeOnDoubleClick. AppKit registers "Maximize" as the
// default, so a Mac where the key was never set zooms (macOS 27.2).
MCTitlebarAction MCTitlebarActionForPreference(id actionOnDoubleClick, BOOL miniaturizeOnDoubleClick);

// The action the user's defaults ask for now.
MCTitlebarAction MCTitlebarDoubleClickAction(void);

// Does the action for the user's preference on the window; returns it.
MCTitlebarAction MCTitlebarPerformDoubleClick(NSWindow *window);

// YES when a double-click at this point of the window (window coordinates)
// is on an empty part of a title bar mutible draws: the window's title bar
// is transparent, the point is above contentLayoutRect, and the view the
// window's hit test finds there is the content's and empty, as above.
BOOL MCTitlebarIsEmptyAt(NSWindow *window, NSPoint inWindow);

// The editor's window: MCKeyboardWindow, plus the double-click above.
@interface MCTitlebarWindow : MCKeyboardWindow
@end
