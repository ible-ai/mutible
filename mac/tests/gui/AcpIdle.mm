// AcpIdle.mm — the `acp` suite's steps for the Antigravity Conversation
// pane's idle stop and its own width (ConversationSession.h,
// EditorController+Conversation.mm), called from AcpSuite.mm: a window of
// its own, its agent the stand-in under a name that is not agy.
//
// The idle stop with agent.conversation-idle-minutes at a few seconds: not
// during a turn, not while a permission request waits, not while a message
// is being written in the box, not with the setting at 0; then stopped,
// said calmly in the status line with the conversation still on show, its
// process gone (by its recorded pid), and the next message starting the
// agent again and going on with the conversation (session/resume).
//
// The width: the pane's share beside the editor apart from the browser's,
// each kept through switching between them, Maximize Pane and its end, and
// the window's record, brought back.
#import "Harness.h"
#import "AppSettings.h"
#import "ControlServer.h"
#import "ConversationAsk.h"
#import "ConversationPane.h"
#import "ConversationSession.h"
#import "ConversationTranscript.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "Lsp.h"   // MCDiagnosticColor

#include "AcpPane.h"

#include <signal.h>

@protocol AcpIdleWindowOpener
- (EditorController *)openWindowAtPath:(NSString *)path restoring:(NSString *)record;
@end
@interface EditorController (AcpIdleWindowRecord)
- (TabSessions::Window)windowRecordNow;   // +Persistence's
@end

void AcpIdleSteps(NSString *dir, NSString *live, NSString *command);

