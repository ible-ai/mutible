// NewWindowSuite.mm — `make guitest SUITES=new_window`: New Window
// (Shift+Cmd+N) opens an empty window, as VS Code's does, not a second
// window on the front window's folder (round 13: the walker opening a
// window per worktree got a copy of the first each time, its tabs and
// all). The empty window lists nothing, has no tabs, says how to open a
// folder, is titled "mutible", and keeps nothing of the home folder it
// stands on: no window record, no recent folder, no IDE link folder, and
// no window lookup takes it for a window on home. Its terminal starts in
// the home folder. Open Folder (switchToFolder:) makes it an ordinary
// window on the folder chosen.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "ControlServer.h"
#import "Keymap.h"
#import "RecentFolders.h"
#import "Terminal.h"
#import "TerminalPanel.h"

namespace {
NSString *Other() { return [MCGuiScratch() stringByAppendingPathComponent:@"new-window-other"]; }
NSString *Real(NSString *p) { return p.stringByResolvingSymlinksInPath; }
NSOutlineView *Tree(EditorController *c) { return [c valueForKey:@"outline"]; }
NSTextField *EmptyLabel(EditorController *c) { return [c valueForKey:@"emptyLabel"]; }
BOOL InRecents(NSString *dir) {
    for (NSString *p in MCRecentFolders())
        if ([Real(p) isEqualToString:Real(dir)]) return YES;
    return NO;
}
}  // namespace

MC_GUI_SUITE(new_window) {
    __block EditorController *c = nil, *e = nil, *e2 = nil;
    __block NSUInteger before = 0;
    MCGuiStep(@"the front window on the project, with a file open", ^{
        MCGuiWriteFile([Other() stringByAppendingPathComponent:@"notes.txt"], @"other\n");
        c = MCGuiController();
        MCGuiWriteFile(MCGuiProjectFile(@"newwin.txt"), @"hello\n");
        GCHECK([c showFile:MCGuiProjectFile(@"newwin.txt")]);
        GCHECK([c tabs].count >= 1);
        [c.window makeFirstResponder:[c valueForKey:@"textView"]];
        before = MCGuiControllers().count;
    });
    MCGuiStep(@"Shift+Cmd+N opens a new window with no folder", ^{
        GCHECK(MCGuiPerformMenuKey(c.window, 45 /* N */,
                                   NSEventModifierFlagShift | NSEventModifierFlagCommand, nil, nil));
        GCHECK(MCGuiControllers().count == before + 1);
        e = MCGuiController();
        GCHECK(e != c);
        GCHECK(e.hasNoFolder);
        GCHECK(!c.hasNoFolder);
        // It stands on home, for a terminal's start and Open Folder's picker.
        GCHECK_EQ_STR(e.rootPath, NSHomeDirectory());
    });
    MCGuiStep(@"it shows nothing of a folder: no rows, no tabs, the title, how to open one", ^{
        GCHECK(Tree(e).numberOfRows == 0);
        GCHECK([e tabs].count == 0);
        GCHECK_EQ_STR(e.window.title, @"mutible");
        NSTextField *label = EmptyLabel(e);
        GCHECK(!label.hidden);
        NSString *open = MCKeymapGlyphs(@"workbench.action.files.openFolder");
        MCGuiNote(@"empty label: %@", label.stringValue);
        GCHECK([label.stringValue hasPrefix:@"No folder open."]);
        GCHECK(open.length && [label.stringValue containsString:open]);
        // The project's window keeps its tab and its folder.
        GCHECK([c tabs].count >= 1);
        GCHECK_EQ_STR(Real(c.rootPath), Real(MCGuiProject()));
    });
    MCGuiStep(@"it keeps nothing of home: no record, no recent folder, no lookup by home", ^{
        GCHECK(![[EditorController openWindowsFrontFirst] containsObject:e]);
        GCHECK([[EditorController openWindowsFrontFirst] containsObject:c]);
        GCHECK(!InRecents(NSHomeDirectory()));
        id<MCControlAppHost> app = (id<MCControlAppHost>)NSApp.delegate;
        GCHECK([app controlControllerRootedAt:NSHomeDirectory()] != e);
        NSString *spelled = nil;
        GCHECK([app controlControllerContaining:[NSHomeDirectory() stringByAppendingPathComponent:@"x.txt"]
                                        spelled:&spelled] != e);
    });
    MCGuiStep(@"New Window from the empty window opens another empty one", ^{
        MCGuiSetKeyWindow(e.window);
        GCHECK(MCGuiPerformMenuKey(e.window, 45 /* N */,
                                   NSEventModifierFlagShift | NSEventModifierFlagCommand, nil, nil));
        e2 = MCGuiController();
        GCHECK(e2 != e && e2 != c);
        GCHECK(e2.hasNoFolder);
        GCHECK(Tree(e2).numberOfRows == 0);
    });
    MCGuiStep(@"a terminal in the empty window starts in the home folder", ^{
        MCGuiSetKeyWindow(e.window);
        [e makeTerminalPanel];
        MCTerminalPanel *panel = [e valueForKey:@"terminalPanel"];
        GCHECK(panel.terminals.count >= 1);
        GCHECK_EQ_STR(Real(panel.terminals.firstObject.directory), Real(NSHomeDirectory()));
    });
    MCGuiStep(@"Open Folder gives it a folder: its rows, its title, a recent folder", ^{
        GCHECK([e switchToFolder:Other()]);
        GCHECK(!e.hasNoFolder);
        GCHECK_EQ_STR(e.rootPath, Other());
        GCHECK([e tabs].count == 0);
        GCHECK_EQ_STR(EmptyLabel(e).stringValue, @"No file open. Choose one in the file tree.");
        GCHECK(InRecents(Other()));
        GCHECK([[EditorController openWindowsFrontFirst] containsObject:e]);
        id<MCControlAppHost> app = (id<MCControlAppHost>)NSApp.delegate;
        GCHECK([app controlControllerRootedAt:Real(Other())] == e);
    });
    MCGuiWait(@"the tree lists the folder chosen", 5, ^BOOL {
        return Tree(e).numberOfRows >= 1;
    });
    MCGuiStep(@"the title names its folder", ^{
        MCGuiNote(@"title: %@", e.window.title);
        GCHECK(![e.window.title isEqualToString:@"mutible"]);
        GCHECK([e.window.title containsString:Other().lastPathComponent]);
    });
    MCGuiStep(@"close the new windows", ^{
        [e2.window close];
        [e.window close];
        e = e2 = nil;
        MCGuiSetKeyWindow(nil);   // the newest window again, as the harness had it
        GCHECK(MCGuiControllers().count == before);
    });
}
