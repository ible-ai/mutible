// EditorController+Git.mm — EditorController: the Source Control panel's
// object (made with the window, so autofetch runs before the panel is first
// shown), and the commands that act on it whether it shows or not: pushing
// and pulling (git.fetch, git.pull, git.push, git.sync), Stage All and
// Unstage All, Discard Changes and Undo Discard, and the branch picker
// (git.checkout), which is the palette with a list of branches; Commit and
// Amend, Undo Last Commit, Stash and Pop Stash; Merge Branch…, Abort Merge
// and Create Worktree… (git.merge, git.mergeAbort, git.createWorktree);
// and the editor's change bars (GitGutter.h): their object, made with the
// panel's, and Next Change, Previous Change, Revert Change and Stage Change.
#import "EditorController+Private.h"
#import "EditorController+GitIvars.h"
#import "ChangeReviewPage.h"
#import "CompareView.h"
#import "EditorConflicts.h"
#import "GitGutter.h"
#import "GitPanel.h"
#import "AgentModel.h"
#import "AgentWindow.h"
#import "PalettePanel.h"
#import "WorktreeMaker.h"
#include "AgentTask.h"
#include "GitModel.h"
#include "MergeConflicts.h"

@implementation EditorController (Git)

- (MCGitPanel *)ensureGitPanel {
    if (self.gitPanel) return self.gitPanel;
    self.gitPanel = [[MCGitPanel alloc] initWithRoot:_root.path];
    __weak EditorController *weakSelf = self;
    if (!_gitGutter && self.textView && self.gutter) {
        _gitGutter = [[MCGitGutter alloc] initWithHost:self];
        _gitGutter.onNote = ^(NSString *text) { [weakSelf showStatusNote:text]; };
        [[NSNotificationCenter defaultCenter] addObserver:_gitGutter
                                                 selector:@selector(refreshSoon)
                                                     name:MCGitPanelDidRefreshNotification
                                                   object:self.gitPanel];
    }
    // The editor's merge conflicts (EditorConflicts.h): only in a file shown
    // as source text, as the change bars; a choice says what is left.
    MCEditorConflicts *conflicts = self.textView.conflicts;
    conflicts.wanted = ^BOOL { return [weakSelf gitGutterPath] != nil; };
    conflicts.onResolved = ^(NSUInteger left) {
        EditorController *s = weakSelf;
        NSString *name = s.currentPath.lastPathComponent ?: @"the file";
        [s showStatusNote:[NSString stringWithUTF8String:MergeConflicts::resolvedNote(name.UTF8String, left).c_str()]];
    };
    self.gitPanel.onShowDiff = ^(NSString *name, NSString *path, NSData *diff) {
        [weakSelf showDiffNamed:name path:path data:diff];
    };
    self.gitPanel.onReview = ^(NSString *path, BOOL staged, BOOL preview) {
        [weakSelf showChangeReviewAt:path staged:staged preview:preview];
    };
    self.gitPanel.onShowCommit = ^(NSString *title, NSData *show) {
        [weakSelf showCommitTitled:title data:show];
    };
    self.gitPanel.onReviewCommit = ^(NSString *hash, NSString *title, BOOL preview) {
        [weakSelf showCommitReview:hash title:title preview:preview];
    };
    // Autofetch only while this window has the keyboard, as VS Code's waits
    // for its window's focus.
    self.gitPanel.isActive = ^BOOL {
        EditorController *s = weakSelf;
        return s && !s->_closing && s.window.isKeyWindow;
    };
    self.gitPanel.hostWindow = self.window;
    self.gitPanel.onNote = ^(NSString *text) { [weakSelf showStatusNote:text]; };
    self.gitPanel.onOpenFile = ^(NSString *path) {
        EditorController *s = weakSelf;
        [s openFileAtPath:[s gitPathInRoot:path]];
    };
    self.gitPanel.onRevealFile = ^(NSString *path) { [weakSelf revealGitPath:path]; };
    self.gitPanel.onChooseBranch = ^{ [weakSelf gitCheckout:nil]; };
    // A merge stopped at conflicts: the panel (its conflict rows, and the
    // box with the merge's message to commit with) and the review page at
    // the first conflict, with its Keep buttons.
    self.gitPanel.onMergeConflicts = ^(NSString *path) {
        EditorController *s = weakSelf;
        if (!s) return;
        if (!s.gitPanelVisible) [s toggleSourceControl:nil];
        [s showChangeReviewAt:path staged:NO preview:NO];
    };
    [self useHostGit];   // a window over SSH: git on the other machine
    return self.gitPanel;
}

