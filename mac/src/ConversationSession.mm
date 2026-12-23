// ConversationSession.mm — see ConversationSession.h.
#import "ConversationSession.h"
#import "AcpProcess.h"
#import "AntigravitySettingsWatch.h"
#import "AppSettings.h"
#import "TreeDetails.h"   // MCAppDefaults

#include "AgentHarness.h"
#include "Settings.h"

#include <limits.h>
#include <memory>
#include <stdlib.h>
#include <time.h>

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

// The last mode the user picked, for every window's next conversation, by
// harness: another one's modes have other names.
static NSString *ModeKey(void) {
    const AgentHarness::Kind kind = [AppSettings shared].settings.agentKind();
    return [@"conversationMode." stringByAppendingString:CSNS(AgentHarness::info(kind).name)];
}

// A path with its symlinks resolved; as it is when it cannot be.
static std::string Resolved(const std::string &path) {
    char real[PATH_MAX];
    return realpath(path.c_str(), real) ? std::string(real) : path;
}

// How long after a Shift+Tab the mode it came to is asked for.
static const NSTimeInterval kCycleSettles = 0.35;

// The idle clock: CLOCK_MONOTONIC, which runs through sleep, so a Mac that
// slept through the minutes stops the agent when it wakes.
static double IdleNow(void) {
    return (double)clock_gettime_nsec_np(CLOCK_MONOTONIC) / 1e9;
}

@implementation MCConversationSession {
    NSString *_folder;
    std::unique_ptr<Acp::Pane> _pane;
    MCAcpProcess *_process;
    pid_t _pid;
    BOOL _closed;
    NSString *_launchLine;
    // The idle stop: when the pane was last used, the model's activity seen
    // then, and the check on its way (its token; 0 for none).
    double _lastUse;
    uint64_t _seenActivity;
    NSUInteger _idleToken;
    BOOL _idleArmed;
    // Where the agent writes without asking (Acp::Pane::setGrants): known
    // for Antigravity, with the temp folder its last process was started
    // with.
    BOOL _grantsKnown;
    NSString *_tempFolder;
}

- (instancetype)initWithFolder:(NSString *)folder {
    if ((self = [super init])) {
        _folder = [folder copy] ?: NSHomeDirectory();
        NSString *version =
            [NSBundle.mainBundle objectForInfoDictionaryKey:@"CFBundleShortVersionString"] ?: @"";
        _pane = std::make_unique<Acp::Pane>(_folder.UTF8String ?: "", version.UTF8String ?: "");
        _launchLine = @"";
        _lastUse = IdleNow();
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(settingsChanged:)
                                                   name:MCSettingsDidChangeNotification object:nil];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(agentSettingsChanged:)
                                                   name:MCAntigravitySettingsDidChangeNotification
                                                 object:nil];
        _pane->setModeMemory(
            [] {
                NSString *m = [MCAppDefaults() stringForKey:ModeKey()];
                return std::string(m.UTF8String ?: "");
            },
            [](const std::string &mode) { [MCAppDefaults() setObject:CSNS(mode) forKey:ModeKey()]; });
    }
    return self;
}

- (void)dealloc {
    [NSNotificationCenter.defaultCenter removeObserver:self];
    [self close];
}

- (const Acp::Pane &)model { return *_pane; }
- (pid_t)pid { return _process ? _process.pid : _pid; }
// Until its exit is handled (process:exited:), not NSTask's own flag: that
// goes false first, and a draw between the two showed Start with no word of
// why (the pane still Ready, not yet Stopped), though start does nothing
// until the exit is in (CI run 51242792033, acp).
- (BOOL)processRunning { return _process != nil; }
- (NSString *)launchLine { return _launchLine; }

- (void)changed {
    if (_closed) return;
    if (_pane->activity() != _seenActivity) {
        _seenActivity = _pane->activity();
        _lastUse = IdleNow();
    }
    if (!_idleArmed) [self idleCheck];
    if (self.onChange) self.onChange();
}

// ---- the idle stop

- (void)noteUse {
    _lastUse = IdleNow();
}

- (void)settingsChanged:(NSNotification *)note {
    (void)note;
    // Fewer minutes than the check waits for: looked at again now.
    _idleArmed = NO;
    ++_idleToken;
    [self idleCheck];
}

