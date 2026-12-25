// AgentsSuite.mm — `make guitest SUITES=agents`: the Agents panel
// (Shift+Cmd+A), the Evidence view, the Worktrees node in the file tree with
// Compare with Main and Open in New Window, what a session changed in one
// of its files (and the edits in its Evidence), and terminal paths resolved
// through the folder's worktrees and scratchpads. Last, the plan usage
// forecast under the panel's heading (A13): from a fixture transcript and
// status line log, then the status line log turned on over an existing
// status line and undone, in a scratch CLAUDE_CONFIG_DIR, and the
// `mutible statusline` wrapper itself logging and chaining. Then the same
// heading with agent.harness = antigravity and agent.command naming a
// stand-in that is not called agy (`corp-agent`, as a company's own build
// of Antigravity might be): agy 1.6.1's `usage --json` shown as what is
// left of the weekly limit, the stand-in asked no more than once however
// often the panel reloads, its failure said in its own name, and Claude
// Code's forecast back when the harness is.
//
// The world is scratch: a git repository with a worktree where Claude Code
// would make one, and a transcripts folder and a temp root built from
// tests/fixtures/claude (the paths in them rewritten to the scratch ones),
// named through MUTIBLE_CLAUDE_PROJECTS and MUTIBLE_CLAUDE_TMP. The real
// ~/.claude and /private/tmp/claude-<uid> are never read or written.
//
// Last, Antigravity's sessions: agent.antigravity-home names a folder in
// the scratch HOME other than ~/.gemini, which gets an antigravity-cli
// folder built from tests/fixtures/antigravity/cli (two
// sessions recorded from agy 1.1.22, a written subagent, another folder's
// session and a Cmd+I run; the database made from its SQL), and a window
// on its folder lists them, opens their Evidence and drops a task's
// "starting" row for the session that stands for it; the setting put back
// to ~/.gemini empties the list, and set again fills it; a stand-in agy in
// a terminal whose shell is outside the folder, holding another folder's
// conversation open, has that conversation listed, and one holding none
// has a row from its process and terminal alone; Open in
// Conversation on a row opens that session in the Antigravity Conversation
// pane, whose agent is the acp suite's stand-in. The tree is
// removed after; the real ~/.gemini is never read or written.
#import "Harness.h"
#import "EditorController.h"
#import "AgentModel.h"
#import "AntigravityUsageModel.h"
#import "AgentPages.h"
#import "AgentWindow.h"
#import "AntigravityHooksOffer.h"
#import "AppSettings.h"
#import "InstallPanel.h"
#import "ChangeReviewPage.h"
#import "AgentsPanel.h"
#import "CompareView.h"
#import "ControlServer.h"
#import "ConversationPane.h"
#import "ConversationSession.h"
#import "ConversationTranscript.h"
#import "GitPanel.h"
#import "EditorController+Private.h"
#import "Lsp.h"
#import "LspPicker.h"
#import "Terminal.h"
#import "TerminalPanel.h"
#import "StatusLineOffer.h"
#import "UsageView.h"
#include "AcpPane.h"
#include <sqlite3.h>
#include <string>
#include <sys/stat.h>
#include <sys/time.h>

// Private methods the checks reach.
@interface TerminalView (AgentsSuite)
- (MCTermLink *)linkInLine:(const std::string &)line atByte:(size_t)byte;
@end
@interface EditorController (AgentsSuite) <MCAgentWorkHost>
- (void)compareWorktreeWithMain:(id)sender;
- (void)openWorktreeInNewWindow:(id)sender;
- (void)toggleHiddenFiles:(id)sender;
@end

namespace {

NSString *gBase, *gProj, *gReal, *gProjects, *gTmp, *gSessDir, *gWorktree, *gWorktreeReal;
NSString *const kSid = @"1e1f578c-45c6-4cb5-92e5-84e11a306454";
NSString *const kAgent = @"a1ad4e3e0a7ec7fd2";

NSString *JsonLine(id obj) {
    NSData *d = [NSJSONSerialization dataWithJSONObject:obj options:0 error:nil];
    return [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding];
}

NSString *Stamp(NSTimeInterval ago) {
    NSISO8601DateFormatter *f = [NSISO8601DateFormatter new];
    f.formatOptions = NSISO8601DateFormatWithInternetDateTime | NSISO8601DateFormatWithFractionalSeconds;
    return [f stringFromDate:[NSDate dateWithTimeIntervalSinceNow:-ago]];
}

NSMutableDictionary *Head(NSString *type, NSString *sid, NSTimeInterval ago) {
    return [@{@"parentUuid": NSNull.null, @"isSidechain": @NO, @"type": type,
              @"timestamp": Stamp(ago), @"cwd": gReal, @"sessionId": sid,
              @"version": @"9.9.9", @"gitBranch": @"main"} mutableCopy];
}
NSString *Prompt(NSString *sid, NSTimeInterval ago, NSString *text) {
    NSMutableDictionary *d = Head(@"user", sid, ago);
    d[@"message"] = @{@"role": @"user", @"content": text};
    return JsonLine(d);
}
NSString *Use(NSString *sid, NSTimeInterval ago, NSString *ident, NSString *name, NSDictionary *input) {
    NSMutableDictionary *d = Head(@"assistant", sid, ago);
    d[@"message"] = @{@"id": [@"msg_" stringByAppendingString:ident], @"role": @"assistant",
                      @"content": @[@{@"type": @"tool_use", @"id": ident, @"name": name, @"input": input}]};
    return JsonLine(d);
}
NSString *Result(NSString *sid, NSTimeInterval ago, NSString *ident, NSString *content, BOOL error) {
    NSMutableDictionary *d = Head(@"user", sid, ago);
    d[@"message"] = @{@"role": @"user",
                      @"content": @[@{@"tool_use_id": ident, @"type": @"tool_result",
                                      @"content": content, @"is_error": @(error)}]};
    return JsonLine(d);
}
NSString *Reply(NSString *sid, NSTimeInterval ago, NSString *ident, NSString *text) {
    NSMutableDictionary *d = Head(@"assistant", sid, ago);
    d[@"message"] = @{@"id": ident, @"role": @"assistant",
                      @"content": @[@{@"type": @"text", @"text": text}]};
    return JsonLine(d);
}

void Append(NSString *path, NSString *lines) {
    NSFileHandle *h = [NSFileHandle fileHandleForWritingAtPath:path];
    [h seekToEndOfFile];
    [h writeData:[lines dataUsingEncoding:NSUTF8StringEncoding]];
    [h closeFile];
}

void SetAge(NSString *path, NSTimeInterval ago) {
    struct timeval tv[2];
    tv[0].tv_sec = tv[1].tv_sec = (time_t)([NSDate date].timeIntervalSince1970 - ago);
    tv[0].tv_usec = tv[1].tv_usec = 0;
    utimes(path.fileSystemRepresentation, tv);
}

BOOL Git(NSString *dir, NSArray<NSString *> *args) {
    MCGitResult *r = MCGitRunSync(dir, args);
    if (!r.ok) MCGuiNote(@"git %@ failed: %@", [args componentsJoinedByString:@" "], r.errorText);
    return r.ok;
}

NSString *Lines(int from, int to, NSString *prefix) {
    NSMutableString *s = [NSMutableString string];
    for (int i = from; i <= to; i++) [s appendFormat:@"%@ line %d\n", prefix, i];
    return s;
}

// The scratch world (see the top of the file).
void BuildWorld() {
    NSFileManager *fm = NSFileManager.defaultManager;
    gBase = [MCGuiScratch() stringByAppendingPathComponent:@"agents"];
    gProj = [gBase stringByAppendingPathComponent:@"proj"];
    gProjects = [gBase stringByAppendingPathComponent:@"claude/projects"];
    gTmp = [gBase stringByAppendingPathComponent:@"claude-tmp"];
    [fm createDirectoryAtPath:gProj withIntermediateDirectories:YES attributes:nil error:nil];
    [fm createDirectoryAtPath:gTmp withIntermediateDirectories:YES attributes:nil error:nil];
    gReal = gProj.stringByResolvingSymlinksInPath;
    gTmp = gTmp.stringByResolvingSymlinksInPath;
    char buf[PATH_MAX];
    if (realpath(gProj.fileSystemRepresentation, buf)) gReal = @(buf);
    if (realpath(gTmp.fileSystemRepresentation, buf)) gTmp = @(buf);

    // The repository: main has src/Terminal.mm and src/only-main.txt; the
    // worktree changes Terminal.mm and adds LspClient.h in a commit, and has
    // an untracked notes.md.
    MCGuiWriteFile([gProj stringByAppendingPathComponent:@"src/Terminal.mm"], Lines(1, 1500, @"main"));
    MCGuiWriteFile([gProj stringByAppendingPathComponent:@"scripts/mutible-launcher"], @"#!/bin/sh\n");
    MCGuiWriteFile([gProj stringByAppendingPathComponent:@".gitignore"], @".claude/\n");
    Git(gProj, @[@"init", @"-q", @"-b", @"main"]);
    Git(gProj, @[@"add", @"-A"]);
    Git(gProj, @[@"commit", @"-q", @"-m", @"first"]);
    gWorktree = [gProj stringByAppendingFormat:@"/.claude/worktrees/agent-%@", kAgent];
    gWorktreeReal = [gReal stringByAppendingFormat:@"/.claude/worktrees/agent-%@", kAgent];
    Git(gProj, @[@"worktree", @"add", @"-q", @"-b", [@"worktree-agent-" stringByAppendingString:kAgent],
                 gWorktree]);
    MCGuiWriteFile([gWorktree stringByAppendingPathComponent:@"src/Terminal.mm"],
                   Lines(1, 1500, @"worktree"));
    MCGuiWriteFile([gWorktree stringByAppendingPathComponent:@"src/LspClient.h"], @"// client\n");
    MCGuiWriteFile([gWorktree stringByAppendingPathComponent:@"src/LspPicker.h"], @"// picker\n");
    Git(gWorktree, @[@"add", @"src"]);
    Git(gWorktree, @[@"commit", @"-q", @"-m", @"agent work"]);
    MCGuiWriteFile([gWorktree stringByAppendingPathComponent:@"notes.md"], @"# notes\n");
    // Only in the folder, made after the worktree left it.
    MCGuiWriteFile([gProj stringByAppendingPathComponent:@"src/only-main.txt"], @"only here\n");
    // The worktree's copy of Terminal.mm is the newer one.
    SetAge([gProj stringByAppendingPathComponent:@"src/Terminal.mm"], 3600);

    // The transcripts: the fixtures, with their paths moved here.
    NSString *fixtures = [MCGuiBuildDir().stringByDeletingLastPathComponent
        stringByAppendingPathComponent:@"tests/fixtures/claude/projects/-Users-user-Code-public-minicode"];
    gSessDir = [gProjects stringByAppendingPathComponent:@"-agents-proj"];
    NSDirectoryEnumerator *e = [fm enumeratorAtPath:fixtures];
    for (NSString *rel in e) {
        NSString *src = [fixtures stringByAppendingPathComponent:rel];
        BOOL isDir = NO;
        [fm fileExistsAtPath:src isDirectory:&isDir];
        if (isDir) continue;
        NSString *text = [NSString stringWithContentsOfFile:src encoding:NSUTF8StringEncoding error:nil];
        text = [text stringByReplacingOccurrencesOfString:@"/Users/user/Code/public/minicode"
                                               withString:gReal];
        text = [text stringByReplacingOccurrencesOfString:@"/private/tmp/claude-501" withString:gTmp];
        MCGuiWriteFile([gSessDir stringByAppendingPathComponent:rel], text);
    }
    // Both fixture transcripts were last written an hour ago: finished.
    NSString *mainT = [gSessDir stringByAppendingFormat:@"/%@.jsonl", kSid];
    SetAge(mainT, 3600);
    SetAge([gSessDir stringByAppendingFormat:@"/%@/subagents/agent-%@.jsonl", kSid, kAgent], 3600);
    // The main session's scratchpad exists; the file the subagent wrote
    // there does not (struck through in the panel).
    [fm createDirectoryAtPath:[gTmp stringByAppendingFormat:@"/-Users-user-Code-public-minicode/%@/scratchpad", kSid]
  withIntermediateDirectories:YES attributes:nil error:nil];

    // A session whose last test run failed while its last message says all
    // is well (the spec's acceptance check for R3.3).
    NSString *fail = @"sess-fail";
    NSMutableString *f = [NSMutableString string];
    [f appendFormat:@"%@\n", Prompt(fail, 900, @"Make the parser faster")];
    // It also made hello.py and edited it twice; the file is as it left it.
    NSString *hello = [gReal stringByAppendingPathComponent:@"hello.py"];
    NSString *made = @"def hello():\n    print('hi')\n\n\ndef main():\n    hello()\n";
    [f appendFormat:@"%@\n", Use(fail, 898, @"h1", @"Write", @{@"file_path": hello, @"content": made})];
    [f appendFormat:@"%@\n", Result(fail, 897, @"h1",
                                    [@"File created successfully at: " stringByAppendingString:hello], NO)];
    [f appendFormat:@"%@\n", Use(fail, 896, @"h2", @"Edit",
                                 @{@"file_path": hello, @"old_string": @"print('hi')",
                                   @"new_string": @"print('hello, world')", @"replace_all": @NO})];
    [f appendFormat:@"%@\n", Result(fail, 895, @"h2", @"The file has been updated successfully.", NO)];
    [f appendFormat:@"%@\n", Use(fail, 894, @"h3", @"Edit",
                                 @{@"file_path": hello, @"old_string": @"    hello()\n",
                                   @"new_string": @"    hello()\n    hello()\n", @"replace_all": @NO})];
    [f appendFormat:@"%@\n", Result(fail, 893, @"h3", @"The file has been updated successfully.", NO)];
    MCGuiWriteFile([gProj stringByAppendingPathComponent:@"hello.py"],
                   @"def hello():\n    print('hello, world')\n\n\ndef main():\n    hello()\n    hello()\n");
    [f appendFormat:@"%@\n", Use(fail, 890, @"t1", @"Bash",
                                 @{@"command": @"make test 2>&1 | tail -3", @"description": @"Run the tests"})];
    [f appendFormat:@"%@\n", Result(fail, 880, @"t1", @"building\n12 passed, 0 failed", NO)];
    [f appendFormat:@"%@\n", Use(fail, 870, @"t2", @"Bash",
                                 @{@"command": @"make test", @"description": @"Run the tests again"})];
    [f appendFormat:@"%@\n", Result(fail, 860, @"t2", @"building\nFAIL parser\n10 passed, 2 failed", YES)];
    [f appendFormat:@"%@\n", Reply(fail, 850, @"m9", @"Done: the parser is faster and all tests pass.")];
    NSString *failT = [gSessDir stringByAppendingPathComponent:@"sess-fail.jsonl"];
    MCGuiWriteFile(failT, f);
    SetAge(failT, 850);

    // A session with a large output (about 1.3 MB, kept in the transcript)
    // and a command to type into a terminal.
    NSString *big = @"sess-big";
    NSMutableString *b = [NSMutableString string];
    [b appendFormat:@"%@\n", Prompt(big, 700, @"Count to a lot")];
    [b appendFormat:@"%@\n", Use(big, 690, @"b1", @"Bash",
                                 @{@"command": @"seq 1 120000 | sed 's/^/number /'",
                                   @"description": @"Print many lines"})];
    [b appendFormat:@"%@\n", Result(big, 680, @"b1", Lines(1, 120000, @"number"), NO)];
    [b appendFormat:@"%@\n", Use(big, 670, @"b2", @"Bash",
                                 @{@"command": @"echo agents-typed-$((6*7))",
                                   @"description": @"Say the answer"})];
    [b appendFormat:@"%@\n", Result(big, 660, @"b2", @"agents-typed-42", NO)];
    [b appendFormat:@"%@\n", Reply(big, 650, @"m8", @"Counted.")];
    NSString *bigT = [gSessDir stringByAppendingPathComponent:@"sess-big.jsonl"];
    MCGuiWriteFile(bigT, b);
    SetAge(bigT, 650);

    // A session with every kind of entry the Evidence page tells apart
    // (A6), kept outside the transcripts folder so the panel's counts stay.
    NSString *kinds = @"sess-kinds";
    NSMutableString *k = [NSMutableString string];
    [k appendFormat:@"%@\n", Prompt(kinds, 600, @"Make **tabs** faster.\n\n- keep the order\n- no new keys")];
    [k appendFormat:@"%@\n", Reply(kinds, 599, @"mk1",
        @"## Plan\nRead `Tabs.mm` first, then **measure**.\n\n```python\nprint('hi')\n```")];
    [k appendFormat:@"%@\n", Use(kinds, 598, @"k1", @"Read",
                                 @{@"file_path": [gReal stringByAppendingPathComponent:@"src/Terminal.mm"]})];
    [k appendFormat:@"%@\n", Result(kinds, 597, @"k1", @"1\tmain line 1", NO)];
    [k appendFormat:@"%@\n", Use(kinds, 596, @"k2", @"WebFetch", @{@"url": @"https://example.com/doc",
                                                                   @"prompt": @"Summarize"})];
    [k appendFormat:@"%@\n", Result(kinds, 595, @"k2", @"Claude requested permissions to use WebFetch", YES)];
    [k appendFormat:@"%@\n", Use(kinds, 594, @"k3", @"Bash", @{@"command": @"make 2>&1",
                                                               @"description": @"Build it"})];
    NSMutableDictionary *built = Head(@"user", kinds, 593);
    built[@"message"] = @{@"role": @"user", @"content": @[@{@"tool_use_id": @"k3", @"type": @"tool_result",
                                                           @"content": @"compiled 12 files\nwarning: unused x",
                                                           @"is_error": @NO}]};
    built[@"toolUseResult"] = @{@"stdout": @"compiled 12 files", @"stderr": @"warning: unused x"};
    [k appendFormat:@"%@\n", JsonLine(built)];
    [k appendFormat:@"%@\n", Use(kinds, 592, @"k4", @"Bash", @{@"command": @"false", @"description": @"Fail"})];
    [k appendFormat:@"%@\n", Result(kinds, 591, @"k4", @"Exit code 1\nit broke", YES)];
    [k appendFormat:@"%@\n", Use(kinds, 590, @"k5", @"Agent", @{@"description": @"Look for slow paths",
                                                                @"subagent_type": @"Explore", @"prompt": @"Go"})];
    NSMutableDictionary *spawned = Head(@"user", kinds, 589);
    spawned[@"message"] = @{@"role": @"user", @"content": @[@{@"tool_use_id": @"k5", @"type": @"tool_result",
                                                             @"content": @"Found two"}]};
    spawned[@"toolUseResult"] = @{@"agentId": @"abc123"};
    [k appendFormat:@"%@\n", JsonLine(spawned)];
    [k appendFormat:@"%@\n", Use(kinds, 588, @"k6", @"SendMessage",
                                 @{@"to": @"abc123", @"summary": @"More", @"message": @"Look at **draw** too"})];
    NSMutableDictionary *peer = Head(@"user", kinds, 587);
    peer[@"origin"] = @{@"kind": @"peer", @"from": @"bridge:session_X", @"name": @"Linux port",
                        @"body": @"Bookmarks are **merged**."};
    peer[@"message"] = @{@"role": @"user", @"content": @"Another Claude session sent a message:\n"
                         @"<cross-session-message from=\"bridge:session_X\" from-name=\"Linux port\">\n"
                         @"Bookmarks are **merged**.\n</cross-session-message>"};
    [k appendFormat:@"%@\n", JsonLine(peer)];
    NSMutableDictionary *note = Head(@"user", kinds, 586);
    note[@"origin"] = @{@"kind": @"task-notification"};
    note[@"message"] = @{@"role": @"user", @"content": @"<task-notification>\n<status>completed</status>\n"
                         @"<summary>Background command \"Wait for CI\" completed (exit code 0)</summary>\n"
                         @"</task-notification>"};
    [k appendFormat:@"%@\n", JsonLine(note)];
    NSMutableDictionary *hook = Head(@"attachment", kinds, 585);
    hook[@"attachment"] = @{@"type": @"hook_non_blocking_error", @"hookName": @"PostToolUse:Edit",
                            @"stderr": @"lint failed\n", @"stdout": @"", @"exitCode": @1};
    [k appendFormat:@"%@\n", JsonLine(hook)];
    [k appendFormat:@"%@\n", Reply(kinds, 584, @"mk2", @"Done: tabs are *faster*.")];
    MCGuiWriteFile([gBase stringByAppendingPathComponent:@"kinds/sess-kinds.jsonl"], k);

    MCSetEnv("MUTIBLE_CLAUDE_PROJECTS", gProjects.fileSystemRepresentation);
    MCSetEnv("MUTIBLE_CLAUDE_TMP", gTmp.fileSystemRepresentation);
}

NSString *Real(NSString *p) {
    char buf[PATH_MAX];
    return p && realpath(p.fileSystemRepresentation, buf) ? @(buf) : p;
}

EditorController *Win() {
    for (EditorController *c in MCGuiControllers())
        if ([c.rootPath isEqualToString:gProj]) return c;
    return nil;
}
MCAgentWindow *Agents(EditorController *c) { return [c valueForKey:@"agents"]; }
MCAgentsPanel *Panel(EditorController *c) { return Agents(c).panel; }

NSInteger RowWith(MCAgentsPanel *p, NSString *text) {
    NSArray<NSString *> *rows = [p rowDescriptions];
    for (NSUInteger i = 0; i < rows.count; i++)
        if ([rows[i] containsString:text]) return (NSInteger)i;
    return -1;
}

NSDictionary *ActiveTab(EditorController *c) {
    for (NSDictionary *t in [c controlTabs])
        if ([t[@"active"] boolValue]) return t;
    return nil;
}

id ActivePage(EditorController *c) {
    id tab = [c valueForKey:@"activeTab"];
    return [tab valueForKey:@"page"];
}

void ScrollViewsIn(NSView *v, NSMutableArray<NSScrollView *> *out) {
    if ([v isKindOfClass:NSScrollView.class]) [out addObject:(NSScrollView *)v];
    for (NSView *s in v.subviews) ScrollViewsIn(s, out);
}

// The points `needle` last shows in, to the half point (the entries come
// after the page's top); 0 when it is not there.
CGFloat SizeOf(NSTextView *tv, NSString *needle) {
    const NSRange r = [tv.string rangeOfString:needle options:NSBackwardsSearch];
    if (r.location == NSNotFound) return 0;
    NSFont *f = [tv.textStorage attribute:NSFontAttributeName atIndex:r.location effectiveRange:NULL];
    return round(f.pointSize * 2) / 2;
}

// The line of text at the top of what a text view shows. All of it is laid
// out first: AppKit scrolls to keep its place as lines above are.
NSString *TextAtTop(NSTextView *tv) {
    [tv.layoutManager ensureLayoutForTextContainer:tv.textContainer];
    const NSPoint p = NSMakePoint(0, NSMinY(tv.enclosingScrollView.contentView.bounds) -
                                         tv.textContainerInset.height);
    const NSUInteger glyph = [tv.layoutManager glyphIndexForPoint:p inTextContainer:tv.textContainer];
    const NSUInteger at = [tv.layoutManager characterIndexForGlyphAtIndex:glyph];
    return [tv.string substringWithRange:[tv.string lineRangeForRange:NSMakeRange(at, 0)]];
}

NSEvent *Key(NSWindow *w, unsigned short code, NSString *chars) {
    return [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0
                           timestamp:NSProcessInfo.processInfo.systemUptime
                        windowNumber:w.windowNumber context:nil characters:chars
         charactersIgnoringModifiers:chars isARepeat:NO keyCode:code];
}

NSString *Arrow(unichar c) { return [NSString stringWithCharacters:&c length:1]; }

NSMenuItem *MenuItem(NSMenu *menu, NSString *title) {
    for (NSMenuItem *item in menu.itemArray) {
        if ([item.title isEqualToString:title]) return item;
        if (item.submenu)
            if (NSMenuItem *found = MenuItem(item.submenu, title)) return found;
    }
    return nil;
}

// The longest the main thread went without a turn while `until` was false.
// The main thread's longest gap between two timer fires, and the most CPU
// time it spent within one (ms): what the checks bound, since a gap on a
// loaded machine is mostly the thread waiting for a core.
struct Gaps {
    CFAbsoluteTime last = 0;
    double worst = 0;
    double lastCpu = 0, worstCpu = 0;
    void reset() {
        last = CFAbsoluteTimeGetCurrent();
        worst = 0;
        lastCpu = MCGuiThreadCpuMs();
        worstCpu = 0;
    }
};

}  // namespace

