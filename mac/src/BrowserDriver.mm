// BrowserDriver.mm — browser.open-in's browser driven by AppleScript
// (BrowserDriver.h). The session's state (WebDrive::Session) is touched on
// the main thread only; the scripts run on `_queue`.
#import "BrowserDriver.h"
#import "AppSettings.h"

#include "PageCheck.h"
#include "PageReload.h"
#include "WebDrive.h"
#include <CoreServices/CoreServices.h>
#include <stdlib.h>

// A path as the disk spells it (FSEvents names /private/tmp, not /tmp);
// the path itself when it cannot be resolved.
static std::string MCDriverRealPath(NSString *path) {
    if (!path.length) return "";
    char buf[PATH_MAX];
    const char *p = path.fileSystemRepresentation;
    return realpath(p, buf) ? std::string(buf) : std::string(p);
}

static NSString *MCStr(const std::string &s) { return [NSString stringWithUTF8String:s.c_str()] ?: @""; }

@implementation MCBrowserDriver {
    WebDrive::Session _session;
    dispatch_queue_t _queue;
    std::vector<std::string> _folders;
    FSEventStreamRef _stream;
    NSUInteger _reloads;
    NSString *_openIn;   // the settings driving was last tried with
    Settings::BrowserDrive _drive;
    NSURLSession *_pages;
}

+ (instancetype)shared {
    static MCBrowserDriver *shared;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ shared = [MCBrowserDriver new]; });
    return shared;
}

- (instancetype)init {
    if ((self = [super init])) {
        _queue = dispatch_queue_create("mutible.browser-driver", DISPATCH_QUEUE_SERIAL);
        NSURLSessionConfiguration *cfg = NSURLSessionConfiguration.ephemeralSessionConfiguration;
        cfg.timeoutIntervalForRequest = 5;
        cfg.timeoutIntervalForResource = 10;
        _pages = [NSURLSession sessionWithConfiguration:cfg];
        [self noteSettings];
        [NSNotificationCenter.defaultCenter addObserver:self selector:@selector(settingsChanged)
                                                   name:MCSettingsDidChangeNotification object:nil];
    }
    return self;
}

// The settings driving was tried with: a change to browser.open-in or its
// drive lets a refused app be tried again (and said again).
- (void)noteSettings {
    const Settings &s = [AppSettings shared].settings;
    _openIn = MCStr(s.browserOpenIn());
    _drive = s.browserDrive();
}

- (void)settingsChanged {
    const Settings &s = [AppSettings shared].settings;
    if ([_openIn isEqualToString:MCStr(s.browserOpenIn())] && _drive == s.browserDrive()) return;
    [self noteSettings];
    _session.settingsChanged();
}

- (BOOL)drives:(NSString *)bundleId {
    return bundleId.length && _session.driving([AppSettings shared].settings.browserDrive(),
                                               bundleId.UTF8String ?: "");
}

- (NSString *)stoppedNote:(NSString *)bundleId label:(NSString *)label {
    if (!bundleId.length) return nil;
    const std::string n = _session.stoppedNote(bundleId.UTF8String ?: "", label.UTF8String ?: "");
    return n.empty() ? nil : MCStr(n);
}

- (void)reset {
    _session = WebDrive::Session();
    _reloads = 0;
    [self watch];
}

- (NSUInteger)reloads { return _reloads; }

- (NSArray<NSString *> *)watchedFolders {
    NSMutableArray *out = [NSMutableArray array];
    for (const std::string &f : _folders) [out addObject:MCStr(f)];
    return out;
}

- (NSString *)tabForWorkspace:(NSString *)workspace agent:(BOOL)agent {
    const std::string ws = MCDriverRealPath(workspace);
    for (const WebDrive::Tabs::Entry &e : _session.tabs.entries())
        if (e.workspace == ws && e.role == (agent ? WebDrive::Role::Agent : WebDrive::Role::User))
            return MCStr(e.tabId);
    return nil;
}

