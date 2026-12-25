// main.mm — application bootstrap and menu bar. Objective-C++.
#import <Cocoa/Cocoa.h>
#import "EditorController.h"
#import "GraphvizPage.h"
#import "SessionBrowser.h"
#import "SessionLink.h"
#import "SessionStore.h"
#import "Lsp.h"
#import "LoginPath.h"
#import "Demo.h"
#import "Bench.h"
#import "Appearance.h"
#import "AppSettings.h"
#import "Bookmarks.h"
#import "TerminalPanel.h"
#import "TreeDetails.h"
#import "FileTree.h"   // gShowHidden, for Show Hidden Files' checkmark
#import "ChangePanel.h"
#import "ConversationPane.h"   // MCConversationValidateMenuItem
#import "PalettePanel.h"
#import "ThemePickerPanel.h"
#import "BackupStore.h"
#import "EditorFont.h"
#import "IdeLinkServer.h"
#import "LspInlayHints.h"
#import "FormatOnSave.h"
#import "ControlServer.h"
#import "Keymap.h"
#import "TerminalAttention.h"
#import "AntigravityHooksOffer.h"
#import "ClaudeHooksOffer.h"
#import "RecentFolders.h"
#import "Migration.h"
#import "RemoteConnect.h"
#import "RemoteFileCache.h"
#import "ScratchStore.h"
#import "DockTile.h"
#include "DockItems.h"
#include "ProcessEnv.h"
#include "ProjectRoot.h"
#include "Rename.h"

@interface AppDelegate : NSObject <NSApplicationDelegate, MCRestarting, MCControlAppHost,
                                   MCPaneWindowAppHost>
@property(nonatomic, strong) NSMutableArray<EditorController *> *controllers;
@property(nonatomic, strong) id keyMonitor;
// Request a Change's restart, between the question and the quit: the app
// to open, and what it reopens (see restartIntoApp:).
@property(nonatomic, copy) NSString *restartApp;
@property(nonatomic, copy) NSDictionary *restartRecord;
@end

// Command and the period key, nothing else held (Quick Fix, or cancel).
static BOOL MCIsCommandPeriod(NSEvent *e) {
    NSEventModifierFlags m = e.modifierFlags &
        (NSEventModifierFlagCommand | NSEventModifierFlagShift |
         NSEventModifierFlagOption | NSEventModifierFlagControl);
    return m == NSEventModifierFlagCommand &&
           [e.charactersIgnoringModifiers isEqualToString:@"."];
}

// The Dock's Open Folder… asks this instead of showing the folder picker
// when set (the GUI checks).
NSURL * (^MCDockFolderChooser)(void) = nil;

@implementation AppDelegate

// Set up before any window can open: when Finder launches Mutible to open
// something, application:openURLs: arrives before didFinishLaunching.
- (void)applicationWillFinishLaunching:(NSNotification *)note {
    self.controllers = [NSMutableArray array];
    // The login shell's PATH, asked off the main thread while the windows
    // open: started from the Dock, mutible has only launchd's short PATH,
    // and a server a shell profile puts on PATH is found once it answers
    // (LoginPath.h).
    MCLoginPathStart();
    [EditorController loadShowHiddenFiles];   // before any window lists its tree

    // Keep each window independent. Otherwise macOS auto-merges them into
    // native tabs, and Cmd+W closes the whole tab group instead of one window.
    [NSWindow setAllowsAutomaticWindowTabbing:NO];

    // Drop a controller when its window closes so it can be released.
    [[NSNotificationCenter defaultCenter]
        addObserver:self
           selector:@selector(windowClosing:)
               name:NSWindowWillCloseNotification
             object:nil];

    // Keys that would not reach their menu item by themselves, or not first:
    // which ones and why are in Keymap.h (Ctrl+` and Ctrl+Shift+` for the
    // terminal, Shift+Option+F and the F keys in the editor, a tour's
    // Option+] and Option+[, Cmd+keypad 0, the Menu key, Ctrl+G for a
    // program on the terminal's grid). They follow keys.conf like the menus.
    // Everything else is a normal menu key, which works in every pane.
    self.keyMonitor = [NSEvent addLocalMonitorForEventsMatchingMask:NSEventMaskKeyDown
                                          handler:^NSEvent *(NSEvent *e) {
        // Cmd+. is Quick Fix in the editor and cancel everywhere else (a
        // find field, the terminal, a sheet). In the editor the menu gets
        // it; elsewhere the event goes where it went before the menu had
        // the key: the window's own key equivalents (a sheet's Cancel),
        // then the first responder, whose key bindings make Cmd+. the
        // cancelOperation: that Esc also sends.
        if (MCIsCommandPeriod(e) && e.window && !NSApp.modalWindow && MCKeymapEventIsBound(e)) {
            NSResponder *fr = e.window.firstResponder;
            if ([self controllerForWindow:e.window] && [fr isKindOfClass:[CodeTextView class]] &&
                ((NSTextView *)fr).editable) {
                if ([NSApp.mainMenu performKeyEquivalent:e]) return nil;
                return e;
            }
            if (![e.window performKeyEquivalent:e]) [fr keyDown:e];
            return nil;
        }
        EditorController *owner = [self controllerForWindow:e.window];
        // Find in Folder and TODOs: only the Global keys (Ctrl+`), which no
        // menu matches; the window and the menus have the rest.
        if (!owner) return [self ownerOfWindow:e.window] && MCKeymapHandleGlobalKeyDown(e) ? nil : e;
        // The shortcut hints' search box takes typing while they show,
        // before any command or view sees it (HintsSearchBox.h).
        if ([owner hintsPanelTakesKeyDown:e]) return nil;
        // The Graphviz picture's own keys (Delete, Return, Tab, Esc on what
        // is selected in it) while it has the keyboard (GraphvizPage.h).
        if (MCGraphvizPageTakesKeyDown(e)) return nil;
        return MCKeymapHandleKeyDown(e) ? nil : e;
    }];

    // The control channel (`mutible open`, `state`, ...; ControlServer.h).
    MCControlServerStart(self);

    // A Dock item picked in the Dock tile plug-in's menu while this copy
    // was already running (DockTile.h); a launch for one comes as
    // `--dock-item` (applicationDidFinishLaunching:).
    [[NSDistributedNotificationCenter defaultCenter]
        addObserver:self selector:@selector(dockItemNotified:) name:MCDockItemNotification
             object:nil suspensionBehavior:NSNotificationSuspensionBehaviorDeliverImmediately];
}

// The plug-in's notification, taken only when it names this bundle: a
// second copy of mutible running beside this one has its own plug-in.
- (void)dockItemNotified:(NSNotification *)note {
    NSString *path = [note.object isKindOfClass:[NSString class]] ? note.object : nil;
    NSString *mine = [NSBundle mainBundle].bundleURL.URLByResolvingSymlinksInPath.path;
    if (!path.length || ![[NSURL fileURLWithPath:path].URLByResolvingSymlinksInPath.path isEqualToString:mine])
        return;
    id item = note.userInfo[MCDockItemKey];
    if ([item isKindOfClass:[NSString class]]) [self openDockItem:item];
}

// One of the Dock icon's items (src/DockItems.h) by its id, as its menu
// item would: NO for an id this copy lacks.
- (BOOL)openDockItem:(NSString *)item {
    SEL action = MCDockItemAction(item);
    if (!action) return NO;
    return [NSApp sendAction:action to:self from:nil];
}

- (void)applicationDidFinishLaunching:(NSNotification *)note {
    // The copies windows over SSH showed in viewers, left by a process that
    // ended without closing them (RemoteFileCache.h).
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ [MCRemoteFileCache removeLeftovers]; });
    // The Dock's recent folders, for a first launch of a mutible that keeps
    // them (RecentFolders.h).
    dispatch_async(dispatch_get_main_queue(), ^{ MCSeedDockRecentFolders(); });
    // After whichever windows this launch opens: folders whose unsaved
    // buffers outlived a crash get theirs (BackupStore).
    dispatch_async(dispatch_get_main_queue(), ^{ [self reopenFoldersWithBackups]; });
    // Then the temporary workspaces left empty by windows that did not
    // close (a quit, a crash), now that the windows back hold theirs.
    dispatch_async(dispatch_get_main_queue(), ^{ MCScratchRemoveLeftovers(); });
    NSArray *args = [[NSProcessInfo processInfo] arguments];
    // Started by the Dock tile plug-in for one of the Dock icon's items
    // (`--dock-item terminal`, DockTile.h): that item's window, and only
    // the windows with unsaved changes behind it, whatever window.on-launch
    // says (Scratch::planLaunch). Its arguments are never paths; an id this
    // copy lacks is a launch with nothing named.
    std::string dockItem;
    std::vector<std::string> named;
    for (NSUInteger i = 1; i < args.count; i++) named.push_back([args[i] UTF8String] ?: "");
    const BOOL nothingNamed = named.empty() || DockItems::fromArguments(named, &dockItem);
    // Started by Request a Change's restart: the windows that were open, and
    // the conversation with Claude where it was.
    NSDictionary *restart = MCTakeRestartRecord();
    if (restart && nothingNamed && dockItem.empty() &&
        self.controllers.count == 0 && MCRemoteConnect.pending.count == 0 && [self reopenAfterRestart:restart]) {
        if (!MCBenchActive()) [NSApp activateIgnoringOtherApps:YES];
        return;
    }
    if (!dockItem.empty()) {
        [self openWindowsForLaunchWithDockItem:@(dockItem.c_str())];
        return;   // the item's action brings mutible forward
    }
    // Open what the command line names, else the cwd. A directory becomes the
    // tree's root; a file opens in the editor with the tree rooted at the
    // folder holding it, so its neighbours are still listed. A path that does
    // not exist roots the tree at its parent when that exists, so a mistyped
    // filename still lands in the right folder.
    // Launched by Finder or the Dock to open something: those windows are
    // already open, and the cwd (/ for such a launch) would only add another.
    if (nothingNamed && (self.controllers.count > 0 || MCRemoteConnect.pending.count > 0)) {
        if (!MCBenchActive()) [NSApp activateIgnoringOtherApps:YES];
        return;
    }
    // Launched with nothing to open (the Dock, Finder, `open -a`, the
    // reopening after a `brew upgrade`): what window.on-launch says, a new
    // temporary workspace (the default), every window open when mutible
    // last quit, as it was (restore, VS Code's window.restoreWindows
    // "all"), or the one in front then (last); windows with unsaved
    // changes come back whichever it is (openWindowsForLaunch). With
    // nothing to bring back under restore or last, the cwd, or an empty
    // window when the cwd is / (openWindowForLaunchIn:).
    if (nothingNamed && [self openWindowsForLaunch]) {
        if (!MCBenchActive()) [NSApp activateIgnoringOtherApps:YES];
        return;
    }
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *root = fm.currentDirectoryPath;
    NSString *file = nil;
    if (!nothingNamed) {
        NSString *arg = [args[1] stringByExpandingTildeInPath];
        if (![arg hasPrefix:@"/"])
            arg = [root stringByAppendingPathComponent:arg];
        // Resolved so the root and the file agree on one spelling (/tmp vs
        // /private/tmp), which revealPath: needs to walk from one to the other.
        arg = [arg stringByResolvingSymlinksInPath];
        BOOL dir = NO;
        if ([fm fileExistsAtPath:arg isDirectory:&dir]) {
            if (dir) root = arg;
            else { root = arg.stringByDeletingLastPathComponent; file = arg; }
        } else {
            NSString *parent = arg.stringByDeletingLastPathComponent;
            if ([fm fileExistsAtPath:parent isDirectory:&dir] && dir) root = parent;
            fprintf(stderr, "mutible: %s: no such file or directory\n",
                    [args[1] UTF8String]);
        }
    }
    EditorController *c = nothingNamed ? [self openWindowForLaunchIn:root]
                                       : [self openWindowAtPath:root];
    // The file named gets the keyboard, not the tree beside it.
    if (file && [c showFile:file]) [c focusActiveDocument];
    // A benchmark runs in the background, so it never takes the keyboard.
    if (!MCBenchActive()) [NSApp activateIgnoringOtherApps:YES];
    MCDemoStart(c);   // no-op unless MUTIBLE_DEMO is set (make demos)
    MCBenchStart(c);  // no-op unless MUTIBLE_BENCH is set (make membench-mac)
}

// A launch that names nothing and brings nothing back: a window on the
// working folder (the binary run in a folder, `make run`), but never on /,
// which is the working folder of every launch from the Dock, Finder or
// `open` (launchd's). Until 2026-12-12 a first launch from the Dock opened
// a window on / (round 13's dry runs: the tree listed the disk's top, new
// terminals and the inline agent's hand-off to Claude Code started there,
// and the window watched the whole disk); it is the empty window New
// Window opens now, ready for Open Folder.
- (EditorController *)openWindowForLaunchIn:(NSString *)cwd {
    if (!cwd.length || [cwd.stringByStandardizingPath isEqualToString:@"/"]) return [self openEmptyWindow];
    return [self openWindowAtPath:cwd];
}

// A click on the Dock icon with no window on screen: AppKit's own answer
// brings back a minimized window; with none at all (mutible quits with its
// last window, so only while a launch is still opening its first), an
// empty window, never nothing.
- (BOOL)applicationShouldHandleReopen:(NSApplication *)sender hasVisibleWindows:(BOOL)visible {
    (void)sender;
    if (visible || self.controllers.count) return YES;
    [self openEmptyWindow];
    [NSApp activateIgnoringOtherApps:YES];
    return NO;
}

// The windows open when mutible last quit (EditorController's
// saveOpenWindows), each as it was, the front one in front; nil when there
// were none to bring back.
- (EditorController *)restoreOpenWindows {
    EditorController *front = nil;
    // Opened back to front, so the first ends up in front.
    for (NSDictionary *w in [EditorController windowsToRestore].reverseObjectEnumerator)
        front = [self openStoredWindow:w];
    [front.window makeKeyAndOrderFront:nil];
    return front;
}

// One window of the record (EditorController's windowsToRestore and
// windowsForLaunchNewScratch:dockItem:): a window of one pane (the Dock
// menu's) comes back as what it was, any other on its folder.
- (EditorController *)openStoredWindow:(NSDictionary *)w {
    const MCPaneWindowKind pane = MCPaneWindowKindNamed(w[@"pane"]);
    return pane != MCPaneWindowNone ? [self openPaneWindow:pane restoring:w[@"record"]]
                                    : [self openWindowAtPath:w[@"root"] restoring:w[@"record"]];
}

// What a launch with nothing to open brings up (window.on-launch,
// EditorController's windowsForLaunchNewScratch:): the windows to bring
// back, opened back to front, then a new temporary workspace in front of
// them when the plan says so; nil when there is nothing at all. Request a
// Change's restart brings back every window (restoreOpenWindows).
- (EditorController *)openWindowsForLaunch {
    BOOL newScratch = NO;
    NSArray<NSDictionary *> *windows = [EditorController windowsForLaunchNewScratch:&newScratch
                                                                           dockItem:nil];
    EditorController *front = nil;
    for (NSDictionary *w in windows.reverseObjectEnumerator) front = [self openStoredWindow:w];
    if (newScratch) front = [self openScratchWindow] ?: front;
    [front.window makeKeyAndOrderFront:nil];
    return front;
}

// A launch the Dock tile plug-in started for one of the Dock icon's items
// (`--dock-item`): the windows with unsaved changes, back to front, then
// the item's window in front of them, as its menu item opens it.
- (void)openWindowsForLaunchWithDockItem:(NSString *)item {
    BOOL newScratch = NO;
    NSArray<NSDictionary *> *windows = [EditorController windowsForLaunchNewScratch:&newScratch
                                                                           dockItem:item];
    for (NSDictionary *w in windows.reverseObjectEnumerator) [self openStoredWindow:w];
    if (![self openDockItem:item] && !self.controllers.count) [self openEmptyWindow];
}

// A window on a new temporary workspace (EditorController+Scratch.mm); nil
// when the folder could not be made.
- (EditorController *)openScratchWindow {
    NSString *folder = MCScratchMakeWorkspace();
    return folder ? [self openWindowAtPath:folder restoring:nil] : nil;
}

