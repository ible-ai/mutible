// LspSharedSuite.mm — `make guitest SUITES=lsp_shared`: windows on folders
// of one git repository (a checkout and its worktree) share one language
// server process (Lsp+Sharing.mm, LspSharedServer.mm, core Lsp::shareKey),
// against the scripted server under the names the app shares
// (build/fakelsp linked as gopls and typescript-language-server).
//
//   - Two windows, on the checkout and on a worktree of it, each with a Go
//     file: one process; the worktree's folder is added to it
//     (workspace/didChangeWorkspaceFolders); each window gets its own
//     file's diagnostics, and the status bar and the popover say it is
//     shared by 2 windows.
//   - A window on an unrelated repository gets a process of its own.
//   - A folder that denied its own tools never reaches a server another
//     folder's yes started: TypeScript in the checkout (allowed) and the
//     worktree (denied) run as two processes.
//   - The window in front first: with the checkout's window in front and
//     just used, the worktree's window's typing waits, and the front
//     window's hover is answered before it reaches the server.
//   - The worktree's window idle: it leaves (its file closed there, its
//     folder removed), the process stays for the other; its next use joins
//     the same process again. Closed: the same.
#import "Harness.h"
#import "ControlServer.h"
#import "EditorController.h"
#import "GitPanel.h"
#import "Lsp.h"
#import "LspServer.h"
#import "LspSharedServer.h"
#include <signal.h>

// The session's own use note (Lsp+Idle.mm), so a check can keep a window
// in use while another goes idle.
@interface LspSession (SharedSuite)
- (void)noteUse;
@end

namespace {

LspSession *Session(EditorController *c) { return [c valueForKey:@"lsp"]; }
CodeTextView *Text(EditorController *c) { return [c valueForKey:@"textView"]; }

MCLspServerInfo *Info(EditorController *c, NSString *key) {
    for (MCLspServerInfo *i in [Session(c) serverInfos])
        if ([i.key isEqualToString:key]) return i;
    return nil;
}

NSDictionary *Diag(NSString *message) {
    return @{@"range": @{@"start": @{@"line": @0, @"character": @0},
                         @"end": @{@"line": @0, @"character": @7}},
             @"severity": @1, @"message": message, @"source": @"fake"};
}

NSDictionary *Publish(NSString *suffix, NSString *message) {
    return @{@"method": @"textDocument/didOpen", @"when": @{@"uriEndsWith": suffix},
             @"notify": @[@{@"method": @"textDocument/publishDiagnostics", @"params": @{
                 @"uri": @"${uri}", @"version": @"${version}",
                 @"diagnostics": @[Diag(message)]}}]};
}

// gopls's stand-in: takes workspace folders; each window's a.go gets an
// error of its own; hover answers.
NSDictionary *GoScript(void) {
    return @{@"name": @"gopls",
             @"capabilities": @{
                 @"textDocumentSync": @{@"openClose": @YES, @"change": @1,
                                        @"save": @{@"includeText": @NO}},
                 @"hoverProvider": @YES, @"definitionProvider": @YES,
                 @"workspace": @{@"workspaceFolders": @{@"supported": @YES,
                                                        @"changeNotifications": @YES}}},
             @"rules": @[Publish(@"/app/a.go", @"checkout problem"),
                         Publish(@"/wt/a.go", @"worktree problem"),
                         Publish(@"/other/a.go", @"other problem"),
                         @{@"method": @"textDocument/hover",
                           @"result": @{@"contents": @"front answer"}}]};
}

NSArray<NSDictionary *> *Received(NSString *method, NSString *suffix) {
    NSMutableArray *out = [NSMutableArray array];
    for (NSDictionary *m in MCGuiFakeLspReceived(@"shared", method)) {
        NSString *uri = m[@"params"][@"textDocument"][@"uri"];
        if (!suffix || [uri hasSuffix:suffix]) [out addObject:m];
    }
    return out;
}

NSString *FirstMessage(EditorController *c) {
    return Text(c).diagnostics.firstObject.message;
}

}  // namespace

