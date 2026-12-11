// Lsp+Idle.mm — Objective-C++. LspSession (Idle): a window's language
// servers stop once the window has gone unused for lsp.idle-minutes, and
// start again on its next use, so the windows of workstreams nobody is
// looking at (an agent each, rewriting files) hold no servers re-checking
// for no one. The core decides (Lsp::idleVerdict); this file feeds it and
// acts.
//
// Used: the window becoming key or main, a key, click or scroll in it (one
// app-wide event monitor), or a request asked of a server from it (hover,
// completion asked for, definition, references, rename, code actions,
// symbols: each calls noteUse before it routes). An agent writing files,
// and what the editor asks of the servers by itself after a file changes
// on disk (semantic tokens, inlay hints, folding), do not count.
//
// Paused: stopped through stopEntry: (the documents go with the process),
// state MCLspStatePaused, what it said kept in the store under
// Lsp::keptDiagnosticsId, so the file's marks, the status bar's counts
// ("... paused while the window is idle: 2 errors when last checked") and
// Problems stay. The next use starts each paused entry through startEntry:
// and attachDocument, which open the window's tabs on it again; folder
// consent is the stored answer, so nothing asks. The kept sets go file by
// file as the new run publishes, and the rest once it has settled
// (Lsp::dropKeptDiagnostics).
#import "Lsp+Private.h"
#import "Lsp+IdleIvars.h"

#include <time.h>

// Seconds on a clock that runs on through sleep, so a night asleep counts
// as idle and no wall-clock change moves it.
static double IdleNow(void) {
    return (double)clock_gettime_nsec_np(CLOCK_MONOTONIC) / 1e9;
}

static NSString *MinutesText(double minutes) {
    return minutes == 1 ? @"a minute"
                        : [NSString stringWithFormat:@"%@ minutes", @(minutes).stringValue];
}

// The window an event is in, a child panel's (the completion list, a
// sheet) taken as its parent's.
static NSWindow *TopWindow(NSWindow *w) {
    for (int i = 0; w && i < 8; i++) {
        NSWindow *up = w.parentWindow ?: w.sheetParent;
        if (!up) break;
        w = up;
    }
    return w;
}

// One monitor for the app: a key, click or scroll in a window is a use of
// that window's sessions. It only notes, never takes the event.
static void InstallUseMonitor(void) {
    static id monitor;
    if (monitor) return;
    const NSEventMask mask = NSEventMaskKeyDown | NSEventMaskLeftMouseDown |
                             NSEventMaskRightMouseDown | NSEventMaskOtherMouseDown |
                             NSEventMaskScrollWheel;
    monitor = [NSEvent addLocalMonitorForEventsMatchingMask:mask
                                                    handler:^NSEvent *(NSEvent *event) {
        NSWindow *w = TopWindow(event.window);
        if (!w) return event;
        for (LspSession *s in MCLspAllSessions()) [s noteUseInWindow:w];
        return event;
    }];
}

@implementation LspSession (Idle)

- (void)startIdleWatch {
    _lastUse = IdleNow();
    _idleCheckAt = -1;
    InstallUseMonitor();
    NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
    [nc addObserver:self selector:@selector(windowUsed:)
               name:NSWindowDidBecomeKeyNotification object:nil];
    [nc addObserver:self selector:@selector(windowUsed:)
               name:NSWindowDidBecomeMainNotification object:nil];
    [nc addObserver:self selector:@selector(idleSettingsChanged:)
               name:MCSettingsDidChangeNotification object:nil];
}

- (void)windowUsed:(NSNotification *)note {
    NSWindow *w = _tv.window;
    if (w && note.object == w) [self noteUse];
}

- (void)noteUseInWindow:(NSWindow *)window {
    NSWindow *w = _tv.window;
    if (w && w == window) [self noteUse];
}

// lsp.idle-minutes may have changed: looked at again now.
- (void)idleSettingsChanged:(NSNotification *)note {
    (void)note;
    [self idleCheckAfter:0];
}

- (void)noteUse {
    _lastUse = IdleNow();
    [self sharedNoteUse];   // the window in front first, on a shared server
    if (_waking) return;
    [self wakeIdleServers];
}

// ---- the check
// Queues the check `seconds` from now, unless one is queued sooner; the
// check itself works out when the next is due. Weakly held, so a closed
// window's session is not kept for the minutes.
- (void)idleCheckAfter:(double)seconds {
    const double at = IdleNow() + MAX(0, seconds);
    if (_idleCheckAt >= 0 && _idleCheckAt <= at) return;
    _idleCheckAt = at;
    const NSUInteger token = ++_idleCheckToken;
    __weak LspSession *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(MAX(0, seconds) * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        LspSession *me = weakSelf;
        if (!me || me->_idleCheckToken != token) return;
        me->_idleCheckAt = -1;
        [me idleCheck];
    });
}

