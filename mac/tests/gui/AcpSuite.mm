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
// with Stop, the agent stopped and started from the header, the key hiding
// the pane and showing it again, the not-installed and not-signed-in
// messages (with agent.conversation-sandbox's --sandbox), and closing the
// window ending the agent, checked by its recorded pid.
// Never the real agy.
#import "Harness.h"
#import "AcpProcess.h"
#import "AppSettings.h"
#import "ControlServer.h"   // MCControlAppHost
#import "ConversationPane.h"
#import "ConversationSession.h"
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
        GCHECK([Shown() containsString:@"▸ Read  File a.py  · done"]);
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
        // The header's Stop ends the agent itself.
        GCHECK_EQ_STR(pane.agentButton.title, @"Stop");
        [pane agentPressed:nil];
    });
    // The pane draws at most every 80 ms: wait for what it shows.
    MCGuiWait(@"the agent stops", 15, ^BOOL {
        return !w.conversationSession.processRunning && [pane.agentButton.title isEqualToString:@"Start"];
    });
    MCGuiStep(@"stopped, said plainly; the conversation stays", ^{
        GCHECK(State() == Acp::Pane::State::Stopped);
        GCHECK_EQ_STR(pane.statusLabel.stringValue, @"Antigravity stopped. Send a message to start it again.");
        GCHECK(kill(firstPid, 0) != 0);
        GCHECK_EQ_STR(pane.agentButton.title, @"Start");
        GCHECK([Shown() containsString:@"Hello from the stand-in."]);
        // The key with the keyboard in the pane hides it; again, it shows.
        [pane focusComposer];
        GCHECK(MCGuiPressKey(w.window, 34, kCtrlCmd));
        GCHECK(pane.hidden && ![w conversationShown]);
        GCHECK(MCGuiPressKey(w.window, 34, kCtrlCmd));
        GCHECK(!pane.hidden && w.window.firstResponder == pane.composer);
        // A message starts it again, below what was said.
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
    MCGuiStep(@"its pid is gone, reaped", ^{
        GCHECK(kill(lastPid, 0) != 0);
        [[NSFileManager defaultManager] removeItemAtPath:dir error:nil];
        MCGuiSetSettings(@"lsp.enabled = false\n");
    });
}
