// AgentModel.mm — see AgentModel.h.
#import "AgentModel.h"
#import "AppSettings.h"
#import "Environment.h"
#import "CompareView.h"
#import "GitPanel.h"
#import "Terminal.h"

#include "AgentHarness.h"
#include "AgentIndex.h"
#include "AntigravitySessions.h"
#include "AgentView.h"

#include <CoreServices/CoreServices.h>
#include <libproc.h>
#include <memory>
#include <set>
#include <sys/stat.h>
#include <unistd.h>

NSNotificationName const MCAgentModelDidChangeNotification = @"MCAgentModelDidChange";
NSNotificationName const MCAgentModelWorktreesDidChangeNotification =
    @"MCAgentModelWorktreesDidChange";

static std::string U8(NSString *s) { return s.UTF8String ? std::string(s.UTF8String) : std::string(); }
static NSString *NS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}
static NSString *NSOrNil(const std::string &s) { return s.empty() ? nil : NS(s); }

static NSString *RealPath(NSString *p) {
    if (!p.length) return p;
    char buf[PATH_MAX];
    return realpath(p.fileSystemRepresentation, buf) ? @(buf) : p;
}

// ------------------------------------------------------------ the snapshots
@interface MCAgentFile ()
@property(nonatomic, readwrite, copy) NSString *path, *transcript, *folderText;
@property(nonatomic, readwrite) NSInteger place, writes, edits, failed;
@property(nonatomic, readwrite) BOOL exists;
@end
@implementation MCAgentFile
@end

@interface MCAgentFileGroup ()
@property(nonatomic, readwrite) NSInteger place;
@property(nonatomic, readwrite, copy) NSString *title, *transcript;
@property(nonatomic, readwrite, copy) NSArray<MCAgentFile *> *files;
@end
@implementation MCAgentFileGroup
@end

@interface MCAgentWork ()
@property(nonatomic, readwrite, copy) NSString *transcript, *sessionId, *agentId, *parent;
@property(nonatomic, readwrite, copy) NSString *name, *title, *agentType, *cwd, *gitBranch;
@property(nonatomic, readwrite, copy) NSString *worktreePath, *worktreeBranch, *scratchpad;
@property(nonatomic, readwrite, copy) NSArray<NSString *> *versions;
@property(nonatomic, readwrite) NSTimeInterval started, lastActivity, written;
@property(nonatomic, readwrite) BOOL finished, hasMeta, summaryOnly;
@property(nonatomic, readwrite) NSInteger badLines, filesTouched, bashCommands, depth;
@property(nonatomic, readwrite, copy) NSArray<MCAgentFileGroup *> *groups;
@property(nonatomic, readwrite, copy) NSArray<MCAgentWork *> *subagents;
@property(nonatomic, readwrite, copy) NSString *agent;
@property(nonatomic, readwrite, weak) TerminalView *terminal;
@property(nonatomic) NSInteger terminalID;   // its terminal's id, 0 none (set on the queue)
@end
@implementation MCAgentWork
- (BOOL)runningAt:(NSDate *)now {
    return !self.finished && self.written > 0 && now.timeIntervalSince1970 - self.written <= 120;
}
- (NSString *)whereText {
    NSString *branch = self.worktreeBranch.length ? self.worktreeBranch : (self.gitBranch ?: @"");
    if (!self.agent.length) return branch;
    return branch.length ? [NSString stringWithFormat:@"%@ · %@", self.agent, branch] : self.agent;
}
@end

@interface MCAgentFolderGroup ()
@property(nonatomic, readwrite, copy) NSString *folder, *title;
@property(nonatomic, readwrite, copy) NSArray<MCAgentWork *> *sessions;
@end
@implementation MCAgentFolderGroup
@end

@interface MCAgentRunning ()
@property(nonatomic, readwrite, copy) NSString *agent, *name;
@property(nonatomic, readwrite) NSInteger terminalID;
@property(nonatomic, readwrite) pid_t pid;
@property(nonatomic, readwrite, weak) TerminalView *terminal;
@end
@implementation MCAgentRunning
@end

// The files a process holds open (libproc: its descriptors, then each
// vnode's path), for the conversation a running agy is in. Only the user's
// own processes answer. About a hundred descriptors for agy 1.6.2: well
// under a millisecond, and only for agy processes in the window's terminals.
static std::vector<std::string> OpenFilesOf(pid_t pid) {
    std::vector<std::string> out;
    if (pid <= 0) return out;
    int bytes = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, nullptr, 0);
    if (bytes <= 0) return out;
    std::vector<struct proc_fdinfo> fds((size_t)bytes / sizeof(struct proc_fdinfo) + 32);
    bytes = proc_pidinfo(pid, PROC_PIDLISTFDS, 0, fds.data(), (int)(fds.size() * sizeof(struct proc_fdinfo)));
    if (bytes <= 0) return out;
    const size_t n = MIN(fds.size(), (size_t)bytes / sizeof(struct proc_fdinfo));
    for (size_t i = 0; i < n && i < 4096; i++) {
        if (fds[i].proc_fdtype != PROX_FDTYPE_VNODE) continue;
        struct vnode_fdinfowithpath vi;
        if (proc_pidfdinfo(pid, fds[i].proc_fd, PROC_PIDFDVNODEPATHINFO, &vi, sizeof vi) ==
                (int)sizeof vi &&
            vi.pvip.vip_path[0] == '/')
            out.emplace_back(vi.pvip.vip_path);
    }
    return out;
}

