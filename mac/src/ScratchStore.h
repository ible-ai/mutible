// ScratchStore.h — the Mac's temporary workspaces on disk (the rules are
// the core's ScratchWorkspace.h): the Scratch folder, ~/Library/Application
// Support/Mutible/Scratch (NSHomeDirectory, so CFFIXED_USER_HOME moves it in
// the GUI checks), a new workspace's folder in it, and which of them a
// window holds. A window on a workspace holds a lock on a dotfile beside it
// (`.<name>.lock`, flock), which the kernel lets go when the process ends,
// so a launch never removes the empty workspace of another mutible still
// running. Nothing here is ever removed but an empty folder (rmdir, after
// Finder's .DS_Store): a workspace with anything in it stays until the user
// keeps it or deletes it.
#import <Foundation/Foundation.h>

NSString *MCScratchRoot(void);
// A new, empty temporary workspace, made now; nil when it could not be.
NSString *MCScratchMakeWorkspace(void);
// Whether `path` is a temporary workspace (a folder directly in the
// Scratch folder), however either is spelled.
BOOL MCScratchIsWorkspace(NSString *path);
// Nothing in it but .DS_Store (a missing folder is not empty: nothing to
// remove).
BOOL MCScratchFolderIsEmpty(NSString *folder);
// The workspace removed when it is empty, nobody else holds it and no
// backup was written for it (a window closing on it; `holder` is the
// closing window's own hold, let go first). YES when it went.
@class MCScratchHold;
BOOL MCScratchRemoveIfUnused(NSString *folder, MCScratchHold *holder);
// At launch, after the windows it brings back hold theirs: every empty
// workspace no window holds and no backup names (Scratch::toRemove).
void MCScratchRemoveLeftovers(void);
// The workspaces with something in them, newest first, for File > Open
// Temporary Workspace….
NSArray<NSString *> *MCScratchKeptWorkspaces(void);

// A window's hold on its workspace; let go when the window closes, moves
// to another folder, or goes.
@interface MCScratchHold : NSObject
+ (instancetype)holdFolder:(NSString *)folder;   // nil when another process holds it
@property(nonatomic, readonly, copy) NSString *folder;
- (void)letGo;   // the lock file goes too
@end
