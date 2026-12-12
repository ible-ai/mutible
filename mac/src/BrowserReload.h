// BrowserReload.h — the browser pane's pages follow their files: a page an
// agent regenerates shows its new version without a manual reload (round
// 13, task 10). PageReload.h decides which pages and which changes; this
// watches the folders it names (an FSEvents stream with file events, made
// only while a live page has any) and reloads a page whose files changed,
// from the origin, where it was scrolled, without taking the keyboard.
//
// Which files a page loaded is read from the page (its Resource Timing
// entries, in a world of the client's own) once it has loaded, for the
// folders to watch, and again when a change comes, so a data file it
// fetched after loading counts too. The agent page is not
// followed: an agent reloads its own (`mutible browse`).
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>

@interface MCBrowserReload : NSObject
// `pages`: the user's live pages (the agent's left out); `root`: the
// window's folder (nil without one), for pages on this Mac's own server.
- (instancetype)initWithPages:(NSArray<WKWebView *> * (^)(void))pages
                         root:(NSString * (^)(void))root;
// A page committed, went live or was let go: the folders watched follow.
- (void)pagesChanged;
// A page finished loading: after a reload of ours, its place goes back.
- (void)pageFinished:(WKWebView *)web;
- (void)stop;
// For the checks: the pages reloaded so far, and the folders watched now.
@property(nonatomic, readonly) NSUInteger reloads;
@property(nonatomic, readonly) NSArray<NSString *> *watchedFolders;
@end