@interface MCAgentWorktree ()
@property(nonatomic, readwrite, copy) NSString *path, *branch, *head, *agentId, *label, *transcript;
@property(nonatomic, readwrite) BOOL running, dirty;
@property(nonatomic, readwrite) NSInteger ahead;
@end
@implementation MCAgentWorktree
- (NSString *)badge {
    return NS(AgentView::worktreeBadge((int)self.ahead, self.dirty));
}
@end

@interface MCWorktreeChange ()
@property(nonatomic, readwrite) unichar status;
@property(nonatomic, readwrite, copy) NSString *path, *from;
@end
@implementation MCWorktreeChange
@end

@implementation MCAgentTask
@end

// What git said about one worktree.
struct WorktreeState {
    int ahead = -1;
    bool dirty = false;
};

// ------------------------------------------------------------------ model
@interface MCAgentModel ()
@property(nonatomic, readwrite) BOOL loaded, projectsMissing, worktreesLoaded;
@property(nonatomic, readwrite, copy) NSArray<MCAgentWork *> *sessions;
@property(nonatomic, readwrite) NSUInteger sessionCount, generation;
@property(nonatomic, readwrite, copy) NSArray<NSString *> *scratchpads;
@property(nonatomic, readwrite, copy) NSArray<MCAgentWorktree *> *worktrees;
@property(nonatomic, readwrite, copy) NSString *mainBranch;
@property(nonatomic, readwrite, copy) NSString *projectsDir, *tmpRoot, *antigravityDir;
@property(nonatomic, readwrite) BOOL antigravityMissing;
@property(nonatomic, readwrite, copy) NSArray<MCAgentTask *> *tasks;
@property(nonatomic, readwrite, copy) NSArray<MCAgentFolderGroup *> *folderGroups;
- (void)eventsArrived;
@end

static void MCAgentFSCallback(ConstFSEventStreamRef stream, void *info, size_t n, void *paths,
                              const FSEventStreamEventFlags flags[],
                              const FSEventStreamEventId ids[]) {
    (void)stream; (void)n; (void)paths; (void)flags; (void)ids;
    MCAgentModel *model = (__bridge MCAgentModel *)info;
    [model eventsArrived];
}

@implementation MCAgentModel {
    dispatch_queue_t _queue;      // the index
    dispatch_queue_t _gitQueue;   // git
    std::unique_ptr<AgentIndex::Index> _index;   // only on _queue
    // Antigravity's sessions (AntigravitySessions.h): its database lists
    // them, its brain folder holds their transcripts. Only on _queue.
    std::unique_ptr<AgentIndex::Index> _agyIndex;
    std::vector<AgentIndex::Worktree> _rawWorktrees;   // only on _queue
    std::string _mainRef;                              // only on _queue
    std::map<std::string, WorktreeState> _states;      // by real path, only on _queue
    std::string _signature;                            // only on _queue
    // The folder as the queue knows it: set on the queue, from copies made
    // on the main thread, so a folder change during a refresh never frees
    // a string the queue is reading.
    NSString *_queueFolder, *_queueRealFolder;         // only on _queue
    NSString *_queueAntigravityDir;                    // only on _queue
    id _settingsObserver;
    NSString *_realFolder;
    FSEventStreamRef _stream;
    NSArray<NSString *> *_watched;
    BOOL _refreshQueued, _gitQueued, _stopped;
    NSUInteger _folderGeneration;   // drops results for a folder no longer shown
    NSDictionary<NSString *, MCAgentWork *> *_byTranscript;
    // The agents in the window's terminals (main thread): what the last
    // look found, its signature, and the terminals by id.
    NSTimer *_terminalTimer;
    NSString *_terminalSig;
    NSMapTable<NSNumber *, TerminalView *> *_terminalByID;
    NSArray<MCAgentRunning *> *_allRunning;
    // Session ids found from their processes, kept for the window's life
    // (only on _queue).
    std::set<std::string> _pins;
}

+ (NSString *)defaultProjectsDir {
    NSString *env = MCEnvironment()[@"MUTIBLE_CLAUDE_PROJECTS"];
    if (env.length) return env.stringByExpandingTildeInPath;
    return [NSHomeDirectory() stringByAppendingPathComponent:@".claude/projects"];
}

+ (NSString *)defaultAntigravityDir {
    NSString *env = MCEnvironment()[@"MUTIBLE_ANTIGRAVITY_DIR"];
    if (env.length) return env.stringByExpandingTildeInPath;
    return NS(AntigravitySessions::cliDir(
        [AppSettings shared].settings.antigravityHome(U8(NSHomeDirectory()))));
}

+ (NSString *)defaultTmpRoot {
    NSString *env = MCEnvironment()[@"MUTIBLE_CLAUDE_TMP"];
    if (env.length) return env.stringByExpandingTildeInPath;
    return [NSString stringWithFormat:@"/private/tmp/claude-%u", getuid()];
}

- (instancetype)initWithFolder:(NSString *)folder {
    return [self initWithFolder:folder everyFolder:NO];
}

- (instancetype)initEveryFolder {
    return [self initWithFolder:NSHomeDirectory() everyFolder:YES];
}

// A session older than this is read only to its first prompt on the
// dashboard (AgentIndex::Options::recentSeconds).
static const double kDashboardRecentSeconds = 2 * 86400;

