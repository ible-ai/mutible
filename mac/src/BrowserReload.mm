// BrowserReload.mm — see BrowserReload.h.
#import "BrowserReload.h"
#import "Browser.h"   // MCWebView
#include "PageReload.h"
#include <CoreServices/CoreServices.h>
#include <stdlib.h>

// A path as the disk spells it (FSEvents names /private/tmp, not /tmp);
// the path itself when it cannot be resolved (it is gone).
static std::string MCRealPath(const std::string &path) {
    if (path.empty()) return path;
    char buf[PATH_MAX];
    return realpath(path.c_str(), buf) ? std::string(buf) : path;
}

// What a page is, as PageReload describes it, for the address it had.
@interface MCReloadPage : NSObject {
@public
    PageReload::Page page;
}
@property(nonatomic, copy) NSString *url;
@end
@implementation MCReloadPage
@end

// Where a page was scrolled before a reload of ours, put back once it loads.
@interface MCReloadPlace : NSObject
@property(nonatomic, copy) NSString *url;
@property(nonatomic) double x, y;
@property(nonatomic) BOOL loading;   // the reload is on its way
@end
@implementation MCReloadPlace
@end

@implementation MCBrowserReload {
    NSArray<WKWebView *> * (^_pages)(void);
    NSString * (^_root)(void);
    NSMapTable<WKWebView *, MCReloadPage *> *_described;
    NSMapTable<WKWebView *, MCReloadPlace *> *_places;
    std::vector<std::string> _folders;
    FSEventStreamRef _stream;
    NSUInteger _reloads;
}

- (instancetype)initWithPages:(NSArray<WKWebView *> * (^)(void))pages
                         root:(NSString * (^)(void))root {
    if ((self = [super init])) {
        _pages = [pages copy];
        _root = [root copy];
        _described = [NSMapTable weakToStrongObjectsMapTable];
        _places = [NSMapTable weakToStrongObjectsMapTable];
    }
    return self;
}

- (void)dealloc { [self stopStream]; }

- (void)stop {
    [self stopStream];
    _folders.clear();
    _pages = nil;
}

- (NSUInteger)reloads { return _reloads; }

- (NSArray<NSString *> *)watchedFolders {
    NSMutableArray *out = [NSMutableArray array];
    for (const std::string &f : _folders) [out addObject:@(f.c_str())];
    return out;
}

- (std::string)rootPath {
    NSString *root = _root ? _root() : nil;
    return root.length ? MCRealPath(root.fileSystemRepresentation) : std::string();
}

// The page as PageReload reads it, its files as the disk spells them.
static PageReload::Page MCDescribe(NSString *url, NSArray *resources) {
    std::vector<std::string> rs;
    for (id r in resources)
        if ([r isKindOfClass:NSString.class]) rs.push_back([r UTF8String] ?: "");
    PageReload::Page page = PageReload::describe(url.UTF8String ?: "", rs);
    if (page.kind == PageReload::Kind::File) {
        page.file = MCRealPath(page.file);
        for (std::string &f : page.files) f = MCRealPath(f);
    }
    return page;
}

// The entry for the page's address now: a new address is described from
// the address alone until its resources are read.
- (MCReloadPage *)entryFor:(WKWebView *)web {
    NSString *url = web.URL.absoluteString ?: @"";
    MCReloadPage *e = [_described objectForKey:web];
    if (e && [e.url isEqualToString:url]) return e;
    e = [MCReloadPage new];
    e.url = url;
    e->page = MCDescribe(url, nil);
    [_described setObject:e forKey:web];
    return e;
}

- (void)pagesChanged {
    if (!_pages) return;
    const std::string root = [self rootPath];
    std::vector<std::string> all;
    for (WKWebView *web in _pages()) {
        const std::vector<std::string> f = PageReload::watchFolders([self entryFor:web]->page, root);
        all.insert(all.end(), f.begin(), f.end());
    }
    std::vector<std::string> folders = PageReload::mergeFolders(all);
    for (std::string &f : folders) f = MCRealPath(f);
    folders = PageReload::mergeFolders(folders);
    if (folders == _folders && (_stream || folders.empty())) return;
    _folders = folders;
    [self stopStream];
    if (!_folders.empty()) [self startStream];
}