// A window over SSH (stage 9, docs/notes/git.md, "Over SSH"): the panel's,
// the change bars', the review and commit pages' and line history's git
// runs on the other machine, through the host, and the pages read the
// work tree's files through it too. Each part takes the host as it is made
// or here, whichever comes last.
- (void)useHostGit {
    MCGitRunner run = [self hostGitRunner];
    if (!run) return;
    MCGitPanel *panel = self.gitPanel;
    if (panel && !panel.overSshHost) {
        [panel useGitRunner:run overSsh:self.sessionRemoteLabel ?: @"the other machine"];
        [_gitGutter useGitRunner:run];
    }
    for (MCTab *t in [self tabs])
        if ([t.page isKindOfClass:MCChangeReviewPage.class])
            [self giveHostToReviewPage:(MCChangeReviewPage *)t.page];
    [self lineHistoryUseHost];
}

// A review or commit page of a window over SSH reads through the host.
- (void)giveHostToReviewPage:(MCChangeReviewPage *)page {
    MCGitRunner run = [self hostGitRunner];
    if (!run || page.overSsh || page.worktree) return;
    [page useGitRunner:run workReader:[self hostWorkReader]];
    __weak EditorController *weakSelf = self;
    page.onWorkWritten = ^(NSString *path) { [weakSelf followHostFile:path]; };
}

- (void)gitChangedOnHost {
    if (_closing) return;
    [self treeGitChangedOnHost];
    if (self.gitPanelVisible) [self.gitPanel refresh];
    [_gitGutter refreshSoon];
}

// The review of every uncommitted change (ChangeReviewPage.h), one tab per
// window, at a file (a click on its row in the panel) or from its top: in
// the preview tab for a single click, kept for Return or a double-click.
- (void)showChangeReviewAt:(NSString *)rel staged:(BOOL)staged {
    [self showChangeReviewAt:rel staged:staged preview:NO];
}
- (void)showChangeReviewAt:(NSString *)rel staged:(BOOL)staged preview:(BOOL)preview {
    NSString *key = [@"review:" stringByAppendingString:_root.path ?: @""];
    MCChangeReviewPage *page = nil;
    for (MCTab *t in [self tabs])
        if ([t.page isKindOfClass:MCChangeReviewPage.class] && [t.page.pageKey isEqualToString:key])
            page = (MCChangeReviewPage *)t.page;
    if (!page) page = [self newChangeReviewPage];
    [self showPage:page preview:preview];
    [page revealFile:rel staged:staged];
}

// The window's review page, new, with its hooks (a tab brought back with
// its window makes one too: EditorController+PageTabs.mm).
- (MCChangeReviewPage *)newChangeReviewPage {
    MCGitPanel *panel = [self ensureGitPanel];
    MCChangeReviewPage *page = [[MCChangeReviewPage alloc] initWithRoot:_root.path panel:panel];
    [self giveHostToReviewPage:page];   // over SSH: the host's repository and work tree
    __weak EditorController *weakSelf = self;
    page.onOpenFile = ^(NSString *path, NSInteger line) {
        EditorController *s = weakSelf;
        NSString *mine = [s gitPathInRoot:path];
        [s openFileAtPath:mine];
        if (line > 0 && [s.currentPath isEqualToString:mine]) [s goToLine:(int)line column:0];
    };
    page.onShowComparison = ^(MCComparison *c) { [weakSelf showComparison:c preview:NO]; };
    page.hasUnsavedText = ^BOOL(NSString *path) {
        EditorController *s = weakSelf;
        NSString *mine = [s gitPathInRoot:path];
        for (MCTab *t in [s tabs])
            if (t.dirty && ([t.currentPath isEqualToString:mine] || [t.currentPath isEqualToString:path]))
                return YES;
        return NO;
    };
    return page;
}

// The window's commit page, new, with its hooks, showing no commit yet.
- (MCChangeReviewPage *)newCommitReviewPage {
    MCGitPanel *panel = [self ensureGitPanel];
    MCChangeReviewPage *page = [[MCChangeReviewPage alloc] initForCommitsWithRoot:_root.path panel:panel];
    [self giveHostToReviewPage:page];   // over SSH: the host's repository
    __weak EditorController *weakSelf = self;
    page.onOpenFile = ^(NSString *path, NSInteger line) {
        EditorController *s = weakSelf;
        NSString *mine = [s gitPathInRoot:path];
        [s openFileAtPath:mine];
        if (line > 0 && [s.currentPath isEqualToString:mine]) [s goToLine:(int)line column:0];
    };
    page.onShowComparison = ^(MCComparison *c) { [weakSelf showComparison:c preview:NO]; };
    return page;
}

