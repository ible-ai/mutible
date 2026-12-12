// LspSharedServer.mm — Objective-C++. See LspSharedServer.h.
#import "LspSharedServer.h"
#import "LspServer.h"

#include <time.h>

// Seconds on a steady clock, for Lsp::FrontFirst.
static double ShareNow(void) {
    return (double)clock_gettime_nsec_np(CLOCK_UPTIME_RAW) / 1e9;
}

void MCLspApplyEvents(MCLspServer *server, const MCLspEvents &ev) {
    Lsp::Client &c = server.client;
    c.onReady = ev.ready;
    c.onInitializeFailed = ev.initializeFailed;
    c.onDiagnostics = ev.diagnostics;
    c.onShowMessage = ev.showMessage;
    c.onApplyEdit = ev.applyEdit;
    c.onWatchersChanged = ev.watchersChanged;
    c.onInlayHintRefresh = ev.inlayHintRefresh;
    c.onSemanticTokensRefresh = ev.semanticTokensRefresh;
    c.onProgress = ev.progress;
    std::function<void(MCLspServer *)> exited = ev.exited;
    server.onExit = ^(MCLspServer *s) { if (exited) exited(s); };
}

// One window using the server.
@interface MCLspShareMember : NSObject {
@public
    MCLspEvents events;
}
@property(nonatomic, weak) id owner;
// Who it is, by address: a session leaving from its dealloc has a weak
// owner of nil already, and must still find itself.
@property(nonatomic, assign) const void *ownerKey;
@property(nonatomic, assign) int memberId;
@property(nonatomic, copy) NSString *root;   // resolved
@end
@implementation MCLspShareMember
@end

static NSMutableArray<MCLspSharedServer *> *Running(void) {
    static NSMutableArray<MCLspSharedServer *> *all;
    if (!all) all = [NSMutableArray array];
    return all;
}

@implementation MCLspSharedServer {
    NSMutableArray<MCLspShareMember *> *_members;
    const Lsp::ShareableServer *_rule;
    Lsp::FrontFirst _frontFirst;
    int _nextId;
    BOOL _closed;   // no more joining: it ended, or takes no second root
}

+ (instancetype)forServer:(MCLspServer *)server {
    if (!server) return nil;
    for (MCLspSharedServer *s in Running())
        if (s->_server == server) return s;
    return nil;
}

+ (instancetype)joinableWithKey:(NSString *)key root:(NSString *)root {
    if (!key.length) return nil;
    for (MCLspSharedServer *s in Running()) {
        if (![s.shareKey isEqualToString:key] || s->_closed) continue;
        // A second window on the same folder keeps a server of its own, as
        // before: the two may hold the same files, and one client has one
        // copy of a file.
        BOOL sameFolder = NO;
        for (MCLspShareMember *m in s->_members)
            if ([m.root isEqualToString:root]) sameFolder = YES;
        if (sameFolder) continue;
        MCLspServer *server = s.server;
        const Lsp::Client::State st = server.client.state();
        if (!server.running || server.stopping || st == Lsp::Client::State::Exited ||
            st == Lsp::Client::State::ShuttingDown)
            continue;
        // A ready server that takes no folders gets another root's files
        // only when it finds their projects itself (TypeScript).
        if (st == Lsp::Client::State::Ready && !server.client.takesWorkspaceFolders() &&
            !s->_rule->withoutFolders)
            continue;
        return s;
    }
    return nil;
}

+ (NSArray<MCLspSharedServer *> *)all { return [Running() copy]; }

- (instancetype)initWithKey:(NSString *)key server:(MCLspServer *)server
                       rule:(const Lsp::ShareableServer *)rule {
    if (!(self = [super init])) return nil;
    _shareKey = [key copy];
    _server = server;
    _rule = rule;
    _members = [NSMutableArray array];
    [Running() addObject:self];
    [self wire];
    return self;
}

// Every member, one whose session is on its way out (and leaves from its
// dealloc) included.
- (NSUInteger)memberCount { return _members.count; }

- (MCLspShareMember *)memberFor:(id)owner {
    const void *key = (__bridge const void *)owner;
    for (MCLspShareMember *m in _members)
        if (m.ownerKey == key) return m;
    return nil;
}

- (BOOL)hasMember:(id)member { return [self memberFor:member] != nil; }

