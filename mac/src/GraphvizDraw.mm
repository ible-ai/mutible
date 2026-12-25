// GraphvizDraw.mm — see GraphvizDraw.h; the decisions are in
// GraphvizRender.h.
#import "GraphvizDraw.h"
#import "AppSettings.h"
#import "Environment.h"
#import "Lsp.h"   // MCFindProgram, MCSearchDirs
#import <CommonCrypto/CommonDigest.h>
#import <WebKit/WebKit.h>
#include "GraphvizRender.h"
#include "ProcessEnv.h"
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <spawn.h>
#include <string>
#include <sys/wait.h>
#include <unistd.h>

NSString *const MCGraphvizDownloadLink = @"mutible-graphviz:download";
NSNotificationName const MCGraphvizDownloadedNotification = @"MCGraphvizDownloadedNotification";

static NSString *NSFromStd(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}

NSString *MCGraphvizDotPath(void) {
    NSString *forced = MCEnv(@"MUTIBLE_DOT");
    if (forced.length)
        return [[NSFileManager defaultManager] isExecutableFileAtPath:forced] ? forced : nil;
    return MCFindProgram(@"dot");
}

// ------------------------------------------------------------- viz.js

static NSString *MCSha256Hex(NSData *data) {
    unsigned char digest[CC_SHA256_DIGEST_LENGTH];
    CC_SHA256(data.bytes, (CC_LONG)data.length, digest);
    NSMutableString *s = [NSMutableString stringWithCapacity:2 * sizeof digest];
    for (size_t i = 0; i < sizeof digest; i++) [s appendFormat:@"%02x", digest[i]];
    return s;
}

// Application Support/Mutible/graphviz/viz-<version>.js.
static NSString *MCManagedVizJs(void) {
    NSString *support = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory,
                                                            NSUserDomainMask, YES).firstObject;
    NSString *dir = [[support stringByAppendingPathComponent:@"Mutible"]
        stringByAppendingPathComponent:@"graphviz"];
    return [dir stringByAppendingPathComponent:
        [NSString stringWithFormat:@"viz-%s.js", Graphviz::kVizJsVersion]];
}

NSString *MCGraphvizJsPath(void) {
    NSString *forced = MCEnv(@"MUTIBLE_VIZJS");
    if (forced.length)
        return [[NSFileManager defaultManager] isReadableFileAtPath:forced] ? forced : nil;
    NSString *managed = MCManagedVizJs();
    static NSString *checked;   // the copy found good this launch
    if ([checked isEqualToString:managed] && [[NSFileManager defaultManager] fileExistsAtPath:managed])
        return managed;
    NSData *data = [NSData dataWithContentsOfFile:managed];
    if (!data.length || ![MCSha256Hex(data) isEqualToString:@(Graphviz::kVizJsSha256)]) return nil;
    checked = managed;
    return managed;
}

static NSMutableArray<void (^)(NSString *)> *gVizWaiters;
static NSString *gVizProblem;

BOOL MCGraphvizDownloading(void) { return gVizWaiters != nil; }
NSString *MCGraphvizDownloadProblem(void) { return gVizProblem; }