- (instancetype)initWithFolder:(NSString *)folder everyFolder:(BOOL)every {
    if ((self = [super init])) {
        _everyFolder = every;
        _folderGroups = @[];
        _queue = dispatch_queue_create("mutible.agents", DISPATCH_QUEUE_SERIAL);
        _gitQueue = dispatch_queue_create("mutible.agents.git", DISPATCH_QUEUE_SERIAL);
        _projectsDir = [MCAgentModel defaultProjectsDir];
        _tmpRoot = [MCAgentModel defaultTmpRoot];
        _sessions = @[];
        _scratchpads = @[];
        _worktrees = @[];
        _tasks = @[];
        _allRunning = @[];
        _pinnedSessions = [NSSet set];
        _terminalByID = [NSMapTable strongToWeakObjectsMapTable];
        AgentIndex::Options opt;
        opt.projectsDir = U8(_projectsDir);
        opt.tmpRoot = U8(_tmpRoot);
        opt.everyFolder = every;
        opt.recentSeconds = every ? kDashboardRecentSeconds : 0;
        _index.reset(new AgentIndex::Index(AgentTranscript::posixFs(), opt));
        _antigravityDir = [MCAgentModel defaultAntigravityDir];
        _queueAntigravityDir = [_antigravityDir copy];
        [self makeAntigravityIndex];
        // agent.antigravity-home changed: its sessions are read from the new
        // folder from then on.
        __weak MCAgentModel *weakSelf = self;
        _settingsObserver = [NSNotificationCenter.defaultCenter
            addObserverForName:MCSettingsDidChangeNotification object:nil queue:nil
                    usingBlock:^(NSNotification *n) {
                        (void)n;
                        [weakSelf antigravityDirMayHaveChanged];
                    }];
        self.folder = folder;
        // Agents started (or ended) in the window's terminals: a look every
        // 2 s, a refresh when what runs there changed.
        _terminalTimer = [NSTimer timerWithTimeInterval:2.0 repeats:YES block:^(NSTimer *t) {
            (void)t;
            [weakSelf terminalsMayHaveChanged];
        }];
        _terminalTimer.tolerance = 0.5;
        [NSRunLoop.mainRunLoop addTimer:_terminalTimer forMode:NSRunLoopCommonModes];
    }
    return self;
}

// ------------------------------------------------- the window's terminals
// On the main thread: the agents running in the window's terminals, as the
// queue wants them (their sessions found there), and the terminals by id.
- (std::vector<AgentView::RunningAgent>)lookAtTerminals:(NSString **)signature {
    std::vector<AgentView::RunningAgent> out;
    NSMutableString *sig = [NSMutableString string];
    [_terminalByID removeAllObjects];
    NSArray<TerminalView *> *terms = self.terminals ? self.terminals() : @[];
    for (TerminalView *t in terms) {
        AgentHarness::Kind kind;
        if (t.runsAntigravity) kind = AgentHarness::Kind::Antigravity;
        else if (t.runsClaudeCode) kind = AgentHarness::Kind::ClaudeCode;
        else continue;
        AgentView::RunningAgent r;
        r.terminal = t.terminalID;
        r.pid = (int)t.foregroundPid;
        r.agent = AgentHarness::info(kind).name;
        r.title = U8(t.title ?: @"");
        [_terminalByID setObject:t forKey:@(t.terminalID)];
        [sig appendFormat:@"%lld:%d:%s:%@\n", r.terminal, r.pid, r.agent.c_str(), t.title ?: @""];
        out.push_back(std::move(r));
    }
    if (signature) *signature = sig;
    return out;
}

- (void)terminalsMayHaveChanged {
    if (_stopped || !self.terminals) return;
    NSString *sig = nil;
    [self lookAtTerminals:&sig];
    if ([sig isEqualToString:_terminalSig ?: @""]) return;
    [self refresh];
}

- (NSArray<MCAgentRunning *> *)running {
    // A pending task's terminal has the task's row.
    NSMutableSet<NSNumber *> *taskTerms = [NSMutableSet set];
    for (MCAgentTask *t in [self pendingTasks])
        if (t.terminal) [taskTerms addObject:@(t.terminal.terminalID)];
    NSMutableArray<MCAgentRunning *> *out = [NSMutableArray array];
    for (MCAgentRunning *r in _allRunning)
        if (![taskTerms containsObject:@(r.terminalID)]) [out addObject:r];
    return out;
}

// On _queue (or in init): the index of Antigravity's sessions, from
// _queueAntigravityDir.
- (void)makeAntigravityIndex {
    AgentIndex::Options agy;
    agy.catalog = AntigravitySessions::catalogReader(U8(_queueAntigravityDir));
    agy.everyFolder = _everyFolder;
    agy.recentSeconds = _everyFolder ? kDashboardRecentSeconds : 0;
    _agyIndex.reset(new AgentIndex::Index(AgentTranscript::posixFs(), agy,
                                          AgentTranscript::antigravity()));
}

- (void)antigravityDirMayHaveChanged {
    if (_stopped) return;
    NSString *dir = [MCAgentModel defaultAntigravityDir];
    if ([dir isEqualToString:_antigravityDir]) return;
    self.antigravityDir = dir;
    NSString *dirCopy = [dir copy];
    const bool index = AgentView::indexesFolder(U8(_realFolder), U8(RealPath(NSHomeDirectory())));
    const std::string real = U8(_realFolder);
    dispatch_async(_queue, ^{
        self->_queueAntigravityDir = dirCopy;
        [self makeAntigravityIndex];
        if (!self->_everyFolder) self->_agyIndex->setFolder(index ? real : std::string());
        self->_signature.clear();
    });
    [self startStream];
    [self refreshNow];
}

- (void)dealloc {
    [_terminalTimer invalidate];
    if (_settingsObserver) [NSNotificationCenter.defaultCenter removeObserver:_settingsObserver];
    [self stopStream];
}

- (void)stop {
    _stopped = YES;
    [_terminalTimer invalidate];
    _terminalTimer = nil;
    [self stopStream];
}

