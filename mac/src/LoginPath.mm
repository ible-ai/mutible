// LoginPath.mm — Objective-C++. See LoginPath.h.
#import "LoginPath.h"
#import "Environment.h"
#include "LoginShell.h"
#include "ProcessEnv.h"
#include <os/lock.h>

NSNotificationName const MCLoginPathDidChangeNotification = @"MCLoginPathDidChange";

// Long enough for a slow profile (nvm, conda, oh-my-zsh); VS Code waits ten
// seconds too. It runs off the main thread, so nothing waits on it.
static const int kTimeoutMs = 10000;
static const NSTimeInterval kAgainAfter = 10;

static os_unfair_lock gLock = OS_UNFAIR_LOCK_INIT;
static NSArray<NSString *> *gFolders;   // under gLock
static BOOL gAsking;                    // main thread
static NSTimeInterval gAskedAt;         // main thread

NSArray<NSString *> *MCLoginPathFolders(void) {
    os_unfair_lock_lock(&gLock);
    NSArray *folders = gFolders ?: @[];
    os_unfair_lock_unlock(&gLock);
    return folders;
}

BOOL MCLoginPathAsking(void) { return gAsking; }

static void Ask(void) {
    NSCAssert(NSThread.isMainThread, @"MCLoginPath off the main thread");
    if (gAsking) return;
    gAsking = YES;
    gAskedAt = NSDate.timeIntervalSinceReferenceDate;
    // The shell and its environment are taken here, on the main thread,
    // where the environment changes (Environment.h).
    NSString *shell = MCEnv(@"SHELL");
    const std::vector<std::string> argv =
        LoginShell::command(shell.UTF8String ? shell.UTF8String : "", "/bin/zsh");
    auto block = std::make_shared<ProcessEnv::Block>(
        *ProcessEnv::current(),
        std::vector<ProcessEnv::Block::Change>{{LoginShell::kResolvingVariable, std::string("1")}});
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        LoginShell::Answer answer = LoginShell::ask(argv, block->envp(), kTimeoutMs);
        NSMutableArray<NSString *> *folders = nil;
        if (answer.path) {
            folders = [NSMutableArray array];
            for (const std::string &d : LoginShell::folders(*answer.path))
                if (NSString *s = [NSString stringWithUTF8String:d.c_str()]) [folders addObject:s];
        } else {
            NSLog(@"mutible: could not read the login shell's PATH (%s): %s", argv[0].c_str(),
                  answer.timedOut ? "it took too long" : answer.error.empty() ? "no answer"
                                                                              : answer.error.c_str());
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            gAsking = NO;
            // No answer keeps what an earlier one said.
            if (!folders) return;
            os_unfair_lock_lock(&gLock);
            const BOOL changed = ![gFolders isEqualToArray:folders];
            if (changed) gFolders = [folders copy];
            os_unfair_lock_unlock(&gLock);
            if (changed)
                [[NSNotificationCenter defaultCenter]
                    postNotificationName:MCLoginPathDidChangeNotification object:nil];
        });
    });
}

void MCLoginPathStart(void) {
    static BOOL started;
    if (started) return;
    started = YES;
    Ask();
}

void MCLoginPathAskAgain(BOOL now) {
    if (!now && (gAsking || NSDate.timeIntervalSinceReferenceDate - gAskedAt < kAgainAfter)) return;
    Ask();
}