void MCDownloadGraphviz(void (^done)(NSString *problem)) {
    if (gVizWaiters) {
        [gVizWaiters addObject:[done copy]];
        return;
    }
    NSDictionary *env = MCEnvironment();
    NSString *urlText = @(Graphviz::kVizJsUrl);
    NSString *want = @(Graphviz::kVizJsSha256);
    if ([env[@"MUTIBLE_VIZJS_DOWNLOAD"] length]) {   // the checks' stand-in
        urlText = env[@"MUTIBLE_VIZJS_DOWNLOAD"];
        if ([env[@"MUTIBLE_VIZJS_SHA256"] length]) want = env[@"MUTIBLE_VIZJS_SHA256"];
    }
    NSURL *url = [NSURL URLWithString:urlText];
    if (!url) {
        done(@"The download address is not valid.");
        return;
    }
    gVizProblem = nil;
    gVizWaiters = [NSMutableArray arrayWithObject:[done copy]];
    NSURLSession *session = [NSURLSession sessionWithConfiguration:
        NSURLSessionConfiguration.ephemeralSessionConfiguration];
    NSURLSessionDownloadTask *task = [session downloadTaskWithURL:url
        completionHandler:^(NSURL *tmp, NSURLResponse *response, NSError *error) {
        NSString *problem = error.localizedDescription;
        NSHTTPURLResponse *http = (NSHTTPURLResponse *)response;
        if (!problem && [http isKindOfClass:NSHTTPURLResponse.class] && http.statusCode != 200)
            problem = [NSString stringWithFormat:@"The download failed (HTTP %ld).", (long)http.statusCode];
        NSData *data = problem ? nil : [NSData dataWithContentsOfURL:tmp];
        if (!problem && data.length == 0) problem = @"The download did not arrive.";
        if (!problem && ![MCSha256Hex(data) isEqualToString:want])
            problem = [NSString stringWithFormat:@"The download did not match viz.js %s's "
                                                 @"published checksum, so it was not kept.",
                                                 Graphviz::kVizJsVersion];
        if (!problem) {
            NSString *dest = MCManagedVizJs();
            [[NSFileManager defaultManager] createDirectoryAtPath:dest.stringByDeletingLastPathComponent
                                      withIntermediateDirectories:YES attributes:nil error:nil];
            NSError *writeError = nil;
            if (![data writeToFile:dest options:NSDataWritingAtomic error:&writeError])
                problem = writeError.localizedDescription ?: @"viz.js could not be saved.";
        }
        [session finishTasksAndInvalidate];
        dispatch_async(dispatch_get_main_queue(), ^{
            NSArray<void (^)(NSString *)> *waiters = gVizWaiters;
            gVizWaiters = nil;
            gVizProblem = [problem copy];
            for (void (^w)(NSString *) in waiters) w(problem);
            [[NSNotificationCenter defaultCenter] postNotificationName:MCGraphvizDownloadedNotification
                                                                object:nil];
        });
    }];
    [task resume];
}

static Graphviz::Engine MCEngine(void) {
    switch ([AppSettings shared].settings.graphvizEngine()) {
    case Settings::GraphvizEngine::Dot: return Graphviz::Engine::Dot;
    case Settings::GraphvizEngine::Wasm: return Graphviz::Engine::Wasm;
    default: return Graphviz::Engine::Auto;
    }
}

NSString *MCGraphvizDrawer(void) {
    const Graphviz::Engine engine = MCEngine();
    const BOOL dot = engine != Graphviz::Engine::Wasm && MCGraphvizDotPath() != nil;
    const BOOL js = engine != Graphviz::Engine::Dot && MCGraphvizJsPath() != nil;
    const std::string d = Graphviz::drawer(engine, dot, js);
    return d.empty() ? nil : NSFromStd(d);
}

int MCGraphvizDrawerState(void) {
    NSString *d = MCGraphvizDrawer();
    if ([d isEqualToString:@(Graphviz::kDrawerDot)]) return 4;
    if (d) return 3;
    if (MCGraphvizDownloading()) return 1;
    return gVizProblem ? 2 : 0;
}

NSString *MCGraphvizMissingNote(NSString **linkText) {
    *linkText = nil;
    if (MCGraphvizDrawer()) return nil;
    if (MCEngine() == Graphviz::Engine::Dot)
        return @"graphviz.engine is dot, but Graphviz's dot command was not found "
               @"(brew install graphviz), so the graph is not drawn.";
    if (MCGraphvizDownloading()) return @"Downloading Graphviz, which draws the graph…";
    if (NSString *problem = MCGraphvizDownloadProblem()) {
        *linkText = @"Try again";
        return [NSString stringWithFormat:@"Graphviz could not be downloaded (%@). ", problem];
    }
    *linkText = @"Download Graphviz";
    return [NSString stringWithFormat:@"Graphviz's dot command is not installed. mutible can draw "
                                      @"the graph with Graphviz in WebAssembly instead (%.1f MB, "
                                      @"once; it runs with no network). ",
                                      Graphviz::kVizJsBytes / 1e6];
}

