// AcpProcess.mm — see AcpProcess.h.
#import "AcpProcess.h"
#import "Environment.h"
#import "Lsp.h"   // MCSearchDirs

#include "AcpClient.h"
#include "AntigravityGrants.h"

#include <fcntl.h>
#include <limits.h>
#include <signal.h>
#include <stdlib.h>
#include <unistd.h>

#include <memory>
#include <vector>

namespace {
const NSUInteger kStderrKept = 16 * 1024;
}

@implementation MCAcpProcess {
    NSString *_line;
    NSString *_folder;
    NSTask *_task;
    int _inFD;                     // our end of its stdin; -1 once closed
    dispatch_queue_t _writeQueue;  // writes, in order, off the main thread
    BOOL _exited;
    int _dropped;
    NSMutableString *_stderr;
}

- (instancetype)initWithShellLine:(NSString *)line folder:(NSString *)folder {
    if ((self = [super init])) {
        _line = [line copy];
        _folder = [folder copy];
        _inFD = -1;
        _writeQueue = dispatch_queue_create("mutible.acp.write", DISPATCH_QUEUE_SERIAL);
        _stderr = [NSMutableString string];
    }
    return self;
}

- (void)dealloc {
    // An agent nobody listens to any more is ended.
    if (_task.running) kill(_task.processIdentifier, SIGTERM);
    const int fd = _inFD;
    if (fd >= 0) dispatch_async(_writeQueue, ^{ close(fd); });
}

+ (NSString *)temporaryFolder {
    // As -start builds the environment: TMPDIR is passed on as it is.
    NSString *tmp = MCEnvironment()[@"TMPDIR"] ?: @"";
    const std::string grant = AntigravityGrants::tempGrant(tmp.UTF8String ?: "");
    char real[PATH_MAX];
    NSString *resolved = realpath(grant.c_str(), real) ? [NSString stringWithUTF8String:real] : nil;
    return resolved ?: [NSString stringWithUTF8String:grant.c_str()] ?: @"/tmp";
}

- (BOOL)running { return _task.running; }
- (pid_t)pid { return _task ? _task.processIdentifier : 0; }
- (int)droppedLines { return _dropped; }
- (NSString *)stderrTail { return [_stderr copy]; }