void AcpIdleSteps(NSString *dir, NSString *live, NSString *command) {
    NSString *folder = [dir stringByAppendingPathComponent:@"idle"];
    __block EditorController *w = nil;
    __block MCConversationPane *pane = nil;
    __block pid_t pid = 0;
    __block NSUInteger from = 0;
    __block CGFloat browserShare = 0;
    __block NSString *before = nil;   // the conversation as it was shown before the stop
    // A few seconds: long enough for a step to act before it ends.
    NSString *const kShort = @"0.04";   // 2.4 s
    const NSTimeInterval kPastShort = 6;   // well past it, for the checks that it did not stop

    void (^Idle)(NSString *) = ^(NSString *minutes) {
        MCGuiSetSettings([NSString stringWithFormat:
            @"lsp.enabled = false\nagent.harness = antigravity\nagent.command = %@\n"
            @"agent.conversation-idle-minutes = %@\n", command, minutes]);
    };
    const Acp::Pane &(^Model)(void) = ^const Acp::Pane &{ return w.conversationSession.model; };
    BOOL (^Ready)(void) = ^BOOL {
        return w.conversationSession.processRunning && Model().state() == Acp::Pane::State::Ready &&
               Model().canSubmit();
    };
    NSString *(^Shown)(void) = ^NSString * {
        [pane redraw];
        return pane.transcript.string ?: @"";
    };
    // What the agent was asked since `from`: "initialize resume prompt".
    NSString *(^Asked)(void) = ^NSString * {
        NSMutableArray *out = [NSMutableArray array];
        NSString *log = [NSString stringWithContentsOfFile:[live stringByAppendingPathComponent:@"live.jsonl"]
                                                  encoding:NSUTF8StringEncoding error:nil];
        NSArray<NSString *> *lines = [log componentsSeparatedByString:@"\n"];
        for (NSUInteger i = from; i < lines.count; i++) {
            NSData *d = [lines[i] dataUsingEncoding:NSUTF8StringEncoding];
            NSDictionary *m = d.length ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
            NSString *method = m[@"method"];
            if (method) [out addObject:[method stringByReplacingOccurrencesOfString:@"session/" withString:@""]];
        }
        return [out componentsJoinedByString:@" "];
    };
    void (^Mark)(void) = ^{
        NSString *log = [NSString stringWithContentsOfFile:[live stringByAppendingPathComponent:@"live.jsonl"]
                                                  encoding:NSUTF8StringEncoding error:nil];
        from = [log componentsSeparatedByString:@"\n"].count - 1;
    };
    BOOL (^Alive)(pid_t) = ^BOOL(pid_t p) { return p > 0 && kill(p, 0) == 0; };
    void (^Send)(NSString *) = ^(NSString *text) {
        [pane focusComposer];
        pane.composer.string = text;
        [pane sendPressed:nil];
    };
    void (^Type)(NSString *) = ^(NSString *text) {
        pane.composer.string = text;
        [NSNotificationCenter.defaultCenter postNotificationName:NSTextDidChangeNotification
                                                          object:pane.composer];
    };
    // The agent that was running at the step's start runs still.
    void (^StillRuns)(NSString *) = ^(NSString *why) {
        MCGuiNote(@"%@: pid %d, running %d, status “%@”", why, w.conversationSession.pid,
                  w.conversationSession.processRunning, pane.statusLabel.stringValue);
        GCHECK(w.conversationSession.processRunning && w.conversationSession.pid == pid && Alive(pid));
    };

    MCGuiStep(@"idle stop: a window with the pane, the setting at 0 while it is set up", ^{
        [[NSFileManager defaultManager] createDirectoryAtPath:folder withIntermediateDirectories:YES
                                                   attributes:nil error:nil];
        MCGuiWriteFile([folder stringByAppendingPathComponent:@"a.py"], @"print(1)\n");
        Idle(@"0");
        GCHECK([AppSettings shared].settings.conversationIdleMinutes() == 0);
        w = [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:folder];
        GCHECK(w != nil);
        MCGuiSetKeyWindow(w.window);
        [w openFileAtPath:[folder stringByAppendingPathComponent:@"a.py"]];
        [w toggleConversation:nil];
        pane = w.conversationPane;
        GCHECK(pane != nil);
    });
    MCGuiWait(@"its agent is ready", 30, ^BOOL { return Ready(); });

    // ---- never during a turn
    MCGuiStep(@"a turn that runs until it is stopped, then a few seconds' setting", ^{
        pid = w.conversationSession.pid;
        Send(@"hang");
        GCHECK(Model().turnRunning());
        Idle(kShort);
    });
    MCGuiWait(@"the turn's first words", 15, ^BOOL { return [Shown() containsString:@"Working on it"]; });
    MCGuiStep(@"well past the minutes: the turn runs on", ^{
        MCGuiPause(kPastShort);   // a negative check: nothing may stop it meanwhile
        StillRuns(@"during a turn");
        GCHECK(Model().turnRunning());
        Idle(@"0");
        [w.conversationSession cancel];
    });
    MCGuiWait(@"the turn is stopped", 15, ^BOOL { return Ready(); });

    // ---- never while a permission request waits
    MCGuiStep(@"a permission request waits", ^{
        NSArray *ask = @[@{@"toolCall": @{@"name": @"run_command", @"kind": @"execute",
                                          @"title": @"ls", @"rawInput": @{@"CommandLine": @"ls"}}}];
        [[NSJSONSerialization dataWithJSONObject:ask options:0 error:nil]
            writeToFile:[live stringByAppendingPathComponent:@"ask.json"] atomically:YES];
        GCHECK([w.conversationSession submit:@"ask"]);
    });
    MCGuiWait(@"its request", 15, ^BOOL { return Model().asksWaiting() == 1; });
    MCGuiStep(@"well past the minutes: the request still waits, and its agent", ^{
        Idle(kShort);
        MCGuiPause(kPastShort);   // a negative check
        StillRuns(@"a request waiting");
        GCHECK(Model().asksWaiting() == 1);
        Idle(@"0");
        GCHECK([w.conversationSession answer:Model().askId() option:"allow" reason:@""]);
        [[NSFileManager defaultManager] removeItemAtPath:[live stringByAppendingPathComponent:@"ask.json"]
                                                   error:nil];
    });
    MCGuiWait(@"the turn ends", 15, ^BOOL { return Ready() && Model().asksWaiting() == 0; });

    // ---- never while a message is being written
    MCGuiStep(@"a message being written, not sent", ^{
        [pane focusComposer];
        Type(@"half a thought");
        GCHECK([pane hasDraft]);
        Idle(kShort);
        MCGuiPause(kPastShort);   // a negative check
        StillRuns(@"a draft in the box");
        Type(@"");
        GCHECK(![pane hasDraft]);
        // ---- nor with the setting at 0
        Idle(@"0");
        MCGuiPause(kPastShort);   // a negative check: 0 is never
        StillRuns(@"the setting at 0");
        before = Shown();
        Mark();
        Idle(kShort);
    });

    // ---- stopped, said, and going on
    MCGuiWait(@"stopped for having nothing to do", 30, ^BOOL {
        return !w.conversationSession.processRunning;
    });
    MCGuiStep(@"said calmly, the conversation on show, its process gone", ^{
        Idle(@"0");
        [pane redraw];
        MCGuiNote(@"status: %@", pane.statusLabel.stringValue);
        MCGuiSnapshot(pane, @"acp_idle_resting");
        GCHECK(Model().state() == Acp::Pane::State::Resting);
        GCHECK_EQ_STR(pane.statusLabel.stringValue,
                      @"Antigravity was stopped after 2 seconds with nothing to do, to save memory. Your "
                      @"next message starts it again, and the conversation goes on.");
        GCHECK(!pane.statusLabel.hidden && ![pane.statusLabel.textColor isEqual:MCDiagnosticColor(1)]);
        // The conversation as it was, nothing added to it.
        GCHECK([Shown() containsString:@"hang"] && [Shown() containsString:@"Working on it"]);
        GCHECK_EQ_STR(Shown(), before);
        GCHECK_EQ_STR(Asked(), @"");   // nothing asked of it: its input was closed
        GCHECK(!Alive(pid));
        GCHECK_EQ_STR(pane.sendButton.title, @"Send");
        Send(@"and now?");
    });
    MCGuiWait(@"started again, and the reply", 30, ^BOOL {
        return Ready() && [Shown() containsString:@"and now?"] &&
               [[Shown() componentsSeparatedByString:@"Done."] count] >= 2;
    });
    MCGuiStep(@"the same conversation, resumed in a new process", ^{
        MCGuiNote(@"asked: %@; shown: %@", Asked(), Shown());
        GCHECK_EQ_STR(Asked(), @"initialize resume prompt");
        GCHECK(w.conversationSession.pid != pid && Alive(w.conversationSession.pid));
        GCHECK([Shown() rangeOfString:@"hang"].location < [Shown() rangeOfString:@"and now?"].location);
        GCHECK_EQ_STR(pane.statusLabel.stringValue, @"");
    });

    // ---- the pane's own width
    MCGuiStep(@"the pane's width, apart from the browser's", ^{
        [w relayoutRightArea];
        const CGFloat W = NSWidth(w.rightArea.bounds);
        browserShare = w.browserFraction;
        GCHECK([w conversationShown] && W > 500);   // 0.3 of it over the 150 points a side keeps
        [w browserBarDraggedTo:round(W * 0.7)];
        MCGuiNote(@"W %.0f, pane %@, conversation %.3f, browser %.3f", W, NSStringFromRect(pane.frame),
                  [w conversationFraction], w.browserFraction);
        GCHECK(fabs([w conversationFraction] - 0.3) < 0.01 && w.browserFraction == browserShare);
        GCHECK(fabs(NSWidth(pane.frame) - round(W * 0.3)) <= 1);
        // The browser in its place, at its own width; a drag moves only its.
        [w toggleBrowser:nil];
        GCHECK(w.browserVisible && ![w conversationShown] && pane.hidden);
        GCHECK(fabs(NSWidth(w.browser.frame) - round(W * browserShare)) <= 1);
        [w browserBarDraggedTo:round(W * 0.4)];
        GCHECK(fabs(w.browserFraction - 0.6) < 0.01 && fabs([w conversationFraction] - 0.3) < 0.01);
        GCHECK(fabs(NSWidth(w.browser.frame) - round(W * 0.6)) <= 1);
        // The browser goes: the pane is back at its own.
        [w toggleBrowser:nil];
        GCHECK(!w.browserVisible && [w conversationShown] && !pane.hidden);
        GCHECK(fabs(NSWidth(pane.frame) - round(W * 0.3)) <= 1);
        // Maximize Pane, and back.
        [pane focusComposer];
        [w toggleMaximizedPane:nil];
        MCGuiNote(@"maximized: %@", NSStringFromRect(pane.frame));
        GCHECK(fabs(NSWidth(pane.frame) - W) <= 1);
        [w toggleMaximizedPane:nil];
        GCHECK(fabs(NSWidth(pane.frame) - round(W * 0.3)) <= 1);
        GCHECK(fabs(w.browserFraction - 0.6) < 0.01 && fabs([w conversationFraction] - 0.3) < 0.01);
        // The browser shown over it after Maximize Pane is still at its own.
        [w toggleBrowser:nil];
        GCHECK(fabs(NSWidth(w.browser.frame) - round(W * 0.6)) <= 1);
        [w toggleBrowser:nil];
        GCHECK(fabs(NSWidth(pane.frame) - round(W * 0.3)) <= 1);
    });
    MCGuiStep(@"kept with the window, and brought back", ^{
        const TabSessions::Window record = [w windowRecordNow];
        MCGuiNote(@"recorded: %.3f", record.tabs.conversation.fraction);
        GCHECK(fabs(record.tabs.conversation.fraction - 0.3) < 0.01 && record.tabs.conversation.shown);
        NSString *text = @(TabSessions::encodeWindows({record}).c_str());
        const pid_t last = w.conversationSession.pid;
        MCGuiSetKeyWindow(nil);
        [w.window close];
        GCHECK(last > 0);
        pid = last;
        w = [(id<AcpIdleWindowOpener>)NSApp.delegate openWindowAtPath:folder restoring:text];
        MCGuiSetKeyWindow(w.window);
        pane = w.conversationPane;
        [w relayoutRightArea];
        const CGFloat W = NSWidth(w.rightArea.bounds);
        MCGuiNote(@"back: W %.0f, pane %@, %.3f", W, NSStringFromRect(pane.frame), [w conversationFraction]);
        GCHECK(pane && !pane.hidden && fabs([w conversationFraction] - 0.3) < 0.01);
        GCHECK(fabs(NSWidth(pane.frame) - round(W * 0.3)) <= 1);
    });
    MCGuiWait(@"the closed window's agent ends", 15, ^BOOL { return !Alive(pid); });
    MCGuiStep(@"closed", ^{
        [w.window close];
        w = nil;
        pane = nil;
        MCGuiSetKeyWindow(nil);
        MCGuiSetSettings([NSString stringWithFormat:
            @"lsp.enabled = false\nagent.harness = antigravity\nagent.command = %@\n", command]);
    });
}