// ------------------------------------------------------------- scripts
// `source` run on the queue; `done` gets its answer and AppleScript's error
// number (0 when it ran) on the main thread.
- (void)run:(const std::string &)source done:(void (^)(NSString *answer, int error))done {
    NSString *text = MCStr(source);
    dispatch_async(_queue, ^{
        NSAppleScript *script = [[NSAppleScript alloc] initWithSource:text];
        NSDictionary *info = nil;
        NSAppleEventDescriptor *d = [script executeAndReturnError:&info];
        int error = 0;
        if (!d) {
            NSNumber *n = info[NSAppleScriptErrorNumber];
            error = n ? n.intValue : -2700;
            if (error == 0) error = -2700;
        }
        NSString *answer = d.stringValue ?: @"";
        dispatch_async(dispatch_get_main_queue(), ^{ done(answer, error); });
    });
}

// Where a browser window goes beside `window` (WebDrive::beside).
static WebDrive::Bounds MCBesideBounds(NSWindow *window) {
    NSScreen *screen = window.screen ?: NSScreen.mainScreen;
    NSScreen *primary = NSScreen.screens.firstObject;
    if (!window || !screen || !primary) return WebDrive::Bounds();
    const NSRect f = window.frame, v = screen.visibleFrame;
    return WebDrive::beside(WebDrive::Rect{f.origin.x, f.origin.y, f.size.width, f.size.height},
                            WebDrive::Rect{v.origin.x, v.origin.y, v.size.width, v.size.height},
                            primary.frame.size.height);
}

- (void)open:(NSURL *)url
         bundleId:(NSString *)bundleId
            label:(NSString *)label
            agent:(BOOL)agent
        workspace:(NSString *)workspace
           window:(NSWindow *)window
             note:(void (^)(NSString *))note
            plain:(void (^)(void))plain {
    const std::string ws = MCDriverRealPath(workspace);
    const WebDrive::Role role = agent ? WebDrive::Role::Agent : WebDrive::Role::User;
    const bool beside =
        [AppSettings shared].settings.browserPlace() == Settings::BrowserPlace::Beside;
    const WebDrive::Open sent = _session.request(ws, role, bundleId.UTF8String ?: "",
                                                 url.absoluteString.UTF8String ?: "", beside,
                                                 beside ? MCBesideBounds(window) : WebDrive::Bounds());
    const std::string app = label.UTF8String ?: "";
    void (^noteCopy)(NSString *) = [note copy];
    void (^plainCopy)(void) = [plain copy];
    __weak MCBrowserDriver *weakSelf = self;
    [self run:WebDrive::openScript(sent) done:^(NSString *answer, int error) {
        MCBrowserDriver *me = weakSelf;
        if (!me) return;
        const WebDrive::Session::Outcome out =
            me->_session.finished(ws, role, sent, answer.UTF8String ?: "", error, app);
        if (!out.note.empty() && noteCopy) noteCopy(MCStr(out.note));
        if (out.plainOpen) {
            if (plainCopy) plainCopy();
            [me watch];
            return;
        }
        const WebDrive::Opened opened = WebDrive::parseOpened(answer.UTF8String ?: "");
        if (opened.ok) [me readPage:MCStr(opened.tabId) at:MCStr(sent.url) then:nil];
        [me watch];
    }];
}

// What a local page loads, read from its HTML (the browser cannot be asked
// without `execute javascript`), and the tab described with it; `then`
// runs after, on the main thread.
- (void)readPage:(NSString *)tabId at:(NSString *)url then:(void (^)(void))then {
    const std::string u = url.UTF8String ?: "";
    NSURL *address = [NSURL URLWithString:url];
    const BOOL web = [address.scheme.lowercaseString isEqualToString:@"http"] ||
                     [address.scheme.lowercaseString isEqualToString:@"https"];
    if (!address || !web || !PageCheck::isLocalAddress(u)) {
        _session.tabs.seen(tabId.UTF8String ?: "", u, {});
        [self watch];
        if (then) then();
        return;
    }
    __weak MCBrowserDriver *weakSelf = self;
    void (^thenCopy)(void) = [then copy];
    [[_pages dataTaskWithURL:address
           completionHandler:^(NSData *data, NSURLResponse *response, NSError *error) {
        (void)response; (void)error;
        std::string html;
        if (data.length && data.length < 4 * 1024 * 1024)
            html.assign((const char *)data.bytes, data.length);
        dispatch_async(dispatch_get_main_queue(), ^{
            MCBrowserDriver *me = weakSelf;
            if (!me) return;
            me->_session.tabs.seen(tabId.UTF8String ?: "", u, PageReload::htmlResources(html, u));
            [me watch];
            if (thenCopy) thenCopy();
        });
    }] resume];
}