// A commit from the graph as a readable change, each commit a page of its
// own (`commit:<root>:<hash>`): a single click shows it in the preview tab
// (a commit page there shows the new commit in its place, as the next
// single click on a file replaces it), Return or a double-click keeps it.
- (void)showCommitReview:(NSString *)hash title:(NSString *)title {
    [self showCommitReview:hash title:title preview:YES];
}
- (void)showCommitReview:(NSString *)hash title:(NSString *)title preview:(BOOL)preview {
    MCChangeReviewPage *page = nil;
    MCTab *tab = nil;
    NSString *key = [MCChangeReviewPage commitKeyForRoot:_root.path hash:hash];
    for (MCTab *t in [self tabs])
        if ([t.page isKindOfClass:MCChangeReviewPage.class] && [t.page.pageKey isEqualToString:key]) {
            page = (MCChangeReviewPage *)t.page;
            tab = t;
        }
    // Another commit in the preview tab: this one takes its place.
    if (!page && preview)
        for (MCTab *t in [self groupTabs])
            if (t.preview && [t.page isKindOfClass:MCChangeReviewPage.class] &&
                [((MCChangeReviewPage *)t.page).pageKind isEqualToString:@"commit"]) {
                page = (MCChangeReviewPage *)t.page;
                tab = t;
            }
    if (!page) page = [self newCommitReviewPage];
    [page showCommit:hash title:title];
    if (tab) {
        tab.diffName = page.pageTitle;
        [self reloadTabStrip];
    }
    [self showPage:page preview:preview];
    [self updateTitle];
}

- (void)gitReviewChanges:(id)sender {
    (void)sender;
    [self showChangeReviewAt:nil staged:NO];
}

// git names files from its top level with links resolved (/private/tmp);
// the tree and the tabs spell them from the window's folder (/tmp).
- (NSString *)gitPathInRoot:(NSString *)path {
    NSString *rel = [self pathFromRoot:path];
    if (!rel) return path;
    return [rel isEqualToString:@"."] ? _root.path : [_root.path stringByAppendingPathComponent:rel];
}

// A file row's Reveal in File Tree: the tree comes back in the panel's
// place with the file selected, as a tab's Reveal in File Tree does.
- (void)revealGitPath:(NSString *)path {
    if (![self pathFromRoot:path]) { NSBeep(); return; }
    if (self.gitPanelVisible) [self toggleSourceControl:nil];
    if (self.sidebarCollapsed) [self toggleSidebarVisibility:nil];
    [self revealPath:[self gitPathInRoot:path] andOpen:NO];
    [self.window makeFirstResponder:self.outline];
}

// ------------------------------------------------- the change bars' host
- (CodeTextView *)gitGutterTextView { return self.textView; }
- (MCLineGutter *)gitGutterView { return self.gutter; }
- (NSString *)gitGutterPath {
    if (!self.currentPath || !self.textView.editable || self.previewMode || self.isDiff ||
        [self largeFileFeaturesOff])
        return nil;
    return self.currentPath;
}
- (BOOL)gitGutterHasBom { return _activeTab.bom; }
- (NSInteger)gitGutterEncoding { return _activeTab.encoding; }
- (void)gitGutterChangedIndex { [self.gitPanel refresh]; }
- (MCGitGutter *)gitGutter { return _gitGutter; }   // tests, by KVC

// Option+F5 and Shift+Option+F5 (VS Code's workbench.action.editor.
// nextChange and previousChange): the caret to the next or previous change
// bar, wrapping; in a file with merge conflicts (which has no bars), to
// the next or previous conflict.
- (void)nextChange:(id)sender {
    (void)sender;
    if (self.textView.conflicts.count > 0) [self.textView.conflicts goToNext:YES];
    else [_gitGutter goToNextChange:YES];
}
- (void)previousChange:(id)sender {
    (void)sender;
    if (self.textView.conflicts.count > 0) [self.textView.conflicts goToNext:NO];
    else [_gitGutter goToNextChange:NO];
}
// The change on the caret's line (VS Code's revertChange and stageChange,
// which its change widget offers).
- (void)revertChange:(id)sender { (void)sender; [_gitGutter revertChange:[_gitGutter barAtCaret]]; }
- (void)stageChange:(id)sender { (void)sender; [_gitGutter stageChange:[_gitGutter barAtCaret]]; }

- (void)gitCommitAmend:(id)sender { (void)sender; [[self ensureGitPanel] commitAmend]; }
- (void)gitUndoCommit:(id)sender { (void)sender; [[self ensureGitPanel] undoLastCommit]; }
- (void)gitStash:(id)sender { (void)sender; [[self ensureGitPanel] stash]; }
- (void)gitStashPop:(id)sender { (void)sender; [[self ensureGitPanel] popStash]; }

