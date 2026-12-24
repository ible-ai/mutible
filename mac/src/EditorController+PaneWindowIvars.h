// EditorController+PaneWindowIvars.h — the instance variables only
// EditorController+PaneWindow.mm uses, which imports it, as does
// EditorController.mm, which lays them out (and sets the kind at init,
// before anything notes the window's folder). See the rule above the
// shared block in EditorController+Private.h.
#pragma once
#import "EditorController+Private.h"

@interface EditorController () {
    // The one pane this window shows (a terminal, the file explorer, the
    // agents dashboard), opened from the Dock icon's menu; None for an
    // ordinary window.
    MCPaneWindowKind _paneWindow;
}
@end