// ------------------------------------------------------------ reloading
- (void)watch {
    std::vector<std::string> folders;
    for (const std::string &f : _session.tabs.watchFolders())
        folders.push_back(MCDriverRealPath(MCStr(f)));
    folders = PageReload::mergeFolders(folders);
    if (folders == _folders && (_stream || folders.empty())) return;
    _folders = folders;
    [self stopStream];
    if (!_folders.empty()) [self startStream];
}

static void MCDriverCallback(ConstFSEventStreamRef stream, void *info, size_t n, void *paths,
                             const FSEventStreamEventFlags flags[],
                             const FSEventStreamEventId ids[]) {
    (void)stream; (void)ids;
    MCBrowserDriver *me = (__bridge MCBrowserDriver *)info;
    const FSEventStreamEventFlags changes =
        kFSEventStreamEventFlagItemCreated | kFSEventStreamEventFlagItemModified |
        kFSEventStreamEventFlagItemRenamed | kFSEventStreamEventFlagItemRemoved;
    std::vector<std::string> files;
    char **names = (char **)paths;
    for (size_t i = 0; i < n; i++)
        if ((flags[i] & kFSEventStreamEventFlagItemIsFile) && (flags[i] & changes) && names[i])
            files.push_back(names[i]);
    if (!files.empty()) [me filesChanged:files];
}

- (void)startStream {
    NSMutableArray *paths = [NSMutableArray array];
    for (const std::string &f : _folders) [paths addObject:MCStr(f)];
    FSEventStreamContext ctx = {0, (__bridge void *)self, NULL, NULL, NULL};
    _stream = FSEventStreamCreate(NULL, &MCDriverCallback, &ctx, (__bridge CFArrayRef)paths,
                                  kFSEventStreamEventIdSinceNow, 0.2 /* seconds of coalescing */,
                                  kFSEventStreamCreateFlagFileEvents);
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
}

// Files changed: each tab whose page they may matter to is asked where it
// is, described there, and reloaded when its page follows one of them.
// The blocks below take every std::string by value: a block captures a C++
// reference as a reference, and `tab` bound to toLocate()'s temporary
// vector was gone by the time the answer came (no tab found, no reload).
- (void)filesChanged:(const std::vector<std::string> &)files {
    const std::vector<std::string> changed = files;   // a copy for the blocks
    __weak MCBrowserDriver *weakSelf = self;
    for (const std::string &located : _session.tabs.toLocate(changed)) {
        const std::string tab = located;
        const WebDrive::Tabs::Entry *e = _session.tabs.byTab(tab);
        if (!e) continue;
        const std::string bundleId = e->bundleId;
        NSString *tabId = MCStr(tab);
        [self run:WebDrive::locateScript(bundleId, tab) done:^(NSString *answer, int error) {
            MCBrowserDriver *me = weakSelf;
            if (!me) return;
            if (error) {
                me->_session.failed(bundleId, error, "", false);
                [me watch];
                return;
            }
            const WebDrive::Located where = WebDrive::parseLocated(answer.UTF8String ?: "");
            if (!where.ok) return;
            if (where.gone) {
                me->_session.tabs.forget(tab);
                [me watch];
                return;
            }
            [me readPage:tabId at:MCStr(where.url) then:^{
                MCBrowserDriver *s = weakSelf;
                if (s && s->_session.tabs.reloadsFor(tab, changed)) [s reload:tab bundleId:bundleId];
            }];
        }];
    }
}

- (void)reload:(const std::string &)tabRef bundleId:(const std::string &)bundleIdRef {
    const std::string tab = tabRef, bundleId = bundleIdRef;   // values, for the block
    _reloads++;
    __weak MCBrowserDriver *weakSelf = self;
    [self run:WebDrive::reloadScript(bundleId, tab) done:^(NSString *answer, int error) {
        MCBrowserDriver *me = weakSelf;
        if (!me) return;
        if (error) {
            me->_session.failed(bundleId, error, "", false);
        } else if (!WebDrive::parseReloaded(answer.UTF8String ?: "")) {
            me->_session.tabs.forget(tab);
        }
        [me watch];
    }];
}

@end
