// WorktreeMaker.h — Objective-C++. Making a git worktree under the folder's
// .claude/worktrees, where Claude Code puts its own and where the Agents
// panel, the file tree's Worktrees node, Compare with Main and Apply to Main
// look. New Agent Task (AgentTaskBar.h) and Create Worktree… (git.
// createWorktree, EditorController+Git.mm) both make theirs here; the
// arguments, the exclude line and the words are the core's (AgentTask.h).
//
// Synchronous: call it on a queue of your own, never the main thread
// (`worktree add` checks a whole tree out, under a five-minute limit).
#import <Foundation/Foundation.h>

// Adds the worktree at `path` (<root>/.claude/worktrees/<name>, its parent
// made first): on a new branch `branch` from HEAD, or, with `newBranch` NO,
// on that branch as it is. Then, when git does not already ignore the
// folder, adds .claude/worktrees to the repository's own exclude file
// (never .gitignore). nil when it was made, else why not in words, git's
// own after "git could not make the worktree: ".
NSString *MCAddWorktree(NSString *root, NSString *branch, NSString *path, BOOL newBranch);

// What Create Worktree… made, or why it could not.
@interface MCWorktreeMade : NSObject
@property(nonatomic, copy) NSString *problem;   // nil when made
@property(nonatomic, copy) NSString *path;      // the worktree's folder
@property(nonatomic, copy) NSString *folderName;
@end

// Create Worktree…: the folder named for the branch (AgentTask::
// sanitizeName, -2, -3 when taken), after checking that `root` is in a
// repository with a commit, then MCAddWorktree.
MCWorktreeMade *MCMakeWorktreeForBranch(NSString *root, NSString *branch, BOOL newBranch);
