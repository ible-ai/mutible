// EditorController+Scratch.mm — a window on a temporary workspace
// (2026-12-23, the owner's; the rules are the core's ScratchWorkspace.h,
// the folders on disk ScratchStore.h).
//
// window.on-launch = scratch (the default) opens a launch with nothing to
// open on a new folder in ~/Library/Application Support/Mutible/Scratch.
// The window is an ordinary folder window: the tree, terminals and agents
// work in it, and anything written there stays. What differs:
//
//   - the title names it "temporary workspace", never its made-up name,
//     and the empty editor says what it is;
//   - it is no recent folder and keeps no folder session (each launch
//     makes one, and sessions.json keeps 50 folders: they would push the
//     user's own out), though its window record comes back as any other;
//   - the user's first save of a file in it (Save, Save As, Save All, a
//     close question's Save) asks first where to keep the workspace: a save
//     panel for its place and name, New Folder in it. The folder moves
//     there whole, and the window follows it as Open Parent Folder's widen
//     does (changeRootTo:keepingTabs:): the tabs' paths, the tree, the
//     servers, Git, the agents, the watcher, the backups written again
//     under the new folder, and the terminals at a prompt moved by a cd
//     (a busy one keeps working where it was: a move on one disk keeps the
//     folder itself). Then the file is saved where it moved; an untitled
//     buffer, or Save As, gets the save panel in the kept folder first.
//     Cancel at either panel leaves everything as it was;
//   - auto-save waits there (the text stays in the backups, which bring it
//     back), saying so once; mutible's own saves (Run File's, an agent's)
//     write in place without asking;
//   - closing the window removes the folder when nothing is in it and no
//     backup was written for it; a launch removes those left so.
//
// File > Open Temporary Workspace… opens a new one, or one kept with
// something in it.
#import "EditorController+Private.h"
#import "EditorController+ScratchIvars.h"
#import "AppSettings.h"
#import "ControlServer.h"
#import "PalettePanel.h"
#import "ScratchStore.h"
#import "Terminal.h"
#import "TerminalPanel.h"
#import "Keymap.h"

#include "FileDetails.h"
#include "ScratchWorkspace.h"

#include <climits>
#include <cstdlib>

// Set by the GUI checks: the answer to a panel this category would show,
// in place of the panel. `kind` is @"keep" (the workspace's new place, a
// path whose last part is the folder's name) or @"save" (an untitled
// buffer's or Save As's file); nil is Cancel.
NSString * (^MCScratchPanelAnswer)(NSString *kind, NSString *directory, NSString *name) = nil;

static std::string U8(NSString *s) { return s.UTF8String ?: ""; }

// A folder's path with the links of its parent resolved: the same after
// the folder itself has moved away, as the terminals' folders (which the
// shells report resolved) are compared after the move.
// The path with its parent resolved by realpath(3), as a shell reports it
// (/private/tmp, not /tmp: stringByResolvingSymlinksInPath strips
// /private). Only the parent, so it works for a folder already moved.
static NSString *MCScratchResolved(NSString *path) {
    NSString *parent = path.stringByDeletingLastPathComponent;
    char buf[PATH_MAX];
    if (parent.length && realpath(parent.fileSystemRepresentation, buf))
        return [@(buf) stringByAppendingPathComponent:path.lastPathComponent];
    return path;
}

static NSString *MCScratchHomeLabel(NSString *folder) {
    return @(ParentFolder::label(U8(folder), U8(NSHomeDirectory())).c_str());
}

@implementation EditorController (Scratch)

- (BOOL)isScratchWorkspace { return _scratchWindow; }

// rootChanged's: whether the window's folder is a temporary workspace now,
// and its hold on it.
- (void)scratchRootChanged {
    NSString *root = self.hasNoFolder ? nil : _root.path;
    _scratchWindow = root && MCScratchIsWorkspace(root);
    if (_scratchHold && !(_scratchWindow && [_scratchHold.folder isEqualToString:root])) {
        // Moved to another folder (Open Folder, Open Recent): the workspace
        // left behind goes when nothing is in it. A kept one moved away is
        // no longer there to go.
        MCScratchHold *hold = _scratchHold;
        _scratchHold = nil;
        MCScratchRemoveIfUnused(hold.folder, hold);
    }
    if (_scratchWindow && !_scratchHold) _scratchHold = [MCScratchHold holdFolder:root];
}

- (NSString *)scratchEmptyEditorText {
    NSString *newFile = MCKeymapGlyphs(@"explorer.newFile");
    NSString *make = newFile.length ? [NSString stringWithFormat:@"Press %@ for a new file", newFile]
                                    : @"Make a file with File > New File…";
    return [NSString stringWithFormat:@"A temporary workspace. %@; the first save asks where to keep "
                                      @"this folder.", make];
}

