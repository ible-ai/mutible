// LspIdleSuite.mm — `make guitest SUITES=lsp_idle`: a window's language
// servers stop once it has gone unused for lsp.idle-minutes and start
// again, with its files, on its next use (Lsp+Idle.mm, core
// Lsp::idleVerdict), against the scripted server (lsp.go). The minutes are
// shortened through the setting itself, which takes fractions (0.03 is
// 1.8 seconds).
//
//   - Two Go files in tabs, the server publishing two errors for the one on
//     show; a request (Go to Definition) is the window's last use.
//   - About 1.8 seconds later the server is paused: its process is gone, its
//     card and the status bar say "paused while the window is idle" (not
//     "not installed" or "crashed"), and the two errors are still marked,
//     counted ("... when last checked") and listed in Problems.
//   - The background tab's file changing on disk (an agent writing it) does
//     not wake it.
//   - The next use (Go to Definition again) starts it: the request reaches
//     the new server, both tabs are opened on it again (the background one
//     with the disk's new text), and its fresh diagnostics take the kept
//     ones' place, never beside them.
//   - A request still unanswered keeps it running past the idle time; it
//     stops once the answer is in.
//
// The idle time is 0 (never) from the second use to the hover, so the
// status line read once that request's flash ends is the running server's.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"   // closeTab:prompt:
#import "Lsp.h"
#include <signal.h>

namespace {

LspSession *Session(EditorController *c) { return [c valueForKey:@"lsp"]; }
CodeTextView *Text(EditorController *c) { return [c valueForKey:@"textView"]; }

MCLspServerInfo *GoInfo(EditorController *c) {
    for (MCLspServerInfo *i in [Session(c) serverInfos])
        if ([i.key isEqualToString:@"go"]) return i;
    return nil;
}

NSDictionary *Diag(int line, int c0, int c1, int severity, NSString *message) {
    return @{@"range": @{@"start": @{@"line": @(line), @"character": @(c0)},
                         @"end": @{@"line": @(line), @"character": @(c1)}},
             @"severity": @(severity), @"message": message, @"source": @"fake"};
}

// The script: a.go has `errors`, b.go none; hover answers after `hoverMs`.
NSDictionary *Script(NSArray *errors, int hoverMs) {
    NSMutableArray *rules = [NSMutableArray arrayWithArray:@[
        @{@"method": @"textDocument/didOpen", @"when": @{@"uriEndsWith": @"a.go"},
          @"notify": @[@{@"method": @"textDocument/publishDiagnostics", @"params": @{
              @"uri": @"${uri}", @"version": @"${version}", @"diagnostics": errors}}]},
        @{@"method": @"textDocument/didOpen", @"when": @{@"uriEndsWith": @"b.go"},
          @"notify": @[@{@"method": @"textDocument/publishDiagnostics", @"params": @{
              @"uri": @"${uri}", @"version": @"${version}", @"diagnostics": @[]}}]},
    ]];
    if (hoverMs > 0)
        [rules addObject:@{@"method": @"textDocument/hover", @"delayMs": @(hoverMs),
                           @"result": @{@"contents": @"slow"}}];
    return @{@"name": @"fakelsp", @"rules": rules};
}

NSArray *Opened(NSString *name) {
    NSMutableArray *out = [NSMutableArray array];
    for (NSDictionary *m in MCGuiFakeLspReceived(@"idle", @"textDocument/didOpen"))
        if ([m[@"params"][@"textDocument"][@"uri"] hasSuffix:name])
            [out addObject:m[@"params"][@"textDocument"][@"text"] ?: @""];
    return out;
}

NSString *IdleSettings(NSString *cmd, NSString *minutes) {
    return [NSString stringWithFormat:@"lsp.enabled = true\nlsp.go = %@\nlsp.idle-minutes = %@\n",
                                      cmd, minutes];
}

}  // namespace

