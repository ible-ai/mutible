// ScratchWorkspaceSuite.mm — `make guitest SUITES=scratch_workspace`:
// temporary workspaces (window.on-launch = scratch, the default;
// EditorController+Scratch.mm, ScratchStore.h, the core's
// ScratchWorkspace.h).
//
// A second app launched with nothing to open (as the Dock launches it)
// under scratch opens its window on a new, empty folder in the Scratch
// folder, titled "temporary workspace", held by the window and no recent
// folder; closing its window removes the empty folder, and a launch
// removes an empty one nobody holds. In this process: a temporary
// workspace's window with a file in it. mutible's own save (Run File's) writes the file in place, unasked,
// and auto-save waits there; the user's Save asks where to keep the
// workspace first, and Cancel, or a place among the temporary workspaces,
// leaves everything as it was. Kept as kept/proj, the folder moves there
// whole and the window follows: the tab's path, the file saved there, the
// title, the recent folders, the lock let go, and the terminal at its
// prompt moved by a cd. Save As in another one asks for the workspace's
// place, then for the file's in the kept folder: Cancel at the second
// moves the folder back as if nothing happened; answered (a subfolder made
// in the panel first), the file is saved in it. Closing an empty
// workspace's window removes its folder; one an agent wrote a file into
// stays, and File > Open Temporary Workspace… lists it after "New
// Temporary Workspace".
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "PalettePanel.h"
#import "RecentFolders.h"
#import "ScratchStore.h"
#import "Terminal.h"
#import "TerminalPanel.h"

// EditorController+Scratch.mm's: the panels' answers, in their place.
extern NSString * (^MCScratchPanelAnswer)(NSString *kind, NSString *directory, NSString *name);

@interface NSObject (ScratchWorkspaceSuite)
- (EditorController *)openScratchWindow;   // AppDelegate's (main.mm)
@end

namespace {
NSString *Real(NSString *p) { return p.stringByResolvingSymlinksInPath; }
NSTextView *Text(EditorController *c) { return [c valueForKey:@"textView"]; }
NSTextField *EmptyLabel(EditorController *c) { return [c valueForKey:@"emptyLabel"]; }
NSString *Disk(NSString *p) { return [NSString stringWithContentsOfFile:p encoding:NSUTF8StringEncoding error:nil]; }
BOOL Exists(NSString *p) { return [[NSFileManager defaultManager] fileExistsAtPath:p]; }
NSString *Kept() { return [MCGuiScratch() stringByAppendingPathComponent:@"kept"]; }
NSString *Launched() { return [MCGuiScratch() stringByAppendingPathComponent:@"scratch-launch.txt"]; }
NSString *LockOf(NSString *folder) {
    return [folder.stringByDeletingLastPathComponent
        stringByAppendingPathComponent:[NSString stringWithFormat:@".%@.lock", folder.lastPathComponent]];
}
NSString *SettingsText() {
    return [NSString stringWithContentsOfFile:NSProcessInfo.processInfo.environment[@"MUTIBLE_SETTINGS"]
                                     encoding:NSUTF8StringEncoding error:nil] ?: @"";
}
BOOL Recent(NSString *folder) {
    for (NSString *f in MCRecentFolders())
        if ([Real(f) isEqualToString:Real(folder)]) return YES;
    return NO;
}
void Type(EditorController *c, NSString *s) {
    NSTextView *tv = Text(c);
    MCGuiUndoGroup(tv.undoManager, ^{
        tv.selectedRange = NSMakeRange(0, 0);
        [tv insertText:s replacementRange:tv.selectedRange];
    });
}
void CloseWindow(EditorController *c) {
    NSArray<MCTab *> *tabs = [NSArray arrayWithArray:[c tabs]];
    for (MCTab *t in tabs) [c closeTab:t prompt:NO];
    [c.terminalPanel closeAll];
    [c.window performClose:nil];
}
// File > Save, as the menu sends it (a nil sender is mutible's own save).
NSMenuItem *SaveItem() {
    return [[NSMenuItem alloc] initWithTitle:@"Save" action:@selector(saveCurrentFile:) keyEquivalent:@"s"];
}
EditorController *OpenScratch() { return [(NSObject *)NSApp.delegate openScratchWindow]; }
}  // namespace

