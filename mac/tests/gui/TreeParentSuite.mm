// TreeParentSuite.mm — `make guitest SUITES=tree_parent`: Open Parent
// Folder… (EditorController+ParentFolder.mm). A window on pf/inner offers
// the folders above it, nearest first, in the palette, the File menu, the
// tree's right click on empty space and the title's path menu. Choosing
// one asks, with Open in New Window the default: that opens a window on
// the folder and leaves this one alone; asked again with that window open,
// it comes forward and nothing is asked. Widen This Window moves this
// window to the folder through Open Folder's own path, keeping its tabs
// (an unsaved one stays unsaved, its backup now names the new folder) and
// its terminal where it was, while the tree, the language servers' root,
// the Git and Agents panels, the folder's session and the title follow.
// Cancel changes nothing.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "AgentWindow.h"
#import "BackupStore.h"
#import "ControlServer.h"
#import "GitPanel.h"
#import "PalettePanel.h"
#import "Terminal.h"
#import "TerminalPanel.h"
#include "Backups.h"

@interface EditorController (TreeParentSuite)
- (NSMenu *)titleBarMenuForEvent:(NSEvent *)event;
@end

namespace {
NSEvent *RightClickAt(EditorController *c, NSPoint inContent) {
    NSPoint p = [c.window.contentView convertPoint:inContent toView:nil];
    return [NSEvent mouseEventWithType:NSEventTypeRightMouseDown location:p modifierFlags:0
                             timestamp:0 windowNumber:c.window.windowNumber context:nil
                           eventNumber:0 clickCount:1 pressure:1];
}
NSString *Base() { return [MCGuiScratch() stringByAppendingPathComponent:@"pf"]; }
NSString *Inner() { return [Base() stringByAppendingPathComponent:@"inner"]; }
NSString *Real(NSString *p) { return p.stringByResolvingSymlinksInPath; }
NSTextView *Text(EditorController *c) { return [c valueForKey:@"textView"]; }
NSView *Palette(EditorController *c) { return MCCommandPaletteIn(c.window); }
NSTextView *PaletteEditor(EditorController *c) {
    return (NSTextView *)MCCommandPaletteField(Palette(c)).currentEditor;
}
EditorController *RootedAt(NSString *folder) {
    EditorController *found = nil;
    for (EditorController *x in MCGuiControllers())
        if (!x.hasNoFolder && [Real(x.rootPath) isEqualToString:Real(folder)]) found = x;
    return found;
}
NSArray<NSString *> *TreeNames(EditorController *c) {
    NSMutableArray *out = [NSMutableArray array];
    for (NSInteger r = 0; r < c.outline.numberOfRows; r++)
        [out addObject:((FileItem *)[c.outline itemAtRow:r]).name ?: @""];
    return out;
}
NSMenuItem *ParentItemIn(NSMenu *m) {
    for (NSMenuItem *it in m.itemArray)
        if (it.action == @selector(openParentFolder:)) return it;
    return nil;
}
}  // namespace