- (void)setFolder:(NSString *)folder {
    _folder = [folder copy];
    _realFolder = RealPath(folder);
    _folderGeneration++;
    _loaded = NO;
    _worktreesLoaded = NO;
    _sessions = @[];
    _byTranscript = @{};
    _worktrees = @[];
    _scratchpads = @[];
    _mainBranch = nil;
    _tasks = @[];
    std::string real = U8(_realFolder);
    NSString *folderCopy = [_folder copy], *realCopy = [_realFolder copy];
    // Not / or the home folder: every session on the Mac is inside those.
    const bool index = AgentView::indexesFolder(real, U8(RealPath(NSHomeDirectory())));
    dispatch_async(_queue, ^{
        self->_queueFolder = folderCopy;
        self->_queueRealFolder = realCopy;
        if (!self->_everyFolder) {   // the dashboard's indexes take every folder
            self->_index->setFolder(index ? real : std::string());
            self->_agyIndex->setFolder(index ? real : std::string());
        }
        self->_rawWorktrees.clear();
        self->_states.clear();
        self->_mainRef.clear();
        self->_signature.clear();
    });
    [self startStream];
    _refreshQueued = NO;
    _gitQueued = NO;
    [self refreshNow];
    [self refreshWorktrees];
}

// ------------------------------------------------------------- FSEvents
// The transcripts folder and the scratchpads' folder; one that is not there
// yet is watched through the nearest folder above it that is, so its
// creation is seen (and the stream is made again then).
- (NSArray<NSString *> *)pathsToWatch {
    NSMutableArray<NSString *> *out = [NSMutableArray array];
    NSFileManager *fm = NSFileManager.defaultManager;
    for (NSString *want in @[self.projectsDir ?: @"", self.tmpRoot ?: @""]) {
        NSString *p = want;
        while (p.length > 1 && ![fm fileExistsAtPath:p]) p = p.stringByDeletingLastPathComponent;
        if (p.length > 1 && ![out containsObject:p]) [out addObject:p];
    }
    // Antigravity's folder, or the one above it (agent.antigravity-home,
    // ~/.gemini) while agy has made none yet; never further up, where a Mac
    // without agy would have the whole home folder watched.
    NSString *agy = self.antigravityDir ?: @"";
    for (NSString *p in @[agy, agy.stringByDeletingLastPathComponent]) {
        if (p.length > 1 && [fm fileExistsAtPath:p]) {
            if (![out containsObject:p]) [out addObject:p];
            break;
        }
    }
    return out;
}

- (void)startStream {
    if (_stopped) return;
    NSArray<NSString *> *paths = [self pathsToWatch];
    if (_stream && [paths isEqualToArray:_watched]) return;
    [self stopStream];
    _watched = paths;
    if (!paths.count) return;
    FSEventStreamContext ctx = {0, (__bridge void *)self, NULL, NULL, NULL};
    _stream = FSEventStreamCreate(NULL, &MCAgentFSCallback, &ctx, (__bridge CFArrayRef)paths,
                                  kFSEventStreamEventIdSinceNow, 0.3,
                                  kFSEventStreamCreateFlagWatchRoot |
                                      kFSEventStreamCreateFlagNoDefer);
    if (!_stream) return;
    FSEventStreamSetDispatchQueue(_stream, dispatch_get_main_queue());
    FSEventStreamStart(_stream);
}

- (void)stopStream {
    if (!_stream) return;
    FSEventStreamStop(_stream);
    FSEventStreamInvalidate(_stream);
    FSEventStreamRelease(_stream);
    _stream = NULL;
    _watched = nil;
}

- (void)eventsArrived {
    [self refresh];
}

// ------------------------------------------------------------- refreshing
- (void)refresh {
    if (_stopped || _refreshQueued) return;
    _refreshQueued = YES;
    __weak MCAgentModel *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.2 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        MCAgentModel *s = weakSelf;
        if (!s) return;
        s->_refreshQueued = NO;
        [s refreshNow];
    });
}

- (void)refreshNow {
    if (_stopped) return;
    const NSUInteger gen = _folderGeneration;
    NSString *projects = self.projectsDir;
    NSString *sig = nil;
    auto running = std::make_shared<std::vector<AgentView::RunningAgent>>([self lookAtTerminals:&sig]);
    _terminalSig = sig;
    __weak MCAgentModel *weakSelf = self;
    dispatch_async(_queue, ^{
        MCAgentModel *s = weakSelf;
        if (!s) return;
        [s refreshOnQueueForGeneration:gen projects:projects force:NO running:*running];
    });
}

// On _queue: each running agent's sessions, from its process, and the pins.
- (void)findSessionsOf:(std::vector<AgentView::RunningAgent> &)running projects:(NSString *)projects {
    const std::string agyName = AgentHarness::info(AgentHarness::Kind::Antigravity).name;
    std::string cliReal;
    for (AgentView::RunningAgent &r : running) {
        if (r.pid <= 0) continue;
        if (r.agent == agyName) {
            if (cliReal.empty()) cliReal = U8(RealPath(_queueAntigravityDir));
            r.sessions = AntigravitySessions::conversationsInOpenFiles(OpenFilesOf(r.pid), cliReal);
        } else {
            const std::string file = AgentIndex::claudeSessionFile(U8(projects), r.pid);
            NSData *d = [NSData dataWithContentsOfFile:@(file.c_str())];
            if (d.length && d.length < 256 * 1024) {
                const std::string id = AgentIndex::claudeSessionOfProcess(
                    std::string((const char *)d.bytes, d.length), r.pid);
                if (!id.empty()) r.sessions.push_back(id);
            }
        }
        for (const std::string &id : r.sessions) _pins.insert(id);
    }
    _index->setPinned(_pins);
    _agyIndex->setPinned(_pins);
}

