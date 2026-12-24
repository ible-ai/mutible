// PaneWindowsSuite.mm — `make guitest SUITES=pane_windows`: the Dock icon's
// windows of one pane (EditorController+PaneWindow.mm, the owner's
// 2026-12-23 request). The Dock menu lists New Window, New Terminal
// Window, New Browser Window, New File Explorer Window, Agents Dashboard
// and Open Folder… in that order, and the File menu the same four.
//
//   - The terminal window is its terminal alone: the dock shown and
//     filling the window, the editor and the sidebar hidden, its first
//     shell in the home folder; Toggle Terminal keeps it; it keeps no
//     folder (no recent folder, no lookup by home), and its window record
//     says "terminal" and brings it back as a terminal window.
//   - The browser item brings the browser window (on ~/Bookmarks) forward
//     on a blank tab with the page over the editor's side.
//   - The file explorer lists the home folder with the right side
//     collapsed; a file it opens goes to the window whose folder holds it,
//     and a file no window holds to a new window on its folder, never a
//     tab of its own.
//   - The agents dashboard lists every folder's sessions from a scratch
//     transcripts folder (MUTIBLE_CLAUDE_PROJECTS), grouped by folder with
//     the newest first; a session not written for two days is read only to
//     its first prompt and shows no counts; a second Agents Dashboard
//     brings the first forward.
//   - The Dock tile plug-in (build/MutibleDockTile.docktileplugin, loaded
//     here with NSBundle; its items are never picked, as that launches an
//     app) lists the same items as the Dock menu, with the same ids
//     (src/DockItems.h). A launch for an item (`--dock-item`,
//     openWindowsForLaunchWithDockItem:) opens that item's window in front
//     and no temporary workspace; the plug-in's notification to a running
//     copy opens it only when it names this copy's bundle. A second app
//     started as the plug-in starts one (`--dock-item terminal`, under the
//     default window.on-launch = scratch) opens one window, the terminal
//     window: that child runs this suite with MC_GUI_DOCK_LAUNCH set, and
//     only its last steps (DockLaunchChild).
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "AgentModel.h"
#import "AgentWindow.h"
#import "AgentsPanel.h"
#import "ControlServer.h"
#import "RecentFolders.h"
#import "Terminal.h"
#import "TerminalPanel.h"
#include "TabSessions.h"
#include <sys/time.h>

@interface EditorController (PaneWindowsSuite)
- (TabSessions::Window)windowRecordNow;   // +Persistence's
@end

// AppDelegate's, reached through NSApp.delegate.
@interface NSObject (PaneWindowsSuite)
- (NSMenu *)applicationDockMenu:(NSApplication *)sender;
- (EditorController *)openPaneWindow:(MCPaneWindowKind)kind restoring:(NSString *)record;
- (void)openWindowsForLaunchWithDockItem:(NSString *)item;
- (BOOL)openDockItem:(NSString *)item;
- (void)dockItemNotified:(NSNotification *)note;
// The Dock tile plug-in's principal class (NSDockTilePlugIn).
- (NSMenu *)dockMenu;
@end

