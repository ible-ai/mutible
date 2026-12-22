// AcpSuite.mm — `make guitest SUITES=acp`: MCAcpProcess (AcpProcess.h), the
// Mac side of the Agent Client Protocol client, with no UI yet. The agent is
// a stand-in (fake_acp.py) that replays agy 1.6.1's recorded read-edit
// session (tests/fixtures/antigravity/acp/read-edit.jsonl) on stdio, started
// as the settings say: agent.harness = antigravity with agent.command a
// program under another name (an employer's build of agy is called
// something else), through Acp::launchLine. Its lines go into an
// Acp::Client and what that answers goes back, so the two turns, the
// permission request (allowed) and the edit end in the same conversation as
// the core's acp:replay-read-edit. Then: a 3 MB line from the agent arrives
// whole, closing stdin ends the agent, and -stop ends one that ignores it.
//
// Then the Antigravity Conversation pane (ConversationPane.h), in a window
// of its own so the windows other suites use keep their side slot: the
// menu item and Control+Command+I (and the item's title under Claude
// Code), the key opening the pane in the browser's place with the keyboard
// in its composer and starting the stand-in (fake_acp.py --live) under a
// name that is not agy, a prompt whose reply streams in (its first chunk
// seen before the rest is let go) with a tool call's row, a turn stopped
// with Stop, the agent stopped from the header's menu and started from its
// Start, the key hiding
// the pane and showing it again, the not-installed and not-signed-in
// messages (with agent.conversation-sandbox's --sandbox), and closing the
// window ending the agent, checked by its recorded pid.
//
// Last its permission requests (ConversationAsk.h), in a window of their
// own (AcpPermissionSteps): an edit with its comparison, a long command, a
// new file, a change with no one place, unsaved changes saved and not
// saved, a denial with a reason, a file that changed after it was shown,
// two at once with the agent's own options, late presses, Stop, the agent
// killed, and the window closed while one waits; and Command+Return and
// Command+Delete in the pane, the comparison, the reason, the editor and
// the tree. What was answered is read from the stand-in's log.
// Then what the pane draws (AcpRendering.mm), what goes with a message
// (AcpContext.mm), its modes and sessions (AcpSessions.mm), its idle stop
// (AcpIdle.mm), and Default marked up front where it will edit without
// asking (AcpForecast.mm). Never the real agy.
#import "Harness.h"
#import "AcpProcess.h"
#import "AppSettings.h"
#import "ControlServer.h"   // MCControlAppHost
#import "ConversationAsk.h"
#import "ConversationAskBar.h"
#import "ConversationPane.h"
#import "ConversationSession.h"
#import "ConversationTranscript.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "Keymap.h"
#import "Lsp.h"   // MCFindProgram

#include "AcpClient.h"
#include "AcpPane.h"
#include "Settings.h"

#include <errno.h>
#include <memory>
#include <signal.h>
#include <sys/stat.h>

namespace {

// What one run of the stand-in left: the client fed by its lines, the
// events, what the process said at its end.
struct AcpRun {
    Acp::Client client{"mutible", "test"};
    std::vector<Acp::Event> events;
    int lines = 0;
    BOOL exited = NO;
    int status = -1;
    NSString *stderrTail = @"";
    std::string sessionId;
    int turnsEnded = 0;

    size_t count(Acp::Event::Type t) const {
        size_t n = 0;
        for (const Acp::Event &e : events) n += e.type == t;
        return n;
    }
};

// The recording's two prompts, as it sent them.
Json RecordedPrompt(NSString *fixture, int which) {
    NSString *text = [NSString stringWithContentsOfFile:fixture encoding:NSUTF8StringEncoding error:nil];
    int seen = 0;
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        Json row;
        if (!line.length || !Json::parse(line.UTF8String, row)) continue;
        if (row["dir"].asString() != "c2a" || row["msg"]["method"].asString() != "session/prompt")
            continue;
        if (seen++ == which) return row["msg"]["params"]["prompt"];
    }
    return Json::array().push(Acp::textBlock("hello"));
}

NSArray<NSDictionary *> *ReadLog(NSString *path) {
    NSMutableArray *out = [NSMutableArray array];
    NSString *text = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        if (!line.length) continue;
        id j = [NSJSONSerialization JSONObjectWithData:[line dataUsingEncoding:NSUTF8StringEncoding]
                                               options:0 error:nil];
        if ([j isKindOfClass:NSDictionary.class]) [out addObject:j];
    }
    return out;
}

}  // namespace

// What the pane draws (AcpRendering.mm).
void AcpRenderingSteps(NSString *dir, NSString *live, NSString *command);
// The files, lines and pictures that go with a message (AcpContext.mm).
void AcpContextSteps(NSString *dir, NSString *live, NSString *command);
// AcpSessions.mm: modes, past conversations, restarts and the dots.
void AcpSessionSteps(NSString *dir, NSString *live, NSString *command);
// AcpIdle.mm: the idle stop and the pane's own width.
void AcpIdleSteps(NSString *dir, NSString *live, NSString *command);
// AcpForecast.mm: Default marked up front where it will edit unasked.
void AcpForecastSteps(NSString *dir, NSString *live, NSString *command);