MC_GUI_SUITE(tree_parent) {
    __block EditorController *c = nil, *pf = nil;
    __block NSUInteger before = 0, alerts = 0;
    __block NSString *was = nil;
    MCGuiStep(@"a window on pf/inner with a.txt open", ^{
        MCGuiWriteFile([Inner() stringByAppendingPathComponent:@"a.txt"], @"alpha\n");
        MCGuiWriteFile([Base() stringByAppendingPathComponent:@"top.txt"], @"top\n");
        before = MCGuiControllers().count;
        was = MCGuiController().rootPath;
        id<MCControlAppHost> app = (id<MCControlAppHost>)NSApp.delegate;
        c = [app controlOpenWindowAtPath:Inner()];
        GCHECK(c != nil && MCGuiControllers().count == before + 1);
        MCGuiSetKeyWindow(c.window);
        GCHECK([c showFile:[Inner() stringByAppendingPathComponent:@"a.txt"]]);
    });
    MCGuiWait(@"a.txt on show", 10, ^BOOL { return [Text(c).string hasPrefix:@"alpha"]; });
    MCGuiStep(@"the folders above, nearest first, and the menu item on", ^{
        NSArray<NSString *> *above = c.parentFoldersOffered;
        MCGuiNote(@"above: %@", above);
        GCHECK(c.canOpenParentFolder);
        GCHECK(above.count >= 2);
        GCHECK_EQ_STR(above.firstObject, Base());
        GCHECK_EQ_STR(above.lastObject, @"/");
        NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:@"Open Parent Folder…"
                                                      action:@selector(openParentFolder:) keyEquivalent:@""];
        GCHECK([c validateMenuItem:item]);
        // The File menu has it, with no key.
        NSMenuItem *fileItem = nil;
        for (NSMenuItem *top in NSApp.mainMenu.itemArray)
            for (NSMenuItem *it in top.submenu.itemArray)
                if (it.action == @selector(openParentFolder:)) fileItem = it;
        GCHECK(fileItem != nil);
        GCHECK_EQ_STR(fileItem.title, @"Open Parent Folder…");
        GCHECK(fileItem.keyEquivalent.length == 0);
    });
    MCGuiStep(@"the tree's right click: on empty space, not on a row", ^{
        NSMenu *m = c.outline.menu;
        [c.outline deselectAll:nil];
        [m.delegate menuNeedsUpdate:m];
        NSMenuItem *it = ParentItemIn(m);
        GCHECK(it != nil && !it.hidden);
        GCHECK(c.outline.clickedRow < 0);
    });
    MCGuiStep(@"the title's path menu: the file, the window's folder, then above", ^{
        NSMenu *m = [c titlePathMenu];
        NSMutableArray *titles = [NSMutableArray array];
        for (NSMenuItem *it in m.itemArray) [titles addObject:it.title];
        MCGuiNote(@"path menu: %@", titles);
        GCHECK(m.itemArray.count >= 4);
        GCHECK_EQ_STR(m.itemArray[0].title, @"a.txt");
        GCHECK_EQ_STR(m.itemArray[1].title, @"inner");
        GCHECK(m.itemArray[1].state == NSControlStateValueOn && m.itemArray[1].action == nil);
        GCHECK_EQ_STR(m.itemArray[2].title, @"pf");
        GCHECK(m.itemArray[2].action == @selector(openParentFolder:));
        GCHECK_EQ_STR(m.itemArray[2].representedObject, Base());
        // AppKit's own path menu (a Command-click on the title) is the same.
        NSMenu *appKit = [[NSMenu alloc] init];
        [appKit addItemWithTitle:@"stale" action:nil keyEquivalent:@""];
        GCHECK([(id<NSWindowDelegate>)c window:c.window shouldPopUpDocumentPathMenu:appKit]);
        GCHECK(appKit.itemArray.count == m.itemArray.count);
        GCHECK_EQ_STR(appKit.itemArray[2].title, @"pf");
    });
    MCGuiStep(@"a right click on the title bar has it; one below the title, or on the traffic lights, not", ^{
        NSRect b = c.window.contentView.bounds;
        NSMenu *m = [c titleBarMenuForEvent:RightClickAt(c, NSMakePoint(NSMidX(b), NSMaxY(b) - 6))];
        GCHECK(m != nil);
        GCHECK(m.itemArray.count >= 3 && [m.itemArray[2].title isEqualToString:@"pf"]);
        GCHECK([c titleBarMenuForEvent:RightClickAt(c, NSMakePoint(NSMidX(b), NSMidY(b)))] == nil);
        GCHECK([c titleBarMenuForEvent:RightClickAt(c, NSMakePoint(20, NSMaxY(b) - 6))] == nil);
    });
    MCGuiStep(@"Open Parent Folder… in the palette lists them", ^{
        [c openParentFolder:nil];
        GCHECK(Palette(c) != nil);
        NSArray<NSString *> *labels = MCCommandPaletteLabels(Palette(c));
        MCGuiNote(@"palette: %@", labels);
        GCHECK(labels.count == c.parentFoldersOffered.count);
        GCHECK([labels.firstObject hasSuffix:@"/pf"]);
        GCHECK_EQ_STR(labels.lastObject, @"/");
        alerts = MCGuiAlertsShown().count;
        MCGuiAnswerAlerts(@[ @(NSAlertFirstButtonReturn) ]);   // Open in New Window
        [PaletteEditor(c) doCommandBySelector:@selector(insertNewline:)];
    });
    MCGuiWait(@"asked, and a window on pf opened", 10, ^BOOL { return RootedAt(Base()) != nil; });
    MCGuiStep(@"the question named the choice; this window kept its folder and tab", ^{
        GCHECK(MCGuiAlertsShown().count == alerts + 1);
        NSString *q = MCGuiAlertsShown().lastObject;
        MCGuiNote(@"asked: %@ / %@", q, MCGuiLastAlertInformative());
        GCHECK([q containsString:@"new window"] && [q containsString:@"widen"]);
        pf = RootedAt(Base());
        GCHECK(pf != c);
        GCHECK(MCGuiControllers().count == before + 2);
        GCHECK(MCGuiWindowMadeKey() == pf.window);
        GCHECK_EQ_STR(Real(c.rootPath), Real(Inner()));
        GCHECK_EQ_STR(c.currentPath.lastPathComponent, @"a.txt");
    });
    MCGuiStep(@"again with pf's window open: it comes forward, nothing asked", ^{
        MCGuiSetKeyWindow(c.window);
        alerts = MCGuiAlertsShown().count;
        [c openParentFolderAt:Base()];
        GCHECK(MCGuiAlertsShown().count == alerts);
        GCHECK(MCGuiControllers().count == before + 2);
        GCHECK(MCGuiWindowMadeKey() == pf.window);
        GCHECK_EQ_STR(Real(c.rootPath), Real(Inner()));
    });
    MCGuiStep(@"close pf's window", ^{
        [pf.window performClose:nil];
        pf = nil;
        MCGuiSetKeyWindow(c.window);
    });
    MCGuiWait(@"it is gone", 10, ^BOOL { return MCGuiControllers().count == before + 1; });
    MCGuiStep(@"Cancel changes nothing", ^{
        alerts = MCGuiAlertsShown().count;
        MCGuiAnswerAlerts(@[ @(NSAlertThirdButtonReturn) ]);
        [c openParentFolderAt:Base()];
    });
    MCGuiWait(@"asked", 10, ^BOOL { return MCGuiAlertsShown().count == alerts + 1; });
    MCGuiStep(@"still on inner, no window opened; then a terminal and an unsaved edit", ^{
        GCHECK(MCGuiControllers().count == before + 1);
        GCHECK_EQ_STR(Real(c.rootPath), Real(Inner()));
        [c showTerminalPanel];
        NSTextView *tv = Text(c);
        MCGuiUndoGroup(tv.undoManager, ^{
            tv.selectedRange = NSMakeRange(0, 0);
            [tv insertText:@"edited " replacementRange:tv.selectedRange];
        });
        GCHECK(c.dirty);
    });
    MCGuiWait(@"the terminal in inner, and a.txt's backup written", 20, ^BOOL {
        TerminalView *t = c.terminalPanel.terminals.firstObject;
        MCTab *tab = [c tabForPath:c.currentPath];
        return t.atPrompt && [Real(t.directory) isEqualToString:Real(Inner())] && tab.hasBackup &&
               tab.backupID.length;
    });
    MCGuiStep(@"Widen This Window", ^{
        alerts = MCGuiAlertsShown().count;
        MCGuiAnswerAlerts(@[ @(NSAlertSecondButtonReturn) ]);
        [c openParentFolderAt:Base()];
    });
    MCGuiWait(@"the window is on pf", 10, ^BOOL { return [Real(c.rootPath) isEqualToString:Real(Base())]; });
    MCGuiWait(@"the tree lists pf, inner open and a.txt selected", 10, ^BOOL {
        NSArray *names = TreeNames(c);
        FileItem *sel = c.outline.selectedRow >= 0 ? [c.outline itemAtRow:c.outline.selectedRow] : nil;
        return [names containsObject:@"top.txt"] && [names containsObject:@"inner"] &&
               [names containsObject:@"a.txt"] && [sel.name isEqualToString:@"a.txt"];
    });
    MCGuiStep(@"the tree's rows", ^{ MCGuiNote(@"rows: %@", TreeNames(c)); });
    MCGuiStep(@"the tab kept, unsaved; servers, Git, Agents, title and session follow", ^{
        GCHECK(MCGuiAlertsShown().count == alerts + 1);
        GCHECK(MCGuiControllers().count == before + 1);   // no window opened
        GCHECK_EQ_STR(c.currentPath.lastPathComponent, @"a.txt");
        GCHECK(c.dirty);
        GCHECK([Text(c).string hasPrefix:@"edited alpha"]);
        GCHECK_EQ_STR(Real(c.lsp.root), Real(Base()));
        if (c.gitPanel) GCHECK_EQ_STR(Real(c.gitPanel.root), Real(Base()));
        MCAgentWindow *agents = [c valueForKey:@"agents"];
        if (agents) GCHECK_EQ_STR(Real([agents valueForKey:@"root"]), Real(Base()));   // its _root
        MCGuiNote(@"title: %@", c.window.title);
        GCHECK([c.window.title containsString:@"inner/a.txt"]);
        GCHECK([c.window.title containsString:@"pf"]);
        GCHECK([[c sessionFilePaths].firstObject.lastPathComponent isEqualToString:@"a.txt"]);
        NSDictionary *s = [c storedSession];
        MCGuiNote(@"pf's session: %@", s);
        BOOL listed = NO;
        for (NSString *f in s[@"files"]) listed = listed || [f hasSuffix:@"inner/a.txt"];
        GCHECK(listed);
        // The path menu now starts from pf.
        GCHECK(![c.parentFoldersOffered containsObject:Base()]);
    });
    MCGuiWait(@"a.txt's backup names pf", 10, ^BOOL {
        [MCBackupStore.shared flush];
        MCTab *tab = [c tabForPath:c.currentPath];
        Backups::Entry e;
        NSString *text = nil;
        if (!tab.backupID || ![MCBackupStore.shared loadID:tab.backupID entry:&e text:&text]) return NO;
        return [@(e.root.c_str()) isEqualToString:Real(Base())];
    });
    MCGuiPause(0.5);   // a negative check: the terminal is not moved to pf
    MCGuiStep(@"the terminal stays in inner; a new one starts in pf", ^{
        TerminalView *t = c.terminalPanel.terminals.firstObject;
        GCHECK_EQ_STR(Real(t.directory), Real(Inner()));
        [c.terminalPanel addTab];
    });
    MCGuiWait(@"the new terminal in pf", 20, ^BOOL {
        TerminalView *t = c.terminalPanel.terminals.lastObject;
        return c.terminalPanel.terminals.count == 2 && t.atPrompt &&
               [Real(t.directory) isEqualToString:Real(Base())];
    });
    MCGuiStep(@"close the window, unasked", ^{
        NSArray<MCTab *> *tabs = [NSArray arrayWithArray:[c tabs]];
        for (MCTab *t in tabs) [c closeTab:t prompt:NO];
        [c.terminalPanel closeAll];
        [c.window performClose:nil];
        [MCBackupStore.shared flush];
        c = nil;
        MCGuiSetKeyWindow(nil);
    });
    MCGuiWait(@"it is gone", 10, ^BOOL { return MCGuiControllers().count == before; });
    MCGuiStep(@"the first window is as it was", ^{
        GCHECK_EQ_STR(MCGuiController().rootPath, was);
    });
}
