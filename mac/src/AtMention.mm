// AtMention.mm — see AtMention.h; the mention's text and the notification's
// shape are the core's (IdeLink.h, `ide:mention`).
#import "AtMention.h"
#import "AppSettings.h"
#import "EditorController.h"
#import "IdeLinkServer.h"
#import "Terminal.h"
#include "AgentHarness.h"
#include "IdeLink.h"
#include <libproc.h>
#include <limits.h>
#include <stdlib.h>
#include <string>
#include <sys/proc_info.h>

// The path with every link followed, as Claude Code's own folder is
// (getcwd); as it is when it cannot be.
static std::string MCRealPath(NSString *path) {
    if (!path.length) return "";
    char buf[PATH_MAX];
    if (realpath(path.fileSystemRepresentation, buf)) return buf;
    return path.UTF8String ?: "";
}

static NSString *NSOf(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}

// Is `pid` `ancestor` or one of its descendants?
static BOOL MCDescendsFrom(pid_t pid, pid_t ancestor) {
    if (ancestor <= 0) return NO;
    for (int hops = 0; pid > 1 && hops < 64; hops++) {
        if (pid == ancestor) return YES;
        struct proc_bsdshortinfo info;
        if (proc_pidinfo(pid, PROC_PIDT_SHORTBSDINFO, 0, &info, sizeof info) != (int)sizeof info)
            return NO;
        pid = (pid_t)info.pbsi_ppid;
    }
    return NO;
}

// Claude Code in this window's terminals: the one typed into last, else the
// first running it.
static TerminalView *MCClaudeTerminal(EditorController *c) {
    TerminalView *best = nil;
    for (TerminalView *t in [c controlTerminals])
        if (t.runsClaudeCode && (!best || t.lastTypedAt > best.lastTypedAt)) best = t;
    return best;
}

// Antigravity in this window's terminals: the one typed into last.
static TerminalView *MCAntigravityTerminal(EditorController *c) {
    TerminalView *best = nil;
    for (TerminalView *t in [c controlTerminals])
        if (t.runsAntigravity && (!best || t.lastTypedAt > best.lastTypedAt)) best = t;
    return best;
}

// The mention for an agent with no IDE link (Antigravity): typed into its
// prompt in a terminal, else the clipboard.
static void MCMentionWithoutLink(EditorController *c, AgentHarness::Kind kind, const std::string &path,
                                 const IdeLink::MentionLines &lines) {
    NSString *name = NSOf(AgentHarness::info(kind).name);
    TerminalView *t = MCAntigravityTerminal(c);
    if (t) {
        NSString *shown = NSOf(IdeLink::mentionText(kind, path, MCRealPath(t.directory), lines));
        if ([t sendToProgram:[NSString stringWithFormat:@" %@ ", shown] bracketed:t.programTakesBracketedPaste]) {
            [c revealTerminal:t];
            [c showAgentStatusNote:[NSString stringWithFormat:@"Mentioned %@ in %@", shown, name]];
            return;
        }
    }
    NSString *fromRoot = NSOf(IdeLink::mentionText(kind, path, MCRealPath(c.rootPath), lines));
    NSPasteboard *pb = [NSPasteboard generalPasteboard];
    [pb clearContents];
    [pb setString:fromRoot forType:NSPasteboardTypeString];
    [c showAgentStatusNote:[NSString stringWithFormat:
        @"No %@ in this window's terminals: %@ copied, to paste into its prompt", name, fromRoot]];
}

void MCInsertAtMention(EditorController *c) {
    NSDictionary *sel = [c controlSelection];
    if (!sel) {
        NSBeep();
        [c showAgentStatusNote:@"Nothing to mention: no file is on show"];
        return;
    }
    IdeLink::MentionLines lines;
    if (![sel[@"preview"] boolValue])
        lines = IdeLink::mentionLines([sel[@"start"][@"line"] intValue], [sel[@"start"][@"column"] intValue],
                                      [sel[@"end"][@"line"] intValue], [sel[@"end"][@"column"] intValue]);
    const std::string path = MCRealPath(sel[@"path"]);
    const AgentHarness::Kind kind = [AppSettings shared].settings.agentKind();
    if (!AgentHarness::info(kind).ideLink) {
        if (IdeLink::mentionText(kind, path, "", lines).empty()) {
            NSBeep();
            [c showAgentStatusNote:[NSString stringWithFormat:
                @"%s would misread %@ as a mention (a quote in its path)", AgentHarness::info(kind).name,
                [sel[@"path"] lastPathComponent]]];
            return;
        }
        MCMentionWithoutLink(c, kind, path, lines);
        return;
    }
    if (IdeLink::mentionText(path, "", lines).empty()) {
        NSBeep();
        [c showAgentStatusNote:[NSString stringWithFormat:
            @"Claude Code would read %@ as another mention (a # or \" in its path)",
            [sel[@"path"] lastPathComponent]]];
        return;
    }
    NSString *pathString = NSOf(path);
    MCIdeLink *link = MCIdeLinkFor(c);
    TerminalView *t = MCClaudeTerminal(c);

    if (t) {
        const std::string text = IdeLink::mentionText(path, MCRealPath(t.directory), lines);
        NSString *shown = NSOf(text);
        // 1. Its Claude Code is joined to the link: Claude Code writes it.
        for (NSNumber *pid in link.clientPids.reverseObjectEnumerator) {
            if (!MCDescendsFrom(pid.intValue, t.shellPid)) continue;
            if ([link sendAtMentioned:pathString startLine:lines.start endLine:lines.end toPid:pid.intValue]) {
                [c revealTerminal:t];
                [c showAgentStatusNote:[NSString stringWithFormat:@"Mentioned %@ in Claude Code", shown]];
                return;
            }
        }
        // 2. Typed into its prompt, as a paste where it takes one, spaced
        // so that it stands as a word of its own.
        if ([t sendToProgram:[NSString stringWithFormat:@" %@ ", shown] bracketed:t.programTakesBracketedPaste]) {
            [c revealTerminal:t];
            [c showAgentStatusNote:[NSString stringWithFormat:@"Mentioned %@ in Claude Code", shown]];
            return;
        }
    }
    // 3. Claude Code joined from elsewhere: the one that joined last.
    NSString *fromRoot = NSOf(IdeLink::mentionText(path, MCRealPath(c.rootPath), lines));
    if (link.clientPids.count &&
        [link sendAtMentioned:pathString startLine:lines.start endLine:lines.end toPid:0]) {
        [c showAgentStatusNote:[NSString stringWithFormat:
            @"Mentioned %@ in Claude Code (through the IDE link)", fromRoot]];
        return;
    }
    NSPasteboard *pb = [NSPasteboard generalPasteboard];
    [pb clearContents];
    [pb setString:fromRoot forType:NSPasteboardTypeString];
    [c showAgentStatusNote:[NSString stringWithFormat:
        @"No Claude Code in this window's terminals: %@ copied, to paste into its prompt", fromRoot]];
}