MC_GUI_SUITE(lsp_shared) {
    __block EditorController *a = nil, *b = nil, *d = nil;
    __block NSString *goCmd = nil, *tsCmd = nil;
    __block pid_t pid = 0;
    __block double usedAt = 0;
    NSString *dir = [MCGuiScratch() stringByAppendingPathComponent:@"shared"];
    NSString *app = [dir stringByAppendingPathComponent:@"app"];
    NSString *wt = [dir stringByAppendingPathComponent:@"wt"];
    NSString *other = [dir stringByAppendingPathComponent:@"other"];
    NSString *git = MCGitExecutable();
    NSString *G = git ? [NSString stringWithFormat:@"'%@'", git] : @"git";
    NSString *goText = @"package a\n\nfunc A() int { return 1 }\n";

    MCGuiAsync(@"a repository, a worktree of it, and an unrelated repository", 30,
               ^(MCGuiDone done) {
        NSString *line = [NSString stringWithFormat:
            @"set -e; rm -rf '%@'; mkdir -p '%@' '%@'; cd '%@'; %@ init -q -b main; "
             "printf '%@' > a.go; printf 'let x = 1;\\n' > x.ts; %@ add -A; "
             "%@ -c user.name=t -c user.email=t@t commit -qm first; "
             "%@ worktree add -q -b wt '%@'; cd '%@'; %@ init -q -b main; printf '%@' > a.go",
            dir, app, other, app, G, [goText stringByReplacingOccurrencesOfString:@"\n"
                                                                       withString:@"\\n"],
            G, G, G, wt, other, G,
            [goText stringByReplacingOccurrencesOfString:@"\n" withString:@"\\n"]];
        MCGuiRunProcess(@[@"/bin/sh", @"-c", line], nil, ^(int s, NSString *out, NSString *err) {
            GCHECK(s == 0);
            if (s) MCGuiNote(@"git: %@%@", out, err);
            done();
        });
    });
    MCGuiStep(@"the stand-in servers; windows on the checkout and the worktree", ^{
        GCHECK([[NSFileManager defaultManager] fileExistsAtPath:[wt stringByAppendingPathComponent:@"a.go"]]);
        goCmd = MCGuiFakeLsp(@"shared", GoScript(), @"gopls", nil);
        tsCmd = MCGuiFakeLsp(@"sharedts", @{@"name": @"tsfake", @"rules": @[]},
                             @"typescript-language-server", nil);
        MCGuiFakeLspClearLog(@"shared");
        MCGuiSetSettings([NSString stringWithFormat:
            @"lsp.enabled = true\nlsp.go = %@\nlsp.typescript = %@\nlsp.idle-minutes = 0\n",
            goCmd, tsCmd]);
        id<MCControlAppHost> host = (id<MCControlAppHost>)NSApp.delegate;
        a = [host controlOpenWindowAtPath:app];
        b = [host controlOpenWindowAtPath:wt];
        GCHECK(a && b && a != b);
        MCGuiSetKeyWindow(a.window);
        GCHECK([a showFile:[app stringByAppendingPathComponent:@"a.go"]]);
        GCHECK([b showFile:[wt stringByAppendingPathComponent:@"a.go"]]);
    });
    MCGuiWait(@"both windows run gopls and have their file's error", 30, ^BOOL {
        return Info(a, @"go").state == MCLspStateRunning && Info(b, @"go").state == MCLspStateRunning &&
               Text(a).diagnostics.count == 1 && Text(b).diagnostics.count == 1;
    });
    MCGuiStep(@"one process for the two; each window's own diagnostics", ^{
        pid = Info(a, @"go").pid;
        MCGuiNote(@"checkout's gopls %d, worktree's %d", pid, Info(b, @"go").pid);
        GCHECK(pid > 0 && Info(b, @"go").pid == pid);
        GCHECK(MCGuiFakeLspReceived(@"shared", @"initialize").count == 1);
        GCHECK(Info(a, @"go").sharedWindows == 2 && Info(b, @"go").sharedWindows == 2);
        GCHECK([FirstMessage(a) containsString:@"checkout problem"]);
        GCHECK([FirstMessage(b) containsString:@"worktree problem"]);
        // The worktree's folder was added to the server.
        NSArray *folders = MCGuiFakeLspReceived(@"shared", @"workspace/didChangeWorkspaceFolders");
        GCHECK(folders.count == 1);
        NSString *added = [folders.firstObject[@"params"][@"event"][@"added"] firstObject][@"uri"];
        MCGuiNote(@"added %@", added);
        GCHECK([added hasSuffix:@"/shared/wt"]);
        MCGuiNote(@"status: %@", Session(b).statusText);
        GCHECK([Session(b).statusText containsString:@"(shared by 2 windows)"]);
    });

    MCGuiStep(@"a window on an unrelated repository", ^{
        d = [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:other];
        GCHECK(d != nil);
        MCGuiSetKeyWindow(a.window);
        GCHECK([d showFile:[other stringByAppendingPathComponent:@"a.go"]]);
    });
    MCGuiWait(@"it runs gopls with its error", 30, ^BOOL {
        return Info(d, @"go").state == MCLspStateRunning && Text(d).diagnostics.count == 1;
    });
    MCGuiStep(@"a process of its own", ^{
        GCHECK(Info(d, @"go").pid > 0 && Info(d, @"go").pid != pid);
        GCHECK(Info(d, @"go").sharedWindows <= 1);   // alone on it
        GCHECK([FirstMessage(d) containsString:@"other problem"]);
        GCHECK(Info(a, @"go").sharedWindows == 2);
        [d.window close];
    });
    MCGuiWait(@"the unrelated window gone", 10, ^BOOL { return ![MCGuiControllers() containsObject:d]; });

    MCGuiStep(@"the checkout allows its tools, the worktree does not; a .ts file in each", ^{
        d = nil;
        MCSetFolderToolsConsent(app, YES);
        MCSetFolderToolsConsent(wt, NO);
        GCHECK([a showFile:[app stringByAppendingPathComponent:@"x.ts"]]);
        GCHECK([b showFile:[wt stringByAppendingPathComponent:@"x.ts"]]);
    });
    MCGuiWait(@"both run the TypeScript stand-in", 30, ^BOOL {
        return Info(a, @"typescript").state == MCLspStateRunning &&
               Info(b, @"typescript").state == MCLspStateRunning;
    });
    MCGuiStep(@"two processes: the worktree's files never reach the checkout's", ^{
        const pid_t pa = Info(a, @"typescript").pid, pb = Info(b, @"typescript").pid;
        MCGuiNote(@"TypeScript: checkout %d, worktree %d", pa, pb);
        GCHECK(pa > 0 && pb > 0 && pa != pb);
        GCHECK(Info(a, @"typescript").sharedWindows <= 1 && Info(b, @"typescript").sharedWindows <= 1);
        for (MCLspSharedServer *s in [MCLspSharedServer all])
            if ([s.server.key isEqualToString:@"typescript"]) GCHECK(s.memberCount == 1);
        GCHECK([a showFile:[app stringByAppendingPathComponent:@"a.go"]]);
        GCHECK([b showFile:[wt stringByAppendingPathComponent:@"a.go"]]);
    });

    MCGuiStep(@"the checkout's window in front and used; the worktree's types; the front asks", ^{
        MCGuiSetKeyWindow(a.window);
        MCGuiFakeLspClearLog(@"shared");
        [Session(a) noteUse];
        usedAt = MCGuiNowMs();
        // A space: nothing that opens the completion list or the signature
        // hint, whose requests would send the edit at once.
        NSTextView *tv = Text(b);
        [tv setSelectedRange:NSMakeRange(tv.string.length, 0)];
        [tv insertText:@" " replacementRange:tv.selectedRange];
        [Text(a) setSelectedRange:NSMakeRange(16, 0)];   // on "A"
        [Session(a) showHoverInfo];
    });
    MCGuiWait(@"the front window's hover is answered", 10, ^BOOL {
        return [Session(a).lastHoverText containsString:@"front answer"];
    });
    MCGuiStep(@"before the worktree's change reached the server", ^{
        NSArray *log = MCGuiFakeLspReceived(@"shared", nil);
        NSInteger hover = -1, change = -1;
        for (NSUInteger i = 0; i < log.count; i++) {
            NSString *method = log[i][@"method"];
            NSString *uri = log[i][@"params"][@"textDocument"][@"uri"];
            if (hover < 0 && [method isEqual:@"textDocument/hover"]) hover = (NSInteger)i;
            if (change < 0 && [method isEqual:@"textDocument/didChange"] && [uri hasSuffix:@"/wt/a.go"])
                change = (NSInteger)i;
        }
        MCGuiNote(@"hover at %ld, the worktree's change at %ld", (long)hover, (long)change);
        GCHECK(hover >= 0);
        GCHECK(change < 0 || change > hover);
    });
    MCGuiWait(@"the worktree's change follows once the front is quiet", 30, ^BOOL {
        return Received(@"textDocument/didChange", @"/wt/a.go").count > 0;
    });
    MCGuiStep(@"not before the front window's quiet", ^{
        const double after = MCGuiNowMs() - usedAt;
        MCGuiNote(@"the worktree's change went %.0f ms after the front window's use", after);
        GCHECK(after >= 1500);
    });

    MCGuiStep(@"the worktree's window goes idle while the checkout's is used", ^{
        MCGuiFakeLspClearLog(@"shared");
        [Session(a) noteUse];   // just used: only the other is idle
        MCGuiSetSettings([NSString stringWithFormat:
            @"lsp.enabled = true\nlsp.go = %@\nlsp.typescript = %@\nlsp.idle-minutes = 0.03\n",
            goCmd, tsCmd]);
    });
    MCGuiWait(@"the worktree's gopls is paused", 30, ^BOOL {
        [Session(a) noteUse];   // the checkout's window stays in use
        return Info(b, @"go").state == MCLspStatePaused;
    });
    MCGuiStep(@"it left; the process stays for the checkout's window", ^{
        [Session(a) noteUse];
        GCHECK(kill(pid, 0) == 0);
        GCHECK(Info(a, @"go").state == MCLspStateRunning && Info(a, @"go").pid == pid);
        GCHECK(Info(a, @"go").sharedWindows == 1);
        GCHECK(Received(@"textDocument/didClose", @"/wt/a.go").count == 1);
        NSArray *folders = MCGuiFakeLspReceived(@"shared", @"workspace/didChangeWorkspaceFolders");
        GCHECK(folders.count == 1);
        NSString *removed = [folders.firstObject[@"params"][@"event"][@"removed"] firstObject][@"uri"];
        GCHECK([removed hasSuffix:@"/shared/wt"]);
        // Its problems are kept, as last checked.
        GCHECK(Text(b).diagnostics.count == 1);
        MCGuiSetSettings([NSString stringWithFormat:
            @"lsp.enabled = true\nlsp.go = %@\nlsp.typescript = %@\nlsp.idle-minutes = 0\n",
            goCmd, tsCmd]);
        [Session(b) goToDefinition];   // its next use
    });
    MCGuiWait(@"the worktree's window is back on gopls", 30, ^BOOL {
        return Info(b, @"go").state == MCLspStateRunning && Received(@"textDocument/didOpen", @"/wt/a.go").count == 1;
    });
    MCGuiStep(@"the same process again", ^{
        GCHECK(Info(b, @"go").pid == pid);
        GCHECK(Info(a, @"go").sharedWindows == 2);
        GCHECK(MCGuiFakeLspReceived(@"shared", @"initialize").count == 0);
        [b.window close];
    });
    MCGuiWait(@"the worktree's window gone", 10, ^BOOL { return ![MCGuiControllers() containsObject:b]; });
    MCGuiStep(@"closed: the process stays for the checkout's window", ^{
        b = nil;
        GCHECK(kill(pid, 0) == 0);
        GCHECK(Info(a, @"go").state == MCLspStateRunning && Info(a, @"go").pid == pid);
        GCHECK(Info(a, @"go").sharedWindows == 1);
        GCHECK(![Session(a).statusText containsString:@"shared"]);
        [a.window close];
    });
    MCGuiWait(@"the last window gone", 10, ^BOOL { return ![MCGuiControllers() containsObject:a]; });
    MCGuiWait(@"and with it the process", 10, ^BOOL { return kill(pid, 0) != 0; });
    MCGuiStep(@"tidy up", ^{
        a = nil;
        MCGuiSetKeyWindow(nil);
        MCGuiSetSettings(@"lsp.enabled = false\n");
        MCForgetFolderToolsConsent(app);
        MCForgetFolderToolsConsent(wt);
        GCHECK([MCLspSharedServer all].count == 0);
        [[NSFileManager defaultManager] removeItemAtPath:dir error:nil];
    });
}