// On _queue: reads what changed and, when anything shown changed, copies the
// rows and publishes them.
- (void)refreshOnQueueForGeneration:(NSUInteger)gen
                           projects:(NSString *)projects
                              force:(BOOL)force
                            running:(std::vector<AgentView::RunningAgent>)running {
    [self findSessionsOf:running projects:projects];
    struct stat st;
    const BOOL missing = stat(projects.fileSystemRepresentation, &st) != 0;
    const BOOL agyMissing = stat(_queueAntigravityDir.fileSystemRepresentation, &st) != 0;
    _index->refresh();
    _agyIndex->refresh();
    const double now = [NSDate date].timeIntervalSince1970;

    // The rows, nested: each row's subagents follow it at depth + 1;
    // Claude Code's and Antigravity's together, newest first.
    std::vector<AgentIndex::Index::Row> agyRows = _agyIndex->rows();
    std::set<const AgentIndex::Session *> fromAgy;
    for (const AgentIndex::Index::Row &r : agyRows) fromAgy.insert(r.session);
    std::vector<AgentIndex::Index::Row> rows = AgentIndex::mergeRows(_index->rows(), agyRows);
    NSMutableArray<MCAgentWork *> *top = [NSMutableArray array];
    NSMutableDictionary<NSString *, MCAgentWork *> *by = [NSMutableDictionary dictionary];
    std::string sig = std::string(missing ? "M" : "P") + (agyMissing ? "m" : "p");
    const std::string real = U8(_queueRealFolder), home = U8(NSHomeDirectory());
    for (const AgentIndex::Index::Row &r : rows) {
        const AgentIndex::Session &x = *r.session;
        MCAgentWork *s = [MCAgentWork new];
        s.transcript = NS(x.transcript);
        s.sessionId = NS(x.sessionId);
        s.agentId = NSOrNil(x.agentId);
        s.parent = NSOrNil(x.parent);
        s.name = x.description.empty() ? @"(no prompt)" : NS(x.description);
        s.title = NSOrNil(x.title);
        s.agentType = NSOrNil(x.agentType);
        s.cwd = NSOrNil(x.cwd);
        s.gitBranch = NSOrNil(x.gitBranch);
        s.worktreePath = NSOrNil(x.worktreePath);
        s.worktreeBranch = NSOrNil(x.worktreeBranch);
        s.scratchpad = NSOrNil(x.scratchpad);
        NSMutableArray *versions = [NSMutableArray array];
        for (const std::string &v : x.versions) [versions addObject:NS(v)];
        s.versions = versions;
        s.started = x.started;
        s.lastActivity = x.lastActivity;
        s.written = x.written;
        s.finished = x.finished;
        s.hasMeta = x.hasMeta;
        s.summaryOnly = x.summaryOnly;
        s.badLines = x.badLines;
        s.filesTouched = x.filesTouched();
        s.bashCommands = x.bashCommands;
        s.depth = r.depth;
        s.agent = fromAgy.count(r.session)
                      ? @(AgentHarness::info(AgentHarness::Kind::Antigravity).name) : nil;
        // The terminal it runs in, when its process said so.
        for (const AgentView::RunningAgent &ra : running)
            if (std::find(ra.sessions.begin(), ra.sessions.end(),
                          x.agentId.empty() ? x.sessionId : x.agentId) != ra.sessions.end()) {
                s.terminalID = (NSInteger)ra.terminal;
                sig += "t" + std::to_string(ra.terminal);
            }
        NSMutableArray<MCAgentFileGroup *> *groups = [NSMutableArray array];
        for (const AgentView::FileGroup &g : AgentView::groupFiles(x.files)) {
            MCAgentFileGroup *fg = [MCAgentFileGroup new];
            fg.place = (NSInteger)g.place;
            fg.title = @(AgentIndex::placeName(g.place));
            fg.transcript = s.transcript;
            NSMutableArray<MCAgentFile *> *files = [NSMutableArray array];
            for (size_t i : g.files) {
                const AgentIndex::FileTouch &t = x.files[i];
                MCAgentFile *f = [MCAgentFile new];
                f.path = NS(t.path);
                f.place = (NSInteger)t.place;
                f.writes = t.writes;
                f.edits = t.edits;
                f.failed = t.failed;
                f.exists = stat(t.path.c_str(), &st) == 0;
                f.transcript = s.transcript;
                // On the dashboard, from the session's own folder.
                f.folderText = NS(AgentView::folderText(
                    t.path, t.place, _everyFolder ? AgentIndex::projectFolder(x.cwd, x.worktreePath) : real,
                    x.worktreePath, x.scratchpad, home));
                [files addObject:f];
                sig += f.exists ? '1' : '0';
            }
            fg.files = files;
            [groups addObject:fg];
        }
        s.groups = groups;
        sig += x.transcript + '|' + std::to_string(x.lastActivity) + '|' +
               std::to_string(x.written) + '|' + std::to_string(x.files.size()) + '|' +
               std::to_string(x.bashCommands) + '|' + (x.finished ? "f" : "") +
               (x.summaryOnly ? "h" : "") + x.description + x.scratchpad + '\n';

        if (r.depth == 0) [top addObject:s];
        by[s.transcript] = s;
    }
    // Subagents: rows are each session followed by its own, so a row's
    // parent is the nearest row above it one level up.
    {
        std::vector<MCAgentWork *> chain;
        NSMutableDictionary<NSString *, NSMutableArray<MCAgentWork *> *> *children =
            [NSMutableDictionary dictionary];
        for (const AgentIndex::Index::Row &r : rows) {
            MCAgentWork *s = by[NS(r.session->transcript)];
            if (!s) continue;
            chain.resize((size_t)r.depth);
            if (r.depth > 0 && chain.size() == (size_t)r.depth && chain.back()) {
                NSString *key = chain.back().transcript;
                if (!children[key]) children[key] = [NSMutableArray array];
                [children[key] addObject:s];
            }
            chain.push_back(s);
        }
        for (NSString *key in children) by[key].subagents = children[key];
        for (MCAgentWork *s in by.allValues)
            if (!s.subagents) s.subagents = @[];
    }

    // Agents in the window's terminals with no row: rows from the process.
    std::set<std::string> listed;
    for (const AgentIndex::Index::Row &r : rows) {
        listed.insert(r.session->sessionId);
        if (!r.session->agentId.empty()) listed.insert(r.session->agentId);
    }
    NSMutableArray<MCAgentRunning *> *runningRows = [NSMutableArray array];
    for (size_t i : AgentView::unlisted(running, listed)) {
        const AgentView::RunningAgent &ra = running[i];
        MCAgentRunning *x = [MCAgentRunning new];
        x.agent = NS(ra.agent);
        x.name = NS(AgentView::runningName(ra.title, ra.agent));
        x.terminalID = (NSInteger)ra.terminal;
        x.pid = ra.pid;
        [runningRows addObject:x];
        sig += "R" + std::to_string(ra.terminal) + ra.agent + U8(x.name) + '\n';
    }
    NSMutableSet<NSString *> *pinned = [NSMutableSet set];
    for (const std::string &id : _pins) [pinned addObject:NS(id)];

    // The dashboard: the top-level sessions by folder, newest first.
    NSMutableArray<MCAgentFolderGroup *> *folderGroups = [NSMutableArray array];
    if (_everyFolder) {
        std::vector<AgentView::DashboardSession> list;
        for (MCAgentWork *w in top) {
            AgentView::DashboardSession d;
            d.cwd = U8(w.cwd ?: @"");
            d.worktree = U8(w.worktreePath ?: @"");
            d.lastActivity = MAX(w.lastActivity, w.written);
            list.push_back(d);
        }
        for (const AgentView::FolderGroup &g : AgentView::groupByFolder(list)) {
            MCAgentFolderGroup *fg = [MCAgentFolderGroup new];
            fg.folder = NS(g.folder);
            fg.title = NS(AgentView::folderTitle(g.folder, home));
            NSMutableArray<MCAgentWork *> *members = [NSMutableArray array];
            for (size_t i : g.sessions) [members addObject:top[i]];
            fg.sessions = members;
            [folderGroups addObject:fg];
        }
    }

    NSMutableArray<NSString *> *pads = [NSMutableArray array];
    for (const std::string &p : _index->scratchpads()) [pads addObject:NS(p)];
    NSArray<MCAgentWorktree *> *worktrees = [self labelledWorktreesAt:now];

    if (!force && sig == _signature) return;
    _signature = sig;
    NSArray<MCAgentWork *> *published = [top copy];
    NSDictionary *byCopy = [by copy];
    __weak MCAgentModel *weakSelf = self;
    dispatch_async(dispatch_get_main_queue(), ^{
        MCAgentModel *s = weakSelf;
        if (!s || s->_stopped || gen != s->_folderGeneration) return;
        const BOOL wasMissing = s.projectsMissing, agyWasMissing = s.antigravityMissing;
        s.projectsMissing = missing;
        s.antigravityMissing = agyMissing;
        s.sessions = published;
        s->_byTranscript = byCopy;
        for (MCAgentWork *w in byCopy.allValues)
            if (w.terminalID) w.terminal = [s->_terminalByID objectForKey:@(w.terminalID)];
        for (MCAgentRunning *x in runningRows) x.terminal = [s->_terminalByID objectForKey:@(x.terminalID)];
        s->_allRunning = runningRows;
        s->_pinnedSessions = pinned;
        s.folderGroups = folderGroups;
        s.sessionCount = byCopy.count;
        s.scratchpads = pads;
        s.loaded = YES;
        if (s.worktreesLoaded) s.worktrees = worktrees;
        s.generation++;
        if (wasMissing != missing || agyWasMissing != agyMissing) [s startStream];   // it came or went
        [NSNotificationCenter.defaultCenter postNotificationName:MCAgentModelDidChangeNotification
                                                          object:s];
        if (s.worktreesLoaded)
            [NSNotificationCenter.defaultCenter
                postNotificationName:MCAgentModelWorktreesDidChangeNotification object:s];
    });
}

