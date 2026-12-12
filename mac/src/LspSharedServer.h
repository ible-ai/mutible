// LspSharedServer.h — a language server process that windows on folders
// of one repository share (MCLspSharedServer), and what a window hears of
// a server (MCLspEvents). For the Lsp files only.
//
// The core decides (LspClient.h, "shared servers"): which servers may be
// shared and the key windows share under (Lsp::shareKey: the repository's
// common git dir, the resolved command, the folder's TypeScript, the
// options and settings, the folder's answer about its own tools where the
// server may run them), which windows a message about a file is for
// (Lsp::membersForFile), and when a background window's automatic work
// goes (Lsp::FrontFirst). This file holds the process for its windows:
// the client's callbacks are set once, here, and each is handed to the
// window or windows it concerns.
#import <Cocoa/Cocoa.h>
#include "LspClient.h"
#include <functional>
#include <string>
#include <vector>

@class MCLspServer;

// What a window hears of one server, and what the shared server asks of
// it. A server of the window's own gets these as its client's callbacks
// (MCLspApplyEvents); a shared one calls them per window.
struct MCLspEvents {
    std::function<void()> ready;
    std::function<void(const std::string &message)> initializeFailed;
    std::function<void(const std::string &uri, const std::vector<Lsp::Diagnostic> &)> diagnostics;
    std::function<void(int type, const std::string &message)> showMessage;
    std::function<void(const Json &params, Lsp::Client::ApplyEditReply reply)> applyEdit;
    std::function<void()> watchersChanged, inlayHintRefresh, semanticTokensRefresh, progress;
    std::function<void(MCLspServer *server)> exited;
    std::function<void()> restart;   // restartAll: the window's entry starts again
    // Another window joined or left: how many share it, which the status
    // bar and the popover say, has changed.
    std::function<void()> membersChanged;
    // Asked by a shared server: whether the window has the document open
    // on it, whether one of its edits (a rename, a quick fix's command) is
    // going in, and its window.
    std::function<bool(const std::string &uri)> holds;
    std::function<bool()> editInFlight;
    std::function<NSWindow *()> window;
};

// A server of the window's own: the events as its client's callbacks.
void MCLspApplyEvents(MCLspServer *server, const MCLspEvents &events);

@interface MCLspSharedServer : NSObject
@property(nonatomic, readonly, copy) NSString *shareKey;
@property(nonatomic, readonly) MCLspServer *server;
// How many windows use it.
@property(nonatomic, readonly) NSUInteger memberCount;

// The shared server `server` is, or nil (a window's own).
+ (instancetype)forServer:(MCLspServer *)server;
// One running under `key` that a window on `root` (resolved) may join, or
// nil. Never one a window on the same folder uses.
+ (instancetype)joinableWithKey:(NSString *)key root:(NSString *)root;
// Every shared server running (tests).
+ (NSArray<MCLspSharedServer *> *)all;

// A new server, started by the window that will be its first member;
// `rule` is its row of Lsp::shareableServers.
- (instancetype)initWithKey:(NSString *)key server:(MCLspServer *)server
                       rule:(const Lsp::ShareableServer *)rule;
// A window joins (or, again, has its events replaced): its folder is added
// as a workspace folder, and a server already running is ready for it on
// the next turn of the run loop.
- (void)addMember:(id)member root:(NSString *)root events:(const MCLspEvents &)events;
// A window leaves (its documents already closed on the server): its folder
// is removed, and the process stops when it was the last. YES when it
// stopped.
- (BOOL)removeMember:(id)member;
// Restart for every window using it: no window joins it from now on, and
// each window's `restart` event starts its entry again (the first makes a
// new shared server, the others join it; the last to leave stops this one).
- (void)restartAll;
@property(nonatomic, readonly) BOOL closed;
- (BOOL)hasMember:(id)member;
// Another window has `uri` open on it.
- (BOOL)uri:(const std::string &)uri heldByOtherThan:(id)member;

// The window in front first (Lsp::FrontFirst). The front is the member
// whose window is key (else main), or none.
- (void)memberUsed:(id)member;
- (double)holdFor:(id)member request:(BOOL)request;
- (void)memberSent:(id)member;
@end
