// EditorController+ParentFolder.mm — Open Parent Folder… (2026-12-22, the
// owner: "I think you should always be able to open parent folders, but if
// you don't want to expand access, you should be forced to open a new mbl
// window"). The tree stops at the window's folder, and so do Find in
// Folder, the language servers' root, the agents' workspace and Git; a
// folder above it opens only by a choice, never silently:
//
//   - Open in New Window (the default button): a window on that folder,
//     this one left on its own;
//   - Widen This Window: this window's folder becomes that folder, through
//     the same changeRootTo: Open Folder takes (EditorController+Tree.mm),
//     with the tabs kept open and the terminals where they are;
//   - Cancel.
//
// A folder some window is on already brings that window forward and asks
// nothing, as `mutible window --folder` does. The folders on offer, their
// labels and the title's path menu are the core's (ParentFolder in
// FileDetails.h). Ways in: File > Open Parent Folder… and the palette (a
// pick list of the folders above, nearest first), the tree's right click on
// empty space and on the focus bar, and the title: a right click on the
// title bar (MCKeyboardWindow's titleMenuForEvent) or a Command-click on
// the title while a file is on show (window:shouldPopUpDocumentPathMenu:)
// shows the path's folders as Finder's title does. Not for a window over
// SSH or one with no folder.
#import "EditorController+Private.h"
#import "Appearance.h"
#import "Browser.h"
#import "ControlServer.h"
#import "PalettePanel.h"
#import "TerminalPanel.h"

#include "FileDetails.h"

@implementation EditorController (ParentFolder)

- (BOOL)canOpenParentFolder {
    return !self.hasNoFolder && !self.sessionIsRemote && _root.path.length &&
           !ParentFolder::above(Utf8String(_root.path)).empty();
}

- (NSArray<NSString *> *)parentFoldersOffered {
    NSMutableArray<NSString *> *out = [NSMutableArray array];
    if (![self canOpenParentFolder]) return out;
    for (const std::string &p : ParentFolder::above(Utf8String(_root.path))) [out addObject:@(p.c_str())];
    return out;
}

static NSString *MCParentLabel(NSString *folder) {
    return @(ParentFolder::label(Utf8String(folder), Utf8String(NSHomeDirectory())).c_str());
}

// The menu item's and the palette's: a folder named by the item (the
// title's path menu, the tree's), else the palette's pick of the folders
// above.
- (void)openParentFolder:(id)sender {
    id named = [sender respondsToSelector:@selector(representedObject)] ? [sender representedObject] : nil;
    if ([named isKindOfClass:NSString.class]) {
        [self openParentFolderAt:named];
        return;
    }
    NSArray<NSString *> *folders = [self parentFoldersOffered];
    if (!folders.count || !self.window) {
        NSBeep();
        return;
    }
    NSMutableArray<NSString *> *labels = [NSMutableArray array], *details = [NSMutableArray array];
    for (NSUInteger i = 0; i < folders.count; i++) {
        [labels addObject:MCParentLabel(folders[i])];
        [details addObject:i == 0 ? @"parent" : @""];
    }
    __weak EditorController *weakSelf = self;
    MCPalettePick *pick = [MCPalettePick new];
    pick.placeholder = @"Open a folder above this window's";
    pick.labels = labels;
    pick.details = details;
    pick.emptyText = @"No folder matches";
    pick.choose = ^(NSInteger i) {
        if (i >= 0 && (NSUInteger)i < folders.count) [weakSelf openParentFolderAt:folders[(NSUInteger)i]];
    };
    MCPaletteContext *ctx = [MCPaletteContext new];
    ctx.pick = pick;
    MCShowPalette(self.window, @"", ctx);
}