// ------------------------------------------------------------ the stream
static void MCReloadCallback(ConstFSEventStreamRef stream, void *info, size_t n, void *paths,
                             const FSEventStreamEventFlags flags[],
                             const FSEventStreamEventId ids[]) {
    (void)stream; (void)ids;
    MCBrowserReload *me = (__bridge MCBrowserReload *)info;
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
    for (const std::string &f : _folders) [paths addObject:@(f.c_str())];
    FSEventStreamContext ctx = {0, (__bridge void *)self, NULL, NULL, NULL};
    _stream = FSEventStreamCreate(NULL, &MCReloadCallback, &ctx, (__bridge CFArrayRef)paths,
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

// What the page loaded, read from it (its Resource Timing entries, in the
// client's own world), and the page described again with it; `done` gets
// nil when the page has moved on meanwhile.
- (void)readPage:(WKWebView *)web done:(void (^)(MCReloadPage *))done {
    NSString *url = web.URL.absoluteString ?: @"";
    __weak MCBrowserReload *weakSelf = self;
    __weak WKWebView *weakWeb = web;
    [web callAsyncJavaScript:@"return performance.getEntriesByType('resource')"
                             @".map(function (e) { return e.name; });"
                   arguments:nil
                     inFrame:nil
              inContentWorld:WKContentWorld.defaultClientWorld
           completionHandler:^(id value, NSError *error) {
        (void)error;
        MCBrowserReload *me = weakSelf;
        WKWebView *w = weakWeb;
        if (!me || !w || ![w.URL.absoluteString ?: @"" isEqualToString:url]) {
            done(nil);
            return;
        }
        MCReloadPage *e = [MCReloadPage new];
        e.url = url;
        e->page = MCDescribe(url, [value isKindOfClass:NSArray.class] ? value : nil);
        [me->_described setObject:e forKey:w];
        done(e);
    }];
}

// Files changed: each page that may follow files reads what it loaded (a
// file it fetched since counts too), and reloads when one of them is
// among the changes.
- (void)filesChanged:(const std::vector<std::string> &)files {
    if (!_pages) return;
    const std::string root = [self rootPath];
    const std::vector<std::string> changed = files;   // a copy for the blocks, not the reference
    __weak MCBrowserReload *weakSelf = self;
    for (WKWebView *web in _pages()) {
        // A page loading is left alone: its address is already the new
        // page's while the old one still answers, and a reload then
        // cancelled a navigation the user had asked for (browser_reload).
        if (web.isLoading || [self entryFor:web]->page.kind == PageReload::Kind::None) continue;
        __weak WKWebView *weakWeb = web;
        [self readPage:web done:^(MCReloadPage *e) {
            MCBrowserReload *me = weakSelf;
            WKWebView *w = weakWeb;
            if (!me || !w || !e) return;
            for (const std::string &f : changed)
                if (PageReload::reloads(e->page, f, root)) {
                    [me reload:w];
                    break;
                }
            [me pagesChanged];   // its files may be in other folders now
        }];
    }
}

// ------------------------------------------------- reloading, in place
- (void)reload:(WKWebView *)web {
    _reloads++;
    if ([web isKindOfClass:MCWebView.class]) ((MCWebView *)web).toolbarNavigation = NO;
    MCReloadPlace *place = [_places objectForKey:web];
    if (place.loading) {
        // A reload of ours still on its way: the place read before it stays.
        [web reloadFromOrigin];
        return;
    }
    NSString *url = web.URL.absoluteString;
    __weak MCBrowserReload *weakSelf = self;
    __weak WKWebView *weakWeb = web;
    [web evaluateJavaScript:@"[window.scrollX, window.scrollY]"
                    inFrame:nil
             inContentWorld:WKContentWorld.defaultClientWorld
          completionHandler:^(id value, NSError *error) {
        (void)error;
        MCBrowserReload *me = weakSelf;
        WKWebView *w = weakWeb;
        if (!me || !w) return;
        NSArray *xy = [value isKindOfClass:NSArray.class] ? value : nil;
        if (xy.count == 2 && [w.URL.absoluteString isEqualToString:url]) {
            MCReloadPlace *p = [MCReloadPlace new];
            p.url = url;
            p.x = [xy[0] doubleValue];
            p.y = [xy[1] doubleValue];
            p.loading = YES;
            [me->_places setObject:p forKey:w];
        }
        [w reloadFromOrigin];
    }];
}

// A page loaded: the folders of what it loaded are watched, and after a
// reload of ours its place goes back.
- (void)pageFinished:(WKWebView *)web {
    if ([self entryFor:web]->page.kind != PageReload::Kind::None) {
        __weak MCBrowserReload *weakSelf = self;
        [self readPage:web done:^(MCReloadPage *e) {
            if (e) [weakSelf pagesChanged];
        }];
    }
    MCReloadPlace *place = [_places objectForKey:web];
    if (!place.loading) return;
    place.loading = NO;
    if (![web.URL.absoluteString isEqualToString:place.url]) {
        [_places removeObjectForKey:web];
        return;
    }
    [self putBack:place in:web tries:0 held:0];
}

// The place goes back, and is looked at again every 100 ms until it has
// held for three looks in a row, at least half a second after the load (3
// seconds at most), as the HTML file's page does (HtmlPageView.mm): one
// scrollTo at the load's end was sometimes lost to layout not yet done or
// to WebKit's own restore. A page now shorter stops at its end.
- (void)putBack:(MCReloadPlace *)place in:(WKWebView *)web tries:(int)tries held:(int)held {
    if ([_places objectForKey:web] != place || place.loading) return;
    NSString *js = [NSString stringWithFormat:
        @"(function () {"
         "  var x = %f, y = %f;"
         "  var e = document.scrollingElement || document.documentElement;"
         "  var maxY = Math.max(0, e.scrollHeight - window.innerHeight);"
         "  var want = Math.min(y, maxY);"
         "  if (Math.abs(window.scrollY - want) > 1 || Math.abs(window.scrollX - x) > 1)"
         "    window.scrollTo(x, y);"
         "  return [window.scrollY, want];"
         "})()", place.x, place.y];
    __weak MCBrowserReload *weakSelf = self;
    __weak WKWebView *weakWeb = web;
    [web evaluateJavaScript:js inFrame:nil inContentWorld:WKContentWorld.defaultClientWorld
          completionHandler:^(id value, NSError *error) {
        (void)error;
        MCBrowserReload *me = weakSelf;
        WKWebView *w = weakWeb;
        if (!me || !w || [me->_places objectForKey:w] != place) return;
        NSArray *a = [value isKindOfClass:NSArray.class] ? value : nil;
        const BOOL there = a.count == 2 && fabs([a[0] doubleValue] - [a[1] doubleValue]) <= 1;
        const int nowHeld = there ? held + 1 : 0;
        if ((nowHeld >= 3 && tries >= 5) || tries >= 30) {
            [me->_places removeObjectForKey:w];
            return;
        }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.1 * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
            MCBrowserReload *s = weakSelf;
            WKWebView *v = weakWeb;
            if (s && v) [s putBack:place in:v tries:tries + 1 held:nowHeld];
        });
    }];
}

@end
