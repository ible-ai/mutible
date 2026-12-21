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
// Never the real agy.
#import "Harness.h"
#import "AcpProcess.h"
#import "AppSettings.h"
#import "Lsp.h"   // MCFindProgram

#include "AcpClient.h"
#include "Settings.h"

#include <memory>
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
        [[NSFileManager defaultManager] removeItemAtPath:dir error:nil];
        MCGuiSetSettings(@"lsp.enabled = false\n");
    });
}
