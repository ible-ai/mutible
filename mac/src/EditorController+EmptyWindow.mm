// EditorController+EmptyWindow.mm — a window with no folder, as VS Code's
// New Window opens one (round 13: Shift+Cmd+N opened a second window on the
// front window's folder, its tabs and all, where the walker wanted an empty
// one to open the next worktree in).
//
// The window stands on the home folder for whatever needs a folder (a new
// terminal starts there, Open Folder's picker starts there, a language
// server for an untitled file has somewhere to run), but it shows none:
// the tree lists nothing, the editor's slot says how to open a folder, the
// title is "mutible", and nothing of it is kept (no folder session over
// the home folder's, no window record for the next launch, no recent
// folder, no Claude Code IDE link folder). Open Folder, Open Recent and
// `mutible -r` move it to a folder (switchToFolder:), after which it is an
// ordinary window. AppDelegate never takes it for a window on the home
// folder (controllerRootedAt:, controllerContaining:).
#import "EditorController+Private.h"
#import "EditorController+EmptyWindowIvars.h"
#import "Keymap.h"

@implementation EditorController (EmptyWindow)

- (BOOL)hasNoFolder { return _noFolder; }

// The editor slot's line with no tab open.
- (NSString *)emptyEditorText {
    if (!_noFolder)
        return self.isScratchWorkspace ? [self scratchEmptyEditorText] : @"No file open. Choose one in the file tree.";
    NSString *open = MCKeymapGlyphs(@"workbench.action.files.openFolder");
    NSString *recent = MCKeymapGlyphs(@"workbench.action.openRecent");
    if (!open.length) return @"No folder open. Open one with File > Open Folder….";
    if (!recent.length)
        return [NSString stringWithFormat:@"No folder open. Press %@ to open one.", open];
    return [NSString stringWithFormat:@"No folder open. Press %@ to open one, or %@ for a recent one.",
                                      open, recent];
}

// Open Folder chose one (changeRootTo:, before the window moves to it).
- (void)emptyWindowTakesFolder {
    if (!_noFolder) return;
    _noFolder = NO;
    self.emptyLabel.stringValue = [self emptyEditorText];
}

@end