- (void)gitFetch:(id)sender { (void)sender; [[self ensureGitPanel] fetch]; }
- (void)gitPull:(id)sender { (void)sender; [[self ensureGitPanel] pull]; }
- (void)gitPush:(id)sender { (void)sender; [[self ensureGitPanel] push]; }
- (void)gitSync:(id)sender { (void)sender; [[self ensureGitPanel] sync]; }
- (void)gitStageAll:(id)sender { (void)sender; [[self ensureGitPanel] stageAll]; }
- (void)gitUnstageAll:(id)sender { (void)sender; [[self ensureGitPanel] unstageAll]; }
- (void)gitUndoDiscard:(id)sender { (void)sender; [[self ensureGitPanel] undoDiscard]; }

// Discard Changes: the row selected in the panel while its list has the
// keyboard, else the file on show (VS Code's git.clean from the palette
// acts on the active editor's file).
- (void)gitClean:(id)sender {
    (void)sender;
    MCGitPanel *panel = [self ensureGitPanel];
    const NSInteger row = [self gitPanelListHasKeyboard] ? [panel selectedFileRow] : -1;
    if (row >= 0) [panel discardAtRow:row];
    else if (self.currentPath) [panel discardPath:self.currentPath];
    else NSBeep();
}

- (BOOL)gitPanelListHasKeyboard {
    return self.gitPanelVisible && self.window.firstResponder == self.gitPanel.list;
}

// The branch picker: the palette over this window, listing the branches
// (the current one first, then by their last commit, then remote ones);
// typing filters them, and a name that is no branch gets a last row that
// makes it.
- (void)gitCheckout:(id)sender {
    (void)sender;
    __weak EditorController *weakSelf = self;
    MCGitPanel *panel = [self ensureGitPanel];
    [panel listBranches:^(MCGitBranches *branches) {
        EditorController *s = weakSelf;
        if (!s || !branches || !s.window) return;
        __weak MCGitPanel *weakPanel = panel;
        MCPalettePick *pick = [MCPalettePick new];
        pick.placeholder = @"Select a branch to switch to, or type a name for a new one";
        pick.labels = branches.labels;
        pick.details = branches.details;
        pick.emptyText = @"No branch matches";
        pick.choose = ^(NSInteger i) { [weakPanel switchToBranchAtIndex:i of:branches]; };
        pick.typedRow = ^NSString *(NSString *text) { return [branches createLabelFor:text]; };
        pick.chooseTyped = ^(NSString *text) { [weakPanel createBranchNamed:text of:branches]; };
        MCPaletteContext *ctx = [MCPaletteContext new];
        ctx.pick = pick;
        MCShowPalette(s.window, @"", ctx);
    }];
}

// Merge Branch… (VS Code's git.merge): the palette over this window with
// every branch but the current one; Return merges it in. A merge that
// stops at conflicts opens the review page at the first, where each has
// Keep Current, Keep Incoming and Keep Both (ChangeReviewPage.h).
- (void)gitMerge:(id)sender {
    (void)sender;
    __weak EditorController *weakSelf = self;
    MCGitPanel *panel = [self ensureGitPanel];
    [panel listBranchesFor:MCGitBranchesToMerge done:^(MCGitBranches *branches) {
        EditorController *s = weakSelf;
        if (!s || !branches || !s.window) return;
        __weak MCGitPanel *weakPanel = panel;
        MCPalettePick *pick = [MCPalettePick new];
        pick.placeholder = branches.placeholder;
        pick.labels = branches.labels;
        pick.details = branches.details;
        pick.emptyText = branches.labels.count ? @"No branch matches" : @"There is no other branch to merge";
        pick.choose = ^(NSInteger i) { [weakPanel mergeBranchAtIndex:i of:branches]; };
        MCPaletteContext *ctx = [MCPaletteContext new];
        ctx.pick = pick;
        MCShowPalette(s.window, @"", ctx);
    }];
}

- (void)gitMergeAbort:(id)sender { (void)sender; [[self ensureGitPanel] abortMerge]; }

