// Lsp+Sharing.mm — Objective-C++. LspSession (Sharing): windows on
// folders of one repository share a language server process where it is
// safe to (lsp.share-servers; the core's Lsp::shareKey decides, the
// process is an MCLspSharedServer, LspSharedServer.h).
//
// - The key (shareKeyForEntry:...): the folder's common git dir, the
//   command resolved through its links, the folder's own TypeScript as the
//   server would load it, the options and settings this folder's server
//   would get, and the folder's answer about its own tools for a server
//   that may run them. startEntry: joins a running server with the same
//   key, else starts one that later windows may join.
// - Leaving (leaveShared:, from stopEntry:): the window's documents are
//   closed on the server and its folder removed; the process stops with
//   the last window (an idle window leaves too, Lsp+Idle.mm).
// - A document one window has open on a shared server is not opened there
//   by another (mayOpen:on:): one client copy per file.
// - The window in front first (Lsp::FrontFirst): a background window's
//   automatic work on a shared server (the debounced didChange, a
//   background tab's new text, watched-file batches, and semantic tokens,
//   inlay hints and folding) waits while the front window is in use, goes
//   at most every few seconds, and goes at once when the window comes to
//   the front (holdForFront:request:, sharedNoteUse).
#import "Lsp+Private.h"
#import "Lsp+SharingIvars.h"
#import "LspSharedServer.h"

@implementation LspSession (Sharing)

// ---- the key
- (NSString *)shareKeyForEntry:(MCLspEntry *)e argv:(NSArray<NSString *> *)argv
                       options:(const Json &)options
                      settings:(const Json &)settings
                     signature:(NSString **)signature {
    if (signature) *signature = nil;
    const Settings &st = [AppSettings shared].settings;
    const std::string key = Std(e.key);
    if ([self isRemote] || !argv.count) return nil;
    NSString *program = argv.firstObject;
    NSFileManager *fm = [NSFileManager defaultManager];
    NSString *root = _root.length ? RealPath(_root) : nil;
    Lsp::ShareKeyInput in;
    in.key = key;
    in.program = Std(program);
    in.realProgram = Std(RealPath(program));
    for (NSUInteger i = 1; i < argv.count; i++) in.args.push_back(Std(argv[i]));
    if (key == "typescript" && root.length) {
        Lsp::ProjectFs pfs;
        pfs.exists = [fm](const std::string &p) { return (bool)[fm fileExistsAtPath:NS(p)]; };
        const std::string ts =
            Lsp::workspaceTypescript(Std(root), Std(RealPath(NSHomeDirectory())), pfs);
        in.typescript = ts.empty() ? "" : Std(RealPath(NS(ts)));
    }
    in.initializationOptions = options;
    in.settings = settings;
    in.consent = Std([self folderEnvironmentConsent] ?: @"");
    // Shared or not, what it starts with: a server that failed to start is
    // tried again once this changes (ensureServer:).
    if (signature) {
        const std::string sig = Lsp::startSignature(in);
        *signature = sig.empty() ? nil : NS(sig);
    }
    if (!st.lspShareServers() || Lsp::isAlsoKey(key) || !root.length ||
        !Lsp::shareableServer(key, Std(program)))
        return nil;
    Lsp::GitFs gfs;
    gfs.isDir = [fm](const std::string &p) {
        BOOL dir = NO;
        return [fm fileExistsAtPath:NS(p) isDirectory:&dir] && dir;
    };
    gfs.read = [](const std::string &p) {
        NSData *d = [NSData dataWithContentsOfFile:NS(p)];
        if (!d || d.length > 64 * 1024) return std::string();
        return std::string((const char *)d.bytes, d.length);
    };
    gfs.realpath = [](const std::string &p) {
        char buf[PATH_MAX];
        return realpath(p.c_str(), buf) ? std::string(buf) : std::string();
    };
    in.commonGitDir = Lsp::gitCommonDir(Std(root), gfs);
    const std::string k = Lsp::shareKey(in);
    return k.empty() ? nil : NS(k);
}

// ---- joining and leaving
- (MCLspServer *)joinSharedServerWithKey:(NSString *)key {
    return [MCLspSharedServer joinableWithKey:key root:RealPath(_root)].server;
}

- (void)startSharingServer:(MCLspServer *)server key:(NSString *)key
                   program:(NSString *)program {
    if (!key.length) return;
    const Lsp::ShareableServer *rule = Lsp::shareableServer(Std(server.key), Std(program));
    if (rule) (void)[[MCLspSharedServer alloc] initWithKey:key server:server rule:rule];
}

- (BOOL)serverIsShared:(MCLspServer *)server {
    return [MCLspSharedServer forServer:server] != nil;
}

- (NSUInteger)sharedWindowsOf:(MCLspServer *)server {
    MCLspSharedServer *shared = [MCLspSharedServer forServer:server];
    return shared ? shared.memberCount : 0;
}

- (void)joinShared:(MCLspServer *)server events:(const MCLspEvents &)events {
    [[MCLspSharedServer forServer:server] addMember:self root:RealPath(_root) events:events];
}

