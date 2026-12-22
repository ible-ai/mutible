// AttentionSuite.mm — `make guitest SUITES=attention`: "Waiting for you" on
// the right terminal tab (spec feature 7). Every terminal's environment
// (MUTIBLE_TERMINAL_ID, MUTIBLE_PID), `mutible notify --from-hook` run
// from inside a terminal and from outside, the tab's orange and green dots
// and its tooltip, the Dock badge across windows, typing clearing a mark,
// Ctrl+Cmd+W, the session recorded for the Agents panel's Show Terminal and
// for paths the session printed, and `mutible hooks --install` on a
// scratch settings file; and the app's own offer of the hooks: the bar a
// stand-in `claude` brings over the terminals, Turn On's question and its
// write with a backup, a second press that changes nothing, and the Agents
// panel's line. Round 13's two sessions: a reply ending in a question
// (Stop), AskUserQuestion (PreToolUse) and a permission prompt
// (PermissionRequest) mark the tab at once, the Agents row says "waiting
// for you" or "done" as the tab's dot does, and only the answer clears it.
// Antigravity (AntigravityHooks.h), as a tool under another name
// (agent.harness = antigravity, agent.command naming `corp-agent`, and
// agent.antigravity-home a folder other than ~/.gemini): the bar the
// stand-in brings, its hook merged into that folder's config/hooks.json
// beside a user's hook, the dots `mutible notify --from-antigravity-hook`
// sets (Stop, PreInvocation, ask_question and its answer, ask_permission
// and its answer; the old --from-agy-hook too), the menu's undo, and a
// hook of the old spelling counted as installed.
//
// The world is scratch: its own folder and window, a transcripts folder and
// temp root named through MUTIBLE_CLAUDE_PROJECTS and MUTIBLE_CLAUDE_TMP,
// Claude Code's settings under the harness's scratch HOME (and a scratch
// CLAUDE_CONFIG_DIR). The real ~/.claude and ~/.gemini are never read or
// written.
#import "Harness.h"
#import "EditorController.h"
#import "AgentWindow.h"
#import "AgentsPanel.h"
#import "AntigravityHooksOffer.h"
#import "ClaudeHooksOffer.h"
#import "InstallPanel.h"
#import "ControlServer.h"
#import "SidebarIcons.h"
#import "TabStrip.h"
#import "Terminal.h"
#import "TerminalAttention.h"
#import "TerminalPanel.h"
#include "AntigravityHooks.h"
#include "ControlProtocol.h"   // prettyJson
#include <string>
#include <sys/stat.h>
#include <unistd.h>

@interface TerminalView (AttentionSuite)
- (MCTermLink *)linkInLine:(const std::string &)line atByte:(size_t)byte;
@end

