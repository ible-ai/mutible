// EditorController+ScratchIvars.h — the instance variables only
// EditorController+Scratch.mm uses, which imports it, as does
// EditorController.mm, which lays them out. See the rule above the shared
// block in EditorController+Private.h.
#pragma once
#import "EditorController+Private.h"

@class MCScratchHold;

@interface EditorController () {
    // The window is on a temporary workspace (ScratchWorkspace.h), worked
    // out as its folder changes (scratchRootChanged), and its hold on it,
    // so no launch of another mutible removes it while it is empty.
    BOOL _scratchWindow;
    MCScratchHold *_scratchHold;
    // The status bar has said once that auto-save waits here.
    BOOL _scratchAutoSaveNoted;
}
@end
