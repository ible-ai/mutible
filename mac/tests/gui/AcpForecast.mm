// AcpForecast.mm — the `acp` suite's steps for the Antigravity Conversation
// pane's up-front warning (AntigravityGrants.h, Acp::Pane::setGrants,
// AntigravitySettingsWatch.h), called from AcpSuite.mm: windows of their
// own, the agent the stand-in under a name that is not agy, offering agy
// 1.6.1's modes.
//
// The harness's TMPDIR is its scratch world's t/ (Harness.mm), and the
// stand-in is started with it, so its temp grant is that folder: a folder
// made under $TMPDIR is in the grant (not under NSTemporaryDirectory(),
// which is the user's own /var/folders/.../T whatever TMPDIR says), and one
// under the
// suite's own folder (the scratch root's acp/, beside t/, not under it) is
// not. So: Default marked before any message in a folder under t/, with
// the reason in the button's tooltip and in its menu item's; not marked in
// the suite's folder; marked there once agent.antigravity-home's
// antigravity-cli/settings.json (a scratch folder, made by the step: never
// ~/.gemini) allows writing in it, the rule in the tooltip; unmarked when
// the file is written in place without the rule, marked again when it is
// replaced by a rename, and unmarked when it is deleted. Last, an edit
// that completes unasked on a file under t/, outside the folder, in one of
// the pane's own turns, marks the mode as seen and says so.
#import "Harness.h"
#import "AcpProcess.h"
#import "AntigravitySettingsWatch.h"
#import "AppSettings.h"
#import "ControlServer.h"
#import "ConversationModes.h"
#import "ConversationPane.h"
#import "ConversationSession.h"
#import "ConversationTranscript.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "Lsp.h"   // MCDiagnosticColor

#include "AcpPane.h"

#include <limits.h>
#include <signal.h>
#include <stdlib.h>

void AcpForecastSteps(NSString *dir, NSString *live, NSString *command);