// Whether a tab's file is the workspace's: inside its folder, or an
// untitled buffer of the window.
- (BOOL)scratchHoldsTab:(MCTab *)t {
    if (!_scratchWindow || !t) return NO;
    if (t.untitled) return YES;
    if (!t.currentPath) return NO;
    return Scratch::inside(U8(t.currentPath), U8(_root.path)) ||
           Scratch::inside(U8(MCScratchResolved(t.currentPath)), U8(MCScratchResolved(_root.path)));
}

- (BOOL)scratchHoldsAutoSaveOf:(MCTab *)t {
    if (Scratch::saveStep(_scratchWindow, Scratch::SaveBy::Auto, [self scratchHoldsTab:t]) !=
        Scratch::SaveStep::Wait)
        return NO;
    if (!_scratchAutoSaveNoted && t.dirty &&
        [AppSettings shared].settings.autoSave() != Settings::AutoSave::Off) {
        _scratchAutoSaveNoted = YES;
        __weak EditorController *weakSelf = self;
        dispatch_async(dispatch_get_main_queue(), ^{
            [weakSelf showStatusNote:@"Auto-save waits in a temporary workspace: your changes are kept, "
                                     @"and ⌘S asks where to keep the folder"];
        });
    }
    return YES;
}

// ------------------------------------------------------------ the panels
- (NSString *)scratchAskKeepPlace {
    NSString *name = @(Scratch::kSuggestedName);
    if (MCScratchPanelAnswer) return MCScratchPanelAnswer(@"keep", nil, name);
    NSSavePanel *p = [NSSavePanel savePanel];
    p.title = @"Keep Workspace";
    p.message = @"This window's folder is temporary. Choose where to keep it and give it a name: "
                @"everything in it moves there, and the window follows.";
    p.prompt = @"Keep";
    p.nameFieldLabel = @"Folder name:";
    p.nameFieldStringValue = name;
    p.canCreateDirectories = YES;
    p.showsTagField = NO;
    if ([p runModal] != NSModalResponseOK || !p.URL.path.length) return nil;
    return p.URL.path;
}

- (NSString *)scratchAskSavePathIn:(NSString *)directory name:(NSString *)name {
    if (MCScratchPanelAnswer) return MCScratchPanelAnswer(@"save", directory, name);
    NSSavePanel *p = [NSSavePanel savePanel];
    p.directoryURL = [NSURL fileURLWithPath:directory];
    p.nameFieldStringValue = name ?: @"";
    p.canCreateDirectories = YES;   // the subfolder it goes in, made here first
    if ([p runModal] != NSModalResponseOK || !p.URL.path.length) return nil;
    return p.URL.path;
}

// ------------------------------------------------------- keeping it
- (BOOL)scratchMoveFrom:(NSString *)from to:(NSString *)dest {
    NSError *err = nil;
    if ([[NSFileManager defaultManager] moveItemAtPath:from toPath:dest error:&err]) return YES;
    [self warn:[NSString stringWithFormat:@"The workspace could not be moved to %@: %@",
                                          MCScratchHomeLabel(dest), err.localizedDescription ?: @""]];
    return NO;
}

// The window follows its folder, moved from `from` to `dest`.
- (void)scratchFollowFrom:(NSString *)from to:(NSString *)dest {
    [self pathMovedFrom:from to:dest];   // the tabs' paths
    // A shell at its prompt in the old folder goes to the same place in
    // the new one (TerminalView's cd, kept out of the history); a busy one
    // stays, still in the same folder, which a move on one disk keeps.
    NSString *realFrom = MCScratchResolved(from);
    for (TerminalView *t in self.terminalPanel.terminals) {
        std::string moved = Scratch::reroot(U8(t.directory), U8(from), U8(dest));
        if (moved.empty()) moved = Scratch::reroot(U8(t.directory), U8(realFrom), U8(dest));
        if (!moved.empty()) [t setDirectory:@(moved.c_str())];
    }
    [self changeRootTo:dest keepingTabs:YES];
    self.emptyLabel.stringValue = [self emptyEditorText];
    [self showStatusNote:[NSString stringWithFormat:@"The workspace is kept as %@", MCScratchHomeLabel(dest)]];
}

