// AcpSessions.mm — the `acp` suite's steps for the Antigravity Conversation
// pane's modes and sessions (ConversationModes.h, EditorController+
// Conversation.mm), called from AcpSuite.mm: a window of its own, its agent
// the stand-in under a name that is not agy, offering agy 1.6.1's modes and
// options. What the agent was asked is read from the stand-in's log.
//
// The pickers and their menus, Shift+Tab going past the modes that do not
// ask, a mode that does not ask standing out (under a permission request
// too), the agent's own change of mode, the last mode used in a new
// conversation, Command+. and Command+W with the keyboard in the pane, the
// attention board (the badge, the Agents icon's dot, Control+Command+W)
// without a hook, past conversations in the palette (some, none, a failure,
// an agent without them), leaving a turn that runs, and the conversation
// back after the window was closed and opened, its agent started only when
// the box is used, and gone softly when the agent no longer has it.
// MC_GUI_SNAPSHOTS saves the pictures.
#import "Harness.h"
#import "AppSettings.h"
#import "ControlServer.h"
#import "ConversationAsk.h"
#import "ConversationAskBar.h"
#import "ConversationModes.h"
#import "ConversationPane.h"
#import "ConversationSession.h"
#import "ConversationTranscript.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "Lsp.h"   // MCDiagnosticColor
#import "PalettePanel.h"
#import "SidebarIcons.h"
#import "TerminalAttention.h"
#import "TreeDetails.h"

#include "AcpPane.h"

// The app delegate's (main.mm), which a launch uses for each window.
@protocol AcpWindowOpener
- (EditorController *)openWindowAtPath:(NSString *)path restoring:(NSString *)record;
@end
@interface EditorController (AcpWindowRecord)
- (TabSessions::Window)windowRecordNow;   // +Persistence's
@end

void AcpSessionSteps(NSString *dir, NSString *live, NSString *command);