MC_GUI_SUITE(scratch_workspace) {
    __block NSString *settingsWere = nil, *ws = nil, *ws2 = nil, *ws3 = nil, *ws4 = nil, *file = nil;
    __block EditorController *c = nil;
    __block NSUInteger before = 0, alerts = 0;
    __block NSMutableArray<NSString *> *asked = nil;
    __block NSString *saveDir = nil;

    // ---- a launch with nothing to open
    MCGuiStep(@"window.on-launch = scratch, for a second app", ^{
        settingsWere = SettingsText();
        MCGuiSetSettings([settingsWere stringByAppendingString:@"\nwindow.on-launch = scratch\n"]);
        [[NSFileManager defaultManager] removeItemAtPath:Launched() error:nil];
    });
    MCGuiAsync(@"a second app, launched with nothing to open, opens a temporary workspace", 90,
               ^(MCGuiDone done) {
        MCGuiRunChild(@"_scratch_launch", nil, ^(int status, NSString *out) {
            GCHECK(status == 0);
            GCHECK(![out containsString:@"FAIL"]);
            if (status != 0 || [out containsString:@"FAIL"]) MCGuiNote(@"child:\n%@", out);
            done();
        });
    });
    MCGuiStep(@"the settings as they were; its window closed as it ended, the empty folder with it", ^{
        MCGuiSetSettings(settingsWere);
        NSString *left = [Disk(Launched()) stringByTrimmingCharactersInSet:NSCharacterSet.newlineCharacterSet];
        MCGuiNote(@"the second app's workspace: %@", left);
        GCHECK(left.length > 0);
        if (!left.length) return;
        GCHECK(MCScratchIsWorkspace(left));
        GCHECK(!Exists(left));   // the harness closes its windows before it ends
        GCHECK(!Exists(LockOf(left)));
    });
    MCGuiStep(@"an empty one nobody holds (an app that crashed) goes at the next launch", ^{
        NSString *orphan = MCScratchMakeWorkspace();
        GCHECK(orphan != nil);
        if (!orphan) return;
        GCHECK(MCScratchFolderIsEmpty(orphan));
        MCScratchRemoveLeftovers();
        GCHECK(!Exists(orphan));
    });

    // ---- a temporary workspace's window, here
    MCGuiStep(@"a temporary workspace's window", ^{
        before = MCGuiControllers().count;
        c = OpenScratch();
        GCHECK(c != nil);
        if (!c) return;
        MCGuiSetKeyWindow(c.window);
        ws = c.rootPath;
        MCGuiNote(@"workspace: %@, title: %@", ws, c.window.title);
        GCHECK(MCGuiControllers().count == before + 1);
        GCHECK(c.isScratchWorkspace);
        GCHECK([Real(ws) hasPrefix:[Real(MCScratchRoot()) stringByAppendingString:@"/"]]);
        GCHECK(MCScratchFolderIsEmpty(ws));
        GCHECK_EQ_STR(c.window.title, @"temporary workspace — mutible");
        GCHECK([EmptyLabel(c).stringValue containsString:@"temporary workspace"]);
        GCHECK(!Recent(ws));
        // The window holds it: no other hold, here or in another mutible.
        GCHECK(Exists(LockOf(ws)));
        GCHECK([MCScratchHold holdFolder:ws] == nil);
        // File > Open Temporary Workspace…, with no key.
        NSMenuItem *item = nil;
        for (NSMenuItem *top in NSApp.mainMenu.itemArray)
            for (NSMenuItem *it in top.submenu.itemArray)
                if (it.action == @selector(openTemporaryWorkspace:)) item = it;
        GCHECK(item != nil);
        GCHECK_EQ_STR(item.title, @"Open Temporary Workspace…");
        GCHECK(item.keyEquivalent.length == 0);
    });
    MCGuiStep(@"a file in it", ^{
        file = [ws stringByAppendingPathComponent:@"notes.txt"];
        MCGuiWriteFile(file, @"one\n");
        GCHECK([c showFile:file]);
    });
    MCGuiWait(@"notes.txt on show", 10, ^BOOL { return [Text(c).string hasPrefix:@"one"]; });
    MCGuiStep(@"its title names the workspace by what it is", ^{
        MCGuiNote(@"title: %@", c.window.title);
        GCHECK([c.window.title containsString:@"notes.txt — temporary workspace"]);
        GCHECK(![c.window.title containsString:ws.lastPathComponent]);
    });
    MCGuiStep(@"typed: unsaved, and auto-save waits for the user's save", ^{
        Type(c, @"two ");
        GCHECK(c.dirty);
        GCHECK(![c tabTakesAutoSave:[c tabForPath:file]]);
    });
    MCGuiStep(@"mutible's own save (Run File's) writes it in place, asking nothing", ^{
        asked = [NSMutableArray array];
        MCScratchPanelAnswer = ^NSString *(NSString *kind, NSString *dir, NSString *name) {
            [asked addObject:kind];
            (void)dir;
            (void)name;
            return nil;
        };
        [c saveCurrentFile:nil];
        GCHECK(asked.count == 0);
        GCHECK(!c.dirty);
        GCHECK_EQ_STR(Disk(file), @"two one\n");
        GCHECK(c.isScratchWorkspace);
    });
    MCGuiStep(@"the user's Save asks where to keep it first; Cancel changes nothing", ^{
        Type(c, @"three ");
        [asked removeAllObjects];
        [c saveCurrentFile:SaveItem()];   // as the menu sends it
        MCGuiNote(@"asked: %@", asked);
        GCHECK(asked.count == 1 && [asked.firstObject isEqualToString:@"keep"]);
        GCHECK(c.isScratchWorkspace);
        GCHECK(c.dirty);
        GCHECK_EQ_STR(Disk(file), @"two one\n");
        GCHECK(Exists(ws));
        GCHECK_EQ_STR(c.rootPath, ws);
    });
    MCGuiStep(@"a place among the temporary workspaces is refused, and nothing moves", ^{
        alerts = MCGuiAlertsShown().count;
        NSString *bad = [MCScratchRoot() stringByAppendingPathComponent:@"mine"];
        MCScratchPanelAnswer = ^NSString *(NSString *kind, NSString *dir, NSString *name) {
            [asked addObject:kind];
            (void)dir;
            (void)name;
            return bad;
        };
        [c saveCurrentFile:SaveItem()];
        GCHECK(MCGuiAlertsShown().count == alerts + 1);
        MCGuiNote(@"said: %@", MCGuiAlertsShown().lastObject);
        GCHECK([MCGuiAlertsShown().lastObject containsString:@"temporary"]);
        GCHECK(!Exists(bad));
        GCHECK(c.isScratchWorkspace && c.dirty && Exists(ws));
    });
    MCGuiStep(@"a terminal in it", ^{ [c showTerminalPanel]; });
    MCGuiWait(@"the terminal at its prompt in the workspace", 20, ^BOOL {
        TerminalView *t = c.terminalPanel.terminals.firstObject;
        return t.atPrompt && [Real(t.directory) isEqualToString:Real(ws)];
    });
    MCGuiStep(@"kept as kept/proj: the folder moves there and the window follows, then the save", ^{
        [[NSFileManager defaultManager] createDirectoryAtPath:Kept() withIntermediateDirectories:YES
                                                   attributes:nil error:nil];
        NSString *dest = [Kept() stringByAppendingPathComponent:@"proj"];
        [asked removeAllObjects];
        MCScratchPanelAnswer = ^NSString *(NSString *kind, NSString *dir, NSString *name) {
            [asked addObject:kind];
            (void)dir;
            (void)name;
            return dest;
        };
        [c saveCurrentFile:SaveItem()];
        MCGuiNote(@"asked: %@, root: %@, title: %@", asked, c.rootPath, c.window.title);
        GCHECK(asked.count == 1);   // a file already there: no second panel
        GCHECK(!c.isScratchWorkspace);
        GCHECK_EQ_STR(Real(c.rootPath), Real(dest));
        GCHECK(!Exists(ws));
        GCHECK(!Exists(LockOf(ws)));
        NSString *moved = [dest stringByAppendingPathComponent:@"notes.txt"];
        GCHECK_EQ_STR(Real(c.currentPath), Real(moved));
        GCHECK_EQ_STR(Disk(moved), @"three two one\n");
        GCHECK(!c.dirty);
        GCHECK([c.window.title containsString:@"notes.txt — proj"]);
        GCHECK(![c.window.title containsString:@"temporary"]);
        GCHECK(Recent(dest));
        GCHECK_EQ_STR(Real(c.lsp.root), Real(dest));
        GCHECK(![EmptyLabel(c).stringValue containsString:@"temporary workspace"]);
    });
    MCGuiWait(@"the terminal at its prompt followed it", 20, ^BOOL {
        TerminalView *t = c.terminalPanel.terminals.firstObject;
        return t.atPrompt && [Real(t.directory) isEqualToString:Real([Kept() stringByAppendingPathComponent:@"proj"])];
    });
    MCGuiStep(@"close its window", ^{
        CloseWindow(c);
        c = nil;
        MCGuiSetKeyWindow(nil);
    });
    MCGuiWait(@"it is gone", 10, ^BOOL { return MCGuiControllers().count == before; });
    MCGuiStep(@"the kept folder stays as it was, no temporary workspace any more", ^{
        NSString *dest = [Kept() stringByAppendingPathComponent:@"proj"];
        GCHECK_EQ_STR(Disk([dest stringByAppendingPathComponent:@"notes.txt"]), @"three two one\n");
        GCHECK(![MCScratchKeptWorkspaces() containsObject:ws]);
    });

    // ---- Save As: the workspace's place, then the file's in it
    MCGuiStep(@"another temporary workspace with draft.txt", ^{
        c = OpenScratch();
        GCHECK(c != nil);
        if (!c) return;
        MCGuiSetKeyWindow(c.window);
        ws2 = c.rootPath;
        file = [ws2 stringByAppendingPathComponent:@"draft.txt"];
        MCGuiWriteFile(file, @"# Draft\n");
        GCHECK([c showFile:file]);
    });
    MCGuiWait(@"draft.txt on show", 10, ^BOOL { return [Text(c).string hasPrefix:@"# Draft"]; });
    MCGuiStep(@"Save As, the file's panel cancelled: the folder goes back, nothing changed", ^{
        Type(c, @"Hello\n");
        [asked removeAllObjects];
        NSString *dest = [Kept() stringByAppendingPathComponent:@"proj2"];
        MCScratchPanelAnswer = ^NSString *(NSString *kind, NSString *dir, NSString *name) {
            [asked addObject:kind];
            (void)dir;
            (void)name;
            if ([kind isEqualToString:@"keep"]) return dest;
            GCHECK(Exists(dir));   // the panel opens in the kept folder
            return nil;
        };
        [c saveFileAs:nil];
        MCGuiNote(@"asked: %@", asked);
        GCHECK(asked.count == 2 && [asked[0] isEqualToString:@"keep"] && [asked[1] isEqualToString:@"save"]);
        GCHECK(c.isScratchWorkspace);
        GCHECK_EQ_STR(c.rootPath, ws2);
        GCHECK(Exists(file));
        GCHECK(!Exists(dest));
        GCHECK(c.dirty);
        GCHECK_EQ_STR(Disk(file), @"# Draft\n");
        GCHECK_EQ_STR(c.currentPath, file);
    });
    MCGuiStep(@"Save As answered, into a subfolder made in the panel: kept, and saved there", ^{
        [asked removeAllObjects];
        NSString *dest = [Kept() stringByAppendingPathComponent:@"proj2"];
        MCScratchPanelAnswer = ^NSString *(NSString *kind, NSString *dir, NSString *name) {
            [asked addObject:kind];
            (void)dir;
            (void)name;
            if ([kind isEqualToString:@"keep"]) return dest;
            saveDir = dir;
            NSString *docs = [dir stringByAppendingPathComponent:@"docs"];   // New Folder, in the panel
            [[NSFileManager defaultManager] createDirectoryAtPath:docs withIntermediateDirectories:NO
                                                       attributes:nil error:nil];
            return [docs stringByAppendingPathComponent:name];
        };
        [c saveFileAs:nil];
        MCGuiNote(@"asked: %@, panel in %@, now %@", asked, saveDir, c.currentPath);
        GCHECK(asked.count == 2);
        GCHECK_EQ_STR(Real(saveDir), Real(dest));
        GCHECK(!c.isScratchWorkspace);
        GCHECK_EQ_STR(Real(c.rootPath), Real(dest));
        GCHECK(!Exists(ws2));
        NSString *saved = [dest stringByAppendingPathComponent:@"docs/draft.txt"];
        GCHECK_EQ_STR(Real(c.currentPath), Real(saved));
        GCHECK_EQ_STR(Disk(saved), @"Hello\n# Draft\n");
        GCHECK_EQ_STR(Disk([dest stringByAppendingPathComponent:@"draft.txt"]), @"# Draft\n");   // moved, as it was
        GCHECK(!c.dirty);
    });
    MCGuiStep(@"close its window", ^{
        CloseWindow(c);
        c = nil;
        MCGuiSetKeyWindow(nil);
    });
    MCGuiWait(@"it is gone", 10, ^BOOL { return MCGuiControllers().count == before; });

    // ---- closing: an empty one goes, one with a file stays and is listed
    MCGuiStep(@"two more: one left empty, one an agent writes a file into; both closed", ^{
        EditorController *empty = OpenScratch(), *used = OpenScratch();
        GCHECK(empty && used);
        if (!empty || !used) return;
        ws3 = empty.rootPath;
        ws4 = used.rootPath;
        GCHECK(![ws3 isEqualToString:ws4]);
        MCGuiWriteFile([ws4 stringByAppendingPathComponent:@"agent.txt"], @"written by an agent\n");
        CloseWindow(empty);
        CloseWindow(used);
        MCGuiSetKeyWindow(nil);
    });
    MCGuiWait(@"both gone", 10, ^BOOL { return MCGuiControllers().count == before; });
    MCGuiStep(@"the empty folder went with its window; the other stays, listed", ^{
        GCHECK(!Exists(ws3));
        GCHECK(!Exists(LockOf(ws3)));
        GCHECK(Exists([ws4 stringByAppendingPathComponent:@"agent.txt"]));
        GCHECK(!Exists(LockOf(ws4)));   // nobody holds it now
        GCHECK([MCScratchKeptWorkspaces() containsObject:ws4]);
        // A launch leaves it too: something is in it.
        MCScratchRemoveLeftovers();
        GCHECK(Exists(ws4));
    });
    MCGuiStep(@"File > Open Temporary Workspace… lists a new one, then the kept one", ^{
        EditorController *main = MCGuiController();
        [main openTemporaryWorkspace:nil];
        NSView *palette = MCCommandPaletteIn(main.window);
        GCHECK(palette != nil);
        NSArray<NSString *> *labels = palette ? MCCommandPaletteLabels(palette) : @[];
        MCGuiNote(@"listed: %@", labels);
        GCHECK(labels.count >= 2);
        GCHECK_EQ_STR(labels.firstObject, @"New Temporary Workspace");
        GCHECK([labels containsObject:ws4.lastPathComponent]);
        NSTextView *field = (NSTextView *)MCCommandPaletteField(palette).currentEditor;
        [field doCommandBySelector:@selector(cancelOperation:)];
    });
    MCGuiWait(@"the palette closed", 10, ^BOOL { return MCCommandPaletteIn(MCGuiController().window) == nil; });
    MCGuiStep(@"tidy up", ^{
        MCScratchPanelAnswer = nil;
        NSFileManager *fm = [NSFileManager defaultManager];
        [fm removeItemAtPath:ws4 error:nil];
        [fm removeItemAtPath:Kept() error:nil];
    });
}