// ------------------------------------------------------- the web view
// The view that runs viz.js and makes PDFs of SVG: never in a window, a
// data store that keeps nothing, every load refused but the empty page it
// starts with (by its navigation delegate, and by a content rule list for
// what a page fetches itself). viz.js goes in as a script the first time
// it is needed.
@interface MCGraphvizWeb : NSObject <WKNavigationDelegate>
+ (instancetype)shared;
- (void)drawSource:(NSString *)source done:(void (^)(NSString *svg, NSString *errors))done;
- (void)pdfOfSvg:(NSString *)svg done:(void (^)(NSData *pdf, NSString *error))done;
@property(nonatomic, readonly) NSUInteger refused;
@end

@implementation MCGraphvizWeb {
    WKWebView *_web;
    BOOL _ready, _starting;
    NSString *_vizLoaded;   // the viz.js path the page has run, nil for none
    NSMutableArray *_waiting;
}

+ (instancetype)shared {
    static MCGraphvizWeb *web;
    if (!web) web = [MCGraphvizWeb new];
    return web;
}

- (void)whenReady:(void (^)(NSString *error))then {
    if (_ready) {
        then(nil);
        return;
    }
    if (!_waiting) _waiting = [NSMutableArray array];
    [_waiting addObject:[then copy]];
    if (_starting) return;
    _starting = YES;
    _vizLoaded = nil;
    NSString *rules = @"[{\"trigger\":{\"url-filter\":\".*\",\"resource-type\":[\"image\","
                      @"\"style-sheet\",\"script\",\"font\",\"raw\",\"svg-document\",\"media\","
                      @"\"popup\"]},\"action\":{\"type\":\"block\"}}]";
    __weak MCGraphvizWeb *weakSelf = self;
    [WKContentRuleListStore.defaultStore
        compileContentRuleListForIdentifier:@"mutible-graphviz-no-loads"
                     encodedContentRuleList:rules
                          completionHandler:^(WKContentRuleList *list, NSError *error) {
        MCGraphvizWeb *me = weakSelf;
        if (!me) return;
        if (!list) {
            [me started:error.localizedDescription ?: @"WebKit refused the rule list."];
            return;
        }
        WKWebViewConfiguration *config = [WKWebViewConfiguration new];
        config.websiteDataStore = WKWebsiteDataStore.nonPersistentDataStore;
        [config.userContentController addContentRuleList:list];
        me->_web = [[WKWebView alloc] initWithFrame:NSMakeRect(0, 0, 1200, 900) configuration:config];
        @try {
            [me->_web setValue:@NO forKey:@"drawsBackground"];   // a PDF without a white page
        } @catch (NSException *e) {
            (void)e;
        }
        me->_web.navigationDelegate = me;
        // The <base> only gives the page an address to read against: viz.js
        // makes its own address from the page's (new URL("viz-global.js",
        // document.baseURI)), which throws for about:blank. It loads
        // nothing from it (its WebAssembly is inside the script), and the
        // rule list would refuse it if it tried.
        [me->_web loadHTMLString:@"<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
                                 @"<base href=\"https://mutible.invalid/\"><style>"
                                 @"html,body{margin:0;padding:0;background:transparent}"
                                 @"</style></head><body></body></html>"
                         baseURL:nil];
    }];
}

- (void)started:(NSString *)error {
    _starting = NO;
    _ready = error == nil;
    NSArray *waiting = _waiting;
    _waiting = nil;
    for (void (^w)(NSString *) in waiting) w(error);
}

