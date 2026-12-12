// EditorController+EmptyWindowIvars.h — the instance variables only
// EditorController+EmptyWindow.mm uses, which imports it, as does
// EditorController.mm, which lays them out (and sets the flag at init,
// before the tree's details note the folder as a recent one). See the rule
// above the shared block in EditorController+Private.h.
#pragma once
#import "EditorController+Private.h"

@interface EditorController () {
    // No folder chosen yet (New Window, a launch with nothing to bring
    // back): the window stands on the home folder for what needs one (a
    // terminal's start, Open Folder's picker), but its tree lists nothing
    // and it keeps no session or window record. Open Folder clears it.
    BOOL _noFolder;
}
@end