// The second app: launched with nothing to open, under window.on-launch =
// scratch. It writes its workspace's folder down for the suite above; the
// harness closes its window as it ends, which removes the empty folder.
MC_GUI_SUITE(_scratch_launch) {
    MCGuiWait(@"the temporary workspace's window made key", 10, ^BOOL {
        for (EditorController *x in MCGuiControllers())
            if (x.isScratchWorkspace && MCGuiWindowMadeKey() == x.window) return YES;
        return NO;
    });
    MCGuiStep(@"one window on a new, empty temporary workspace, titled so, held, no recent folder", ^{
        NSMutableArray<EditorController *> *scratch = [NSMutableArray array];
        for (EditorController *x in MCGuiControllers()) {
            MCGuiNote(@"window on %@: %@", x.rootPath, x.window.title);
            if (x.isScratchWorkspace) [scratch addObject:x];
        }
        GCHECK(scratch.count == 1);
        EditorController *c = scratch.firstObject;
        if (!c) return;
        GCHECK([Real(c.rootPath) hasPrefix:[Real(MCScratchRoot()) stringByAppendingString:@"/"]]);
        GCHECK(MCScratchFolderIsEmpty(c.rootPath));
        GCHECK_EQ_STR(c.window.title, @"temporary workspace — mutible");
        GCHECK([MCScratchHold holdFolder:c.rootPath] == nil);
        GCHECK(!Recent(c.rootPath));
        [[c.rootPath stringByAppendingString:@"\n"] writeToFile:Launched() atomically:YES
                                                       encoding:NSUTF8StringEncoding error:nil];
    });
}