// On _queue: git's worktrees under the folder, named from the index, in the
// window's spelling of the folder.
- (NSArray<MCAgentWorktree *> *)labelledWorktreesAt:(double)now {
    NSMutableArray<MCAgentWorktree *> *out = [NSMutableArray array];
    if (_rawWorktrees.empty()) return out;
    std::string real = U8(_queueRealFolder);
    NSString *folder = _queueFolder ?: @"";
    for (const AgentIndex::Worktree &w :
         AgentIndex::worktreesUnder(_rawWorktrees, real, _index.get(), now)) {
        MCAgentWorktree *t = [MCAgentWorktree new];
        NSString *path = NS(w.path);
        NSString *realFolder = _queueRealFolder ?: @"";
        if (realFolder.length && [path hasPrefix:[realFolder stringByAppendingString:@"/"]])
            path = [folder stringByAppendingString:[path substringFromIndex:realFolder.length]];
        t.path = path;
        t.branch = NSOrNil(w.branch);
        t.head = NSOrNil(w.head);
        t.agentId = NSOrNil(w.agentId);
        t.label = w.description.empty() ? path.lastPathComponent : NS(w.description);
        t.transcript = NSOrNil(w.transcript);
        t.running = w.running;
        auto st = _states.find(w.path);
        t.ahead = st == _states.end() ? -1 : st->second.ahead;
        t.dirty = st != _states.end() && st->second.dirty;
        [out addObject:t];
    }
    return out;
}