MC_GUI_SUITE(agents) {
    __block EditorController *c = nil;
    __block CFAbsoluteTime appendedAt = 0;
    __block double liveDelay = -1;
    __block NSTimer *gapTimer = nil;
    __block Gaps *gaps = new Gaps();
    __block TerminalView *term = nil;
    __block NSUInteger windowsBefore = 0;

    MCGuiStep(@"a scratch repository with a worktree, and transcripts from the fixtures", ^{
        BuildWorld();
        GCHECK([NSFileManager.defaultManager fileExistsAtPath:[gWorktree stringByAppendingPathComponent:@"src/LspClient.h"]]);
        GCHECK(([NSFileManager.defaultManager fileExistsAtPath:[gSessDir stringByAppendingFormat:@"/%@.jsonl", kSid]]));
        [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:gProj];
        c = Win();
        GCHECK(c != nil);
        MCGuiSetKeyWindow(c.window);
    });

    // ------------------------------------------------------------- the key
    MCGuiStep(@"Shift+Cmd+A is View > Toggle Agents and no other item's key", ^{
        NSDictionary<NSString *, NSArray<NSString *> *> *keys = MCGuiMenuKeys();
        NSString *k = [NSString stringWithFormat:@"%lu:a",
                       (unsigned long)(NSEventModifierFlagCommand | NSEventModifierFlagShift)];
        GCHECK([keys[k] isEqualToArray:@[@"Toggle Agents"]]);
        for (NSString *key in keys)
            if ([keys[key] count] > 1) MCGuiNote(@"shared key %@: %@", key, keys[key]);
        // The item's action through the responder chain, as the menu sends it
        // (an app that is never active gets no menu key equivalents here).
        NSMenuItem *item = MenuItem(NSApp.mainMenu, @"Toggle Agents");
        GCHECK(item != nil && [(id)NSApp.delegate validateMenuItem:item]);
        GCHECK([NSApp sendAction:item.action to:item.target from:item]);
        GCHECK([[c valueForKey:@"agentsVisible"] boolValue]);
        GCHECK(Panel(c).superview != nil && Panel(c).window == c.window);
        GCHECK(Panel(c).frame.size.width > 100);
    });

    // ----------------------------------------------------------- the rows
    MCGuiWait(@"the sessions are listed", 10, ^BOOL {
        return RowWith(Panel(c), @"Placeholder request for the main session.") >= 0 &&
               RowWith(Panel(c), @"Make the parser faster") >= 0 &&
               RowWith(Panel(c), @"Count to a lot") >= 0;
    });

    MCGuiStep(@"rows: newest first, state, branch, age and counts", ^{
        MCAgentsPanel *p = Panel(c);
        NSArray<NSString *> *rows = [p rowDescriptions];
        if (rows.count != 3) MCGuiNote(@"rows: %@", rows);
        GCHECK(rows.count == 3);   // subagents only show under their parent
        GCHECK(RowWith(p, @"Count to a lot") < RowWith(p, @"Make the parser faster"));
        GCHECK(RowWith(p, @"Make the parser faster") < RowWith(p, @"Placeholder request"));
        NSString *main = rows[(NSUInteger)RowWith(p, @"Placeholder request")];
        GCHECK([main hasPrefix:@"S 0 finished "]);
        GCHECK([main containsString:@"1 file, 1 command"]);
        GCHECK([main containsString:@"· main ·"]);
        GCHECK_EQ_STR(p.summaryText, @"4 sessions");
        GCHECK_EQ_STR(p.noticeText, @"");
        NSMenu *m = [p menuForRow:RowWith(p, @"Placeholder request")];
        GCHECK([m itemWithTitle:@"Show Evidence"] != nil);
        GCHECK([m itemWithTitle:@"Adjust Settings…"] != nil);
        MCGuiSnapshot(p, @"agents-panel");
    });

    MCGuiStep(@"Space and Right expand, subagents nest, files group by place", ^{
        MCAgentsPanel *p = Panel(c);
        NSOutlineView *ov = p.outline;
        [p focusList];
        NSInteger mainRow = RowWith(p, @"Placeholder request");
        [ov selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)mainRow] byExtendingSelection:NO];
        [ov keyDown:Key(c.window, 49, @" ")];   // Space
        NSArray<NSString *> *rows = [p rowDescriptions];
        NSInteger sub = RowWith(p, @"S 1 finished LSP rename, references, quick fixes");
        GCHECK(sub > mainRow);
        GCHECK(RowWith(p, @"G In the folder") > mainRow);
        GCHECK(RowWith(p, @"scripts/mutible-launcher") < 0);   // the group is closed
        // Right on the subagent opens it.
        [ov selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)sub] byExtendingSelection:NO];
        [ov keyDown:Key(c.window, 124, Arrow(NSRightArrowFunctionKey))];
        rows = [p rowDescriptions];
        NSInteger inWt = RowWith(p, @"G In its worktree");
        NSInteger outside = RowWith(p, @"G Outside the folder");
        GCHECK(inWt > sub && outside > inWt);
        for (NSInteger r = (NSInteger)rows.count - 1; r > sub; r--)   // open the groups
            if ([rows[(NSUInteger)r] hasPrefix:@"G "]) [ov expandItem:[ov itemAtRow:r]];
        rows = [p rowDescriptions];
        NSInteger client = RowWith(p, [gWorktreeReal stringByAppendingPathComponent:@"src/LspClient.h"]);
        NSInteger picker = RowWith(p, [gWorktreeReal stringByAppendingPathComponent:@"src/LspPicker.h"]);
        NSInteger pad = RowWith(p, @"scratchpad/edit1.py (missing)");
        GCHECK(client > RowWith(p, @"G In its worktree") && picker > client);
        GCHECK(pad > RowWith(p, @"G Outside the folder"));
        GCHECK(RowWith(p, @"src/LspClient.h (missing)") < 0);
        MCGuiSnapshot(p, @"agents-panel-expanded");
    });
    MCGuiStep(@"expanded and narrow, titles still end at the pane's edge: the column fits the list", ^{
        MCAgentsPanel *p = Panel(c);
        NSOutlineView *ov = p.outline;
        NSSplitView *split = [c valueForKey:@"splitView"];
        const CGFloat before = p.frame.size.width;
        [split setPosition:170 ofDividerAtIndex:0];
        [split layoutSubtreeIfNeeded];
        const CGFloat clipW = ov.enclosingScrollView.contentSize.width;
        const CGFloat colW = ov.tableColumns.firstObject.width;
        if (colW > clipW + 0.5) MCGuiNote(@"column %.1f, list %.1f", colW, clipW);
        GCHECK(colW <= clipW + 0.5);
        GCHECK(p.frame.size.width < before);
        // What the rows draw in ends inside what the list shows.
        [ov tile];
        [ov layoutSubtreeIfNeeded];
        const NSRect colRect = [ov rectOfColumn:0];
        if (NSMaxX(colRect) > NSMaxX(ov.enclosingScrollView.contentView.bounds) + 0.5)
            MCGuiNote(@"column rect %@, clip %@", NSStringFromRect(colRect),
                      NSStringFromRect(ov.enclosingScrollView.contentView.bounds));
        GCHECK(NSMaxX(colRect) <= NSMaxX(ov.enclosingScrollView.contentView.bounds) + 0.5);
        NSInteger mainRow = RowWith(p, @"Placeholder request");
        NSView *row = [ov viewAtColumn:0 row:mainRow makeIfNecessary:YES];
        GCHECK([row.toolTip hasPrefix:@"Placeholder request"]);   // the whole title on hover
        MCGuiSnapshot(p, @"agents-panel-narrow");
        [split setPosition:before ofDividerAtIndex:0];
    });

    MCGuiStep(@"Return on a file shows what its session changed there; a missing one opens nothing", ^{
        MCAgentsPanel *p = Panel(c);
        NSOutlineView *ov = p.outline;
        NSInteger client = RowWith(p, @"src/LspClient.h");
        [ov selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)client] byExtendingSelection:NO];
        [ov keyDown:Key(c.window, 36, @"\r")];
        GCHECK_EQ_STR(ActiveTab(c)[@"kind"], @"session-file");
        MCSessionFilePage *pg = ActivePage(c);
        GCHECK([pg isKindOfClass:MCSessionFilePage.class]);
        GCHECK([pg.pageTitle hasPrefix:@"LspClient.h, changed by LSP rename, references, quick fixes"]);
        NSUInteger tabs = [c controlTabs].count;
        [p activateRow:RowWith(p, @"edit1.py (missing)")];
        GCHECK([c controlTabs].count == tabs);
    });
    MCGuiWait(@"the subagent's edit of it is read", 10, ^BOOL {
        MCSessionFilePage *pg = ActivePage(c);
        return [pg isKindOfClass:MCSessionFilePage.class] && pg.loaded;
    });
    MCGuiStep(@"its one edit, no longer in the file; the row's menu still opens the file", ^{
        MCSessionFilePage *pg = ActivePage(c);
        GCHECK(pg.changeCount == 1 && !pg.rebuilt);
        GCHECK([pg.summaryText containsString:@"0 still in the file, 1 changed since"]);
        NSString *one = [pg changeText:0];
        GCHECK([one containsString:@"- old"] && [one containsString:@"+ new"]);
        GCHECK([one containsString:@"No longer in the file"]);
        MCAgentsPanel *p = Panel(c);
        NSMenu *m = [p menuForRow:RowWith(p, @"src/LspClient.h")];
        NSMenuItem *open = [m itemWithTitle:@"Open"];
        GCHECK(open != nil && [m itemWithTitle:@"Show What the Session Changed"] != nil);
        if (open) [NSApp sendAction:open.action to:open.target from:open];
        GCHECK([[ActiveTab(c)[@"path"] description] hasSuffix:@"src/LspClient.h"]);
    });

    // ------------------------------------------------------------ evidence
    MCGuiStep(@"Return on the subagent shows its Evidence in a tab", ^{
        MCAgentsPanel *p = Panel(c);
        NSOutlineView *ov = p.outline;
        NSInteger sub = RowWith(p, @"LSP rename, references, quick fixes");
        [ov selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)sub] byExtendingSelection:NO];
        [ov keyDown:Key(c.window, 36, @"\r")];
        GCHECK_EQ_STR(ActiveTab(c)[@"kind"], @"evidence");
        GCHECK([ActiveTab(c)[@"title"] containsString:@"LSP rename"]);
        GCHECK([ActivePage(c) isKindOfClass:MCEvidencePage.class]);
    });
    MCGuiWait(@"the evidence and its outputs are read", 10, ^BOOL {
        MCEvidencePage *e = ActivePage(c);
        return [e isKindOfClass:MCEvidencePage.class] && e.outputsLoaded;
    });
    MCGuiStep(@"commands in order, errors, test marks and summaries, the final message", ^{
        MCEvidencePage *e = ActivePage(c);
        GCHECK(e.commandCount == 3);
        NSString *c0 = [e commandText:0], *c1 = [e commandText:1], *c2 = [e commandText:2];
        GCHECK([c0 containsString:@"Implement core LSP editing features"]);
        GCHECK([c0 containsString:@"$ ls src"]);
        GCHECK([c0 containsString:@"error"]);
        GCHECK([c0 containsString:@"placeholder output line 2"]);
        GCHECK([c1 containsString:@"TEST make"] && [c1 containsString:@"1 failed, 3,630 passed"]);
        GCHECK([c2 containsString:@"3,631 passed, 0 failed"] && [c2 containsString:@"ok"]);
        GCHECK([c1 containsString:@"Open in Terminal"]);
        GCHECK_EQ_STR(e.finalMessageText, @"Placeholder reply.");
        GCHECK([e.lastTestText containsString:@"3,631 passed, 0 failed"]);
        GCHECK([e.lastTestText containsString:@"Fix the right line and rerun"]);
        GCHECK(e.commandsView.window == c.window && !e.pageView.hidden);
        MCGuiSnapshot(e.pageView, @"agents-evidence");
    });

    MCGuiStep(@"a failed last test sits under a final message that says all pass", ^{
        [Agents(c) showEvidenceForTranscript:[gSessDir stringByAppendingPathComponent:@"sess-fail.jsonl"]
                                        name:@"Make the parser faster"];
    });
    MCGuiWait(@"the failing session's evidence", 10, ^BOOL {
        MCEvidencePage *e = ActivePage(c);
        return [e isKindOfClass:MCEvidencePage.class] && e.outputsLoaded &&
               [e.transcript hasSuffix:@"sess-fail.jsonl"];
    });
    MCGuiStep(@"the failure count shows, whatever the message claims", ^{
        MCEvidencePage *e = ActivePage(c);
        GCHECK([e.finalMessageText containsString:@"all tests pass"]);
        GCHECK([e.lastTestText containsString:@"2 failed, 10 passed"]);
        GCHECK([e.lastTestText containsString:@"reported an error"]);
        GCHECK([[e commandText:0] containsString:@"12 passed, 0 failed"]);
        MCGuiSnapshot(e.pageView, @"agents-evidence-failed");
        // Its file edits are listed too, in time order, before the tests ran.
        GCHECK(e.editCount == 3);
        GCHECK([[e editText:0] containsString:@"Wrote hello.py"]);
        GCHECK([[e editText:1] containsString:@"Edited hello.py"]);
        NSString *all = e.commandsView.string;
        // Among the entries: the last test command is at the top as well.
        const NSUInteger first = [e entryRange:0].location;
        GCHECK(first != NSNotFound && first < all.length);
        if (first == NSNotFound || first >= all.length) return;
        const NSRange list = NSMakeRange(first, all.length - first);
        const NSRange edit = [all rangeOfString:@"Wrote hello.py" options:0 range:list],
                      test = [all rangeOfString:@"Run the tests" options:0 range:list];
        GCHECK(edit.location != NSNotFound && test.location != NSNotFound && edit.location < test.location);
        [e openEdit:1];
        GCHECK_EQ_STR(ActiveTab(c)[@"kind"], @"session-file");
    });
    MCGuiWait(@"hello.py's page is read", 10, ^BOOL {
        MCSessionFilePage *pg = ActivePage(c);
        return [pg isKindOfClass:MCSessionFilePage.class] && pg.loaded;
    });
    MCGuiStep(@"three changes in order, all standing, and the file before the session worked out", ^{
        MCSessionFilePage *pg = ActivePage(c);
        GCHECK([pg.pageTitle isEqualToString:@"hello.py, changed by Make the parser faster"]);
        GCHECK(pg.changeCount == 3 && pg.rebuilt);
        GCHECK([pg.summaryText containsString:@"3 changes, all still in the file"]);
        GCHECK([pg.summaryText containsString:@"The session made this file"]);
        GCHECK([[pg changeText:0] containsString:@"Made the file"]);
        NSString *second = [pg changeText:1];
        GCHECK([second containsString:@"- " ] && [second containsString:@"print('hi')"] &&
               [second containsString:@"+ "] && [second containsString:@"print('hello, world')"]);
        GCHECK(![second containsString:@"No longer"]);
        // The changed words are marked inside the changed line.
        NSTextStorage *ts = pg.textView.textStorage;
        const NSRange hw = [ts.string rangeOfString:@"hello, world"];
        GCHECK(hw.location != NSNotFound);
        if (hw.location != NSNotFound) {
            NSColor *bg = [ts attribute:NSBackgroundColorAttributeName atIndex:hw.location effectiveRange:NULL];
            GCHECK(bg != nil && bg.alphaComponent > 0.3);
        }
        // In the file's syntax colors, as the review and compare pages: the
        // string in String's color on both sides of the edit.
        const NSRange quoted = [ts.string rangeOfString:@"'hello, world'"];
        const NSRange old = [ts.string rangeOfString:@"- print('hi')"];   // the removed line
        GCHECK(quoted.location != NSNotFound && old.location != NSNotFound);
        NSColor *stringColor = [[AppSettings shared] syntax:TokenStyle::String];
        if (quoted.location != NSNotFound && old.location != NSNotFound) {
            NSColor *now = [ts attribute:NSForegroundColorAttributeName atIndex:quoted.location effectiveRange:NULL];
            NSColor *was = [ts attribute:NSForegroundColorAttributeName atIndex:old.location + 8
                                  effectiveRange:NULL];
            MCGuiNote(@"string colors: now %@, was %@, String %@", now, was, stringColor);
            GCHECK([now isEqual:stringColor] && [was isEqual:stringColor]);
        }
        MCComparison *cmp = [pg beforeAndNow];
        GCHECK(cmp != nil && cmp.leftText.length == 0 && [cmp.rightText containsString:@"hello, world"]);
        MCGuiSnapshot(pg.pageView, @"agents-session-file");
        [pg compareBeforeAndNow];
        GCHECK_EQ_STR(ActiveTab(c)[@"kind"], @"diff");
    });

    // ------------------------------------------------- each kind its own look (A6)
    MCGuiStep(@"a session with every kind of entry", ^{
        [Agents(c) showEvidenceForTranscript:[gBase stringByAppendingPathComponent:@"kinds/sess-kinds.jsonl"]
                                        name:@"Make tabs faster"];
    });
    MCGuiWait(@"its entries are read and its Markdown built", 15, ^BOOL {
        MCEvidencePage *e = ActivePage(c);
        return [e isKindOfClass:MCEvidencePage.class] && e.outputsLoaded && e.markdownBuilt &&
               [e.transcript hasSuffix:@"sess-kinds.jsonl"];
    });
    MCGuiStep(@"prompts and messages are Markdown, and each kind has its own color", ^{
        MCEvidencePage *e = ActivePage(c);
        NSMutableArray *kinds = [NSMutableArray array];
        for (NSUInteger i = 0; i < e.entryCount; i++) [kinds addObject:[e entryKind:i]];
        NSArray *want = @[@"prompt", @"message", @"tool", @"tool", @"command", @"command", @"subagent",
                          @"sent", @"received", @"notification", @"hook", @"message"];
        MCGuiNote(@"entries: %@", [kinds componentsJoinedByString:@" "]);
        GCHECK([kinds isEqualToArray:want]);
        if (![kinds isEqualToArray:want]) return;
        NSTextStorage *ts = e.commandsView.textStorage;
        NSString *all = ts.string;
        // The color (or font) where `needle` first shows inside entry `i`.
        auto at = [&](NSUInteger i, NSString *needle, NSAttributedStringKey key) -> id {
            const NSRange r = [e entryRange:i];
            const NSRange f = r.location == NSNotFound ? r : [all rangeOfString:needle options:0 range:r];
            if (f.location == NSNotFound) {
                MCGuiNote(@"\"%@\" not in entry %lu: %@", needle, (unsigned long)i,
                          r.location == NSNotFound ? @"" : [all substringWithRange:r]);
                return nil;
            }
            return [ts attribute:key atIndex:f.location effectiveRange:NULL];
        };
        AppSettings *cfg = [AppSettings shared];
        NSColor *error = MCDiagnosticColor(1);
        // Markdown: no markup left, bold where it said, a heading in the
        // heading color and larger than the text, code in monospace.
        NSString *prompt = [all substringWithRange:[e entryRange:0]];
        GCHECK([prompt containsString:@"You asked"] && ![prompt containsString:@"**"] &&
               [prompt containsString:@"tabs"]);
        NSFont *bold = at(0, @"tabs", NSFontAttributeName);
        GCHECK(bold && (bold.fontDescriptor.symbolicTraits & NSFontDescriptorTraitBold));
        NSString *reply = [all substringWithRange:[e entryRange:1]];
        GCHECK([reply containsString:@"Claude"] && ![reply containsString:@"## "] &&
               ![reply containsString:@"```"]);
        NSFont *heading = at(1, @"Plan", NSFontAttributeName);
        NSFont *body = at(1, @"first", NSFontAttributeName);
        GCHECK(heading && body && heading.pointSize > body.pointSize);
        GCHECK([at(1, @"Plan", NSForegroundColorAttributeName) isEqual:[cfg markdown:MarkdownColor::Heading]]);
        NSFont *code = at(1, @"print", NSFontAttributeName);
        GCHECK(code && code.fixedPitch);
        // A tool call on one line, its file a link; an error's text in the
        // error color.
        NSString *read = [all substringWithRange:[e entryRange:2]];
        GCHECK([read hasPrefix:@"\tRead  src/Terminal.mm"] || [read containsString:@"Read  src/Terminal.mm"]);
        GCHECK([at(2, @"Read", NSForegroundColorAttributeName) isEqual:[cfg syntax:TokenStyle::Keyword]]);
        GCHECK(at(2, @"src/Terminal.mm", NSLinkAttributeName) != nil);
        GCHECK([at(3, @"Claude requested permissions", NSForegroundColorAttributeName) isEqual:error]);
        // A command in its own color and monospace, its output boxed,
        // stderr and a failure's exit line in the error color.
        GCHECK([at(4, @"$ make 2>&1", NSForegroundColorAttributeName) isEqual:[cfg syntax:TokenStyle::Function]]);
        NSFont *cmdFont = at(4, @"$ make 2>&1", NSFontAttributeName);
        GCHECK(cmdFont && cmdFont.fixedPitch);
        NSParagraphStyle *box = at(4, @"compiled 12 files", NSParagraphStyleAttributeName);
        GCHECK(box.textBlocks.count == 2 && box.textBlocks.lastObject.backgroundColor != nil);
        GCHECK(![at(4, @"compiled 12 files", NSForegroundColorAttributeName) isEqual:error]);
        GCHECK([at(4, @"warning: unused x", NSForegroundColorAttributeName) isEqual:error]);
        GCHECK([at(5, @"Exit code 1", NSForegroundColorAttributeName) isEqual:error]);
        GCHECK(![at(5, @"it broke", NSForegroundColorAttributeName) isEqual:error]);
        // A subagent, and messages to it and from another session, named.
        GCHECK([[all substringWithRange:[e entryRange:6]] containsString:@"Look for slow paths"]);
        GCHECK([at(7, @"Message to Look for slow paths", NSForegroundColorAttributeName)
                   isEqual:[cfg syntax:TokenStyle::Type]]);
        GCHECK([at(8, @"Message from Linux port", NSForegroundColorAttributeName)
                   isEqual:[cfg syntax:TokenStyle::Type]]);
        NSFont *merged = at(8, @"merged", NSFontAttributeName);
        GCHECK(merged && (merged.fontDescriptor.symbolicTraits & NSFontDescriptorTraitBold));
        GCHECK(![[all substringWithRange:[e entryRange:8]] containsString:@"cross-session-message"]);
        // A background task's end, muted; a hook's error in the error color.
        GCHECK([at(9, @"Wait for CI", NSForegroundColorAttributeName) isEqual:[NSColor colorWithSRGBRed:0x9D / 255.0
                   green:0x9D / 255.0 blue:0x9D / 255.0 alpha:1]]);
        GCHECK([at(10, @"Hook PostToolUse:Edit", NSForegroundColorAttributeName)
                   isEqual:[cfg syntax:TokenStyle::Comment]]);
        GCHECK([at(10, @"lint failed", NSForegroundColorAttributeName) isEqual:error]);
        // The final message is Markdown too, at the top of the same text.
        const NSRange done = [all rangeOfString:@"Done: tabs are faster."];
        GCHECK(done.location != NSNotFound && done.location < [e entryRange:0].location);
        GCHECK([e.finalMessageText isEqualToString:@"Done: tabs are *faster*."]);
        MCGuiSnapshot(e.pageView, @"agents-evidence-kinds");
        // The Read's file opens from its link.
        NSURL *open = [NSURL URLWithString:@"mutible-evidence://open/2"];
        [(id<NSTextViewDelegate>)e textView:e.commandsView clickedOnLink:open atIndex:0];
        GCHECK([[ActiveTab(c)[@"path"] description] hasSuffix:@"src/Terminal.mm"]);
    });

    // ---- one scroll, at agents.font-size, that stays where the reader is
    // (The path is made in the step: gBase is set by the suite's first
    // step, after these are listed, so a path made here was nil and no page
    // came.)
    __block NSString *kindsT = nil;
    __block NSString *atTop = nil;
    __block NSString *settingsWere = nil;
    MCGuiStep(@"the Evidence page again", ^{
        kindsT = [gBase stringByAppendingPathComponent:@"kinds/sess-kinds.jsonl"];
        GCHECK(kindsT.length > 0);
        [Agents(c) showEvidenceForTranscript:kindsT name:@"Make tabs faster"];
    });
    MCGuiWait(@"it is read", 15, ^BOOL {
        MCEvidencePage *e = ActivePage(c);
        return [e isKindOfClass:MCEvidencePage.class] && e.outputsLoaded && e.markdownBuilt &&
               [e.transcript isEqualToString:kindsT];
    });
    MCGuiStep(@"the message, the last test, and the commands are one text in the only scroller", ^{
        MCEvidencePage *e = ActivePage(c);
        NSMutableArray<NSScrollView *> *scrolls = [NSMutableArray array];
        ScrollViewsIn(e.pageView, scrolls);
        GCHECK(scrolls.count == 1 && scrolls.firstObject.documentView == e.commandsView);
        NSString *all = e.commandsView.string;
        const NSRange message = [all rangeOfString:@"FINAL MESSAGE"],
                      test = [all rangeOfString:@"LAST TEST COMMAND"],
                      commands = [all rangeOfString:@"COMMANDS"];
        GCHECK(message.location == 0);
        GCHECK(test.location != NSNotFound && commands.location != NSNotFound &&
               test.location < commands.location && commands.location < [e entryRange:0].location);
        GCHECK(SizeOf(e.commandsView, @"merged") == 13);
        settingsWere = [NSString stringWithContentsOfFile:NSProcessInfo.processInfo.environment[@"MUTIBLE_SETTINGS"]
                                                 encoding:NSUTF8StringEncoding error:nil] ?: @"lsp.enabled = false\n";
        MCGuiSetSettings([settingsWere stringByAppendingString:@"\nagents.font-size = 26\n"]);
    });
    MCGuiWait(@"its Markdown is built again at the new size", 15, ^BOOL {
        MCEvidencePage *e = ActivePage(c);
        return e.markdownBuilt && SizeOf(e.commandsView, @"merged") == 26;
    });
    MCGuiStep(@"agents.font-size = 26: everything on it twice the size, the commands too", ^{
        MCEvidencePage *e = ActivePage(c);
        GCHECK(SizeOf(e.commandsView, @"$ make 2>&1") == 25);
        GCHECK(SizeOf(e.commandsView, @"compiled 12 files") == 25);
        GCHECK(SizeOf(e.commandsView, @"FINAL MESSAGE") == 21);
        MCGuiSnapshot(e.pageView, @"agents-evidence-26");
        // Scrolled to the first command, then the transcript grows.
        NSTextView *tv = e.commandsView;
        NSClipView *clip = tv.enclosingScrollView.contentView;
        [tv.layoutManager ensureLayoutForTextContainer:tv.textContainer];
        [tv sizeToFit];
        const NSRange make = [e entryRange:4];
        const NSUInteger glyph = [tv.layoutManager glyphIndexForCharacterAtIndex:make.location];
        const NSRect line = [tv.layoutManager lineFragmentRectForGlyphAtIndex:glyph effectiveRange:NULL];
        [clip scrollToPoint:NSMakePoint(0, NSMinY(line) + tv.textContainerInset.height + 4)];
        [tv.enclosingScrollView reflectScrolledClipView:clip];
        atTop = TextAtTop(tv);
        MCGuiNote(@"evidence at 26 points: %.0f high, scrolled to %.0f of %.0f, \"%@\" at the top",
                  NSHeight(clip.bounds), NSMinY(clip.bounds), NSMinY(line), atTop);
        GCHECK(NSMinY(clip.bounds) > 100);
        GCHECK(atTop.length > 0);
        Append(kindsT, [Use(@"sess-kinds", 583, @"k9", @"Bash",
                            @{@"command": @"echo later", @"description": @"One more"})
                           stringByAppendingString:@"\n"]);
        [e update];
    });
    MCGuiWait(@"the new command is on the page", 15, ^BOOL {
        MCEvidencePage *e = ActivePage(c);
        return e.entryCount == 13 && e.commandCount == 3 && e.markdownBuilt &&
               [e.commandsView.string containsString:@"echo later"];
    });
    MCGuiStep(@"the reader's line is still the one at the top", ^{
        MCEvidencePage *e = ActivePage(c);
        GCHECK_EQ_STR(TextAtTop(e.commandsView), atTop);
        const NSRange last = [e entryRange:12];
        GCHECK(last.location != NSNotFound && NSMaxRange(last) == e.commandsView.string.length);
        MCGuiSetSettings(settingsWere);
        GCHECK(SizeOf(e.commandsView, @"$ make 2>&1") == 12.5);
    });

    MCGuiStep(@"a 1.3 MB output opens without holding up the window", ^{
        gaps->reset();
        Gaps *g = gaps;
        gapTimer = [NSTimer scheduledTimerWithTimeInterval:0.01 repeats:YES block:^(NSTimer *t) {
            (void)t;
            CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();
            const double cpu = MCGuiThreadCpuMs();
            g->worst = MAX(g->worst, now - g->last);
            g->worstCpu = MAX(g->worstCpu, cpu - g->lastCpu);
            g->last = now;
            g->lastCpu = cpu;
        }];
        [[NSRunLoop currentRunLoop] addTimer:gapTimer forMode:NSRunLoopCommonModes];
        CFAbsoluteTime t0 = CFAbsoluteTimeGetCurrent();
        const double c0 = MCGuiThreadCpuMs();
        [Agents(c) showEvidenceForTranscript:[gSessDir stringByAppendingPathComponent:@"sess-big.jsonl"]
                                        name:@"Count to a lot"];
        const double opened = MCGuiThreadCpuMs() - c0;
        MCGuiNote(@"evidence page made in %.1f ms (%.1f ms of CPU)",
                  (CFAbsoluteTimeGetCurrent() - t0) * 1000, opened);
        GCHECK_TIME(opened, 250, @"the evidence page");
    });
    MCGuiWait(@"its ends are read", 15, ^BOOL {
        MCEvidencePage *e = ActivePage(c);
        return [e isKindOfClass:MCEvidencePage.class] && e.outputsLoaded &&
               [e.transcript hasSuffix:@"sess-big.jsonl"];
    });
    MCGuiStep(@"the first and last 20 lines, the rest a click away", ^{
        MCEvidencePage *e = ActivePage(c);
        NSString *c0 = [e commandText:0];
        GCHECK([c0 containsString:@"number line 1\n"] && [c0 containsString:@"number line 20\n"]);
        GCHECK(![c0 containsString:@"number line 21\n"]);
        GCHECK([c0 containsString:@"number line 120000"]);
        GCHECK([c0 containsString:@"Show all"]);
        GCHECK(![c0 containsString:@"number line 30000\n"]);
        MCGuiNote(@"longest main-thread gap while reading: %.0f ms (at most %.1f ms of its CPU)",
                  gaps->worst * 1000, gaps->worstCpu);
        GCHECK_TIME(gaps->worstCpu, 250, @"the main thread's busiest gap while reading");
        gaps->reset();
        [e expandCommand:0];
    });
    MCGuiWait(@"Show all reads the whole output", 20, ^BOOL {
        MCEvidencePage *e = ActivePage(c);
        return [e isKindOfClass:MCEvidencePage.class] && [e isExpanded:0];
    });
    MCGuiStep(@"the whole output is on show, cut at 1 MB, and Show less folds it", ^{
        MCEvidencePage *e = ActivePage(c);
        NSString *all = e.commandsView.string;
        GCHECK([all containsString:@"number line 30000\n"]);
        GCHECK([all containsString:@"(cut at 1 MB)"]);
        GCHECK([all containsString:@"Show less"]);
        MCGuiNote(@"longest main-thread gap while expanding: %.0f ms (at most %.1f ms of its CPU)",
                  gaps->worst * 1000, gaps->worstCpu);
        GCHECK_TIME(gaps->worstCpu, 1000, @"the main thread's busiest gap while expanding");
        [gapTimer invalidate];
        gapTimer = nil;
        NSURL *less = [NSURL URLWithString:@"mutible-evidence://less/0"];
        [(id<NSTextViewDelegate>)e textView:e.commandsView clickedOnLink:less atIndex:0];
        GCHECK(![e isExpanded:0]);
        GCHECK(![e.commandsView.string containsString:@"number line 30000\n"]);
    });

    MCGuiStep(@"Open in Terminal types the command at the session's folder and does not run it", ^{
        MCEvidencePage *e = ActivePage(c);
        NSUInteger before = [c controlTerminals].count;
        NSURL *open = [NSURL URLWithString:@"mutible-evidence://terminal/1"];
        [(id<NSTextViewDelegate>)e textView:e.commandsView clickedOnLink:open atIndex:0];
        GCHECK([c controlTerminals].count == before + 1);
        term = [c controlTerminals].lastObject;
    });
    // A new shell, typed into once its line editor is ready. In a whole run
    // on a loaded machine 20 s was not always enough for a fresh zsh to come
    // up (the suite passed alone); the wait is longer, and says what the
    // terminal had when it still gives up.
    MCGuiWait(@"the command waits at the prompt", 60, ^BOOL {
        return [[term recentText:20] containsString:@"echo agents-typed-$((6*7))"];
    });
    MCGuiPause(1.0);   // negative: the typed command must not run by itself
    MCGuiStep(@"nothing ran, and the terminal is in the session's folder", ^{
        NSString *text = [term recentText:20];
        if (![text containsString:@"echo agents-typed-$((6*7))"])
            MCGuiNote(@"the new terminal: at a prompt %d, busy %d, waiting \"%@\", directory %@, text:\n%@",
                      term.atPrompt, term.busy, term.pendingCommand ?: @"", term.directory, text);
        GCHECK(![text containsString:@"agents-typed-42"]);
        GCHECK(!term.busy);
        GCHECK_EQ_STR(Real(term.directory), gReal);
    });

    // --------------------------------------------------- following the disk
    MCGuiStep(@"a scratchpad file written by a session appears within 2 s", ^{
        NSString *pad = [gTmp stringByAppendingFormat:@"/-Users-user-Code-public-minicode/%@/scratchpad", kSid];
        NSString *report = [pad stringByAppendingPathComponent:@"report.md"];
        MCGuiWriteFile(report, @"# report\n");
        NSMutableString *lines = [NSMutableString string];
        [lines appendFormat:@"%@\n", Use(kSid, 1, @"w9", @"Write", @{@"file_path": report, @"content": @"x"})];
        [lines appendFormat:@"%@\n", Result(kSid, 0, @"w9", @"File created successfully", NO)];
        appendedAt = CFAbsoluteTimeGetCurrent();
        Append([gSessDir stringByAppendingFormat:@"/%@.jsonl", kSid], lines);
    });
    MCGuiWait(@"report.md in the panel", 5, ^BOOL {
        MCAgentsPanel *p = Panel(c);
        // Its group may be new: open every group as it comes.
        NSOutlineView *ov = p.outline;
        for (NSInteger r = 0; r < ov.numberOfRows; r++)
            if ([[p rowDescriptions][(NSUInteger)r] hasPrefix:@"G Outside"] &&
                ![ov isItemExpanded:[ov itemAtRow:r]])
                [ov expandItem:[ov itemAtRow:r]];
        BOOL there = RowWith(p, @"scratchpad/report.md") >= 0;
        if (there && liveDelay < 0) liveDelay = CFAbsoluteTimeGetCurrent() - appendedAt;
        return there;
    });
    MCGuiStep(@"under Outside the folder, on disk, and the session now running", ^{
        MCAgentsPanel *p = Panel(c);
        MCGuiNote(@"the panel followed the transcript in %.2f s", liveDelay);
        GCHECK(liveDelay >= 0 && liveDelay < 2.0);
        NSInteger row = RowWith(p, @"scratchpad/report.md");
        GCHECK(row > RowWith(p, @"G Outside the folder"));
        GCHECK(RowWith(p, @"report.md (missing)") < 0);
        GCHECK(RowWith(p, @"S 0 running Placeholder request") >= 0);
        GCHECK([p.summaryText hasPrefix:@"1 running · "]);
    });

    // ------------------------------------------------------------ worktrees
    MCGuiStep(@"Shift+Cmd+A gives the tree back", ^{
        NSMenuItem *item = MenuItem(NSApp.mainMenu, @"Toggle Agents");
        GCHECK([NSApp sendAction:item.action to:item.target from:item]);
        GCHECK(![[c valueForKey:@"agentsVisible"] boolValue]);
        GCHECK(Panel(c).superview == nil);
        NSOutlineView *tree = [c valueForKey:@"outline"];
        GCHECK(tree.window == c.window);
        [c refreshTree:nil];
    });
    MCGuiWait(@"git has answered about the worktree", 15, ^BOOL {
        MCAgentWorktree *w = [Agents(c) worktreeAtPath:gWorktree];
        return w != nil && w.ahead >= 0;
    });
    MCGuiStep(@"one Worktrees node, labelled from the agent, ahead and modified", ^{
        NSOutlineView *tree = [c valueForKey:@"outline"];
        id first = [tree itemAtRow:0];
        GCHECK_EQ_STR([first valueForKey:@"path"], [gProj stringByAppendingPathComponent:@".claude/worktrees"]);
        [tree expandItem:first];
        id wtItem = [tree itemAtRow:1];
        GCHECK_EQ_STR([wtItem valueForKey:@"path"], gWorktree);
        NSTableCellView *cell = [tree viewAtColumn:0 row:1 makeIfNecessary:YES];
        NSString *label = cell.textField.stringValue;
        GCHECK([label hasPrefix:@"LSP rename, references, quick fixes"]);
        GCHECK([label containsString:@"1 ahead · modified"]);
        NSTableCellView *node = [tree viewAtColumn:0 row:0 makeIfNecessary:YES];
        GCHECK_EQ_STR(node.textField.stringValue, @"Worktrees");
        MCAgentWorktree *w = [Agents(c) worktreeAtPath:gWorktree];
        GCHECK_EQ_STR(w.branch, ([@"worktree-agent-" stringByAppendingString:kAgent]));
        GCHECK(w.ahead == 1 && w.dirty);
        MCGuiSnapshot(tree, @"agents-tree-worktrees");
    });
    MCGuiStep(@"with hidden files shown, .claude does not list the worktrees again", ^{
        [c toggleHiddenFiles:nil];
        NSOutlineView *tree = [c valueForKey:@"outline"];
        NSInteger claude = -1;
        for (NSInteger r = 0; r < tree.numberOfRows; r++)
            if ([[[tree itemAtRow:r] valueForKey:@"path"] isEqualToString:
                    [gProj stringByAppendingPathComponent:@".claude"]]) claude = r;
        GCHECK(claude > 0);
        if (claude > 0) {
            id item = [tree itemAtRow:claude];
            [tree expandItem:item];
            GCHECK([tree numberOfChildrenOfItem:item] == 0);
            [tree collapseItem:item];
        }
        GCHECK_EQ_STR([[tree itemAtRow:0] valueForKey:@"path"],
                      [gProj stringByAppendingPathComponent:@".claude/worktrees"]);
        [c toggleHiddenFiles:nil];
    });
    MCGuiStep(@"the right click on a worktree has its two items, other rows not", ^{
        NSOutlineView *tree = [c valueForKey:@"outline"];
        NSMenu *menu = tree.menu;
        NSInteger wtRow = -1, other = -1;
        for (NSInteger r = 0; r < tree.numberOfRows; r++) {
            NSString *path = [[tree itemAtRow:r] valueForKey:@"path"];
            if ([path isEqualToString:gWorktree]) wtRow = r;
            if ([path hasSuffix:@"/src"] && ![path containsString:@".claude"]) other = r;
        }
        GCHECK(wtRow >= 0 && other >= 0);
        [tree selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)other] byExtendingSelection:NO];
        [(id<NSMenuDelegate>)c menuNeedsUpdate:menu];
        GCHECK([menu itemWithTitle:@"Compare with Main"].hidden);
        GCHECK(![menu itemWithTitle:@"Rename…"].hidden && ![menu itemWithTitle:@"Move to Trash"].hidden);
        [tree selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)wtRow] byExtendingSelection:NO];
        [(id<NSMenuDelegate>)c menuNeedsUpdate:menu];
        GCHECK(![menu itemWithTitle:@"Compare with Main"].hidden);
        GCHECK(![menu itemWithTitle:@"Open in New Window"].hidden);
        // Nothing that renames or trashes it (an agent's uncommitted work
        // would go with it), on the worktree or on the Worktrees node.
        GCHECK([menu itemWithTitle:@"Rename…"].hidden && [menu itemWithTitle:@"Move to Trash"].hidden);
        [tree selectRowIndexes:[NSIndexSet indexSetWithIndex:0] byExtendingSelection:NO];
        [(id<NSMenuDelegate>)c menuNeedsUpdate:menu];
        GCHECK([menu itemWithTitle:@"Rename…"].hidden && [menu itemWithTitle:@"Move to Trash"].hidden);
        // No two separators left side by side.
        NSMenuItem *prev = nil;
        for (NSMenuItem *it in menu.itemArray) {
            if (it.hidden) continue;
            GCHECK(!(it.isSeparatorItem && prev.isSeparatorItem));
            prev = it;
        }
        // F2 and Cmd+Delete (the actions the key monitor runs) refuse it:
        // no question, the folder where it was.
        [tree selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)wtRow] byExtendingSelection:NO];
        const NSUInteger alerts = MCGuiAlertsShown().count;
        [c deleteSelected:nil];
        [c renameSelected:nil];
        GCHECK(MCGuiAlertsShown().count == alerts);
        BOOL dir = NO;
        GCHECK([NSFileManager.defaultManager fileExistsAtPath:gWorktree isDirectory:&dir] && dir);
        [c compareWorktreeWithMain:nil];
        GCHECK_EQ_STR(ActiveTab(c)[@"kind"], @"worktree-changes");
    });
    MCGuiWait(@"the changed files are read", 15, ^BOOL {
        MCChangeReviewPage *pg = ActivePage(c);
        return [pg isKindOfClass:MCChangeReviewPage.class] && pg.loaded;
    });
    MCGuiStep(@"committed, added and untracked files against main, in one scroll", ^{
        MCChangeReviewPage *pg = ActivePage(c);
        NSArray<NSString *> *rows = pg.rowDescriptions;
        MCGuiNote(@"worktree review: %@ / %@", pg.headerTitle, pg.headerDetail);
        NSInteger terminal = -1;
        for (NSUInteger i = 0; i < rows.count; i++)
            if ([rows[i] hasPrefix:@"F src/Terminal.mm  "]) terminal = (NSInteger)i;
        GCHECK(terminal >= 0);
        GCHECK([rows containsObject:@"F src/LspClient.h  (new)  +1"]);
        GCHECK([rows containsObject:@"F src/LspPicker.h  (new)  +1"]);
        GCHECK([rows containsObject:@"F notes.md  (new)  +1"]);
        GCHECK([rows containsObject:@"- main line 1"] && [rows containsObject:@"+ worktree line 1"]);
        for (NSString *r in rows) GCHECK(![r containsString:@"only-main"]);
        GCHECK([pg.headerDetail hasPrefix:@"against main at the branch point ("]);
        // Each file's Side by Side and Open; no Stage or Discard here.
        GCHECK(!NSIsEmptyRect([pg buttonRect:@"Open" row:terminal]));
        GCHECK(NSIsEmptyRect([pg buttonRect:@"Stage" row:[pg rowOfBlock:0]]));
        MCGuiSnapshot(pg.pageView, @"agents-worktree-changes");
        const NSRect side = [pg buttonRect:@"Side by Side" row:terminal];
        GCHECK([pg pressAtPoint:NSMakePoint(NSMidX(side), NSMidY(side))]);
    });
    MCGuiWait(@"the side-by-side comparison shows", 15, ^BOOL {
        return [ActiveTab(c)[@"kind"] isEqualToString:@"diff"];
    });
    MCGuiStep(@"main's version on the left, the worktree's on the right", ^{
        MCCompareView *cv = [c valueForKey:@"compareView"];
        GCHECK([cv.comparison.leftText hasPrefix:@"main line 1\n"]);
        GCHECK([cv.comparison.rightText hasPrefix:@"worktree line 1\n"]);
        // Main where the branch left it (AgentCommandsSuite has a main that
        // moved on since).
        GCHECK([cv.comparison.leftLabel hasPrefix:@"main at the branch point ("] &&
               [cv.comparison.leftLabel hasSuffix:@"): src/Terminal.mm"]);
        GCHECK([ActiveTab(c)[@"preview"] boolValue]);
    });
    MCGuiStep(@"Open in New Window opens the worktree as its own folder", ^{
        windowsBefore = MCGuiControllers().count;
        NSOutlineView *tree = [c valueForKey:@"outline"];
        for (NSInteger r = 0; r < tree.numberOfRows; r++)
            if ([[[tree itemAtRow:r] valueForKey:@"path"] isEqualToString:gWorktree])
                [tree selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)r] byExtendingSelection:NO];
        [c openWorktreeInNewWindow:nil];
        GCHECK(MCGuiControllers().count == windowsBefore + 1);
        EditorController *w = MCGuiControllers().lastObject;
        GCHECK_EQ_STR(w.rootPath, gWorktree);
        [w.window close];   // closing one crashed 50 ms later before LspSession dealloc was fixed
        MCGuiSetKeyWindow(c.window);
    });

    // ------------------------------------------------------ terminal links
    MCGuiWait(@"the terminal knows its folder", 60, ^BOOL {
        return term.atPrompt && term.directory.length > 0;
    });
    MCGuiStep(@"a path under the shell's own folder opens that copy, whatever the worktrees hold", ^{
        MCTermLink *link = [term linkInLine:"error at src/Terminal.mm:1454 here" atByte:12];
        GCHECK(link.matches.count == 1);
        if (link.matches.count == 1)
            GCHECK_EQ_STR(Real(link.matches[0].path),
                          ([gReal stringByAppendingPathComponent:@"src/Terminal.mm"]));
    });
    MCGuiStep(@"the shell elsewhere", ^{ [term runCommand:@"cd /"]; });
    MCGuiWait(@"it is there", 10, ^BOOL {
        return term.atPrompt && [term.directory isEqualToString:@"/"];
    });
    MCGuiStep(@"a path in both the folder and the worktree offers both, newest first", ^{
        std::string line = "error at src/Terminal.mm:1454 here";
        MCTermLink *link = [term linkInLine:line atByte:12];
        GCHECK(link != nil && !link.isURL);
        GCHECK(link.matches.count == 2);
        if (link.matches.count == 2) {
            GCHECK_EQ_STR(Real(link.matches[0].path),
                          ([gWorktreeReal stringByAppendingPathComponent:@"src/Terminal.mm"]));
            GCHECK_EQ_STR(Real(link.matches[1].path),
                          ([gReal stringByAppendingPathComponent:@"src/Terminal.mm"]));
        }
        GCHECK(link.line == 1454);
        [c openTerminalLink:link];
        MCAgentWindow *a = Agents(c);
        GCHECK(a.picker.visible);
        GCHECK(a.pickerPaths.count == 2);
        GCHECK([a.picker.rows.firstObject.string containsString:@"modified"]);
        MCGuiSnapshot(a.picker.contentView, @"agents-link-picker");
        // Return goes to the picker, not the terminal.
        MCGuiSendKeyToApp(c.window, 36, 0, @"\r", @"\r");
        GCHECK(!a.picker.visible);
        NSString *path = [ActiveTab(c)[@"path"] description];
        GCHECK_EQ_STR(Real(path), ([gWorktreeReal stringByAppendingPathComponent:@"src/Terminal.mm"]));
        NSTextView *tv = [c valueForKey:@"textView"];
        NSString *s = tv.string;
        NSRange sel = tv.selectedRange;
        NSRange lineRange = [s lineRangeForRange:NSMakeRange(MIN(sel.location, s.length), 0)];
        GCHECK([[s substringWithRange:lineRange] hasPrefix:@"worktree line 1454"]);
    });
    MCGuiStep(@"one match opens directly; none says where it looked", ^{
        MCAgentWindow *a = Agents(c);
        MCTermLink *one = [term linkInLine:"see src/only-main.txt:1" atByte:6];
        GCHECK(one.matches.count == 1);
        [c openTerminalLink:one];
        GCHECK(!a.picker.visible);
        GCHECK([[ActiveTab(c)[@"path"] description] hasSuffix:@"src/only-main.txt"]);
        MCTermLink *none = [term linkInLine:"see src/nothere.py:3" atByte:6];
        GCHECK(none != nil && none.matches.count == 0);
        [c openTerminalLink:none];
        GCHECK(!a.picker.visible);
        GCHECK([a.lastNote hasPrefix:@"Not found: src/nothere.py (looked in "]);
        GCHECK([a.lastNote containsString:@".claude/worktrees/agent-"]);
        GCHECK([a.lastNote containsString:@"/scratchpad"]);
        MCTermLink *word = [term linkInLine:"see nothere.py" atByte:6];
        GCHECK(word == nil);   // a bare name found nowhere is no link
        [term runCommand:[NSString stringWithFormat:@"cd '%@'", gProj]];
    });

    // ------------------------------------------- the transcripts folder goes
    MCGuiStep(@"deleting the transcripts folder empties the panel", ^{
        [c toggleAgents:nil];
        [NSFileManager.defaultManager moveItemAtPath:gProjects
                                              toPath:[gBase stringByAppendingPathComponent:@"projects-away"]
                                               error:nil];
    });
    MCGuiWait(@"the panel says the folder is gone", 10, ^BOOL {
        return [Panel(c) rowDescriptions].count == 0 &&
               [Panel(c).noticeText containsString:@"does not exist"];
    });
    MCGuiStep(@"and it comes back with the folder", ^{
        [NSFileManager.defaultManager moveItemAtPath:[gBase stringByAppendingPathComponent:@"projects-away"]
                                              toPath:gProjects error:nil];
    });
    MCGuiWait(@"the sessions are back", 10, ^BOOL {
        return RowWith(Panel(c), @"Placeholder request") >= 0;
    });
    // ------------------------------------------- plan usage (A13)
    __block NSString *usageDir = nil, *usageCfg = nil, *usageSettings = nil, *savedCfg = nil;
    __block NSString *usageOriginal = nil;
    __block NSUInteger alertsBefore = 0;
    __block BOOL usageRead = NO;
    MCGuiStep(@"a transcript at $10 an hour and two status line readings", ^{
        usageDir = [gBase stringByAppendingPathComponent:@"usage"];
        usageCfg = [gBase stringByAppendingPathComponent:@"claude-usage"];
        usageSettings = [usageCfg stringByAppendingPathComponent:@"settings.json"];
        [NSFileManager.defaultManager createDirectoryAtPath:usageCfg withIntermediateDirectories:YES
                                                 attributes:nil error:nil];
        // The user's own file, in their own spacing, with a status line.
        usageOriginal = @"{\n  \"model\": \"sonnet\",\n  \"statusLine\": {\"type\": \"command\", "
                         "\"command\": \"~/bin/status.sh --short\", \"padding\": 1}\n}\n";
        [usageOriginal writeToFile:usageSettings atomically:YES encoding:NSUTF8StringEncoding error:nil];
        const char *cfg = getenv("CLAUDE_CONFIG_DIR");
        savedCfg = cfg ? @(cfg) : nil;
        MCSetEnv("CLAUDE_CONFIG_DIR", usageCfg.fileSystemRepresentation);
        MCSetEnv("MUTIBLE_USAGE_DIR", usageDir.fileSystemRepresentation);
        // $1 every 6 minutes for 3 hours (250,000 input tokens of Opus 5.5),
        // in a folder no window shows.
        NSString *dir = [gProjects stringByAppendingPathComponent:@"-elsewhere-usage"];
        [NSFileManager.defaultManager createDirectoryAtPath:dir withIntermediateDirectories:YES
                                                 attributes:nil error:nil];
        NSMutableString *lines = [NSMutableString string];
        for (int i = 0; i < 30; i++) {
            NSDictionary *d = @{@"type": @"assistant", @"isSidechain": @NO, @"cwd": @"/elsewhere/usage",
                                @"sessionId": @"usage-session", @"timestamp": Stamp(3 * 3600 - 360 * i - 30),
                                @"requestId": [NSString stringWithFormat:@"req_u%d", i],
                                @"message": @{@"id": [NSString stringWithFormat:@"msg_u%d", i],
                                              @"model": @"claude-opus-5-5", @"role": @"assistant",
                                              @"content": @[@{@"type": @"text", @"text": @"ok"}],
                                              @"usage": @{@"input_tokens": @250000, @"output_tokens": @0}}};
            [lines appendFormat:@"%@\n", JsonLine(d)];
        }
        [lines writeToFile:[dir stringByAppendingPathComponent:@"usage-session.jsonl"] atomically:YES
                  encoding:NSUTF8StringEncoding error:nil];
        // 20% an hour ago and 30% now; the week at 2% and 3%.
        const long now = (long)time(nullptr);
        [NSFileManager.defaultManager createDirectoryAtPath:usageDir withIntermediateDirectories:YES
                                                 attributes:nil error:nil];
        NSString *log = [NSString stringWithFormat:@"v1 %ld 20 %ld 2 %ld\nv1 %ld 30 %ld 3 %ld\n",
                                                   now - 3600, now + 7200, now + 72 * 3600,
                                                   now, now + 7200, now + 72 * 3600];
        [log writeToFile:[usageDir stringByAppendingPathComponent:@"statusline.log"] atomically:YES
                encoding:NSUTF8StringEncoding error:nil];
        [[MCUsageModel shared] refreshThen:^{ usageRead = YES; }];
    });
    MCGuiWait(@"the forecast is read", 20, ^BOOL { return usageRead; });
    MCGuiStep(@"the panel shows both windows, the burn rate and the fit", ^{
        [Panel(c) reload];
        MCUsageView *u = Panel(c).usageView;
        NSString *text = u.forecastText;
        MCGuiNote(@"forecast: %@", text);
        GCHECK(u.superview == Panel(c) && u.frame.size.height > 60);
        GCHECK([text containsString:@"5-hour window: 30% used. At this rate it is about "]);
        GCHECK([text containsString:@"when it resets in "]);
        GCHECK([text containsString:@"Week: 3.0% used."]);
        GCHECK([text containsString:@"Burn rate: $"] && [text containsString:@" an hour at API prices; 1 session active"]);
        GCHECK(![text containsString:@"Unseen usage"]);
        GCHECK([u.fitText hasPrefix:@"Fit: 1% of the 5-hour window is about $1.00 at API prices (2 readings)"]);
        // The list starts below it.
        GCHECK(NSMinY([Panel(c).outline enclosingScrollView].frame) >= NSMaxY(u.frame));
        GCHECK_EQ_STR(u.actionButton.title, @"Log plan usage from Claude Code's status line…");
        MCGuiSnapshot(Panel(c), @"agents-usage");
        alertsBefore = MCGuiAlertsShown().count;
        // Cancel first: nothing written.
        MCGuiAnswerAlerts(@[@(NSAlertSecondButtonReturn)]);
        [u.actionButton performClick:nil];
    });
    MCGuiWait(@"the question was asked", 5, ^BOOL { return MCGuiAlertsShown().count > alertsBefore; });
    MCGuiStep(@"Cancel wrote nothing; then Log Plan Usage", ^{
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore], @"Log Claude Code's plan usage for mutible's forecast?");
        GCHECK_EQ_STR([NSString stringWithContentsOfFile:usageSettings encoding:NSUTF8StringEncoding error:nil],
                      usageOriginal);
        GCHECK(!MCClaudeStatusLineInstalled());
        alertsBefore = MCGuiAlertsShown().count;
        MCGuiAnswerAlerts(@[@(NSAlertFirstButtonReturn), @(NSAlertFirstButtonReturn)]);
        [Panel(c).usageView.actionButton performClick:nil];
    });
    MCGuiWait(@"the question, then where it went", 5, ^BOOL {
        return MCGuiAlertsShown().count >= alertsBefore + 2 &&
               [Panel(c).usageView.actionButton.title hasPrefix:@"Stop"];
    });
    MCGuiStep(@"the wrapper chains the old status line; the rest of the file kept, one backup", ^{
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore + 1], @"Plan usage is logged");
        NSData *d = [NSData dataWithContentsOfFile:usageSettings];
        NSDictionary *j = d ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
        GCHECK([j[@"model"] isEqual:@"sonnet"]);
        GCHECK([j[@"statusLine"][@"padding"] isEqual:@1] && [j[@"statusLine"][@"type"] isEqual:@"command"]);
        GCHECK_EQ_STR(j[@"statusLine"][@"command"],
                      [MCClaudeStatusLineCommand() stringByAppendingString:@" --then '~/bin/status.sh --short'"]);
        GCHECK(MCClaudeStatusLineInstalled());
        NSArray *backups = [[NSFileManager.defaultManager contentsOfDirectoryAtPath:usageCfg error:nil]
            filteredArrayUsingPredicate:[NSPredicate predicateWithFormat:
                @"SELF BEGINSWITH 'settings.json.mutible-backup-'"]];
        GCHECK(backups.count == 1);
        if (backups.count == 1)
            GCHECK_EQ_STR([NSString stringWithContentsOfFile:[usageCfg stringByAppendingPathComponent:backups[0]]
                                                    encoding:NSUTF8StringEncoding error:nil], usageOriginal);
        // The record for undo is in mutible's folder, not Claude Code's.
        GCHECK([NSFileManager.defaultManager fileExistsAtPath:
                   [usageDir stringByAppendingPathComponent:@"statusline-install.json"]]);
    });
    MCGuiAsync(@"the wrapper logs a reading and runs the old command with the same input", 20, ^(MCGuiDone done) {
        NSString *in = [usageDir stringByAppendingPathComponent:@"in.json"];
        NSString *seen = [usageDir stringByAppendingPathComponent:@"seen.json"];
        const long now = (long)time(nullptr);
        [[NSString stringWithFormat:@"{\"model\":{\"display_name\":\"Opus 5.5\"},\"rate_limits\":"
                                     "{\"five_hour\":{\"used_percentage\":31,\"resets_at\":%ld}}}",
                                    now + 7200]
            writeToFile:in atomically:YES encoding:NSUTF8StringEncoding error:nil];
        NSString *cli = [MCGuiBuildDir() stringByAppendingPathComponent:@"mutible-cli"];
        NSString *script = [NSString stringWithFormat:@"'%@' statusline --then 'cat > \"$SEEN\"; echo mine' < '%@'",
                                                      cli, in];
        MCGuiRunProcess(@[@"/bin/sh", @"-c", script],
                        @{@"SEEN": seen, @"MUTIBLE_USAGE_DIR": usageDir},
                        ^(int status, NSString *out, NSString *err) {
            GCHECK(status == 0);
            GCHECK_EQ_STR(out, @"mine\n");
            GCHECK_EQ_STR(err, @"");
            GCHECK_EQ_STR([NSString stringWithContentsOfFile:seen encoding:NSUTF8StringEncoding error:nil],
                          [NSString stringWithContentsOfFile:in encoding:NSUTF8StringEncoding error:nil]);
            NSString *log = [NSString stringWithContentsOfFile:[usageDir stringByAppendingPathComponent:@"statusline.log"]
                                                      encoding:NSUTF8StringEncoding error:nil];
            NSString *want = [NSString stringWithFormat:@" 31 %ld - -\n", now + 7200];
            GCHECK([log containsString:want]);
            done();
        });
    });
    MCGuiStep(@"Stop Logging, and the file is back byte for byte", ^{
        alertsBefore = MCGuiAlertsShown().count;
        MCGuiAnswerAlerts(@[@(NSAlertFirstButtonReturn), @(NSAlertFirstButtonReturn)]);
        [Panel(c).usageView.actionButton performClick:nil];
    });
    MCGuiWait(@"the question, then what it did", 5, ^BOOL {
        return MCGuiAlertsShown().count >= alertsBefore + 2 &&
               [Panel(c).usageView.actionButton.title hasPrefix:@"Log"];
    });
    MCGuiStep(@"undo restored the user's status line exactly", ^{
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore], @"Stop logging plan usage?");
        GCHECK_EQ_STR(MCGuiAlertsShown()[alertsBefore + 1], @"The status line is back as it was");
        GCHECK_EQ_STR([NSString stringWithContentsOfFile:usageSettings encoding:NSUTF8StringEncoding error:nil],
                      usageOriginal);
        GCHECK(!MCClaudeStatusLineInstalled());
        GCHECK(![NSFileManager.defaultManager fileExistsAtPath:
                   [usageDir stringByAppendingPathComponent:@"statusline-install.json"]]);
        if (savedCfg) MCSetEnv("CLAUDE_CONFIG_DIR", savedCfg.fileSystemRepresentation);
        else MCSetEnv("CLAUDE_CONFIG_DIR", nullptr);
        MCSetEnv("MUTIBLE_USAGE_DIR", nullptr);
        [NSFileManager.defaultManager removeItemAtPath:[gProjects stringByAppendingPathComponent:@"-elsewhere-usage"]
                                                 error:nil];
    });
    // ------------------------------------------- Antigravity's plan usage
    // agent.harness = antigravity and agent.command names a stand-in called
    // corp-agent, by its full path and with arguments, that prints agy
    // 1.6.1's own `usage --json` (tests/fixtures/antigravity/usage/weekly.json).
    __block NSString *agyUsageDir = nil, *agyUsageSettingsWere = nil;
    __block BOOL agyUsageRead = NO;
    __block NSInteger agyRuns = 0;
    NSString *(^agyRunsText)(void) = ^NSString * {
        return [NSString stringWithContentsOfFile:[agyUsageDir stringByAppendingPathComponent:@"runs.txt"]
                                         encoding:NSUTF8StringEncoding error:nil] ?: @"";
    };
    MCGuiStep(@"the harness is a stand-in under another name that answers `usage --json`", ^{
        agyUsageDir = [MCGuiScratch() stringByAppendingPathComponent:@"agents-agy-usage"];
        NSString *fixture = [MCGuiBuildDir().stringByDeletingLastPathComponent
            stringByAppendingPathComponent:@"tests/fixtures/antigravity/usage/weekly.json"];
        NSString *agy = [agyUsageDir stringByAppendingPathComponent:@"corp-agent"];
        MCGuiWriteFile(agy, [NSString stringWithFormat:
            @"#!/bin/sh\nprintf '%%s\\n' \"$@\" > '%@/args.txt'\necho run >> '%@/runs.txt'\n"
             "cat '%@'\n", agyUsageDir, agyUsageDir, fixture]);
        chmod(agy.fileSystemRepresentation, 0755);
        agyUsageSettingsWere = [NSString stringWithContentsOfFile:NSProcessInfo.processInfo.environment[@"MUTIBLE_SETTINGS"]
                                                         encoding:NSUTF8StringEncoding error:nil] ?: @"lsp.enabled = false\n";
        MCGuiSetSettings([agyUsageSettingsWere
            stringByAppendingFormat:@"\nagent.harness = antigravity\nagent.command = CORP_PROFILE=work %@ "
                                     "--profile work\n", agy]);
        GCHECK([AppSettings shared].settings.agentKind() == AgentHarness::Kind::Antigravity);
        GCHECK_EQ_STR([MCAntigravityUsageModel programName], @"corp-agent");
        [Panel(c) reload];
        [[MCAntigravityUsageModel shared] refreshThen:^{ agyUsageRead = YES; }];
    });
    MCGuiWait(@"agy's usage is read", 20, ^BOOL { return agyUsageRead; });
    MCGuiStep(@"PLAN USAGE shows what agy says is left, agy's description as the tip, no action", ^{
        [Panel(c) reload];
        MCUsageView *u = Panel(c).usageView;
        NSString *text = u.forecastText;
        MCGuiNote(@"agy usage: %@ (tip: %@)", text, u.fitText);
        GCHECK(!u.hidden && u.superview == Panel(c));
        // "; it resets in ..." until the fixture's reset time (2026-12-27) passes.
        GCHECK([text hasPrefix:@"Gemini Models: 92% of the weekly limit left"]);
        GCHECK(![text containsString:@"Burn rate"]);
        GCHECK([u.fitText hasPrefix:@"Within each group, models share a weekly limit."]);
        GCHECK(u.actionButton.hidden);
        // The configured program was run, with `usage --json` alone (the
        // session's --profile is not a flag of `usage`).
        NSString *args = [NSString stringWithContentsOfFile:[agyUsageDir stringByAppendingPathComponent:@"args.txt"]
                                                   encoding:NSUTF8StringEncoding error:nil];
        GCHECK_EQ_STR(args, @"usage\n--json\n");
        GCHECK(![text containsString:@"agy"]);
        MCGuiSnapshot(Panel(c), @"agents-agy-usage");
        agyRuns = [MCAntigravityUsageModel shared].runs;
        // The panel asks on every reload; agy is asked at most once a minute.
        for (int i = 0; i < 5; i++) {
            [Panel(c) reload];
            [u refresh];
        }
    });
    // A negative check: give a run that should not have started time to show.
    MCGuiPause(1.0);
    MCGuiStep(@"five reloads ran agy no more", ^{
        MCGuiNote(@"runs: %ld, stand-in: %@", (long)[MCAntigravityUsageModel shared].runs,
                  [agyRunsText() stringByReplacingOccurrencesOfString:@"\n" withString:@" "]);
        GCHECK([MCAntigravityUsageModel shared].runs == agyRuns);
        GCHECK((NSInteger)[agyRunsText() componentsSeparatedByString:@"run\n"].count - 1 == agyRuns);
        // Next, the program fails.
        NSString *agy = [agyUsageDir stringByAppendingPathComponent:@"corp-agent"];
        MCGuiWriteFile(agy, @"#!/bin/sh\necho 'Error: authentication required' >&2\nexit 1\n");
        chmod(agy.fileSystemRepresentation, 0755);
        agyUsageRead = NO;
        [[MCAntigravityUsageModel shared] refreshThen:^{ agyUsageRead = YES; }];
    });
    MCGuiWait(@"agy's failure is read", 20, ^BOOL { return agyUsageRead; });
    MCGuiStep(@"the panel says why the usage could not be read, naming the configured program", ^{
        [Panel(c) reload];
        NSString *text = Panel(c).usageView.forecastText;
        MCGuiNote(@"agy failure: %@", text);
        GCHECK_EQ_STR(text, @"Antigravity's usage could not be read: corp-agent exited with status 1 "
                             "(Error: authentication required).");
        // Back to Claude Code: its forecast and its action again.
        MCGuiSetSettings(agyUsageSettingsWere);
        [Panel(c) reload];
        [Panel(c).usageView refresh];
        GCHECK([AppSettings shared].settings.agentKind() == AgentHarness::Kind::ClaudeCode);
        GCHECK(!Panel(c).usageView.actionButton.hidden);
        GCHECK(![Panel(c).usageView.forecastText containsString:@"Antigravity"]);
        GCHECK(![Panel(c).usageView.forecastText containsString:@"Gemini"]);
        [NSFileManager.defaultManager removeItemAtPath:agyUsageDir error:nil];
    });
    MCGuiStep(@"the tree again", ^{
        [c toggleAgents:nil];
        GCHECK(![[c valueForKey:@"agentsVisible"] boolValue]);
        delete gaps;
    });
    MCGuiStep(@"the suite's window closes, leaving the first window to the next suite", ^{
        [c.window close];
        c = nil;
        term = nil;
        MCGuiSetKeyWindow(nil);
        MCSetEnv("MUTIBLE_CLAUDE_PROJECTS", nullptr);
        MCSetEnv("MUTIBLE_CLAUDE_TMP", nullptr);
        GCHECK(Win() == nil);
    });

    // ------------------------------------------------- Antigravity's sessions
    __block NSString *agyProj = nil, *agyCli = nil, *agyHomeSettingsWere = nil, *agyHomeSettings = nil;
    __block EditorController *a = nil;
    MCGuiStep(@"agent.antigravity-home names another folder; its antigravity-cli from the fixtures, and a window on its folder", ^{
        NSFileManager *fm = NSFileManager.defaultManager;
        agyProj = Real([gBase stringByAppendingPathComponent:@"agy-demo"]);
        [fm createDirectoryAtPath:agyProj withIntermediateDirectories:YES attributes:nil error:nil];
        agyProj = Real(agyProj);
        MCGuiWriteFile([agyProj stringByAppendingPathComponent:@"a.py"], @"print(\"hello\")\n");
        NSString *other = [gBase stringByAppendingPathComponent:@"agy-elsewhere"];
        GCHECK([NSHomeDirectory() hasPrefix:MCGuiScratch()] || [NSHomeDirectory() hasPrefix:@"/tmp/mcgui-"] ||
               [NSHomeDirectory() hasPrefix:@"/private/tmp/mcgui-"]);
        // ~/.gemini by default; the setting moves it (a ~ is the home folder).
        GCHECK_EQ_STR([MCAgentModel defaultAntigravityDir],
                      [NSHomeDirectory() stringByAppendingPathComponent:@".gemini/antigravity-cli"]);
        agyHomeSettingsWere = [NSString stringWithContentsOfFile:NSProcessInfo.processInfo.environment[@"MUTIBLE_SETTINGS"]
                                                        encoding:NSUTF8StringEncoding error:nil] ?: @"lsp.enabled = false\n";
        agyHomeSettings = [agyHomeSettingsWere
            stringByAppendingString:@"\nagent.antigravity-home = ~/Library/Corp Agent # a work build's\n"];
        MCGuiSetSettings(agyHomeSettings);
        agyCli = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Corp Agent/antigravity-cli"];
        GCHECK(![fm fileExistsAtPath:agyCli]);
        GCHECK_EQ_STR([MCAgentModel defaultAntigravityDir], agyCli);
        NSString *fixtures = [MCGuiBuildDir().stringByDeletingLastPathComponent
            stringByAppendingPathComponent:@"tests/fixtures/antigravity/cli"];
        auto fill = ^NSString *(NSString *text) {
            return [[text stringByReplacingOccurrencesOfString:@"@FOLDER@" withString:agyProj]
                stringByReplacingOccurrencesOfString:@"@OTHER@" withString:other];
        };
        NSDirectoryEnumerator *walk = [fm enumeratorAtPath:fixtures];
        int copied = 0;
        for (NSString *rel in walk) {
            if (![rel.pathExtension isEqualToString:@"jsonl"]) continue;
            NSString *text = [NSString stringWithContentsOfFile:[fixtures stringByAppendingPathComponent:rel]
                                                       encoding:NSUTF8StringEncoding error:nil];
            MCGuiWriteFile([agyCli stringByAppendingPathComponent:rel], fill(text ?: @""));
            copied++;
        }
        GCHECK(copied == 5);
        NSString *sql = fill([NSString stringWithContentsOfFile:[fixtures stringByAppendingPathComponent:
                                                                    @"conversation_summaries.sql"]
                                                       encoding:NSUTF8StringEncoding error:nil] ?: @"");
        sqlite3 *db = nullptr;
        NSString *dbPath = [agyCli stringByAppendingPathComponent:@"conversation_summaries.db"];
        GCHECK(sqlite3_open(dbPath.fileSystemRepresentation, &db) == SQLITE_OK);
        sqlite3_exec(db, "PRAGMA journal_mode=WAL", nullptr, nullptr, nullptr);
        GCHECK(sqlite3_exec(db, sql.UTF8String, nullptr, nullptr, nullptr) == SQLITE_OK);
        sqlite3_close(db);
        [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:agyProj];
        for (EditorController *w in MCGuiControllers())
            if ([w.rootPath isEqualToString:agyProj]) a = w;
        GCHECK(a != nil);
        MCGuiSetKeyWindow(a.window);
        [a toggleAgents:nil];
        GCHECK([[a valueForKey:@"agentsVisible"] boolValue]);
    });
    MCGuiWait(@"agy's sessions in the folder are listed", 10, ^BOOL {
        return RowWith(Panel(a), @"Change a.py to print hello") >= 0 &&
               RowWith(Panel(a), @"Read a.py and say what it prints") >= 0;
    });
    MCGuiStep(@"newest first, named Antigravity, the edit and the refused command counted; not the other folder's or Cmd+I's", ^{
        MCAgentsPanel *p = Panel(a);
        NSArray<NSString *> *rows = [p rowDescriptions];
        MCGuiNote(@"agy rows: %@", rows);
        GCHECK(rows.count == 2);
        GCHECK(RowWith(p, @"Change a.py") < RowWith(p, @"Read a.py"));
        NSString *edit = rows[(NSUInteger)MAX(0, RowWith(p, @"Change a.py"))];
        GCHECK([edit hasPrefix:@"S 0 "] && [edit containsString:@"Antigravity"]);
        GCHECK([edit containsString:@"1 file, 1 command"]);
        GCHECK(RowWith(p, @"Fix the build") < 0 && RowWith(p, @"inline agent") < 0);
        GCHECK_EQ_STR(p.summaryText, @"3 sessions");
        // Its subagent (a written row: no recorded session had one) under it.
        [p.outline expandItem:[p.outline itemAtRow:RowWith(p, @"Change a.py")]];
        rows = [p rowDescriptions];
        MCGuiNote(@"expanded: %@", rows);
        GCHECK(RowWith(p, @"S 1 ") > RowWith(p, @"Change a.py") &&
               [rows[(NSUInteger)MAX(0, RowWith(p, @"S 1 "))] containsString:@"List the Python files."]);
        GCHECK(RowWith(p, [@"F " stringByAppendingString:[agyProj stringByAppendingPathComponent:@"a.py"]]) > 0 ||
               RowWith(p, @"G In the folder") > 0);
        MCGuiSnapshot(p, @"agents-panel-antigravity");
    });
    MCGuiStep(@"a task whose session agy started is no longer a starting row; another task still is", ^{
        MCAgentModel *m = Panel(a).model;
        MCAgentTask *done = [MCAgentTask new], *waiting = [MCAgentTask new];
        done.name = @"read-it";
        done.path = [agyProj stringByAppendingPathComponent:@".claude/worktrees/read-it"];
        done.prompt = @"Read a.py and say what it prints. Change nothing.";
        done.started = 1797801440;   // a few seconds before the recorded session
        waiting.name = @"other";
        waiting.path = [agyProj stringByAppendingPathComponent:@".claude/worktrees/other"];
        waiting.prompt = @"Something agy has not started";
        waiting.started = 1797801440;
        [m addTask:done];
        [m addTask:waiting];
        NSArray<MCAgentTask *> *pending = [m pendingTasks];
        GCHECK(pending.count == 1 && pending.firstObject == waiting);
    });
    MCGuiStep(@"Return on the edit's row shows its Evidence", ^{
        MCAgentsPanel *p = Panel(a);
        [p.outline selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)RowWith(p, @"Change a.py")]
               byExtendingSelection:NO];
        [p.outline keyDown:Key(a.window, 36, @"\r")];
        GCHECK_EQ_STR(ActiveTab(a)[@"kind"], @"evidence");
        GCHECK([ActivePage(a) isKindOfClass:MCEvidencePage.class]);
    });
    MCGuiWait(@"agy's evidence and its outputs are read", 10, ^BOOL {
        MCEvidencePage *e = ActivePage(a);
        return [e isKindOfClass:MCEvidencePage.class] && e.outputsLoaded;
    });
    MCGuiStep(@"the prompt, the read, the edit and the refused command, from agy's transcript", ^{
        MCEvidencePage *e = ActivePage(a);
        NSMutableArray *kinds = [NSMutableArray array];
        for (NSUInteger i = 0; i < e.entryCount; i++) [kinds addObject:[e entryKind:i]];
        MCGuiNote(@"agy entries: %@", [kinds componentsJoinedByString:@" "]);
        GCHECK([kinds isEqualToArray:(@[@"prompt", @"tool", @"edit", @"command"])]);
        GCHECK(e.commandCount == 1 && e.editCount == 1);
        NSString *c0 = e.commandCount ? [e commandText:0] : @"";
        MCGuiNote(@"agy command: %@", c0);
        GCHECK([c0 containsString:@"python3 a.py"] && [c0 containsString:@"Run a.py"]);
        GCHECK([c0 containsString:@"error"] && [c0 containsString:@"user denied permission"]);
        GCHECK([e.commandsView.string containsString:@"Change a.py to print hello"]);
        MCGuiSnapshot(e.pageView, @"agents-evidence-antigravity");
    });
    MCGuiStep(@"the read session's answer is its final message", ^{
        [Agents(a) showEvidenceForTranscript:[agyCli stringByAppendingPathComponent:
            @"brain/a3d5fea4-a1b2-47fb-bb05-8e56cb205ab5/.system_generated/logs/transcript.jsonl"]
                                        name:@"Read a.py"];
    });
    MCGuiWait(@"its evidence is read", 10, ^BOOL {
        MCEvidencePage *e = ActivePage(a);
        return [e isKindOfClass:MCEvidencePage.class] && e.outputsLoaded &&
               [e.transcript containsString:@"a3d5fea4"];
    });
    MCGuiStep(@"what agy said, by Antigravity", ^{
        MCEvidencePage *e = ActivePage(a);
        MCGuiNote(@"final: %@", e.finalMessageText);
        GCHECK([e.finalMessageText containsString:@"prints:"]);
        GCHECK([e.commandsView.string containsString:@"Antigravity"]);
        GCHECK(![e.commandsView.string containsString:@"Claude"]);
    });
    // The setting changed while the window is open: the model reads the
    // folder it names from then on.
    MCGuiStep(@"agent.antigravity-home back to ~/.gemini, where there is nothing", ^{
        MCGuiSetSettings(agyHomeSettingsWere);
        GCHECK([Panel(a).model.antigravityDir hasSuffix:@"/.gemini/antigravity-cli"]);
    });
    MCGuiWait(@"Antigravity's sessions leave the list", 10, ^BOOL {
        return RowWith(Panel(a), @"Change a.py to print hello") < 0 &&
               RowWith(Panel(a), @"Read a.py and say what it prints") < 0;
    });
    MCGuiStep(@"and set again", ^{
        MCGuiNote(@"without them: %@", [Panel(a) rowDescriptions]);
        MCGuiSetSettings(agyHomeSettings);
        GCHECK_EQ_STR(Panel(a).model.antigravityDir, agyCli);
    });
    MCGuiWait(@"they are listed again", 10, ^BOOL {
        return RowWith(Panel(a), @"Change a.py to print hello") >= 0 &&
               RowWith(Panel(a), @"Read a.py and say what it prints") >= 0;
    });
    // What runs in the window's terminals is listed, whatever folder its
    // agent recorded (the owner, 2026-12-22). The owner's case: agy run in a
    // terminal whose shell sat outside the window's folder recorded that
    // folder as its workspace. A stand-in agy (a shell script, found as agy
    // by the command typed) holds open the conversation files agy 1.6.2
    // holds, for "Fix the build", whose workspace is another folder; then
    // one holds none, as an agy whose session is not recorded yet.
    static __weak TerminalView *agyTerm;
    __block NSString *agyBin = nil, *gates = nil;
    __block BOOL offerWasMuted = NO;
    MCGuiStep(@"a terminal whose shell is outside the window's folder runs agy in another folder's conversation", ^{
        NSFileManager *fm = NSFileManager.defaultManager;
        // The stand-in would take the hooks' offer, made once a process,
        // from the attention suite after this one.
        offerWasMuted = MCInstallBarMuted(MCAntigravityHooksOfferKey);
        MCInstallBarSetMuted(MCAntigravityHooksOfferKey, YES);
        NSString *other = [gBase stringByAppendingPathComponent:@"agy-elsewhere"];
        [fm createDirectoryAtPath:other withIntermediateDirectories:YES attributes:nil error:nil];
        NSString *conv = @"0f9e8d7c-6b5a-4938-8271-605f4e3d2c1b";
        MCGuiWriteFile([agyCli stringByAppendingPathComponent:
                                   [NSString stringWithFormat:@"conversations/%@.db", conv]], @"");
        MCGuiWriteFile([agyCli stringByAppendingPathComponent:
                                   [NSString stringWithFormat:@"presence/%@.lock", conv]], @"");
        gates = [gBase stringByAppendingPathComponent:@"agy-gates"];
        [fm createDirectoryAtPath:gates withIntermediateDirectories:YES attributes:nil error:nil];
        agyBin = [gBase stringByAppendingPathComponent:@"agy-bin/agy"];
        // agy <gate> <conversation or none> <title...>
        MCGuiWriteFile(agyBin, [NSString stringWithFormat:
            @"#!/bin/sh\ncli='%@'\ngate='%@'/\"$1\"\nconv=\"$2\"\nshift 2\n"
            @"printf '\\033]0;Antigravity CLI \\302\\267 %%s\\007' \"$*\"\n"
            @"if [ \"$conv\" != none ]; then exec 3<\"$cli/conversations/$conv.db\" 4<\"$cli/presence/$conv.lock\"; fi\n"
            @"while [ ! -e \"$gate\" ]; do sleep 0.1; done\n", agyCli, gates]);
        chmod(agyBin.fileSystemRepresentation, 0755);
        GCHECK(RowWith(Panel(a), @"Fix the build") < 0);
        agyTerm = [a newTerminalForAgentIn:other beside:NO];
        GCHECK(agyTerm != nil);
    });
    MCGuiWait(@"its shell is at its prompt in the other folder", 60, ^BOOL {
        return agyTerm.atPrompt && [Real(agyTerm.directory) isEqualToString:Real([gBase stringByAppendingPathComponent:@"agy-elsewhere"])];
    });
    MCGuiStep(@"the stand-in agy starts there", ^{
        [agyTerm runCommand:[NSString stringWithFormat:@"%@ one 0f9e8d7c-6b5a-4938-8271-605f4e3d2c1b Fix the build", agyBin]];
    });
    MCGuiWait(@"the terminal runs Antigravity", 20, ^BOOL { return agyTerm.runsAntigravity && agyTerm.foregroundPid > 0; });
    MCGuiWait(@"its conversation is listed, though its workspace is another folder", 15, ^BOOL {
        return RowWith(Panel(a), @"Fix the build") >= 0;
    });
    MCGuiStep(@"a session row of Antigravity's, found from the process, with its terminal", ^{
        MCAgentsPanel *p = Panel(a);
        NSArray<NSString *> *rows = [p rowDescriptions];
        MCGuiNote(@"rows with agy in a terminal: %@", rows);
        NSString *row = rows[(NSUInteger)MAX(0, RowWith(p, @"Fix the build"))];
        // Running, though agy's list says idle: its agent holds the terminal.
        GCHECK([row hasPrefix:@"S 0 running "] && [row containsString:@"Antigravity"]);
        GCHECK(RowWith(p, @"R ") < 0);
        GCHECK([p.model.pinnedSessions containsObject:@"0f9e8d7c-6b5a-4938-8271-605f4e3d2c1b"]);
        MCAgentWork *w = nil;
        for (MCAgentWork *s in p.model.sessions)
            if ([s.sessionId isEqualToString:@"0f9e8d7c-6b5a-4938-8271-605f4e3d2c1b"]) w = s;
        GCHECK(w != nil && w.terminal == agyTerm);
        NSMenu *m = [p menuForRow:RowWith(p, @"Fix the build")];
        GCHECK([m itemWithTitle:@"Show Terminal"] != nil);
        // The folder's own sessions are still there.
        GCHECK(RowWith(p, @"Change a.py to print hello") >= 0 && RowWith(p, @"Read a.py") >= 0);
        // The window's folder given to a terminal whose shell is busy: no cd
        // is typed, and its folder stays the shell's (mutible state's cwd).
        NSString *before = agyTerm.directory;
        [agyTerm setDirectory:agyProj];
        GCHECK_EQ_STR(agyTerm.directory, before);
        GCHECK_EQ_STR(Real(agyTerm.directory), Real([gBase stringByAppendingPathComponent:@"agy-elsewhere"]));
        MCGuiWriteFile([gates stringByAppendingPathComponent:@"one"], @"");
    });
    MCGuiWait(@"the stand-in agy ended", 15, ^BOOL { return agyTerm.atPrompt && !agyTerm.runsAntigravity; });
    MCGuiStep(@"an agy whose conversation is not recorded starts", ^{
        GCHECK(RowWith(Panel(a), @"Fix the build") >= 0);   // it ran in this window: it stays
        [agyTerm runCommand:[NSString stringWithFormat:@"%@ two none Unrecorded talk", agyBin]];
    });
    // The row first carries the terminal's whole command line ("R running agy
    // two none Unrecorded talk"), then the title alone once the terminal's
    // title arrives: wait for the row the next step checks, not any row with
    // the words (FLAKY on CI 2026-12-24).
    MCGuiWait(@"a row from the process and the terminal alone", 20, ^BOOL {
        NSInteger r = RowWith(Panel(a), @"R ");
        return r >= 0 && [[Panel(a) rowDescriptions][(NSUInteger)r] hasPrefix:@"R running Unrecorded talk |"];
    });
    MCGuiStep(@"it says it runs in a terminal with no session found, and shows its terminal", ^{
        MCAgentsPanel *p = Panel(a);
        NSArray<NSString *> *rows = [p rowDescriptions];
        MCGuiNote(@"rows: %@ summary: %@", rows, p.summaryText);
        GCHECK_EQ_STR(rows[(NSUInteger)MAX(0, RowWith(p, @"R "))],
                      @"R running Unrecorded talk | running \u00B7 Antigravity \u00B7 in a terminal, no session found");
        GCHECK(p.model.running.count == 1 && p.model.running.firstObject.terminal == agyTerm &&
               p.model.running.firstObject.pid == agyTerm.foregroundPid);
        NSMenu *m = [p menuForRow:RowWith(p, @"R ")];
        NSMenuItem *show = [m itemWithTitle:@"Show Terminal"];
        GCHECK(show != nil && show.enabled);
        [p activateRow:RowWith(p, @"R ")];
        MCGuiWriteFile([gates stringByAppendingPathComponent:@"two"], @"");
    });
    MCGuiWait(@"it ended, and its row went", 15, ^BOOL {
        return !agyTerm.runsAntigravity && RowWith(Panel(a), @"R ") < 0;
    });
    MCGuiStep(@"the hooks' offer as it was", ^{ MCInstallBarSetMuted(MCAntigravityHooksOfferKey, offerWasMuted); });

    // Open in Conversation, for the harness's own sessions only: the
    // stand-in agent of the acp suite (fake_acp.py) goes back to it.
    __block NSString *talk = nil;
    MCGuiStep(@"Open in Conversation on its row, when the harness is Antigravity", ^{
        NSMenu *m = [Panel(a) menuForRow:RowWith(Panel(a), @"Read a.py")];
        GCHECK(m.numberOfItems > 0 && [m itemWithTitle:@"Open in Conversation"] == nil);
        talk = Real([gBase stringByAppendingPathComponent:@"agy-talk"]);
        NSString *agent = [gBase stringByAppendingPathComponent:@"corp-agent-talk"];
        MCGuiWriteFile([talk stringByAppendingPathComponent:@"sessions.json"], [NSString stringWithFormat:
            @"{\"a3d5fea4-a1b2-47fb-bb05-8e56cb205ab5\": {\"cwd\": \"%@\", \"title\": \"\", "
            @"\"updatedAt\": \"\", \"history\": [{\"sessionUpdate\": \"user_message_chunk\", "
            @"\"content\": {\"type\": \"text\", \"text\": \"Read a.py, as before\"}}]}}", agyProj]);
        MCGuiWriteFile(agent, [NSString stringWithFormat:@"#!/bin/sh\nexec python3 '%@' --live '%@'\n",
            [MCGuiBuildDir().stringByDeletingLastPathComponent
                stringByAppendingPathComponent:@"tests/fake_acp.py"], talk]);
        chmod(agent.fileSystemRepresentation, 0755);
        MCGuiSetSettings([agyHomeSettings stringByAppendingFormat:
            @"\nagent.harness = antigravity\nagent.command = %@\n", agent]);
        MCGuiSetKeyWindow(a.window);
        m = [Panel(a) menuForRow:RowWith(Panel(a), @"Read a.py")];
        NSMenuItem *open = [m itemWithTitle:@"Open in Conversation"];
        GCHECK(open != nil && open.enabled);
        if (open) [m performActionForItemAtIndex:[m indexOfItem:open]];
        GCHECK(a.conversationPane && !a.conversationPane.hidden);
    });
    MCGuiWait(@"the session is on show in the pane", 30, ^BOOL {
        return [a.conversationPane.transcript.string containsString:@"Read a.py, as before"];
    });
    MCGuiStep(@"that session, under its row's name; the row then goes to it", ^{
        GCHECK_EQ_STR(@(a.conversationSession.model.sessionId().c_str()),
                      @"a3d5fea4-a1b2-47fb-bb05-8e56cb205ab5");
        GCHECK([a.conversationPane.titleLabel.stringValue hasPrefix:@"Read a.py"]);
        NSMenu *m = [Panel(a) menuForRow:RowWith(Panel(a), @"Read a.py")];
        NSMenuItem *show = [m itemWithTitle:@"Show Conversation"];
        GCHECK(show != nil && show.enabled);
        [a hideConversationPane];
        if (show) [m performActionForItemAtIndex:[m indexOfItem:show]];
        GCHECK(!a.conversationPane.hidden && a.conversationSession.processRunning);
    });
    MCGuiStep(@"its window closes, the setting goes back and the scratch tree goes", ^{
        [a.window close];
        a = nil;
        MCGuiSetKeyWindow(nil);
        MCGuiSetSettings(agyHomeSettingsWere);
        GCHECK([NSFileManager.defaultManager
            removeItemAtPath:[NSHomeDirectory() stringByAppendingPathComponent:@"Library/Corp Agent"]
                       error:nil]);
    });
}