void AcpSessionSteps(NSString *dir, NSString *live, NSString *command) {
    NSString *folder = [dir stringByAppendingPathComponent:@"sessions"];
    __block EditorController *w = nil;
    __block MCConversationPane *pane = nil;
    __block NSUInteger from = 0;      // the log's lines before a step
    __block NSUInteger tabs = 0;
    __block NSRect frame;
    __block NSString *firstId = nil;
    NSString *const modeKey = @"conversationMode.Antigravity";

    NSString *(^Settings)(NSString *) = ^NSString *(NSString *more) {
        return [NSString stringWithFormat:
            @"lsp.enabled = false\nagent.harness = antigravity\nagent.command = %@\n%@", command, more];
    };
    void (^WriteJson)(NSString *, id) = ^(NSString *name, id value) {
        [[NSJSONSerialization dataWithJSONObject:value options:0 error:nil]
            writeToFile:[live stringByAppendingPathComponent:name] atomically:YES];
    };
    void (^Remove)(NSString *) = ^(NSString *name) {
        [NSFileManager.defaultManager removeItemAtPath:[live stringByAppendingPathComponent:name] error:nil];
    };
    NSArray<NSDictionary *> *(^Log)(void) = ^NSArray<NSDictionary *> * {
        NSMutableArray *out = [NSMutableArray array];
        NSString *log = [NSString stringWithContentsOfFile:[live stringByAppendingPathComponent:@"live.jsonl"]
                                                  encoding:NSUTF8StringEncoding error:nil];
        for (NSString *line in [log componentsSeparatedByString:@"\n"]) {
            NSData *d = [line dataUsingEncoding:NSUTF8StringEncoding];
            id m = d.length ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
            if (m) [out addObject:m];
        }
        return out;
    };
    // What the agent was asked since `from`: "session/new session/set_mode:auto ...".
    NSString *(^Asked)(void) = ^NSString * {
        NSMutableArray *out = [NSMutableArray array];
        NSArray<NSDictionary *> *log = Log();
        for (NSUInteger i = from; i < log.count; i++) {
            NSString *m = log[i][@"method"];
            if (!m) continue;
            NSDictionary *p = log[i][@"params"];
            NSString *what = p[@"modeId"] ?: p[@"configId"] ? p[@"modeId"] ?: p[@"value"] : nil;
            m = [m stringByReplacingOccurrencesOfString:@"session/" withString:@""];
            [out addObject:what ? [NSString stringWithFormat:@"%@:%@", m, what] : m];
        }
        return [out componentsJoinedByString:@" "];
    };
    void (^Mark)(void) = ^{ from = Log().count; };
    NSString *(^Shown)(void) = ^NSString * { return pane.transcript.string ?: @""; };
    // The pickers as their buttons say them.
    NSString *(^Pickers)(void) = ^NSString * {
        [pane redraw];
        NSMutableArray *out = [NSMutableArray array];
        for (NSButton *b in pane.modesView.buttons) [out addObject:b.accessibilityLabel ?: @""];
        return [out componentsJoinedByString:@" | "];
    };
    BOOL (^StandsOut)(void) = ^BOOL {
        NSButton *b = pane.modesView.buttons.firstObject;
        return b.image != nil && [b.contentTintColor isEqual:MCDiagnosticColor(2)];
    };
    const Acp::Pane &(^Model)(void) = ^const Acp::Pane &{ return w.conversationSession.model; };
    BOOL (^Ready)(void) = ^BOOL {
        return w.conversationSession.processRunning && Model().state() == Acp::Pane::State::Ready &&
               Model().canSubmit() && !Model().switching();
    };
    void (^Key)(unsigned short, NSString *, NSEventModifierFlags) =
        ^(unsigned short code, NSString *s, NSEventModifierFlags flags) {
            if (MCGuiPressKey(w.window, code, flags)) return;
            [(NSView *)w.window.firstResponder
                keyDown:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
                                    modifierFlags:flags timestamp:NSProcessInfo.processInfo.systemUptime
                                     windowNumber:w.window.windowNumber context:nil characters:s
                      charactersIgnoringModifiers:s isARepeat:NO keyCode:code]];
        };
    void (^ShiftTab)(void) = ^{ Key(48, @"\x19", NSEventModifierFlagShift); };
    void (^Send)(NSString *) = ^(NSString *text) {
        [pane focusComposer];
        pane.composer.string = text;
        [pane sendPressed:nil];
    };
    void (^Picture)(NSString *) = ^(NSString *name) {
        [pane redraw];
        [pane layoutSubtreeIfNeeded];
        MCGuiSnapshot(pane, name);
    };
    NSString *(^Badge)(void) = ^NSString * { return NSApp.dockTile.badgeLabel ?: @""; };
    NSArray<NSString *> *(^Listed)(void) = ^NSArray<NSString *> * {
        NSView *p = MCCommandPaletteIn(w.window);
        return p ? MCCommandPaletteLabels(p) : nil;
    };
    void (^OpenWindow)(void) = ^{
        w = [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:folder];
        GCHECK(w != nil);
        MCGuiSetKeyWindow(w.window);
        pane = w.conversationPane;
    };

    MCGuiStep(@"a window whose agent offers modes and options", ^{
        MCGuiSetSettings(Settings(@""));
        MCGuiWriteFile([folder stringByAppendingPathComponent:@"a.py"], @"print(1)\n");
        [MCAppDefaults() removeObjectForKey:modeKey];
        // agy 1.6.1's own answer to session/new.
        NSString *path = [MCGuiBuildDir().stringByDeletingLastPathComponent
            stringByAppendingPathComponent:@"tests/fixtures/antigravity/acp/read-edit.jsonl"];
        NSDictionary *setup = nil;
        for (NSString *line in [[NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil]
                 componentsSeparatedByString:@"\n"]) {
            NSData *d = [line dataUsingEncoding:NSUTF8StringEncoding];
            NSDictionary *m = d.length ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
            NSDictionary *r = m[@"msg"][@"result"];
            if ([r isKindOfClass:NSDictionary.class] && r[@"modes"] && !setup)
                setup = @{@"modes": r[@"modes"], @"configOptions": r[@"configOptions"], @"models": r[@"models"]};
        }
        GCHECK(setup != nil);
        WriteJson(@"setup.json", setup);
        // A mutible started from a mutible's terminal: the agent must not
        // carry that terminal's name to its hooks.
        MCSetEnv("MUTIBLE_TERMINAL_ID", "1");
        MCSetEnv("MUTIBLE_PID", "1");
        OpenWindow();
        [w openFileAtPath:[folder stringByAppendingPathComponent:@"a.py"]];
        GCHECK(pane == nil && [w conversationNumber] == 0);
        Mark();
        [w toggleConversation:nil];
        pane = w.conversationPane;
    });
    MCGuiWait(@"ready", 30, ^BOOL { return Ready(); });
    MCGuiStep(@"the pickers, from what the agent offers", ^{
        MCSetEnv("MUTIBLE_TERMINAL_ID", nullptr);
        MCSetEnv("MUTIBLE_PID", nullptr);
        NSString *env = [NSString stringWithContentsOfFile:[live stringByAppendingPathComponent:@"env.txt"]
                                                  encoding:NSUTF8StringEncoding error:nil];
        MCGuiNote(@"the agent's MUTIBLE_ variables: %@", env);
        GCHECK(env && ![env containsString:@"MUTIBLE_TERMINAL_ID"] && ![env containsString:@"MUTIBLE_PID"]);
        GCHECK_EQ_STR(Asked(), @"initialize new");
        GCHECK_EQ_STR(Pickers(), @"Mode: Default | Gemini Helium | Thinking Level: High");
        [pane layoutSubtreeIfNeeded];
        GCHECK(!StandsOut() && !pane.modesView.hidden);
        GCHECK(NSMinY(pane.modesView.frame) >= NSMaxY(pane.composer.enclosingScrollView.frame));
        NSMenu *m = [pane.modesView menuOfButton:0];
        GCHECK(m.numberOfItems == 4 && m.itemArray[0].state == NSControlStateValueOn);
        GCHECK([m.itemArray[3].attributedTitle.string containsString:@"Plan\nPlan carefully"]);
        GCHECK(!m.itemArray[0].image && m.itemArray[1].image && m.itemArray[2].image && !m.itemArray[3].image);
        // Shift+Tab to Plan, past the two that do not ask.
        Mark();
        [pane focusComposer];
        ShiftTab();
        GCHECK_EQ_STR(Pickers(), @"Mode: Default → Accept edits | Gemini Helium | Thinking Level: High");
        GCHECK(StandsOut());
        ShiftTab();
        ShiftTab();
        GCHECK_EQ_STR(Pickers(), @"Mode: Default → Plan | Gemini Helium | Thinking Level: High");
        GCHECK(w.window.firstResponder == pane.composer);
    });
    MCGuiWait(@"Plan is on", 10, ^BOOL { return [Pickers() hasPrefix:@"Mode: Plan |"]; });
    MCGuiStep(@"only Plan was asked for; another model from its menu", ^{
        GCHECK_EQ_STR(Asked(), @"set_mode:plan");
        GCHECK(!StandsOut());
        GCHECK_EQ_STR([MCAppDefaults() stringForKey:modeKey], @"plan");
        [[pane.modesView menuOfButton:1] performActionForItemAtIndex:1];
    });
    MCGuiWait(@"the model is another", 10, ^BOOL { return [Pickers() containsString:@"| Gemini Hydrogen |"]; });
    MCGuiStep(@"Auto from the menu", ^{
        [[pane.modesView menuOfButton:0] performActionForItemAtIndex:2];
    });
    MCGuiWait(@"Auto is on", 10, ^BOOL { return [Pickers() hasPrefix:@"Mode: Auto |"]; });
    MCGuiStep(@"it stands out", ^{
        GCHECK(StandsOut());
        GCHECK([pane.modesView.buttons[0].toolTip containsString:@"without asking you"]);
        WriteJson(@"play.json", @[
            @{@"say": @"I read `a.py`. It prints 1."},
            @{@"update": @{@"sessionUpdate": @"session_info_update", @"title": @"What a.py prints"}}]);
        Send(@"What does a.py print?");
    });
    MCGuiWait(@"answered", 15, ^BOOL { return Ready() && [Shown() containsString:@"It prints 1."]; });
    MCGuiStep(@"a permission request keeps the mode on show", ^{
        Picture(@"sessions-dark");
        firstId = @(Model().sessionId().c_str());
        WriteJson(@"ask.json", @[@{@"toolCall": @{@"kind": @"execute", @"title": @"Run make",
                                                  @"rawInput": @{@"CommandLine": @"make"}}}]);
        Send(@"ask");
    });
    MCGuiWait(@"it asks", 15, ^BOOL { return w.conversationAsk.showing && pane.asking; });
    MCGuiStep(@"the bar over the pickers; the board knows without a hook", ^{
        [pane redraw];
        [pane layoutSubtreeIfNeeded];
        GCHECK(!pane.modesView.hidden && !w.conversationAsk.bar.hidden);
        GCHECK(NSMaxY(w.conversationAsk.bar.frame) <= NSMinY(pane.modesView.frame) &&
               NSMaxY(pane.modesView.frame) <= NSHeight(pane.bounds));
        Picture(@"sessions-ask");
        MCTerminalAttention *att = [MCTerminalAttention shared];
        GCHECK([att markForPane:[w conversationNumber]] == MCAttentionWaiting && att.waitingCount == 1);
        GCHECK_EQ_STR(Badge(), @"1");
        GCHECK([w.sidebarHost.iconBar dotForPanel:MCSidebarPanelAgents]);
        GCHECK([att paneForSession:firstId] == [w conversationNumber]);
        // Command+W in the pane hides it and closes no tab.
        tabs = [w tabs].count;
        [w focusConversation];
        GCHECK([w focusedCloseTarget] == 5);
        [w closeFocused:nil];
        GCHECK(pane.hidden && [w tabs].count == tabs);
        GCHECK(w.window.firstResponder == w.textView && w.conversationSession.processRunning);
        GCHECK([w focusedCloseTarget] == 3);
        // Control+Command+W goes to it.
        GCHECK(MCGuiPressKey(w.window, 13 /* W */, NSEventModifierFlagCommand | NSEventModifierFlagControl));
        GCHECK(!pane.hidden && [w conversationHasKeyboard]);
        // Command+. stops the turn from the bar as well.
        Mark();
        GCHECK(MCGuiPressKey(w.window, 47 /* . */, NSEventModifierFlagCommand));
    });
    MCGuiWait(@"the turn is stopped", 15, ^BOOL { return Ready() && !pane.asking; });
    MCGuiStep(@"nothing waits; Command+. leaves a draft alone", ^{
        GCHECK_EQ_STR(Asked(), @"cancel");
        GCHECK([MCTerminalAttention shared].waitingCount == 0 && !Badge().length);
        GCHECK(![w.sidebarHost.iconBar dotForPanel:MCSidebarPanelAgents]);
        Send(@"hang on");
        pane.composer.string = @"my draft";
    });
    MCGuiWait(@"it works", 15, ^BOOL { return [Shown() containsString:@"Working on it"]; });
    MCGuiStep(@"Command+. with the keyboard in the box", ^{
        GCHECK([MCTerminalAttention shared].waitingCount == 0);
        [pane focusComposer];
        GCHECK(MCGuiPressKey(w.window, 47, NSEventModifierFlagCommand));
        GCHECK_EQ_STR(pane.composer.string, @"my draft");
    });
    MCGuiWait(@"stopped", 15, ^BOOL { return Ready(); });
    MCGuiStep(@"with nothing running it does nothing; in the editor it is Quick Fix's", ^{
        Mark();
        GCHECK(MCGuiPressKey(w.window, 47, NSEventModifierFlagCommand));
        GCHECK_EQ_STR(pane.composer.string, @"my draft");
        GCHECK([w validateMenuItem:[[NSMenuItem alloc] initWithTitle:@"" action:@selector(stopAgentTurn:)
                                                       keyEquivalent:@""]]);
        [w.window makeFirstResponder:w.textView];
        GCHECK([w validateMenuItem:[[NSMenuItem alloc] initWithTitle:@"" action:@selector(stopAgentTurn:)
                                                       keyEquivalent:@""]] == NO);
        // Done while the window is another's: a mark until it is looked at.
        MCGuiSetKeyWindow(MCGuiControllers().firstObject.window == w.window
                              ? MCGuiControllers().lastObject.window : MCGuiControllers().firstObject.window);
        [w.conversationSession submit:@"a word"];
    });
    MCGuiWait(@"answered in the background", 15, ^BOOL { return Ready(); });
    MCGuiStep(@"done, then seen", ^{
        MCTerminalAttention *att = [MCTerminalAttention shared];
        if (MCGuiControllers().count > 1)
            GCHECK([att markForPane:[w conversationNumber]] == MCAttentionDone);
        MCGuiSetKeyWindow(w.window);
        [w conversationLookedAt];
        GCHECK([att markForPane:[w conversationNumber]] == MCAttentionNone);
        // The agent's own change of mode is said and not remembered.
        WriteJson(@"play.json", @[@{@"update": @{@"sessionUpdate": @"current_mode_update",
                                                 @"currentModeId": @"plan"}}]);
        Send(@"switch yourself");
    });
    MCGuiWait(@"said in the conversation", 15, ^BOOL {
        return [Shown() containsString:@"Antigravity changed the mode to Plan."] && Ready();
    });
    MCGuiStep(@"an edit in the folder made without a request", ^{
        // agy 1.6.1's Default did this (acp/live-default.jsonl): a mode
        // that says it asks is marked once it is seen not to.
        GCHECK([Pickers() hasPrefix:@"Mode: Plan |"] && !StandsOut());
        NSString *file = [folder stringByAppendingPathComponent:@"a.py"];
        WriteJson(@"play.json", @[
            @{@"update": @{@"sessionUpdate": @"tool_call", @"toolCallId": @"unasked-1", @"title": @"File a.py",
                           @"kind": @"edit", @"status": @"in_progress", @"locations": @[@{@"path": file}]}},
            @{@"update": @{@"sessionUpdate": @"tool_call_update", @"toolCallId": @"unasked-1",
                           @"status": @"completed"}},
            @{@"say": @"Changed a.py."}]);
        Send(@"change a.py");
    });
    MCGuiWait(@"the mode is marked", 15, ^BOOL {
        return Ready() && [Shown() containsString:@"Changed a.py."];
    });
    MCGuiStep(@"said once, and the button, its tip and its menu show it", ^{
        MCGuiNote(@"shown: %@", Shown());
        NSString *said = @"Antigravity edited a.py without asking you. In Plan mode it does not ask "
                         @"before every edit, so the mode is marked.";
        GCHECK([Shown() containsString:said]);
        GCHECK(StandsOut());
        GCHECK([pane.modesView.buttons[0].toolTip containsString:@"It edited a file without asking you here"]);
        NSMenu *m = [pane.modesView menuOfButton:0];
        GCHECK(m.numberOfItems == 4 && !m.itemArray[0].image && m.itemArray[3].image);
        Picture(@"sessions-unasked");
    });

    // ---- another conversation
    MCGuiStep(@"New Conversation starts in the last mode picked, before its first prompt", ^{
        GCHECK([Pickers() hasPrefix:@"Mode: Plan |"]);
        GCHECK_EQ_STR([MCAppDefaults() stringForKey:modeKey], @"auto");
        Mark();
        [w newConversation:nil];
        Send(@"stay a while");
        GCHECK(Model().switching());
    });
    MCGuiWait(@"answered there", 15, ^BOOL { return Ready() && [Shown() containsString:@"Done."]; });
    MCGuiStep(@"its own rows, and what was asked in order", ^{
        GCHECK_EQ_STR(Asked(), @"new set_mode:auto prompt");
        GCHECK([Pickers() hasPrefix:@"Mode: Auto |"] && StandsOut());
        GCHECK(![Shown() containsString:@"What does a.py print?"]);
        GCHECK(pane.titleLabel.stringValue.length == 0);
        // A turn that runs is asked about: Cancel keeps it.
        Send(@"hang on");
    });
    MCGuiWait(@"it works again", 15, ^BOOL { return [Shown() containsString:@"Working on it"]; });
    MCGuiStep(@"Open Past Conversation… while it works", ^{
        Mark();
        [w openPastConversation:nil];
    });
    MCGuiWait(@"the folder's conversations are listed", 15, ^BOOL { return Listed() != nil; });
    MCGuiStep(@"by title, with their age; Cancel leaves the turn", ^{
        MCGuiNote(@"listed: %@; %@", Listed(), MCCommandPaletteKeys(MCCommandPaletteIn(w.window)));
        GCHECK_EQ_STR(Asked(), @"list");
        GCHECK([Listed() isEqualToArray:@[@"What a.py prints"]]);
        GCHECK_EQ_STR(MCCommandPaletteKeys(MCCommandPaletteIn(w.window)).firstObject, @"now");
        MCGuiSnapshot(w.window.contentView, @"sessions-past");
        MCGuiAnswerAlerts(@[@(NSAlertSecondButtonReturn)]);
        NSTextField *f = MCCommandPaletteField(MCCommandPaletteIn(w.window));
        [(NSTextView *)f.currentEditor doCommandBySelector:@selector(insertNewline:)];
        GCHECK(MCCommandPaletteIn(w.window) == nil);
        GCHECK(Model().turnRunning() && !Model().switching());
        GCHECK_EQ_STR(Asked(), @"list");
        [w openPastConversation:nil];
    });
    MCGuiWait(@"listed again", 15, ^BOOL { return Listed().count == 1; });
    MCGuiStep(@"Leave stops the turn and opens it", ^{
        MCGuiAnswerAlerts(@[@(NSAlertFirstButtonReturn)]);
        NSTextField *f = MCCommandPaletteField(MCCommandPaletteIn(w.window));
        [(NSTextView *)f.currentEditor doCommandBySelector:@selector(insertNewline:)];
    });
    MCGuiWait(@"the past conversation is on show", 15, ^BOOL {
        return Ready() && [Shown() containsString:@"What does a.py print?"];
    });
    MCGuiStep(@"its rows, its title, and the mode the agent gives it", ^{
        MCGuiNote(@"asked: %@", Asked());
        GCHECK([Asked() hasSuffix:@"cancel load"]);
        [pane redraw];
        GCHECK_EQ_STR(pane.titleLabel.stringValue, @"What a.py prints");
        GCHECK([Shown() containsString:@"It prints 1."] && ![Shown() containsString:@"stay a while"]);
        GCHECK([Pickers() hasPrefix:@"Mode: Default |"] && !StandsOut());
        GCHECK_EQ_STR(@(Model().sessionId().c_str()), firstId);
        // Narrow: every picker still there, on more lines.
        frame = pane.frame;
        const CGFloat tall = NSHeight(pane.modesView.frame);
        pane.frame = NSMakeRect(NSMinX(frame), NSMinY(frame), 220, NSHeight(frame));
        [pane layoutSubtreeIfNeeded];
        GCHECK(NSHeight(pane.modesView.frame) > tall);
        for (NSButton *b in pane.modesView.buttons)
            GCHECK(NSMaxX(b.frame) <= NSWidth(pane.modesView.bounds) + 1 &&
                   NSMaxY(b.frame) <= NSHeight(pane.modesView.bounds) + 1);
        // A refusal is said in the list, not in the conversation.
        WriteJson(@"refuse.json", @{@"session/list": @"database is locked"});
        [w openPastConversation:nil];
    });
    MCGuiWait(@"the palette comes for a failure too", 15, ^BOOL { return MCCommandPaletteIn(w.window) != nil; });
    MCGuiStep(@"it says so; light and narrow", ^{
        GCHECK(Listed().count == 0 ||
               [[Listed() componentsJoinedByString:@" "] containsString:@"database is locked"]);
        GCHECK(![Shown() containsString:@"database is locked"]);
        MCGuiSnapshot(w.window.contentView, @"sessions-past-failed");
        [(NSTextView *)MCCommandPaletteField(MCCommandPaletteIn(w.window)).currentEditor
            doCommandBySelector:@selector(cancelOperation:)];
        Remove(@"refuse.json");
        [[pane.modesView menuOfButton:0] performActionForItemAtIndex:1];
    });
    MCGuiWait(@"Accept edits", 10, ^BOOL { return [Pickers() hasPrefix:@"Mode: Accept edits |"]; });
    MCGuiStep(@"light", ^{
        MCGuiSetSettings(Settings(@"theme = light-modern\n"));
        [w applyConversationColors];
        pane.frame = NSMakeRect(NSMinX(frame), NSMinY(frame), 220, NSHeight(frame));
        Picture(@"sessions-narrow-light");
        pane.frame = frame;
        Picture(@"sessions-light");
        MCGuiSetSettings(Settings(@""));
        [w applyConversationColors];
        [w.conversationSession stop];
    });

    // ---- the window closed and opened again
    MCGuiWait(@"the agent stopped", 15, ^BOOL { return !w.conversationSession.processRunning; });
    MCGuiStep(@"the window closed, and its folder opened again", ^{
        [w.window close];
        Mark();
        OpenWindow();
        GCHECK(pane != nil && !pane.hidden && [w conversationShown]);
        [pane redraw];
        GCHECK_EQ_STR(pane.titleLabel.stringValue, @"What a.py prints");
        MCGuiNote(@"status: %@", pane.statusLabel.stringValue);
        GCHECK([pane.statusLabel.stringValue containsString:@"to open this conversation again"]);
        GCHECK(!w.conversationSession.processRunning && w.conversationSession.pid == 0);
        GCHECK(w.window.firstResponder != pane.composer);
        Picture(@"sessions-back");
    });
    // Time is the condition: nothing may start by itself.
    MCGuiPause(0.5);
    MCGuiStep(@"no agent until the box is used", ^{
        GCHECK(w.conversationSession.pid == 0 && !Asked().length);
        [pane focusComposer];
        GCHECK(w.conversationSession.processRunning);
    });
    MCGuiWait(@"the conversation is back", 30, ^BOOL {
        return Ready() && [Shown() containsString:@"It prints 1."];
    });
    MCGuiStep(@"with session/load alone, and no new one made", ^{
        GCHECK_EQ_STR(Asked(), @"initialize load");
        // A second window on the folder leaves the conversation to this
        // one: two agents would write one session.
        id<MCControlAppHost> app = (id<MCControlAppHost>)NSApp.delegate;
        EditorController *second = [app controlOpenWindowAtPath:folder];
        GCHECK(second && second != w && !second.conversationPane && [second conversationRecord].id.empty());
        [second.window close];
        // As the next launch brings the window back, from its own record.
        NSString *record = @(TabSessions::encodeWindows({[w windowRecordNow]}).c_str());
        MCGuiSetKeyWindow(nil);
        [w.window close];
        w = [(id<AcpWindowOpener>)app openWindowAtPath:folder restoring:record];
        MCGuiSetKeyWindow(w.window);
        pane = w.conversationPane;
        GCHECK(pane && !pane.hidden && w.conversationSession.pid == 0);
        GCHECK_EQ_STR(pane.titleLabel.stringValue, @"What a.py prints");
        // Hidden, the pane keeps its place in the session.
        [w hideConversationPane];
        [w.window close];
        // The agent loses it.
        Remove(@"sessions.json");
        Mark();
        OpenWindow();
        GCHECK(pane == nil && ![w conversationShown]);
        GCHECK_EQ_STR(@([w conversationRecord].id.c_str()), firstId);
        [w toggleConversation:nil];
        pane = w.conversationPane;
    });
    MCGuiWait(@"a new one in its place", 30, ^BOOL { return Ready(); });
    MCGuiStep(@"said, and the window goes on", ^{
        [pane redraw];
        MCGuiNote(@"shown: %@", Shown());
        GCHECK([Shown() containsString:@"“What a.py prints” could not be opened: session not found. This is a "
                                       @"new conversation."]);
        GCHECK_EQ_STR(Asked(), @"initialize load new set_mode:accept-edits");
        // An agent that lists none.
        [w openPastConversation:nil];
    });
    MCGuiWait(@"nothing to list", 15, ^BOOL { return MCCommandPaletteIn(w.window) != nil; });
    MCGuiStep(@"an empty list says so; then an agent without the ability", ^{
        MCGuiNote(@"empty: %@", Listed());
        MCGuiSnapshot(w.window.contentView, @"sessions-past-none");
        GCHECK(Model().past().message == "No past conversations in this folder.");
        [(NSTextView *)MCCommandPaletteField(MCCommandPaletteIn(w.window)).currentEditor
            doCommandBySelector:@selector(cancelOperation:)];
        WriteJson(@"sessioncaps.json", @{});
        [w.conversationSession stop];
    });
    MCGuiWait(@"stopped once more", 15, ^BOOL { return !w.conversationSession.processRunning; });
    MCGuiStep(@"asked while no agent runs", ^{ [w openPastConversation:nil]; });
    MCGuiWait(@"it started, and says it has none to offer", 30, ^BOOL {
        return MCCommandPaletteIn(w.window) != nil && Ready();
    });
    MCGuiStep(@"closed", ^{
        GCHECK(Model().past().message == "Antigravity does not offer its past conversations.");
        for (NSString *n in @[@"sessioncaps.json", @"setup.json", @"ask.json"]) Remove(n);
        [MCAppDefaults() removeObjectForKey:modeKey];
        const NSInteger number = [w conversationNumber];
        [w.window close];
        GCHECK([[MCTerminalAttention shared] markForPane:number] == MCAttentionNone);
        w = nil;
        pane = nil;
        MCGuiSetKeyWindow(nil);
    });
}
