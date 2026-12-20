// BrowserDriver.h — browser.open-in.drive on the Mac: the browser
// browser.open-in names (Google Chrome, say) driven through its AppleScript
// dictionary, so each window's pages share one tab of their own (an
// agent's another), a page from a server on this Mac reloads there when
// its files change, and with browser.open-in.place = beside a window it
// opens sits beside mutible's. The core decides everything (WebDrive.h:
// which apps, the script text, the tabs, what a failure does); this runs
// the scripts with NSAppleScript on a serial queue of its own (a script
// waits while macOS asks the user whether mutible may control the app),
// reads a local page's HTML for what it loads, and watches the folders
// the core names with an FSEvents stream.
//
// MCBrowserOpenIn's sendOutside: hands it one address at a time while
// `drives:` says so; several at once (Open All in Tabs) open the plain
// way, each in a tab. A script refused or not understood leaves the
// address to `plain`, and says why through `note` once (WebDrive::Session).
// The GUI checks swizzle NSAppleScript in the harness, so no script
// reaches an app there.
#import <Cocoa/Cocoa.h>

@interface MCBrowserDriver : NSObject
+ (instancetype)shared;
// Whether the app with this bundle id is driven now (browser.open-in.drive,
// and driving not stopped for it by a refusal).
- (BOOL)drives:(NSString *)bundleId;
// Why driving the app stopped (refused, say), the first time it is asked
// after; nil otherwise. For a plain open's note.
- (NSString *)stoppedNote:(NSString *)bundleId label:(NSString *)label;
// `url` opened in the app through its dictionary for the window `window`
// whose folder is `workspace` (nil for none), as the user's page or, with
// `agent`, an agent's. `label` names the app in notes. On failure `plain`
// gets it, on the main thread, to open the plain way.
- (void)open:(NSURL *)url
         bundleId:(NSString *)bundleId
            label:(NSString *)label
            agent:(BOOL)agent
        workspace:(NSString *)workspace
           window:(NSWindow *)window
             note:(void (^)(NSString *note))note
            plain:(void (^)(void))plain;
// For the checks: the folders watched for the tabs' pages, the reloads
// sent, the tab kept for a folder (the user's, or the agent's), and every
// tab forgotten with driving tried again.
@property(nonatomic, readonly) NSArray<NSString *> *watchedFolders;
@property(nonatomic, readonly) NSUInteger reloads;
- (NSString *)tabForWorkspace:(NSString *)workspace agent:(BOOL)agent;
- (void)reset;
@end
