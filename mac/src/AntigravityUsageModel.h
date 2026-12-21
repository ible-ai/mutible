// AntigravityUsageModel.h — Objective-C++. The plan usage of Antigravity's
// CLI (`agy`) for the Agents panel's PLAN USAGE (UsageView.h) while
// agent.harness is Antigravity: what `<program> usage --json` says is left
// of each limit and when it resets (AntigravityUsage.h), the program
// agent.command names (`agy` by default; AgentHarness::programPath).
//
// One per app (the plan is the account's). `agy usage` is a process and a
// network request, so it runs on a queue of its own through a login shell
// (`/bin/zsh -l -c "exec <agy> usage --json"`, the PATH the inline agent's
// run gets), at most once a minute (AntigravityUsage::kMinInterval) however
// often the panel asks (at once when agent.command names another program),
// never two at once, and is stopped after 30 s. Each
// answer posts MCUsageModelDidChangeNotification on the main thread, the
// one MCUsageModel posts, so the view shows it.
#import <Cocoa/Cocoa.h>

@interface MCAntigravityUsageModel : NSObject
+ (instancetype)shared;
// The lines for the panel (AntigravityUsage::describe, or why it could not
// be read); empty until the first answer.
@property(nonatomic, readonly, copy) NSArray<NSString *> *lines;
// agy's own words on how its limits work, for the text's tooltip.
@property(nonatomic, readonly, copy) NSString *tip;
@property(nonatomic, readonly) BOOL loaded;
// How many times agy has been run (for the checks).
@property(nonatomic, readonly) NSInteger runs;
// The configured program's name, as the panel and its messages call it.
+ (NSString *)programName;
// Asks agy unless it was asked within the last minute or is being asked.
- (void)refresh;
// Asks agy now whatever the time (for the checks); `done` on the main
// thread once the lines are new.
- (void)refreshThen:(void (^)(void))done;
@end
