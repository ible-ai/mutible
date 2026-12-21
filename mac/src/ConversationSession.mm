// ConversationSession.mm — see ConversationSession.h.
#import "ConversationSession.h"
#import "AcpProcess.h"
#import "AppSettings.h"

#include "AgentHarness.h"
#include "Settings.h"

#include <memory>

static NSString *CSNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}

// Agents stopped as their window closed, kept until they have exited, so
// each is reaped and none is left behind for the window's sake.
static NSMutableSet<MCAcpProcess *> *EndingProcesses(void) {
    static NSMutableSet<MCAcpProcess *> *set;
    if (!set) set = [NSMutableSet set];
    return set;
}

@implementation MCConversationSession {
    NSString *_folder;
    std::unique_ptr<Acp::Pane> _pane;
    MCAcpProcess *_process;
    pid_t _pid;
    BOOL _closed;
    NSString *_launchLine;
}

- (instancetype)initWithFolder:(NSString *)folder {
    if ((self = [super init])) {
        _folder = [folder copy] ?: NSHomeDirectory();
        NSString *version =
            [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"] ?: @"";
        _pane = std::make_unique<Acp::Pane>(_folder.UTF8String ?: "", version.UTF8String ?: "");
        _launchLine = @"";
    }
    return self;
}

- (void)dealloc {
    [self close];
}

- (const Acp::Pane &)model { return *_pane; }
- (pid_t)pid { return _process ? _process.pid : _pid; }
- (BOOL)processRunning { return _process.running; }
- (NSString *)launchLine { return _launchLine; }

- (void)changed {
    if (!_closed && self.onChange) self.onChange();
}

- (void)send:(const std::vector<std::string> &)lines {
    for (const std::string &line : lines) [_process sendLine:line];
}

- (void)start {
    if (_closed || _process) return;
    const Settings &s = [AppSettings shared].settings;
    const AgentHarness::Kind kind = s.agentKind();
    const AgentHarness::Info &info = AgentHarness::info(kind);
    Acp::PaneAgent agent{info.name, AgentHarness::programName(kind, s.agentCommand()),
                         info.installHint};
    std::vector<std::string> extra;
    if (s.conversationSandbox()) extra = AgentHarness::acpSandboxArguments(kind);
    const std::string line = Acp::launchLine(kind, s.agentCommand(), extra);
    _launchLine = CSNS(line);
    if (line.empty()) {
        _pane->unavailable(info.name);
        [self changed];
        return;
    }
    MCAcpProcess *p = [[MCAcpProcess alloc] initWithShellLine:_launchLine folder:_folder];
    __weak MCConversationSession *weakSelf = self;
    __weak MCAcpProcess *weakProcess = p;
    p.onLine = ^(const std::string &text) {
        [weakSelf process:weakProcess line:text];
    };
    p.onExit = ^(int status, NSString *tail) {
        [weakSelf process:weakProcess exited:status tail:tail];
    };
    NSString *why = nil;
    if (![p start:&why]) {
        _pane->couldNotStart(agent, (why ?: @"unknown").UTF8String);
        [self changed];
        return;
    }
    _process = p;
    _pid = p.pid;
    [self send:_pane->started(agent)];
    [self changed];
}

- (void)process:(MCAcpProcess *)p line:(const std::string &)line {
    if (!p || p != _process || _closed) return;
    [self send:_pane->receive(line)];
    // The session could not be made (not signed in, refused): the process
    // goes, and the next prompt starts another.
    if (_pane->wantsStop()) [self stopProcess];
    [self changed];
}

- (void)process:(MCAcpProcess *)p exited:(int)status tail:(NSString *)tail {
    if (!p || p != _process) return;
    _process = nil;
    _pane->exited(status, tail.UTF8String ?: "");
    [self changed];
}

- (void)stopProcess {
    MCAcpProcess *p = _process;
    if (!p.running) return;
    _pane->stopping();
    [p closeInput];
    [p stop];
}

- (void)stop {
    if (_closed) return;
    [self stopProcess];
    [self changed];
}

- (void)setLook:(void (^)(std::vector<Acp::Attachment> &))look {
    _look = [look copy];
    void (^kept)(std::vector<Acp::Attachment> &) = _look;
    if (!kept) _pane->setLook(nullptr);
    else _pane->setLook([kept](std::vector<Acp::Attachment> &chips) { kept(chips); });
}

- (BOOL)submit:(NSString *)text { return [self submit:text chips:{}]; }

- (BOOL)submit:(NSString *)text chips:(const std::vector<Acp::Attachment> &)chips {
    if (_closed) return NO;
    std::vector<std::string> lines;
    if (!_pane->submit(text.UTF8String ?: "", chips, lines)) return NO;
    [self send:lines];
    if (_pane->needsProcess()) [self start];
    [self changed];
    return YES;
}

- (BOOL)answer:(uint64_t)ask option:(const std::string &)optionId reason:(NSString *)reason {
    if (_closed) return NO;
    std::vector<std::string> lines;
    if (!_pane->answer(ask, optionId, reason.UTF8String ?: "", lines)) return NO;
    [self send:lines];
    [self changed];
    return YES;
}

- (void)cancel {
    if (_closed) return;
    [self send:_pane->cancel()];
    [self changed];
}

- (void)close {
    if (_closed) return;
    _closed = YES;
    self.onChange = nil;
    MCAcpProcess *p = _process;
    _process = nil;
    if (!p.running) return;
    // Kept until it has exited, so it is reaped; then let go.
    NSMutableSet<MCAcpProcess *> *ending = EndingProcesses();
    [ending addObject:p];
    __weak MCAcpProcess *weakProcess = p;
    p.onLine = nil;
    p.onExit = ^(int status, NSString *tail) {
        (void)status;
        (void)tail;
        MCAcpProcess *done = weakProcess;
        if (done) [EndingProcesses() removeObject:done];
    };
    [p closeInput];
    [p stop];
}

@end