namespace {

NSString *gDir, *gReal, *gProjects, *gTmp, *gPad, *gOther;
NSString *const kSid = @"5e55a0b1-7a1e-4c3e-9f00-000000000777";
NSString *const kSid2 = @"5e55a0b1-7a1e-4c3e-9f00-000000000888";

NSString *CLI() { return [MCGuiBuildDir() stringByAppendingPathComponent:@"mutible-cli"]; }

NSString *Real(NSString *p) {
    char buf[PATH_MAX];
    return p && realpath(p.fileSystemRepresentation, buf) ? @(buf) : p;
}

NSString *JSONText(id obj) {
    NSData *d = [NSJSONSerialization dataWithJSONObject:obj options:0 error:nil];
    return [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding];
}

EditorController *Win(NSString *root) {
    for (EditorController *c in MCGuiControllers())
        if ([c.rootPath isEqualToString:root]) return c;
    return nil;
}

MCTerminalPanel *Panel(EditorController *c) { return [c valueForKey:@"terminalPanel"]; }
MCTabStrip *Strip(EditorController *c) { return [Panel(c) valueForKey:@"strip"]; }

MCTabStripItem *Item(EditorController *c, NSUInteger tab) {
    NSArray<MCTabStripItem *> *items = Strip(c).items;
    return tab < items.count ? items[tab] : nil;
}

NSString *Badge() { return NSApp.dockTile.badgeLabel ?: @""; }

NSString *Hook(NSString *event, NSString *message) {
    NSMutableDictionary *d = [@{@"hook_event_name": event, @"session_id": kSid,
                                @"transcript_path": [gProjects stringByAppendingFormat:@"/proj/%@.jsonl", kSid],
                                @"cwd": gReal, @"permission_mode": @"default"} mutableCopy];
    if (message) d[@"message"] = message;
    return JSONText(d);
}

// A hook file in the scratch folder, for `< file`.
NSString *HookFile(NSString *name, NSString *event, NSString *message) {
    NSString *p = [MCGuiScratch() stringByAppendingFormat:@"/attention-%@.json", name];
    MCGuiWriteFile(p, Hook(event, message));
    return p;
}

// The same with fields of a hook's own (tool_name, tool_input,
// last_assistant_message), for session `sid`.
NSString *HookFileWith(NSString *name, NSDictionary *fields, NSString *sid) {
    NSMutableDictionary *d = [@{@"session_id": sid,
                                @"transcript_path": [gProjects stringByAppendingFormat:@"/proj/%@.jsonl", sid],
                                @"cwd": gReal, @"permission_mode": @"default"} mutableCopy];
    [d addEntriesFromDictionary:fields];
    NSString *p = [MCGuiScratch() stringByAppendingFormat:@"/attention-%@.json", name];
    MCGuiWriteFile(p, JSONText(d));
    return p;
}

NSString *Quote(NSString *s) {
    return [NSString stringWithFormat:@"'%@'", [s stringByReplacingOccurrencesOfString:@"'"
                                                                           withString:@"'\\''"]];
}

// `mutible notify --from-hook < file` as Claude Code runs it in `t`: with
// t's MUTIBLE_TERMINAL_ID and MUTIBLE_PID. `then` gets the exit status.
void RunHook(TerminalView *t, NSString *file, void (^then)(int status)) {
    NSDictionary *env = @{@"MUTIBLE_TERMINAL_ID": [NSString stringWithFormat:@"%ld", (long)t.terminalID],
                          @"MUTIBLE_PID": [NSString stringWithFormat:@"%d", getpid()]};
    NSString *cmd = [NSString stringWithFormat:@"%@ notify --from-hook < %@", Quote(CLI()), Quote(file)];
    MCGuiRunProcess(@[@"/bin/sh", @"-c", cmd], env, ^(int status, NSString *, NSString *) {
        then(status);
    });
}

// The environment a hook run outside any mutible terminal would have.
NSDictionary *NoVariables() { return @{@"MUTIBLE_TERMINAL_ID": @"", @"MUTIBLE_PID": @""}; }

void BuildWorld() {
    gDir = [MCGuiScratch() stringByAppendingPathComponent:@"attention-proj"];
    gOther = [MCGuiScratch() stringByAppendingPathComponent:@"attention-other"];
    [NSFileManager.defaultManager createDirectoryAtPath:gOther withIntermediateDirectories:YES
                                             attributes:nil error:nil];
    MCGuiWriteFile([gDir stringByAppendingPathComponent:@"README.md"], @"# attention\n");
    gReal = Real(gDir);
    // A session of Claude Code's in this folder, its scratchpad, and a
    // worktree another agent left with a file of the same name.
    gProjects = [MCGuiScratch() stringByAppendingPathComponent:@"attention-projects"];
    gTmp = [MCGuiScratch() stringByAppendingPathComponent:@"attention-ctmp"];
    NSISO8601DateFormatter *f = [NSISO8601DateFormatter new];
    NSString *line = JSONText(@{@"type": @"user", @"sessionId": kSid, @"cwd": gReal,
                                @"timestamp": [f stringFromDate:[NSDate date]], @"version": @"9.9.9",
                                @"gitBranch": @"main",
                                @"message": @{@"role": @"user", @"content": @"Wait for me in tab two"}});
    MCGuiWriteFile([gProjects stringByAppendingFormat:@"/proj/%@.jsonl", kSid],
                   [line stringByAppendingString:@"\n"]);
    // A second session, which runs in terminal 3.
    NSString *line2 = JSONText(@{@"type": @"user", @"sessionId": kSid2, @"cwd": gReal,
                                 @"timestamp": [f stringFromDate:[NSDate date]], @"version": @"9.9.9",
                                 @"gitBranch": @"main",
                                 @"message": @{@"role": @"user", @"content": @"Second session in tab three"}});
    MCGuiWriteFile([gProjects stringByAppendingFormat:@"/proj/%@.jsonl", kSid2],
                   [line2 stringByAppendingString:@"\n"]);
    gPad = [gTmp stringByAppendingFormat:@"/proj/%@/scratchpad", kSid];
    MCGuiWriteFile([gPad stringByAppendingPathComponent:@"notes/r.md"], @"one\ntwo\nthree\n");
    MCGuiWriteFile([gDir stringByAppendingPathComponent:@".claude/worktrees/agent-zz/notes/r.md"],
                   @"another agent's\n");
    MCSetEnv("MUTIBLE_CLAUDE_PROJECTS", gProjects.fileSystemRepresentation);
    MCSetEnv("MUTIBLE_CLAUDE_TMP", gTmp.fileSystemRepresentation);
}

// The sidebar's row of icons (the Agents icon carries the orange dot).
MCSidebarIconBar *AgentsIcon(EditorController *c) {
    return ((MCSidebarHost *)[c valueForKey:@"sidebarHost"]).iconBar;
}

MCAgentsPanel *AgentsOf(EditorController *c) {
    return ((MCAgentWindow *)[c valueForKey:@"agents"]).panel;
}

// The Agents panel's row for the session named `name` ("S 0 <state> ..."),
// nil when it is not shown.
NSString *RowFor(EditorController *c, NSString *name) {
    for (NSString *r in [AgentsOf(c) rowDescriptions])
        if ([r hasPrefix:@"S "] && [r containsString:name]) return r;
    return nil;
}

// A row in the transcript's words: running or finished, no mark.
BOOL FromTranscript(NSString *row) {
    return [row hasPrefix:@"S 0 running "] || [row hasPrefix:@"S 0 finished "];
}

NSString *ReadTrimmed(NSString *path) {
    NSString *s = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
    return [s stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
}

// ---- Antigravity's agy (AntigravityHooks.h)
NSString *const kAgyConv = @"agy-conv-0001";

// A hook input as agy hands it to its command (camelCase, the fields agy
// 1.6.1 sent, transcriptPath its transcript_full.jsonl), with `fields` of
// the event's own, in a scratch file.
NSString *AgyHookFile(NSString *name, NSDictionary *fields) {
    NSMutableDictionary *d = [@{@"conversationId": kAgyConv, @"rootConversationId": kAgyConv,
                                @"transcriptPath": [MCGuiScratch() stringByAppendingFormat:
                                    @"/agy-brain/%@/.system_generated/logs/transcript_full.jsonl", kAgyConv],
                                @"cwd": gReal, @"workspacePaths": @[gReal], @"modelName": @"stand-in",
                                @"lastUserInput": @"look around"} mutableCopy];
    [d addEntriesFromDictionary:fields];
    NSString *p = [MCGuiScratch() stringByAppendingFormat:@"/attention-agy-%@.json", name];
    MCGuiWriteFile(p, JSONText(d));
    return p;
}

// `mutible notify --from-antigravity-hook < file` as agy runs it in `t`;
// `then` gets the exit status and what it printed (agy reads it as JSON).
void RunAgyHook(TerminalView *t, NSString *file, void (^then)(int status, NSString *out)) {
    NSDictionary *env = @{@"MUTIBLE_TERMINAL_ID": [NSString stringWithFormat:@"%ld", (long)t.terminalID],
                          @"MUTIBLE_PID": [NSString stringWithFormat:@"%d", getpid()]};
    NSString *cmd = [NSString stringWithFormat:@"%@ notify --from-antigravity-hook < %@", Quote(CLI()),
                     Quote(file)];
    MCGuiRunProcess(@[@"/bin/sh", @"-c", cmd], env, ^(int status, NSString *out, NSString *) {
        then(status, out ?: @"");
    });
}

}  // namespace

MC_GUI_SUITE(attention) {
    __block EditorController *c = nil, *c2 = nil;
    __block TerminalView *t1 = nil, *t2 = nil, *t3 = nil, *w2 = nil;
    __block CFAbsoluteTime started = 0;

    MCGuiStep(@"a window on a scratch folder with three terminal tabs", ^{
        BuildWorld();
        [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:gDir];
        c = Win(gDir);
        GCHECK(c != nil);
        MCGuiSetKeyWindow(c.window);
        [c newTerminal:nil];
        [c newTerminal:nil];
        [c newTerminal:nil];
        NSArray<TerminalView *> *all = Panel(c).terminals;
        GCHECK(all.count == 3 && Panel(c).tabCount == 3);
        if (all.count == 3) { t1 = all[0]; t2 = all[1]; t3 = all[2]; }
        GCHECK(t1.terminalID > 0 && t2.terminalID == t1.terminalID + 1 &&
               t3.terminalID == t2.terminalID + 1);
    });
    MCGuiWait(@"their shells start", 20, ^BOOL { return t1.atPrompt && t2.atPrompt && t3.atPrompt; });

    // ------------------------------------------------------------ R7.1
    MCGuiStep(@"each shell has its own MUTIBLE_TERMINAL_ID, and MUTIBLE_PID", ^{
        for (TerminalView *t in @[t1, t2]) {
            NSString *out = [MCGuiScratch() stringByAppendingFormat:@"/attention-env-%ld",
                             (long)t.terminalID];
            [t runCommand:[NSString stringWithFormat:
                @"printf '%%s %%s\\n' \"$MUTIBLE_TERMINAL_ID\" \"$MUTIBLE_PID\" > %@", Quote(out)]];
        }
    });
    MCGuiWait(@"they wrote them", 10, ^BOOL {
        for (TerminalView *t in @[t1, t2])
            if (!ReadTrimmed([MCGuiScratch() stringByAppendingFormat:@"/attention-env-%ld",
                              (long)t.terminalID]).length)
                return NO;
        return YES;
    });
    MCGuiAsync(@"the same ids `mutible state` reports", 20, ^(MCGuiDone done) {
        for (TerminalView *t in @[t1, t2]) {
            NSString *got = ReadTrimmed([MCGuiScratch() stringByAppendingFormat:@"/attention-env-%ld",
                                         (long)t.terminalID]);
            GCHECK_EQ_STR(got, ([NSString stringWithFormat:@"%ld %d", (long)t.terminalID, getpid()]));
        }
        MCGuiRunProcess(@[CLI(), @"state", @"--pid", [NSString stringWithFormat:@"%d", getpid()]], nil,
                        ^(int status, NSString *out, NSString *) {
            GCHECK(status == 0);
            NSDictionary *state = [NSJSONSerialization
                JSONObjectWithData:[out dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
            NSArray *ids = nil;
            for (NSDictionary *w in state[@"windows"])
                if ([w[@"folder"] isEqual:gDir]) ids = [w[@"terminals"] valueForKey:@"id"];
            GCHECK(([ids isEqual:@[@(t1.terminalID), @(t2.terminalID), @(t3.terminalID)]]));
            done();
        });
    });

    // ------------------------------------------------- R7.2, R7.3, the acceptance
    MCGuiStep(@"a Notification hook run in terminal 2 (its own variables)", ^{
        GCHECK(Item(c, 1).attention == MCTabAttentionNone && [Badge() isEqualToString:@""]);
        NSString *file = HookFile(@"n", @"Notification", @"Claude needs your permission to use Bash");
        started = CFAbsoluteTimeGetCurrent();
        [t2 runCommand:[NSString stringWithFormat:@"%@ notify --from-hook < %@", Quote(CLI()),
                        Quote(file)]];
    });
    MCGuiWait(@"tab 2's dot is orange and the Dock says 1 within a second", 1.0, ^BOOL {
        return Item(c, 1).attention == MCTabAttentionWaiting && [Badge() isEqualToString:@"1"];
    });
    MCGuiStep(@"its tooltip is the message; the other tabs have no dot", ^{
        MCGuiNote(@"marked %.0f ms after the command was typed",
                  (CFAbsoluteTimeGetCurrent() - started) * 1000);
        GCHECK([Item(c, 1).toolTip hasPrefix:@"Claude needs your permission to use Bash\n"]);
        GCHECK(Item(c, 0).attention == MCTabAttentionNone && Item(c, 2).attention == MCTabAttentionNone);
        NSRect dot = [Strip(c) attentionRectForTab:1];
        GCHECK(!NSIsEmptyRect(dot) && NSIsEmptyRect([Strip(c) attentionRectForTab:0]));
        GCHECK(NSMinX(dot) > NSMinX([Strip(c) rectForTab:1]) &&
               NSMaxX(dot) < NSMinX([Strip(c) closeRectForTab:1]));
        // The dot is drawn, in its color.
        NSBitmapImageRep *rep = [Strip(c) bitmapImageRepForCachingDisplayInRect:Strip(c).bounds];
        [Strip(c) cacheDisplayInRect:Strip(c).bounds toBitmapImageRep:rep];
        CGFloat sx = rep.pixelsWide / Strip(c).bounds.size.width;
        NSColor *px = [[rep colorAtX:(NSInteger)(NSMidX(dot) * sx) y:(NSInteger)(NSMidY(dot) * sx)]
            colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        NSColor *want = [MCTabStrip.waitingColor colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
        // Orange (the display's color conversion moves it a little).
        if (!(px.redComponent > 0.85 && px.greenComponent > 0.5 && px.greenComponent < 0.78 &&
              px.blueComponent < 0.42))
            MCGuiNote(@"the dot's pixel: %@ (want about %@)", px, want);
        GCHECK(px.redComponent > 0.85 && px.greenComponent > 0.5 && px.greenComponent < 0.78 &&
               px.blueComponent < 0.42);
        MCGuiSnapshot(Strip(c), @"attention-waiting");
        GCHECK([[[MCTerminalAttention shared] sessionIdForTerminal:t2] isEqualToString:kSid]);
    });
    MCGuiAsync(@"`mutible state` reports the mark and the session", 20, ^(MCGuiDone done) {
        MCGuiRunProcess(@[CLI(), @"state", @"--pid", [NSString stringWithFormat:@"%d", getpid()]], nil,
                        ^(int, NSString *out, NSString *) {
            NSDictionary *state = [NSJSONSerialization
                JSONObjectWithData:[out dataUsingEncoding:NSUTF8StringEncoding] options:0 error:nil];
            NSDictionary *mine = nil;
            for (NSDictionary *w in state[@"windows"])
                for (NSDictionary *t in w[@"terminals"])
                    if ([t[@"id"] integerValue] == t2.terminalID) mine = t;
            GCHECK([mine[@"attention"] isEqual:@"waiting"] && [mine[@"session"] isEqual:kSid] &&
                   [mine[@"message"] isEqual:@"Claude needs your permission to use Bash"]);
            done();
        });
    });
    MCGuiAsync(@"approving: PostToolUse clears the dot and the badge, quietly", 20, ^(MCGuiDone done) {
        CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
        NSDictionary *env = @{@"MUTIBLE_TERMINAL_ID": [NSString stringWithFormat:@"%ld", (long)t2.terminalID],
                              @"MUTIBLE_PID": [NSString stringWithFormat:@"%d", getpid()]};
        NSString *cmd = [NSString stringWithFormat:@"%@ notify --from-hook < %@", Quote(CLI()),
                         Quote(HookFile(@"p", @"PostToolUse", nil))];
        MCGuiRunProcess(@[@"/bin/sh", @"-c", cmd], env, ^(int status, NSString *out, NSString *err) {
            double ms = (CFAbsoluteTimeGetCurrent() - t0) * 1000;
            GCHECK(status == 0 && out.length == 0 && err.length == 0);
            GCHECK(Item(c, 1).attention == MCTabAttentionNone && [Badge() isEqualToString:@""]);
            GCHECK(ms < 1000);
            MCGuiNote(@"PostToolUse: the hook ran and the mark went in %.0f ms", ms);
            done();
        });
    });
    MCGuiAsync(@"Stop: a green dot, not counted in the badge", 20, ^(MCGuiDone done) {
        NSDictionary *env = @{@"MUTIBLE_TERMINAL_ID": [NSString stringWithFormat:@"%ld", (long)t2.terminalID],
                              @"MUTIBLE_PID": [NSString stringWithFormat:@"%d", getpid()]};
        NSString *cmd = [NSString stringWithFormat:@"%@ notify --from-hook < %@", Quote(CLI()),
                         Quote(HookFile(@"s", @"Stop", nil))];
        MCGuiRunProcess(@[@"/bin/sh", @"-c", cmd], env, ^(int status, NSString *out, NSString *) {
            GCHECK(status == 0 && out.length == 0);
            GCHECK(Item(c, 1).attention == MCTabAttentionDone && [Badge() isEqualToString:@""]);
            GCHECK([Item(c, 1).toolTip hasPrefix:@"Done\n"]);
            done();
        });
    });
    MCGuiStep(@"typing in the terminal clears it", ^{
        GCHECK(Item(c, 1).attention == MCTabAttentionDone);
        [Panel(c) selectTab:1];
        TerminalView *t = t2;
        id grid = [t valueForKey:@"grid"];
        [grid insertText:@"x" replacementRange:NSMakeRange(NSNotFound, 0)];
        GCHECK(Item(c, 1).attention == MCTabAttentionNone);
        [grid insertText:@"\x15" replacementRange:NSMakeRange(NSNotFound, 0)];   // Ctrl+U: the line again
    });
    MCGuiAsync(@"UserPromptSubmit clears a waiting tab too", 20, ^(MCGuiDone done) {
        NSString *pid = [NSString stringWithFormat:@"%d", getpid()];
        NSString *id2 = [NSString stringWithFormat:@"%ld", (long)t2.terminalID];
        MCGuiRunProcess(@[CLI(), @"notify", @"--terminal", id2, @"--state", @"waiting", @"--pid", pid],
                        nil, ^(int s1, NSString *, NSString *) {
            GCHECK(s1 == 0 && Item(c, 1).attention == MCTabAttentionWaiting &&
                   [Item(c, 1).toolTip hasPrefix:@"Waiting for you\n"]);
            NSString *cmd = [NSString stringWithFormat:@"%@ notify --from-hook < %@", Quote(CLI()),
                             Quote(HookFile(@"u", @"UserPromptSubmit", nil))];
            MCGuiRunProcess(@[@"/bin/sh", @"-c", cmd], @{@"MUTIBLE_TERMINAL_ID": id2, @"MUTIBLE_PID": pid},
                            ^(int s2, NSString *, NSString *) {
                GCHECK(s2 == 0 && Item(c, 1).attention == MCTabAttentionNone);
                done();
            });
        });
    });

    // ------------------------------------------------------- never noisy
    MCGuiAsync(@"echo '{}' | mutible notify --from-hook outside mutible: exit 0, nothing printed",
               20, ^(MCGuiDone done) {
        NSString *cmd = [NSString stringWithFormat:@"echo '{}' | %@ notify --from-hook", Quote(CLI())];
        MCGuiRunProcess(@[@"/bin/sh", @"-c", cmd], NoVariables(), ^(int status, NSString *out, NSString *err) {
            GCHECK(status == 0 && out.length == 0 && err.length == 0);
            done();
        });
    });
    MCGuiAsync(@"and with variables naming a mutible that is gone, or a terminal that is not there",
               20, ^(MCGuiDone done) {
        NSString *cmd = [NSString stringWithFormat:
            @"MUTIBLE_TERMINAL_ID=1 MUTIBLE_PID=99999999 %1$@ notify --from-hook < %2$@ && "
            @"MUTIBLE_TERMINAL_ID=4242 MUTIBLE_PID=%3$d %1$@ notify --from-hook < %2$@ && "
            @"echo garbage | MUTIBLE_TERMINAL_ID=1 MUTIBLE_PID=%3$d %1$@ notify --from-hook && "
            @"%1$@ notify --from-hook --what < /dev/null",
            Quote(CLI()), Quote(HookFile(@"n2", @"Notification", @"x")), getpid()];
        MCGuiRunProcess(@[@"/bin/sh", @"-c", cmd], nil, ^(int status, NSString *out, NSString *err) {
            GCHECK(status == 0 && out.length == 0 && err.length == 0);
            GCHECK([Badge() isEqualToString:@""]);
            done();
        });
    });
    MCGuiAsync(@"the launcher without a client in its bundle exits 0 too", 20, ^(MCGuiDone done) {
        NSString *launcher = [[MCGuiBuildDir() stringByDeletingLastPathComponent]
            stringByAppendingPathComponent:@"scripts/mutible-launcher"];
        NSString *cmd = [NSString stringWithFormat:@"echo '{}' | /bin/bash %@ notify --from-hook",
                         Quote(launcher)];
        MCGuiRunProcess(@[@"/bin/sh", @"-c", cmd], nil, ^(int status, NSString *out, NSString *err) {
            GCHECK(status == 0 && out.length == 0 && err.length == 0);
            done();
        });
    });

    // --------------------------------------------- the badge, Ctrl+Cmd+W
    MCGuiStep(@"a second window with a terminal", ^{
        [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:gOther];
        c2 = Win(gOther);
        GCHECK(c2 != nil);
        [c2 newTerminal:nil];
        w2 = Panel(c2).terminals.firstObject;
        MCGuiSetKeyWindow(c.window);
    });
    MCGuiWait(@"its shell starts", 20, ^BOOL { return w2.atPrompt; });
    MCGuiAsync(@"terminals 2 and 3 and the other window's wait: the Dock says 3", 20, ^(MCGuiDone done) {
        NSString *pid = [NSString stringWithFormat:@"%d", getpid()];
        NSString *cmd = [NSString stringWithFormat:
            @"for t in %ld %ld %ld; do %@ notify --terminal $t --state waiting --message 'Allow?' "
            @"--pid %@ || exit 1; done", (long)t2.terminalID, (long)t3.terminalID,
            (long)w2.terminalID, Quote(CLI()), pid];
        MCGuiRunProcess(@[@"/bin/sh", @"-c", cmd], nil, ^(int status, NSString *, NSString *) {
            GCHECK(status == 0);
            GCHECK_EQ_STR(Badge(), @"3");
            GCHECK(Item(c2, 0).attention == MCTabAttentionWaiting);
            GCHECK([MCTerminalAttention shared].waitingCount == 3);
            done();
        });
    });
    MCGuiStep(@"Ctrl+Cmd+W is Terminal > Next Waiting Terminal, and no other item's key", ^{
        NSArray *titles = MCGuiMenuKeys()[MCGuiMenuKeyName(
            NSEventModifierFlagControl | NSEventModifierFlagCommand, @"w")];
        GCHECK([titles isEqualToArray:@[@"Next Waiting Terminal"]]);
        // From terminal 1, the keyboard in it.
        [Panel(c) selectTab:0];
        [t1 focusInput];
        GCHECK([t1 hasFocus]);
        GCHECK(MCGuiPerformMenuKey(c.window, 13 /* W */,
                                   NSEventModifierFlagControl | NSEventModifierFlagCommand, nil, nil));
        GCHECK(Panel(c).selectedTab == 1 && [t2 hasFocus]);
        // A jump is not typing: the mark stays.
        GCHECK(Item(c, 1).attention == MCTabAttentionWaiting);
    });
    MCGuiStep(@"again: terminal 3, then the other window's", ^{
        MCGuiPerformMenuKey(c.window, 13, NSEventModifierFlagControl | NSEventModifierFlagCommand, nil, nil);
        GCHECK(Panel(c).selectedTab == 2 && [t3 hasFocus]);
        MCGuiPerformMenuKey(c.window, 13, NSEventModifierFlagControl | NSEventModifierFlagCommand, nil, nil);
        GCHECK([w2 hasFocus] && c2.window.firstResponder != nil);
    });
    MCGuiStep(@"closing a waiting terminal takes it off the badge", ^{
        MCGuiSetKeyWindow(c2.window);
        [Panel(c2) closeTerminal:w2];
        GCHECK_EQ_STR(Badge(), @"2");
        [c2.window close];
        c2 = nil;
        w2 = nil;
        MCGuiSetKeyWindow(c.window);
    });
    MCGuiStep(@"typing in each clears them, and with nothing waiting the key only beeps", ^{
        for (TerminalView *t in @[t2, t3]) {
            id grid = [t valueForKey:@"grid"];
            [grid insertText:@" " replacementRange:NSMakeRange(NSNotFound, 0)];
            [grid insertText:@"\x15" replacementRange:NSMakeRange(NSNotFound, 0)];
        }
        GCHECK_EQ_STR(Badge(), @"");
        [Panel(c) selectTab:0];
        [t1 focusInput];
        MCGuiPerformMenuKey(c.window, 13, NSEventModifierFlagControl | NSEventModifierFlagCommand, nil, nil);
        GCHECK(Panel(c).selectedTab == 0 && [t1 hasFocus]);
    });

    // ------------------------------------------------------------ R7.4
    MCGuiStep(@"the Agents panel lists the session", ^{
        [c toggleAgents:nil];
    });
    MCGuiWait(@"its row shows", 10, ^BOOL {
        MCAgentsPanel *p = ((MCAgentWindow *)[c valueForKey:@"agents"]).panel;
        for (NSString *r in [p rowDescriptions])
            if ([r containsString:@"Wait for me in tab two"]) return YES;
        return NO;
    });
    MCGuiStep(@"its menu has Show Terminal, which brings terminal 2 forward", ^{
        MCAgentsPanel *p = ((MCAgentWindow *)[c valueForKey:@"agents"]).panel;
        NSInteger row = -1;
        NSArray<NSString *> *rows = [p rowDescriptions];
        for (NSUInteger i = 0; i < rows.count; i++)
            if ([rows[i] containsString:@"Wait for me in tab two"]) row = (NSInteger)i;
        // The hooks are not in yet, so the header offers them.
        GCHECK(p.hooksButton != nil && !p.hooksButton.hidden);
        GCHECK([p.hooksButton.title containsString:@"waiting on you"]);
        NSMenu *m = [p menuForRow:row];
        NSMenuItem *show = [m itemWithTitle:@"Show Terminal"];
        GCHECK(show != nil);
        GCHECK(Panel(c).selectedTab == 0);
        if (show) [NSApp sendAction:show.action to:show.target from:show];
        GCHECK(Panel(c).selectedTab == 1 && [t2 hasFocus]);
        [c toggleAgents:nil];
    });
    MCGuiStep(@"a path the session printed: its scratchpad's copy, not another agent's", ^{
        MCTermLink *mine = [t2 linkInLine:"see notes/r.md:2" atByte:6];
        GCHECK(mine.matches.count == 1);
        GCHECK([Real(mine.matches.firstObject.path) isEqualToString:
                Real([gPad stringByAppendingPathComponent:@"notes/r.md"])]);
        GCHECK(mine.line == 2);
        // The same text in a terminal no session ran in finds both copies.
        MCTermLink *other = [t1 linkInLine:"see notes/r.md:2" atByte:6];
        GCHECK(other.matches.count == 2);
        if (other.matches.count != 2) MCGuiNote(@"t1 matches: %@", [other.matches valueForKey:@"path"]);
    });

    // -------------------------------- round 13: which session needs you, at once
    // Two sessions, in terminals 2 and 3. The hooks say at once when one
    // asks: a reply ending in a question (Stop), AskUserQuestion
    // (PreToolUse), a permission prompt (PermissionRequest); Claude Code's
    // own idle Notification, a minute later, is never sent here. The tab's
    // dot, the Dock, the Agents row and the sidebar's Agents icon agree.
    MCGuiStep(@"the Agents panel shows both sessions", ^{
        [c toggleAgents:nil];
    });
    MCGuiWait(@"both rows show", 10, ^BOOL {
        return RowFor(c, @"Wait for me in tab two") && RowFor(c, @"Second session in tab three");
    });
    MCGuiAsync(@"a reply ending in a question waits at once; one that does not is done", 20,
               ^(MCGuiDone done) {
        GCHECK_EQ_STR(Badge(), @"");
        GCHECK(FromTranscript(RowFor(c, @"Wait for me in tab two")));
        NSString *ask = HookFileWith(@"q1", @{@"hook_event_name": @"Stop", @"stop_hook_active": @NO,
            @"last_assistant_message": @"I can patch it or rewrite it.\n\n**Which do you prefer?**"},
            kSid);
        NSString *fin = HookFileWith(@"q2", @{@"hook_event_name": @"Stop", @"stop_hook_active": @NO,
            @"last_assistant_message": @"All done: the tests pass."}, kSid2);
        RunHook(t2, ask, ^(int s1) {
            RunHook(t3, fin, ^(int s2) {
                GCHECK(s1 == 0 && s2 == 0);
                done();
            });
        });
    });
    MCGuiStep(@"tab 2 is orange with the question, tab 3 green, the Dock says 1", ^{
        GCHECK(Item(c, 1).attention == MCTabAttentionWaiting);
        GCHECK([Item(c, 1).toolTip hasPrefix:@"Which do you prefer?\n"]);
        if (![Item(c, 1).toolTip hasPrefix:@"Which do you prefer?\n"])
            MCGuiNote(@"tab 2's tooltip: %@", Item(c, 1).toolTip);
        GCHECK(Item(c, 2).attention == MCTabAttentionDone);
        GCHECK_EQ_STR(Badge(), @"1");
    });
    MCGuiStep(@"the Agents rows agree: waiting for you, and done; the summary and the icon too", ^{
        NSString *one = RowFor(c, @"Wait for me in tab two");
        NSString *two = RowFor(c, @"Second session in tab three");
        if (![one hasPrefix:@"S 0 waiting "] || ![two hasPrefix:@"S 0 done "])
            MCGuiNote(@"rows: %@ / %@", one, two);
        GCHECK([one hasPrefix:@"S 0 waiting "] && [one containsString:@"| waiting for you"]);
        GCHECK([two hasPrefix:@"S 0 done "] && [two containsString:@"| done"]);
        GCHECK([AgentsOf(c).summaryText hasPrefix:@"1 waiting"]);
        GCHECK([AgentsIcon(c) dotForPanel:MCSidebarPanelAgents]);
        MCGuiSnapshot(AgentsOf(c), @"attention-agents-waiting");
    });
    MCGuiAsync(@"another tool finishing (a background agent's) is no answer", 20, ^(MCGuiDone done) {
        RunHook(t2, HookFileWith(@"q3", @{@"hook_event_name": @"PostToolUse", @"tool_name": @"Bash"},
                                 kSid), ^(int s) {
            GCHECK(s == 0 && Item(c, 1).attention == MCTabAttentionWaiting);
            GCHECK([RowFor(c, @"Wait for me in tab two") hasPrefix:@"S 0 waiting "]);
            done();
        });
    });
    MCGuiAsync(@"the user's next prompt answers it: the row reads its transcript again", 20,
               ^(MCGuiDone done) {
        RunHook(t2, HookFileWith(@"q4", @{@"hook_event_name": @"UserPromptSubmit",
                                          @"prompt": @"patch it"}, kSid), ^(int s) {
            GCHECK(s == 0 && Item(c, 1).attention == MCTabAttentionNone);
            GCHECK(FromTranscript(RowFor(c, @"Wait for me in tab two")));
            GCHECK_EQ_STR(Badge(), @"");
            GCHECK(![AgentsIcon(c) dotForPanel:MCSidebarPanelAgents]);
            done();
        });
    });
    MCGuiAsync(@"AskUserQuestion: PreToolUse marks tab 3 with the question at once", 20,
               ^(MCGuiDone done) {
        NSDictionary *input = @{@"questions": @[@{@"question": @"Postgres or SQLite?", @"header": @"DB",
            @"multiSelect": @NO, @"options": @[@{@"label": @"Postgres"}, @{@"label": @"SQLite"}]}]};
        RunHook(t3, HookFileWith(@"q5", @{@"hook_event_name": @"PreToolUse",
                                          @"tool_name": @"AskUserQuestion", @"tool_input": input,
                                          @"tool_use_id": @"toolu_q5"}, kSid2), ^(int s) {
            GCHECK(s == 0 && Item(c, 2).attention == MCTabAttentionWaiting);
            GCHECK([Item(c, 2).toolTip hasPrefix:@"Postgres or SQLite?\n"]);
            GCHECK([RowFor(c, @"Second session in tab three") hasPrefix:@"S 0 waiting "]);
            GCHECK_EQ_STR(Badge(), @"1");
            RunHook(t3, HookFileWith(@"q6", @{@"hook_event_name": @"PostToolUse",
                                              @"tool_name": @"Read"}, kSid2), ^(int s2) {
                GCHECK(s2 == 0 && Item(c, 2).attention == MCTabAttentionWaiting);
                RunHook(t3, HookFileWith(@"q7", @{@"hook_event_name": @"PostToolUse",
                                                  @"tool_name": @"AskUserQuestion"}, kSid2),
                        ^(int s3) {
                    GCHECK(s3 == 0 && Item(c, 2).attention == MCTabAttentionNone);
                    GCHECK(![RowFor(c, @"Second session in tab three") hasPrefix:@"S 0 waiting "]);
                    done();
                });
            });
        });
    });
    MCGuiAsync(@"a permission prompt: PermissionRequest marks tab 2, typing answers it", 20,
               ^(MCGuiDone done) {
        RunHook(t2, HookFileWith(@"q8", @{@"hook_event_name": @"PermissionRequest",
                                          @"tool_name": @"Bash",
                                          @"tool_input": @{@"command": @"rm -rf build"}}, kSid),
                ^(int s) {
            GCHECK(s == 0 && Item(c, 1).attention == MCTabAttentionWaiting);
            GCHECK([Item(c, 1).toolTip hasPrefix:@"Claude needs your permission to use Bash\n"]);
            GCHECK([RowFor(c, @"Wait for me in tab two") hasPrefix:@"S 0 waiting "]);
            id grid = [t2 valueForKey:@"grid"];
            [grid insertText:@" " replacementRange:NSMakeRange(NSNotFound, 0)];
            [grid insertText:@"\x15" replacementRange:NSMakeRange(NSNotFound, 0)];
            GCHECK(Item(c, 1).attention == MCTabAttentionNone);
            GCHECK(![RowFor(c, @"Wait for me in tab two") hasPrefix:@"S 0 waiting "]);
            GCHECK_EQ_STR(Badge(), @"");
            [c toggleAgents:nil];
            done();
        });
    });

    // ------------------------------------------------------------ R7.5
    MCGuiAsync(@"hooks --print is the configuration, as JSON", 20, ^(MCGuiDone done) {
        MCGuiRunProcess(@[CLI(), @"hooks", @"--print"], nil, ^(int status, NSString *out, NSString *) {
            NSDictionary *j = [NSJSONSerialization JSONObjectWithData:[out dataUsingEncoding:NSUTF8StringEncoding]
                                                              options:0 error:nil];
            GCHECK(status == 0);
            GCHECK([j[@"hooks"] count] == 6);
            GCHECK([j[@"hooks"][@"PreToolUse"][0][@"matcher"] isEqual:@"AskUserQuestion|ExitPlanMode"]);
            GCHECK([j[@"hooks"][@"Notification"][0][@"hooks"][0][@"command"]
                       isEqual:@"mutible notify --from-hook"]);
            done();
        });
    });
    __block NSString *settings = nil, *original = nil;
    MCGuiAsync(@"hooks --install into a settings file with hooks of the user's", 20, ^(MCGuiDone done) {
        NSString *home = NSProcessInfo.processInfo.environment[@"HOME"];
        GCHECK([home hasPrefix:MCGuiScratch()]);   // never the real home
        settings = [home stringByAppendingPathComponent:@".claude/settings.json"];
        original = @"{\n  \"model\": \"opus\",\n  \"hooks\": {\n    \"Stop\": [\n      {\n"
                   @"        \"hooks\": [\n          {\n            \"type\": \"command\",\n"
                   @"            \"command\": \"say done\"\n          }\n        ]\n      }\n    ],\n"
                   @"    \"PreToolUse\": [\n      {\n        \"matcher\": \"Bash\",\n"
                   @"        \"hooks\": [\n          {\n            \"type\": \"command\",\n"
                   @"            \"command\": \"~/bin/check.sh\"\n          }\n        ]\n      }\n"
                   @"    ]\n  },\n  \"ratio\": 0.1\n}\n";
        MCGuiWriteFile(settings, original);
        MCGuiRunProcess(@[CLI(), @"hooks", @"--install"], @{@"CLAUDE_CONFIG_DIR": @""},
                        ^(int status, NSString *out, NSString *) {
            GCHECK(status == 0);
            GCHECK([out containsString:@"Backed up"] && [out containsString:settings]);
            MCGuiRunProcess(@[CLI(), @"hooks", @"--install"], @{@"CLAUDE_CONFIG_DIR": @""},
                            ^(int status2, NSString *out2, NSString *) {
                GCHECK(status2 == 0 && [out2 containsString:@"nothing changed"]);
                done();
            });
        });
    });
    MCGuiStep(@"one copy of each hook, the user's untouched, one backup of the original", ^{
        NSData *d = [NSData dataWithContentsOfFile:settings];
        NSDictionary *j = d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
        NSDictionary *h = j[@"hooks"];
        for (NSString *ev in @[@"Notification", @"Stop", @"UserPromptSubmit", @"PostToolUse",
                               @"PreToolUse", @"PermissionRequest"]) {
            NSUInteger ours = 0;
            for (NSDictionary *e in h[ev])
                for (NSDictionary *x in e[@"hooks"])
                    ours += [x[@"command"] isEqual:@"mutible notify --from-hook"];
            GCHECK(ours == 1);
        }
        GCHECK([h[@"Stop"][0][@"hooks"][0][@"command"] isEqual:@"say done"] && [h[@"Stop"] count] == 2);
        // The user's PreToolUse entry first and as it was; ours after it,
        // for the asking tools only.
        GCHECK([h[@"PreToolUse"] count] == 2 && [h[@"PreToolUse"][0][@"matcher"] isEqual:@"Bash"] &&
               [h[@"PreToolUse"][0][@"hooks"][0][@"command"] isEqual:@"~/bin/check.sh"] &&
               [h[@"PreToolUse"][1][@"matcher"] isEqual:@"AskUserQuestion|ExitPlanMode"]);
        GCHECK([j[@"model"] isEqual:@"opus"] && [j[@"ratio"] doubleValue] == 0.1);
        NSString *text = [NSString stringWithContentsOfFile:settings encoding:NSUTF8StringEncoding error:nil];
        GCHECK([text containsString:@"\"ratio\": 0.1\n"]);
        NSString *dir = settings.stringByDeletingLastPathComponent;
        NSArray *backups = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:nil]
            filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:
                @"SELF BEGINSWITH 'settings.json.mutible-backup-'"]];
        GCHECK(backups.count == 1);
        if (backups.count == 1)
            GCHECK([[NSString stringWithContentsOfFile:[dir stringByAppendingPathComponent:backups[0]]
                                              encoding:NSUTF8StringEncoding error:nil]
                       isEqualToString:original]);
    });
    MCGuiAsync(@"CLAUDE_CONFIG_DIR is where Claude Code reads settings then; a broken file is left alone",
               20, ^(MCGuiDone done) {
        NSString *cfg = [MCGuiScratch() stringByAppendingPathComponent:@"attention-claude-config"];
        MCGuiWriteFile([cfg stringByAppendingPathComponent:@"settings.json"], @"{ \"model\": ");
        MCGuiRunProcess(@[CLI(), @"hooks", @"--install"], @{@"CLAUDE_CONFIG_DIR": cfg},
                        ^(int status, NSString *, NSString *err) {
            GCHECK(status == 1 && [err containsString:@"left alone"]);
            GCHECK([[NSString stringWithContentsOfFile:[cfg stringByAppendingPathComponent:@"settings.json"]
                                              encoding:NSUTF8StringEncoding error:nil]
                       isEqualToString:@"{ \"model\": "]);
            [NSFileManager.defaultManager removeItemAtPath:[cfg stringByAppendingPathComponent:@"settings.json"]
                                                     error:nil];
            MCGuiRunProcess(@[CLI(), @"hooks", @"--install"], @{@"CLAUDE_CONFIG_DIR": cfg},
                            ^(int s2, NSString *, NSString *) {
                GCHECK(s2 == 0);
                NSData *d = [NSData dataWithContentsOfFile:[cfg stringByAppendingPathComponent:@"settings.json"]];
                NSDictionary *j = d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
                GCHECK([j[@"hooks"] count] == 6);
                done();
            });
        });
    });

    // ------------------------------------------- the offer inside the app
    __block NSString *offerCfg = nil, *offerSettings = nil, *offerOriginal = nil, *savedCfg = nil;
    __block NSUInteger alertsBefore = 0;
    MCGuiStep(@"Claude Code's settings in a scratch folder, with a setting of the user's", ^{
        savedCfg = NSProcessInfo.processInfo.environment[@"CLAUDE_CONFIG_DIR"];
        offerCfg = [MCGuiScratch() stringByAppendingPathComponent:@"attention-offer-config"];
        GCHECK([offerCfg hasPrefix:MCGuiScratch()]);   // never the real ~/.claude
        MCSetEnv("CLAUDE_CONFIG_DIR", offerCfg.fileSystemRepresentation);
        offerSettings = [offerCfg stringByAppendingPathComponent:@"settings.json"];
        GCHECK_EQ_STR(MCClaudeSettingsPath(), offerSettings);
        offerOriginal = @"{\n  \"model\": \"sonnet\"\n}\n";
        MCGuiWriteFile(offerSettings, offerOriginal);
        MCInstallBarSetMuted(MCClaudeHooksOfferKey, NO);
        GCHECK(!MCClaudeHooksInstalled());
        GCHECK([MCClaudeHooksPreview() containsString:@"notify --from-hook"]);
        GCHECK(Panel(c).noticeBar == nil);
        // A stand-in for Claude Code: a program named claude.
        NSString *bin = [MCGuiScratch() stringByAppendingPathComponent:@"attention-bin"];
        MCGuiWriteFile([bin stringByAppendingPathComponent:@"claude"], @"#!/bin/sh\nsleep 1\n");
        chmod([bin stringByAppendingPathComponent:@"claude"].fileSystemRepresentation, 0755);
        [Panel(c) selectTab:0];
        [t1 runCommand:[NSString stringWithFormat:@"%@ --continue",
                        Quote([bin stringByAppendingPathComponent:@"claude"])]];
    });
    MCGuiWait(@"the bar comes over the terminals", 10, ^BOOL { return Panel(c).noticeBar != nil; });
    MCGuiStep(@"it says what it offers, under the strip, above the panes", ^{
        MCInstallBar *bar = (MCInstallBar *)Panel(c).noticeBar;
        GCHECK([bar isKindOfClass:MCInstallBar.class]);
        GCHECK([bar.text isEqualToString:@"mutible can show which Claude Code session is waiting on you."]);
        GCHECK([bar.installButton.title isEqualToString:@"Turn On…"]);
        GCHECK(NSMaxY(t1.frame) <= NSMinY(bar.frame) + 0.5);
        GCHECK(NSMaxY(bar.frame) <= NSMinY(Strip(c).frame) + 0.5);
        MCGuiSnapshot(Panel(c), @"attention-hooks-offer");
        // Nothing is written by the bar's showing.
        GCHECK([[NSString stringWithContentsOfFile:offerSettings encoding:NSUTF8StringEncoding error:nil]
                   isEqualToString:offerOriginal]);
        alertsBefore = MCGuiAlertsShown().count;
        // Turn On, then Cancel at the question: nothing written.
        MCGuiAnswerAlerts(@[@(NSAlertSecondButtonReturn)]);
        [bar.installButton performClick:nil];
    });
    MCGuiWait(@"the question was asked", 5, ^BOOL { return MCGuiAlertsShown().count > alertsBefore; });
    MCGuiStep(@"Cancel wrote nothing and kept the bar", ^{
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore],
                      @"Add mutible's hooks to Claude Code's settings?");
        GCHECK([[NSString stringWithContentsOfFile:offerSettings encoding:NSUTF8StringEncoding error:nil]
                   isEqualToString:offerOriginal]);
        GCHECK(Panel(c).noticeBar != nil);
        alertsBefore = MCGuiAlertsShown().count;
        MCGuiAnswerAlerts(@[@(NSAlertFirstButtonReturn), @(NSAlertFirstButtonReturn)]);
        [((MCInstallBar *)Panel(c).noticeBar).installButton performClick:nil];
    });
    // The bar goes in the last alert's handler, which the harness runs a
    // turn after answering it (as AppKit runs a sheet's): wait for that too.
    MCGuiWait(@"Add the Hooks, then where they went, and the bar goes", 5, ^BOOL {
        return MCGuiAlertsShown().count >= alertsBefore + 2 && Panel(c).noticeBar == nil;
    });
    MCGuiStep(@"the six hooks are in, the user's setting kept, one backup, and the bar gone", ^{
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore + 1], @"The hooks are on");
        NSData *d = [NSData dataWithContentsOfFile:offerSettings];
        NSDictionary *j = d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
        GCHECK([j[@"model"] isEqual:@"sonnet"]);
        for (NSString *ev in @[@"Notification", @"Stop", @"UserPromptSubmit", @"PostToolUse",
                               @"PreToolUse", @"PermissionRequest"]) {
            NSString *cmd = j[@"hooks"][ev][0][@"hooks"][0][@"command"];
            GCHECK([cmd hasSuffix:@"notify --from-hook"]);
            GCHECK_EQ_STR(cmd, MCClaudeHooksCommand());
        }
        NSArray *backups = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:offerCfg error:nil]
            filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:
                @"SELF BEGINSWITH 'settings.json.mutible-backup-'"]];
        GCHECK(backups.count == 1);
        if (backups.count == 1)
            GCHECK([[NSString stringWithContentsOfFile:[offerCfg stringByAppendingPathComponent:backups[0]]
                                              encoding:NSUTF8StringEncoding error:nil]
                       isEqualToString:offerOriginal]);
        GCHECK(MCClaudeHooksInstalled() && MCClaudeHooksPreview() == nil);
        GCHECK(Panel(c).noticeBar == nil);
        alertsBefore = MCGuiAlertsShown().count;
        // A second press, from the mutible menu: says so, writes nothing.
        NSMenuItem *item = nil;
        for (NSMenuItem *top in NSApp.mainMenu.itemArray)
            for (NSMenuItem *i in top.submenu.itemArray)
                if (i.action == @selector(installClaudeHooks:)) item = i;
        GCHECK([item.title isEqualToString:@"Install Claude Code Hooks…"]);
        MCGuiAnswerAlerts(@[@(NSAlertFirstButtonReturn)]);
        if (item) [NSApp sendAction:item.action to:item.target from:item];
    });
    MCGuiWait(@"it answers", 5, ^BOOL { return MCGuiAlertsShown().count > alertsBefore; });
    MCGuiStep(@"already on: the file and its one backup as they were", ^{
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore], @"The hooks are already on");
        NSArray *files = [NSFileManager.defaultManager contentsOfDirectoryAtPath:offerCfg error:nil];
        GCHECK(files.count == 2);
        // Started again, Claude Code brings no bar now.
        GCHECK(!MCOfferClaudeHooksForTerminal(t1) && Panel(c).noticeBar == nil);
        [c toggleAgents:nil];
        MCAgentsPanel *p = ((MCAgentWindow *)[c valueForKey:@"agents"]).panel;
        [p reload];
        GCHECK(p.hooksButton.hidden);
        [c toggleAgents:nil];
        // Hooks an older mutible wrote (the four events, before 2026-12-10):
        // not installed, and what is offered is only the two new ones.
        NSString *ours = @"[{\"hooks\": [{\"type\": \"command\", \"command\": \"mutible notify --from-hook\"}]}]";
        NSString *four = [NSString stringWithFormat:
            @"{\"hooks\": {\"Notification\": %1$@, \"Stop\": %1$@, \"UserPromptSubmit\": %1$@, "
            @"\"PostToolUse\": %1$@}}\n", ours];
        MCGuiWriteFile(offerSettings, four);
        GCHECK(!MCClaudeHooksInstalled() && MCClaudeHooksPartlyInstalled());
        NSString *preview = MCClaudeHooksPreview();
        GCHECK([preview containsString:@"\"PermissionRequest\""] &&
               [preview containsString:@"\"AskUserQuestion|ExitPlanMode\""] &&
               ![preview containsString:@"\"Stop\""] && ![preview containsString:@"\"Notification\""]);
        if (!preview) MCGuiNote(@"no preview for the four old hooks");
        if (savedCfg) MCSetEnv("CLAUDE_CONFIG_DIR", savedCfg.fileSystemRepresentation);
        else MCSetEnv("CLAUDE_CONFIG_DIR", nullptr);
    });
    MCGuiWait(@"the stand-in claude has exited", 10, ^BOOL { return t1.atPrompt; });

    // ------------------------------- Antigravity: its hooks, its offer
    // The same dots from agy's hooks (AntigravityHooks.h), for a tool that
    // is not called agy and keeps its data elsewhere: agent.harness =
    // antigravity, agent.command naming the stand-in `corp-agent`, and
    // agent.antigravity-home a folder in the scratch HOME. The offer the
    // stand-in brings, the write into that folder's config/hooks.json
    // beside a hook of the user's, the dots following `mutible notify
    // --from-antigravity-hook`, and the menu's undo. The real ~/.gemini is
    // never read or written: HOME is the harness's.
    __block NSString *agyFile = nil, *agyOriginal = nil, *agySettingsWere = nil;
    MCGuiStep(@"a tool named corp-agent, its data in ~/corp-data, its hooks file with a hook of the user's", ^{
        GCHECK([MCAntigravityHooksPath() hasSuffix:@"/.gemini/config/hooks.json"]);   // the default
        NSString *bin = [MCGuiScratch() stringByAppendingPathComponent:@"attention-bin"];
        agySettingsWere = [NSString stringWithContentsOfFile:NSProcessInfo.processInfo.environment[@"MUTIBLE_SETTINGS"]
                                                    encoding:NSUTF8StringEncoding error:nil] ?: @"lsp.enabled = false\n";
        MCGuiSetSettings([agySettingsWere stringByAppendingFormat:
            @"\nagent.harness = antigravity\nagent.command = %@ --profile work\n"
             "agent.antigravity-home = ~/corp-data\n",
            Quote([bin stringByAppendingPathComponent:@"corp-agent"])]);
        agyFile = MCAntigravityHooksPath();
        GCHECK([agyFile hasPrefix:MCGuiScratch()] || [agyFile hasPrefix:NSHomeDirectory()]);   // never the real ~/.gemini
        GCHECK_EQ_STR(agyFile, [NSHomeDirectory() stringByAppendingPathComponent:@"corp-data/config/hooks.json"]);
        agyOriginal = @"{\n  \"reminder\": {\n    \"PreInvocation\": [\n      {\"type\": \"command\", "
                      @"\"command\": \"./scripts/remind.sh\"}\n    ]\n  }\n}\n";
        MCGuiWriteFile(agyFile, agyOriginal);
        MCInstallBarSetMuted(MCAntigravityHooksOfferKey, NO);
        GCHECK(!MCAntigravityHooksInstalled());
        GCHECK([MCAntigravityHooksPreview() containsString:@"notify --from-antigravity-hook"]);
        GCHECK(Panel(c).noticeBar == nil);
        // The stand-in: a program named corp-agent, started as a task is.
        MCGuiWriteFile([bin stringByAppendingPathComponent:@"corp-agent"], @"#!/bin/sh\nsleep 4\n");
        chmod([bin stringByAppendingPathComponent:@"corp-agent"].fileSystemRepresentation, 0755);
        [Panel(c) selectTab:0];
        [t1 runCommand:[NSString stringWithFormat:@"%@ --profile work -i 'look around'",
                        Quote([bin stringByAppendingPathComponent:@"corp-agent"])]];
    });
    MCGuiWait(@"corp-agent's bar comes over the terminals", 10, ^BOOL { return Panel(c).noticeBar != nil; });
    // The terminal knows corp-agent holds it once the foreground says so:
    // with the session's host owning the pty (CI's session-host step) that
    // comes over the wire after the command line the bar was made from.
    MCGuiWait(@"the terminal runs Antigravity", 4, ^BOOL { return t1.runsAntigravity; });
    MCGuiStep(@"it names Antigravity, its hooks file and what it cannot report; Turn On, then Cancel", ^{
        MCInstallBar *bar = (MCInstallBar *)Panel(c).noticeBar;
        GCHECK_EQ_STR(bar.text, @"mutible can show which Antigravity session has finished or asks "
                                @"you something.");
        GCHECK([bar.installButton.title isEqualToString:@"Turn On…"]);
        // Its tooltip says what agy cannot report.
        NSString *tip = ((NSView *)[bar valueForKey:@"label"]).toolTip;
        GCHECK([tip containsString:@"no hook event for the prompt it shows before running a tool"]);
        GCHECK([tip containsString:@"~/corp-data/config/hooks.json"] ||
               [tip containsString:@"/corp-data/config/hooks.json"]);
        GCHECK(![tip containsString:@"agy"] && ![tip containsString:@".gemini"]);
        MCGuiNote(@"bar's tip: %@", tip);
        GCHECK(t1.runsAntigravity && !t1.runsClaudeCode);
        GCHECK([[NSString stringWithContentsOfFile:agyFile encoding:NSUTF8StringEncoding error:nil]
                   isEqualToString:agyOriginal]);
        alertsBefore = MCGuiAlertsShown().count;
        MCGuiAnswerAlerts(@[@(NSAlertSecondButtonReturn)]);
        [bar.installButton performClick:nil];
    });
    MCGuiWait(@"agy's question was asked", 5, ^BOOL { return MCGuiAlertsShown().count > alertsBefore; });
    MCGuiStep(@"Cancel wrote nothing; then Add the Hook", ^{
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore],
                      @"Add mutible's hook to Antigravity's hooks file?");
        GCHECK([[NSString stringWithContentsOfFile:agyFile encoding:NSUTF8StringEncoding error:nil]
                   isEqualToString:agyOriginal]);
        GCHECK(Panel(c).noticeBar != nil);
        alertsBefore = MCGuiAlertsShown().count;
        MCGuiAnswerAlerts(@[@(NSAlertFirstButtonReturn), @(NSAlertFirstButtonReturn)]);
        [((MCInstallBar *)Panel(c).noticeBar).installButton performClick:nil];
    });
    MCGuiWait(@"Add the Hook, then where it went, and the bar goes", 5, ^BOOL {
        return MCGuiAlertsShown().count >= alertsBefore + 2 && Panel(c).noticeBar == nil;
    });
    MCGuiStep(@"the hook is merged in beside the user's, with one backup", ^{
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore + 1], @"The hook is on");
        NSData *d = [NSData dataWithContentsOfFile:agyFile];
        NSDictionary *j = d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
        GCHECK([j[@"reminder"][@"PreInvocation"][0][@"command"] isEqual:@"./scripts/remind.sh"]);
        NSDictionary *ours = j[@"mutible-waiting-dots"];
        GCHECK_EQ_STR(ours[@"Stop"][0][@"command"], MCAntigravityHooksCommand());
        GCHECK_EQ_STR(ours[@"PreInvocation"][0][@"command"], MCAntigravityHooksCommand());
        GCHECK([ours[@"PreToolUse"][0][@"matcher"] isEqual:@"ask_question"] &&
               [ours[@"PostToolUse"][0][@"matcher"] isEqual:@"ask_question"]);
        // A group for each tool that waits for the user (agy 1.6).
        GCHECK([ours[@"PreToolUse"] count] == 3 && [ours[@"PostToolUse"] count] == 3 &&
               [ours[@"PreToolUse"][1][@"matcher"] isEqual:@"ask_permission"] &&
               [ours[@"PreToolUse"][2][@"matcher"] isEqual:@"ask_custom_permission"]);
        GCHECK_EQ_STR(ours[@"PreToolUse"][0][@"hooks"][0][@"command"], MCAntigravityHooksCommand());
        NSString *dir = agyFile.stringByDeletingLastPathComponent;
        NSArray *backups = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:nil]
            filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:
                @"SELF BEGINSWITH 'hooks.json.mutible-backup-'"]];
        GCHECK(backups.count == 1);
        if (backups.count == 1)
            GCHECK([[NSString stringWithContentsOfFile:[dir stringByAppendingPathComponent:backups[0]]
                                              encoding:NSUTF8StringEncoding error:nil]
                       isEqualToString:agyOriginal]);
        GCHECK(MCAntigravityHooksInstalled() && MCAntigravityHooksPreview() == nil);
        // Started again, the tool brings no bar now.
        GCHECK(!MCOfferAntigravityHooksForTerminal(t1) && Panel(c).noticeBar == nil);
    });
    MCGuiAsync(@"tab 2 starts with no mark", 20, ^(MCGuiDone done) {
        MCGuiRunProcess(@[CLI(), @"notify", @"--terminal",
                          [NSString stringWithFormat:@"%ld", (long)t2.terminalID], @"--state",
                          @"clear", @"--pid", [NSString stringWithFormat:@"%d", getpid()]],
                        nil, ^(int s, NSString *, NSString *) {
            GCHECK(s == 0 && Item(c, 1).attention == MCTabAttentionNone);
            done();
        });
    });
    MCGuiAsync(@"agy's Stop: tab 2 is green, and the hook printed {}", 20, ^(MCGuiDone done) {
        RunAgyHook(t2, AgyHookFile(@"stop", @{@"hookEventName": @"Stop",
                                              @"terminationReason": @"NO_TOOL_CALL",
                                              @"fullyIdle": @YES, @"executionNum": @0}),
                   ^(int status, NSString *out) {
            GCHECK(status == 0 && [out isEqualToString:@"{}\n"]);
            GCHECK(Item(c, 1).attention == MCTabAttentionDone && [Badge() isEqualToString:@""]);
            GCHECK([[[MCTerminalAttention shared] sessionIdForTerminal:t2] isEqualToString:kAgyConv]);
            // agy 1.6.1 names transcript_full.jsonl; mutible keeps the
            // transcript.jsonl it indexes.
            NSString *transcript = [[MCTerminalAttention shared] transcriptForTerminal:t2];
            MCGuiNote(@"agy transcript: %@", transcript);
            GCHECK([transcript hasSuffix:@"/.system_generated/logs/transcript.jsonl"]);
            done();
        });
    });
    MCGuiAsync(@"PreInvocation: working again, the dot goes", 20, ^(MCGuiDone done) {
        RunAgyHook(t2, AgyHookFile(@"pre", @{@"hookEventName": @"PreInvocation", @"invocationNum": @0}),
                   ^(int status, NSString *out) {
            GCHECK(status == 0 && [out isEqualToString:@"{}\n"]);
            GCHECK(Item(c, 1).attention == MCTabAttentionNone);
            done();
        });
    });
    MCGuiAsync(@"ask_question: orange at once, the question as the tooltip", 20, ^(MCGuiDone done) {
        NSDictionary *call = @{@"id": @"t9", @"name": @"ask_question",
                               @"args": @{@"questions": @[@{@"question": @"Which database?",
                                                            @"options": @[@"sqlite", @"postgres"],
                                                            @"is_multi_select": @NO}]}};
        RunAgyHook(t2, AgyHookFile(@"ask", @{@"hookEventName": @"PreToolUse", @"toolCall": call,
                                             @"stepIdx": @4}),
                   ^(int status, NSString *out) {
            GCHECK(status == 0 && [out isEqualToString:@"{}\n"]);
            GCHECK(Item(c, 1).attention == MCTabAttentionWaiting && [Badge() isEqualToString:@"1"]);
            GCHECK([Item(c, 1).toolTip hasPrefix:@"Which database?\n"]);
            done();
        });
    });
    MCGuiAsync(@"another tool finishing, or a model call, is no answer", 20, ^(MCGuiDone done) {
        RunAgyHook(t2, AgyHookFile(@"other", @{@"hookEventName": @"PostToolUse",
                                               @"toolCall": @{@"name": @"run_command"}}),
                   ^(int s1, NSString *) {
            RunAgyHook(t2, AgyHookFile(@"pre2", @{@"hookEventName": @"PreInvocation"}),
                       ^(int s2, NSString *) {
                GCHECK(s1 == 0 && s2 == 0);
                GCHECK(Item(c, 1).attention == MCTabAttentionWaiting &&
                       [Item(c, 1).toolTip hasPrefix:@"Which database?\n"]);
                done();
            });
        });
    });
    MCGuiAsync(@"ask_question's own PostToolUse answers it", 20, ^(MCGuiDone done) {
        RunAgyHook(t2, AgyHookFile(@"answered", @{@"hookEventName": @"PostToolUse",
                                                  @"toolCall": @{@"name": @"ask_question"}}),
                   ^(int status, NSString *) {
            GCHECK(status == 0 && Item(c, 1).attention == MCTabAttentionNone &&
                   [Badge() isEqualToString:@""]);
            done();
        });
    });
    MCGuiAsync(@"ask_permission (agy 1.6): orange, asking for permission", 20, ^(MCGuiDone done) {
        RunAgyHook(t2, AgyHookFile(@"perm", @{@"hookEventName": @"PreToolUse", @"stepIdx": @6,
                                              @"toolCall": @{@"id": @"t10", @"name": @"ask_permission",
                                                             @"args": @{}}}),
                   ^(int status, NSString *out) {
            GCHECK(status == 0 && [out isEqualToString:@"{}\n"]);
            GCHECK(Item(c, 1).attention == MCTabAttentionWaiting && [Badge() isEqualToString:@"1"]);
            GCHECK([Item(c, 1).toolTip hasPrefix:@"Antigravity asks for permission\n"]);
            if (![Item(c, 1).toolTip hasPrefix:@"Antigravity asks for permission\n"])
                MCGuiNote(@"tooltip: %@", Item(c, 1).toolTip);
            done();
        });
    });
    MCGuiAsync(@"ask_permission's own PostToolUse answers it", 20, ^(MCGuiDone done) {
        RunAgyHook(t2, AgyHookFile(@"permitted", @{@"hookEventName": @"PostToolUse",
                                                   @"toolCall": @{@"id": @"t10", @"name": @"ask_permission"}}),
                   ^(int status, NSString *) {
            GCHECK(status == 0 && Item(c, 1).attention == MCTabAttentionNone &&
                   [Badge() isEqualToString:@""]);
            done();
        });
    });
    MCGuiAsync(@"outside mutible, and on garbage: {} and exit 0", 20, ^(MCGuiDone done) {
        NSString *cmd = [NSString stringWithFormat:
            @"%1$@ notify --from-antigravity-hook < %2$@ && echo garbage | %1$@ notify --from-agy-hook && "
            @"%1$@ notify --from-antigravity-hook --what < /dev/null",
            Quote(CLI()), Quote(AgyHookFile(@"outside", @{@"hookEventName": @"Stop"}))];
        MCGuiRunProcess(@[@"/bin/sh", @"-c", cmd], NoVariables(), ^(int status, NSString *out,
                                                                    NSString *err) {
            GCHECK(status == 0 && [out isEqualToString:@"{}\n{}\n{}\n"] && err.length == 0);
            if (![out isEqualToString:@"{}\n{}\n{}\n"]) MCGuiNote(@"printed: %@ / %@", out, err);
            done();
        });
    });
    MCGuiStep(@"mutible > Remove Antigravity Hooks…: Remove the Hook, then what happened", ^{
        NSMenuItem *item = nil, *install = nil;
        for (NSMenuItem *top in NSApp.mainMenu.itemArray)
            for (NSMenuItem *i in top.submenu.itemArray) {
                if (i.action == @selector(removeAntigravityHooks:)) item = i;
                if (i.action == @selector(installAntigravityHooks:)) install = i;
            }
        GCHECK([item.title isEqualToString:@"Remove Antigravity Hooks…"]);
        GCHECK([install.title isEqualToString:@"Install Antigravity Hooks…"]);
        alertsBefore = MCGuiAlertsShown().count;
        MCGuiAnswerAlerts(@[@(NSAlertFirstButtonReturn), @(NSAlertFirstButtonReturn)]);
        if (item) [NSApp sendAction:item.action to:item.target from:item];
    });
    MCGuiWait(@"it asks, then says what it did", 5, ^BOOL {
        return MCGuiAlertsShown().count >= alertsBefore + 2;
    });
    MCGuiStep(@"undone: the user's hook as it was, a second backup, and no hook of mutible's", ^{
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore],
                      @"Remove mutible's hook from Antigravity's hooks file?");
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore + 1], @"The hook is off");
        NSData *d = [NSData dataWithContentsOfFile:agyFile];
        id now = d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
        id before = [NSJSONSerialization JSONObjectWithData:[agyOriginal dataUsingEncoding:NSUTF8StringEncoding]
                                                    options:0 error:nil];
        GCHECK(now && [now isEqual:before]);
        GCHECK(!MCAntigravityHooksInstalled());
        NSArray *backups = [[NSFileManager.defaultManager
            contentsOfDirectoryAtPath:agyFile.stringByDeletingLastPathComponent error:nil]
            filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:
                @"SELF BEGINSWITH 'hooks.json.mutible-backup-'"]];
        GCHECK(backups.count == 2);
        // A hook as mutible 1.6.37 and earlier wrote it (--from-agy-hook)
        // is ours and installed: nothing is offered for the rename alone.
        MCGuiWriteFile(agyFile, [NSString stringWithUTF8String:ControlChannel::prettyJson(
            AntigravityHooks::configuration("mutible notify --from-agy-hook")).c_str()]);
        GCHECK(MCAntigravityHooksInstalled() && MCAntigravityHooksPreview() == nil);
        GCHECK(!MCOfferAntigravityHooksForTerminal(t1) && Panel(c).noticeBar == nil);
        MCGuiWriteFile(agyFile, agyOriginal);
    });
    MCGuiWait(@"the stand-in has exited", 10, ^BOOL { return t1.atPrompt; });
    MCGuiStep(@"the settings go back, and Antigravity's files with them", ^{
        MCGuiSetSettings(agySettingsWere);
        GCHECK([MCAntigravityHooksPath() hasSuffix:@"/.gemini/config/hooks.json"]);
        [NSFileManager.defaultManager
            removeItemAtPath:[NSHomeDirectory() stringByAppendingPathComponent:@"corp-data"]
                       error:nil];
    });


    MCGuiStep(@"the suite's window closes, leaving the first window to the next suite", ^{
        [c.window close];
        c = nil;
        t1 = t2 = t3 = nil;
        MCGuiSetKeyWindow(nil);
        MCSetEnv("MUTIBLE_CLAUDE_PROJECTS", nullptr);
        MCSetEnv("MUTIBLE_CLAUDE_TMP", nullptr);
        GCHECK(Win(gDir) == nil);
        GCHECK_EQ_STR(Badge(), @"");
    });
}