namespace {
NSString *Real(NSString *p) { return p.stringByResolvingSymlinksInPath; }
NSString *Base() { return [MCGuiScratch() stringByAppendingPathComponent:@"pane-windows"]; }
NSString *Shop() { return [Base() stringByAppendingPathComponent:@"shop"]; }
NSString *Blog() { return [Base() stringByAppendingPathComponent:@"blog"]; }
NSString *Projects() { return [Base() stringByAppendingPathComponent:@"projects"]; }

BOOL InRecents(NSString *dir) {
    for (NSString *p in MCRecentFolders())
        if ([Real(p) isEqualToString:Real(dir)]) return YES;
    return NO;
}

NSArray<EditorController *> *Panes(MCPaneWindowKind kind) {
    NSMutableArray *out = [NSMutableArray array];
    for (EditorController *c in MCGuiControllers())
        if (c.paneWindowKind == kind) [out addObject:c];
    return out;
}

EditorController *Rooted(NSString *dir) {
    for (EditorController *c in MCGuiControllers())
        if (!c.hasNoFolder && [Real(c.rootPath) isEqualToString:Real(dir)]) return c;
    return nil;
}

NSString *JsonLine(id obj) {
    NSData *d = [NSJSONSerialization dataWithJSONObject:obj options:0 error:nil];
    return [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding];
}

NSString *Stamp(NSTimeInterval ago) {
    NSISO8601DateFormatter *f = [NSISO8601DateFormatter new];
    f.formatOptions = NSISO8601DateFormatWithInternetDateTime | NSISO8601DateFormatWithFractionalSeconds;
    return [f stringFromDate:[NSDate dateWithTimeIntervalSinceNow:-ago]];
}

// A session of two lines (a prompt, a command run) by `cwd`, `ago`
// seconds ago, its file's time set to match.
void WriteSession(NSString *folderDir, NSString *sid, NSString *cwd, NSTimeInterval ago,
                  NSString *prompt) {
    NSDictionary *head = @{@"parentUuid": NSNull.null, @"isSidechain": @NO, @"cwd": cwd,
                           @"sessionId": sid, @"version": @"9.9.9", @"gitBranch": @"main"};
    NSMutableDictionary *p = [head mutableCopy];
    p[@"type"] = @"user";
    p[@"timestamp"] = Stamp(ago);
    p[@"message"] = @{@"role": @"user", @"content": prompt};
    NSMutableDictionary *u = [head mutableCopy];
    u[@"type"] = @"assistant";
    u[@"timestamp"] = Stamp(ago - 1);
    u[@"message"] = @{@"id": [@"msg_" stringByAppendingString:sid], @"role": @"assistant",
                      @"content": @[@{@"type": @"tool_use", @"id": @"t1", @"name": @"Bash",
                                      @"input": @{@"command": @"ls", @"description": @"List"}}]};
    NSString *path = [[Projects() stringByAppendingPathComponent:folderDir]
        stringByAppendingPathComponent:[sid stringByAppendingString:@".jsonl"]];
    MCGuiWriteFile(path, [NSString stringWithFormat:@"%@\n%@\n", JsonLine(p), JsonLine(u)]);
    struct timeval tv[2];
    tv[0].tv_sec = tv[1].tv_sec = (time_t)([NSDate date].timeIntervalSince1970 - ago);
    tv[0].tv_usec = tv[1].tv_usec = 0;
    utimes(path.fileSystemRepresentation, tv);
}

NSInteger RowWith(NSArray<NSString *> *rows, NSString *text) {
    for (NSUInteger i = 0; i < rows.count; i++)
        if ([rows[i] containsString:text]) return (NSInteger)i;
    return -1;
}

// A line in the scratch world (shared with the second app) saying how far
// the second app started with `--dock-item` got.
NSString *DockLaunchMarks() { return [Base() stringByAppendingPathComponent:@"dock-launch-child.txt"]; }
void DockLaunchMark(NSString *line) {
    [[NSFileManager defaultManager] createDirectoryAtPath:Base() withIntermediateDirectories:YES
                                               attributes:nil error:nil];
    NSFileHandle *f = [NSFileHandle fileHandleForWritingAtPath:DockLaunchMarks()];
    if (!f) {
        [[NSFileManager defaultManager] createFileAtPath:DockLaunchMarks() contents:nil attributes:nil];
        f = [NSFileHandle fileHandleForWritingAtPath:DockLaunchMarks()];
    }
    [f seekToEndOfFile];
    [f writeData:[[line stringByAppendingString:@"\n"] dataUsingEncoding:NSUTF8StringEncoding]];
    [f closeFile];
}

// The second app the suite starts with `--dock-item terminal`, as the Dock
// tile plug-in starts mutible: its launch opened the terminal window, in
// front, and no temporary workspace. Any other window is one with unsaved
// changes coming back (none held by the first app, which is running), never
// a window of one pane.
void DockLaunchChild() {
    // How far it got, for the first app to show should it never answer
    // (DockLaunchMarks): its suite ran at all, the windows its launch
    // opened, and the checks done.
    DockLaunchMark([NSString stringWithFormat:@"suite started, pid %d, arguments %@, %lu window(s)", getpid(),
                    [NSProcessInfo.processInfo.arguments componentsJoinedByString:@" "],
                    (unsigned long)MCGuiControllers().count]);
    MCGuiWait(@"the launch opens a window", 10, ^BOOL { return MCGuiControllers().count > 0; });
    MCGuiStep(@"the terminal window in front, and no temporary workspace", ^{
        NSUInteger terminals = 0;
        for (EditorController *x in [MCGuiControllers() copy]) {
            NSString *what = [NSString stringWithFormat:@"window: %@ (%@)", x.window.title,
                              MCPaneWindowKindName(x.paneWindowKind)];
            MCGuiNote(@"%@", what);
            DockLaunchMark(what);
            GCHECK(!x.isScratchWorkspace);
            if (x.paneWindowKind == MCPaneWindowTerminal) terminals++;
            else GCHECK(!x.isPaneWindow);
        }
        GCHECK(terminals == 1);
        EditorController *c = MCGuiController();
        GCHECK(c.paneWindowKind == MCPaneWindowTerminal);
        GCHECK(c.terminalVisible && c.editorHidden);
        DockLaunchMark(@"checked; the harness closes its windows and exits next");
    });
}
}  // namespace