- (void)refreshWorktrees {
    if (_stopped || _gitQueued) return;
    _gitQueued = YES;
    __weak MCAgentModel *weakSelf = self;
    // The first time at once; later ones gathered over two seconds (agents
    // write into their worktrees all the time).
    const double delay = self.worktreesLoaded ? 2.0 : 0.0;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(delay * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        MCAgentModel *s = weakSelf;
        if (!s) return;
        s->_gitQueued = NO;
        [s runWorktreeGit];
    });
}

- (void)runWorktreeGit {
    if (_stopped || !self.folder.length || _everyFolder) return;   // the dashboard: no folder's worktrees
    const NSUInteger gen = _folderGeneration;
    NSString *folder = self.folder;
    std::string real = U8(_realFolder);
    __weak MCAgentModel *weakSelf = self;
    dispatch_async(_gitQueue, ^{
        std::vector<AgentIndex::Worktree> all;
        std::map<std::string, WorktreeState> states;
        std::string mainRef;
        if (MCGitExecutable()) {
            MCGitResult *list = MCGitRunSync(folder, @[@"worktree", @"list", @"--porcelain"]);
            if (list.ok) {
                std::string out((const char *)list.output.bytes, list.output.length);
                all = AgentIndex::parseWorktreeList(out);
                mainRef = AgentView::mainRef(all);
            }
            for (const AgentIndex::Worktree &w : all) {
                if (w.main || w.bare || w.prunable || !AgentIndex::isInside(w.path, real) ||
                    w.path == real)
                    continue;
                WorktreeState st;
                NSString *wpath = NS(w.path);
                if (!mainRef.empty() && !w.head.empty()) {
                    MCGitResult *r = MCGitRunSync(
                        folder, @[@"rev-list", @"--count",
                                  [NSString stringWithFormat:@"%@..%@", NS(mainRef), NS(w.head)],
                                  @"--"]);
                    if (r.ok) {
                        NSString *n = [[NSString alloc] initWithData:r.output
                                                            encoding:NSUTF8StringEncoding];
                        st.ahead = n.intValue;
                    }
                }
                MCGitResult *status =
                    MCGitRunSync(wpath, @[@"status", @"--porcelain", @"--untracked-files=normal"]);
                st.dirty = status.ok && status.output.length > 0;
                states[w.path] = st;
            }
        }
        MCAgentModel *s = weakSelf;
        if (!s) return;
        dispatch_async(s->_queue, ^{
            MCAgentModel *m = weakSelf;
            if (!m) return;
            m->_rawWorktrees = all;
            m->_states = states;
            m->_mainRef = mainRef;
            NSArray<MCAgentWorktree *> *wts =
                [m labelledWorktreesAt:[NSDate date].timeIntervalSince1970];
            NSString *mainBranch = NSOrNil(mainRef);
            dispatch_async(dispatch_get_main_queue(), ^{
                MCAgentModel *mm = weakSelf;
                if (!mm || mm->_stopped || gen != mm->_folderGeneration) return;
                mm.worktrees = wts;
                mm.mainBranch = mainBranch;
                mm.worktreesLoaded = YES;
                mm.generation++;
                [NSNotificationCenter.defaultCenter
                    postNotificationName:MCAgentModelWorktreesDidChangeNotification
                                  object:mm];
            });
        });
    });
}

// ------------------------------------------------------------- lookups
- (MCAgentWork *)sessionForTranscript:(NSString *)transcript {
    return transcript ? _byTranscript[transcript] : nil;
}

- (void)addTask:(MCAgentTask *)task {
    if (!task.path.length) return;
    self.tasks = [@[task] arrayByAddingObjectsFromArray:self.tasks ?: @[]];
    self.generation++;
    [NSNotificationCenter.defaultCenter postNotificationName:MCAgentModelDidChangeNotification
                                                      object:self];
    [self refreshWorktrees];
}

- (NSArray<MCAgentTask *> *)pendingTasks {
    NSMutableArray<MCAgentTask *> *out = [NSMutableArray array];
    for (MCAgentTask *t in self.tasks) {
        NSString *real = RealPath(t.path);
        BOOL found = NO;
        for (MCAgentWork *s in self.sessions) {
            NSString *wt = s.worktreePath.length ? RealPath(s.worktreePath) : @"";
            NSString *cwd = s.cwd.length ? RealPath(s.cwd) : @"";
            if (AgentView::taskMatches(U8(real), U8(t.prompt), t.started, U8(wt), U8(cwd),
                                       U8(s.name), s.started)) {
                found = YES;
                break;
            }
        }
        if (!found) [out addObject:t];
    }
    return out;
}

- (MCAgentWorktree *)worktreeAtPath:(NSString *)path {
    if (!path.length) return nil;
    NSString *p = path.stringByStandardizingPath;
    for (MCAgentWorktree *w in self.worktrees)
        if ([w.path isEqualToString:p]) return w;
    NSString *real = RealPath(p);
    for (MCAgentWorktree *w in self.worktrees)
        if ([RealPath(w.path) isEqualToString:real]) return w;
    return nil;
}