// Create Worktree… (VS Code's git.createWorktree): the palette lists the
// local branches no worktree has, and a typed name makes a new branch from
// HEAD; the worktree goes in .claude/worktrees under the folder, where New
// Agent Task puts its own and Claude Code its, so the file tree's
// Worktrees node, Compare with Main and Apply to Main take it up; a
// terminal tab opens in it.
- (void)gitCreateWorktree:(id)sender {
    (void)sender;
    if (self.sessionIsRemote) {
        NSBeep();
        [self showStatusNote:@"Create Worktree does not work in a window over SSH yet: run git "
                             @"worktree add in its terminal, which runs on that machine."];
        return;
    }
    NSString *root = _root.path;
    if (!root.length) {
        NSBeep();
        [self showStatusNote:@"Open a folder first: a worktree is made from the folder's repository."];
        return;
    }
    if (AgentTask::insideClaudeHome(AgentTask::worktreePath(root.UTF8String ?: "", "x"),
                                    NSHomeDirectory().UTF8String ?: "")) {
        NSBeep();
        [self showStatusNote:@"A worktree would go in ~/.claude, Claude Code's own folder, which "
                             @"mutible never writes. Open the project's folder instead."];
        return;
    }
    __weak EditorController *weakSelf = self;
    MCGitPanel *panel = [self ensureGitPanel];
    [panel listBranchesFor:MCGitBranchesForWorktree done:^(MCGitBranches *branches) {
        EditorController *s = weakSelf;
        if (!s || !branches || !s.window) return;
        MCPalettePick *pick = [MCPalettePick new];
        pick.placeholder = branches.placeholder;
        pick.labels = branches.labels;
        pick.details = branches.details;
        pick.emptyText = @"Type a name for the new worktree's branch";
        pick.choose = ^(NSInteger i) {
            [weakSelf makeWorktreeOnBranch:branches.labels[(NSUInteger)i] newBranch:NO];
        };
        pick.typedRow = ^NSString *(NSString *text) { return [branches createLabelFor:text]; };
        pick.chooseTyped = ^(NSString *text) {
            EditorController *me = weakSelf;
            const std::string name = GitUi::newBranchName(text.UTF8String ?: "");
            const std::string problem = GitUi::branchNameProblem(name);
            if (!problem.empty()) {
                NSBeep();
                [me showStatusNote:@(problem.c_str())];
                return;
            }
            [me makeWorktreeOnBranch:@(name.c_str()) newBranch:YES];
        };
        MCPaletteContext *ctx = [MCPaletteContext new];
        ctx.pick = pick;
        MCShowPalette(s.window, @"", ctx);
    }];
}

- (void)makeWorktreeOnBranch:(NSString *)branch newBranch:(BOOL)newBranch {
    NSString *root = [_root.path copy];
    if (!root.length || !branch.length) return;
    [self showStatusNote:@"Making the worktree…"];
    static dispatch_queue_t queue;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ queue = dispatch_queue_create("mutible.create-worktree", DISPATCH_QUEUE_SERIAL); });
    __weak EditorController *weakSelf = self;
    dispatch_async(queue, ^{
        MCWorktreeMade *made = MCMakeWorktreeForBranch(root, branch, newBranch);
        dispatch_async(dispatch_get_main_queue(), ^{
            EditorController *s = weakSelf;
            if (!s || s->_closing || ![s->_root.path isEqualToString:root]) return;
            if (made.problem) {
                NSBeep();
                [s showStatusNote:made.problem];
            } else {
                TerminalView *t = [s newTerminalForAgentIn:made.path beside:NO];
                if (t) [s focusChangeTerminal:t];
                if (s->_agents.started) [s->_agents.model refreshWorktrees];
                [s.gitPanel refresh];
                [s showStatusNote:@(AgentTask::worktreeMadeText(branch.UTF8String ?: "",
                                                                made.folderName.UTF8String ?: "",
                                                                newBranch).c_str())];
            }
        });
    });
}

// The menu bar's items: Undo Discard names the file and needs one to undo;
// Discard Changes needs a file.
- (BOOL)validateGitItem:(NSMenuItem *)item enabled:(BOOL *)enabled {
    if (item.action == @selector(nextChange:) || item.action == @selector(previousChange:)) {
        *enabled = (_gitGutter.barCount > 0 || self.textView.conflicts.count > 0) &&
                   self.gitGutterPath != nil;
        return YES;
    }
    if (item.action == @selector(revertChange:) || item.action == @selector(stageChange:)) {
        *enabled = self.gitGutterPath != nil && [_gitGutter barAtCaret] >= 0;
        return YES;
    }
    if (item.action == @selector(gitUndoDiscard:)) {
        NSString *title = self.gitPanel.undoDiscardTitle;
        item.title = title ?: @"Undo Discard";
        *enabled = title != nil;
        return YES;
    }
    if (item.action == @selector(gitClean:)) {
        *enabled = self.currentPath != nil ||
                   ([self gitPanelListHasKeyboard] && [self.gitPanel selectedFileRow] >= 0);
        return YES;
    }
    return NO;
}

@end