- (MCScratchSave)scratchBeforeSaving:(NSArray<MCTab *> *)tabs saveAs:(BOOL)saveAs panel:(BOOL)panel {
    if (!_scratchWindow) return MCScratchSaveGoOn;
    BOOL keep = NO;
    for (MCTab *t in tabs)
        if (Scratch::saveStep(_scratchWindow, Scratch::SaveBy::User, [self scratchHoldsTab:t]) ==
            Scratch::SaveStep::KeepFirst)
            keep = YES;
    if (!keep) return MCScratchSaveGoOn;
    NSString *dest = [self scratchAskKeepPlace];
    if (!dest.length) return MCScratchSaveCancelled;
    NSString *from = _root.path;
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *realDest = [dest.stringByDeletingLastPathComponent.stringByResolvingSymlinksInPath
        stringByAppendingPathComponent:dest.lastPathComponent];
    const std::string refusal =
        Scratch::keepRefusal(U8(from.stringByResolvingSymlinksInPath), U8(realDest),
                             U8(MCScratchRoot().stringByResolvingSymlinksInPath), [fm fileExistsAtPath:dest]);
    if (!refusal.empty()) {
        [self warn:@(refusal.c_str())];
        return MCScratchSaveCancelled;
    }
    MCTab *only = tabs.count == 1 ? tabs.firstObject : nil;
    const BOOL second = panel && only && only == _activeTab && Scratch::panelAfterKeep(only.untitled, saveAs);
    if (!second) {
        if (![self scratchMoveFrom:from to:dest]) return MCScratchSaveCancelled;
        [self scratchFollowFrom:from to:dest];
        return MCScratchSaveGoOn;
    }
    // The file's own panel opens in the kept folder, so the folder moves
    // first, with nothing watching it go: a Cancel there moves it back, and
    // the window never saw it leave.
    [self stopWatching];
    if (![self scratchMoveFrom:from to:dest]) {
        [self startWatching:from];
        return MCScratchSaveCancelled;
    }
    NSString *file = @(Scratch::reroot(U8(only.currentPath), U8(from), U8(dest)).c_str());
    NSString *dir = file.length ? file.stringByDeletingLastPathComponent : dest;
    BOOL isDir = NO;
    if (![fm fileExistsAtPath:dir isDirectory:&isDir] || !isDir) dir = dest;
    NSString *path = [self scratchAskSavePathIn:dir name:only.currentPath.lastPathComponent];
    if (!path.length) {
        NSError *err = nil;
        if (![fm moveItemAtPath:dest toPath:from error:&err]) {
            // Not back: the window follows where it is rather than lose it.
            [self scratchFollowFrom:from to:dest];
            return MCScratchSaveCancelled;
        }
        [self startWatching:from];
        return MCScratchSaveCancelled;
    }
    [self scratchFollowFrom:from to:dest];
    [self saveActiveTabAs:path];
    return MCScratchSaveDone;
}

- (BOOL)scratchMaySaveTabs:(NSArray<MCTab *> *)tabs {
    return [self scratchBeforeSaving:tabs saveAs:NO panel:NO] != MCScratchSaveCancelled;
}

// ------------------------------------------------------- the window going
- (void)scratchWindowClosing {
    if (!_scratchWindow) return;
    MCScratchHold *hold = _scratchHold;
    _scratchHold = nil;
    // Nothing in it and no backup for it: nothing to keep. Else it stays,
    // listed by File > Open Temporary Workspace….
    MCScratchRemoveIfUnused(_root.path, hold);
}

// ------------------------------------- File > Open Temporary Workspace…
- (void)openTemporaryWorkspace:(id)sender {
    (void)sender;
    NSArray<NSString *> *kept = MCScratchKeptWorkspaces();
    if (!self.window) return;
    NSMutableArray<NSString *> *labels = [NSMutableArray arrayWithObject:@"New Temporary Workspace"];
    NSMutableArray<NSString *> *details = [NSMutableArray arrayWithObject:@""];
    NSFileManager *fm = [NSFileManager defaultManager];
    for (NSString *folder in kept) {
        [labels addObject:folder.lastPathComponent];
        NSMutableArray<NSString *> *names = [NSMutableArray array];
        for (NSString *n in [[fm contentsOfDirectoryAtPath:folder error:nil]
                                sortedArrayUsingSelector:@selector(localizedStandardCompare:)])
            if (![n isEqualToString:@".DS_Store"] && names.count < 3) [names addObject:n];
        [details addObject:[names componentsJoinedByString:@", "]];
    }
    __weak EditorController *weakSelf = self;
    MCPalettePick *pick = [MCPalettePick new];
    pick.placeholder = @"Open a temporary workspace";
    pick.labels = labels;
    pick.details = details;
    pick.emptyText = @"No temporary workspace matches";
    pick.choose = ^(NSInteger i) {
        if (i == 0) [weakSelf openScratchFolder:nil];
        else if (i > 0 && (NSUInteger)i <= kept.count) [weakSelf openScratchFolder:kept[(NSUInteger)i - 1]];
    };
    MCPaletteContext *ctx = [MCPaletteContext new];
    ctx.pick = pick;
    MCShowPalette(self.window, @"", ctx);
}

// A kept workspace's window (the one already on it comes forward), or a
// new workspace's when nil.
- (void)openScratchFolder:(NSString *)folder {
    id<MCControlAppHost> host = (id<MCControlAppHost>)NSApp.delegate;
    if (![host respondsToSelector:@selector(controlOpenWindowAtPath:)]) return;
    if (!folder) folder = MCScratchMakeWorkspace();
    if (!folder) {
        [self warn:@"A temporary workspace could not be made."];
        return;
    }
    EditorController *c = [host controlControllerRootedAt:folder] ?: [host controlOpenWindowAtPath:folder];
    [c.window makeKeyAndOrderFront:nil];
}

@end