// The permission requests of the conversation pane (ConversationAsk.h), in a
// window of their own, the stand-in asking what `Ask` writes for it.
static void AcpPermissionSteps(NSString *dir, NSString *live) {
    NSString *folder = [dir stringByAppendingPathComponent:@"asks"];
    NSString *file = [folder stringByAppendingPathComponent:@"a.py"];
    NSString *made = [folder stringByAppendingPathComponent:@"made.py"];
    NSString *start = @"x = 1\ny = 2\nx = 3\n";
    __block EditorController *w = nil;
    __block MCConversationPane *pane = nil;
    __block MCConversationAskBar *bar = nil;
    __block MCConversationAsk *ask = nil;
    __block NSUInteger before = 0;
    __block uint64_t old = 0;
    __block pid_t pid = 0;
    const NSEventModifierFlags kCmd = NSEventModifierFlagCommand;
    const unsigned short kReturn = 36, kDelete = 51;

    NSString *(^Disk)(NSString *) = ^NSString *(NSString *p) {
        return [NSString stringWithContentsOfFile:p encoding:NSUTF8StringEncoding error:nil];
    };
    // Every answer the stand-in got, in order: "1:allow", "2:cancelled".
    NSArray<NSString *> *(^Answers)(void) = ^NSArray<NSString *> * {
        NSMutableArray *out = [NSMutableArray array];
        NSString *log = Disk([live stringByAppendingPathComponent:@"live.jsonl"]) ?: @"";
        for (NSString *line in [log componentsSeparatedByString:@"\n"]) {
            NSData *d = [line dataUsingEncoding:NSUTF8StringEncoding];
            NSDictionary *m = d.length ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
            NSDictionary *outcome = [m[@"result"] isKindOfClass:NSDictionary.class] ? m[@"result"][@"outcome"] : nil;
            if (outcome)
                [out addObject:[NSString stringWithFormat:@"%@:%@", m[@"id"],
                                outcome[@"optionId"] ?: outcome[@"outcome"]]];
        }
        return out;
    };
    // The prompts it got, in order.
    NSString *(^LastPrompt)(void) = ^NSString * {
        NSString *last = @"";
        NSString *log = Disk([live stringByAppendingPathComponent:@"live.jsonl"]) ?: @"";
        for (NSString *line in [log componentsSeparatedByString:@"\n"]) {
            NSData *d = [line dataUsingEncoding:NSUTF8StringEncoding];
            NSDictionary *m = d.length ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
            if ([m[@"method"] isEqual:@"session/prompt"]) last = m[@"params"][@"prompt"][0][@"text"];
        }
        return last;
    };
    NSDictionary *(^Edit)(NSString *, NSString *, NSString *) =
        ^NSDictionary *(NSString *path, NSString *from, NSString *to) {
            NSMutableDictionary *diff = [@{@"type": @"diff", @"path": path, @"newText": to} mutableCopy];
            if (from) diff[@"oldText"] = from;
            return @{@"toolCall": @{@"name": from ? @"edit_file" : @"write_file", @"kind": @"edit",
                                    @"title": [@"File " stringByAppendingString:path.lastPathComponent],
                                    @"content": @[diff]}};
        };
    NSDictionary *(^Command)(NSString *) = ^NSDictionary *(NSString *line) {
        return @{@"toolCall": @{@"name": @"run_command", @"kind": @"execute", @"title": line,
                                @"rawInput": @{@"CommandLine": line}}};
    };
    // A turn that asks for these.
    void (^Ask)(NSArray *) = ^(NSArray *requests) {
        [[NSJSONSerialization dataWithJSONObject:requests options:0 error:nil]
            writeToFile:[live stringByAppendingPathComponent:@"ask.json"] atomically:YES];
        before = Answers().count;
        GCHECK([w.conversationSession submit:@"ask"]);
    };
    MCTab *(^CompareTab)(void) = ^MCTab * {
        for (MCTab *t in [w tabs])
            if (t.comparison) return t;
        return nil;
    };
    void (^Shown)(NSString *) = ^(NSString *what) {
        MCGuiWait(what, 20, ^BOOL { return ask.ready && !bar.hidden && bar.canAllow; });
    };
    void (^Over)(NSString *) = ^(NSString *what) {
        MCGuiWait(what, 20, ^BOOL {
            return w.conversationSession.model.canSubmit() && Answers().count > before && bar.hidden;
        });
    };
    NSString *(^Titles)(void) = ^NSString * {
        return [[bar.optionButtons valueForKey:@"title"] componentsJoinedByString:@" | "];
    };

    MCGuiStep(@"a window for the permission requests", ^{
        [[NSFileManager defaultManager] createDirectoryAtPath:folder withIntermediateDirectories:YES
                                                   attributes:nil error:nil];
        MCGuiWriteFile(file, start);
        w = [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:folder];
        MCGuiSetKeyWindow(w.window);
        [w openFileAtPath:file];
        [w toggleConversation:nil];
        pane = w.conversationPane;
        ask = [w conversationAsk];
        bar = ask.bar;
        GCHECK(pane && ask && bar && bar.hidden && ask.showing == 0);
    });
    MCGuiWait(@"its agent is ready", 30, ^BOOL { return w.conversationSession.model.canSubmit(); });

    // ---- an edit: the comparison, and Command+Return in the pane
    MCGuiStep(@"an edit asked for while the composer has the keyboard", ^{
        [pane focusComposer];
        pane.composer.string = @"a draft";
        Ask(@[Edit(file, @"y = 2", @"y = 5")]);
    });
    Shown(@"the edit's bar");
    MCGuiStep(@"the bar in the composer's place, the whole file compared", ^{
        MCGuiNote(@"%@ | %@ | %@", bar.headlineLabel.stringValue, bar.detailLabel.stringValue, Titles());
        GCHECK_EQ_STR(bar.headlineLabel.stringValue, @"Antigravity wants to edit a.py.");
        GCHECK_EQ_STR(Titles(), @"Allow  ⌘⏎ | Deny  ⌘⌫");
        GCHECK_EQ_STR(pane.statusLabel.stringValue, @"Antigravity waits for your answer.");
        GCHECK(pane.sendButton.hidden && pane.composer.enclosingScrollView.hidden);
        GCHECK(bar.codeScroll.hidden && bar.warningLabel.hidden && bar.moreLabel.hidden && bar.offersChange);
        GCHECK(w.window.firstResponder == bar);   // from the composer it covers
        GCHECK([[w hintsText].string containsString:@"Allow the agent's request"]);
        MCTab *t = CompareTab();
        GCHECK(t && t == [w valueForKey:@"activeTab"] && !w.compareView.hidden);
        GCHECK_EQ_STR(t.diffName, @"a.py (Antigravity)");
        GCHECK_EQ_STR(t.comparison.leftText, start);
        GCHECK_EQ_STR(t.comparison.rightText, @"x = 1\ny = 5\nx = 3\n");
        GCHECK_EQ_STR(t.comparison.leftLabel, @"a.py (on disk)");
        GCHECK_EQ_STR(w.compareView.acceptButton.title, @"Allow  ⌘⏎");
        GCHECK_EQ_STR(w.compareView.rejectButton.title, @"Deny  ⌘⌫");
        GCHECK(NSIsEmptyRect([w.compareView rectForHunk:0 accept:YES]));   // no per-hunk choices
        MCGuiSnapshot(w.window.contentView, @"acp_ask_edit");
        // Esc never answers.
        MCGuiSendKeyToApp(w.window, 53, 0, @"\x1b", @"\x1b");
        GCHECK(ask.showing != 0 && Answers().count == before);
        // Closing its tab decides nothing; Show Change opens it again.
        [w closeTab:t prompt:YES];
        GCHECK(CompareTab() == nil && ask.showing != 0 && Answers().count == before);
        [bar.changeButton performClick:nil];
        GCHECK(CompareTab() != nil && !w.compareView.hidden);
        old = ask.showing;
        [w.window makeFirstResponder:bar];
        GCHECK(MCGuiPressKey(w.window, kReturn, kCmd));
        // Answered: the bar and the comparison go at once.
        GCHECK(ask.showing == 0 && bar.hidden && CompareTab() == nil);
        GCHECK(w.window.firstResponder == pane.composer);
        GCHECK_EQ_STR(pane.composer.string, @"a draft");
        GCHECK(![[w hintsText].string containsString:@"Allow the agent's request"]);
        // A press that comes late does nothing.
        [ask allow];
        GCHECK(![w.conversationSession answer:old option:"allow" reason:@""]);
    });
    Over(@"the edit is made");
    MCGuiStep(@"allowed once, by the agent's own option", ^{
        GCHECK(Answers().count == before + 1);
        GCHECK([Answers().lastObject hasSuffix:@":allow"]);
        GCHECK_EQ_STR(Disk(file), @"x = 1\ny = 5\nx = 3\n");
        // ---- a command, with the keyboard in the editor
        MCGuiWriteFile(file, start);
    });
    MCGuiWait(@"the editor has the file's text", 10, ^BOOL { return [w.textView.string isEqualToString:start]; });
    MCGuiStep(@"a command asked for while the editor has the keyboard", ^{
        [w.window makeFirstResponder:w.textView];
        [w.textView setSelectedRange:NSMakeRange(3, 0)];
        NSMutableString *line = [NSMutableString stringWithString:@"cat > notes.txt <<'END'\n"];
        for (int i = 0; i < 200; i++) [line appendFormat:@"line %d\n", i];
        [line appendString:@"END\nrm -rf build"];
        Ask(@[Command(line)]);
    });
    Shown(@"the command's bar");
    MCGuiStep(@"the whole command and its folder; both keys still the editor's", ^{
        GCHECK(w.window.firstResponder == w.textView);
        GCHECK_EQ_STR(bar.headlineLabel.stringValue, @"Antigravity wants to run a command.");
        GCHECK_EQ_STR(bar.detailLabel.stringValue, ([@"In " stringByAppendingString:w.rootPath]));
        GCHECK([bar.codeView.string hasPrefix:@"cat > notes.txt"] &&
               [bar.codeView.string hasSuffix:@"line 199\nEND\nrm -rf build"]);
        // More than fits scrolls to its end.
        [pane layoutSubtreeIfNeeded];
        MCGuiNote(@"bar %@, code %.0f of %.0f", NSStringFromRect(bar.frame),
                  NSHeight(bar.codeScroll.contentView.bounds), NSHeight(bar.codeView.frame));
        GCHECK(NSHeight(bar.codeView.frame) > NSHeight(bar.codeScroll.contentView.bounds));
        GCHECK(NSHeight(bar.codeScroll.frame) > 40 && bar.codeScroll.hasVerticalScroller);
        GCHECK(!bar.restLabel.hidden);
        GCHECK_EQ_STR(bar.restLabel.stringValue, @"Scroll to see all 203 lines.");
        // The conversation stays at its end, above the bar.
        GCHECK(NSMaxY(pane.transcript.enclosingScrollView.contentView.bounds) >=
               NSHeight(pane.transcript.frame) - 8);
        GCHECK(NSMaxY(bar.frame) <= NSHeight(pane.bounds) && NSMinY(bar.frame) > 30);
        for (NSButton *b in [bar.optionButtons arrayByAddingObject:bar.stopButton])
            GCHECK(NSContainsRect(bar.bounds, b.frame));
        MCGuiSnapshot(w.window.contentView, @"acp_ask_command");
        GCHECK(MCGuiPressKey(w.window, kReturn, kCmd));
        GCHECK_EQ_STR(w.textView.string, @"x = 1\n\ny = 2\nx = 3\n");   // Insert Line Below
        [w.textView setSelectedRange:NSMakeRange(3, 0)];
        // Nothing of mutible's takes it, so AppKit's own binding does the
        // rest: offscreen no Command key is interpreted (EditorKeysSuite.mm).
        GCHECK(!MCGuiPressKey(w.window, kDelete, kCmd));
        [w.textView doCommandBySelector:@selector(deleteToBeginningOfLine:)];
        GCHECK_EQ_STR(w.textView.string, @" 1\n\ny = 2\nx = 3\n");       // to the line's start
        // In the file tree Command+Delete is the tree's.
        [w.window makeFirstResponder:w.outline];
        [w.outline deselectAll:nil];
        MCGuiPressKey(w.window, kDelete, kCmd);
        GCHECK(ask.showing != 0 && Answers().count == before);
        [w.window makeFirstResponder:w.textView];
        while (w.textView.undoManager.canUndo) [w.textView.undoManager undo];
        GCHECK_EQ_STR(w.textView.string, start);
    });
    MCGuiStep(@"denied with its button, no reason", ^{
        [bar.optionButtons[1] performClick:nil];
        GCHECK(ask.showing == 0 && w.window.firstResponder == w.textView);
    });
    Over(@"the denied turn ends");
    MCGuiPause(0.3);   // negative check: no prompt follows a plain denial
    MCGuiStep(@"nothing follows", ^{
        GCHECK([Answers().lastObject hasSuffix:@":deny"] && Answers().count == before + 1);
        GCHECK_EQ_STR(LastPrompt(), @"ask");
        if ([w hasUnsavedChanges]) [w saveCurrentFile:nil];
        GCHECK_EQ_STR(Disk(file), start);
        [pane focusComposer];
        Ask(@[Command(@"make clean")]);
    });

    // ---- a denial with a reason, and the keys in its field
    Shown(@"another command");
    MCGuiStep(@"a reason: both keys leave a field with text alone", ^{
        GCHECK(w.window.firstResponder == bar);
        [w.window makeFirstResponder:bar.reasonField];
        NSTextView *field = (NSTextView *)[bar.reasonField currentEditor];
        GCHECK(field != nil);
        [field insertText:@"xyz" replacementRange:field.selectedRange];
        GCHECK_EQ_STR(Titles(), @"Allow | Deny with Reason  ⏎");
        // Command+Delete deletes what was typed, as in any field.
        GCHECK(!MCGuiPressKey(w.window, kDelete, kCmd));
        [field doCommandBySelector:@selector(deleteToBeginningOfLine:)];
        GCHECK_EQ_STR(field.string, @"");
        GCHECK(ask.showing != 0 && Answers().count == before);
        [field insertText:@"use make distclean" replacementRange:NSMakeRange(0, field.string.length)];
        // Command+Return does not allow what is being argued against.
        GCHECK(MCGuiPressKey(w.window, kReturn, kCmd));
        GCHECK(ask.showing != 0 && Answers().count == before && !bar.noteLabel.hidden);
        MCGuiSnapshot(w.window.contentView, @"acp_ask_reason");
        [field doCommandBySelector:@selector(insertNewline:)];
        GCHECK(ask.showing == 0 && w.window.firstResponder == pane.composer);
    });
    MCGuiWait(@"the reason is the next prompt", 20, ^BOOL {
        return [LastPrompt() isEqualToString:@"Denied: use make distclean"] &&
               w.conversationSession.model.canSubmit();
    });
    MCGuiStep(@"denied, then told why", ^{
        GCHECK(Answers().count == before + 1 && [Answers().lastObject hasSuffix:@":deny"]);
    });
    MCGuiWait(@"the reason in the conversation", 10, ^BOOL {
        return [pane.transcript.string containsString:@"Denied: use make distclean"];
    });

    // ---- a change with no one place: shown alone, never guessed
    MCGuiStep(@"an edit whose text is in the file twice", ^{
        [pane focusComposer];
        Ask(@[Edit(file, @"x = ", @"z = ")]);
    });
    Shown(@"the change alone");
    MCGuiStep(@"the hunk in the bar, no comparison", ^{
        MCGuiNote(@"%@ / %@", bar.detailLabel.stringValue, bar.codeView.string);
        GCHECK(CompareTab() == nil && !bar.offersChange);
        GCHECK_EQ_STR(bar.detailLabel.stringValue,
                      @"Only the change itself can be shown: the text it replaces is in a.py 2 times.");
        GCHECK_EQ_STR(bar.codeView.string, @"- x = \n+ z = ");
        MCGuiSnapshot(w.window.contentView, @"acp_ask_hunk");
        GCHECK(bar.restLabel.hidden);
        GCHECK(MCGuiPressKey(w.window, kDelete, kCmd));   // Command+Delete denies
        GCHECK(ask.showing == 0);
    });
    Over(@"denied by the key");
    MCGuiStep(@"a new file", ^{
        GCHECK([Answers().lastObject hasSuffix:@":deny"]);
        GCHECK_EQ_STR(Disk(file), start);
        Ask(@[Edit(made, nil, @"print('made')\n")]);
    });
    Shown(@"the new file's bar");
    MCGuiStep(@"compared against nothing; allowed from the comparison", ^{
        MCTab *t = CompareTab();
        GCHECK_EQ_STR(bar.headlineLabel.stringValue, @"Antigravity wants to create made.py.");
        GCHECK_EQ_STR(t.comparison.leftText, @"");
        GCHECK_EQ_STR(t.comparison.rightText, @"print('made')\n");
        GCHECK_EQ_STR(t.comparison.leftLabel, @"made.py (a new file)");
        [w.window makeFirstResponder:w.compareView.rightView];
        GCHECK(MCGuiPressKey(w.window, kReturn, kCmd));
        GCHECK(ask.showing == 0 && CompareTab() == nil);
        // The keyboard goes to the pane, not into the file shown next.
        GCHECK(w.window.firstResponder == pane.composer);
    });
    Over(@"the file is made");
    MCGuiStep(@"made", ^{
        GCHECK([Answers().lastObject hasSuffix:@":allow"]);
        GCHECK_EQ_STR(Disk(made), @"print('made')\n");
        // ---- unsaved changes
        [w openFileAtPath:file];
        [w.window makeFirstResponder:w.textView];
        [w.textView insertText:@"# mine\n" replacementRange:NSMakeRange(0, 0)];
        GCHECK([w hasUnsavedChanges]);
        [pane focusComposer];
        Ask(@[Edit(file, @"y = 2", @"y = 6")]);
    });
    Shown(@"an edit of a file with unsaved changes");
    MCGuiStep(@"says so, and offers to save", ^{
        MCGuiNote(@"%@ | %@", bar.warningLabel.stringValue, Titles());
        GCHECK_EQ_STR(bar.warningLabel.stringValue,
                      @"a.py has unsaved changes. Antigravity edits the file on disk, so they must be "
                      @"saved first.");
        GCHECK_EQ_STR(Titles(), @"Save and Allow  ⌘⏎ | Deny  ⌘⌫");
        GCHECK_EQ_STR(CompareTab().comparison.leftText, ([@"# mine\n" stringByAppendingString:start]));
        GCHECK_EQ_STR(CompareTab().comparison.leftLabel, @"a.py (with your unsaved changes)");
        GCHECK_EQ_STR(w.compareView.acceptButton.title, @"Save and Allow  ⌘⏎");
        MCGuiSnapshot(w.window.contentView, @"acp_ask_unsaved");
        // A save that fails allows nothing.
        [[NSFileManager defaultManager] setAttributes:@{NSFilePosixPermissions: @0444} ofItemAtPath:file error:nil];
        [[NSFileManager defaultManager] setAttributes:@{NSFilePosixPermissions: @0555} ofItemAtPath:folder error:nil];
        GCHECK(MCGuiPressKey(w.window, kReturn, kCmd));
        [[NSFileManager defaultManager] setAttributes:@{NSFilePosixPermissions: @0755} ofItemAtPath:folder error:nil];
        [[NSFileManager defaultManager] setAttributes:@{NSFilePosixPermissions: @0644} ofItemAtPath:file error:nil];
        MCGuiNote(@"alerts: %@; note: %@", MCGuiAlertsShown(), bar.noteLabel.stringValue);
        GCHECK(ask.showing != 0 && Answers().count == before && !bar.hidden);
        GCHECK_EQ_STR(bar.noteLabel.stringValue, @"a.py was not saved, so nothing was allowed.");
        GCHECK_EQ_STR(Disk(file), start);
        GCHECK([w hasUnsavedChanges]);
    });
    Shown(@"it still waits");
    MCGuiStep(@"saved, then allowed", ^{
        [w.window makeFirstResponder:bar];
        GCHECK(MCGuiPressKey(w.window, kReturn, kCmd));
        GCHECK(ask.showing == 0);
    });
    Over(@"the edit of the saved file");
    MCGuiStep(@"both changes are in the file", ^{
        GCHECK(Answers().count == before + 1 && [Answers().lastObject hasSuffix:@":allow"]);
        GCHECK_EQ_STR(Disk(file), @"# mine\nx = 1\ny = 6\nx = 3\n");
        GCHECK(![w hasUnsavedChanges]);
        // ---- the file changes after it was shown
        Ask(@[Edit(file, @"y = 6", @"y = 7")]);
    });
    Shown(@"an edit whose file then changes");
    MCGuiStep(@"allowed too late: shown again, not answered", ^{
        MCGuiWriteFile(file, @"x = 0\ny = 6\n");
        [ask allow];
        GCHECK(ask.showing != 0 && Answers().count == before && !bar.noteLabel.hidden);
    });
    MCGuiWait(@"the comparison of the file as it is now", 10, ^BOOL {
        return [CompareTab().comparison.leftText isEqualToString:@"x = 0\ny = 6\n"] && ask.ready;
    });
    MCGuiStep(@"allowed as shown now", ^{
        GCHECK(w.compareView.comparison == ask.comparison && w.compareView.acceptButton.enabled);
        [w.compareView.acceptButton performClick:nil];   // the comparison's own button
    });
    Over(@"that edit");

    // ---- two at once, and the agent's other options
    MCGuiStep(@"two requests at once", ^{
        GCHECK_EQ_STR(Disk(file), @"x = 0\ny = 7\n");
        NSMutableDictionary *second = [Command(@"make test") mutableCopy];
        second[@"options"] = @[@{@"optionId": @"allow-once-7", @"name": @"Yes", @"kind": @"allow_once"},
                               @{@"optionId": @"allow-all-7", @"name": @"Always allow make", @"kind": @"allow_always"},
                               @{@"optionId": @"no-7", @"name": @"No", @"kind": @"reject_once"}];
        Ask(@[Edit(file, @"y = 7", @"y = 8"), second]);
    });
    Shown(@"the first");
    MCGuiWait(@"one more waits", 10, ^BOOL { return w.conversationSession.model.asksWaiting() == 2; });
    MCGuiStep(@"in order, and a second press does not reach the next", ^{
        GCHECK_EQ_STR(bar.moreLabel.stringValue, @"1 more request waits.");
        old = ask.showing;
        [w.window makeFirstResponder:bar];
        GCHECK(MCGuiPressKey(w.window, kReturn, kCmd));
        GCHECK(ask.showing != 0 && ask.showing != old && !bar.hidden && CompareTab() == nil);
        GCHECK_EQ_STR(bar.headlineLabel.stringValue, @"Antigravity wants to run a command.");
        GCHECK(bar.moreLabel.hidden && !bar.canAllow && !bar.optionButtons[0].enabled);
        // The same press twice: the second request was only just shown.
        MCGuiPressKey(w.window, kReturn, kCmd);
        MCGuiPressKey(w.window, kDelete, kCmd);
        [bar.optionButtons[0] performClick:nil];
        GCHECK(ask.showing != 0);
        GCHECK(![w.conversationSession answer:old option:"allow" reason:@""]);
    });
    Shown(@"the second");
    MCGuiStep(@"its own options, by their ids", ^{
        GCHECK(Answers().count == before + 1);
        GCHECK_EQ_STR(Titles(), @"Allow  ⌘⏎ | Always allow make | Deny  ⌘⌫");
        [bar.optionButtons[1] performClick:nil];
        GCHECK(ask.showing == 0 && w.window.firstResponder == pane.composer);
    });
    Over(@"both answered");
    MCGuiStep(@"Stop while one waits", ^{
        GCHECK(Answers().count == before + 2 && [Answers().lastObject hasSuffix:@":allow-all-7"]);
        Ask(@[Edit(file, @"y = 8", @"y = 9"), Command(@"ls")]);
    });
    Shown(@"one to cancel");
    MCGuiStep(@"Stop Turn cancels both and closes the comparison", ^{
        GCHECK(CompareTab() != nil);
        old = ask.showing;
        [bar.stopButton performClick:nil];
        GCHECK(ask.showing == 0 && bar.hidden && CompareTab() == nil);
        // Late presses, by key and by hand.
        MCGuiPressKey(w.window, kReturn, kCmd);
        [ask allow];
        GCHECK(![w.conversationSession answer:old option:"allow" reason:@""]);
    });
    Over(@"the cancelled turn ends");
    MCGuiStep(@"both cancelled, nothing written", ^{
        NSArray *got = Answers();
        GCHECK(got.count == before + 2 && [got[before] hasSuffix:@":cancelled"] &&
               [got[before + 1] hasSuffix:@":cancelled"]);
        GCHECK_EQ_STR(Disk(file), @"x = 0\ny = 8\n");
        Ask(@[Edit(file, @"y = 8", @"y = 9")]);
    });

    // ---- the agent dies, and the window closes, while one waits
    Shown(@"one whose agent dies");
    MCGuiStep(@"the agent dies", ^{
        GCHECK(CompareTab() != nil);
        pid = w.conversationSession.pid;
        GCHECK(pid > 0 && kill(pid, SIGKILL) == 0);
    });
    MCGuiWait(@"the bar and its comparison go", 15, ^BOOL {
        return ask.showing == 0 && bar.hidden && CompareTab() == nil;
    });
    MCGuiStep(@"started again", ^{
        [ask allow];
        GCHECK(Answers().count == before);
        [w.conversationSession start];
    });
    MCGuiWait(@"a new agent", 30, ^BOOL { return w.conversationSession.model.canSubmit(); });
    MCGuiStep(@"one more, as the window closes", ^{ Ask(@[Edit(file, @"y = 8", @"y = 9")]); });
    Shown(@"its bar");
    MCGuiStep(@"closing the window", ^{
        pid = w.conversationSession.pid;
        [w.window close];
        GCHECK(ask.showing == 0 && bar.hidden);
        [ask allow];
        w = nil;
        pane = nil;
        bar = nil;
        MCGuiSetKeyWindow(nil);
    });
    MCGuiWait(@"its agent ends", 15, ^BOOL { return kill(pid, 0) != 0 && errno == ESRCH; });
    MCGuiStep(@"nothing was answered", ^{
        GCHECK(Answers().count == before);
        GCHECK_EQ_STR(Disk(file), @"x = 0\ny = 8\n");
        ask = nil;
    });
}