- (void)webView:(WKWebView *)webView
    decidePolicyForNavigationAction:(WKNavigationAction *)action
                    decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler {
    NSString *scheme = action.request.URL.scheme.lowercaseString;
    const BOOL blank = !_ready && (scheme.length == 0 || [scheme isEqualToString:@"about"]);
    if (!blank) _refused++;
    decisionHandler(blank ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation {
    if (_starting) [self started:nil];
}

- (void)webView:(WKWebView *)webView didFailNavigation:(WKNavigation *)navigation withError:(NSError *)error {
    if (_starting) [self started:error.localizedDescription ?: @"The drawing page did not load."];
}

- (void)webView:(WKWebView *)webView didFailProvisionalNavigation:(WKNavigation *)navigation
      withError:(NSError *)error {
    if (_starting) [self started:error.localizedDescription ?: @"The drawing page did not load."];
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)webView {
    _ready = NO;
    _vizLoaded = nil;
}

// The page with viz.js run in it.
- (void)whenVizReady:(void (^)(NSString *error))then {
    __weak MCGraphvizWeb *weakSelf = self;
    [self whenReady:^(NSString *error) {
        MCGraphvizWeb *me = weakSelf;
        if (error || !me) {
            then(error ?: @"viz.js is not there");
            return;
        }
        NSString *path = MCGraphvizJsPath();
        if (!path) {
            then(@"viz.js is not there");
            return;
        }
        if ([me->_vizLoaded isEqualToString:path]) {
            then(nil);
            return;
        }
        NSData *data = [NSData dataWithContentsOfFile:path];
        NSString *script = data ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
        if (!script.length) {
            then(@"viz.js could not be read");
            return;
        }
        [me->_web evaluateJavaScript:[script stringByAppendingString:@"\n;typeof Viz"]
                   completionHandler:^(id result, NSError *jsError) {
            MCGraphvizWeb *again = weakSelf;
            if (!again) return;
            if (jsError || ![result isEqual:@"object"]) {
                then(jsError.localizedDescription ?: @"viz.js did not start");
                return;
            }
            again->_vizLoaded = path;
            then(nil);
        }];
    }];
}

- (void)drawSource:(NSString *)source done:(void (^)(NSString *svg, NSString *errors))done {
    __weak MCGraphvizWeb *weakSelf = self;
    [self whenVizReady:^(NSString *error) {
        MCGraphvizWeb *me = weakSelf;
        if (error || !me) {
            done(nil, [@"Error: " stringByAppendingString:error ?: @"viz.js is not there"]);
            return;
        }
        [me->_web callAsyncJavaScript:NSFromStd(Graphviz::vizScript())
                            arguments:@{@"source": source,
                                        @"engine": NSFromStd(Graphviz::layoutEngine(source.UTF8String ?: ""))}
                              inFrame:nil
                       inContentWorld:WKContentWorld.pageWorld
                    completionHandler:^(id result, NSError *jsError) {
            NSDictionary *r = [result isKindOfClass:NSDictionary.class] ? result : nil;
            if (jsError || !r) {
                done(nil, [@"Error: " stringByAppendingString:
                    jsError.userInfo[@"WKJavaScriptExceptionMessage"] ?: jsError.localizedDescription ?:
                    @"viz.js drew nothing"]);
                return;
            }
            NSString *svg = [r[@"svg"] isKindOfClass:NSString.class] ? r[@"svg"] : nil;
            NSString *errors = [r[@"errors"] isKindOfClass:NSString.class] ? r[@"errors"] : @"";
            if (svg.length) svg = NSFromStd(Graphviz::svgElement(svg.UTF8String ?: ""));
            done([r[@"ok"] boolValue] && svg.length ? svg : nil, errors);
        }];
    }];
}

- (void)pdfOfSvg:(NSString *)svg done:(void (^)(NSData *pdf, NSString *error))done {
    double w = 0, h = 0;
    Graphviz::viewBoxSize(svg.UTF8String ?: "", &w, &h);
    __weak MCGraphvizWeb *weakSelf = self;
    [self whenReady:^(NSString *error) {
        MCGraphvizWeb *me = weakSelf;
        if (error || !me) {
            done(nil, error ?: @"the drawing view is not there");
            return;
        }
        // Room for the whole picture, so none of it is cut off.
        [me->_web setFrameSize:NSMakeSize(MAX(1200, w + 40), MAX(900, h + 40))];
        NSString *body = @"document.body.innerHTML = svg;"
                         @"const s = document.body.querySelector('svg');"
                         @"if (!s) return null;"
                         @"if (w > 0 && h > 0) { s.setAttribute('width', w + 'px'); s.setAttribute('height', h + 'px'); }"
                         @"s.style.display = 'block';"
                         @"const r = s.getBoundingClientRect();"
                         @"return {x: r.left + scrollX, y: r.top + scrollY, width: r.width, height: r.height};";
        [me->_web callAsyncJavaScript:body arguments:@{@"svg": svg, @"w": @(w), @"h": @(h)}
                              inFrame:nil inContentWorld:WKContentWorld.pageWorld
                    completionHandler:^(id result, NSError *jsError) {
            NSDictionary *place = [result isKindOfClass:NSDictionary.class] ? result : nil;
            const NSRect rect = NSMakeRect([place[@"x"] doubleValue], [place[@"y"] doubleValue],
                                           [place[@"width"] doubleValue], [place[@"height"] doubleValue]);
            MCGraphvizWeb *again = weakSelf;
            if (jsError || !place || rect.size.width <= 0 || rect.size.height <= 0 || !again) {
                done(nil, jsError.localizedDescription ?: @"the graph has no size");
                return;
            }
            WKPDFConfiguration *pdf = [WKPDFConfiguration new];
            pdf.rect = rect;
            [again->_web createPDFWithConfiguration:pdf completionHandler:^(NSData *data, NSError *pdfError) {
                if (!data.length) done(nil, pdfError.localizedDescription ?: @"WebKit made no picture of the graph");
                else done(data, nil);
            }];
        }];
    }];
}

@end

NSUInteger MCGraphvizWebLoadsRefused(void) { return [MCGraphvizWeb shared].refused; }

void MCGraphvizPdfOfSvg(NSString *svg, void (^done)(NSData *pdf, NSString *error)) {
    [[MCGraphvizWeb shared] pdfOfSvg:svg done:done];
}

// ------------------------------------------------------------- dot
// Runs dot on one graph, off the main thread: the SVG, or nil with *errors
// (its stderr, or what went wrong). The graph goes in on stdin from a
// scratch file; its own process group, killed at the time limit.
static NSString *MCRunDot(NSString *dot, NSString *source, NSString **errors) {
    NSString *dir = [NSTemporaryDirectory() stringByAppendingPathComponent:
        [NSString stringWithFormat:@"Mutible-graphviz-%d-%@", (int)getpid(), NSUUID.UUID.UUIDString]];
    NSFileManager *fm = [NSFileManager defaultManager];
    if (![fm createDirectoryAtPath:dir withIntermediateDirectories:YES
                        attributes:@{NSFilePosixPermissions: @0700} error:nil]) {
        *errors = @"Error: could not make a scratch folder";
        return nil;
    }
    NSString *in = [dir stringByAppendingPathComponent:@"graph.gv"];
    [source writeToFile:in atomically:NO encoding:NSUTF8StringEncoding error:nil];
    std::vector<std::string> args = {dot.fileSystemRepresentation};
    for (const std::string &a : Graphviz::dotArguments(Graphviz::layoutEngine(source.UTF8String ?: ""))) args.push_back(a);
    std::vector<char *> argv;
    for (std::string &a : args) argv.push_back(&a[0]);
    argv.push_back(nullptr);
    std::vector<std::string> env;
    std::string path = "/usr/bin:/bin:/usr/sbin:/sbin";
    for (const std::string &e : ProcessEnv::current()->entries) {   // the snapshot: off the main thread
        if (e.compare(0, 5, "PATH=") == 0) path = e.substr(5);
        else env.push_back(e);
    }
    for (NSString *d in MCSearchDirs()) path += std::string(":") + d.fileSystemRepresentation;
    env.push_back("PATH=" + path);
    std::vector<char *> envp;
    for (std::string &e : env) envp.push_back(&e[0]);
    envp.push_back(nullptr);

    int outFD[2], errFD[2];
    if (pipe(outFD) != 0) {
        *errors = @"Error: could not start dot";
        [fm removeItemAtPath:dir error:nil];
        return nil;
    }
    if (pipe(errFD) != 0) {
        close(outFD[0]);
        close(outFD[1]);
        *errors = @"Error: could not start dot";
        [fm removeItemAtPath:dir error:nil];
        return nil;
    }
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_addopen(&fa, 0, in.fileSystemRepresentation, O_RDONLY, 0);
    posix_spawn_file_actions_adddup2(&fa, outFD[1], 1);
    posix_spawn_file_actions_adddup2(&fa, errFD[1], 2);
    for (int fd : {outFD[0], outFD[1], errFD[0], errFD[1]}) posix_spawn_file_actions_addclose(&fa, fd);
    posix_spawn_file_actions_addchdir_np(&fa, dir.fileSystemRepresentation);
    posix_spawnattr_t attr;
    posix_spawnattr_init(&attr);
    posix_spawnattr_setpgroup(&attr, 0);
    posix_spawnattr_setflags(&attr, POSIX_SPAWN_SETPGROUP | POSIX_SPAWN_CLOEXEC_DEFAULT);
    pid_t pid = 0;
    const int rc = posix_spawn(&pid, argv[0], &fa, &attr, argv.data(), envp.data());
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&attr);
    close(outFD[1]);
    close(errFD[1]);
    if (rc != 0) {
        close(outFD[0]);
        close(errFD[0]);
        [fm removeItemAtPath:dir error:nil];
        *errors = [NSString stringWithFormat:@"Error: could not start dot: %s", strerror(rc)];
        return nil;
    }
    std::string out, err;
    const NSTimeInterval deadline = NSDate.timeIntervalSinceReferenceDate + Graphviz::kDotSeconds;
    BOOL timedOut = NO;
    bool outOpen = true, errOpen = true;
    while (outOpen || errOpen) {
        const NSTimeInterval left = deadline - NSDate.timeIntervalSinceReferenceDate;
        if (left <= 0) { timedOut = YES; break; }
        struct pollfd p[2] = {{outOpen ? outFD[0] : -1, POLLIN, 0}, {errOpen ? errFD[0] : -1, POLLIN, 0}};
        const int r = poll(p, 2, (int)MIN(left * 1000, 1000.0));
        if (r < 0 && errno == EINTR) continue;
        if (r <= 0) continue;
        char buf[16384];
        for (int k = 0; k < 2; k++) {
            if (!(p[k].revents & (POLLIN | POLLHUP | POLLERR))) continue;
            const ssize_t n = read(k ? errFD[0] : outFD[0], buf, sizeof buf);
            if (n < 0 && errno == EINTR) continue;
            if (n <= 0) {
                (k ? errOpen : outOpen) = false;
                continue;
            }
            std::string &to = k ? err : out;
            if (to.size() < (k ? 65536u : 64u * 1024 * 1024)) to.append(buf, (size_t)n);
        }
    }
    close(outFD[0]);
    close(errFD[0]);
    int status = 0;
    if (timedOut) {
        kill(-pid, SIGTERM);
        for (int i = 0; i < 20 && waitpid(pid, &status, WNOHANG) == 0; i++) usleep(100000);
        kill(-pid, SIGKILL);
    }
    while (waitpid(pid, &status, 0) < 0 && errno == EINTR) {}
    kill(-pid, SIGKILL);
    [fm removeItemAtPath:dir error:nil];
    if (timedOut) {
        *errors = [NSString stringWithFormat:@"Error: dot did not finish within %d seconds",
                                             Graphviz::kDotSeconds];
        return nil;
    }
    const std::string svg = Graphviz::svgElement(out);
    if (!WIFEXITED(status) || WEXITSTATUS(status) != 0 || svg.empty()) {
        *errors = err.empty() ? [NSString stringWithFormat:@"Error: dot failed (exit status %d)",
                                                            WIFEXITED(status) ? WEXITSTATUS(status) : -1]
                              : NSFromStd(err);
        return nil;
    }
    *errors = NSFromStd(err);
    return NSFromStd(svg);
}

// --------------------------------------------------------- the store
// What is known of a graph, by its key: its SVG, or its drawer's
// complaint. Kept in memory only, at most kKept of them.
static const NSUInteger kKept = 64;
static NSMutableDictionary<NSString *, NSArray *> *gDrawn;   // key -> @[svg or NSNull, problem]
static NSMutableArray<NSString *> *gDrawnOrder;
static NSMutableDictionary<NSString *, NSMutableArray *> *gWaiting;   // key -> done blocks
static dispatch_queue_t gDotQueue;
static NSUInteger gDraws;

NSUInteger MCGraphvizDrawsMade(void) { return gDraws; }

static void MCGraphvizSetUp(void) {
    if (gDrawn) return;
    gDrawn = [NSMutableDictionary dictionary];
    gDrawnOrder = [NSMutableArray array];
    gWaiting = [NSMutableDictionary dictionary];
    gDotQueue = dispatch_queue_create("mutible.graphviz", DISPATCH_QUEUE_SERIAL);
}

static NSString *MCKeyFor(NSString *source, NSString *drawer) {
    return NSFromStd(Graphviz::key(source.UTF8String ?: "", drawer.UTF8String ?: ""));
}

NSString *MCGraphvizCachedSvg(NSString *source) {
    MCGraphvizSetUp();
    NSString *drawer = MCGraphvizDrawer();
    if (!drawer) return nil;
    NSArray *got = gDrawn[MCKeyFor(source, drawer)];
    return [got.firstObject isKindOfClass:NSString.class] ? got.firstObject : nil;
}

static void MCSettle(NSString *key, NSString *drawer, NSString *svg, NSString *problem) {
    gDraws++;
    gDrawn[key] = @[svg ?: (id)NSNull.null, problem ?: @""];
    [gDrawnOrder removeObject:key];
    [gDrawnOrder addObject:key];
    while (gDrawnOrder.count > kKept) {
        [gDrawn removeObjectForKey:gDrawnOrder.firstObject];
        [gDrawnOrder removeObjectAtIndex:0];
    }
    NSArray *waiters = gWaiting[key];
    [gWaiting removeObjectForKey:key];
    for (void (^w)(NSString *, NSString *, NSString *) in waiters) w(svg, problem, drawer);
}

void MCGraphvizDrawSvg(NSString *source, void (^done)(NSString *svg, NSString *problem, NSString *drawer)) {
    MCGraphvizSetUp();
    NSString *drawer = MCGraphvizDrawer();
    if (!drawer) {
        done(nil, nil, nil);
        return;
    }
    NSString *key = MCKeyFor(source, drawer);
    if (NSArray *got = gDrawn[key]) {
        [gDrawnOrder removeObject:key];
        [gDrawnOrder addObject:key];
        done([got[0] isKindOfClass:NSString.class] ? got[0] : nil, got[1], drawer);
        return;
    }
    if (NSMutableArray *w = gWaiting[key]) {
        [w addObject:[done copy]];
        return;
    }
    gWaiting[key] = [NSMutableArray arrayWithObject:[done copy]];
    if ([drawer isEqualToString:@(Graphviz::kDrawerDot)]) {
        NSString *dot = MCGraphvizDotPath();
        NSString *copy = [source copy];
        dispatch_async(gDotQueue, ^{
            NSString *errors = nil;
            NSString *svg = MCRunDot(dot, copy, &errors);
            dispatch_async(dispatch_get_main_queue(), ^{ MCSettle(key, drawer, svg, errors); });
        });
        return;
    }
    [[MCGraphvizWeb shared] drawSource:source done:^(NSString *svg, NSString *errors) {
        MCSettle(key, drawer, svg, errors);
    }];
}
