// AntigravitySettingsWatch.mm — see AntigravitySettingsWatch.h.
#import "AntigravitySettingsWatch.h"
#import "AgentModel.h"
#import "AppSettings.h"

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>

NSNotificationName const MCAntigravitySettingsDidChangeNotification =
    @"MCAntigravitySettingsDidChangeNotification";

namespace {
const unsigned long long kMostRead = 4ull << 20;
}

@implementation MCAntigravitySettingsWatch {
    NSString *_folder, *_path;
    AntigravityGrants::Rules _rules;
    dispatch_source_t _fileSource, _folderSource;
    NSString *_watchedFolder;
    BOOL _rereadQueued;
    // The file as last read: its inode, size and time, so the events of a
    // busy folder (agy's own files beside it) read it only when it changed.
    struct stat _seen;
    BOOL _seenFile;
}

+ (instancetype)shared {
    static MCAntigravitySettingsWatch *shared;
    if (!shared) shared = [[self alloc] initShared];
    return shared;
}

- (instancetype)initShared {
    if ((self = [super init])) {
        [self point];
        _rules = [self readRules];
        [self arm];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(settingsChanged:)
                                                   name:MCSettingsDidChangeNotification object:nil];
    }
    return self;
}

- (NSString *)folder { return _folder; }
- (NSString *)path { return _path; }
- (const AntigravityGrants::Rules &)rules { return _rules; }

- (void)point {
    _folder = [[MCAgentModel defaultAntigravityDir] copy] ?: @"";
    _path = [_folder stringByAppendingPathComponent:@"settings.json"];
}

- (AntigravityGrants::Rules)readRules {
    struct stat st;
    _seenFile = stat(_path.fileSystemRepresentation, &st) == 0;
    _seen = _seenFile ? st : (struct stat){};
    if (!_seenFile || !S_ISREG(st.st_mode) || (unsigned long long)st.st_size > kMostRead) return {};
    NSData *d = [NSData dataWithContentsOfFile:_path];
    if (!d) return {};
    return AntigravityGrants::parseSettings(
        std::string((const char *)d.bytes, (size_t)d.length));
}

// Whether the file is not as it was when last read.
- (BOOL)fileMoved {
    struct stat st;
    const BOOL there = stat(_path.fileSystemRepresentation, &st) == 0;
    if (there != _seenFile) return YES;
    if (!there) return NO;
    return st.st_ino != _seen.st_ino || st.st_dev != _seen.st_dev || st.st_size != _seen.st_size ||
           st.st_mtimespec.tv_sec != _seen.st_mtimespec.tv_sec ||
           st.st_mtimespec.tv_nsec != _seen.st_mtimespec.tv_nsec;
}

// agent.antigravity-home may have changed: the file is another.
- (void)settingsChanged:(NSNotification *)n {
    (void)n;
    if ([[MCAgentModel defaultAntigravityDir] isEqualToString:_folder]) return;
    [self point];
    _rules = [self readRules];
    [self arm];
    [NSNotificationCenter.defaultCenter postNotificationName:MCAntigravitySettingsDidChangeNotification
                                                      object:self];
}

- (void)reread {
    if (![self fileMoved]) {
        if (![[self nearestFolder] isEqualToString:_watchedFolder ?: @""]) [self arm];
        return;
    }
    AntigravityGrants::Rules now = [self readRules];
    [self arm];
    if (now == _rules) return;
    _rules = std::move(now);
    [NSNotificationCenter.defaultCenter postNotificationName:MCAntigravitySettingsDidChangeNotification
                                                      object:self];
}

// ---- the watch

- (void)disarm {
    if (_fileSource) dispatch_source_cancel(_fileSource);
    if (_folderSource) dispatch_source_cancel(_folderSource);
    _fileSource = _folderSource = nil;
}

- (dispatch_source_t)watch:(NSString *)path flags:(unsigned long)flags {
    const int fd = open(path.fileSystemRepresentation, O_EVTONLY | O_CLOEXEC);
    if (fd < 0) return nil;
    dispatch_source_t s =
        dispatch_source_create(DISPATCH_SOURCE_TYPE_VNODE, (uintptr_t)fd, flags, dispatch_get_main_queue());
    if (!s) {
        close(fd);
        return nil;
    }
    __weak MCAntigravitySettingsWatch *weakSelf = self;
    dispatch_source_set_event_handler(s, ^{ [weakSelf somethingMoved]; });
    dispatch_source_set_cancel_handler(s, ^{ close(fd); });
    dispatch_resume(s);
    return s;
}

- (NSString *)nearestFolder {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *dir = _path.stringByDeletingLastPathComponent;
    BOOL isDir = NO;
    while (dir.length > 1 && !([fm fileExistsAtPath:dir isDirectory:&isDir] && isDir))
        dir = dir.stringByDeletingLastPathComponent;
    return dir ?: @"";
}

// The file, when it is there, and the nearest folder above it that is.
- (void)arm {
    [self disarm];
    _watchedFolder = nil;
    if (!_path.length) return;
    _fileSource = [self watch:_path
                        flags:DISPATCH_VNODE_WRITE | DISPATCH_VNODE_EXTEND | DISPATCH_VNODE_DELETE |
                              DISPATCH_VNODE_RENAME | DISPATCH_VNODE_REVOKE];
    NSString *dir = [self nearestFolder];
    if (dir.length)
        _folderSource = [self watch:dir
                              flags:DISPATCH_VNODE_WRITE | DISPATCH_VNODE_DELETE |
                                    DISPATCH_VNODE_RENAME | DISPATCH_VNODE_REVOKE];
    _watchedFolder = _folderSource ? dir : nil;
}

// Several events of one save are read once, a moment later.
- (void)somethingMoved {
    if (_rereadQueued) return;
    _rereadQueued = YES;
    __weak MCAntigravitySettingsWatch *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.1 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        MCAntigravitySettingsWatch *me = weakSelf;
        if (!me) return;
        me->_rereadQueued = NO;
        [me reread];
    });
}

@end
