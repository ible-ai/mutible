// EditorController+MultiSelectIvars.h — the instance variables only
// EditorController+MultiSelect.mm uses, which imports it, as does
// EditorController.mm, which lays them out. See the rule above the shared
// block in EditorController+Private.h.
#pragma once
#import "EditorController+Private.h"

@interface EditorController () {
    // The tabs selected by Command-click, in the order picked: the tab on
    // show when the first Command-click came, then each one clicked.
    // Either group's; closed tabs are passed over when read. Empty until a
    // Command-click, emptied by a plain click on a tab.
    NSMutableArray<MCTab *> *_selectedTabs;
}
@end
