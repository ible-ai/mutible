// BrowserOpenIn.h — browser.open-in on the Mac: the one place a web
// address mutible opens is sent to another browser application (a
// centrally managed Google Chrome, say) instead of the browser pane. The
// core says which addresses go (WebOpenIn.h has the rule); this finds the
// app and hands them to it with NSWorkspace. Every caller that would put
// an address in the pane asks here first and gives the pane only what
// comes back:
//
//   - EditorController's openWebAddressFromTerminal: (terminal and
//     Markdown links, the Processes panel's localhost pages, BROWSER's
//     `mutible open-url`), showWebAddresses:focusPage: and
//     openBookmarkFromMenu: (bookmarks from the tree, Finder, the menus,
//     Open All in Browser Tabs), openSessionAddress: and Show Session in
//     Browser (the session's web page);
//   - AppDelegate's openWebAddressesInBrowserWindow: (`mutible
//     https://...`, Finder's bookmarks), which then makes no window;
//   - the `browse` control command (an agent's page);
//   - BrowserView itself: an address typed in its bar, its bookmark
//     menus, and a link followed in one of its pages
//     (decidePolicyForNavigationAction:, which also refuses any other
//     remote navigation there while an app is named).
//
// An app that cannot be found leaves every address to the pane, and
// `note` says so. Opening is asynchronous; an app that fails to open one
// is said through `note` too, later, on the main thread. A browser of the
// Chromium family is driven through its AppleScript dictionary
// (browser.open-in.drive, BrowserDriver.h): one tab per window, reused and
// reloaded; refused, it is opened as any other app is.
#import <Cocoa/Cocoa.h>

typedef NS_ENUM(NSInteger, MCWebFrom) {
    MCWebFromOutside,   // the user, from anywhere but the pane (WebOpenIn::From::Outside)
    MCWebFromAgent,     // an agent's `mutible browse`
    MCWebFromPane,      // the pane: its address bar, a link followed in a page
};

@interface MCBrowserOpenIn : NSObject
// Of `urls`, those the pane is to take; the others went to the app (or,
// when the app is missing, none did and `note` was told). `workspace` (the
// window's folder) and `window` are the window that asked, nil for none:
// a browser driven by AppleScript (BrowserDriver.h) keeps a tab for each
// folder and may place its window beside `window`.
+ (NSArray<NSString *> *)sendOutside:(NSArray<NSString *> *)urls
                                from:(MCWebFrom)from
                           workspace:(NSString *)workspace
                              window:(NSWindow *)window
                                note:(void (^)(NSString *note))note;
// The same with no window: `mutible https://...` from outside.
+ (NSArray<NSString *> *)sendOutside:(NSArray<NSString *> *)urls
                                from:(MCWebFrom)from
                                note:(void (^)(NSString *note))note;
// Whether `url` would go to the app, without looking the app up.
+ (BOOL)goesOutside:(NSString *)url from:(MCWebFrom)from;
// Whether the setting names an app at all.
+ (BOOL)namesApp;
// The app as notes name it ("Google Chrome"); nil while the pane takes
// everything.
+ (NSString *)appLabel;
// Where the app is, looked up now: by bundle id, by name in the
// Applications folders and then as a browser this knows, by path, or the
// default browser's; nil when not found or while the pane takes
// everything.
+ (NSURL *)appURL;
@end