MC_GUI_SUITE(acp) {
    NSString *root = [MCGuiBuildDir() stringByDeletingLastPathComponent];
    NSString *fake = [root stringByAppendingPathComponent:@"mac/tests/gui/fake_acp.py"];
    NSString *fixture = [root stringByAppendingPathComponent:@"tests/fixtures/antigravity/acp/read-edit.jsonl"];
    NSString *dir = [MCGuiScratch() stringByAppendingPathComponent:@"acp"];
    NSString *agent = [dir stringByAppendingPathComponent:@"corp-agent"];
    NSString *hang = [dir stringByAppendingPathComponent:@"hang-agent"];
    NSString *argsFile = [dir stringByAppendingPathComponent:@"args.txt"];
    NSString *log = [dir stringByAppendingPathComponent:@"received.jsonl"];
    NSString *python = MCFindProgram(@"python3");
    const size_t kBig = 3u << 20;
    if (!python) {
        MCGuiStep(@"python3 is not installed: the stand-in agent's checks are skipped", ^{
            MCGuiNote(@"python3 not found; skipping the acp suite's stand-in agent");
        });
        return;
    }
    auto run = std::make_shared<AcpRun>();
    __block MCAcpProcess *process = nil;

    MCGuiStep(@"a stand-in agent under another name, started as the settings say", ^{
        MCGuiWriteFile(agent, [NSString stringWithFormat:
            @"#!/bin/sh\nprintf '%%s\\n' \"$@\" > '%@'\n"
            @"[ \"$1\" = acp ] || { echo 'not acp' >&2; exit 64; }\n"
            @"exec '%@' '%@' '%@' '%@' --big %zu\n",
            argsFile, python, fake, fixture, log, kBig]);
        chmod(agent.fileSystemRepresentation, 0755);
        MCGuiSetSettings([NSString stringWithFormat:
            @"lsp.enabled = false\nagent.harness = antigravity\nagent.command = %@\n", agent]);
        const Settings &s = [AppSettings shared].settings;
        GCHECK(s.agentKind() == AgentHarness::Kind::Antigravity);
        NSString *line = @(Acp::launchLine(s.agentKind(), s.agentCommand()).c_str());
        GCHECK_EQ_STR(line, ([NSString stringWithFormat:@"exec %@ acp", agent]));

        process = [[MCAcpProcess alloc] initWithShellLine:line folder:MCGuiProject()];
        MCAcpProcess *p = process;
        std::shared_ptr<AcpRun> r = run;
        NSString *cwd = MCGuiProject();
        // The owner's part, as a pane will do it: each line into the
        // client, what it answers out, and the next step on each event.
        process.onLine = ^(const std::string &text) {
            GCHECK([NSThread isMainThread]);
            ++r->lines;
            Acp::Received got = r->client.receive(text);
            for (const std::string &l : got.send) [p sendLine:l];
            for (const Acp::Event &e : got.events) {
                r->events.push_back(e);
                switch (e.type) {
                case Acp::Event::Type::Initialized:
                    [p sendLine:r->client.newSession(cwd.UTF8String)];
                    break;
                case Acp::Event::Type::SessionReady:
                    r->sessionId = e.sessionId;
                    [p sendLine:r->client.prompt(e.sessionId, RecordedPrompt(fixture, 0))];
                    break;
                case Acp::Event::Type::PermissionAsked: {
                    const Acp::Permission *ask = r->client.permission(e.requestId);
                    if (ask) [p sendLine:r->client.answerPermission(e.requestId,
                                                                    ask->optionOfKind("allow_once"))];
                    break;
                }
                case Acp::Event::Type::TurnEnded:
                    if (++r->turnsEnded == 1)
                        [p sendLine:r->client.prompt(e.sessionId, RecordedPrompt(fixture, 1))];
                    break;
                default:
                    break;
                }
            }
        };
        process.onExit = ^(int status, NSString *tail) {
            GCHECK([NSThread isMainThread]);
            r->exited = YES;
            r->status = status;
            r->stderrTail = tail;
        };
        NSString *why = nil;
        GCHECK([process start:&why]);
        if (why) MCGuiNote(@"start: %@", why);
        GCHECK(process.pid > 0);
        [process sendLine:run->client.initialize()];
    });
    MCGuiWait(@"both turns of the recorded session end", 30, ^BOOL {
        return run->turnsEnded >= 2 || run->exited;
    });
    MCGuiStep(@"the conversation is the recording's, the big line whole", ^{
        GCHECK(!run->exited && process.running);
        GCHECK(run->client.malformed() == 0 && run->client.unmatched() == 0);
        GCHECK(run->client.waiting() == 0 && run->client.permissions().empty());
        GCHECK(process.droppedLines == 0);
        // The 3 MB line came through many reads as one line.
        const Acp::Conversation *big = run->client.session("big");
        GCHECK(big && big->title().size() == kBig);
        const Acp::Conversation *c = run->client.session(run->sessionId);
        GCHECK(c != nullptr);
        if (!c) return;
        GCHECK_EQ_STR(@(c->title().c_str()), @"Analyze a.py File Purpose");
        GCHECK(c->turns() == 2 && !c->running() && c->stopReason() == "end_turn");
        GCHECK(c->tools().size() == 2 && c->ignoredUpdates() == 0);
        const Acp::ToolCall *edit = c->tools().size() == 2 ? &c->tools()[1] : nullptr;
        GCHECK(edit && edit->status == Acp::ToolStatus::Completed && edit->diff() &&
               edit->diff()->newText.find("def sub(a, b)") != std::string::npos);
        GCHECK(run->count(Acp::Event::Type::PermissionAsked) == 1);
        // The stand-in got what agy got, in its order, and our allow.
        NSArray<NSDictionary *> *got = ReadLog(log);
        NSMutableArray *methods = [NSMutableArray array];
        BOOL mismatch = NO;
        for (NSDictionary *e in got) {
            if (e[@"mismatch"]) mismatch = YES;
            NSDictionary *m = e[@"got"];
            [methods addObject:m[@"method"] ?: @"(answer)"];
        }
        GCHECK(!mismatch);
        GCHECK_EQ_STR([methods componentsJoinedByString:@" "],
                      @"initialize session/new session/prompt session/prompt (answer)");
        NSDictionary *answer = got.count >= 5 ? got[4][@"got"] : nil;
        GCHECK_EQ_STR(answer[@"id"], @"1");
        GCHECK_EQ_STR(answer[@"result"][@"outcome"][@"optionId"], @"allow");
        NSString *args = [NSString stringWithContentsOfFile:argsFile encoding:NSUTF8StringEncoding
                                                      error:nil];
        GCHECK_EQ_STR(args, @"acp\n");
        GCHECK([process.stderrTail containsString:@"fake agent ready"]);
        [process closeInput];
    });
    MCGuiWait(@"closing its input ends the agent", 15, ^BOOL { return run->exited; });
    MCGuiStep(@"it exited cleanly, everything delivered before", ^{
        GCHECK(run->status == 0);
        GCHECK(!process.running);
        GCHECK([run->stderrTail containsString:@"fake agent ready"]);
        NSArray<NSDictionary *> *got = ReadLog(log);
        GCHECK([got.lastObject[@"eof"] boolValue]);
        // Sending after the end is ignored, never a crash or a SIGPIPE.
        [process sendLine:"{\"jsonrpc\":\"2.0\",\"method\":\"late\"}"];
        GCHECK(run->client.agentExited("the agent quit").empty());
    });

    auto hung = std::make_shared<AcpRun>();
    __block MCAcpProcess *stuck = nil;
    MCGuiStep(@"an agent that ignores its closed input", ^{
        MCGuiWriteFile(hang, @"#!/bin/sh\nexec sleep 60\n");
        chmod(hang.fileSystemRepresentation, 0755);
        std::shared_ptr<AcpRun> h = hung;
        stuck = [[MCAcpProcess alloc]
            initWithShellLine:@(Acp::launchLine(AgentHarness::Kind::Antigravity, hang.UTF8String).c_str())
                       folder:@"/no/such/folder"];
        stuck.onLine = ^(const std::string &) { ++h->lines; };
        stuck.onExit = ^(int status, NSString *tail) {
            h->exited = YES;
            h->status = status;
            h->stderrTail = tail;
        };
        GCHECK([stuck start:nil]);
        NSString *again = nil;
        GCHECK(![stuck start:&again] && again.length > 0);   // once only
        [stuck closeInput];
    });
    MCGuiPause(0.5);   // negative check: closing its input does not end this one
    MCGuiStep(@"still running; stopped", ^{
        GCHECK(!hung->exited && stuck.running);
        [stuck stop];
    });
    MCGuiWait(@"-stop ends it", 10, ^BOOL { return hung->exited; });
    MCGuiStep(@"ended by SIGTERM, no lines", ^{
        GCHECK(hung->status == 128 + SIGTERM);
        GCHECK(hung->lines == 0 && !stuck.running);
        process = nil;
        stuck = nil;
    });

    // ---- the conversation pane, in a window of its own
    NSString *live = [dir stringByAppendingPathComponent:@"live"];
    NSString *liveAgent = [dir stringByAppendingPathComponent:@"corp-agent-live"];
    NSString *authAgent = [dir stringByAppendingPathComponent:@"corp-agent-auth"];
    NSString *liveArgs = [live stringByAppendingPathComponent:@"args.txt"];
    NSString *folder = [dir stringByAppendingPathComponent:@"work"];
    __block EditorController *w = nil;
    __block MCConversationPane *pane = nil;
    __block pid_t firstPid = 0, lastPid = 0;
    NSString *(^Shown)(void) = ^NSString * { return pane.transcript.string ?: @""; };
    NSString *(^SettingsFor)(NSString *) = ^NSString *(NSString *command) {
        return [NSString stringWithFormat:
            @"lsp.enabled = false\nagent.harness = antigravity\nagent.command = %@\n", command];
    };
    Acp::Pane::State (^State)(void) = ^Acp::Pane::State {
        return w.conversationSession.model.state();
    };
    NSString *(^PidFile)(void) = ^NSString * {
        return [NSString stringWithContentsOfFile:[live stringByAppendingPathComponent:@"pid"]
                                         encoding:NSUTF8StringEncoding error:nil] ?: @"";
    };
    NSString *(^Args)(void) = ^NSString * {
        return [NSString stringWithContentsOfFile:liveArgs encoding:NSUTF8StringEncoding error:nil] ?: @"";
    };
    const NSEventModifierFlags kCtrlCmd = NSEventModifierFlagCommand | NSEventModifierFlagControl;

    MCGuiStep(@"the menu item and its key, Control+Command+I", ^{
        NSFileManager *fm = [NSFileManager defaultManager];
        [fm createDirectoryAtPath:live withIntermediateDirectories:YES attributes:nil error:nil];
        [fm createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:nil];
        MCGuiWriteFile([folder stringByAppendingPathComponent:@"a.py"], @"print(1)\n");
        for (NSString *a in @[liveAgent, authAgent]) {
            MCGuiWriteFile(a, [NSString stringWithFormat:
                @"#!/bin/sh\nprintf '%%s\\n' \"$@\" > '%@'\n"
                @"[ \"$1\" = acp ] || { echo 'not acp' >&2; exit 64; }\n"
                @"exec '%@' '%@' --live '%@'%@\n",
                liveArgs, python, fake, live, a == authAgent ? @" --auth-fails" : @""]);
            chmod(a.fileSystemRepresentation, 0755);
        }
        MCGuiSetSettings(SettingsFor(liveAgent));
        NSMenuItem *item = MCGuiMenuItemWhere(^BOOL(NSMenuItem *it) {
            return it.action == @selector(toggleConversation:);
        });
        GCHECK(item != nil);
        GCHECK_EQ_STR(item.keyEquivalent, @"i");
        const NSEventModifierFlags mods = NSEventModifierFlagCommand | NSEventModifierFlagControl |
                                          NSEventModifierFlagShift | NSEventModifierFlagOption;
        GCHECK((item.keyEquivalentModifierMask & mods) == kCtrlCmd);
        GCHECK_EQ_STR(MCKeymapGlyphs(@"workbench.action.chat.open"), @"⌃⌘I");
        // One item on the key, among every menu key (hidden ones too).
        NSDictionary<NSString *, NSArray<NSString *> *> *keys = MCGuiMenuKeys();
        NSString *key = MCGuiMenuKeyName(kCtrlCmd, @"i");
        MCGuiNote(@"%lu menu keys; %@ is %@", (unsigned long)keys.count, key, keys[key]);
        GCHECK(keys[key].count == 1);
        GCHECK(MCConversationValidateMenuItem(item));
        GCHECK_EQ_STR(item.title, @"Antigravity Conversation");
        // With Claude Code the item says what the pane needs, and is off.
        MCGuiSetSettings(@"lsp.enabled = false\nagent.harness = claude\n");
        GCHECK(!MCConversationValidateMenuItem(item));
        GCHECK_EQ_STR(item.title, @"Antigravity Conversation (needs agent.harness = antigravity)");
        MCGuiSetSettings(SettingsFor(liveAgent));
        GCHECK(MCConversationValidateMenuItem(item));
        id<MCControlAppHost> app = (id<MCControlAppHost>)NSApp.delegate;
        w = [app controlOpenWindowAtPath:folder];
        GCHECK(w != nil);
        MCGuiSetKeyWindow(w.window);
        GCHECK(w.conversationPane == nil && w.conversationSession == nil);
    });
    MCGuiStep(@"Control+Command+I opens the pane beside the editor and starts the agent", ^{
        [w.window makeFirstResponder:w.textView];
        GCHECK(MCGuiPressKey(w.window, 34 /* I */, kCtrlCmd));
        pane = w.conversationPane;
        GCHECK(pane != nil && !pane.hidden && [w conversationShown]);
        GCHECK(pane.superview == w.rightArea);
        // In the browser's place: right of the editor, the top's height.
        MCGuiNote(@"pane %@, editor %@", NSStringFromRect(pane.frame),
                  NSStringFromRect(w.editorScroll.frame));
        GCHECK(NSMinX(pane.frame) >= NSMaxX(w.editorScroll.frame) - 1 && NSWidth(pane.frame) >= 150);
        GCHECK(w.window.firstResponder == pane.composer);
        GCHECK(w.conversationSession.pid > 0);
        // The configured program, never a name written in.
        MCGuiNote(@"line: %@", w.conversationSession.launchLine);
        GCHECK(![w.conversationSession.launchLine containsString:@"agy"]);
        GCHECK([w.conversationSession.launchLine hasSuffix:@"corp-agent-live acp"]);
    });
    MCGuiWait(@"the stand-in's session is ready", 30, ^BOOL {
        return State() == Acp::Pane::State::Ready || !w.conversationSession.processRunning;
    });
    MCGuiStep(@"a prompt, sent with Return", ^{
        GCHECK(State() == Acp::Pane::State::Ready);
        MCGuiNote(@"status: %@", pane.statusLabel.stringValue);
        firstPid = w.conversationSession.pid;
        GCHECK_EQ_STR(PidFile(), ([NSString stringWithFormat:@"%d", firstPid]));
        GCHECK_EQ_STR(Args(), @"acp\n");   // agent.conversation-sandbox is off
        pane.composer.string = @"stream please";
        GCHECK([pane textView:pane.composer doCommandBySelector:@selector(insertNewline:)]);
        GCHECK_EQ_STR(pane.composer.string, @"");
        GCHECK(w.conversationSession.model.turnRunning());
    });
    MCGuiWait(@"the reply's first chunk shows", 15, ^BOOL { return [Shown() containsString:@"Hello"]; });
    MCGuiStep(@"streamed: the first chunk alone, and Send is Stop", ^{
        MCGuiNote(@"so far: %@", Shown());
        GCHECK([Shown() containsString:@"stream please"]);
        GCHECK(![Shown() containsString:@"from the stand-in"]);
        GCHECK_EQ_STR(pane.sendButton.title, @"Stop");
        GCHECK_EQ_STR(pane.statusLabel.stringValue, @"Antigravity is working…");
        GCHECK_EQ_STR(pane.titleLabel.stringValue, @"Stand-in conversation");
        MCGuiWriteFile([live stringByAppendingPathComponent:@"go"], @"");
    });
    MCGuiWait(@"the rest of the reply", 15, ^BOOL {
        return [Shown() containsString:@"Hello from the stand-in."] && pane.sendButton.title.length &&
               [pane.sendButton.title isEqualToString:@"Send"];
    });
    MCGuiStep(@"the reply whole, and the tool call's row", ^{
        MCGuiNote(@"shown: %@", Shown());
        GCHECK([Shown() containsString:@"Read a.py  done"]);
        GCHECK(pane.statusLabel.hidden);
        pane.composer.string = @"hang on";
        [pane sendPressed:nil];
    });
    MCGuiWait(@"a turn that waits", 15, ^BOOL { return [Shown() containsString:@"Working on it"]; });
    MCGuiStep(@"Stop cancels the turn", ^{
        GCHECK_EQ_STR(pane.sendButton.title, @"Stop");
        [pane sendPressed:nil];
    });
    MCGuiWait(@"the turn ends, stopped", 15, ^BOOL {
        return [Shown() containsString:@"Stopped."] && !w.conversationSession.model.turnRunning();
    });
    MCGuiStep(@"what was said stays; the agent got session/cancel", ^{
        GCHECK([Shown() containsString:@"Working on it"]);
        GCHECK_EQ_STR(pane.sendButton.title, @"Send");
        NSString *got = [NSString stringWithContentsOfFile:[live stringByAppendingPathComponent:@"live.jsonl"]
                                                  encoding:NSUTF8StringEncoding error:nil];
        GCHECK([got containsString:@"\"session/cancel\""]);
        // One button said Stop, the turn's. The agent itself is stopped in
        // the header's menu.
        GCHECK(pane.agentButton.hidden && !pane.menuButton.hidden);
        NSMenu *menu = [pane agentMenu];
        GCHECK(menu.numberOfItems == 4);
        GCHECK_EQ_STR(menu.itemArray[0].title, @"New Conversation");
        GCHECK_EQ_STR(menu.itemArray[1].title, @"Open Past Conversation…");
        GCHECK_EQ_STR(menu.itemArray.lastObject.title, @"Stop Antigravity");
        [menu performActionForItemAtIndex:menu.numberOfItems - 1];
    });
    // The pane draws at most every 80 ms: wait for what it shows.
    MCGuiWait(@"the agent stops", 15, ^BOOL {
        return !w.conversationSession.processRunning && !pane.agentButton.hidden;
    });
    MCGuiStep(@"stopped, said plainly; the conversation stays", ^{
        GCHECK(State() == Acp::Pane::State::Stopped);
        GCHECK_EQ_STR(pane.statusLabel.stringValue, @"Antigravity stopped. Send a message to start it again.");
        GCHECK(kill(firstPid, 0) != 0);
        GCHECK_EQ_STR(pane.agentButton.title, @"Start");
        GCHECK(!pane.menuButton.hidden && [pane agentMenu].numberOfItems == 2);
        GCHECK([Shown() containsString:@"Hello from the stand-in."]);
        // The key with the keyboard in the pane hides it; again, it shows.
        [pane focusComposer];
        GCHECK(MCGuiPressKey(w.window, 34, kCtrlCmd));
        GCHECK(pane.hidden && ![w conversationShown]);
        GCHECK(MCGuiPressKey(w.window, 34, kCtrlCmd));
        GCHECK(!pane.hidden && w.window.firstResponder == pane.composer);
        // A message starts it again, and the conversation goes on in the
        // new process, below what was said.
        pane.composer.string = @"again";
        [pane sendPressed:nil];
    });
    MCGuiWait(@"a new agent answers", 30, ^BOOL { return [Shown() containsString:@"Done."]; });
    MCGuiStep(@"not installed: the configured program is missing", ^{
        GCHECK(w.conversationSession.pid != firstPid);
        GCHECK([Shown() rangeOfString:@"again"].location > [Shown() rangeOfString:@"Hello from"].location);
        [pane agentPressed:nil];   // stop
    });
    MCGuiWait(@"stopped again", 15, ^BOOL { return !w.conversationSession.processRunning; });
    MCGuiStep(@"start a program that is not there", ^{
        MCGuiSetSettings(SettingsFor([dir stringByAppendingPathComponent:@"no-such/corp-agent"]));
        [pane agentPressed:nil];
    });
    MCGuiWait(@"it fails to start", 15, ^BOOL {
        return State() == Acp::Pane::State::NotInstalled && [pane.statusLabel.stringValue hasPrefix:@"corp-agent"];
    });
    MCGuiStep(@"the not-installed message names the program and where to get it", ^{
        MCGuiNote(@"status: %@", pane.statusLabel.stringValue);
        GCHECK_EQ_STR(pane.statusLabel.stringValue,
                      @"corp-agent is not installed, or not on your login shell's PATH. Get it from "
                      @"antigravity.google, or name it in agent.command.");
        GCHECK(!pane.statusLabel.hidden);
        // Not signed in, with the sandbox on.
        MCGuiSetSettings([SettingsFor(authAgent) stringByAppendingString:@"agent.conversation-sandbox = on\n"]);
        [pane agentPressed:nil];
    });
    MCGuiWait(@"the session is refused for want of a login", 30, ^BOOL {
        return State() == Acp::Pane::State::NotSignedIn && !w.conversationSession.processRunning &&
               [pane.statusLabel.stringValue containsString:@"signed in"];
    });
    MCGuiStep(@"the not-signed-in message; the sandbox's word was passed", ^{
        MCGuiNote(@"status: %@", pane.statusLabel.stringValue);
        GCHECK_EQ_STR(pane.statusLabel.stringValue,
                      @"Antigravity is not signed in. Run corp-agent-auth once in a terminal to sign "
                      @"in, then send your message again.");
        GCHECK_EQ_STR(Args(), @"acp\n--sandbox\n");
        MCGuiSetSettings(SettingsFor(liveAgent));
        [pane agentPressed:nil];
    });
    MCGuiWait(@"a good agent again", 30, ^BOOL { return State() == Acp::Pane::State::Ready; });
    MCGuiStep(@"closing the window", ^{
        lastPid = w.conversationSession.pid;
        GCHECK(lastPid > 0 && kill(lastPid, 0) == 0);
        GCHECK_EQ_STR(PidFile(), ([NSString stringWithFormat:@"%d", lastPid]));
        [w.window close];
        w = nil;
        pane = nil;
        MCGuiSetKeyWindow(nil);
    });
    MCGuiWait(@"closing the window ends its agent", 15, ^BOOL {
        return kill(lastPid, 0) != 0 && errno == ESRCH;
    });
    MCGuiStep(@"its pid is gone, reaped", ^{ GCHECK(kill(lastPid, 0) != 0); });

    AcpPermissionSteps(dir, live);
    AcpRenderingSteps(dir, live, liveAgent);
    AcpContextSteps(dir, live, liveAgent);
    AcpSessionSteps(dir, live, liveAgent);
    AcpIdleSteps(dir, live, liveAgent);
    AcpForecastSteps(dir, live, liveAgent);

    MCGuiStep(@"cleared away", ^{
        [[NSFileManager defaultManager] removeItemAtPath:dir error:nil];
        MCGuiSetSettings(@"lsp.enabled = false\n");
    });
}