// A folder above the window's: the window already on it comes forward,
// else the question.
- (void)openParentFolderAt:(NSString *)folder {
    if (![self canOpenParentFolder] || ![self.parentFoldersOffered containsObject:folder]) {
        NSBeep();
        return;
    }
    id<MCControlAppHost> host = (id<MCControlAppHost>)NSApp.delegate;
    if ([host respondsToSelector:@selector(controlControllerRootedAt:)]) {
        EditorController *there = [host controlControllerRootedAt:folder];
        if (there && there != self) {
            [there.window makeKeyAndOrderFront:nil];
            return;
        }
    }
    NSString *name = MCParentLabel(folder);
    NSAlert *a = [[NSAlert alloc] init];
    a.messageText = [NSString stringWithFormat:@"Open %@ in a new window, or widen this window to it?", name];
    a.informativeText = [NSString stringWithFormat:
        @"Widening makes %@ this window's folder: the file tree, Find in Folder, the language "
        @"servers, the agents and Git all cover it. Tabs stay open and terminals stay where "
        @"they are. A new window leaves this one on %@.",
        name, MCParentLabel(_root.path)];
    [a addButtonWithTitle:@"Open in New Window"];   // the default: nothing widens
    [a addButtonWithTitle:@"Widen This Window"];
    [a addButtonWithTitle:@"Cancel"];
    __weak EditorController *weakSelf = self;
    [a beginSheetModalForWindow:self.window completionHandler:^(NSModalResponse r) {
        EditorController *s = weakSelf;
        if (!s) return;
        if (r == NSAlertFirstButtonReturn) [s openFolderInOwnWindow:folder];
        else if (r == NSAlertSecondButtonReturn) [s widenToFolder:folder];
    }];
}

- (void)openFolderInOwnWindow:(NSString *)folder {
    id<MCControlAppHost> host = (id<MCControlAppHost>)NSApp.delegate;
    if (![host respondsToSelector:@selector(controlOpenWindowAtPath:)]) return;
    EditorController *c = [host controlControllerRootedAt:folder] ?: [host controlOpenWindowAtPath:folder];
    [c.window makeKeyAndOrderFront:nil];
}

- (void)widenToFolder:(NSString *)folder {
    if (![self.parentFoldersOffered containsObject:folder]) return;
    [self changeRootTo:folder keepingTabs:YES];
}

// changeRootTo:keepingTabs:'s last steps for the tabs it kept: each unsaved
// tab's backup written again under the new folder (so reopening the old
// folder does not offer it), the new folder's session listing them, the
// tab on show sent to the new folder's servers, and the old folder shown
// in the tree.
- (void)folderWidenedFrom:(NSString *)was {
    for (MCTab *t in [self tabs])
        if (t.hasBackup) t.backedUpPath = nil;   // tabNeedsBackup: written again
    [self writeBackups];
    [self saveSession];
    if (self.textView.editable && _activeTab && !_activeTab.showingMessage && self.currentPath)
        [self.lsp documentOpened:self.previewMode ? nil : [self languageServerPath:self.currentPath]];
    // The old folder open in the tree, with the file on show selected when
    // it is in there, else the old folder's row.
    // Only when it is inside the new one (a temporary workspace kept
    // elsewhere is a move, not a widening: +Scratch).
    NSString *within = [_root.path hasSuffix:@"/"] ? _root.path : [_root.path stringByAppendingString:@"/"];
    if (!was.length || ![was hasPrefix:within]) return;
    FileItem *old = [self treeOpenFoldersTo:was widen:NO];
    if (!old.isDir || ![old.path isEqualToString:was]) return;
    [self.outline expandItem:old];
    NSString *shown = self.currentPath;
    if ([shown hasPrefix:[was stringByAppendingString:@"/"]])
        [self revealPath:shown open:NO from:EditorTabs::OpenFrom::Other widen:NO];
    else
        [self revealPath:was open:NO from:EditorTabs::OpenFrom::Other widen:NO];
}

// ---------------------------------------------------- the title's path menu

// The path's folders as Finder's title shows them, nearest first: the file
// on show and its folders inside the window's (shown in the tree), the
// window's own folder (checked, nothing to do), and each folder above it
// (Open Parent Folder). nil when there is nothing above to offer.
- (NSMenu *)titlePathMenu {
    if (![self canOpenParentFolder]) return nil;
    NSMenu *m = [[NSMenu alloc] initWithTitle:@"Path"];
    [self fillTitlePathMenu:m];
    return m;
}

