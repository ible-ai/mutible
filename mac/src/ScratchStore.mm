// ScratchStore.mm — temporary workspaces on disk (see ScratchStore.h).
#import "ScratchStore.h"
#import "BackupStore.h"

#include "ScratchWorkspace.h"

#include <fcntl.h>
#include <sys/file.h>
#include <sys/stat.h>
#include <unistd.h>
#include <limits.h>
#include <stdlib.h>

static std::string U8(NSString *s) { return s.UTF8String ?: ""; }

NSString *MCScratchRoot(void) {
    return [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/Mutible/Scratch"];
}

// A path with its folder's links resolved, the path itself perhaps gone
// (a workspace just moved away still reads as one).
static NSString *Resolved(NSString *path) {
    if (!path.length) return path;
    char real[PATH_MAX];
    if (realpath(path.fileSystemRepresentation, real)) return @(real);
    NSString *parent = path.stringByDeletingLastPathComponent;
    if (parent.length && ![parent isEqualToString:path] && realpath(parent.fileSystemRepresentation, real))
        return [@(real) stringByAppendingPathComponent:path.lastPathComponent];
    return path;
}

static NSString *LockPath(NSString *folder) {
    return [folder.stringByDeletingLastPathComponent
        stringByAppendingPathComponent:[NSString stringWithFormat:@".%@.lock", folder.lastPathComponent]];
}

NSString *MCScratchMakeWorkspace(void) {
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *root = MCScratchRoot();
    if (![fm createDirectoryAtPath:root withIntermediateDirectories:YES attributes:nil error:nil]) return nil;
    const time_t now = time(nullptr);
    std::tm local{};
    localtime_r(&now, &local);
    const std::string name = Scratch::newFolderName(local, [&](const std::string &n) {
        return (bool)[fm fileExistsAtPath:[root stringByAppendingPathComponent:@(n.c_str())]];
    });
    NSString *path = [root stringByAppendingPathComponent:@(name.c_str())];
    // Not withIntermediateDirectories: a folder made by someone else in the
    // same second is not taken for ours.
    if (mkdir(path.fileSystemRepresentation, 0755) != 0) return nil;
    return path;
}

BOOL MCScratchIsWorkspace(NSString *path) {
    if (!path.length) return NO;
    NSString *root = MCScratchRoot();
    if (Scratch::isWorkspace(U8(path), U8(root))) return YES;
    return Scratch::isWorkspace(U8(Resolved(path)), U8(Resolved(root)));
}

static NSArray<NSString *> *Listing(NSString *folder) {
    return [[NSFileManager defaultManager] contentsOfDirectoryAtPath:folder error:nil];
}

BOOL MCScratchFolderIsEmpty(NSString *folder) {
    NSArray<NSString *> *names = Listing(folder);
    if (!names) return NO;
    std::vector<std::string> list;
    for (NSString *n in names) list.push_back(U8(n));
    return Scratch::emptyListing(list);
}

// Whether a process holds the workspace's lock now. With `keep`, the lock
// taken to find out is handed back (its fd) for the caller to let go once
// the folder is gone, so no window takes it meanwhile.
static BOOL Held(NSString *folder, int *keep) {
    if (keep) *keep = -1;
    const int fd = open(LockPath(folder).fileSystemRepresentation, O_RDWR | O_CLOEXEC);
    if (fd < 0) return NO;   // never held, or let go and removed
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        close(fd);
        return YES;
    }
    if (keep) *keep = fd;
    else close(fd);
    return NO;
}

static BOOL HasBackups(NSString *folder) {
    MCBackupStore *store = [MCBackupStore shared];
    if (!store) return NO;
    [store flush];   // a removal queued as the window closed counts as done
    return [store hasBackupsInFolder:folder] || [store hasBackupsInFolder:Resolved(folder)];
}

// rmdir, after Finder's file: a folder with anything else in it stays.
static BOOL RemoveEmpty(NSString *folder) {
    unlink([folder stringByAppendingPathComponent:@".DS_Store"].fileSystemRepresentation);
    if (rmdir(folder.fileSystemRepresentation) != 0) return NO;
    unlink(LockPath(folder).fileSystemRepresentation);
    return YES;
}

BOOL MCScratchRemoveIfUnused(NSString *folder, MCScratchHold *holder) {
    if (!MCScratchIsWorkspace(folder)) return NO;
    [holder letGo];
    if (!MCScratchFolderIsEmpty(folder) || HasBackups(folder)) return NO;
    int fd = -1;
    if (Held(folder, &fd)) return NO;   // another window, perhaps another mutible's
    const BOOL gone = RemoveEmpty(folder);
    if (fd >= 0) close(fd);
    return gone;
}

void MCScratchRemoveLeftovers(void) {
    NSString *root = MCScratchRoot();
    std::vector<Scratch::Leftover> found;
    for (NSString *name in Listing(root)) {
        if (!Scratch::isWorkspaceName(U8(name))) continue;
        NSString *folder = [root stringByAppendingPathComponent:name];
        BOOL dir = NO;
        if (![[NSFileManager defaultManager] fileExistsAtPath:folder isDirectory:&dir] || !dir) continue;
        Scratch::Leftover l;
        l.name = U8(name);
        l.empty = MCScratchFolderIsEmpty(folder);
        // Only an empty one needs the slower questions.
        l.held = l.empty && Held(folder, nullptr);
        l.backups = l.empty && !l.held && HasBackups(folder);
        found.push_back(l);
    }
    for (const std::string &name : Scratch::toRemove(found)) {
        NSString *folder = [root stringByAppendingPathComponent:@(name.c_str())];
        int fd = -1;
        if (Held(folder, &fd)) continue;   // taken since
        RemoveEmpty(folder);
        if (fd >= 0) close(fd);
    }
}

NSArray<NSString *> *MCScratchKeptWorkspaces(void) {
    NSString *root = MCScratchRoot();
    std::vector<std::string> names;
    for (NSString *n in Listing(root)) names.push_back(U8(n));
    NSMutableArray<NSString *> *out = [NSMutableArray array];
    for (const std::string &n : Scratch::listOrder(names)) {
        NSString *folder = [root stringByAppendingPathComponent:@(n.c_str())];
        BOOL dir = NO;
        if (![[NSFileManager defaultManager] fileExistsAtPath:folder isDirectory:&dir] || !dir) continue;
        if (MCScratchFolderIsEmpty(folder)) continue;
        [out addObject:folder];
    }
    return out;
}

@implementation MCScratchHold {
    int _fd;
}

+ (instancetype)holdFolder:(NSString *)folder {
    if (!folder.length) return nil;
    const int fd = open(LockPath(folder).fileSystemRepresentation, O_RDWR | O_CREAT | O_CLOEXEC, 0600);
    if (fd < 0) return nil;
    if (flock(fd, LOCK_EX | LOCK_NB) != 0) {
        close(fd);
        return nil;
    }
    MCScratchHold *h = [MCScratchHold new];
    h->_fd = fd;
    h->_folder = [folder copy];
    return h;
}

- (instancetype)init {
    if ((self = [super init])) _fd = -1;
    return self;
}

- (void)letGo {
    if (_fd < 0) return;
    // The lock file goes first, while still held, so no lock file is left
    // beside a kept folder or a moved one (a launch finding none takes the
    // workspace for nobody's, which it is once this is let go).
    if (_folder) unlink(LockPath(_folder).fileSystemRepresentation);
    close(_fd);
    _fd = -1;
}

- (void)dealloc {
    [self letGo];
}

@end