- (NSArray<NSString *> *)worktreeRoots {
    NSMutableArray<NSString *> *out = [NSMutableArray array];
    for (MCAgentWorktree *w in self.worktrees) [out addObject:w.path];
    // Before git has answered (or outside a repository), the folders Claude
    // Code makes for worktrees are worktrees all the same.
    NSString *dir = [self.folder stringByAppendingPathComponent:@".claude/worktrees"];
    for (NSString *name in [NSFileManager.defaultManager contentsOfDirectoryAtPath:dir error:nil]) {
        if ([name hasPrefix:@"."]) continue;
        NSString *p = [dir stringByAppendingPathComponent:name];
        BOOL isDir = NO;
        if ([NSFileManager.defaultManager fileExistsAtPath:p isDirectory:&isDir] && isDir &&
            ![out containsObject:p])
            [out addObject:p];
    }
    for (NSString *p in self.scratchpads)
        if (![out containsObject:p]) [out addObject:p];
    return out;
}

// ------------------------------------------------------- compare with main
- (void)changesInWorktree:(MCAgentWorktree *)worktree
               completion:(void (^)(NSArray<MCWorktreeChange *> *, NSString *))done {
    NSString *main = self.mainBranch;
    NSString *path = worktree.path;
    if (!main.length || !path.length) {
        done(@[], @"There is no main branch to compare with.");
        return;
    }
    dispatch_async(_gitQueue, ^{
        NSString *error = nil;
        std::vector<AgentView::Change> changes;
        MCGitResult *base = MCGitRunSync(path, @[@"merge-base", main, @"HEAD"]);
        NSString *baseRef = base.ok
            ? [[[NSString alloc] initWithData:base.output encoding:NSUTF8StringEncoding]
                  stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet]
            : main;
        MCGitResult *diff = MCGitRunSync(
            path, @[@"-c", @"core.quotePath=false", @"diff", @"--name-status", @"-z", @"-M",
                    @"--no-ext-diff", baseRef ?: main, @"--"]);
        MCGitResult *untracked =
            MCGitRunSync(path, @[@"ls-files", @"--others", @"--exclude-standard", @"-z"]);
        if (!diff.ok) {
            error = diff.errorText.length ? diff.errorText : @"git diff failed.";
        } else {
            std::string ns((const char *)diff.output.bytes, diff.output.length);
            std::string un = untracked.ok
                ? std::string((const char *)untracked.output.bytes, untracked.output.length)
                : std::string();
            changes = AgentView::parseChanges(ns, un);
        }
        NSMutableArray<MCWorktreeChange *> *out = [NSMutableArray array];
        for (const AgentView::Change &c : changes) {
            MCWorktreeChange *x = [MCWorktreeChange new];
            x.status = (unichar)c.status;
            x.path = NS(c.path);
            x.from = NSOrNil(c.from);
            [out addObject:x];
        }
        dispatch_async(dispatch_get_main_queue(), ^{ done(out, error); });
    });
}

static NSString *TextOf(NSData *data) {
    if (!data) return @"";
    if (memchr(data.bytes, 0, MIN(data.length, (NSUInteger)8192)))
        return @"(a binary file)";
    return [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding]
        ?: [[NSString alloc] initWithData:data encoding:NSISOLatin1StringEncoding] ?: @"";
}

- (void)comparisonForChange:(MCWorktreeChange *)change
                 inWorktree:(MCAgentWorktree *)worktree
                 completion:(void (^)(MCComparison *))done {
    NSString *main = self.mainBranch ?: @"main";
    NSString *wt = worktree.path;
    NSString *label = worktree.label ?: wt.lastPathComponent;
    NSString *branch = worktree.branch ?: wt.lastPathComponent;
    dispatch_async(_gitQueue, ^{
        NSString *oldPath = change.from ?: change.path;
        NSString *left = @"", *right = @"";
        // The list is the worktree against where its branch left main, so
        // the left pane is main there too: main's later work is not the
        // agent's, and would show as the agent taking it out.
        MCGitResult *mergeBase = MCGitRunSync(wt, @[@"merge-base", main, @"HEAD"]);
        std::string baseOut = mergeBase.ok
            ? std::string((const char *)mergeBase.output.bytes, mergeBase.output.length)
            : std::string();
        const AgentView::CompareBase base = AgentView::compareBase(U8(main), baseOut);
        NSString *baseRef = NS(base.ref), *baseLabel = NS(base.label);
        BOOL onMain = change.status != 'A' && change.status != '?';
        if (onMain) {
            MCGitResult *show = MCGitRunSync(
                wt, @[@"show", [NSString stringWithFormat:@"%@:%@", baseRef, oldPath]]);
            if (show.ok) left = TextOf(show.output);
            else onMain = NO;
        }
        NSString *file = [wt stringByAppendingPathComponent:change.path];
        BOOL onDisk = change.status != 'D' &&
                      [NSFileManager.defaultManager fileExistsAtPath:file];
        if (onDisk) right = TextOf([NSData dataWithContentsOfFile:file]);
        MCComparison *c = [MCComparison new];
        c.title = [NSString stringWithFormat:@"%@ (%@ vs %@)", change.path.lastPathComponent,
                   label.length > 40 ? [[label substringToIndex:40] stringByAppendingString:@"…"]
                                     : label,
                   main];
        c.leftLabel = onMain ? [NSString stringWithFormat:@"%@: %@", baseLabel, oldPath]
                             : [NSString stringWithFormat:@"%@: (not there)", baseLabel];
        c.rightLabel = onDisk ? [NSString stringWithFormat:@"%@: %@", branch, change.path]
                              : [NSString stringWithFormat:@"%@: (deleted)", branch];
        c.leftText = left;
        c.rightText = right;
        c.path = onDisk ? file : nil;
        [c prepare];   // lined up here, not on the main thread
        dispatch_async(dispatch_get_main_queue(), ^{ done(c); });
    });
}

@end