- (void)fillTitlePathMenu:(NSMenu *)m {
    [m removeAllItems];
    NSString *shown = self.currentPath && !_activeTab.untitled ? self.currentPath : @"";
    for (const ParentFolder::Entry &e : ParentFolder::pathMenu(Utf8String(_root.path), Utf8String(shown))) {
        NSString *path = @(e.path.c_str());
        // Finder's names: each folder's own, the disk's for /.
        NSString *title = [path isEqualToString:@"/"]
                              ? ([[NSFileManager defaultManager] displayNameAtPath:@"/"] ?: @"/")
                              : path.lastPathComponent;
        NSMenuItem *it = [[NSMenuItem alloc] initWithTitle:title.length ? title : path action:nil
                                             keyEquivalent:@""];
        it.representedObject = path;
        NSImage *icon = [[NSWorkspace sharedWorkspace] iconForFile:path];
        icon.size = NSMakeSize(16, 16);
        it.image = icon;
        switch (e.kind) {
        case ParentFolder::Entry::Kind::Inside:
            it.action = @selector(revealTitlePathItem:);
            it.target = self;
            break;
        case ParentFolder::Entry::Kind::Window:
            it.state = NSControlStateValueOn;   // where the window is
            break;
        case ParentFolder::Entry::Kind::Above:
            it.action = @selector(openParentFolder:);
            it.target = self;
            it.toolTip = [NSString stringWithFormat:@"Open %@ in a new window or widen this window to it",
                                                    MCParentLabel(path)];
            break;
        }
        [m addItem:it];
    }
}

- (void)revealTitlePathItem:(NSMenuItem *)sender {
    NSString *path = sender.representedObject;
    if ([path isKindOfClass:NSString.class])
        [self revealPath:path open:NO from:EditorTabs::OpenFrom::Other widen:YES];
}

// A Command-click on the title while a file is on show (the window's
// representedURL): the same folders in AppKit's own path menu.
- (BOOL)parentFolderShouldPopUpDocumentPathMenu:(NSMenu *)menu {
    if (![self canOpenParentFolder]) return YES;   // AppKit's menu, as before
    [self fillTitlePathMenu:menu];
    return YES;
}

// A right click (or Control-click) on the title bar, over the traffic
// lights' right: the path menu, then with a title bar mutible draws the
// Adjust Settings item its own right click had.
- (NSMenu *)titleBarMenuForEvent:(NSEvent *)event {
    NSView *content = self.window.contentView;
    if (!content) return nil;
    const NSPoint p = [content convertPoint:event.locationInWindow fromView:nil];
    // The title's own strip: not the native tabs' bar under it, which
    // titlebarHeight counts in and which keeps its own right click.
    NSWindow *w = self.window;
    const CGFloat plain = NSHeight(w.frame) -
        NSHeight([NSWindow contentRectForFrameRect:w.frame
                                         styleMask:w.styleMask & ~NSWindowStyleMaskFullSizeContentView]);
    const CGFloat titleH = MIN([self titlebarHeight], plain);
    if (titleH <= 0 || p.y < NSHeight(content.bounds) - titleH || p.x < 80) return nil;
    NSMenu *m = [self titlePathMenu];
    if (!m) return nil;
    if (!self.titlebarView.hidden) {
        [m addItem:[NSMenuItem separatorItem]];
        MCAddAdjustSettingsItem(m, @"titlebar", self.titlebarView);
    }
    return m;
}

// Once, when the window is made.
- (void)installTitlePathMenu {
    MCKeyboardWindow *w = [self.window isKindOfClass:MCKeyboardWindow.class] ? (MCKeyboardWindow *)self.window : nil;
    __weak EditorController *weakSelf = self;
    w.titleMenuForEvent = ^NSMenu *(NSEvent *event) { return [weakSelf titleBarMenuForEvent:event]; };
}

@end