- (void)addMember:(id)owner root:(NSString *)root events:(const MCLspEvents &)events {
    MCLspShareMember *m = [self memberFor:owner];
    const BOOL joining = m == nil;
    if (!m) {
        m = [MCLspShareMember new];
        m.owner = owner;
        m.ownerKey = (__bridge const void *)owner;
        m.memberId = ++_nextId;
        [_members addObject:m];
    }
    m->events = events;
    m.root = root ?: @"";
    if (!joining) return;
    [self tellMembersBut:m];
    // The first member's folder is the root it is initialized on; a later
    // one's is added (Client::addWorkspaceFolder: sent when the server
    // takes folders, before the window's documents).
    if (root.length) _server.client.addWorkspaceFolder(root.fileSystemRepresentation);
    if (_server.client.state() == Lsp::Client::State::Ready) {
        // Running already: ready for the window too, once it has set up.
        __weak MCLspSharedServer *weakSelf = self;
        __weak MCLspShareMember *weakMember = m;
        dispatch_async(dispatch_get_main_queue(), ^{
            MCLspShareMember *mm = weakMember;
            MCLspSharedServer *me = weakSelf;
            if (mm && me && [me->_members containsObject:mm] && mm->events.ready) mm->events.ready();
        });
    }
}

- (BOOL)removeMember:(id)owner {
    MCLspShareMember *m = [self memberFor:owner];
    if (m) {
        _frontFirst.forget(m.memberId);
        [_members removeObject:m];
        if (m.root.length && !_server.stopping)
            _server.client.removeWorkspaceFolder(m.root.fileSystemRepresentation);
        if (_members.count) [self tellMembersBut:m];
    }
    if (_members.count) return NO;
    // The last window left: the process goes.
    _closed = YES;
    [Running() removeObject:self];
    [_server stop];
    return YES;
}

// The windows still on it, but `changed`, hear that the count changed:
// the status line read "shared by 2 windows" after the other had left.
- (void)tellMembersBut:(MCLspShareMember *)changed {
    for (MCLspShareMember *m in [self live])
        if (m != changed && m->events.membersChanged) m->events.membersChanged();
}

- (BOOL)closed { return _closed; }

- (void)restartAll {
    _closed = YES;
    for (MCLspShareMember *m in [self live])
        if (m->events.restart) m->events.restart();
}

- (BOOL)uri:(const std::string &)uri heldByOtherThan:(id)owner {
    for (MCLspShareMember *m in _members)
        if (m.owner && m.ownerKey != (__bridge const void *)owner && m->events.holds && m->events.holds(uri)) return YES;
    return NO;
}

// ---- routing
- (NSArray<MCLspShareMember *> *)live {
    NSMutableArray *out = [NSMutableArray array];
    for (MCLspShareMember *m in _members)
        if (m.owner) [out addObject:m];
    return out;
}

// The members a message about `uri` is for (Lsp::membersForFile).
- (NSArray<MCLspShareMember *> *)membersForUri:(const std::string &)uri {
    NSArray<MCLspShareMember *> *live = [self live];
    std::vector<Lsp::ShareMember> views;
    char buf[PATH_MAX];
    std::string path = Lsp::pathFromUri(uri);
    if (!path.empty() && realpath(path.c_str(), buf)) path = buf;
    for (MCLspShareMember *m in live) {
        Lsp::ShareMember v;
        v.id = m.memberId;
        v.root = m.root.UTF8String ?: "";
        v.holds = m->events.holds && m->events.holds(uri);
        views.push_back(v);
    }
    NSMutableArray *out = [NSMutableArray array];
    for (int id : Lsp::membersForFile(path, views))
        for (MCLspShareMember *m in live)
            if (m.memberId == id) [out addObject:m];
    return out;
}