- (void)idleCheck {
    const Settings &st = [AppSettings shared].settings;
    const double idle = IdleNow() - _lastUse;
    const BOOL editing = _applyingEdit || [self actionInFlight] || [self acceptEditsPending];
    double next = -1;
    NSMutableArray<MCLspEntry *> *due = [NSMutableArray array];
    for (MCLspEntry *e in _entries.allValues) {
        MCLspServer *s = e.server;
        if (!s || s.stopping) continue;
        Lsp::IdleCheck c;
        c.minutes = st.lspIdleMinutes(Std(e.key));
        c.idleSeconds = idle;
        c.running = e.state == MCLspStateRunning;
        c.progress = s.client.progress() != nullptr;
        c.pendingRequests = s.client.pendingRequests();
        c.editInFlight = editing;
        // Shared with other windows, it only leaves (Lsp+Sharing.mm).
        const NSUInteger sharing = [self sharedWindowsOf:s];
        c.othersUsing = sharing > 1 ? (int)(sharing - 1) : 0;
        const Lsp::IdleVerdict v = Lsp::idleVerdict(c);
        if (v.stop) [due addObject:e];
        else if (v.checkAfter >= 0) next = next < 0 ? v.checkAfter : MIN(next, v.checkAfter);
    }
    if (due.count) [self pauseEntries:due];
    if (next >= 0) [self idleCheckAfter:next];
}

// ---- pausing and waking
- (void)pauseEntries:(NSArray<MCLspEntry *> *)entries {
    const Settings &st = [AppSettings shared].settings;
    for (MCLspEntry *e in entries) {
        // What it said stays, under its key's kept id, as last checked.
        _store.renameServer(Std(e.server.serverId), Lsp::keptDiagnosticsId(Std(e.key)));
        [self stopEntry:e];
        e.state = MCLspStatePaused;
        e.crashes = 0;
        e.message = [NSString stringWithFormat:
            @"Stopped because this window has not been used for %@ (lsp.idle-minutes). It "
            @"starts again, with the window's files, when you use the window. The problems it "
            @"found are shown as it last checked them.",
            MinutesText(st.lspIdleMinutes(Std(e.key)))];
        NSLog(@"Mutible: %@ paused, the window idle", e.serverName ?: e.key);
    }
    // The file on show goes on with any server not paused; its marks are
    // the kept ones (paintDiagnostics: keptUriOnShow).
    [self attachDocument];
    [self paintDiagnostics];
    [self problemsChanged];
    [self changed];
}

- (void)wakeIdleServers {
    NSMutableArray<MCLspEntry *> *paused = [NSMutableArray array];
    for (MCLspEntry *e in _entries.allValues)
        if (e.state == MCLspStatePaused) [paused addObject:e];
    if (!paused.count) return;
    _waking = YES;
    for (MCLspEntry *e in paused) {
        e.state = MCLspStateIdle;
        e.message = nil;
        [self startEntry:e];
    }
    // Opens the file on show and every other tab of theirs on them.
    [self attachDocument];
    _waking = NO;
    [self changed];
}

- (void)idleServerReady:(MCLspServer *)server {
    [self idleCheckAfter:0];
    const std::string kept = Lsp::keptDiagnosticsId(Std(server.key));
    BOOL any = NO;
    for (const std::string &uri : _store.uris())
        if (_store.find(uri, kept)) { any = YES; break; }
    if (any) [self settleKeptDiagnosticsOf:server readyAt:IdleNow()];
}

// The kept sets no publish of the new run replaced (a file it has nothing
// to say about now) go once it has settled; looked at again till then.
- (void)settleKeptDiagnosticsOf:(MCLspServer *)server readyAt:(double)readyAt {
    MCLspEntry *e = [self entryOf:server];
    if (!e || server.stopping || e.state != MCLspStateRunning) return;   // its next run sees to them
    const BOOL progress = server.client.progress() != nullptr;
    const double ready = IdleNow() - readyAt;
    if (Lsp::dropKeptDiagnostics(ready, progress)) {
        if (_store.eraseServer(Lsp::keptDiagnosticsId(Std(e.key)))) {
            [self paintDiagnostics];
            [self problemsChanged];
            [self updateStatus];
        }
        return;
    }
    const double wait = MAX(1.0, Lsp::kKeptGrace - ready);
    __weak LspSession *weakSelf = self;
    __weak MCLspServer *weakServer = server;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(wait * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        MCLspServer *s = weakServer;
        if (s) [weakSelf settleKeptDiagnosticsOf:s readyAt:readyAt];
    });
}

- (NSString *)keptUriOnShow {
    if (_uri || !_path || !_langKey || _store.empty()) return nil;
    NSString *uri = NS(Lsp::uriFromPath(Std(RealPath(_path))));
    const std::string u = Std(uri);
    for (NSString *key in _alsoKey ? @[_langKey, _alsoKey] : @[_langKey])
        if (_store.find(u, Lsp::keptDiagnosticsId(Std(key)))) return uri;
    return nil;
}

@end
