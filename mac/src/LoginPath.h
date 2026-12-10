// LoginPath.h — Objective-C++. The PATH the user's login shell has, for
// finding programs (MCSearchDirs searches it after its fixed list) and on
// the PATH of what mutible starts (language servers, formatters, git).
//
// Started from the Dock, mutible has launchd's short PATH; a folder only a
// shell profile adds (keg-only rustup, a version manager) was searched by
// nobody. The core's LoginShell asks `$SHELL -l -i -c` once at launch, off
// the main thread, with a timeout; until it answers, and when it cannot,
// the fixed list is all there is, as before. When the folders change,
// MCLoginPathDidChangeNotification goes out on the main thread and every
// window looks again for a server that was not installed.
#import <Foundation/Foundation.h>

NS_ASSUME_NONNULL_BEGIN

// Posted on the main thread when the login shell's folders change (the
// first answer included).
extern NSNotificationName const MCLoginPathDidChangeNotification;

// Asks the login shell, once. Main thread; at launch.
void MCLoginPathStart(void);

// Asks it again: a profile edited, or something installed, since launch.
// Main thread. Unless `now`, nothing happens while it is being asked or
// within ten seconds of the last time.
void MCLoginPathAskAgain(BOOL now);

// The login shell's PATH as folders, in its order; empty until it answers.
// Any thread.
NSArray<NSString *> *MCLoginPathFolders(void);

// YES while the login shell is being asked. Main thread (for the checks).
BOOL MCLoginPathAsking(void);

NS_ASSUME_NONNULL_END
