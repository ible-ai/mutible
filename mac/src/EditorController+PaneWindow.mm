// EditorController+PaneWindow.mm — a window that shows one pane alone,
// opened from the Dock icon's menu (the owner, 2026-12-23: "when I right
// click the mutible icon from the loading dock, I should be provided options
// to launch terminal, browser, file explorer, or agent dashboard and to have
// it launch into a window that exclusively shows that pane"). The browser's
// is the browser window that already was (EditorController+Bookmarks.mm);
// the other three are these:
//
//   - Terminal: the terminal dock filling the window, its tabs and splits
//     as ever, the first shell in the home folder. Closing its last
//     terminal closes the window, as a terminal app's does.
//   - File Explorer: the file tree alone, on the home folder, with all of
//     its right click menu. A file opened from it never opens in it: it
//     goes to the window whose folder holds it, else to a window of its own
//     on the file's folder with the file in a tab, as the tree's Open in New
//     Window opens one (AppDelegate's paneWindowOpensFile:line:). A single
//     click selects; a double-click or Return opens.
//   - Agents: the Agents panel alone, listing every Claude Code and
//     Antigravity session on the Mac by folder, and the agents running in
//     every window's terminals (MCAgentModel initEveryFolder). A session's
//     Evidence, or what it changed in a file, opens beside the panel, as in
//     any window; Show Terminal brings that terminal's window to the front.
//
// Each stands on the home folder with no folder of its own, as New Window's
// does (hasNoFolder: no folder session, no recent folder, no IDE link
// folder, never the window a file or folder goes to by its folder), and
// opens files, folders and web pages elsewhere. Each comes back after a
// quit as what it was (TabSessions::Window::pane): the terminal window with
// fresh shells in its terminals' folders, the explorer with its open
// folders and selected row, the dashboard as a dashboard.
#import "EditorController+Private.h"
#import "EditorController+PaneWindowIvars.h"
#import "AgentWindow.h"
#import "AgentsPanel.h"

NSString *MCPaneWindowKindName(MCPaneWindowKind kind) {
    switch (kind) {
    case MCPaneWindowTerminal: return @"terminal";
    case MCPaneWindowExplorer: return @"explorer";
    case MCPaneWindowAgents: return @"agents";
    case MCPaneWindowNone: break;
    }
    return @"";
}

MCPaneWindowKind MCPaneWindowKindNamed(NSString *name) {
    if ([name isEqualToString:@"terminal"]) return MCPaneWindowTerminal;
    if ([name isEqualToString:@"explorer"]) return MCPaneWindowExplorer;
    if ([name isEqualToString:@"agents"]) return MCPaneWindowAgents;
    return MCPaneWindowNone;
}

static id<MCPaneWindowAppHost> PaneAppHost(void) {
    id app = NSApp.delegate;
    return [app conformsToProtocol:@protocol(MCPaneWindowAppHost)] ? app : nil;
}

@implementation EditorController (PaneWindow)

- (MCPaneWindowKind)paneWindowKind { return _paneWindow; }
- (BOOL)isPaneWindow { return _paneWindow != MCPaneWindowNone; }

// The end of showWindow, once a window brought back has its layout: the
// pane made and shown, the rest hidden, the keyboard in the pane.
- (void)paneWindowSetUp {
    switch (_paneWindow) {
    case MCPaneWindowNone:
        return;
    case MCPaneWindowTerminal:
        if (!self.terminalPanel) [self makeTerminalPanelFirstIn:NSHomeDirectory()];
        self.editorHidden = YES;
        self.terminalVisible = YES;
        [self setSidebarWidth:0 hidden:YES];
        [self showRightArea];
        [self relayoutRightArea];
        [self.terminalPanel focusActive];
        break;
    case MCPaneWindowExplorer:
        if (self.gitPanelVisible) [self toggleSourceControl:nil];
        if (self.agentsVisible) [self toggleAgents:nil];
        [self paneWindowFillWithSidebar];
        [self focusTree:nil];
        break;
    case MCPaneWindowAgents:
        if (!self.agentsVisible) [self toggleAgents:nil];
        [self paneWindowFillWithSidebar];
        [_agents.panel focusList];
        break;
    }
    [self refreshWindowTitle];
}

// The explorer's and the dashboard's: the sidebar shown, the right side
// (editor, terminal, browser) collapsed, so the sidebar's panel fills the
// window until a page is opened beside it.
- (void)paneWindowFillWithSidebar {
    self.editorHidden = YES;
    if (self.terminalVisible) self.terminalVisible = NO;
    if (self.browserVisible) self.browserVisible = NO;
    if (self.sidebarCollapsed) [self setSidebarWidth:260 hidden:NO];
    [self relayoutRightArea];
    [self collapseRightAreaIfEmpty];
}

// ---------------------------------------------------------- the one pane
// Toggle Terminal in the terminal window, Toggle Agents in the dashboard,
// and Cmd+B where the sidebar is all there is would leave the window empty:
// the pane keeps the keyboard instead. YES when the toggle is taken here.
- (BOOL)paneWindowKeepsTerminal {
    if (_paneWindow != MCPaneWindowTerminal || !(self.terminalVisible && self.terminalPanel)) return NO;
    [self.terminalPanel focusActive];
    return YES;
}

- (BOOL)paneWindowKeepsAgents {
    if (_paneWindow != MCPaneWindowAgents || !self.agentsVisible) return NO;
    [_agents.panel focusList];
    return YES;
}

- (BOOL)paneWindowKeepsSidebar {
    if (_paneWindow != MCPaneWindowExplorer && _paneWindow != MCPaneWindowAgents) return NO;
    if (!self.rightAreaCollapsed) return NO;   // a page beside it: Cmd+B as ever
    [self focusTree:nil];
    return YES;
}

// The terminal window's last terminal closed: the window goes with it.
- (BOOL)paneWindowClosesWithTerminals {
    if (_paneWindow != MCPaneWindowTerminal) return NO;
    NSWindow *w = self.window;
    dispatch_async(dispatch_get_main_queue(), ^{ [w performClose:nil]; });
    return YES;
}

// -------------------------------------------------------- opening elsewhere
// A file this window would open (the explorer's double-click or Return, a
// terminal's link, an agent's page's link): another window's, never this
// one's. YES when it was handed on.
- (BOOL)paneWindowRoutesFile:(NSString *)path line:(NSInteger)line {
    if (!self.isPaneWindow || !path.length) return NO;
    id<MCPaneWindowAppHost> app = PaneAppHost();
    if (!app) return NO;
    [app paneWindowOpensFile:path line:line];
    return YES;
}

- (BOOL)paneWindowRoutesFolder:(NSString *)path {
    if (!self.isPaneWindow || !path.length) return NO;
    id<MCPaneWindowAppHost> app = PaneAppHost();
    if (!app) return NO;
    [app paneWindowOpensFolder:path];
    return YES;
}

- (BOOL)paneWindowRoutesWebAddress:(NSString *)url {
    if (!self.isPaneWindow || !url.length) return NO;
    id<MCPaneWindowAppHost> app = PaneAppHost();
    if (!app) return NO;
    [app paneWindowOpensWebAddress:url];
    return YES;
}

// What the title says when nothing in the window names itself.
- (NSString *)paneWindowTitleName {
    switch (_paneWindow) {
    case MCPaneWindowTerminal: return @"Terminal";
    case MCPaneWindowExplorer: return @"File Explorer";
    case MCPaneWindowAgents: return @"Agents";
    case MCPaneWindowNone: break;
    }
    return nil;
}

@end