- (BOOL)start:(NSString **)error {
    if (_task) {
        if (error) *error = @"already started";
        return NO;
    }
    NSTask *task = [NSTask new];
    task.executableURL = [NSURL fileURLWithPath:@"/bin/zsh"];
    // A login shell, so the PATH the user's profile sets finds the agent;
    // the line execs it, so the task is the agent and stopping it stops it.
    task.arguments = @[@"-l", @"-c", _line];
    BOOL isDir = NO;
    NSString *folder = _folder;
    if (!folder.length || ![[NSFileManager defaultManager] fileExistsAtPath:folder
                                                                isDirectory:&isDir] || !isDir)
        folder = NSHomeDirectory();
    task.currentDirectoryURL = [NSURL fileURLWithPath:folder];
    NSMutableDictionary *env = [MCEnvironment() mutableCopy];
    NSString *path = env[@"PATH"] ?: @"/usr/bin:/bin:/usr/sbin:/sbin";
    env[@"PATH"] = [[MCSearchDirs() componentsJoinedByString:@":"] stringByAppendingFormat:@":%@", path];
    env[@"NO_COLOR"] = @"1";
    // A mutible started from one of its own terminals carries that
    // terminal's name, and the agent's installed hook (AntigravityHooks.h)
    // would mark it for what this conversation does.
    for (NSString *key in @[@"MUTIBLE_TERMINAL_ID", @"MUTIBLE_PID", @"MUTIBLE_NONCE"]) env[key] = nil;
    task.environment = env;
    NSPipe *in = [NSPipe pipe], *out = [NSPipe pipe], *err = [NSPipe pipe];
    task.standardInput = in;
    task.standardOutput = out;
    task.standardError = err;

    dispatch_group_t group = dispatch_group_create();
    __block int status = -1;
    dispatch_group_enter(group);   // the process
    task.terminationHandler = ^(NSTask *t) {
        status = t.terminationReason == NSTaskTerminationReasonUncaughtSignal
                     ? 128 + t.terminationStatus
                     : t.terminationStatus;
        dispatch_group_leave(group);
    };
    NSError *launchError = nil;
    if (![task launchAndReturnError:&launchError]) {
        if (error) *error = launchError.localizedDescription ?: @"could not start the shell";
        return NO;
    }
    _task = task;
    // NSTask closes our copies of the child's ends itself (so EOF comes
    // when it exits), as the inline agent's run relies on. Our end of its
    // stdin is dup'd, so the pipe's own handle may close its descriptor
    // when it goes.
    _inFD = dup(in.fileHandleForWriting.fileDescriptor);
    [in.fileHandleForWriting closeFile];
    if (_inFD >= 0) fcntl(_inFD, F_SETNOSIGPIPE, 1);   // a write after it quit fails, never kills us

    dispatch_queue_t q = dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0);
    __weak MCAcpProcess *weakSelf = self;
    NSFileHandle *outHandle = out.fileHandleForReading;
    dispatch_group_async(group, q, ^{
        // Whole lines only; each batch read goes to the main thread in one
        // block, so the order holds.
        const int fd = outHandle.fileDescriptor;
        Acp::LineSplitter split;
        char buf[65536];
        int dropped = 0;
        for (;;) {
            const ssize_t n = read(fd, buf, sizeof buf);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            auto lines = std::make_shared<std::vector<std::string>>(split.feed(buf, (size_t)n));
            const int nowDropped = split.dropped();
            if (lines->empty() && nowDropped == dropped) continue;
            dropped = nowDropped;
            dispatch_async(dispatch_get_main_queue(), ^{
                MCAcpProcess *s = weakSelf;
                if (!s) return;
                s->_dropped = nowDropped;
                for (const std::string &line : *lines)
                    if (s.onLine) s.onLine(line);
            });
        }
        auto last = std::make_shared<std::string>(split.finish());
        if (!last->empty())
            dispatch_async(dispatch_get_main_queue(), ^{
                MCAcpProcess *s = weakSelf;
                if (s && s.onLine) s.onLine(*last);
            });
        [outHandle closeFile];
    });
    NSFileHandle *errHandle = err.fileHandleForReading;
    dispatch_group_async(group, q, ^{
        const int fd = errHandle.fileDescriptor;
        char buf[8192];
        for (;;) {
            const ssize_t n = read(fd, buf, sizeof buf);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) break;
            NSString *piece = [[NSString alloc] initWithBytes:buf length:(NSUInteger)n
                                                     encoding:NSUTF8StringEncoding]
                                  ?: [[NSString alloc] initWithBytes:buf length:(NSUInteger)n
                                                            encoding:NSISOLatin1StringEncoding];
            dispatch_async(dispatch_get_main_queue(), ^{
                MCAcpProcess *s = weakSelf;
                if (!s || !piece) return;
                [s->_stderr appendString:piece];
                if (s->_stderr.length > kStderrKept)
                    [s->_stderr deleteCharactersInRange:NSMakeRange(0, s->_stderr.length - kStderrKept)];
            });
        }
        [errHandle closeFile];
    });
    // After the process and both readers: the readers' last blocks are
    // already queued on the main thread, so this comes after every line.
    dispatch_group_notify(group, dispatch_get_main_queue(), ^{
        MCAcpProcess *s = weakSelf;
        if (!s || s->_exited) return;
        s->_exited = YES;
        const int fd = s->_inFD;
        s->_inFD = -1;
        if (fd >= 0) dispatch_async(s->_writeQueue, ^{ close(fd); });
        if (s.onExit) s.onExit(status, [s->_stderr copy]);
    });
    return YES;
}

- (void)sendLine:(const std::string &)line {
    if (_inFD < 0 || _exited) return;
    auto data = std::make_shared<std::string>(line);
    if (data->empty() || data->back() != '\n') data->push_back('\n');
    const int fd = _inFD;
    dispatch_async(_writeQueue, ^{
        const char *p = data->data();
        size_t left = data->size();
        while (left > 0) {
            const ssize_t n = write(fd, p, left);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) return;   // it quit (EPIPE) or the input was closed
            p += n;
            left -= (size_t)n;
        }
    });
}

- (void)closeInput {
    const int fd = _inFD;
    if (fd < 0) return;
    _inFD = -1;
    // After whatever was sent before.
    dispatch_async(_writeQueue, ^{ close(fd); });
}

- (void)stop {
    NSTask *task = _task;
    if (!task.running) return;
    [task terminate];
    const pid_t pid = task.processIdentifier;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, 2 * NSEC_PER_SEC), dispatch_get_main_queue(), ^{
        if (task.running && task.processIdentifier == pid) kill(pid, SIGKILL);
    });
}

@end