// The client's callbacks, once: each handed on to the windows it concerns.
- (void)wire {
    Lsp::Client &c = _server.client;
    __weak MCLspSharedServer *weakSelf = self;
    auto each = [weakSelf](std::function<void(MCLspShareMember *)> f) {
        MCLspSharedServer *me = weakSelf;
        if (!me) return;
        for (MCLspShareMember *m in [me live]) f(m);
    };
    c.onReady = [each, weakSelf] {
        // A server that takes no second root, and cannot do without:
        // the windows on it keep it, no other joins.
        MCLspSharedServer *me = weakSelf;
        if (me && !me->_server.client.takesWorkspaceFolders() && !me->_rule->withoutFolders)
            me->_closed = YES;
        each([](MCLspShareMember *m) { if (m->events.ready) m->events.ready(); });
    };
    // It refused to start: every window on it is told, and each leaves it
    // (failedToStart: → leaveShared:), the last stopping the process. No
    // window stops it for the others: the first to stop it used to leave
    // the rest "starting" on a process that was gone (their handler skips
    // a server that is stopping).
    c.onInitializeFailed = [each, weakSelf](const std::string &message) {
        MCLspSharedServer *me = weakSelf;
        if (me) me->_closed = YES;   // no window joins it now
        each([&](MCLspShareMember *m) {
            if (m->events.initializeFailed) m->events.initializeFailed(message);
        });
        // A window that could not hear it (its session on its way out)
        // leaves too, so the process never outlives its windows.
        if (!me || !me->_members.count) return;
        for (MCLspShareMember *m in [me->_members copy])
            if (!m.owner) [me->_members removeObject:m];
        if (!me->_members.count) {
            [Running() removeObject:me];
            [me->_server stop];
        }
    };
    c.onDiagnostics = [weakSelf](const std::string &uri, const std::vector<Lsp::Diagnostic> &list) {
        MCLspSharedServer *me = weakSelf;
        for (MCLspShareMember *m in [me membersForUri:uri])
            if (m->events.diagnostics) m->events.diagnostics(uri, list);
    };
    // Messages about the server, not a file: every window.
    c.onShowMessage = [each](int type, const std::string &message) {
        each([&](MCLspShareMember *m) {
            if (m->events.showMessage) m->events.showMessage(type, message);
        });
    };
    // An edit the server makes: the window whose own edit is going in (a
    // quick fix's command it ran), else the window its first file is for.
    c.onApplyEdit = [weakSelf](const Json &params, Lsp::Client::ApplyEditReply reply) {
        MCLspSharedServer *me = weakSelf;
        MCLspShareMember *to = nil;
        for (MCLspShareMember *m in [me live])
            if (m->events.editInFlight && m->events.editInFlight()) { to = m; break; }
        if (!to) {
            const Lsp::WorkspaceEdit we = Lsp::parseWorkspaceEdit(params["edit"]);
            std::string uri = we.files.empty() ? std::string() : we.files.front().uri;
            to = uri.empty() ? [me live].firstObject : [me membersForUri:uri].firstObject;
        }
        if (!to || !to->events.applyEdit) {
            reply(false, "no window can apply it");
            return;
        }
        to->events.applyEdit(params, reply);
    };
    c.onWatchersChanged = [each] {
        each([](MCLspShareMember *m) { if (m->events.watchersChanged) m->events.watchersChanged(); });
    };
    c.onInlayHintRefresh = [each] {
        each([](MCLspShareMember *m) { if (m->events.inlayHintRefresh) m->events.inlayHintRefresh(); });
    };
    c.onSemanticTokensRefresh = [each] {
        each([](MCLspShareMember *m) {
            if (m->events.semanticTokensRefresh) m->events.semanticTokensRefresh();
        });
    };
    c.onProgress = [each] {
        each([](MCLspShareMember *m) { if (m->events.progress) m->events.progress(); });
    };
    c.onProtocolError = [weakSelf](const std::string &problem) {
        NSLog(@"Mutible: %@ (shared): %s", weakSelf.server.name, problem.c_str());
    };
    // Its end, a crash or a stop, is every window's: each says so and
    // starts it again through its own path (the first makes a new shared
    // server, the rest join it).
    _server.onExit = ^(MCLspServer *s) {
        MCLspSharedServer *me = weakSelf;
        if (!me) return;
        me->_closed = YES;
        [Running() removeObject:me];
        for (MCLspShareMember *m in [me live])
            if (m->events.exited) m->events.exited(s);
    };
}

// ---- the window in front first
- (int)frontId {
    NSWindow *key = NSApp.keyWindow, *main = NSApp.mainWindow;
    int mainId = -1;
    for (MCLspShareMember *m in [self live]) {
        NSWindow *w = m->events.window ? m->events.window() : nil;
        if (!w) continue;
        if (w == key) return m.memberId;
        if (w == main) mainId = m.memberId;
    }
    return mainId;
}

- (void)memberUsed:(id)owner {
    MCLspShareMember *m = [self memberFor:owner];
    if (m && m.memberId == [self frontId]) _frontFirst.frontUsed(ShareNow());
}

- (double)holdFor:(id)owner request:(BOOL)request {
    MCLspShareMember *m = [self memberFor:owner];
    if (!m || [self live].count < 2) return 0;
    return _frontFirst.hold(m.memberId, [self frontId], ShareNow(), request);
}

- (void)memberSent:(id)owner {
    MCLspShareMember *m = [self memberFor:owner];
    if (m && m.memberId != [self frontId]) _frontFirst.sent(m.memberId, ShareNow());
}

@end
