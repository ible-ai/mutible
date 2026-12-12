// WorktreeMaker.mm — see WorktreeMaker.h.
#import "WorktreeMaker.h"
#import "GitPanel.h"

#include "AgentTask.h"

static std::string WStd(NSString *s) { return s.UTF8String ?: ""; }
static NSString *WNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}
static NSString *WText(MCGitResult *r) {
    if (!r.output.length) return @"";
    return [[[NSString alloc] initWithData:r.output encoding:NSUTF8StringEncoding]
               stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet] ?: @"";
}
static NSArray<NSString *> *WArgs(const std::vector<std::string> &v) {
    NSMutableArray *out = [NSMutableArray arrayWithCapacity:v.size()];
    for (const std::string &a : v) [out addObject:WNS(a)];
    return out;
}

// Keep the worktrees out of the main checkout's changes: a local exclude
// (never .gitignore, which is shared), only when git does not ignore the
// folder already.
static void MCExcludeWorktrees(NSString *root, NSString *path) {
    MCGitResult *ign = MCGitRunSync(root, @[@"check-ignore", @"-q", path]);
    if (ign.status != 1) return;
    NSString *top = WText(MCGitRunSync(root, @[@"rev-parse", @"--show-toplevel"]));
    NSString *common = WText(MCGitRunSync(root, @[@"rev-parse", @"--git-common-dir"]));
    if (!top.length || !common.length) return;
    if (!common.absolutePath) common = [root stringByAppendingPathComponent:common];
    const std::string pattern = AgentTask::excludePattern(WStd(root.stringByResolvingSymlinksInPath),
                                                          WStd(top.stringByResolvingSymlinksInPath));
    if (pattern.empty()) return;
    NSString *exclude = [common stringByAppendingPathComponent:@"info/exclude"];
    NSString *now = [NSString stringWithContentsOfFile:exclude encoding:NSUTF8StringEncoding
                                                 error:nil] ?: @"";
    const std::string text = AgentTask::withExcludeLine(WStd(now), pattern);
    if (text.empty()) return;
    [[NSFileManager defaultManager] createDirectoryAtPath:exclude.stringByDeletingLastPathComponent
                              withIntermediateDirectories:YES attributes:nil error:nil];
    [WNS(text) writeToFile:exclude atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

NSString *MCAddWorktree(NSString *root, NSString *branch, NSString *path, BOOL newBranch) {
    [[NSFileManager defaultManager] createDirectoryAtPath:path.stringByDeletingLastPathComponent
                              withIntermediateDirectories:YES attributes:nil error:nil];
    const std::vector<std::string> args =
        newBranch ? AgentTask::worktreeAddArgs(WStd(branch), WStd(path))
                  : AgentTask::worktreeAddExistingArgs(WStd(branch), WStd(path));
    MCGitResult *add = MCGitRunSyncWithTimeout(root, WArgs(args), 300);
    if (!add.ok)
        return [@"git could not make the worktree: "
            stringByAppendingString:add.errorText.length ? add.errorText : @"it stopped with an error."];
    MCExcludeWorktrees(root, path);
    return nil;
}

@implementation MCWorktreeMade
@end

MCWorktreeMade *MCMakeWorktreeForBranch(NSString *root, NSString *branch, BOOL newBranch) {
    MCWorktreeMade *made = [MCWorktreeMade new];
    if (!MCGitExecutable()) {
        made.problem = @"A worktree needs git, which is not installed. Install Apple's command line "
                       @"tools with xcode-select --install.";
        return made;
    }
    if (!MCGitRunSync(root, @[@"rev-parse", @"--show-toplevel"]).ok) {
        made.problem = @"This folder is not in a git repository, so there is nothing to make a "
                       @"worktree from.";
        return made;
    }
    if (!MCGitRunSync(root, @[@"rev-parse", @"--verify", @"--quiet", @"HEAD"]).ok) {
        made.problem = @"The repository has no commit yet, and a worktree starts from a commit.";
        return made;
    }
    std::string base = AgentTask::sanitizeName(WStd(branch));
    if (base.empty()) base = "worktree";
    NSFileManager *fm = [NSFileManager new];
    const std::string rootStd = WStd(root);
    const std::string name = AgentTask::uniqueName(base, [&](const std::string &n) {
        return (bool)[fm fileExistsAtPath:WNS(AgentTask::worktreePath(rootStd, n))];
    });
    made.folderName = WNS(name);
    made.path = WNS(AgentTask::worktreePath(rootStd, name));
    made.problem = MCAddWorktree(root, branch, made.path, newBranch);
    return made;
}