MC_GUI_SUITE(lsp_idle) {
    __block EditorController *c = nil;
    __block NSString *cmd = nil;
    __block pid_t pid = 0;
    __block double usedAt = 0;
    NSString *a = MCGuiProjectFile(@"idle/a.go");
    NSString *b = MCGuiProjectFile(@"idle/b.go");
    NSArray *twoErrors = @[Diag(0, 0, 7, 1, @"first problem"), Diag(2, 5, 9, 1, @"second problem")];

    MCGuiStep(@"two Go files in tabs, the stand-in server, never idle yet", ^{
        c = MCGuiController();
        MCGuiWriteFile(a, @"package a\n\nfunc A() int { return 1 }\n");
        MCGuiWriteFile(b, @"package a\n\nfunc B() int { return 2 }\n");
        cmd = MCGuiFakeLsp(@"idle", Script(twoErrors, 0), nil, nil);
        MCGuiFakeLspClearLog(@"idle");
        MCGuiSetSettings(IdleSettings(cmd, @"0"));
        GCHECK([c showFile:b]);
        GCHECK([c showFile:a]);
    });
    MCGuiWait(@"a.go's two errors are marked and counted", 30, ^BOOL {
        return Text(c).diagnostics.count == 2 && Session(c).problemErrors == 2 &&
               GoInfo(c).state == MCLspStateRunning && Opened(@"/b.go").count == 1;
    });
    MCGuiStep(@"lsp.idle-minutes = 0.03, then a request: the window's last use", ^{
        pid = GoInfo(c).pid;
        GCHECK(pid > 0);
        MCGuiSetSettings(IdleSettings(cmd, @"0.03"));
        [Session(c) goToDefinition];
        usedAt = MCGuiNowMs();
        GCHECK(Session(c).hasServer);
    });
    MCGuiWait(@"the server is paused", 20, ^BOOL {
        return GoInfo(c).state == MCLspStatePaused;
    });
    MCGuiStep(@"paused, not crashed: its problems are still shown", ^{
        const double after = MCGuiNowMs() - usedAt;
        MCGuiNote(@"paused %.0f ms after the last use", after);
        GCHECK(after >= 1500);   // not before the idle time (1.8 s)
        GCHECK(!Session(c).hasServer);
        MCLspServerInfo *info = GoInfo(c);
        GCHECK_EQ_STR(info.stateText, @"paused while the window is idle");
        GCHECK([info.message containsString:@"lsp.idle-minutes"]);
        GCHECK(info.pid == 0);
        GCHECK(Text(c).diagnostics.count == 2);
        GCHECK(Session(c).problemErrors == 2);
        MCGuiFakeLspClearLog(@"idle");
    });
    // The request's own answer ("No definition found": the script has no
    // definition rule) holds the status line for its 3 seconds, longer than
    // the idle time; the paused line shows once it ends.
    MCGuiWait(@"the request's flash ends", 10, ^BOOL {
        return [Session(c).statusText hasSuffix:@" errors when last checked"];
    });
    MCGuiStep(@"the status line says paused, with the kept count", ^{
        MCGuiNote(@"status: %@", Session(c).statusText);
        GCHECK([Session(c).statusText
            hasSuffix:@" paused while the window is idle: 2 errors when last checked"]);
    });
    MCGuiWait(@"its process has ended", 10, ^BOOL { return kill(pid, 0) != 0; });
    MCGuiStep(@"an agent rewrites the background tab's file", ^{
        MCGuiWriteFile(b, @"package a\n\nfunc B() int { return 3 } // rewritten\n");
    });
    MCGuiWait(@"its tab follows the disk", 20, ^BOOL {
        NSString *text = Session(c).bufferText ? Session(c).bufferText(b) : nil;
        return [text containsString:@"// rewritten"];
    });
    // A negative check: what the editor does a moment after a tab follows
    // the disk (the servers' sync, deferred requests) must not start it.
    MCGuiPause(1.0);
    MCGuiStep(@"still paused; then the next use, with a script for a fresh run", ^{
        GCHECK(GoInfo(c).state == MCLspStatePaused && !Session(c).hasServer);
        GCHECK(MCGuiFakeLspReceived(@"idle", @"initialize").count == 0);
        // The fresh run finds one error: the kept two must give way to it.
        MCGuiFakeLsp(@"idle", Script(@[Diag(0, 0, 7, 1, @"fresh problem")], 0), nil, nil);
        [Session(c) goToDefinition];
        GCHECK(Session(c).hasServer);   // started before the request was routed
        // Never idle again until the hover below: this request's answer
        // holds the status line for 3 seconds, past the idle time (1.8 s),
        // and the line read once it ends must be the running server's.
        MCGuiSetSettings(IdleSettings(cmd, @"0"));
    });
    MCGuiWait(@"running again, both tabs open on it, the fresh error in place of the kept", 30,
              ^BOOL {
        return GoInfo(c).state == MCLspStateRunning && Opened(@"/a.go").count == 1 &&
               Opened(@"/b.go").count == 1 && Session(c).problemErrors == 1 &&
               Text(c).diagnostics.count == 1;
    });
    MCGuiStep(@"the request reached the new server; the tab has the disk's text", ^{
        GCHECK(MCGuiFakeLspReceived(@"idle", @"initialize").count == 1);
        GCHECK(MCGuiFakeLspReceived(@"idle", @"textDocument/definition").count >= 1);
        GCHECK([Opened(@"/b.go").firstObject containsString:@"// rewritten"]);
        GCHECK_EQ_STR(Text(c).diagnostics.firstObject.message, @"Error: fresh problem (fake)");
    });
    MCGuiWait(@"the second request's flash ends", 10, ^BOOL {
        return [Session(c).statusText hasSuffix:@" error"];
    });
    MCGuiStep(@"the status line counts the fresh error, no longer paused", ^{
        MCGuiNote(@"status: %@", Session(c).statusText);
        GCHECK([Session(c).statusText hasSuffix:@": 1 error"]);
        GCHECK(![Session(c).statusText containsString:@"paused"]);
    });
    MCGuiStep(@"a hover the server answers after 4 seconds, idle again at 1.8 s", ^{
        GCHECK(GoInfo(c).state == MCLspStateRunning);
        MCGuiFakeLsp(@"idle", Script(@[Diag(0, 0, 7, 1, @"fresh problem")], 4000), nil, nil);
        [Text(c) setSelectedRange:NSMakeRange(14, 0)];
        [Session(c) showHoverInfo];
        usedAt = MCGuiNowMs();
        // After the hover, its use the window's last: the idle time counts
        // from it, not from the request seconds ago.
        MCGuiSetSettings(IdleSettings(cmd, @"0.03"));
    });
    // A negative check: past the idle time (1.8 s) with the hover still
    // unanswered, the server must not have stopped.
    MCGuiPause(3.0);
    MCGuiStep(@"still running while the request waits", ^{
        GCHECK(GoInfo(c).state == MCLspStateRunning && Session(c).hasServer);
    });
    MCGuiWait(@"paused once the answer is in", 20, ^BOOL {
        return GoInfo(c).state == MCLspStatePaused;
    });
    MCGuiStep(@"not before the answer", ^{
        const double after = MCGuiNowMs() - usedAt;
        MCGuiNote(@"paused %.0f ms after the hover was asked", after);
        GCHECK(after >= 3500);
    });
    MCGuiStep(@"tidy up", ^{
        MCGuiSetSettings(@"lsp.enabled = false\n");
        for (NSString *p in @[a, b]) {
            GCHECK([c showFile:p]);
            GCHECK([c closeTab:[c valueForKey:@"activeTab"] prompt:NO]);
        }
        [[NSFileManager defaultManager] removeItemAtPath:MCGuiProjectFile(@"idle") error:nil];
    });
    MCGuiWait(@"the servers are gone", 10, ^BOOL { return !Session(c).hasServer; });
}