MC_GUI_SUITE(pane_windows) {
    if (MCEnv(@"MC_GUI_DOCK_LAUNCH").length) {
        DockLaunchChild();
        return;
    }
    __block EditorController *c = nil, *term = nil, *term2 = nil, *ex = nil, *dash = nil, *browser = nil;
    __block EditorController *elsewhere = nil;
    __block NSUInteger before = 0;
    __block NSString *record = nil;
    id app = NSApp.delegate;

    MCGuiStep(@"the Dock menu lists the four windows between New Window and Open Folder…", ^{
        c = MCGuiController();
        before = MCGuiControllers().count;
        NSMenu *dock = [app applicationDockMenu:NSApp];
        NSMutableArray *titles = [NSMutableArray array];
        for (NSMenuItem *it in dock.itemArray) [titles addObject:it.title];
        MCGuiNote(@"dock menu: %@", titles);
        NSArray *want = @[@"New Window", @"New Terminal Window", @"New Browser Window",
                          @"New File Explorer Window", @"Agents Dashboard", @"Open Folder…"];
        GCHECK([titles isEqualToArray:want]);
        for (NSMenuItem *it in dock.itemArray) GCHECK([app respondsToSelector:it.action]);
        // The File menu has them too.
        NSMenu *file = nil;
        for (NSMenuItem *top in NSApp.mainMenu.itemArray)
            if ([top.submenu.title isEqualToString:@"File"]) file = top.submenu;
        GCHECK(file != nil);
        for (NSString *t in [want subarrayWithRange:NSMakeRange(1, 4)])
            GCHECK([file itemWithTitle:t] != nil);
    });

    // ------------------------------------------------------------ terminal
    MCGuiStep(@"New Terminal Window opens a window that is its terminal alone", ^{
        NSMenuItem *it = [[app applicationDockMenu:NSApp] itemWithTitle:@"New Terminal Window"];
        [NSApp sendAction:it.action to:it.target from:it];
        GCHECK(MCGuiControllers().count == before + 1);
        term = MCGuiController();
        GCHECK(term != c);
        GCHECK(term.paneWindowKind == MCPaneWindowTerminal);
        GCHECK(term.hasNoFolder);
        GCHECK(term.terminalPanel != nil);
        GCHECK(term.terminalVisible);
        GCHECK(term.editorHidden);
        GCHECK(term.sidebarCollapsed);
        GCHECK_EQ_STR(Real(term.terminalPanel.terminals.firstObject.directory), Real(NSHomeDirectory()));
    });
    MCGuiStep(@"its terminal fills the window", ^{
        const NSRect t = [term.terminalPanel convertRect:term.terminalPanel.bounds toView:nil];
        const NSRect w = term.window.contentView.bounds;
        MCGuiNote(@"terminal %@ in %@", NSStringFromRect(t), NSStringFromRect(w));
        GCHECK(!term.terminalPanel.isHiddenOrHasHiddenAncestor);
        GCHECK(t.size.width >= w.size.width - 8);
        GCHECK(t.size.height >= w.size.height * 0.8);
    });
    MCGuiStep(@"Toggle Terminal keeps it; it keeps no folder", ^{
        MCGuiSetKeyWindow(term.window);
        [term toggleTerminal:nil];
        GCHECK(term.terminalVisible);
        GCHECK(!InRecents(NSHomeDirectory()));
        id<MCControlAppHost> host = (id<MCControlAppHost>)app;
        GCHECK([host controlControllerRootedAt:NSHomeDirectory()] != term);
        NSString *spelled = nil;
        GCHECK([host controlControllerContaining:[NSHomeDirectory() stringByAppendingPathComponent:@"x.txt"]
                                         spelled:&spelled] != term);
        MCGuiNote(@"title: %@", term.window.title);
        GCHECK([term.window.title hasSuffix:@"mutible"]);
    });
    MCGuiStep(@"its window record says terminal, and brings back a terminal window", ^{
        GCHECK([[EditorController openWindowsFrontFirst] containsObject:term]);
        TabSessions::Window w = [term windowRecordNow];
        GCHECK(w.pane == "terminal");
        GCHECK(w.terminal);
        record = @(TabSessions::encodeWindows({w}).c_str());
        term2 = [app openPaneWindow:MCPaneWindowKindNamed(@"terminal") restoring:record];
        GCHECK(term2.paneWindowKind == MCPaneWindowTerminal);
        GCHECK(term2.terminalVisible && term2.editorHidden && term2.sidebarCollapsed);
        GCHECK(term2.terminalPanel.terminals.count >= 1);
    });
    MCGuiStep(@"closing its last terminal closes the window", ^{
        MCTerminalPanel *panel = term2.terminalPanel;
        GCHECK(panel.terminals.count >= 1);
        [term2 terminalPanelEmptied];
    });
    MCGuiWait(@"the restored terminal window closes", 5, ^BOOL {
        return ![MCGuiControllers() containsObject:term2];
    });

    // ------------------------------------------------------------- browser
    MCGuiStep(@"New Browser Window brings the browser window forward on a blank tab", ^{
        NSMenuItem *it = [[app applicationDockMenu:NSApp] itemWithTitle:@"New Browser Window"];
        [NSApp sendAction:it.action to:it.target from:it];
        for (EditorController *x in MCGuiControllers())
            if (x.isBrowserWindow) browser = x;
        GCHECK(browser != nil);
        GCHECK(!browser.isPaneWindow);
        GCHECK(browser.browserVisible);
        GCHECK(browser.editorHidden);
        GCHECK(browser.browser.tabCount >= 1);
        const NSInteger shown = browser.browser.selectedTab;
        GCHECK(shown >= 0 && browser.browser.tabAddresses[(NSUInteger)shown].length == 0);
        // Again: still the one browser window.
        NSUInteger n = MCGuiControllers().count;
        [NSApp sendAction:it.action to:it.target from:it];
        GCHECK(MCGuiControllers().count == n);
    });

    // -------------------------------------------------------- file explorer
    MCGuiStep(@"New File Explorer Window lists the home folder, alone", ^{
        MCGuiWriteFile([NSHomeDirectory() stringByAppendingPathComponent:@"pane-home-note.txt"], @"home\n");
        MCGuiWriteFile([Base() stringByAppendingPathComponent:@"elsewhere/far.txt"], @"far\n");
        MCGuiWriteFile(MCGuiProjectFile(@"pane-near.txt"), @"near\n");
        NSMenuItem *it = [[app applicationDockMenu:NSApp] itemWithTitle:@"New File Explorer Window"];
        [NSApp sendAction:it.action to:it.target from:it];
        ex = MCGuiController();
        GCHECK(ex.paneWindowKind == MCPaneWindowExplorer);
        GCHECK(ex.hasNoFolder);
        GCHECK_EQ_STR(ex.rootPath, NSHomeDirectory());
        GCHECK(ex.editorHidden);
        GCHECK(!ex.terminalVisible);
        GCHECK(!ex.sidebarCollapsed);
        GCHECK(ex.rightAreaCollapsed);
    });
    MCGuiWait(@"the explorer's tree lists the home folder", 5, ^BOOL {
        return ex.outline.numberOfRows >= 1;
    });
    MCGuiStep(@"a file in the project opens in the project's window, not the explorer", ^{
        MCGuiNote(@"explorer title: %@", ex.window.title);
        GCHECK_EQ_STR(ex.window.title, @"File Explorer — mutible");
        [ex showFile:MCGuiProjectFile(@"pane-near.txt")];
        GCHECK([ex tabs].count == 0);
        EditorController *proj = Rooted(MCGuiProject());
        GCHECK(proj != nil);
        GCHECK_EQ_STR(Real(proj.currentPath), Real(MCGuiProjectFile(@"pane-near.txt")));
    });
    MCGuiStep(@"a file no window holds opens in a new window on its folder", ^{
        NSString *far = [Base() stringByAppendingPathComponent:@"elsewhere/far.txt"];
        NSUInteger n = MCGuiControllers().count;
        [ex showFile:far];
        GCHECK([ex tabs].count == 0);
        GCHECK(MCGuiControllers().count == n + 1);
        elsewhere = Rooted(far.stringByDeletingLastPathComponent);
        GCHECK(elsewhere != nil);
        GCHECK_EQ_STR(Real(elsewhere.currentPath), Real(far));
    });
    MCGuiStep(@"Cmd+B keeps the explorer's tree; its record says explorer", ^{
        [ex toggleSidebarVisibility:nil];
        GCHECK(!ex.sidebarCollapsed);
        GCHECK([ex windowRecordNow].pane == "explorer");
    });

    // ---------------------------------------------------------------- agents
    MCGuiStep(@"transcripts in two folders, one session old", ^{
        WriteSession(@"-shop", @"pane-shop-new", Real(Shop()), 60, @"Make checkout faster");
        WriteSession(@"-shop", @"pane-shop-old", Real(Shop()), 3 * 86400, @"Add a cart");
        WriteSession(@"-blog", @"pane-blog-1", Real(Blog()), 3600, @"Write the about page");
        [[NSFileManager defaultManager] createDirectoryAtPath:Shop() withIntermediateDirectories:YES
                                                   attributes:nil error:nil];
        [[NSFileManager defaultManager] createDirectoryAtPath:Blog() withIntermediateDirectories:YES
                                                   attributes:nil error:nil];
        MCSetEnv("MUTIBLE_CLAUDE_PROJECTS", Projects().fileSystemRepresentation);
        MCSetEnv("MUTIBLE_CLAUDE_TMP", [Base() stringByAppendingPathComponent:@"tmp"].fileSystemRepresentation);
        MCSetEnv("MUTIBLE_ANTIGRAVITY_DIR", [Base() stringByAppendingPathComponent:@"agy"].fileSystemRepresentation);
    });
    MCGuiStep(@"Agents Dashboard opens a window that is the Agents panel alone", ^{
        NSMenuItem *it = [[app applicationDockMenu:NSApp] itemWithTitle:@"Agents Dashboard"];
        [NSApp sendAction:it.action to:it.target from:it];
        dash = MCGuiController();
        GCHECK(dash.paneWindowKind == MCPaneWindowAgents);
        GCHECK(dash.agentsVisible);
        GCHECK(dash.editorHidden);
        GCHECK(dash.rightAreaCollapsed);
        MCAgentWindow *agents = [dash valueForKey:@"agents"];
        GCHECK(agents.everyFolder);
        GCHECK(agents.model.everyFolder);
        GCHECK_EQ_STR(dash.window.title, @"Agents — mutible");
    });
    MCGuiWait(@"the dashboard lists both folders", 10, ^BOOL {
        MCAgentsPanel *p = ((MCAgentWindow *)[dash valueForKey:@"agents"]).panel;
        NSArray *rows = p.rowDescriptions;
        return RowWith(rows, @"D ") >= 0 && RowWith(rows, @"blog") >= 0 && RowWith(rows, @"shop") >= 0 &&
               RowWith(rows, @"Add a cart") >= 0;
    });
    MCGuiStep(@"grouped by folder, newest first; the old session read only to its prompt", ^{
        MCAgentsPanel *p = ((MCAgentWindow *)[dash valueForKey:@"agents"]).panel;
        NSArray<NSString *> *rows = p.rowDescriptions;
        MCGuiNote(@"rows: %@", rows);
        const NSInteger shop = RowWith(rows, @"shop | 2"), blog = RowWith(rows, @"blog | 1");
        GCHECK(shop >= 0 && blog >= 0);
        GCHECK(shop < blog);
        GCHECK([rows[(NSUInteger)shop] hasPrefix:@"D "]);
        const NSInteger fresh = RowWith(rows, @"Make checkout faster");
        const NSInteger old = RowWith(rows, @"Add a cart");
        const NSInteger about = RowWith(rows, @"Write the about page");
        GCHECK(shop < fresh && fresh < old && old < blog && blog < about);
        // The fresh one was read: its command counted; the old one shows none.
        GCHECK([rows[(NSUInteger)fresh] containsString:@"1 command"]);
        GCHECK(![rows[(NSUInteger)old] containsString:@"command"]);
        GCHECK([dash windowRecordNow].pane == "agents");
    });
    MCGuiStep(@"Agents Dashboard again brings the same window forward", ^{
        NSUInteger n = MCGuiControllers().count;
        NSMenuItem *it = [[app applicationDockMenu:NSApp] itemWithTitle:@"Agents Dashboard"];
        [NSApp sendAction:it.action to:it.target from:it];
        GCHECK(MCGuiControllers().count == n);
        GCHECK(Panes(MCPaneWindowAgents).count == 1);
    });

    // ------------------------------------------------- the Dock tile plug-in
    __block NSArray<EditorController *> *open = nil;
    MCGuiStep(@"the Dock tile plug-in lists the Dock menu's items, ids and all", ^{
        NSString *path = [MCGuiBuildDir() stringByAppendingPathComponent:@"MutibleDockTile.docktileplugin"];
        NSBundle *plugin = [NSBundle bundleWithPath:path];
        GCHECK(plugin != nil);
        NSError *error = nil;
        GCHECK([plugin loadAndReturnError:&error]);
        if (error) MCGuiNote(@"loading %@: %@", path, error);
        Class principal = plugin.principalClass;
        GCHECK(principal != nil);
        GCHECK([principal conformsToProtocol:@protocol(NSDockTilePlugIn)]);
        GCHECK_EQ_STR(NSStringFromClass(principal), plugin.infoDictionary[@"NSPrincipalClass"]);
        id tile = [principal new];
        // Outside an app bundle, as here, it finds no app running: the menu.
        NSMenu *theirs = [tile dockMenu];
        NSMenu *ours = [app applicationDockMenu:NSApp];
        NSMutableArray *a = [NSMutableArray array], *b = [NSMutableArray array];
        for (NSMenuItem *it in theirs.itemArray)
            [a addObject:[NSString stringWithFormat:@"%@=%@", it.title, it.representedObject]];
        for (NSMenuItem *it in ours.itemArray)
            [b addObject:[NSString stringWithFormat:@"%@=%@", it.title, it.representedObject]];
        MCGuiNote(@"plug-in: %@", a);
        MCGuiNote(@"app: %@", b);
        GCHECK(a.count == 6);
        GCHECK([a isEqualToArray:b]);
        for (NSMenuItem *it in theirs.itemArray) GCHECK(it.target == tile && it.action != NULL);
        // Each id is one of the app's actions; one it lacks is none.
        for (NSMenuItem *it in ours.itemArray) GCHECK(it.action == MCDockItemAction(it.representedObject));
        GCHECK(MCDockItemAction(@"teleporter") == NULL);
        GCHECK(![app openDockItem:@"teleporter"]);
        // A copy: MCGuiControllers() is AppDelegate's own array, which
        // grows as windows open (on 2026-12-24 the first run of this step
        // compared the array with itself and found no window added).
        open = [MCGuiControllers() copy];
    });
    MCGuiStep(@"a launch for New Terminal Window opens a terminal window in front, no workspace", ^{
        [app openWindowsForLaunchWithDockItem:@"terminal"];
        NSMutableArray *added = [NSMutableArray array];
        for (EditorController *x in [MCGuiControllers() copy])
            if (![open containsObject:x]) [added addObject:x];
        MCGuiNote(@"windows before: %lu, now: %lu, added: %lu", (unsigned long)open.count,
                  (unsigned long)MCGuiControllers().count, (unsigned long)added.count);
        for (EditorController *x in added)
            MCGuiNote(@"added: %@ (%@)", x.window.title, MCPaneWindowKindName(x.paneWindowKind));
        GCHECK(added.count >= 1);
        // The item's window is the last opened, in front of any window
        // with unsaved changes brought back behind it.
        EditorController *front = MCGuiController();
        GCHECK(front.paneWindowKind == MCPaneWindowTerminal);
        GCHECK(front.terminalVisible && front.editorHidden);
        for (EditorController *x in added) {
            GCHECK(![x.window.title containsString:@"temporary workspace"]);
            if (x != front) GCHECK(!x.isPaneWindow);   // only windows with unsaved changes
        }
        for (EditorController *x in added) [x.window close];
    });
    MCGuiStep(@"the plug-in's notification opens its item only for this copy's bundle", ^{
        const NSUInteger n = MCGuiControllers().count;
        NSString *mine = [NSBundle mainBundle].bundleURL.path;
        [app dockItemNotified:[NSNotification notificationWithName:@"ai.ible.mutible.dock-item"
                                                            object:@"/Applications/Elsewhere/Mutible.app"
                                                          userInfo:@{@"item": @"explorer"}]];
        GCHECK(MCGuiControllers().count == n);
        [app dockItemNotified:[NSNotification notificationWithName:@"ai.ible.mutible.dock-item"
                                                            object:mine
                                                          userInfo:@{@"item": @"teleporter"}]];
        GCHECK(MCGuiControllers().count == n);
        [app dockItemNotified:[NSNotification notificationWithName:@"ai.ible.mutible.dock-item"
                                                            object:mine
                                                          userInfo:@{@"item": @"explorer"}]];
        GCHECK(MCGuiControllers().count == n + 1);
        EditorController *x = MCGuiController();
        GCHECK(x.paneWindowKind == MCPaneWindowExplorer);
        [x.window close];
    });

    __block CFAbsoluteTime childStarted = 0;
    // 60 s: a second app's launch and one step take a few seconds; the
    // other child apps' suites allow 90 for several steps each.
    MCGuiAsync(@"a second app started as the plug-in starts it opens the terminal window alone", 60,
               ^(MCGuiDone done) {
        [[NSFileManager defaultManager] removeItemAtPath:DockLaunchMarks() error:nil];
        childStarted = CFAbsoluteTimeGetCurrent();
        MCGuiRunChildWith(@"pane_windows", @[@"--dock-item", @"terminal"], @{@"MC_GUI_DOCK_LAUNCH": @"1"},
                          ^(int status, NSString *out) {
            MCGuiNote(@"the second app ended with status %d after %.1f s", status,
                      CFAbsoluteTimeGetCurrent() - childStarted);
            GCHECK(status == 0);
            GCHECK(![out containsString:@"FAIL"]);
            if (status != 0 || [out containsString:@"FAIL"]) MCGuiNote(@"child:\n%@", out);
            done();
        });
    });
    // After it, answered or timed out: how far the second app got. No line
    // at all means its launch never reached the harness's runner (stuck in
    // applicationDidFinishLaunching: or before); "suite started" without
    // "checked", stuck in its step; "checked", stuck closing or exiting.
    MCGuiStep(@"what the second app wrote of its run", ^{
        NSString *marks = [NSString stringWithContentsOfFile:DockLaunchMarks() encoding:NSUTF8StringEncoding
                                                       error:nil];
        MCGuiNote(@"the second app, %.1f s after it started:\n%@", CFAbsoluteTimeGetCurrent() - childStarted,
                  marks.length ? marks : @"(nothing: its suite never started)");
        GCHECK([marks containsString:@"checked"]);
    });

    MCGuiStep(@"close the suite's windows", ^{
        for (EditorController *x in @[term, ex, dash, elsewhere, browser]) [x.window close];
        term = term2 = ex = dash = elsewhere = browser = nil;
        MCSetEnv("MUTIBLE_CLAUDE_PROJECTS", nullptr);
        MCSetEnv("MUTIBLE_CLAUDE_TMP", nullptr);
        MCSetEnv("MUTIBLE_ANTIGRAVITY_DIR", nullptr);
        [[NSFileManager defaultManager] removeItemAtPath:[NSHomeDirectory()
            stringByAppendingPathComponent:@"pane-home-note.txt"] error:nil];
        MCGuiSetKeyWindow(nil);
        MCGuiNote(@"windows left: %lu (were %lu)", (unsigned long)MCGuiControllers().count,
                  (unsigned long)before);
        GCHECK(MCGuiControllers().count == before);
    });
}