// The window lets go of a shared server: its documents are closed there
// (the server stays for the others) and its folder removed; the process
// stops if it was the last. NO when the server is the window's own.
- (BOOL)leaveShared:(MCLspServer *)server {
    MCLspSharedServer *shared = [MCLspSharedServer forServer:server];
    if (!shared || ![shared hasMember:self]) return NO;
    if (shared.memberCount > 1 && !server.stopping)
        for (MCLspDoc *d in _docs.allValues)
            if (d.server == server) server.client.didClose(Std(d.uri));
    [shared removeMember:self];
    return YES;
}

- (BOOL)mayOpen:(NSString *)uri on:(MCLspServer *)server {
    MCLspSharedServer *shared = [MCLspSharedServer forServer:server];
    return !shared || ![shared uri:Std(uri) heldByOtherThan:self];
}

// ---- the window in front first
// The shared servers of the window's entries that other windows use too.
- (NSArray<MCLspSharedServer *> *)sharedWithOthers {
    NSMutableArray *out = [NSMutableArray array];
    for (MCLspEntry *e in _entries.allValues) {
        MCLspSharedServer *shared = [MCLspSharedServer forServer:e.server];
        if (shared && shared.memberCount > 1 && ![out containsObject:shared]) [out addObject:shared];
    }
    return out;
}

- (void)sharedNoteUse {
    for (MCLspSharedServer *shared in [self sharedWithOthers]) [shared memberUsed:self];
    // In front now: what waited goes.
    if (!_heldWork.count && _heldFileChanges.empty()) return;
    double hold = 0;
    for (MCLspSharedServer *shared in [self sharedWithOthers])
        hold = MAX(hold, [shared holdFor:self request:NO]);
    if (hold > 0) return;
    for (NSString *name in [_heldWork copy]) {
        SEL sel = NSSelectorFromString(name);
        [NSObject cancelPreviousPerformRequestsWithTarget:self selector:sel object:nil];
        [self performSelector:sel withObject:nil afterDelay:0];
    }
}

// YES when `sel`'s automatic work waits for the window in front (it is
// queued again for when its hold ends); NO when it may go now. `request`:
// a request the editor makes by itself (semantic tokens, inlay hints,
// folding), which waits only for the front window's quiet.
- (BOOL)holdForFront:(SEL)sel request:(BOOL)request {
    NSArray<MCLspSharedServer *> *shared = [self sharedWithOthers];
    double hold = 0;
    for (MCLspSharedServer *s in shared) hold = MAX(hold, [s holdFor:self request:request]);
    if (!_heldWork) _heldWork = [NSMutableSet set];
    NSString *name = NSStringFromSelector(sel);
    if (hold > 0) {
        [_heldWork addObject:name];
        [NSObject cancelPreviousPerformRequestsWithTarget:self selector:sel object:nil];
        [self performSelector:sel withObject:nil afterDelay:hold];
        return YES;
    }
    [_heldWork removeObject:name];
    if (!request)
        for (MCLspSharedServer *s in shared) [s memberSent:self];
    return NO;
}

// The window closes: nothing held waits on (a queued perform would keep
// the session for the hold).
- (void)dropHeldWork {
    for (NSString *name in _heldWork)
        [NSObject cancelPreviousPerformRequestsWithTarget:self
                                                 selector:NSSelectorFromString(name)
                                                   object:nil];
    [_heldWork removeAllObjects];
    _heldFileChanges.clear();
}

// The file on show's edits, a moment after typing pauses (or a rewrite
// from disk), unless the window in front comes first.
- (void)flushChangesUnlessHeld {
    if (_servers.count && _uri && [self holdForFront:_cmd request:NO]) return;
    [self flushChanges];
}

// tabsChanged: a background tab's new text (an agent's write), a tab
// opened or closed, unless the window in front comes first.
- (void)syncOpenDocumentsUnlessHeld {
    if ([self holdForFront:_cmd request:NO]) return;
    [self syncOpenDocuments];
}

// Files changed on disk: YES when they wait (kept, sent together later).
// NO with nothing kept: the caller sends them as they came. NO with some
// kept: the caller sends takeHeldFileChanges, these among them.
- (BOOL)holdFileChanges:(const std::vector<Lsp::FileChange> &)changes {
    if (_heldFileChanges.empty() && ![self sharedWithOthers].count) return NO;
    _heldFileChanges.insert(_heldFileChanges.end(), changes.begin(), changes.end());
    return [self holdForFront:@selector(sendHeldFileChanges) request:NO];
}

- (BOOL)fileChangesKept { return !_heldFileChanges.empty(); }

- (std::vector<Lsp::FileChange>)takeHeldFileChanges {
    std::vector<Lsp::FileChange> out = Lsp::coalesceFileChanges(_heldFileChanges);
    _heldFileChanges.clear();
    return out;
}

- (void)sendHeldFileChanges {
    if (_heldFileChanges.empty()) return;
    if ([self holdForFront:_cmd request:NO]) return;
    [self sendFileChanges:[self takeHeldFileChanges] batches:{}];
}

@end