// Stops the agent when the pane has had nothing to do for the setting's
// minutes; else looks again when it next might have.
- (void)idleCheck {
    if (_closed || !_process.running) return;
    Acp::IdleCheck c;
    c.minutes = [AppSettings shared].settings.conversationIdleMinutes();
    c.idleSeconds = IdleNow() - _lastUse;
    c.canRest = _pane->canRest();
    c.draft = self.hasDraft && self.hasDraft();
    const Acp::IdleVerdict v = Acp::idleVerdict(c);
    if (v.stop) {
        MCAcpProcess *p = _process;
        if (!_pane->stoppingIdle(c.minutes)) return;
        [p closeInput];
        [p stop];
        if (self.onChange) self.onChange();
        return;
    }
    if (v.checkAfter < 0) return;
    const NSUInteger token = ++_idleToken;
    _idleArmed = YES;
    __weak MCConversationSession *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(MAX(0.05, v.checkAfter) * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        MCConversationSession *me = weakSelf;
        if (!me || me->_idleToken != token) return;
        me->_idleArmed = NO;
        [me idleCheck];
    });
}

// ---- where the agent writes without asking

// Antigravity's settings file changed (or the folder it is in): the
// forecast is made again.
- (void)agentSettingsChanged:(NSNotification *)note {
    (void)note;
    if (_closed || !_grantsKnown) return;
    [self giveGrants];
    [self changed];
}

- (void)giveGrants {
    Acp::EditGrants g;
    if (_grantsKnown) {
        MCAntigravitySettingsWatch *watch = [MCAntigravitySettingsWatch shared];
        g.known = true;
        g.tempDir = _tempFolder.UTF8String ?: "";
        g.ownDir = Resolved(watch.folder.UTF8String ?: "");
        g.home = NSHomeDirectory().UTF8String ?: "";
        g.rules = watch.rules;
    }
    _pane->setGrants(g, Resolved);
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
    // Antigravity's rule for writing unasked is known: its temp folder as
    // this process got it, and its settings file read now.
    _grantsKnown = kind == AgentHarness::Kind::Antigravity;
    _tempFolder = _grantsKnown ? [MCAcpProcess temporaryFolder] : nil;
    if (_grantsKnown) [[MCAntigravitySettingsWatch shared] reread];
    [self giveGrants];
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
    _idleArmed = NO;
    ++_idleToken;
    _pane->exited(status, tail.UTF8String ?: "");
    // A conversation asked for while the last process was ending.
    [self startIfNeeded];
    [self changed];
}

- (void)startIfNeeded {
    if (_pane->needsProcess()) [self start];
}

// What the pane gave to write, a process for it, and a drawing.
- (void)went:(const std::vector<std::string> &)lines {
    [self send:lines];
    [self startIfNeeded];
    [self changed];
}

- (void)restore:(const Acp::SavedSession &)saved {
    _pane->restore(saved);
    [self changed];
}

- (void)wake {
    if (_closed || _process || _pane->state() != Acp::Pane::State::Idle) return;
    _pane->wake();
    [self went:{}];
}

- (NSString *)folder { return _folder; }
- (void)setFolder:(NSString *)folder {
    if (!folder.length || [folder isEqualToString:_folder]) return;
    _folder = [folder copy];
    _pane->setFolder(_folder.UTF8String ?: "");
}

- (void)newConversation {
    if (_closed) return;
    std::vector<std::string> lines;
    _pane->newConversation(lines);
    [self went:lines];
}

- (void)open:(const Acp::SavedSession &)saved {
    if (_closed) return;
    std::vector<std::string> lines;
    _pane->openPast(saved, lines);
    [self went:lines];
}

- (void)listPast {
    if (_closed) return;
    std::vector<std::string> lines;
    _pane->listPast(lines);
    [self went:lines];
}

- (void)pick:(const std::string &)pickerId value:(const std::string &)value {
    if (_closed) return;
    std::vector<std::string> lines;
    _pane->pick(pickerId, value, lines);
    [self went:lines];
}

- (BOOL)cycleMode {
    if (_closed || !_pane->cycleMode()) return NO;
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(sendPicks) object:nil];
    [self performSelector:@selector(sendPicks) withObject:nil afterDelay:kCycleSettles
                  inModes:@[NSRunLoopCommonModes]];
    [self changed];
    return YES;
}

- (void)sendPicks {
    if (!_closed) [self went:_pane->sendPicks()];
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
    [self went:lines];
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
    ++_idleToken;
    [NSObject cancelPreviousPerformRequestsWithTarget:self];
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