// File > Open Temporary Workspace…: the window in front's pick list, or
// with no window a new one at once.
- (void)openTemporaryWorkspace:(id)sender {
    EditorController *c = [self current];
    if (c) {
        [c openTemporaryWorkspace:sender];
        return;
    }
    [[self openScratchWindow].window makeKeyAndOrderFront:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

// A window for every folder with backups that no window holds (a crash in a
// window on another folder than this launch's), behind the windows this
// launch opened.
- (void)reopenFoldersWithBackups {
    MCBackupStore *store = [MCBackupStore shared];
    if (!store) return;
    NSMutableArray<NSString *> *open = [NSMutableArray array];
    for (EditorController *c in self.controllers)
        if (c.rootPath && !c.hasNoFolder) [open addObject:c.rootPath.stringByResolvingSymlinksInPath];
    NSWindow *front = self.controllers.lastObject.window;
    BOOL opened = NO;
    for (NSString *root in [store foldersToReopenExcept:open]) {
        BOOL dir = NO;
        if (![[NSFileManager defaultManager] fileExistsAtPath:root isDirectory:&dir] || !dir)
            continue;   // its backups wait, and go after 30 days
        [self openWindowAtPath:root];
        opened = YES;
    }
    if (opened && front) [front makeKeyAndOrderFront:nil];
}

- (BOOL)applicationShouldTerminateAfterLastWindowClosed:(NSApplication *)a {
    return YES;
}

// Quitting (Cmd+Q, the Dock, logout or restart) keeps every window's
// unsaved changes for the next launch without asking (files.hot-exit =
// on-exit, the owner's decision of 2026-11-18, VS Code's hotExit onExit):
// each window writes its unsaved buffers to the backups now, on this
// thread, and they come back unsaved with the window. A window whose
// backups cannot all be written, or every window with files.hot-exit = off,
// asks about its unsaved tabs as closing it would; windows are not closed
// on the way out, so nothing else would.
- (NSApplicationTerminateReply)applicationShouldTerminate:(NSApplication *)app {
    const BOOL restarting = self.restartApp != nil;
    NSApplicationTerminateReply reply = [self confirmQuitRestarting:restarting];
    if (reply == NSTerminateCancel) {
        self.restartApp = nil;
        self.restartRecord = nil;
        // Nothing was let go: what each window kept for the next launch is
        // its unsaved work again, whose backups go as a later answer says.
        for (EditorController *c in self.controllers) [c quitWasCancelled];
    }
    return reply;
}

- (NSApplicationTerminateReply)confirmQuitRestarting:(BOOL)restarting {
    // One question for every command still running in any window's
    // terminals, before the unsaved files. Claude's terminal is not asked
    // about on a restart: the new build continues the conversation.
    NSMutableArray<NSString *> *running = [NSMutableArray array];
    for (EditorController *c in self.controllers)
        [running addObjectsFromArray:restarting ? [c runningTerminalCommandsExceptChange]
                                                : [c runningTerminalCommands]];
    if (!MCConfirmClosingRunning(running, restarting ? @"Restart mutible?" : @"Quit Mutible?",
                                 restarting ? @"Restart" : @"Quit"))
        return NSTerminateCancel;
    const BOOL hotExit = [AppSettings shared].settings.hotExit() == Settings::HotExit::OnExit;
    for (EditorController *c in [self.controllers copy]) {
        [c commitPageEdit];   // a page edit still open is asked about too, not dropped
        if (!c.hasUnsavedChanges) continue;
        if ((restarting || hotExit) && [c keepUnsavedTabsForNextLaunch]) continue;   // they come back
        [c.window makeKeyAndOrderFront:nil];
        if (![c confirmCloseAllTabsClosing:YES]) return NSTerminateCancel;
    }
    return NSTerminateNow;
}

// Language servers are child processes; none may outlive the app.
- (void)applicationWillTerminate:(NSNotification *)note {
    // Every window's session as it is now: the browser's page moves without
    // anything else saving it.
    for (EditorController *c in self.controllers) [c saveSession];
    // A folder's headless session host keeps each window's documents and
    // terminals for the next launch (but what Don't Save dropped), and is
    // let go of; it runs on until its own lifetime ends.
    for (EditorController *c in self.controllers) [c detachFromSessionHost];
    MCSession::detachAll();
    // And every window as it is, for the next launch to bring back.
    [EditorController saveOpenWindows];
    MCSessionsFlush();   // sessions.json written before the process goes
    MCControlServerStop();
    MCLspTerminateAllServers();
    if (self.restartApp) {
        MCSaveRestartRecord(self.restartRecord ?: @{});
        MCLaunchAfterExit(self.restartApp);
    }
}

// ------------------------------------------------ restarting into a build
// Request a Change's Restart button. The questions quitting asks come first
// (Cancel at any of them leaves everything as it was); then each window's
// folder is written down for the next launch (their tabs come back with the
// folders' sessions), and a detached shell opens the new build once this
// process has gone.
- (void)restartIntoApp:(NSString *)appPath resumingIn:(id)controller
                source:(NSString *)source command:(NSString *)command {
    if (![[NSFileManager defaultManager] fileExistsAtPath:appPath]) { NSBeep(); return; }
    NSMutableArray *windows = [NSMutableArray array];
    // The window asking first, so it comes back in front.
    NSMutableArray<EditorController *> *order = [self.controllers mutableCopy];
    if ([order containsObject:controller]) {
        [order removeObject:controller];
        [order insertObject:controller atIndex:0];
    }
    for (EditorController *c in order) {
        if (!c.rootPath || c.hasNoFolder) continue;
        [windows addObject:@{@"root": c.rootPath, @"resume": @(c == controller)}];
    }
    self.restartRecord = @{@"windows": windows, @"source": source ?: @"",
                           @"command": command ?: @""};
    self.restartApp = appPath;
    [NSApp terminate:nil];
    // Still here: a question was cancelled (applicationShouldTerminate
    // cleared the restart).
}

- (BOOL)reopenAfterRestart:(NSDictionary *)record {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *source = [record[@"source"] isKindOfClass:NSString.class] ? record[@"source"] : nil;
    NSString *command = [record[@"command"] isKindOfClass:NSString.class] ? record[@"command"] : nil;
    EditorController *front = nil, *resume = nil;
    NSArray *windows = [record[@"windows"] isKindOfClass:NSArray.class] ? record[@"windows"] : @[];
    // Every window as it was, which quitting wrote down just before (frames,
    // tabs with their places, panels, terminals, the tree), then the
    // conversation with Claude in the window that asked for the restart.
    if ((front = [self restoreOpenWindows])) {
        NSString *resumeRoot = nil;
        for (NSDictionary *w in windows)
            if ([w isKindOfClass:NSDictionary.class] && [w[@"resume"] boolValue] &&
                [w[@"root"] isKindOfClass:NSString.class])
                resumeRoot = w[@"root"];
        for (EditorController *c in self.controllers)
            if (resumeRoot && [c.rootPath isEqualToString:resumeRoot] && !resume) resume = c;
        if (resume && source.length) [resume resumeChangeWithSource:source command:command];
        return YES;
    }
    // Opened back to front, so the first ends up in front.
    for (NSDictionary *w in windows.reverseObjectEnumerator) {
        if (![w isKindOfClass:NSDictionary.class]) continue;
        NSString *root = w[@"root"];
        BOOL dir = NO;
        if (![root isKindOfClass:NSString.class] ||
            ![fm fileExistsAtPath:root isDirectory:&dir] || !dir)
            continue;
        EditorController *c = [self openWindowAtPath:root];
        front = c;
        if ([w[@"resume"] boolValue]) resume = c;
    }
    if (!front) return NO;
    [front.window makeKeyAndOrderFront:nil];
    if (resume && source.length) [resume resumeChangeWithSource:source command:command];
    return YES;
}

// ------------------------------------------- opening from Finder and the Dock
// `mutible -r` cannot say "reuse the window" through Launch Services, which
// only passes paths, so it writes its request to a file in
// $TMPDIR/Mutible-open and opens that: "mutible-open-1", "reuse", then the
// paths, each ended by a NUL. Only files in that folder of this user's own
// temporary folder are read, and each is deleted once read.
// A request may instead be "web" and web addresses (`mutible
// https://...`), which go to `web`, the browser window's; or "ssh" and
// ssh:// addresses (`mutible ssh://host/path`, stage 8), which go to
// `remote`, each a window on that machine's host.
static NSArray<NSString *> *MCTakeOpenRequest(NSURL *url, BOOL *reuse,
                                              NSMutableArray<NSString *> *web,
                                              NSMutableArray<NSString *> *remote) {
    if (!url.isFileURL || ![url.pathExtension isEqualToString:@"mutible-open"]) return nil;
    NSString *dir = [NSTemporaryDirectory() stringByAppendingPathComponent:@"Mutible-open"]
                        .stringByResolvingSymlinksInPath;
    NSString *path = url.path.stringByResolvingSymlinksInPath;
    if (![path.stringByDeletingLastPathComponent isEqualToString:dir]) return nil;
    NSData *data = [NSData dataWithContentsOfFile:path];
    [[NSFileManager defaultManager] removeItemAtPath:path error:nil];
    NSString *text = data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
    const unichar nul = 0;
    NSArray<NSString *> *fields =
        [text componentsSeparatedByString:[NSString stringWithCharacters:&nul length:1]];
    if (fields.count < 2 || ![fields[0] isEqualToString:@"mutible-open-1"]) return @[];
    if ([fields[1] isEqualToString:@"web"]) {
        for (NSUInteger i = 2; i < fields.count; i++)
            if (MCIsWebAddress(fields[i])) [web addObject:fields[i]];
        return @[];
    }
    if ([fields[1] isEqualToString:@"ssh"]) {
        for (NSUInteger i = 2; i < fields.count; i++)
            if ([fields[i].lowercaseString hasPrefix:@"ssh://"]) [remote addObject:fields[i]];
        return @[];
    }
    *reuse = [fields[1] isEqualToString:@"reuse"];
    NSMutableArray<NSString *> *paths = [NSMutableArray array];
    for (NSUInteger i = 2; i < fields.count; i++)
        if ([fields[i] hasPrefix:@"/"]) [paths addObject:fields[i]];
    return paths;
}

// Launch Services sends every open here: Open With, a double-click on a file
// Mutible is the default app for, and a drop on the Dock icon. Handling it
// keeps AppKit from passing it to NSDocumentController, which Mutible does
// not use and which answered "Mutible cannot open files in the “Markdown”
// format".
- (void)application:(NSApplication *)app openURLs:(NSArray<NSURL *> *)urls {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSMutableArray<NSString *> *folders = [NSMutableArray array];
    NSMutableArray<NSString *> *files = [NSMutableArray array];
    BOOL reuse = NO;
    // Web addresses and bookmark files, opened together in the browser
    // window's tabs after the rest (+Bookmarks).
    NSMutableArray<NSString *> *web = [NSMutableArray array];
    // ssh:// addresses: windows on other machines (stage 8), after the rest.
    NSMutableArray<NSString *> *remote = [NSMutableArray array];
    NSMutableArray<NSURL *> *all = [NSMutableArray array];
    for (NSURL *url in urls) {
        NSArray<NSString *> *requested = MCTakeOpenRequest(url, &reuse, web, remote);
        if (!requested) { [all addObject:url]; continue; }
        for (NSString *p in requested) [all addObject:[NSURL fileURLWithPath:p]];
    }
    for (NSURL *url in all) {
        if (!url.isFileURL) {
            if ([url.scheme.lowercaseString isEqualToString:@"ssh"]) [remote addObject:url.absoluteString];
            else if (MCIsWebAddress(url.absoluteString ?: @"")) [web addObject:url.absoluteString];
            continue;
        }
        // Resolved, as a path on the command line is, so that /tmp and
        // /private/tmp name one folder.
        NSString *p = url.path.stringByResolvingSymlinksInPath;
        BOOL dir = NO;
        if (![fm fileExistsAtPath:p isDirectory:&dir]) continue;
        // A bookmark without an address it may open is a file like any other.
        NSString *address = dir ? nil : MCBookmarkAddress(p);
        if (address) { [web addObject:address]; continue; }
        [(dir ? folders : files) addObject:p];
    }
    if (!folders.count && !files.count && !web.count && !remote.count) return;
    // Before any "Save changes?" alert, so it is not behind another app.
    if (!MCBenchActive()) [NSApp activateIgnoringOtherApps:YES];

    // Folders first, so a file dropped together with its folder lands in
    // that folder's window. With -r the window in front takes the first
    // folder and every file, as VS Code's --reuse-window does.
    EditorController *front = nil;
    EditorController *reused = reuse ? [self currentForFiles] : nil;
    for (NSString *dir in folders) {
        if (reused && !front) {
            if (![reused switchToFolder:dir]) return;   // Cancel at its unsaved tabs
            front = reused;
            continue;
        }
        front = [self controllerRootedAt:dir] ?: [self openWindowAtPath:dir];
    }
    if (reused && !front) front = reused;

    // Files from one folder share a window, each in a tab, the last one on
    // show. A file no window's folder holds becomes a tab of the window in
    // front (or of the folder just opened), as in VS Code: `mutible x.py`
    // typed in a window's terminal opens it there. Only with no window at
    // all does a new one open on the file's folder. (showFile: no longer
    // refuses, since a tab with unsaved changes simply stays open, but a
    // window that did is not asked again.)
    NSMutableSet<EditorController *> *declined = [NSMutableSet set];
    for (NSString *file in files) {
        NSString *inRoot = nil;
        EditorController *c = reused ? nil : [self controllerContaining:file spelled:&inRoot];
        if (reused && front) {
            c = front;
            NSString *below = MCPathBelow(MCComparablePath(c.rootPath), file);
            inRoot = below ? [c.rootPath stringByAppendingPathComponent:below] : file;
        }
        if (!c && (c = front ?: [self currentForFiles])) inRoot = file;
        if (!c) {
            c = [self openWindowAtPath:file.stringByDeletingLastPathComponent];
            inRoot = file;
        }
        front = c;
        if ([declined containsObject:c]) continue;
        [c.window makeKeyAndOrderFront:nil];
        // Shown, the file has the keyboard, as in VS Code and Zed: a new
        // window put it in the tree, so Page Down and typing did nothing
        // until a click in the text.
        if ([c showFile:inRoot]) [c focusActiveDocument];
        else [declined addObject:c];
    }
    [front.window makeKeyAndOrderFront:nil];
    if (web.count) [self openWebAddressesInBrowserWindow:web];
    for (NSString *address in remote) [self openRemoteAddress:address];
}

// `mutible ssh://[user@]host[:port]/path` (stage 8, docs/notes/session-host.md,
// "The Mac over SSH"): a window whose files, terminals and saving are the
// other machine's, through `mutible host --stdio` there over the user's own
// ssh. As a local path goes (application:openURLs:): a file that an open
// window's folder on the same machine and account holds opens in that
// window (the innermost), through its host, and an address of a window's
// own folder brings that window to front; the open windows' hosts say
// where the address is, by the remote's own ~ and real places. Else a new
// window on the address's folder (a file's folder for a file), or the
// window already on that link. A new window connects off the main thread
// (MCRemoteConnect: its small window says how far it got, Cancel ends ssh),
// and an address on a machine being connected to waits for that connect,
// then goes where the window it opened holds it. When ssh or the host
// there cannot be had, an alert on that small window says why (run `ssh
// host` once in a terminal, mutible not installed there, ...) and nothing
// opens.
- (void)openRemoteAddress:(NSString *)address { [self openRemoteAddress:address ownWindow:NO]; }
- (void)controlOpenRemoteAddressInOwnWindow:(NSString *)address {
    [self openRemoteAddress:address ownWindow:YES];
}

// `own` (the tree's Open in New Window): only a window on exactly the
// address's folder, or on a file's own folder, takes it; a window whose
// folder holds it further down does not, and a machine being connected to
// is not waited for, since the window that connect opens is on another
// folder unless it is this very address.
- (void)openRemoteAddress:(NSString *)address ownWindow:(BOOL)own {
    EditorController *held = nil;
    NSString *heldPath = nil;
    BOOL heldNew = NO;
    for (EditorController *x in self.controllers) {
        if (!x.sessionIsRemote || x.sessionHostLost) continue;
        BOOL isRoot = NO, isDir = NO, isNew = NO;
        NSString *p = [x remotePathOfAddress:address isRoot:&isRoot isDir:&isDir isNew:&isNew];
        // A folder below a window's opens a window of its own, as a local
        // folder does.
        if (!p || (isDir && !isRoot)) continue;
        if (own && !isDir && ![p.stringByDeletingLastPathComponent isEqualToString:x.rootPath]) continue;
        if (held && held.rootPath.length >= x.rootPath.length) continue;   // the innermost folder
        held = x;
        heldPath = isDir ? nil : p;
        heldNew = isNew;
    }
    if (held) {
        [held.window makeKeyAndOrderFront:nil];
        if (heldPath && [held showRemoteFile:heldPath isNew:heldNew]) [held focusActiveDocument];
        return;
    }
    // Being connected to already (the same machine, account and path): that
    // connect's window to front.
    if (MCRemoteConnect *same = [MCRemoteConnect pendingForAddress:address]) {
        [same.window makeKeyAndOrderFront:nil];
        return;
    }
    // Another address on a machine being connected to: it waits, since the
    // window that connect opens may hold it.
    if (MCRemoteConnect *machine = own ? nil : [MCRemoteConnect pendingOnMachineOf:address]) {
        [machine queueAddress:address];
        [machine.window makeKeyAndOrderFront:nil];
        return;
    }
    __weak AppDelegate *weakSelf = self;
    [MCRemoteConnect connectTo:address
        opened:^(MCSessionLinkRef *link) { [weakSelf openWindowOnRemoteLink:link]; }
        ended:^(NSArray<NSString *> *queued) {
            for (NSString *a in queued) [weakSelf openRemoteAddress:a];
        }];
}

// A remote link connected (openRemoteAddress:): the window on its folder,
// made, or the one already on that link; and the file the address named.
- (EditorController *)openWindowOnRemoteLink:(MCSessionLinkRef *)ref {
    std::shared_ptr<MCSession::Link> link = ref.link;
    if (!link) return nil;
    NSString *folder = @(link->folder().c_str());
    NSString *key = @(link->key().c_str());
    EditorController *c = nil;
    for (EditorController *x in self.controllers)
        if (x.sessionIsRemote && [x.sessionRemoteKey isEqualToString:key] && !x.sessionHostLost) c = x;
    if (!c) {
        // Its tree lists through the host, never this Mac's disk at that path.
        c = [[EditorController alloc] initWithRootPath:folder listTree:NO];
        [c useRemoteSessionLink:ref];
        [self.controllers addObject:c];
        [c showWindow];
    }
    [c.window makeKeyAndOrderFront:nil];
    // A file not there yet opens empty, made by its first save (the window
    // may be one already open, on another link to the same folder).
    if (!link->askedFile().empty() &&
        [c showRemoteFile:@(link->askedFile().c_str()) isNew:link->askedFileNew()])
        [c focusActiveDocument];
    return c;
}

// `mutible https://...` and bookmarks opened from Finder: tabs in the
// browser window, the window on the bookmark folder (made, with the
// folder, when there is none). Should the folder not be made, the window
// in front's browser pane takes them. While browser.open-in names another
// browser they go there, and no window is made (BrowserOpenIn.h); an app
// not found leaves them to the window, which says so.
- (void)openWebAddressesInBrowserWindow:(NSArray<NSString *> *)urls {
    urls = [MCBrowserOpenIn sendOutside:urls from:MCWebFromOutside note:nil];
    if (!urls.count) return;
    EditorController *c = [self browserWindow];
    [c.window makeKeyAndOrderFront:nil];
    [c showWebAddresses:urls focusPage:YES];
}

// The browser window, made (with the bookmark folder) when there is none;
// the window in front when the folder cannot be made.
- (EditorController *)browserWindow {
    NSString *folder = MCBookmarksFolder();
    NSString *err = nil;
    if (MCEnsureBookmarksFolder(folder, &err)) {
        NSString *dir = MCComparablePath(folder);
        return [self controllerRootedAt:dir] ?: [self openWindowAtPath:dir];
    }
    NSLog(@"mutible: no bookmark folder (%@): %@", folder, err);
    EditorController *front = [self currentForFiles];
    return front ?: [self openWindowAtPath:NSHomeDirectory()];
}

// Mutible has no untitled documents. Now that Info.plist declares document
// types, AppKit would otherwise ask NSDocumentController for one on every
// launch that opens nothing.
- (BOOL)applicationShouldOpenUntitledFile:(NSApplication *)sender {
    return NO;
}

// The path spelled the way the tree roots compare: symlinks resolved and
// /private dropped, as for paths from the command line and from Finder.
static NSString *MCComparablePath(NSString *path) {
    return path.stringByResolvingSymlinksInPath;
}

// The part of path below root ("a/b.md"), or nil when path is not inside it.
static NSString *MCPathBelow(NSString *root, NSString *path) {
    if ([root isEqualToString:@"/"])
        return path.length > 1 ? [path substringFromIndex:1] : nil;
    NSString *prefix = [root stringByAppendingString:@"/"];
    return [path hasPrefix:prefix] ? [path substringFromIndex:prefix.length] : nil;
}

// A window rooted at dir, the frontmost if there are several.
- (EditorController *)controllerRootedAt:(NSString *)dir {
    EditorController *found = nil;
    for (EditorController *c in self.controllers) {
        if (c.hasNoFolder) continue;   // New Window's is on no folder, though it stands on home
        if (![MCComparablePath(c.rootPath) isEqualToString:dir]) continue;
        if (!found || c == [self current]) found = c;
    }
    return found;
}

// The window whose folder holds file, the innermost if several do (the
// frontmost among equals). *spelled gets the file's path from that window's
// root as the window spells it, which revealPath: needs to walk the tree.
- (EditorController *)controllerContaining:(NSString *)file
                                   spelled:(NSString **)spelled {
    EditorController *best = nil;
    NSUInteger bestDepth = 0;
    NSString *bestBelow = nil;
    for (EditorController *c in self.controllers) {
        if (c.hasNoFolder) continue;   // holds nothing: a file goes to the window in front
        NSString *root = MCComparablePath(c.rootPath);
        NSString *below = MCPathBelow(root, file);
        if (!below) continue;
        NSUInteger depth = root.pathComponents.count;
        if (!best || depth > bestDepth ||
            (depth == bestDepth && c == [self current])) {
            best = c; bestDepth = depth; bestBelow = below;
        }
    }
    if (best) *spelled = [best.rootPath stringByAppendingPathComponent:bestBelow];
    return best;
}

// Quick Open's file from elsewhere on this Mac (QuickOpenElsewhere.h): in
// the window it was asked from when that window's folder holds it after
// all (another spelling of the same place); else in the window whose
// folder holds it (the innermost), brought to the front; else in a window
// on its project's folder (ProjectRoot.h: its git repository's root, else
// its own folder), the one already on exactly that folder or a new one.
// The file is shown in a tab there with the keyboard.
- (void)openFileFromElsewhere:(NSString *)path askedIn:(EditorController *)asking {
    NSString *file = MCComparablePath(path);
    BOOL dir = NO;
    if (![[NSFileManager defaultManager] fileExistsAtPath:file isDirectory:&dir] || dir) {
        NSBeep();   // gone since Spotlight listed it
        return;
    }
    if (asking && !asking.hasNoFolder) {
        NSString *below = MCPathBelow(MCComparablePath(asking.rootPath), file);
        if (below) {
            [asking openFileFromQuickOpen:[asking.rootPath stringByAppendingPathComponent:below]];
            return;
        }
    }
    NSString *inRoot = nil;
    EditorController *c = [self controllerContaining:file spelled:&inRoot];
    if (!c) {
        const std::string folder = ProjectRoot::folderFor(
            file.UTF8String ?: "", NSHomeDirectory().UTF8String ?: "", ProjectRoot::diskProbe());
        NSString *root = MCComparablePath([NSString stringWithUTF8String:folder.c_str()] ?:
                                              file.stringByDeletingLastPathComponent);
        c = [self controllerRootedAt:root] ?: [self openWindowAtPath:root];
        NSString *below = MCPathBelow(MCComparablePath(c.rootPath), file);
        inRoot = below ? [c.rootPath stringByAppendingPathComponent:below] : file;
    }
    [c.window makeKeyAndOrderFront:nil];
    if ([c showFile:inRoot]) [c focusActiveDocument];
}

// ------------------------------------------- the control channel's host
- (NSArray<EditorController *> *)controlControllers { return [self.controllers copy]; }
- (EditorController *)controlFrontController { return self.controllers.count ? [self current] : nil; }
- (EditorController *)controlControllerContaining:(NSString *)file spelled:(NSString **)spelled {
    NSString *inRoot = nil;
    EditorController *c = [self controllerContaining:MCComparablePath(file) spelled:&inRoot];
    if (spelled) *spelled = inRoot;
    return c;
}
- (EditorController *)controlControllerRootedAt:(NSString *)dir {
    return [self controllerRootedAt:MCComparablePath(dir)];
}
- (EditorController *)controlOpenWindowAtPath:(NSString *)dir { return [self openWindowAtPath:dir]; }

// ------------------------------------------------------- window management
// A folder no window here shows yet comes back as the window the last run
// left on it, when it left one (VS Code reopens a folder with its editors
// and panels); a second window on a folder, or a folder with none, opens
// with the folder's tabs alone.
- (EditorController *)openWindowAtPath:(NSString *)path {
    NSString *record = nil;
    if (path.length && ![self controllerRootedAt:MCComparablePath(path)])
        record = [EditorController windowRecordToReopenFolder:path];
    return [self openWindowAtPath:path restoring:record];
}

// The same, brought back as the last run left it (`record`, from
// EditorController's windowsToRestore), or new when nil.
- (EditorController *)openWindowAtPath:(NSString *)path restoring:(NSString *)record {
    EditorController *c = [[EditorController alloc] initWithRootPath:path];
    [self.controllers addObject:c];
    if (record) [c restoreWindowRecord:record];
    [c showWindow];
    return c;
}

// The controller owning a specific window, or nil.
- (EditorController *)controllerForWindow:(NSWindow *)w {
    for (EditorController *c in self.controllers)
        if (c.window == w) return c;
    return nil;
}

// The controller whose window is frontmost (menu actions target it). Find
// in Folder and TODOs belong to the editor window that opened them, so
// their keys go to that one, not to whichever window was made last.
- (EditorController *)current {
    NSWindow *w = NSApp.keyWindow ?: NSApp.mainWindow;
    for (EditorController *c in self.controllers)
        if ([c ownsWindow:w]) return c;
    return [self controllerForWindow:NSApp.mainWindow] ?: self.controllers.lastObject;
}

// The window in front for a file or folder to go to: a window of one pane
// (the Dock menu's terminal, file explorer or agents) takes none, so the
// ordinary window nearest the front does; nil when there is none.
- (EditorController *)currentForFiles {
    EditorController *c = [self current];
    if (c && !c.isPaneWindow) return c;
    for (NSWindow *w in NSApp.orderedWindows) {
        EditorController *x = [self controllerForWindow:w];
        if (x && !x.isPaneWindow) return x;
    }
    for (EditorController *x in self.controllers.reverseObjectEnumerator)
        if (!x.isPaneWindow) return x;
    return nil;
}

// The controller owning a window: its own, or Find in Folder's or TODOs'.
- (EditorController *)ownerOfWindow:(NSWindow *)w {
    if (!w) return nil;
    for (EditorController *c in self.controllers)
        if ([c ownsWindow:w]) return c;
    return nil;
}

// For a command that shows a pane of the editor window or puts the
// keyboard in one (Toggle Terminal, Focus Terminal, Toggle Browser, the
// sidebar's panels, the palette): run from Find in Folder or TODOs, which
// float over the editor window and stay key, the editor window takes the
// keyboard first, so what is typed next goes to the pane asked for, never
// on into Search's fields (a walker's `pytest` and Return went into the
// replace field). *fromOther says the keyboard was in such a window.
- (EditorController *)currentForPane:(BOOL *)fromOther {
    EditorController *c = [self current];
    NSWindow *key = NSApp.keyWindow;
    const BOOL other = c && key && key != c.window && !key.sheetParent && !key.parentWindow &&
                       [c ownsWindow:key];
    if (other) [c.window makeKeyAndOrderFront:nil];
    if (fromOther) *fromOther = other;
    return c;
}
- (EditorController *)currentForPane { return [self currentForPane:nullptr]; }

// Keys that edit the file on show (Format Document, Sort Lines, Run File,
// Toggle Comment, completion...) act only from the editor window. In Find in
// Folder or TODOs their items are disabled, so the key reaches the field
// there: Shift+Option+F types its character, as in any other text field.
static BOOL MCEditorOnlyAction(SEL a) {
    return a == @selector(formatDocument:) || a == @selector(sortLines:) ||
           a == @selector(fixKeepSorted:) || a == @selector(runCurrentFile:) ||
           a == @selector(runTestAtCursor:) ||
           a == @selector(toggleComment:) || a == @selector(toggleTask:) ||
           a == @selector(triggerCompletion:) || a == @selector(goToDefinition:) ||
           a == @selector(showHoverInfo:) || a == @selector(renameSymbol:) ||
           a == @selector(findReferences:) || a == @selector(showQuickFixes:) ||
           a == @selector(organizeImports:) ||
           a == @selector(indentLines:) || a == @selector(outdentLines:) ||
           a == @selector(insertLineBelow:) || a == @selector(insertLineAbove:) ||
           a == @selector(toggleBold:) || a == @selector(toggleItalic:) ||
           a == @selector(runSelectionInTerminal:) ||
           a == @selector(nextProblem:) || a == @selector(previousProblem:) ||
           a == @selector(nextChange:) || a == @selector(previousChange:) ||
           a == @selector(revertChange:) || a == @selector(stageChange:) ||
           a == @selector(goToBracket:) || a == @selector(toggleSidePreview:);
}
// The File menu's tab commands and the tree's Sort By items, which the
// window decides (enabled, checked), forwarded when another window is key.
static BOOL MCWindowTabAction(SEL a) {
    return a == @selector(reopenClosedTab:) || a == @selector(closeOtherTabs:) ||
           a == @selector(closeTabsToTheRight:) || a == @selector(closeAllTabs:) ||
           a == @selector(keepActiveTabOpen:) || a == @selector(copyActiveFilePath:) || a == @selector(copyActiveFileRelativePath:) ||
           a == @selector(revealActiveFileInFinder:) || a == @selector(revealActiveFileInTree:) ||
           a == @selector(sortTreeBy:) || a == @selector(setTreeSortDirection:) ||
           a == @selector(saveFileAs:) || a == @selector(saveAllFiles:) ||
           a == @selector(toggleFoldersFirst:) || a == @selector(focusOnFolder:) ||
           a == @selector(addFolderToFocus:) || a == @selector(chooseFolderToAddToFocus:) ||
           a == @selector(showWholeFolderInTree:) || a == @selector(compareSelected:);
}
- (BOOL)keyWindowIsEditor {
    NSWindow *key = NSApp.keyWindow;
    return !key || [self controllerForWindow:key] != nil;
}

- (void)windowClosing:(NSNotification *)note {
    NSWindow *w = note.object;
    NSMutableArray *keep = [NSMutableArray array];
    for (EditorController *c in self.controllers)
        if (c.window != w) [keep addObject:c];
    self.controllers = keep;
}

// New Window (Shift+Cmd+N, Option+Cmd+N, the Dock's): an empty window, as
// VS Code's, with no folder until Open Folder or Open Recent gives it one
// (EditorController+EmptyWindow.mm). Until round 13 it opened a second
// window on the front window's folder, its tabs and all, which no one
// asked for: a walker opening a window per worktree had to move each copy
// away from the first.
- (void)newWindow:(id)sender {
    (void)sender;
    [self openEmptyWindow];
    [NSApp activateIgnoringOtherApps:YES];
}

- (EditorController *)openEmptyWindow {
    EditorController *c = [[EditorController alloc] initWithoutFolder];
    [self.controllers addObject:c];
    [c showWindow];
    return c;
}

// ------------------------------------- windows of one pane (the Dock menu)
// The Dock icon's right click (and the File menu, and the palette): a new
// window that shows one pane alone (EditorController+PaneWindow.mm), or for
// the browser the browser window on a new tab.
- (void)newTerminalWindow:(id)sender {
    (void)sender;
    [self openPaneWindow:MCPaneWindowTerminal restoring:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

- (void)newFileExplorerWindow:(id)sender {
    (void)sender;
    [self openPaneWindow:MCPaneWindowExplorer restoring:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

// One dashboard is enough: the one open comes to the front.
- (void)showAgentsDashboard:(id)sender {
    (void)sender;
    EditorController *c = nil;
    for (EditorController *x in self.controllers)
        if (x.paneWindowKind == MCPaneWindowAgents) c = x;
    if (c) [c.window makeKeyAndOrderFront:nil];
    else [self openPaneWindow:MCPaneWindowAgents restoring:nil];
    [NSApp activateIgnoringOtherApps:YES];
}

// The browser window (the one `mutible https://…` and bookmarks open) on a
// new tab, the keyboard in its address bar.
- (void)newBrowserWindow:(id)sender {
    (void)sender;
    EditorController *c = [self browserWindow];
    [c.window makeKeyAndOrderFront:nil];
    [c openBrowserTabInBrowserWindow];
    [NSApp activateIgnoringOtherApps:YES];
}

- (EditorController *)openPaneWindow:(MCPaneWindowKind)kind restoring:(NSString *)record {
    EditorController *c = [[EditorController alloc] initPaneWindow:kind];
    [self.controllers addObject:c];
    if (record) [c restoreWindowRecord:record];
    [c showWindow];
    return c;
}

// MCPaneWindowAppHost: what a window of one pane opens goes elsewhere. A
// file to the window whose folder holds it (the innermost), else to a
// window on the file's folder with the file in a tab, as the tree's Open
// in New Window opens one (that folder's window when one is open, or the
// window the last run left on it); a web bookmark to the browser window.
- (void)paneWindowOpensFile:(NSString *)path line:(NSInteger)line {
    NSString *file = MCComparablePath(path);
    BOOL dir = NO;
    if (![[NSFileManager defaultManager] fileExistsAtPath:file isDirectory:&dir]) {
        NSBeep();
        return;
    }
    if (dir) {
        [self paneWindowOpensFolder:file];
        return;
    }
    if (NSString *address = MCBookmarkAddress(file)) {
        [self openWebAddressesInBrowserWindow:@[address]];
        return;
    }
    NSString *inRoot = nil;
    EditorController *c = [self controllerContaining:file spelled:&inRoot];
    if (!c) {
        // As the tree's Open in New Window: the folder, then the file in it.
        [self application:NSApp openURLs:@[ [NSURL fileURLWithPath:file.stringByDeletingLastPathComponent
                                                         isDirectory:YES],
                                            [NSURL fileURLWithPath:file] ]];
        if (line > 0 && (c = [self controllerContaining:file spelled:&inRoot]))
            [c goToLine:(int)line column:0];
        return;
    }
    [c.window makeKeyAndOrderFront:nil];
    if (![c showFile:inRoot]) return;   // refused ("Save changes?" answered Cancel)
    if (line > 0) [c goToLine:(int)line column:0];
    [c focusActiveDocument];
}

- (void)paneWindowOpensFolder:(NSString *)path {
    [self application:NSApp openURLs:@[ [NSURL fileURLWithPath:path isDirectory:YES] ]];
}

- (void)paneWindowOpensWebAddress:(NSString *)url {
    [self openWebAddressesInBrowserWindow:@[url]];
}

// -------------------------------- menu actions -> frontmost window's controller
// In a window of one pane (the Dock menu's), Open Folder opens a window of
// its own: the pane window keeps its pane.
- (void)openFolder:(id)sender {
    EditorController *c = [self current];
    if (c.isPaneWindow) [self openFolderInNewWindow:sender];
    else [c openFolder:sender];
}
- (void)openParentFolder:(id)sender { [[self current] openParentFolder:sender]; }
- (void)saveCurrentFile:(id)sender { [[self current] saveCurrentFile:sender]; }
- (void)saveFileAs:(id)sender      { [[self current] saveFileAs:sender]; }
- (void)saveAllFiles:(id)sender    { [[self current] saveAllFiles:sender]; }
- (void)indentLines:(id)sender     { [[self current] indentLines:sender]; }
- (void)outdentLines:(id)sender    { [[self current] outdentLines:sender]; }
- (void)insertLineBelow:(id)sender { [[self current] insertLineBelow:sender]; }
- (void)insertLineAbove:(id)sender { [[self current] insertLineAbove:sender]; }
- (void)toggleBold:(id)sender      { [[self current] toggleBold:sender]; }
- (void)toggleItalic:(id)sender    { [[self current] toggleItalic:sender]; }
- (void)runSelectionInTerminal:(id)sender { [[self current] runSelectionInTerminal:sender]; }
// Ctrl+R, VS Code's Open Recent: the palette on File > Open Recent's
// folders (RecentFolders.h), filtered as it is typed into.
- (void)openRecent:(id)sender { (void)sender; [self showPaletteWithText:@">Open Recent > "]; }
// A folder from File > Open Recent: the window already on it comes
// forward, else the window in front moves to it (asking about unsaved tabs,
// as Open Folder does), else a window opens on it.
- (void)openRecentFolder:(id)sender {
    NSString *path = [sender respondsToSelector:@selector(representedObject)]
                         ? [sender representedObject] : nil;
    if (![path isKindOfClass:[NSString class]] || !path.length) return;
    BOOL dir = NO;
    if (![[NSFileManager defaultManager] fileExistsAtPath:path isDirectory:&dir] || !dir) {
        NSBeep();
        return;
    }
    NSString *real = path.stringByResolvingSymlinksInPath;
    for (EditorController *c in self.controllers)
        if (!c.hasNoFolder && [c.rootPath.stringByResolvingSymlinksInPath isEqualToString:real]) {
            [c.window makeKeyAndOrderFront:nil];
            return;
        }
    EditorController *c = [self currentForFiles];
    if (c && !self.current.isPaneWindow) [c switchToFolder:path];
    else [self openWindowAtPath:path];   // none, or a window of one pane in front: a window of its own
}
- (void)clearRecentFolders:(id)sender { (void)sender; MCClearRecentFolders(); }
// The Dock icon's right click: the recent folders are the Dock's own list
// (RecentFolders.h); these are New Window and Open Folder….
- (NSMenu *)applicationDockMenu:(NSApplication *)sender {
    (void)sender;
    return MCDockMenu(self);
}
// The Dock's Open Folder…: mutible's folder picker over the window in
// front (PalettePanel.h, MCFolderPick), then the window on that folder comes
// forward or a new one opens on it, as for a folder dropped on the Dock
// icon. The window in front keeps its own folder. With no window open, and
// from the picker's Choose in Finder…, the system's open panel.
- (void)openFolderInNewWindow:(id)sender {
    (void)sender;
    if (MCDockFolderChooser) {
        NSURL *url = MCDockFolderChooser();
        if (url) [self application:NSApp openURLs:@[ url ]];
        return;
    }
    [NSApp activateIgnoringOtherApps:YES];
    EditorController *c = [self current];
    if (!c.window) {
        [self chooseFolderInFinderForNewWindow];
        return;
    }
    [c.window makeKeyAndOrderFront:nil];
    MCFolderPick *pick = [MCFolderPick new];
    pick.recentFolders = MCRecentFolders();
    pick.baseFolder = c.rootPath;
    __weak AppDelegate *weakSelf = self;
    pick.choose = ^(NSString *path) {
        [weakSelf application:NSApp openURLs:@[ [NSURL fileURLWithPath:path isDirectory:YES] ]];
    };
    pick.chooseInFinder = ^{ [weakSelf chooseFolderInFinderForNewWindow]; };
    MCShowFolderPicker(c.window, pick);
}
- (void)chooseFolderInFinderForNewWindow {
    NSOpenPanel *panel = [NSOpenPanel openPanel];
    panel.canChooseDirectories = YES;
    panel.canChooseFiles = NO;
    panel.allowsMultipleSelection = NO;
    panel.prompt = @"Open";
    panel.message = @"Choose a folder to open in a mutible window.";
    if ([panel runModal] == NSModalResponseOK && panel.URL)
        [self application:NSApp openURLs:@[ panel.URL ]];
}
- (void)togglePreview:(id)sender   { [[self current] togglePreview:sender]; }
- (void)toggleSidePreview:(id)sender { [[self current] toggleSidePreview:sender]; }
- (void)exportPDF:(id)sender       { [[self current] exportPDF:sender]; }
- (void)exportMarkdownHtml:(id)sender { [[self current] exportMarkdownHtml:sender]; }
- (void)saveBrowserBookmark:(id)sender { [[self current] saveBrowserBookmark:sender]; }
- (void)saveBrowserTabsAsBookmarks:(id)sender {
    [[self current] saveBrowserTabsAsBookmarks:sender];
}
- (void)openBookmarksInTabs:(id)sender { [[self current] openBookmarksInTabs:sender]; }
// The Bookmarks menu with no editor window in front: the browser window.
- (void)openBookmarkFromMenu:(id)sender {
    if ([self current]) {
        [[self current] openBookmarkFromMenu:sender];
        return;
    }
    NSString *path = [sender representedObject];
    NSString *url = [path isKindOfClass:NSString.class] ? MCBookmarkAddress(path) : nil;
    if (url) [self openWebAddressesInBrowserWindow:@[url]];
    else NSBeep();
}
- (void)openBookmarkFolderFromMenu:(id)sender {
    if ([self current]) {
        [[self current] openBookmarkFolderFromMenu:sender];
        return;
    }
    NSString *dir = [sender representedObject];
    NSArray *urls = [dir isKindOfClass:NSString.class] ? MCBookmarkAddressesIn(dir) : @[];
    if (urls.count) [self openWebAddressesInBrowserWindow:urls];
    else NSBeep();
}
// Move to This Workspace (the Shared submenu): the window in front's.
- (void)moveBookmarkToWorkspace:(id)sender {
    if ([self current]) [[self current] moveBookmarkToWorkspace:sender];
    else NSBeep();
}
// The workspace's bookmark folder (.mutible/bookmarks, the item's
// representedObject) in Finder, made first, to organize as any folder: it
// is hidden in the tree unless hidden files are shown.
- (void)showWorkspaceBookmarksFolder:(id)sender {
    NSString *folder = [sender respondsToSelector:@selector(representedObject)]
                           ? [sender representedObject] : nil;
    NSString *err = nil;
    if (![folder isKindOfClass:NSString.class] || !MCEnsureBookmarksFolder(folder, &err)) {
        NSBeep();
        if (err) NSLog(@"mutible: no bookmark folder (%@): %@", folder, err);
        return;
    }
    [[NSWorkspace sharedWorkspace] openURL:[NSURL fileURLWithPath:folder isDirectory:YES]];
}
// The window on the bookmark folder, brought to the front (made, with the
// folder, when there is none).
- (void)showBookmarksFolder:(id)sender {
    (void)sender;
    NSString *folder = MCBookmarksFolder();
    NSString *err = nil;
    if (!MCEnsureBookmarksFolder(folder, &err)) {
        NSBeep();
        NSLog(@"mutible: no bookmark folder (%@): %@", folder, err);
        return;
    }
    NSString *dir = MCComparablePath(folder);
    EditorController *c = [self controllerRootedAt:dir] ?: [self openWindowAtPath:dir];
    [c.window makeKeyAndOrderFront:nil];
}
- (void)showLineInPDF:(id)sender   { [[self current] showLineInPDF:sender]; }
- (BOOL)validateMenuItem:(NSMenuItem *)item {
    // Only for a file with a page to put beside its source (Markdown,
    // LaTeX, HTML): the item never does nothing.
    if (item.action == @selector(toggleSidePreview:))
        return [self keyWindowIsEditor] && [self current].canToggleSidePreview;
    if (item.action == @selector(toggleConversation:))
        return MCConversationValidateMenuItem(item) && [self currentForPane] != nil;
    if (item.action == @selector(newConversation:) || item.action == @selector(openPastConversation:))
        return MCConversationAvailable() && [self currentForPane] != nil;
    if (MCEditorOnlyAction(item.action)) return [self keyWindowIsEditor];
    if (item.action == @selector(toggleTreeColumn:)) {
        item.state = MCTreeColumnShown((MCTreeColumns)item.tag) ? NSControlStateValueOn
                                                                 : NSControlStateValueOff;
        return YES;
    }
    if (item.action == @selector(toggleHiddenFiles:)) {
        item.state = gShowHidden ? NSControlStateValueOn : NSControlStateValueOff;
        return [self current] != nil;
    }
    if (item.action == @selector(showContextMenu:))
        return (NSApp.keyWindow ?: NSApp.mainWindow) != nil;
    if (item.action == @selector(selectColorTheme:)) return [self current] != nil;
    if (item.action == @selector(showSessionInBrowser:) ||
        item.action == @selector(copySessionBrowserLink:))
        return [self current] != nil;
    if (item.action == @selector(openParentFolder:)) return [self current].canOpenParentFolder;
    if (item.action == @selector(exportPDF:)) return [self current].canExportPDF;
    if (item.action == @selector(exportMarkdownHtml:)) return [self current].canExportMarkdownHtml;
    if (item.action == @selector(saveBrowserBookmark:)) return [self current].canSaveBrowserBookmark;
    if (item.action == @selector(saveBrowserTabsAsBookmarks:))
        return [self current].canSaveBrowserTabs;
    if (item.action == @selector(openBookmarksInTabs:))
        return [self current].canOpenBookmarksInTabs;
    if (item.action == @selector(forgetFolderToolsAnswer:))
        return [self current].canForgetFolderToolsAnswer;
    if (item.action == @selector(showLineInPDF:)) return [self current].canShowLineInPDF;
    if (item.action == @selector(togglePlayback:))
        return [self current].canTogglePlayback;
    if (item.action == @selector(nextTourStop:) || item.action == @selector(previousTourStop:))
        return [self current].tourActive;
    if (item.action == @selector(toggleProblems:) || item.action == @selector(gitClean:) ||
        item.action == @selector(gitUndoDiscard:)) {
        EditorController *c = [self current];
        return c ? [c validateMenuItem:item] : NO;
    }
    // The tab items, and Cmd+W's title, are the window's to decide.
    if (item.action == @selector(closeFocused:) || item.action == @selector(selectTabNumber:) ||
        item.action == @selector(selectNextTab:) || item.action == @selector(selectPreviousTab:) ||
        MCWindowTabAction(item.action)) {
        EditorController *c = [self current];
        if (!c) return item.action == @selector(closeFocused:);
        if (item.action == @selector(closeFocused:) && NSApp.keyWindow &&
            ![self controllerForWindow:NSApp.keyWindow]) {
            item.title = @"Close Window";   // another window, which just closes
            return YES;
        }
        return [c validateMenuItem:item];
    }
    return YES;
}
- (void)togglePlayback:(id)sender  { [[self current] togglePlayback:sender]; }
- (void)nextTourStop:(id)sender    { [[self current] nextTourStop:sender]; }
- (void)previousTourStop:(id)sender { [[self current] previousTourStop:sender]; }
- (void)toggleHints:(id)sender     { [[self currentForPane] toggleHints:sender]; }
// From Find in Folder or TODOs a toggle shows its pane and gives it the
// keyboard, never hides it: VS Code's toggles hide only the view that has
// the keyboard.
- (void)toggleTerminal:(id)sender {
    BOOL other = NO;
    EditorController *c = [self currentForPane:&other];
    if (other) [c focusTerminal:sender];
    else [c toggleTerminal:sender];
}
- (void)newTerminal:(id)sender     { [[self currentForPane] newTerminal:sender]; }
- (void)splitTerminal:(id)sender   { [[self currentForPane] splitTerminal:sender]; }
- (void)splitTerminalDown:(id)sender { [[self currentForPane] splitTerminalDown:sender]; }
- (void)renameTerminal:(id)sender  { [[self current] renameTerminal:sender]; }
- (void)moveTerminalLeft:(id)sender { [[self current] moveTerminalLeft:sender]; }
- (void)moveTerminalRight:(id)sender { [[self current] moveTerminalRight:sender]; }
- (void)nextTerminal:(id)sender    { [[self current] nextTerminal:sender]; }
- (void)previousTerminal:(id)sender { [[self current] previousTerminal:sender]; }
- (void)closeTerminal:(id)sender   { [[self current] closeTerminal:sender]; }
- (void)nextWaitingTerminal:(id)sender { MCJumpToNextWaitingTerminal(); }
- (void)runCurrentFile:(id)sender  { [[self current] runCurrentFile:sender]; }
- (void)runTestAtCursor:(id)sender { [[self current] runTestAtCursor:sender]; }
- (void)toggleLineHistory:(id)sender { [[self current] toggleLineHistory:sender]; }
- (void)toggleBrowser:(id)sender {
    BOOL other = NO;
    EditorController *c = [self currentForPane:&other];
    if (other) [c focusBrowser:sender];
    else [c toggleBrowser:sender];
}
- (void)openBrowserTab:(id)sender  { [[self currentForPane] openBrowserTab:sender]; }
- (void)toggleConversation:(id)sender { [[self currentForPane] toggleConversation:sender]; }
- (void)newConversation:(id)sender { [[self currentForPane] newConversation:sender]; }
- (void)openPastConversation:(id)sender { [[self currentForPane] openPastConversation:sender]; }
- (void)toggleSidebarVisibility:(id)sender   { [[self currentForPane] toggleSidebarVisibility:sender]; }
- (void)toggleSourceControl:(id)sender { [[self currentForPane] toggleSourceControl:sender]; }
- (void)gitReviewChanges:(id)sender { [[self current] gitReviewChanges:sender]; }
- (void)gitFetch:(id)sender { [[self current] gitFetch:sender]; }
- (void)gitPull:(id)sender  { [[self current] gitPull:sender]; }
- (void)gitPush:(id)sender  { [[self current] gitPush:sender]; }
- (void)gitSync:(id)sender  { [[self current] gitSync:sender]; }
- (void)gitStageAll:(id)sender    { [[self current] gitStageAll:sender]; }
- (void)gitUnstageAll:(id)sender  { [[self current] gitUnstageAll:sender]; }
- (void)gitClean:(id)sender       { [[self current] gitClean:sender]; }
- (void)gitUndoDiscard:(id)sender { [[self current] gitUndoDiscard:sender]; }
- (void)gitCheckout:(id)sender    { [[self current] gitCheckout:sender]; }
- (void)gitMerge:(id)sender       { [[self current] gitMerge:sender]; }
- (void)gitMergeAbort:(id)sender  { [[self current] gitMergeAbort:sender]; }
- (void)gitCreateWorktree:(id)sender { [[self current] gitCreateWorktree:sender]; }
- (void)gitCommitAmend:(id)sender { [[self current] gitCommitAmend:sender]; }
- (void)gitUndoCommit:(id)sender  { [[self current] gitUndoCommit:sender]; }
- (void)gitStash:(id)sender       { [[self current] gitStash:sender]; }
- (void)gitStashPop:(id)sender    { [[self current] gitStashPop:sender]; }
- (void)revertChange:(id)sender   { [[self current] revertChange:sender]; }
- (void)stageChange:(id)sender    { [[self current] stageChange:sender]; }
- (void)nextChange:(id)sender     { [[self current] nextChange:sender]; }
- (void)previousChange:(id)sender { [[self current] previousChange:sender]; }
- (void)toggleAgents:(id)sender    { [[self currentForPane] toggleAgents:sender]; }
- (void)toggleProcesses:(id)sender { [[self currentForPane] toggleProcesses:sender]; }
- (void)showSessionInBrowser:(id)sender { [[self current] showSessionInBrowser:sender]; }
- (void)copySessionBrowserLink:(id)sender { [[self current] copySessionBrowserLink:sender]; }
- (void)showRememberedBrowsers:(id)sender { MCSessionBrowsersShowRemembered(); }
- (void)toggleEditor:(id)sender    { [[self currentForPane] toggleEditor:sender]; }
- (void)toggleHiddenFiles:(id)sender { [[self current] toggleHiddenFiles:sender]; }
- (void)requestChange:(id)sender   { [[self currentForPane] requestChange:sender]; }
// The palette (PalettePanel.h): commands (Shift+Cmd+P), the folder's files
// (Cmd+P) and Go to Line (Ctrl+G) are one view, chosen by its first character.
- (void)showPaletteWithText:(NSString *)text {
    EditorController *c = [self currentForPane];
    if (!c) return;
    MCPaletteContext *ctx = [MCPaletteContext new];
    ctx.root = c.hasNoFolder ? nil : c.rootPath;   // a window with no folder lists no files
    ctx.recentFiles = [c recentTabPaths];
    __weak EditorController *weak = c;
    ctx.openFile = ^(NSString *path) {
        EditorController *e = weak;
        [e openFileFromQuickOpen:path];   // selected in the tree; kept unless the settings say
    };
    // Files elsewhere on this Mac, from Spotlight, under the folder's own.
    if ([AppSettings shared].settings.searchQuickOpenSpotlight()) {
        __weak AppDelegate *app = self;
        ctx.openFileElsewhere = ^(NSString *path) { [app openFileFromElsewhere:path askedIn:weak]; };
    }
    if (c.canGoToLine)
        ctx.goToLine = ^(NSInteger line, NSInteger column) {
            [weak goToLine:(int)line column:(int)column];
        };
    [c addSymbolsToPaletteContext:ctx];
    [c addRemoteFilesToPaletteContext:ctx];   // a window over SSH: the host's list
    MCShowPalette(c.window, text, ctx);
}
- (void)showCommandPalette:(id)sender { (void)sender; [self showPaletteWithText:@">"]; }
- (void)quickOpen:(id)sender          { (void)sender; [self showPaletteWithText:@""]; }
- (void)goToLinePrompt:(id)sender     { (void)sender; [self showPaletteWithText:@":"]; }
- (void)goToSymbolInFile:(id)sender   { (void)sender; [self showPaletteWithText:@"@"]; }
- (void)goToSymbolInWorkspace:(id)sender { (void)sender; [self showPaletteWithText:@"#"]; }
// Preferences: Color Theme (ThemePickerPanel.h), over the window in front.
- (void)selectColorTheme:(id)sender {
    (void)sender;
    EditorController *c = [self current];
    if (c) MCShowThemePicker(c.window);
}
- (void)navigateBack:(id)sender       { [[self current] navigateBack:sender]; }
- (void)navigateForward:(id)sender    { [[self current] navigateForward:sender]; }
// App-wide, so it works from any window.
- (void)toggleTreeColumn:(id)sender { MCToggleTreeColumn((MCTreeColumns)[sender tag]); }
- (void)showContextMenu:(id)sender {
    (void)sender;
    MCShowContextMenuInWindow(NSApp.keyWindow ?: NSApp.mainWindow);
}
- (void)openSearch:(id)sender      { [[self current] openSearch:sender]; }
- (void)openReplaceInFolder:(id)sender { [[self current] openReplaceInFolder:sender]; }
- (void)focusTree:(id)sender       { [[self currentForPane] focusTree:sender]; }
- (void)focusEditor:(id)sender     { [[self currentForPane] focusEditor:sender]; }
- (void)focusFirstEditorGroup:(id)sender  { [[self currentForPane] focusFirstEditorGroup:sender]; }
- (void)focusSecondEditorGroup:(id)sender { [[self currentForPane] focusSecondEditorGroup:sender]; }
- (void)splitEditor:(id)sender     { [[self current] splitEditor:sender]; }
- (void)moveEditorToNextGroup:(id)sender { [[self current] moveEditorToNextGroup:sender]; }
- (void)moveEditorToPreviousGroup:(id)sender {
    [[self current] moveEditorToPreviousGroup:sender];
}
- (void)focusTerminal:(id)sender   { [[self currentForPane] focusTerminal:sender]; }
- (void)focusBrowser:(id)sender    { [[self currentForPane] focusBrowser:sender]; }
- (void)selectNextTab:(id)sender     { [[self current] selectNextTab:sender]; }
- (void)selectPreviousTab:(id)sender { [[self current] selectPreviousTab:sender]; }
- (void)selectTabNumber:(id)sender   { [[self current] selectTabNumber:sender]; }
// Cmd+W reaches the editor window's controller first, as its delegate, so
// this runs for another window (Find in Folder, say), which just closes.
- (void)closeFocused:(id)sender {
    NSWindow *key = NSApp.keyWindow;
    if (key && ![self controllerForWindow:key]) [key performClose:sender];
    else [[self current] closeFocused:sender];
}
// Cmd+N with no window open opens one, as New Window does.
- (void)newFile:(id)sender {
    EditorController *c = [self current];
    if (c) [c newFile:sender];
    else [self newWindow:sender];
}
- (void)revealInFinder:(id)sender  { [[self current] revealInFinder:sender]; }
- (void)copyPath:(id)sender        { [[self current] copyPath:sender]; }
- (void)copyRelativePath:(id)sender { [[self current] copyRelativePath:sender]; }
- (void)sortTreeBy:(id)sender      { [[self current] sortTreeBy:sender]; }
- (void)setTreeSortDirection:(id)sender { [[self current] setTreeSortDirection:sender]; }
- (void)toggleFoldersFirst:(id)sender { [[self current] toggleFoldersFirst:sender]; }
- (void)reopenClosedTab:(id)sender { [[self current] reopenClosedTab:sender]; }
- (void)closeOtherTabs:(id)sender  { [[self current] closeOtherTabs:sender]; }
- (void)closeTabsToTheRight:(id)sender { [[self current] closeTabsToTheRight:sender]; }
- (void)closeAllTabs:(id)sender    { [[self current] closeAllTabs:sender]; }
- (void)keepActiveTabOpen:(id)sender { [[self current] keepActiveTabOpen:sender]; }
- (void)copyActiveFilePath:(id)sender { [[self current] copyActiveFilePath:sender]; }
- (void)copyActiveFileRelativePath:(id)sender {
    [[self current] copyActiveFileRelativePath:sender];
}
- (void)revealActiveFileInFinder:(id)sender { [[self current] revealActiveFileInFinder:sender]; }
- (void)revealActiveFileInTree:(id)sender { [[self current] revealActiveFileInTree:sender]; }
- (void)newFolder:(id)sender       { [[self current] newFolder:sender]; }
- (void)renameSelected:(id)sender  { [[self current] renameSelected:sender]; }
- (void)deleteSelected:(id)sender  { [[self current] deleteSelected:sender]; }
- (void)refreshTree:(id)sender     { [[self current] refreshTree:sender]; }
- (void)focusOnFolder:(id)sender   { [[self current] focusOnFolder:sender]; }
- (void)addFolderToFocus:(id)sender { [[self current] addFolderToFocus:sender]; }
- (void)chooseFolderToAddToFocus:(id)sender { [[self current] chooseFolderToAddToFocus:sender]; }
- (void)showWholeFolderInTree:(id)sender { [[self current] showWholeFolderInTree:sender]; }
- (void)compareSelected:(id)sender { [[self current] compareSelected:sender]; }
- (void)openSettings:(id)sender    { [[self current] openSettings:sender]; }
- (void)openKeyboardShortcuts:(id)sender { [[self current] openKeyboardShortcuts:sender]; }
- (void)adjustAppearance:(id)sender { [[self current] adjustAppearance:sender]; }
- (void)toggleComment:(id)sender   { [[self current] toggleComment:sender]; }
- (void)formatDocument:(id)sender  { [[self current] formatDocument:sender]; }
- (void)toggleTask:(id)sender      { [[self current] toggleTask:sender]; }
- (void)sortLines:(id)sender       { [[self current] sortLines:sender]; }
- (void)fixKeepSorted:(id)sender   { [[self current] fixKeepSorted:sender]; }
- (void)showTodos:(id)sender       { [[self current] showTodos:sender]; }
- (void)triggerCompletion:(id)sender { [[self current] triggerCompletion:sender]; }
- (void)goToDefinition:(id)sender  { [[self current] goToDefinition:sender]; }
- (void)showHoverInfo:(id)sender   { [[self current] showHoverInfo:sender]; }
- (void)goToBracket:(id)sender     { [[self current] goToBracket:sender]; }
- (void)inlineAgent:(id)sender     { [[self current] inlineAgent:sender]; }
- (void)newAgentTask:(id)sender    { [[self current] newAgentTask:sender]; }
- (void)insertAtMention:(id)sender { [[self current] insertAtMention:sender]; }
// Restart mutible, as after a rebuild from Request a Change but on demand:
// the same questions, then the same bundle opened again with every window's
// folder, its tabs, unsaved changes and browser page. A conversation with
// Claude from Request a Change still running in a window goes on there.
- (void)restartMutible:(id)sender {
    (void)sender;
    NSString *app = NSBundle.mainBundle.bundlePath;
    if (![app.pathExtension isEqualToString:@"app"]) { NSBeep(); return; }
    EditorController *resume = [self current];
    NSString *source = nil;
    for (EditorController *c in self.controllers) {
        NSString *s = [c changeSourceToResume];
        if (s.length) { resume = c; source = s; break; }
    }
    NSString *command = source
        ? @([AppSettings shared].settings.developCommand().c_str()) : nil;
    [self restartIntoApp:app resumingIn:resume source:source command:command];
}
- (void)renameSymbol:(id)sender    { [[self current] renameSymbol:sender]; }
- (void)findReferences:(id)sender  { [[self current] findReferences:sender]; }
- (void)showQuickFixes:(id)sender  { [[self current] showQuickFixes:sender]; }
- (void)organizeImports:(id)sender { [[self current] organizeImports:sender]; }
- (void)nextProblem:(id)sender     { [[self current] nextProblem:sender]; }
- (void)previousProblem:(id)sender { [[self current] previousProblem:sender]; }
- (void)toggleProblems:(id)sender  { [[self currentForPane] toggleProblems:sender]; }
- (void)showLanguageServers:(id)sender { [[self current] showLanguageServers:sender]; }
- (void)restartLanguageServer:(id)sender { [[self current] restartLanguageServer:sender]; }
- (void)selectPythonInterpreter:(id)sender {
    [[self current] selectPythonInterpreter:sender];
}
- (void)forgetFolderToolsAnswer:(id)sender {
    [[self current] forgetFolderToolsAnswer:sender];
}
// Claude Code's hooks for the waiting dots, asked about first
// (ClaudeHooksOffer.h); on the key window's sheet when there is one.
- (void)installClaudeHooks:(id)sender {
    (void)sender;
    MCInstallClaudeHooks(NSApp.keyWindow ?: NSApp.mainWindow, nil);
}
// Antigravity's hook for the same dots, and taking it out again
// (AntigravityHooksOffer.h).
- (void)installAntigravityHooks:(id)sender {
    (void)sender;
    MCInstallAntigravityHooks(NSApp.keyWindow ?: NSApp.mainWindow, nil);
}
- (void)removeAntigravityHooks:(id)sender {
    (void)sender;
    MCRemoveAntigravityHooks(NSApp.keyWindow ?: NSApp.mainWindow, nil);
}

@end

// Plain keys first: an item whose key is another's with Shift added comes
// after that other in the menu bar (Toggle Sidebar's Cmd+B before Toggle
// Browser's Shift+Cmd+B). A key press from the hardware matches either way,
// but one made with keyEventWithType: (Browser's typeCommandKey, the GUI
// checks' presses) is matched without its Shift, so the first item on the
// letter takes it. The keymap suite holds the order.
//
// A submenu of `menu` under `title`, added at its end: where each menu keeps
// the commands people reach by key rather than by click.
static NSMenu *MCAddSubmenu(NSMenu *menu, NSString *title) {
    NSMenu *sub = [[NSMenu alloc] initWithTitle:title];
    NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:title action:nil keyEquivalent:@""];
    item.submenu = sub;
    [menu addItem:item];
    return sub;
}

static void BuildMenu(void) {
    NSMenu *menubar = [[NSMenu alloc] init];
    [NSApp setMainMenu:menubar];

    // App menu
    NSMenuItem *appItem = [[NSMenuItem alloc] init];
    [menubar addItem:appItem];
    NSMenu *appMenu = [[NSMenu alloc] init];
    [appMenu addItemWithTitle:@"About Mutible"
                       action:@selector(orderFrontStandardAboutPanel:)
                keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:@"Settings…"
                       action:@selector(openSettings:)
                keyEquivalent:@","];
    // keys.conf (Keymap.h), written with every command when there is none.
    // VS Code's key is a Cmd+K chord, and mutible has no chords; the
    // palette finds it.
    [appMenu addItemWithTitle:@"Keyboard Shortcuts…"
                       action:@selector(openKeyboardShortcuts:)
                keyEquivalent:@""];
    // Beside Settings, since the settings file is where servers are named;
    // the status bar's server item opens the same popover.
    [appMenu addItemWithTitle:@"Language Servers…"
                       action:@selector(showLanguageServers:)
                keyEquivalent:@""];
    [appMenu addItemWithTitle:@"Restart Language Server"
                       action:@selector(restartLanguageServer:)
                keyEquivalent:@""];
    [appMenu addItemWithTitle:@"Select Python Interpreter…"
                       action:@selector(selectPythonInterpreter:)
                keyEquivalent:@""];
    // The folder's answer about running its own .venv and node_modules
    // programs (the install bar's, Format Document's), taken back.
    [appMenu addItemWithTitle:@"Ask Again About This Folder's Tools"
                       action:@selector(forgetFolderToolsAnswer:)
                keyEquivalent:@""];
    // What makes a terminal's tab show that its Claude Code session waits
    // for you: the hooks, added to Claude Code's settings once asked.
    [appMenu addItemWithTitle:@"Install Claude Code Hooks…"
                       action:@selector(installClaudeHooks:)
                keyEquivalent:@""];
    // The same for Antigravity's agy, whose hooks file is its own.
    [appMenu addItemWithTitle:@"Install Antigravity Hooks…"
                       action:@selector(installAntigravityHooks:)
                keyEquivalent:@""];
    [appMenu addItemWithTitle:@"Remove Antigravity Hooks…"
                       action:@selector(removeAntigravityHooks:)
                keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];
    // Hands a change to Claude Code in a terminal of mutible's own source
    // folder, then restarts into the build (ChangePanel.h).
    NSMenuItem *change = [[NSMenuItem alloc] initWithTitle:@"Request a Change to mutible…"
                                                    action:@selector(requestChange:)
                                             keyEquivalent:@"k"];
    change.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [appMenu addItem:change];
    // Ad hoc, as VS Code's Reload Window: no key of its own (Cmd+R refreshes
    // the file tree); the palette and the status bar's ↻ reach it.
    [appMenu addItemWithTitle:@"Restart mutible"
                       action:@selector(restartMutible:)
                keyEquivalent:@""];
    [appMenu addItem:[NSMenuItem separatorItem]];
    [appMenu addItemWithTitle:@"Quit Mutible"
                       action:@selector(terminate:)
                keyEquivalent:@"q"];
    appItem.submenu = appMenu;

    // File menu. Each menu opens with what people click (opening, saving,
    // closing, exporting); the commands people reach by key or from a right
    // click are in submenus at its foot (2026-11-28, the owner's), every key
    // kept: a menu key works from a submenu as from the top.
    NSMenuItem *fileItem = [[NSMenuItem alloc] init];
    [menubar addItem:fileItem];
    NSMenu *fileMenu = [[NSMenu alloc] initWithTitle:@"File"];
    // Cmd+N is New File and Shift+Cmd+N New Window, as in VS Code (New
    // Window keeps Option+Cmd+N too). In the file tree Shift+Cmd+N is New
    // Folder, which the key monitor runs before the menu sees the key.
    [fileMenu addItemWithTitle:@"New File…"
                        action:@selector(newFile:)
                 keyEquivalent:@"n"];
    NSMenuItem *newWindow =
        [[NSMenuItem alloc] initWithTitle:@"New Window"
                                   action:@selector(newWindow:) keyEquivalent:@"n"];
    newWindow.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [fileMenu addItem:newWindow];
    // A window of one pane each, as the Dock icon's menu opens them
    // (EditorController+PaneWindow.mm), and the browser window on a new tab.
    [fileMenu addItemWithTitle:@"New Terminal Window" action:@selector(newTerminalWindow:)
                 keyEquivalent:@""];
    [fileMenu addItemWithTitle:@"New Browser Window" action:@selector(newBrowserWindow:)
                 keyEquivalent:@""];
    [fileMenu addItemWithTitle:@"New File Explorer Window" action:@selector(newFileExplorerWindow:)
                 keyEquivalent:@""];
    [fileMenu addItemWithTitle:@"Agents Dashboard" action:@selector(showAgentsDashboard:)
                 keyEquivalent:@""];
    [fileMenu addItemWithTitle:@"Open Folder…"
                        action:@selector(openFolder:)
                 keyEquivalent:@"o"];
    // The folders opened before (RecentFolders.h), and Ctrl+R, VS Code's
    // key, for the same list in the palette.
    NSMenuItem *recentItem = [[NSMenuItem alloc] initWithTitle:@"Open Recent" action:nil
                                                 keyEquivalent:@""];
    NSMenu *recentMenu = [[NSMenu alloc] initWithTitle:@"Open Recent"];
    MCInstallRecentFoldersMenu(recentMenu);
    recentItem.submenu = recentMenu;
    [fileMenu addItem:recentItem];
    NSMenuItem *openRecent = [[NSMenuItem alloc] initWithTitle:@"Open Recent…"
                                                        action:@selector(openRecent:)
                                                 keyEquivalent:@"r"];
    openRecent.keyEquivalentModifierMask = NSEventModifierFlagControl;
    [fileMenu addItem:openRecent];
    // A folder above the window's: in a window of its own, or this window
    // widened to it (EditorController+ParentFolder.mm). No key: VS Code
    // has no such command.
    [fileMenu addItemWithTitle:@"Open Parent Folder…"
                        action:@selector(openParentFolder:) keyEquivalent:@""];
    // A new temporary workspace, or one kept with something in it
    // (EditorController+Scratch.mm). No key: VS Code has no such command.
    [fileMenu addItemWithTitle:@"Open Temporary Workspace…"
                        action:@selector(openTemporaryWorkspace:) keyEquivalent:@""];
    [fileMenu addItem:[NSMenuItem separatorItem]];
    [fileMenu addItemWithTitle:@"Save"
                        action:@selector(saveCurrentFile:)
                 keyEquivalent:@"s"];
    // VS Code's Save As key, Shift+Cmd+S, is Export PDF here.
    [fileMenu addItemWithTitle:@"Save As…"
                        action:@selector(saveFileAs:) keyEquivalent:@""];
    NSMenuItem *saveAll = [[NSMenuItem alloc] initWithTitle:@"Save All"
                                                     action:@selector(saveAllFiles:)
                                              keyEquivalent:@"s"];
    saveAll.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [fileMenu addItem:saveAll];
    [fileMenu addItem:[NSMenuItem separatorItem]];

    // Cmd+W closes what has the keyboard: the tab on show, or the terminal
    // or browser panel. The title says which (validateMenuItem:).
    [fileMenu addItemWithTitle:@"Close Tab"
                        action:@selector(closeFocused:)
                 keyEquivalent:@"w"];
    // VS Code's Shift+Cmd+T is Toggle Terminal here, so Option joins it.
    NSMenuItem *reopen =
        [[NSMenuItem alloc] initWithTitle:@"Reopen Closed Tab"
                                   action:@selector(reopenClosedTab:) keyEquivalent:@"t"];
    reopen.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption;
    [fileMenu addItem:reopen];
    // Cmd+Shift+W closes the whole window, asking about unsaved tabs first.
    NSMenuItem *closeWindow =
        [[NSMenuItem alloc] initWithTitle:@"Close Window"
                                   action:@selector(performClose:)
                            keyEquivalent:@"w"];
    closeWindow.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [fileMenu addItem:closeWindow];
    [fileMenu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *exportPDF =
        [[NSMenuItem alloc] initWithTitle:@"Export PDF…"
                                   action:@selector(exportPDF:) keyEquivalent:@"s"];
    exportPDF.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [fileMenu addItem:exportPDF];
    // A Markdown file as a standalone page; VS Code has no export, so no key.
    [fileMenu addItemWithTitle:@"Export as HTML…"
                        action:@selector(exportMarkdownHtml:) keyEquivalent:@""];
    [fileMenu addItem:[NSMenuItem separatorItem]];

    // Two files side by side: the two tree rows or tabs selected by
    // Command-click (EditorController+MultiSelect.mm). Option+Cmd+D is the
    // system's Dock hiding, so Option+Shift+Cmd+D.
    NSMenuItem *compareSel = [[NSMenuItem alloc] initWithTitle:@"Compare Selected"
                                                        action:@selector(compareSelected:)
                                                 keyEquivalent:@"d"];
    compareSel.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption;
    [fileMenu addItem:compareSel];
    [fileMenu addItem:[NSMenuItem separatorItem]];

    // The rest of the tab's right click menu, for the tab on show.
    NSMenu *tabsMenu = MCAddSubmenu(fileMenu, @"Tabs");
    NSMenuItem *closeOthers = [[NSMenuItem alloc] initWithTitle:@"Close Other Tabs"
                                                         action:@selector(closeOtherTabs:)
                                                  keyEquivalent:@"t"];
    closeOthers.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [tabsMenu addItem:closeOthers];
    [tabsMenu addItemWithTitle:@"Close Tabs to the Right"
                        action:@selector(closeTabsToTheRight:) keyEquivalent:@""];
    [tabsMenu addItemWithTitle:@"Close All Tabs"
                        action:@selector(closeAllTabs:) keyEquivalent:@""];
    // The preview tab (its title in italics) as an ordinary one, as VS
    // Code's Keep Editor; its key there is a Cmd+K chord, none here.
    [tabsMenu addItemWithTitle:@"Keep Open"
                        action:@selector(keepActiveTabOpen:) keyEquivalent:@""];
    [tabsMenu addItem:[NSMenuItem separatorItem]];
    // A tab's right click menu, for the tab on show (VS Code's names).
    [tabsMenu addItemWithTitle:@"Copy Path of Active File"
                        action:@selector(copyActiveFilePath:) keyEquivalent:@""];
    [tabsMenu addItemWithTitle:@"Copy Relative Path of Active File"
                        action:@selector(copyActiveFileRelativePath:) keyEquivalent:@""];
    [tabsMenu addItemWithTitle:@"Reveal Active File in Finder"
                        action:@selector(revealActiveFileInFinder:) keyEquivalent:@""];
    [tabsMenu addItemWithTitle:@"Reveal Active File in File Tree"
                        action:@selector(revealActiveFileInTree:) keyEquivalent:@""];

    // The file tree's commands, on its clicked or selected row (else the
    // open folder), as in its right click menu. Their keys (Shift+Cmd+N,
    // F2, Cmd+Delete) are the tree's alone, so none sits on its item.
    NSMenu *treeMenu = MCAddSubmenu(fileMenu, @"File Tree");
    [treeMenu addItemWithTitle:@"New Folder…"
                        action:@selector(newFolder:) keyEquivalent:@""];
    [treeMenu addItemWithTitle:@"Rename…"
                        action:@selector(renameSelected:) keyEquivalent:@""];
    // No key equivalent: a menu key works from every pane, and Cmd+Delete
    // in the editor or a text field deletes to the start of the line. The
    // file tree takes Cmd+Delete itself (ClickOutline keyDown:).
    [treeMenu addItemWithTitle:@"Move to Trash"
                        action:@selector(deleteSelected:) keyEquivalent:@""];
    [treeMenu addItemWithTitle:@"Reveal in Finder"
                        action:@selector(revealInFinder:) keyEquivalent:@""];
    [treeMenu addItemWithTitle:@"Copy Path"
                        action:@selector(copyPath:) keyEquivalent:@""];
    [treeMenu addItemWithTitle:@"Copy Relative Path"
                        action:@selector(copyRelativePath:) keyEquivalent:@""];
    [treeMenu addItemWithTitle:@"Refresh File Tree"
                        action:@selector(refreshTree:) keyEquivalent:@"r"];
    [treeMenu addItem:[NSMenuItem separatorItem]];
    // The tree rooted at one folder or several, and back
    // (EditorController+TreeFocus.mm).
    [treeMenu addItemWithTitle:@"Focus on Folder"
                        action:@selector(focusOnFolder:) keyEquivalent:@""];
    [treeMenu addItemWithTitle:@"Add to Focus"
                        action:@selector(addFolderToFocus:) keyEquivalent:@""];
    [treeMenu addItemWithTitle:@"Add Folder to Focus…"
                        action:@selector(chooseFolderToAddToFocus:) keyEquivalent:@""];
    [treeMenu addItemWithTitle:@"Show Whole Folder in Tree"
                        action:@selector(showWholeFolderInTree:) keyEquivalent:@""];

    // Web bookmarks (.url files in the bookmark folder). Cmd+D does the
    // first while the browser has the keyboard (the pane's own
    // saveBookmarkFromPage:, a page key), so the key stays the editor's Add
    // Next Occurrence; the tree's folder item repeats its right click.
    NSMenu *webMarks = MCAddSubmenu(fileMenu, @"Browser Bookmarks");
    [webMarks addItemWithTitle:@"Save Page as Bookmark"
                        action:@selector(saveBrowserBookmark:) keyEquivalent:@""];
    [webMarks addItemWithTitle:@"Save All Tabs as Bookmarks"
                        action:@selector(saveBrowserTabsAsBookmarks:) keyEquivalent:@""];
    [webMarks addItemWithTitle:@"Open All in Browser Tabs"
                        action:@selector(openBookmarksInTabs:) keyEquivalent:@""];

    fileItem.submenu = fileMenu;

    // Edit menu (gives Copy/Select-All to the text view for free): the
    // clipboard, the folder's searches, the agents and formatting first;
    // the editor's keyboard commands in submenus at its foot.
    NSMenuItem *editItem = [[NSMenuItem alloc] init];
    [menubar addItem:editItem];
    NSMenu *editMenu = [[NSMenu alloc] initWithTitle:@"Edit"];
    [editMenu addItemWithTitle:@"Undo" action:@selector(undo:) keyEquivalent:@"z"];
    NSMenuItem *redo = [editMenu addItemWithTitle:@"Redo"
                                           action:@selector(redo:)
                                    keyEquivalent:@"z"];
    redo.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [editMenu addItem:[NSMenuItem separatorItem]];
    [editMenu addItemWithTitle:@"Cut" action:@selector(cut:) keyEquivalent:@"x"];
    [editMenu addItemWithTitle:@"Copy" action:@selector(copy:) keyEquivalent:@"c"];
    [editMenu addItemWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@"v"];
    [editMenu addItemWithTitle:@"Select All"
                        action:@selector(selectAll:) keyEquivalent:@"a"];
    [editMenu addItem:[NSMenuItem separatorItem]];

    // Find and replace in the file, as the Mac's Edit > Find. The items send
    // performTextFinderAction: with the NSTextFinderAction value as the tag,
    // which the editor (its find bar, EditorFind.h), a terminal (find, next
    // and previous) and the diff view (NSTextFinder) each answer. VS Code's
    // keys, except Replace's Shift+Cmd+1, which is Go to Tab 1 here and
    // Replace only while the find bar has the keyboard (the bar takes it
    // first).
    NSMenu *findMenu = MCAddSubmenu(editMenu, @"Find");
    NSMenuItem *find = [findMenu addItemWithTitle:@"Find…"
                                           action:@selector(performTextFinderAction:)
                                    keyEquivalent:@"f"];
    find.tag = NSTextFinderActionShowFindInterface;
    NSMenuItem *replace = [findMenu addItemWithTitle:@"Replace…"
                                              action:@selector(performTextFinderAction:)
                                       keyEquivalent:@"f"];
    replace.tag = NSTextFinderActionShowReplaceInterface;
    replace.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    NSMenuItem *findNext = [findMenu addItemWithTitle:@"Find Next"
                                               action:@selector(performTextFinderAction:)
                                        keyEquivalent:@"g"];
    findNext.tag = NSTextFinderActionNextMatch;
    NSMenuItem *findPrev = [findMenu addItemWithTitle:@"Find Previous"
                                               action:@selector(performTextFinderAction:)
                                        keyEquivalent:@""];
    // Its Shift+Cmd+G is a find bar's own (Commands.cpp): as a menu key it
    // would take Toggle Source Control's from every pane.
    findPrev.tag = NSTextFinderActionPreviousMatch;
    NSMenuItem *useSelection = [findMenu addItemWithTitle:@"Use Selection for Find"
                                                   action:@selector(performTextFinderAction:)
                                            keyEquivalent:@"e"];
    useSelection.tag = NSTextFinderActionSetSearchString;
    NSMenuItem *replaceOne = [findMenu addItemWithTitle:@"Replace"
                                                 action:@selector(performTextFinderAction:)
                                          keyEquivalent:@""];
    replaceOne.tag = NSTextFinderActionReplaceAndFind;
    NSMenuItem *replaceAll = [findMenu addItemWithTitle:@"Replace All"
                                                 action:@selector(performTextFinderAction:)
                                          keyEquivalent:@"\r"];
    replaceAll.tag = NSTextFinderActionReplaceAll;
    replaceAll.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    // The editor's find bar and Find in Folder each answer these for
    // themselves (EditorController and SearchPanel, as window delegates).
    NSMenu *findOptions = MCAddSubmenu(editMenu, @"Find Options");
    // Find in Selection has no key here: VS Code's Option+Cmd+L is Toggle
    // Task's, so the find bar takes it only while one of its fields has the
    // keyboard.
    NSString *const optionTitles[] = {@"Match Case", @"Match Whole Word", @"Use Regular Expression",
                                      @"Preserve Case", @"Find in Selection"};
    NSString *const optionKeys[] = {@"c", @"w", @"r", @"p", @""};
    SEL const optionActions[] = {@selector(toggleFindMatchCase:), @selector(toggleFindWholeWord:),
                                 @selector(toggleFindRegex:), @selector(toggleFindPreserveCase:),
                                 @selector(toggleFindInSelection:)};
    for (int i = 0; i < 5; i++) {
        NSMenuItem *it = [findOptions addItemWithTitle:optionTitles[i] action:optionActions[i]
                                         keyEquivalent:optionKeys[i]];
        if (optionKeys[i].length)
            it.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    }

    // VS Code's multi-cursor keys on the Mac, answered by the editor's text
    // view (CodeTextView) through the responder chain, so they are enabled
    // only while it has the keyboard.
    NSMenu *cursorsMenu = MCAddSubmenu(editMenu, @"Cursors and Selection");
    [cursorsMenu addItemWithTitle:@"Add Next Occurrence"
                           action:@selector(addNextOccurrence:) keyEquivalent:@"d"];
    // VS Code's Cmd+L, before Select All Occurrences' Shift+Cmd+L. Enabled
    // while the editor's text view has the keyboard, as the items here.
    [cursorsMenu addItemWithTitle:@"Select Line"
                           action:@selector(expandLineSelection:) keyEquivalent:@"l"];
    NSMenuItem *allOccurrences =
        [[NSMenuItem alloc] initWithTitle:@"Select All Occurrences"
                                   action:@selector(selectAllOccurrences:) keyEquivalent:@"l"];
    allOccurrences.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [cursorsMenu addItem:allOccurrences];
    NSMenuItem *cursorAbove =
        [[NSMenuItem alloc] initWithTitle:@"Add Cursor Above"
                                   action:@selector(addCursorAbove:)
                            keyEquivalent:[NSString stringWithFormat:@"%C",
                                              (unichar)NSUpArrowFunctionKey]];
    cursorAbove.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [cursorsMenu addItem:cursorAbove];
    NSMenuItem *cursorBelow =
        [[NSMenuItem alloc] initWithTitle:@"Add Cursor Below"
                                   action:@selector(addCursorBelow:)
                            keyEquivalent:[NSString stringWithFormat:@"%C",
                                              (unichar)NSDownArrowFunctionKey]];
    cursorBelow.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [cursorsMenu addItem:cursorBelow];
    [editMenu addItem:[NSMenuItem separatorItem]];

    NSMenuItem *findInFolder =
        [[NSMenuItem alloc] initWithTitle:@"Find in Folder…"
                                   action:@selector(openSearch:) keyEquivalent:@"f"];
    findInFolder.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [editMenu addItem:findInFolder];
    // VS Code's Replace in Files is Shift+Cmd+H, which is the hints here.
    NSMenuItem *replaceInFolder =
        [[NSMenuItem alloc] initWithTitle:@"Replace in Folder…"
                                   action:@selector(openReplaceInFolder:) keyEquivalent:@"f"];
    replaceInFolder.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption;
    [editMenu addItem:replaceInFolder];
    // Shift+Cmd+D ("to do"): Shift+Cmd+L is VS Code's Select All
    // Occurrences, and VS Code's Shift+Cmd+D opens its debugger, which
    // mutible has no counterpart for.
    NSMenuItem *todos =
        [[NSMenuItem alloc] initWithTitle:@"TODOs in Folder…"
                                   action:@selector(showTodos:) keyEquivalent:@"d"];
    todos.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [editMenu addItem:todos];
    [editMenu addItem:[NSMenuItem separatorItem]];

    // VS Code's inline chat key. It works from every pane, and every window:
    // what has the keyboard decides what the agent does (AgentPanel.h).
    [editMenu addItemWithTitle:@"Inline Agent…"
                        action:@selector(inlineAgent:) keyEquivalent:@"i"];
    // Claude Code on a fresh worktree from a prompt (AgentTaskBar.h).
    // Option+Shift+Cmd+A, beside the Agents panel's Shift+Cmd+A.
    NSMenuItem *agentTask = [[NSMenuItem alloc] initWithTitle:@"New Agent Task…"
                                                       action:@selector(newAgentTask:)
                                                keyEquivalent:@"a"];
    agentTask.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift | NSEventModifierFlagOption;
    [editMenu addItem:agentTask];
    // The Claude Code extension's Option+K: the file and line at the cursor
    // in Claude Code's prompt (AtMention.h). Without Command it is also a
    // character (˚ on a US keyboard), typed outside the editor; Option+Cmd+K,
    // the extension's key for its terminal, goes on a hidden item beside it.
    NSMenuItem *mention = [[NSMenuItem alloc] initWithTitle:@"Insert @-Mention in Claude Code"
                                                     action:@selector(insertAtMention:)
                                              keyEquivalent:@"k"];
    mention.keyEquivalentModifierMask = NSEventModifierFlagOption;
    [editMenu addItem:mention];
    [editMenu addItem:[NSMenuItem separatorItem]];

    [editMenu addItemWithTitle:@"Toggle Comment"
                        action:@selector(toggleComment:) keyEquivalent:@"/"];
    // VS Code's key on the Mac. It has no Command, so it is also a character
    // (Ï on a US keyboard); the key monitor above lets it type that outside
    // the editor. Insert @-Mention in Claude Code's Option+K is the same.
    NSMenuItem *format = [[NSMenuItem alloc] initWithTitle:@"Format Document"
                                                    action:@selector(formatDocument:)
                                             keyEquivalent:@"f"];
    format.keyEquivalentModifierMask = NSEventModifierFlagOption | NSEventModifierFlagShift;
    [editMenu addItem:format];
    // format.on-save on or off, checked while on (FormatOnSave.h). No key,
    // as in VS Code.
    [editMenu addItem:MCFormatOnSaveMenuItem()];
    [editMenu addItem:[NSMenuItem separatorItem]];

    // VS Code's Shift+Cmd+K with Control for Command, since Shift+Cmd+K is
    // Request a Change; VS Code's Indent Line and Outdent Line, and Insert
    // Line Below (its Insert Line Above, Shift+Cmd+Return, is Run File here).
    NSMenu *linesMenu = MCAddSubmenu(editMenu, @"Lines");
    NSMenuItem *deleteLine =
        [[NSMenuItem alloc] initWithTitle:@"Delete Line"
                                   action:@selector(deleteLine:) keyEquivalent:@"k"];
    deleteLine.keyEquivalentModifierMask = NSEventModifierFlagControl | NSEventModifierFlagShift;
    [linesMenu addItem:deleteLine];
    [linesMenu addItemWithTitle:@"Indent Lines" action:@selector(indentLines:) keyEquivalent:@"]"];
    [linesMenu addItemWithTitle:@"Outdent Lines" action:@selector(outdentLines:) keyEquivalent:@"["];
    [linesMenu addItemWithTitle:@"Insert Line Below"
                         action:@selector(insertLineBelow:) keyEquivalent:@"\r"];
    [linesMenu addItemWithTitle:@"Insert Line Above"
                         action:@selector(insertLineAbove:) keyEquivalent:@""];
    [linesMenu addItem:[NSMenuItem separatorItem]];
    // F9 as in Sublime Text (fn+F9 on a laptop keyboard): the selected
    // lines, or the keep-sorted block around the caret.
    NSString *f9 = [NSString stringWithFormat:@"%C", (unichar)NSF9FunctionKey];
    NSMenuItem *sortLines = [[NSMenuItem alloc] initWithTitle:@"Sort Lines"
                                                       action:@selector(sortLines:)
                                                keyEquivalent:f9];
    sortLines.keyEquivalentModifierMask = 0;
    [linesMenu addItem:sortLines];
    NSMenuItem *fixSorted = [[NSMenuItem alloc] initWithTitle:@"Sort keep-sorted Blocks"
                                                       action:@selector(fixKeepSorted:)
                                                keyEquivalent:f9];
    fixSorted.keyEquivalentModifierMask = NSEventModifierFlagShift;
    [linesMenu addItem:fixSorted];

    // The language server's commands at the cursor.
    NSMenu *codeMenu = MCAddSubmenu(editMenu, @"Code");
    // Language server completion. Ctrl+Space is also the system shortcut for
    // switching input sources when more than one is enabled; Option+Esc
    // (the text view's complete:) reaches the same list either way.
    NSMenuItem *complete =
        [[NSMenuItem alloc] initWithTitle:@"Complete"
                                   action:@selector(triggerCompletion:)
                            keyEquivalent:@" "];
    complete.keyEquivalentModifierMask = NSEventModifierFlagControl;
    [codeMenu addItem:complete];
    // Option+Cmd+I: Cmd+I is VS Code's inline chat key, and the agent's here.
    NSMenuItem *hover = [[NSMenuItem alloc] initWithTitle:@"Show Hover Info"
                                                   action:@selector(showHoverInfo:)
                                            keyEquivalent:@"i"];
    hover.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [codeMenu addItem:hover];
    // VS Code's keys: F2 (fn+F2 on a laptop) renames the name at the cursor,
    // or in the file tree the selected file; Cmd+. lists the quick fixes.
    // Both are also caught by the key monitor above, so the editor gets
    // them first and Cmd+. stays cancel everywhere else.
    NSMenuItem *renameSymbol =
        [[NSMenuItem alloc] initWithTitle:@"Rename Symbol…"
                                   action:@selector(renameSymbol:)
                            keyEquivalent:[NSString stringWithFormat:@"%C",
                                              (unichar)NSF2FunctionKey]];
    renameSymbol.keyEquivalentModifierMask = 0;
    [codeMenu addItem:renameSymbol];
    [codeMenu addItemWithTitle:@"Quick Fix…"
                        action:@selector(showQuickFixes:) keyEquivalent:@"."];
    // VS Code's key. Like Format Document it has no Command, so it is also
    // a character (Ø on a US keyboard), which the key monitor above lets it
    // type outside the editor.
    NSMenuItem *organize = [[NSMenuItem alloc] initWithTitle:@"Organize Imports"
                                                      action:@selector(organizeImports:)
                                               keyEquivalent:@"o"];
    organize.keyEquivalentModifierMask = NSEventModifierFlagOption | NSEventModifierFlagShift;
    [codeMenu addItem:organize];

    NSMenu *markdownMenu = MCAddSubmenu(editMenu, @"Markdown");
    // Option+Cmd+L: Cmd+L went to Select Line, VS Code's.
    NSMenuItem *task = [[NSMenuItem alloc] initWithTitle:@"Toggle Task"
                                                  action:@selector(toggleTask:)
                                           keyEquivalent:@"l"];
    task.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [markdownMenu addItem:task];
    // No keys: markdown-all-in-one's Cmd+B and Cmd+I are the sidebar and
    // the inline agent here, as in VS Code itself.
    [markdownMenu addItemWithTitle:@"Toggle Bold" action:@selector(toggleBold:) keyEquivalent:@""];
    [markdownMenu addItemWithTitle:@"Toggle Italic" action:@selector(toggleItalic:)
                     keyEquivalent:@""];
    // A Graphviz graph's picture (GraphvizPage.h), on what is selected in
    // it. Their keys are the picture's own while it has the keyboard
    // (Command+Return, F2 and Command+Delete are the registry's page keys;
    // Return and Delete the picture's), so the editor keeps those keys.
    NSMenu *graphvizMenu = MCAddSubmenu(editMenu, @"Graphviz");
    [graphvizMenu addItemWithTitle:@"Add Node" action:@selector(graphvizAddNode:) keyEquivalent:@""];
    [graphvizMenu addItemWithTitle:@"Edit Label" action:@selector(graphvizEditLabel:) keyEquivalent:@""];
    [graphvizMenu addItemWithTitle:@"Rename Node…" action:@selector(graphvizRename:) keyEquivalent:@""];
    [graphvizMenu addItemWithTitle:@"Delete Node or Edge" action:@selector(graphvizDelete:) keyEquivalent:@""];
    [graphvizMenu addItemWithTitle:@"Show in Source" action:@selector(graphvizShowSelectionInSource:)
                     keyEquivalent:@""];
    [graphvizMenu addItem:[NSMenuItem separatorItem]];
    [graphvizMenu addItemWithTitle:@"Add Invisible Node" action:@selector(graphvizAddInvisibleNode:)
                     keyEquivalent:@""];
    // "Make Visible" while what is selected is invisible.
    [graphvizMenu addItemWithTitle:@"Make Invisible" action:@selector(graphvizToggleInvisible:)
                     keyEquivalent:@""];
    [graphvizMenu addItemWithTitle:@"Same Rank" action:@selector(graphvizSameRank:) keyEquivalent:@""];
    [graphvizMenu addItemWithTitle:@"Remove from Same Rank" action:@selector(graphvizRemoveFromRank:)
                     keyEquivalent:@""];
    editItem.submenu = editMenu;

    // View menu: the palette and the hints, the session in a browser, the
    // panes and panels, the previews, how the text shows, and the theme;
    // everything else in submenus at its foot. The keymap suite holds Show
    // Session in Browser and Toggle Terminal among its first six items.
    NSMenuItem *viewItem = [[NSMenuItem alloc] init];
    [menubar addItem:viewItem];
    NSMenu *viewMenu = [[NSMenu alloc] initWithTitle:@"View"];
    // Shift+Cmd+P as in VS Code: every menu command by name (PalettePanel.h).
    NSMenuItem *palette =
        [[NSMenuItem alloc] initWithTitle:@"Command Palette…"
                                   action:@selector(showCommandPalette:)
                            keyEquivalent:@"p"];
    palette.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [viewMenu addItem:palette];
    NSMenuItem *hints =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Shortcut Hints"
                                   action:@selector(toggleHints:)
                            keyEquivalent:@"h"];
    hints.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [viewMenu addItem:hints];
    [viewMenu addItem:[NSMenuItem separatorItem]];

    // The window's tabs on the session's host, read-only in the default
    // browser (editor.session-host; SessionBrowser.h).
    [viewMenu addItemWithTitle:@"Show Session in Browser…"
                        action:@selector(showSessionInBrowser:)
                 keyEquivalent:@""];
    [viewMenu addItemWithTitle:@"Copy Session Browser Link"
                        action:@selector(copySessionBrowserLink:)
                 keyEquivalent:@""];
    [viewMenu addItem:[NSMenuItem separatorItem]];

    // The window's panes: the sidebar first, so Cmd+B's item comes before
    // Shift+Cmd+B's (see "Plain keys first" above BuildMenu).
    NSMenuItem *sidebar =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Sidebar"
                                   action:@selector(toggleSidebarVisibility:)
                            keyEquivalent:@"b"];
    sidebar.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    [viewMenu addItem:sidebar];
    // Terminal: Shift+Cmd+T in the menu, like the other pane toggles; Ctrl+`
    // also works, caught by the local key monitor above.
    NSMenuItem *term =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Terminal"
                                   action:@selector(toggleTerminal:)
                            keyEquivalent:@"t"];
    term.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [viewMenu addItem:term];
    // Cmd+J too, VS Code's Toggle Panel (hidden: one item, two keys).
    NSMenuItem *term2 =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Terminal"
                                   action:@selector(toggleTerminal:)
                            keyEquivalent:@"j"];
    term2.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    term2.hidden = YES;
    term2.allowsKeyEquivalentWhenHidden = YES;
    [viewMenu addItem:term2];
    NSMenuItem *browser =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Browser"
                                   action:@selector(toggleBrowser:)
                            keyEquivalent:@"b"];
    browser.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [viewMenu addItem:browser];
    // Control+Command+I, VS Code's Open Chat: a conversation with the agent
    // in the browser's place (ConversationPane.h). Its title says when the
    // harness has no such server (MCConversationValidateMenuItem).
    NSMenuItem *conversation =
        [[NSMenuItem alloc] initWithTitle:@"Antigravity Conversation"
                                   action:@selector(toggleConversation:)
                            keyEquivalent:@"i"];
    conversation.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagControl;
    [viewMenu addItem:conversation];
    [viewMenu addItemWithTitle:@"New Conversation" action:@selector(newConversation:)
                 keyEquivalent:@""];
    [viewMenu addItemWithTitle:@"Open Past Conversation…" action:@selector(openPastConversation:)
                 keyEquivalent:@""];
    // Shift+Cmd+M as in VS Code: every problem the language servers report,
    // above the terminal.
    NSMenuItem *problems =
        [[NSMenuItem alloc] initWithTitle:@"Problems"
                                   action:@selector(toggleProblems:)
                            keyEquivalent:@"m"];
    problems.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [viewMenu addItem:problems];
    [viewMenu addItem:[NSMenuItem separatorItem]];

    // What can take the file tree's place in the sidebar (its row of
    // icons). Shift+Cmd+G, and Ctrl+Shift+G as in VS Code (on a hidden item the
    // keymap adds); a find bar's field takes Shift+Cmd+G as Find Previous.
    NSMenuItem *git =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Source Control"
                                   action:@selector(toggleSourceControl:)
                            keyEquivalent:@"g"];
    git.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [viewMenu addItem:git];
    // Shift+Cmd+A: the agent sessions that worked in the folder, in the
    // sidebar's place (AgentsPanel.h).
    NSMenuItem *agents =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Agents"
                                   action:@selector(toggleAgents:)
                            keyEquivalent:@"a"];
    agents.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [viewMenu addItem:agents];
    // What this window's terminals started and what runs in its folder, in
    // the sidebar's place (ProcessesPanel.h). Shift+Cmd+J, mutible's own.
    NSMenuItem *processes =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Processes"
                                   action:@selector(toggleProcesses:)
                            keyEquivalent:@"j"];
    processes.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [viewMenu addItem:processes];
    // Claude Code's /ide for each window (agent.ide-link; IdeLinkServer.h).
    [viewMenu addItem:MCIdeLinkMenuItem()];
    [viewMenu addItem:[NSMenuItem separatorItem]];

    // Shift+Cmd+V, VS Code's Markdown preview key (Shift+Cmd+P until 1.5.4).
    NSMenuItem *toggle =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Preview"
                                   action:@selector(togglePreview:)
                            keyEquivalent:@"v"];
    toggle.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [viewMenu addItem:toggle];
    // Control+Command+V, for VS Code's Cmd+K V chord: the page beside the
    // source of a Markdown, LaTeX or HTML file, which keeps the keyboard.
    NSMenuItem *side =
        [[NSMenuItem alloc] initWithTitle:@"Open Preview to the Side"
                                   action:@selector(toggleSidePreview:)
                            keyEquivalent:@"v"];
    side.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagControl;
    [viewMenu addItem:side];
    // Two editor groups side by side (EditorController+Groups.mm); the keys
    // come from the registry (Cmd+\, Ctrl+Cmd+Right and Left).
    [viewMenu addItemWithTitle:@"Split Editor" action:@selector(splitEditor:) keyEquivalent:@"\\"];
    [viewMenu addItem:[NSMenuItem separatorItem]];

    // Option+Z, VS Code's: long lines wrap or run on (editor.word-wrap).
    NSMenuItem *wrap = [[NSMenuItem alloc] initWithTitle:@"Word Wrap"
                                                  action:@selector(toggleWordWrap:)
                                           keyEquivalent:@"z"];
    wrap.keyEquivalentModifierMask = NSEventModifierFlagOption;
    [viewMenu addItem:wrap];
    // The language server's inlay hints on or off (editor.inlay-hints;
    // LspInlayHints.h). No key, as in VS Code.
    [viewMenu addItem:MCInlayHintsMenuItem()];
    // Who last changed each line, beside every line (EditorLineHistory.h);
    // resting on a line number shows it for that line either way. No key:
    // VS Code's git blame toggle has none.
    [viewMenu addItemWithTitle:@"Show Line History" action:@selector(toggleLineHistory:)
                 keyEquivalent:@""];
    // A Graphviz picture's invisible nodes and edges drawn ghosted, to
    // select and connect (graphviz.show-hidden; GraphvizPage.h). No key.
    [viewMenu addItemWithTitle:@"Show Hidden Nodes and Edges" action:@selector(toggleGraphvizHidden:)
                 keyEquivalent:@""];
    [viewMenu addItem:[NSMenuItem separatorItem]];

    // The editor's font, VS Code's keys: Cmd+= (and Shift+Cmd+=, Cmd++),
    // Cmd+-, and reset on Option+Cmd+0, since Cmd+0 focuses the file tree
    // as VS Code's focuses its side bar (Cmd+keypad 0, VS Code's reset, is
    // caught by the key monitor above). Answered by NSApp (EditorFont.h).
    // With a terminal's keyboard the key monitor runs the same keys as the
    // terminals' own zoom (Terminal > Zoom In) before the menu sees them.
    NSMenuItem *zoomIn =[[NSMenuItem alloc] initWithTitle:@"Zoom In"
                                                    action:@selector(editorZoomIn:)
                                             keyEquivalent:@"="];
    zoomIn.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    [viewMenu addItem:zoomIn];
    NSMenuItem *zoomIn2 = [[NSMenuItem alloc] initWithTitle:@"Zoom In"
                                                     action:@selector(editorZoomIn:)
                                              keyEquivalent:@"="];
    zoomIn2.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    zoomIn2.hidden = YES;
    zoomIn2.allowsKeyEquivalentWhenHidden = YES;
    [viewMenu addItem:zoomIn2];
    NSMenuItem *zoomOut = [[NSMenuItem alloc] initWithTitle:@"Zoom Out"
                                                     action:@selector(editorZoomOut:)
                                              keyEquivalent:@"-"];
    zoomOut.keyEquivalentModifierMask = NSEventModifierFlagCommand;
    [viewMenu addItem:zoomOut];
    NSMenuItem *zoomReset = [[NSMenuItem alloc] initWithTitle:@"Reset Zoom"
                                                       action:@selector(editorZoomReset:)
                                                keyEquivalent:@"0"];
    zoomReset.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [viewMenu addItem:zoomReset];
    [viewMenu addItem:[NSMenuItem separatorItem]];

    // VS Code's built-in color themes; the choice is the settings file's
    // theme line, so it stays one plain line there.
    NSMenuItem *themes = [[NSMenuItem alloc] initWithTitle:@"Theme" action:nil keyEquivalent:@""];
    themes.submenu = MCThemeSubmenu();
    [viewMenu addItem:themes];
    // The same as a right click's Adjust Settings, for each part of the window.
    NSMenuItem *adjust = [[NSMenuItem alloc] initWithTitle:@"Adjust Settings"
                                                    action:nil keyEquivalent:@""];
    adjust.submenu = MCAdjustSettingsSubmenu();
    [viewMenu addItem:adjust];
    [viewMenu addItem:[NSMenuItem separatorItem]];

    // Pushing and pulling (git.fetch, git.pull, git.push, git.sync), staging
    // everything, discarding and switching branches, with no keys, as in VS
    // Code; the panel's button and menus run them too.
    NSMenu *gitMenu = MCAddSubmenu(viewMenu, @"Source Control");
    // Every uncommitted change in one tab (ChangeReviewPage.h).
    [gitMenu addItemWithTitle:@"Review Changes" action:@selector(gitReviewChanges:)
                keyEquivalent:@""];
    [gitMenu addItem:[NSMenuItem separatorItem]];
    [gitMenu addItemWithTitle:@"Fetch" action:@selector(gitFetch:) keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Pull" action:@selector(gitPull:) keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Push" action:@selector(gitPush:) keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Sync" action:@selector(gitSync:) keyEquivalent:@""];
    [gitMenu addItem:[NSMenuItem separatorItem]];
    [gitMenu addItemWithTitle:@"Stage All Changes" action:@selector(gitStageAll:)
                keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Unstage All Changes" action:@selector(gitUnstageAll:)
                keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Discard Changes…" action:@selector(gitClean:) keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Undo Discard" action:@selector(gitUndoDiscard:)
                keyEquivalent:@""];
    [gitMenu addItem:[NSMenuItem separatorItem]];
    [gitMenu addItemWithTitle:@"Switch Branch…" action:@selector(gitCheckout:) keyEquivalent:@""];
    // Merging a branch in, and worktrees (git.merge, git.mergeAbort,
    // git.createWorktree), with no keys as in VS Code; New Agent Task again
    // beside Create Worktree, keyless (Edit's item has its key), since its
    // worktree is one too (round 13: the walkers looked for these here and
    // ran git merge and git worktree add in the terminal).
    [gitMenu addItemWithTitle:@"Merge Branch…" action:@selector(gitMerge:) keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Abort Merge" action:@selector(gitMergeAbort:) keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Create Worktree…" action:@selector(gitCreateWorktree:)
                keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"New Agent Task…" action:@selector(newAgentTask:) keyEquivalent:@""];
    // The last commit and the stash (git.commitAmend, git.undoCommit,
    // git.stashIncludeUntracked, git.stashPop), and the change bar on the
    // caret's line (git.revertChange, git.stageChange), with no keys.
    [gitMenu addItem:[NSMenuItem separatorItem]];
    [gitMenu addItemWithTitle:@"Commit and Amend" action:@selector(gitCommitAmend:)
                keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Undo Last Commit" action:@selector(gitUndoCommit:)
                keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Stash" action:@selector(gitStash:) keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Pop Stash" action:@selector(gitStashPop:) keyEquivalent:@""];
    [gitMenu addItem:[NSMenuItem separatorItem]];
    [gitMenu addItemWithTitle:@"Revert Change" action:@selector(revertChange:) keyEquivalent:@""];
    [gitMenu addItemWithTitle:@"Stage Change" action:@selector(stageChange:) keyEquivalent:@""];

    // The file tree's hidden files and columns, and its order.
    NSMenu *treeView = MCAddSubmenu(viewMenu, @"File Tree");
    NSMenuItem *hidden =
        [[NSMenuItem alloc] initWithTitle:@"Show Hidden Files"
                                   action:@selector(toggleHiddenFiles:)
                            keyEquivalent:@"."];
    hidden.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [treeView addItem:hidden];
    // Columns at the right of the file tree's rows, each on its own key:
    // sizes, when last saved (which also shows the open file's last save in
    // the status bar) and when created. Cmd+I alone is the inline agent,
    // and Option+Cmd+I Show Hover Info.
    for (NSMenuItem *it in MCTreeColumnMenuItems()) [treeView addItem:it];
    // The tree's order, as its right click menu's Sort By has it.
    NSMenuItem *sortTree = [[NSMenuItem alloc] initWithTitle:@"Sort File Tree By"
                                                      action:nil keyEquivalent:@""];
    sortTree.submenu = [EditorController treeSortMenu];
    [treeView addItem:sortTree];

    // The panes' sizes and the editor groups, by key mostly.
    NSMenu *panesMenu = MCAddSubmenu(viewMenu, @"Panes");
    NSMenuItem *editorPane =
        [[NSMenuItem alloc] initWithTitle:@"Toggle Editor"
                                   action:@selector(toggleEditor:)
                            keyEquivalent:@"e"];
    editorPane.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [panesMenu addItem:editorPane];
    // The pane with the keyboard takes the whole right area, and back.
    NSMenuItem *maximize = [[NSMenuItem alloc] initWithTitle:@"Maximize Pane"
                                                      action:@selector(toggleMaximizedPane:)
                                               keyEquivalent:@"m"];
    maximize.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagControl;
    [panesMenu addItem:maximize];
    [panesMenu addItem:[NSMenuItem separatorItem]];
    {
        const unichar right = NSRightArrowFunctionKey, left = NSLeftArrowFunctionKey;
        NSMenuItem *next = [panesMenu addItemWithTitle:@"Move Editor into Next Group"
                                                action:@selector(moveEditorToNextGroup:)
                                         keyEquivalent:[NSString stringWithCharacters:&right
                                                                               length:1]];
        NSMenuItem *previous = [panesMenu addItemWithTitle:@"Move Editor into Previous Group"
                                                    action:@selector(moveEditorToPreviousGroup:)
                                             keyEquivalent:[NSString stringWithCharacters:&left
                                                                                   length:1]];
        next.keyEquivalentModifierMask = previous.keyEquivalentModifierMask =
            NSEventModifierFlagControl | NSEventModifierFlagCommand;
    }

    // Folding (FoldView.h). VS Code's Option+Cmd+[ and ] are mutible's
    // previous and next terminal, and its other folding keys are Cmd+K
    // chords, which mutible has none of; so Control+Command with the
    // chord's second key: [ fold, ] unfold, L toggle, 0 fold all, J unfold
    // all, / fold comments, 1 to 7 a level. Answered by the editor's text
    // view while it has the keyboard.
    NSMenu *foldingMenu = MCAddSubmenu(viewMenu, @"Folding");
    const NSEventModifierFlags ctrlCmd = NSEventModifierFlagControl | NSEventModifierFlagCommand;
    NSMenuItem *(^addFold)(NSString *, SEL, NSString *) =
        ^NSMenuItem *(NSString *title, SEL action, NSString *key) {
            NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:title action:action
                                                 keyEquivalent:key];
            it.keyEquivalentModifierMask = key.length ? ctrlCmd : 0;
            [foldingMenu addItem:it];
            return it;
        };
    addFold(@"Fold", @selector(foldRegion:), @"[");
    addFold(@"Unfold", @selector(unfoldRegion:), @"]");
    addFold(@"Toggle Fold", @selector(toggleFold:), @"l");
    addFold(@"Fold Recursively", @selector(foldRecursively:), @"");
    addFold(@"Unfold Recursively", @selector(unfoldRecursively:), @"");
    [foldingMenu addItem:[NSMenuItem separatorItem]];
    addFold(@"Fold All", @selector(foldAll:), @"0");
    addFold(@"Unfold All", @selector(unfoldAll:), @"j");
    addFold(@"Fold All Comments", @selector(foldAllComments:), @"/");
    for (NSInteger level = 1; level <= 7; level++) {
        NSMenuItem *it = addFold([NSString stringWithFormat:@"Fold Level %ld", (long)level],
                                 @selector(foldLevel:),
                                 [NSString stringWithFormat:@"%ld", (long)level]);
        it.tag = level;
    }

    // The browser's page or a PDF (EditorController+ZoomFit.mm). Cmd+=,
    // Cmd+- and Cmd+0 do these while one has the keyboard or the pointer;
    // the keys stay off the items, which would take them from the editor.
    NSMenu *pageZoomMenu = MCAddSubmenu(viewMenu, @"Page Zoom");
    [pageZoomMenu addItemWithTitle:@"Zoom In" action:@selector(zoomPageIn:) keyEquivalent:@""];
    [pageZoomMenu addItemWithTitle:@"Zoom Out" action:@selector(zoomPageOut:) keyEquivalent:@""];
    [pageZoomMenu addItemWithTitle:@"Actual Size" action:@selector(zoomPageToActualSize:)
                     keyEquivalent:@""];
    [pageZoomMenu addItem:[NSMenuItem separatorItem]];
    [pageZoomMenu addItemWithTitle:@"Zoom to Fit Width" action:@selector(zoomPageToFitWidth:)
                     keyEquivalent:@""];
    [pageZoomMenu addItemWithTitle:@"Zoom to Fit Page" action:@selector(zoomPageToFit:)
                     keyEquivalent:@""];

    NSMenu *moreView = MCAddSubmenu(viewMenu, @"More");
    // Option+Cmd+J, LaTeX Workshop's SyncTeX from Cursor (forward search).
    NSMenuItem *lineInPDF =
        [[NSMenuItem alloc] initWithTitle:@"Show Line in PDF"
                                   action:@selector(showLineInPDF:)
                            keyEquivalent:@"j"];
    lineInPDF.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [moreView addItem:lineInPDF];
    // From anywhere. Cmd+T does the same while the browser has the keyboard
    // (the pane's own newBrowserTab:, a page key the key monitor runs).
    [moreView addItemWithTitle:@"New Browser Tab" action:@selector(openBrowserTab:)
                 keyEquivalent:@""];
    // The browsers Always Allow remembered for the session's pages: listed,
    // and forgotten (SessionBrowser.h).
    [moreView addItemWithTitle:@"Remembered Browsers…"
                        action:@selector(showRememberedBrowsers:)
                 keyEquivalent:@""];
    // Video and audio. Not Cmd+Return, which commits in the git panel's
    // message box, and not Space alone, which the tree and text need; the
    // player's own Space works once it has the focus (Cmd+1).
    NSMenuItem *play =
        [[NSMenuItem alloc] initWithTitle:@"Play/Pause"
                                   action:@selector(togglePlayback:)
                            keyEquivalent:@" "];
    play.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [moreView addItem:play];
    [moreView addItem:[NSMenuItem separatorItem]];
    // The right click's menu from the keyboard, for what has the keyboard:
    // Shift+F10 as on Windows and Linux, and Ctrl+Return (hidden), which a
    // text view would otherwise take for a Unicode line separator.
    NSMenuItem *contextMenu =
        [[NSMenuItem alloc] initWithTitle:@"Show Context Menu"
                                   action:@selector(showContextMenu:)
                            keyEquivalent:[NSString stringWithFormat:@"%C",
                                              (unichar)NSF10FunctionKey]];
    contextMenu.keyEquivalentModifierMask = NSEventModifierFlagShift;
    [moreView addItem:contextMenu];
    NSMenuItem *contextMenu2 =
        [[NSMenuItem alloc] initWithTitle:@"Show Context Menu"
                                   action:@selector(showContextMenu:)
                            keyEquivalent:@"\r"];
    contextMenu2.keyEquivalentModifierMask = NSEventModifierFlagControl;
    contextMenu2.hidden = YES;
    contextMenu2.allowsKeyEquivalentWhenHidden = YES;
    [moreView addItem:contextMenu2];

    viewItem.submenu = viewMenu;

    // Terminal menu: several terminals, and running the open file in one;
    // moving between them and arranging them in a submenu at its foot.
    NSMenuItem *termItem = [[NSMenuItem alloc] init];
    [menubar addItem:termItem];
    NSMenu *termMenu = [[NSMenu alloc] initWithTitle:@"Terminal"];
    // Ctrl+Shift+` as in VS Code; the key monitor above catches it, since a
    // shifted backtick is no clean key equivalent. Shown here for reference.
    NSMenuItem *newTerm =
        [[NSMenuItem alloc] initWithTitle:@"New Terminal"
                                   action:@selector(newTerminal:)
                            keyEquivalent:@"`"];
    newTerm.keyEquivalentModifierMask =
        NSEventModifierFlagControl | NSEventModifierFlagShift;
    [termMenu addItem:newTerm];
    // Cmd+\ is the terminal's while it has the keyboard (the key monitor
    // runs it there), Split Editor's elsewhere.
    [termMenu addItemWithTitle:@"Split Terminal"
                        action:@selector(splitTerminal:)
                 keyEquivalent:@""];
    // A terminal below the active one, in its column (no key, as VS Code).
    [termMenu addItemWithTitle:@"Split Terminal Down"
                        action:@selector(splitTerminalDown:)
                 keyEquivalent:@""];
    NSMenuItem *closeTerm =
        [[NSMenuItem alloc] initWithTitle:@"Close Terminal"
                                   action:@selector(closeTerminal:)
                            keyEquivalent:@"w"];
    closeTerm.keyEquivalentModifierMask =
        NSEventModifierFlagControl | NSEventModifierFlagShift;
    [termMenu addItem:closeTerm];
    [termMenu addItem:[NSMenuItem separatorItem]];
    // Not Cmd+Return, which commits in the git panel's message box.
    NSMenuItem *runFile =
        [[NSMenuItem alloc] initWithTitle:@"Run File"
                                   action:@selector(runCurrentFile:)
                            keyEquivalent:@"\r"];
    runFile.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [termMenu addItem:runFile];
    // The ▶ beside a test runs that one; this, the one the cursor is in.
    [termMenu addItemWithTitle:@"Run Test at Cursor"
                        action:@selector(runTestAtCursor:) keyEquivalent:@""];
    // Shift+Return in a Python file, which the key monitor runs (Keymap.h):
    // a menu key without Command would take Shift+Return from every field.
    [termMenu addItemWithTitle:@"Run Selection or Line in Python REPL"
                        action:@selector(runSelectionInTerminal:) keyEquivalent:@""];
    [termMenu addItem:[NSMenuItem separatorItem]];
    // A terminal whose Claude Code waits for an answer (TerminalAttention.h),
    // in any window.
    NSMenuItem *nextWaiting =
        [[NSMenuItem alloc] initWithTitle:@"Next Waiting Terminal"
                                   action:@selector(nextWaitingTerminal:)
                            keyEquivalent:@"w"];
    nextWaiting.keyEquivalentModifierMask =
        NSEventModifierFlagControl | NSEventModifierFlagCommand;
    [termMenu addItem:nextWaiting];
    // Cmd+K as in Terminal.app and VS Code. Answered by the terminal with
    // the keyboard (TerminalView clearTerminal:), so elsewhere it is off.
    [termMenu addItemWithTitle:@"Clear Terminal"
                        action:@selector(clearTerminal:)
                 keyEquivalent:@"k"];
    // Cmd+L as in Terminal.app: the last command and its output go
    // (TerminalView clearToPreviousMark:). The key is Select Line's in the
    // editor, so the key monitor runs it while a terminal has the keyboard.
    [termMenu addItemWithTitle:@"Clear to Previous Mark"
                        action:@selector(clearToPreviousMark:)
                 keyEquivalent:@""];
    // What the last command printed, from the shell integration's marks
    // (TerminalView copyLastCommandOutput:); no key, as in VS Code.
    [termMenu addItemWithTitle:@"Copy Last Command Output"
                        action:@selector(copyLastCommandOutput:)
                 keyEquivalent:@""];
    // The shown tab's active terminal: a name of the user's that wins over
    // the program's title. No key, as in VS Code.
    [termMenu addItemWithTitle:@"Rename Terminal…"
                        action:@selector(renameTerminal:)
                 keyEquivalent:@""];
    [termMenu addItem:[NSMenuItem separatorItem]];
    // The terminals' own zoom (EditorFont.h). Its keys are the editor's,
    // Cmd+=, Cmd+- and Option+Cmd+0, which the key monitor runs as these
    // while a terminal has the keyboard, so none is on the items.
    [termMenu addItemWithTitle:@"Zoom In" action:@selector(terminalZoomIn:) keyEquivalent:@""];
    [termMenu addItemWithTitle:@"Zoom Out" action:@selector(terminalZoomOut:) keyEquivalent:@""];
    [termMenu addItemWithTitle:@"Reset Zoom" action:@selector(terminalZoomReset:)
                 keyEquivalent:@""];
    [termMenu addItem:[NSMenuItem separatorItem]];

    NSMenu *termPanes = MCAddSubmenu(termMenu, @"Tabs and Panes");
    NSMenuItem *nextTerm =
        [[NSMenuItem alloc] initWithTitle:@"Next Terminal"
                                   action:@selector(nextTerminal:)
                            keyEquivalent:@"]"];
    nextTerm.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [termPanes addItem:nextTerm];
    NSMenuItem *prevTerm =
        [[NSMenuItem alloc] initWithTitle:@"Previous Terminal"
                                   action:@selector(previousTerminal:)
                            keyEquivalent:@"["];
    prevTerm.keyEquivalentModifierMask =
        NSEventModifierFlagCommand | NSEventModifierFlagOption;
    [termPanes addItem:prevTerm];
    [termPanes addItem:[NSMenuItem separatorItem]];
    // The tab's place in the strip (a drag there does the same). No keys,
    // as in VS Code.
    [termPanes addItemWithTitle:@"Move Terminal Left"
                         action:@selector(moveTerminalLeft:)
                  keyEquivalent:@""];
    [termPanes addItemWithTitle:@"Move Terminal Right"
                         action:@selector(moveTerminalRight:)
                  keyEquivalent:@""];
    [termPanes addItem:[NSMenuItem separatorItem]];
    // VS Code's Ctrl+Cmd+arrows, answered by the terminal panel with the
    // keyboard in one of its terminals (MCTerminalPanel resizeTerminalPane:),
    // so elsewhere they are off. The tag is the direction. Left and Right
    // are the editor's Move Editor into a Group elsewhere, so they stay off
    // these items and the key monitor runs them in a terminal.
    {
        NSString *const titles[] = {@"Resize Terminal Pane Left", @"Resize Terminal Pane Right",
                                    @"Resize Terminal Pane Up", @"Resize Terminal Pane Down"};
        const unichar arrows[] = {NSLeftArrowFunctionKey, NSRightArrowFunctionKey,
                                  NSUpArrowFunctionKey, NSDownArrowFunctionKey};
        for (int i = 0; i < 4; i++) {
            NSMenuItem *resize =
                [[NSMenuItem alloc] initWithTitle:titles[i]
                                           action:@selector(resizeTerminalPane:)
                                    keyEquivalent:[NSString stringWithCharacters:&arrows[i]
                                                                          length:1]];
            resize.keyEquivalentModifierMask =
                NSEventModifierFlagControl | NSEventModifierFlagCommand;
            if (i < 2) resize.keyEquivalent = @"";
            resize.tag = i + 1;
            [termPanes addItem:resize];
        }
    }
    termItem.submenu = termMenu;

    // Navigate menu: going to a file or a symbol, the language server's
    // jumps and an agent's tour first; the cursor's moves, the tabs, the
    // panes' focus and the next problem or change in submenus at its foot.
    NSMenuItem *navItem = [[NSMenuItem alloc] init];
    [menubar addItem:navItem];
    NSMenu *navMenu = [[NSMenu alloc] initWithTitle:@"Navigate"];
    // VS Code's key: Cmd+P lists the folder's files.
    [navMenu addItemWithTitle:@"Go to File…"
                       action:@selector(quickOpen:)
                keyEquivalent:@"p"];
    // VS Code's keys: Shift+Cmd+O the file's symbols ("@" in the palette),
    // Cmd+T the workspace's ("#"), from the language servers or, for the
    // file, the built-in outline.
    NSMenuItem *fileSymbol = [[NSMenuItem alloc] initWithTitle:@"Go to Symbol in File…"
                                                        action:@selector(goToSymbolInFile:)
                                                 keyEquivalent:@"o"];
    fileSymbol.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [navMenu addItem:fileSymbol];
    [navMenu addItemWithTitle:@"Go to Symbol in Workspace…"
                       action:@selector(goToSymbolInWorkspace:)
                keyEquivalent:@"t"];
    [navMenu addItem:[NSMenuItem separatorItem]];
    // F12 as in most editors (fn+F12 on a laptop keyboard); Cmd+click works too.
    NSMenuItem *definition =
        [[NSMenuItem alloc] initWithTitle:@"Go to Definition"
                                   action:@selector(goToDefinition:)
                            keyEquivalent:[NSString stringWithFormat:@"%C",
                                              (unichar)NSF12FunctionKey]];
    definition.keyEquivalentModifierMask = 0;
    [navMenu addItem:definition];
    NSMenuItem *references =
        [[NSMenuItem alloc] initWithTitle:@"Find All References"
                                   action:@selector(findReferences:)
                            keyEquivalent:[NSString stringWithFormat:@"%C",
                                              (unichar)NSF12FunctionKey]];
    references.keyEquivalentModifierMask = NSEventModifierFlagShift;
    [navMenu addItem:references];
    // An agent's tour (`mutible tour`): enabled only while one is on, and
    // the key monitor takes the keys only then, so Option+] still types ‘.
    [navMenu addItem:[NSMenuItem separatorItem]];
    NSMenuItem *nextStop = [[NSMenuItem alloc] initWithTitle:@"Next Tour Stop"
                                                      action:@selector(nextTourStop:)
                                               keyEquivalent:@"]"];
    nextStop.keyEquivalentModifierMask = NSEventModifierFlagOption;
    [navMenu addItem:nextStop];
    NSMenuItem *prevStop = [[NSMenuItem alloc] initWithTitle:@"Previous Tour Stop"
                                                      action:@selector(previousTourStop:)
                                               keyEquivalent:@"["];
    prevStop.keyEquivalentModifierMask = NSEventModifierFlagOption;
    [navMenu addItem:prevStop];
    [navMenu addItem:[NSMenuItem separatorItem]];

    // The cursor's own moves, by key.
    NSMenu *cursorMenu = MCAddSubmenu(navMenu, @"Cursor");
    // VS Code's key: Ctrl+G asks for a line (the key monitor leaves Ctrl+G
    // to a program on the terminal grid).
    NSMenuItem *goLine = [[NSMenuItem alloc] initWithTitle:@"Go to Line…"
                                                    action:@selector(goToLinePrompt:)
                                             keyEquivalent:@"g"];
    goLine.keyEquivalentModifierMask = NSEventModifierFlagControl;
    [cursorMenu addItem:goLine];
    // VS Code's Go to Bracket. Shift+Cmd+\ (Cmd+\ splits the terminal).
    NSMenuItem *goBracket = [[NSMenuItem alloc] initWithTitle:@"Go to Bracket"
                                                       action:@selector(goToBracket:)
                                                keyEquivalent:@"\\"];
    goBracket.keyEquivalentModifierMask = NSEventModifierFlagCommand | NSEventModifierFlagShift;
    [cursorMenu addItem:goBracket];
    [cursorMenu addItem:[NSMenuItem separatorItem]];
    // Ctrl+- and Ctrl+Shift+-, VS Code's Mac keys. A program on the
    // terminal's grid gets Ctrl+- instead (TerminalGridView claims Ctrl).
    NSMenuItem *back = [[NSMenuItem alloc] initWithTitle:@"Go Back"
                                                  action:@selector(navigateBack:)
                                           keyEquivalent:@"-"];
    back.keyEquivalentModifierMask = NSEventModifierFlagControl;
    [cursorMenu addItem:back];
    NSMenuItem *forward = [[NSMenuItem alloc] initWithTitle:@"Go Forward"
                                                     action:@selector(navigateForward:)
                                              keyEquivalent:@"-"];
    forward.keyEquivalentModifierMask = NSEventModifierFlagControl | NSEventModifierFlagShift;
    [cursorMenu addItem:forward];

    // The keyboard to a pane, by key.
    NSMenu *focusMenu = MCAddSubmenu(navMenu, @"Focus");
    [focusMenu addItemWithTitle:@"Focus File Tree"
                         action:@selector(focusTree:)
                  keyEquivalent:@"0"];
    [focusMenu addItemWithTitle:@"Focus First Editor Group"
                         action:@selector(focusFirstEditorGroup:)
                  keyEquivalent:@"1"];
    [focusMenu addItemWithTitle:@"Focus Second Editor Group"
                         action:@selector(focusSecondEditorGroup:)
                  keyEquivalent:@"2"];
    [focusMenu addItemWithTitle:@"Focus Terminal"
                         action:@selector(focusTerminal:)
                  keyEquivalent:@""];
    [focusMenu addItemWithTitle:@"Focus Browser"
                         action:@selector(focusBrowser:)
                  keyEquivalent:@"3"];

    // Tabs. Each action has a second key on a hidden item: Ctrl+Tab as in
    // VS Code and browsers, Shift+Cmd+] as in Safari and Terminal.
    NSMenu *goMenu = MCAddSubmenu(navMenu, @"Go to Tab");
    NSMenuItem *(^addKey)(NSString *, SEL, NSString *, NSEventModifierFlags, BOOL) =
        ^NSMenuItem *(NSString *title, SEL action, NSString *key,
                      NSEventModifierFlags mask, BOOL hidden) {
        NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:title action:action
                                             keyEquivalent:key];
        it.keyEquivalentModifierMask = mask;
        if (hidden) {
            it.hidden = YES;
            it.allowsKeyEquivalentWhenHidden = YES;
        }
        [goMenu addItem:it];
        return it;
    };
    const NSEventModifierFlags ctrl = NSEventModifierFlagControl;
    const NSEventModifierFlags shiftCmd = NSEventModifierFlagShift | NSEventModifierFlagCommand;
    addKey(@"Next Tab", @selector(selectNextTab:), @"\t", ctrl, NO);
    addKey(@"Previous Tab", @selector(selectPreviousTab:), @"\t",
           ctrl | NSEventModifierFlagShift, NO);
    addKey(@"Next Tab", @selector(selectNextTab:), @"]", shiftCmd, YES);
    addKey(@"Previous Tab", @selector(selectPreviousTab:), @"[", shiftCmd, YES);
    [goMenu addItem:[NSMenuItem separatorItem]];
    // Shift+Cmd+1 to 9 as asked, with Ctrl+1 to 9 (VS Code's keys on the
    // Mac) beside them, because macOS keeps Shift+Cmd+3, 4 and 5 for
    // screenshots and the app never sees them. 9 is the last tab.
    for (int n = 1; n <= 9; n++) {
        NSString *digit = [NSString stringWithFormat:@"%d", n];
        NSString *title = n == 9 ? @"Last Tab" : [NSString stringWithFormat:@"Tab %d", n];
        NSMenuItem *a = [[NSMenuItem alloc] initWithTitle:title
                                                   action:@selector(selectTabNumber:)
                                            keyEquivalent:digit];
        a.keyEquivalentModifierMask = shiftCmd;
        a.tag = n;
        [goMenu addItem:a];
        NSMenuItem *b = [[NSMenuItem alloc] initWithTitle:title
                                                   action:@selector(selectTabNumber:)
                                            keyEquivalent:digit];
        b.keyEquivalentModifierMask = ctrl;
        b.tag = n;
        b.hidden = YES;
        b.allowsKeyEquivalentWhenHidden = YES;
        [goMenu addItem:b];
    }

    NSMenu *nextMenu = MCAddSubmenu(navMenu, @"Problems and Changes");
    // F8 and Shift+F8 as in VS Code: the next or previous problem in the
    // file, its message shown at the cursor. Caught by the key monitor too.
    NSString *f8 = [NSString stringWithFormat:@"%C", (unichar)NSF8FunctionKey];
    NSMenuItem *nextProblem = [[NSMenuItem alloc] initWithTitle:@"Next Problem"
                                                         action:@selector(nextProblem:)
                                                  keyEquivalent:f8];
    nextProblem.keyEquivalentModifierMask = 0;
    [nextMenu addItem:nextProblem];
    NSMenuItem *previousProblem = [[NSMenuItem alloc] initWithTitle:@"Previous Problem"
                                                             action:@selector(previousProblem:)
                                                      keyEquivalent:f8];
    previousProblem.keyEquivalentModifierMask = NSEventModifierFlagShift;
    [nextMenu addItem:previousProblem];
    [nextMenu addItem:[NSMenuItem separatorItem]];
    // F7 and Shift+F7 as in VS Code's diff editor: the compare view's next
    // or previous run of changes, wrapping. The compare view answers them.
    NSString *f7 = [NSString stringWithFormat:@"%C", (unichar)NSF7FunctionKey];
    NSMenuItem *nextDiff = [[NSMenuItem alloc] initWithTitle:@"Next Difference"
                                                      action:@selector(goToNextDifference:)
                                               keyEquivalent:f7];
    nextDiff.keyEquivalentModifierMask = 0;
    [nextMenu addItem:nextDiff];
    NSMenuItem *prevDiff = [[NSMenuItem alloc] initWithTitle:@"Previous Difference"
                                                      action:@selector(goToPreviousDifference:)
                                               keyEquivalent:f7];
    prevDiff.keyEquivalentModifierMask = NSEventModifierFlagShift;
    [nextMenu addItem:prevDiff];
    [nextMenu addItem:[NSMenuItem separatorItem]];
    // Option+F5 and Shift+Option+F5 as in VS Code: the editor's next or
    // previous change bar (GitGutter.h), wrapping. Caught by the key
    // monitor too, as the editor has no Command key in them.
    NSString *f5 = [NSString stringWithFormat:@"%C", (unichar)NSF5FunctionKey];
    NSMenuItem *nextChange = [[NSMenuItem alloc] initWithTitle:@"Go to Next Change"
                                                        action:@selector(nextChange:)
                                                 keyEquivalent:f5];
    nextChange.keyEquivalentModifierMask = NSEventModifierFlagOption;
    [nextMenu addItem:nextChange];
    NSMenuItem *prevChange = [[NSMenuItem alloc] initWithTitle:@"Go to Previous Change"
                                                        action:@selector(previousChange:)
                                                 keyEquivalent:f5];
    prevChange.keyEquivalentModifierMask = NSEventModifierFlagOption | NSEventModifierFlagShift;
    [nextMenu addItem:prevChange];
    navItem.submenu = navMenu;

    // Bookmarks: the window in front's bookmarks (its folder's
    // .mutible/bookmarks, then the bookmark folder, browser.bookmarks,
    // under Shared) as a menu, filled as it opens (Bookmarks.h), so the
    // palette finds each bookmark too. A bookmark loads in the window's
    // browser; with the browser's keyboard the pane answers itself.
    NSMenuItem *bookmarksItem = [[NSMenuItem alloc] init];
    [menubar addItem:bookmarksItem];
    NSMenu *bookmarksMenu = [[NSMenu alloc] initWithTitle:@"Bookmarks"];
    MCAttachWorkspaceBookmarksMenu(bookmarksMenu, ^NSString *{
        return [(AppDelegate *)NSApp.delegate current].rootPath;
    }, nil, ^(NSMenu *m) {
        [m addItem:[NSMenuItem separatorItem]];
        [m addItemWithTitle:@"Bookmark This Page" action:@selector(saveBrowserBookmark:)
              keyEquivalent:@""];
    });
    bookmarksItem.submenu = bookmarksMenu;

    // Window: the Mac's standard menu, which AppKit fills with a row per
    // window, titled as the window is ("src/money.ts — ws3 — mutible"),
    // the key one checked, and on macOS 15 and later with its tiling items
    // (on the Globe key). Round 13's walker, with a window per worktree,
    // found no window list but Cmd+` (2026-12-12). Last, by the Mac's
    // convention, so Minimize's Cmd+M comes after Problems' Shift+Cmd+M,
    // against "Plain keys first" above: no press made with
    // keyEventWithType: uses Cmd+M (the keymap suite lists it as such).
    NSMenuItem *windowItem = [[NSMenuItem alloc] init];
    [menubar addItem:windowItem];
    NSMenu *windowMenu = [[NSMenu alloc] initWithTitle:@"Window"];
    [windowMenu addItemWithTitle:@"Minimize" action:@selector(performMiniaturize:)
                   keyEquivalent:@"m"];
    [windowMenu addItemWithTitle:@"Zoom" action:@selector(performZoom:) keyEquivalent:@""];
    [windowMenu addItem:[NSMenuItem separatorItem]];
    [windowMenu addItemWithTitle:@"Bring All to Front" action:@selector(arrangeInFront:)
                   keyEquivalent:@""];
    windowItem.submenu = windowMenu;
    NSApp.windowsMenu = windowMenu;
}

int main(int argc, const char *argv[]) {
    (void)argc; (void)argv;   // args are read via NSProcessInfo
    // The old names of the environment's variables, still read (src/Rename.h).
    Rename::adoptOldEnvironment();
    // The environment's one read of environ before threads start programs
    // (src/ProcessEnv.h): every later reader takes this snapshot.
    ProcessEnv::refresh();
    @autoreleasepool {
        if (MCDemoListScenes()) return 0;   // MUTIBLE_DEMO=list
        // The first launch since the rename copies what the old name kept.
        MCMigrateFromOldName();
        // A path on the command line (the mutible launcher, make run) is read
        // in applicationDidFinishLaunching. Left to AppKit, it would also be
        // taken as a file to open and handed on a second time.
        [[NSUserDefaults standardUserDefaults]
            registerDefaults:@{@"NSTreatUnknownArgumentsAsOpen": @"NO"}];
        NSApplication *app = [NSApplication sharedApplication];
        [app setActivationPolicy:NSApplicationActivationPolicyRegular];
        AppDelegate *delegate = [[AppDelegate alloc] init];
        app.delegate = delegate;
        BuildMenu();
        MCKeymapInstall();   // the keys in effect, from keys.conf (Keymap.h)
        [app run];
    }
    return 0;
}
