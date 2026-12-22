// AcpProcess.h — an agent's Agent Client Protocol server as a child process
// (Mac). Starts the line Acp::launchLine gives (`exec <program> acp ...`)
// with `/bin/zsh -l -c` in a folder, with pipes for stdin, stdout and
// stderr, reads stdout on a queue of its own, frames it into lines
// (Acp::LineSplitter) and delivers them on the main thread in order; writes
// lines to stdin on a serial queue, so a long prompt never blocks the main
// thread. It knows nothing of the protocol: the owner feeds each line to an
// Acp::Client and sends what that gives back. Not wired to any UI yet
// (.grades/agy-editor-connection.md, phase 2's first PR).
#import <Foundation/Foundation.h>

#include <string>

NS_ASSUME_NONNULL_BEGIN

@interface MCAcpProcess : NSObject

// `line` is a whole shell line (Acp::launchLine); `folder` the agent's
// working folder (the home folder when it is not one).
- (instancetype)initWithShellLine:(NSString *)line folder:(NSString *)folder;
- (instancetype)init NS_UNAVAILABLE;

// Each line the agent writes to stdout, whole, without its newline, on the
// main thread, in order. Set before -start.
@property(nonatomic, copy, nullable) void (^onLine)(const std::string &line);
// Once, on the main thread, after the last line was delivered: the exit
// status (a signal as 128 + its number) and the end of what it wrote on
// stderr. Set before -start.
@property(nonatomic, copy, nullable) void (^onExit)(int status, NSString *stderrTail);

// The temp folder an agent started now sees: TMPDIR of the environment it is
// given (mutible's own, MCEnvironment), "/tmp" when that is empty, symlinks
// resolved (AntigravityGrants::tempGrant). A login profile that sets TMPDIR
// itself is not seen.
+ (NSString *)temporaryFolder;

// Starts it. NO, with the reason in *error, when it could not be.
- (BOOL)start:(NSString *_Nullable *_Nullable)error;
// Writes one line to its stdin (a "\n" is added when the line lacks one).
// Ignored before -start and after the input was closed or the agent quit.
- (void)sendLine:(const std::string &)line;
// Closes its stdin, after what was sent before: an ACP agent ends then.
- (void)closeInput;
// SIGTERM, then SIGKILL two seconds later if it is still running.
- (void)stop;

@property(nonatomic, readonly) BOOL running;
@property(nonatomic, readonly) pid_t pid;   // 0 before -start
// Lines dropped for being longer than the framing's limit (64 MB).
@property(nonatomic, readonly) int droppedLines;
// The last 16 KB of its stderr so far (main thread).
@property(nonatomic, readonly) NSString *stderrTail;

@end

NS_ASSUME_NONNULL_END