void AcpForecastSteps(NSString *dir, NSString *live, NSString *command) {
    // TMPDIR, as the agent is given it; never NSTemporaryDirectory(), which
    // is the user's own per-user folder whatever TMPDIR says.
    NSString *tempRoot = [@(getenv("TMPDIR") ?: "/tmp") stringByAppendingPathComponent:@"acp-forecast"];
    NSString *tempFolder = [tempRoot stringByAppendingPathComponent:@"work"];
    NSString *plainFolder = [dir stringByAppendingPathComponent:@"forecast"];
    NSString *home = [dir stringByAppendingPathComponent:@"corp home"];
    NSString *cli = [home stringByAppendingPathComponent:@"antigravity-cli"];
    NSString *settings = [cli stringByAppendingPathComponent:@"settings.json"];
    __block EditorController *w = nil;
    __block MCConversationPane *pane = nil;
    __block pid_t pid = 0;
    __block NSString *rule = nil;

    const Acp::Pane &(^Model)(void) = ^const Acp::Pane &{ return w.conversationSession.model; };
    BOOL (^Ready)(void) = ^BOOL {
        return w.conversationSession.processRunning && Model().state() == Acp::Pane::State::Ready &&
               Model().canSubmit() && !Model().switching() && pane.modesView.buttons.count > 0;
    };
    NSButton *(^ModeButton)(void) = ^NSButton * {
        [pane redraw];
        return pane.modesView.buttons.firstObject;
    };
    BOOL (^StandsOut)(void) = ^BOOL {
        NSButton *b = ModeButton();
        return b.image != nil && [b.contentTintColor isEqual:MCDiagnosticColor(2)];
    };
    NSString *(^Tip)(void) = ^NSString * { return ModeButton().toolTip ?: @""; };
    NSString *(^Shown)(void) = ^NSString * {
        [pane redraw];
        return pane.transcript.string ?: @"";
    };
    void (^OpenOn)(NSString *) = ^(NSString *folder) {
        w = [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:folder];
        GCHECK(w != nil);
        MCGuiSetKeyWindow(w.window);
        [w toggleConversation:nil];
        pane = w.conversationPane;
        GCHECK(pane != nil);
    };
    void (^Close)(void) = ^{
        pid = w.conversationSession.pid;
        [w.window close];
        w = nil;
        pane = nil;
        MCGuiSetKeyWindow(nil);
    };
    void (^Write)(NSString *, BOOL) = ^(NSString *text, BOOL atomically) {
        [[NSFileManager defaultManager] createDirectoryAtPath:cli withIntermediateDirectories:YES
                                                   attributes:nil error:nil];
        GCHECK([text writeToFile:settings atomically:atomically encoding:NSUTF8StringEncoding error:nil]);
    };
    NSString *const kTemp =
        @"This folder is inside the temporary folder, where Antigravity writes without asking.";

    MCGuiStep(@"forecast: a window on a folder in the agent's temp folder (the harness's TMPDIR)", ^{
        for (NSString *f in @[tempFolder, plainFolder])
            [[NSFileManager defaultManager] createDirectoryAtPath:f withIntermediateDirectories:YES
                                                       attributes:nil error:nil];
        [[NSFileManager defaultManager] removeItemAtPath:home error:nil];
        MCGuiSetSettings([NSString stringWithFormat:
            @"lsp.enabled = false\nagent.harness = antigravity\nagent.command = %@\n"
            @"agent.antigravity-home = %@\n", command, home]);
        GCHECK_EQ_STR([MCAntigravitySettingsWatch shared].path, settings);
        // agy 1.6.1's own answer to session/new: its four modes.
        NSString *path = [MCGuiBuildDir().stringByDeletingLastPathComponent
            stringByAppendingPathComponent:@"tests/fixtures/antigravity/acp/read-edit.jsonl"];
        NSDictionary *setup = nil;
        for (NSString *line in [[NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil]
                 componentsSeparatedByString:@"\n"]) {
            NSData *d = [line dataUsingEncoding:NSUTF8StringEncoding];
            NSDictionary *m = d.length ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
            NSDictionary *r = m[@"msg"][@"result"];
            if ([r isKindOfClass:NSDictionary.class] && r[@"modes"] && !setup)
                setup = @{@"modes": r[@"modes"], @"configOptions": r[@"configOptions"]};
        }
        GCHECK(setup != nil);
        [[NSJSONSerialization dataWithJSONObject:setup options:0 error:nil]
            writeToFile:[live stringByAppendingPathComponent:@"setup.json"] atomically:YES];
        MCGuiNote(@"TMPDIR %s, the temp folder the agent gets %@", getenv("TMPDIR") ?: "",
                  [MCAcpProcess temporaryFolder]);
        GCHECK([tempFolder hasPrefix:[MCAcpProcess temporaryFolder]] ||
               [[@"/private" stringByAppendingString:tempFolder]
                   hasPrefix:[MCAcpProcess temporaryFolder]]);
        OpenOn(tempFolder);
    });
    MCGuiWait(@"its agent is ready, no message sent", 30, ^BOOL { return Ready(); });
    MCGuiStep(@"Default is marked before the first message, with the reason", ^{
        MCGuiNote(@"mode “%@”, tooltip “%@”", ModeButton().accessibilityLabel, Tip());
        GCHECK_EQ_STR(ModeButton().accessibilityLabel, @"Mode: Default");
        GCHECK(StandsOut());
        GCHECK([Tip() containsString:kTemp]);
        GCHECK(![Tip() containsString:@"It edited a file"]);
        GCHECK(Model().rows().empty());
        // Its menu marks Default and gives the reason; Plan is as it was.
        NSMenu *m = [pane.modesView menuOfButton:0];
        GCHECK(m.numberOfItems == 4);
        if (m.numberOfItems == 4) {
            GCHECK(m.itemArray[0].image != nil && [m.itemArray[0].toolTip isEqualToString:kTemp]);
            GCHECK(m.itemArray[3].image == nil && m.itemArray[3].toolTip == nil);
        }
        Close();
    });
    MCGuiWait(@"that window's agent ended", 15, ^BOOL { return pid > 0 && kill(pid, 0) != 0; });

    MCGuiStep(@"a window on a folder outside it, no settings file", ^{ OpenOn(plainFolder); });
    MCGuiWait(@"its agent is ready", 30, ^BOOL { return Ready(); });
    MCGuiStep(@"Default is not marked", ^{
        MCGuiNote(@"tooltip “%@”", Tip());
        GCHECK(!StandsOut() && ![Tip() containsString:@"without asking"]);
        GCHECK(!Model().forecast().unasked);
        // Then the settings file appears, its folders too, allowing writes
        // in this folder.
        char real[PATH_MAX];
        rule = [NSString stringWithFormat:@"write_file(%s)",
                                          realpath(plainFolder.fileSystemRepresentation, real) ?: ""];
        Write([NSString stringWithFormat:@"{\"permissions\": {\"allow\": [\"%@\"]}}", rule], YES);
    });
    MCGuiWait(@"marked once the settings allow writing here", 10, ^BOOL {
        return StandsOut() && [Tip() containsString:@"allow writing here"];
    });
    MCGuiStep(@"the reason names the rule", ^{
        MCGuiNote(@"tooltip “%@”", Tip());
        NSString *want = [NSString stringWithFormat:
            @"Antigravity's settings allow writing here without asking: %@.", rule];
        GCHECK([Tip() containsString:want]);
        // Written over in place, without the rule.
        Write(@"{\"permissions\": {\"allow\": []}}", NO);
    });
    MCGuiWait(@"unmarked when the file no longer allows it", 10, ^BOOL { return !StandsOut(); });
    MCGuiStep(@"replaced by a rename, allowing everything", ^{
        Write(@"{\"permissions\": {\"allow\": [\"write_file(*)\"]}}", YES);
    });
    MCGuiWait(@"marked again", 10, ^BOOL {
        return StandsOut() && [Tip() containsString:@"write_file(*)"];
    });
    MCGuiStep(@"the file deleted", ^{
        [[NSFileManager defaultManager] removeItemAtPath:settings error:nil];
    });
    MCGuiWait(@"unmarked again", 10, ^BOOL { return !StandsOut(); });

    MCGuiStep(@"an edit unasked under the temp folder, outside this folder, in a turn of ours", ^{
        NSString *outside = [tempRoot stringByAppendingPathComponent:@"outside/words.txt"];
        NSArray *play = @[
            @{@"update": @{@"sessionUpdate": @"tool_call", @"toolCallId": @"t1", @"title": @"Edit",
                           @"kind": @"edit", @"status": @"completed",
                           @"locations": @[@{@"path": outside}]}},
            @{@"say": @"Edited."},
        ];
        [[NSJSONSerialization dataWithJSONObject:play options:0 error:nil]
            writeToFile:[live stringByAppendingPathComponent:@"play.json"] atomically:YES];
        [pane focusComposer];
        pane.composer.string = @"edit it";
        [pane sendPressed:nil];
    });
    MCGuiWait(@"the turn ended, the edit said", 15, ^BOOL {
        return Ready() && [Shown() containsString:@"without asking you"];
    });
    MCGuiStep(@"the mode is marked as seen", ^{
        MCGuiNote(@"tooltip “%@”", Tip());
        GCHECK([Shown() containsString:@"words.txt without asking you. In Default mode"]);
        GCHECK(StandsOut() && [Tip() containsString:@"It edited a file without asking you here"]);
        Close();
    });
    MCGuiWait(@"its agent ended", 15, ^BOOL { return pid > 0 && kill(pid, 0) != 0; });
    MCGuiStep(@"forecast: cleared away", ^{
        for (NSString *p in @[tempRoot, home, plainFolder,
                              [live stringByAppendingPathComponent:@"setup.json"]])
            [[NSFileManager defaultManager] removeItemAtPath:p error:nil];
        MCGuiSetSettings([NSString stringWithFormat:
            @"lsp.enabled = false\nagent.harness = antigravity\nagent.command = %@\n", command]);
    });
}
