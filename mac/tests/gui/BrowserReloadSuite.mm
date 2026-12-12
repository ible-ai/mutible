// BrowserReloadSuite.mm — `make guitest SUITES=browser_reload`: the browser
// pane's pages follow their files (BrowserReload.h, PageReload.h; round 13,
// task 10, where an agent rewrote its dashboard and the pane kept the old
// one). A file page reloads when its file, a script or stylesheet it
// loaded, or a data file beside it changes, where it was scrolled, the
// keyboard left where it was; a change to anything else does not reload
// it. A page from a server on this Mac reloads when a file under the
// window's folder ending in one of its paths changes (its page, a file it
// fetched), unless its own dev server reloads it (Vite's client); a tab
// let go is no longer watched.
//
// The server is a small one inside this process, on 127.0.0.1 at a port
// the system picks, serving the suite's dash folder, so nothing touches
// the network and nothing is left running. It works in a window of its own.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "Browser.h"
#import "BrowserReload.h"
#import "ControlServer.h"
#import <WebKit/WebKit.h>
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

namespace {

NSString *gDir;    // the window's folder
NSString *gSite;   // what the server serves: gDir/dash
int gPort;
int gListen = -1;

NSString *F(NSString *name) { return [gDir stringByAppendingPathComponent:name]; }
NSString *U(NSString *name) { return [NSURL fileURLWithPath:F(name)].absoluteString; }
NSString *Served(NSString *path) {
    return [NSString stringWithFormat:@"http://127.0.0.1:%d%@", gPort, path];
}
NSString *Real(NSString *path) {
    char buf[PATH_MAX];
    return realpath(path.fileSystemRepresentation, buf) ? @(buf) : path;
}

WKWebView *ShownWeb(BrowserView *b) { return [b valueForKey:@"web"]; }
MCBrowserReload *Reloader(BrowserView *b) { return [b valueForKey:@"pageReload"]; }

// The dashboard: a title and heading, a stylesheet, a script beside it
// that fills #n, a data file it fetches into #j (over http only), and room
// to scroll.
NSString *Dashboard(NSString *title) {
    return [NSString stringWithFormat:
        @"<html><head><title>%@</title><link rel=stylesheet href='style.css'></head>"
        @"<body><h1>%@</h1><p id=n>?</p><p id=j>-</p>"
        @"<div style='height:5000px'></div>"
        @"<script src='data.js'></script>"
        @"<script>fetch('data.json').then(function (r) { return r.json(); })"
        @".then(function (d) { document.getElementById('j').textContent = 'j' + d.j; })"
        @".catch(function () {});</script></body></html>", title, title];
}
NSString *DataScript(int n) {
    return [NSString stringWithFormat:@"document.getElementById('n').textContent = '%d';\n", n];
}

// What the page says: its title, #n and #j.
NSString *const kState =
    @"document.title + ' ' + document.getElementById('n').textContent + ' ' + "
    @"document.getElementById('j').textContent";

EditorController *gC;   // the suite's window

// Reads `js` in the page on show every 100 ms until it says `want`, or
// the deadline passes; either way the check prints what it read last.
void PollPage(NSString *js, NSString *want, NSTimeInterval deadline, NSString *last,
              MCGuiDone done) {
    void (^seen)(NSString *) = ^(NSString *now) {
        if ([now isEqualToString:want] || NSProcessInfo.processInfo.systemUptime > deadline) {
            GCHECK_EQ_STR(now, want);
            done();
            return;
        }
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.1 * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{ PollPage(js, want, deadline, now, done); });
    };
    WKWebView *w = ShownWeb(gC.browser);
    if (!w || w.isLoading) {
        seen(last);
        return;
    }
    [w evaluateJavaScript:js completionHandler:^(id value, NSError *error) {
        (void)error;
        seen(value ? [NSString stringWithFormat:@"%@", value] : @"(nil)");
    }];
}

void WaitForPage(NSString *what, NSString *js, NSString *want) {
    MCGuiAsync(what, 30, ^(MCGuiDone done) {
        PollPage(js, want, NSProcessInfo.processInfo.systemUptime + 20 * MCGuiWaitScale(),
                 @"(nothing read)", done);
    });
}

// ------------------------------------------------------- the HTTP server
// HTTP/1.0, one request a connection: a file under gSite, or 404.
void Serve(int fd) {
    std::string req;
    char buf[4096];
    while (req.find("\r\n\r\n") == std::string::npos && req.size() < 65536) {
        ssize_t n = read(fd, buf, sizeof buf);
        if (n <= 0) break;
        req.append(buf, (size_t)n);
    }
    std::string path = "/";
    size_t sp = req.find(' ');
    if (sp != std::string::npos) {
        size_t sp2 = req.find(' ', sp + 1);
        path = req.substr(sp + 1, sp2 == std::string::npos ? std::string::npos : sp2 - sp - 1);
    }
    path = path.substr(0, path.find('?'));
    if (path == "/") path = "/index.html";
    NSData *body = nil;
    if (path.find("..") == std::string::npos)
        body = [NSData dataWithContentsOfFile:[gSite stringByAppendingString:@(path.c_str())]];
    NSString *p = @(path.c_str());
    NSString *type = [p hasSuffix:@".css"]  ? @"text/css"
                   : [p hasSuffix:@".json"] ? @"application/json"
                   : ([p hasSuffix:@".js"] || [p containsString:@"@vite"]) ? @"text/javascript"
                                                                           : @"text/html";
    int status = body ? 200 : 404;
    if (!body) body = [@"<html><head><title>Not found</title></head><body>No such page</body></html>"
                       dataUsingEncoding:NSUTF8StringEncoding];
    NSString *head = [NSString stringWithFormat:
        @"HTTP/1.0 %d %@\r\nContent-Type: %@; charset=utf-8\r\nContent-Length: %lu\r\n"
        @"Cache-Control: no-store\r\nConnection: close\r\n\r\n",
        status, status == 200 ? @"OK" : @"Not Found", type, (unsigned long)body.length];
    NSMutableData *out = [[head dataUsingEncoding:NSUTF8StringEncoding] mutableCopy];
    [out appendData:body];
    size_t off = 0;
    while (off < out.length) {
        ssize_t n = write(fd, (const char *)out.bytes + off, out.length - off);
        if (n <= 0) break;
        off += (size_t)n;
    }
    close(fd);
}

bool StartServer() {
    gListen = socket(AF_INET, SOCK_STREAM, 0);
    int on = 1;
    setsockopt(gListen, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
    struct sockaddr_in a = {};
    a.sin_family = AF_INET;
    a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    if (bind(gListen, (struct sockaddr *)&a, sizeof a) != 0 || listen(gListen, 64) != 0)
        return false;
    socklen_t len = sizeof a;
    getsockname(gListen, (struct sockaddr *)&a, &len);
    gPort = ntohs(a.sin_port);
    const int listener = gListen;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
        for (;;) {
            int fd = accept(listener, nullptr, nullptr);
            if (fd < 0) {
                if (errno == EINTR) continue;
                return;   // closed at the end
            }
            setsockopt(fd, SOL_SOCKET, SO_NOSIGPIPE, &on, sizeof on);
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ Serve(fd); });
        }
    });
    return true;
}

void StopServer() {
    if (gListen < 0) return;
    shutdown(gListen, SHUT_RDWR);
    close(gListen);
    gListen = -1;
}

}  // namespace

MC_GUI_SUITE(browser_reload) {
    __block EditorController *c = nil;
    gDir = [MCGuiScratch() stringByAppendingPathComponent:@"browser-reload"];
    gSite = [gDir stringByAppendingPathComponent:@"dash"];

    MCGuiStep(@"a dashboard, a window of the suite's own, its page in the browser", ^{
        MCGuiWriteFile(F(@"dash/index.html"), Dashboard(@"Old"));
        MCGuiWriteFile(F(@"dash/style.css"), @"body { color: rgb(1, 2, 3); }\n");
        MCGuiWriteFile(F(@"dash/data.js"), DataScript(1));
        MCGuiWriteFile(F(@"dash/data.json"), @"{\"j\": 1}\n");
        MCGuiWriteFile(F(@"notes.txt"), @"notes\n");
        [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:gDir];
        c = gC = MCGuiController();
        MCGuiSetKeyWindow(c.window);
        GCHECK([c showFile:F(@"notes.txt")]);
        [c toggleBrowser:nil];
        GCHECK(c.browser != nil && Reloader(c.browser) != nil);
        [c.browser navigateToString:U(@"dash/index.html")];
    });
    WaitForPage(@"the file page loads", kState, @"Old 1 -");
    MCGuiWait(@"its folder is watched", 10, ^BOOL {
        return [Reloader(c.browser).watchedFolders isEqualToArray:@[Real(F(@"dash"))]];
    });
    MCGuiStep(@"the keyboard in the editor; the page scrolled down", ^{
        [c.window makeFirstResponder:c.textView];
        GCHECK(c.window.firstResponder == c.textView);
        GCHECK(Reloader(c.browser).reloads == 0);
        [ShownWeb(c.browser) evaluateJavaScript:@"window.scrollTo(0, 1500)" completionHandler:nil];
    });
    WaitForPage(@"it is scrolled", @"String(window.scrollY)", @"1500");

    // ------------------------------------------------------- a file page
    MCGuiStep(@"the agent rewrites the page", ^{
        MCGuiWriteFile(F(@"dash/index.html"), Dashboard(@"New"));
    });
    WaitForPage(@"the new version shows by itself", kState, @"New 1 -");
    WaitForPage(@"where it was scrolled", @"String(window.scrollY)", @"1500");
    MCGuiStep(@"a reload (two at most: the write may come as two batches), and the keyboard stayed in the editor", ^{
        MCGuiNote(@"reloads after the page's rewrite: %lu", (unsigned long)Reloader(c.browser).reloads);
        GCHECK(Reloader(c.browser).reloads >= 1 && Reloader(c.browser).reloads <= 2);
        GCHECK(c.window.firstResponder == c.textView);
        MCGuiSnapshot(c.browser, @"browser-reload-file");
    });
    MCGuiStep(@"a stylesheet it loaded changes", ^{
        MCGuiWriteFile(F(@"dash/style.css"), @"body { color: rgb(4, 5, 6); }\n");
    });
    WaitForPage(@"the new style shows", @"getComputedStyle(document.body).color", @"rgb(4, 5, 6)");
    MCGuiStep(@"a script beside it changes", ^{ MCGuiWriteFile(F(@"dash/data.js"), DataScript(2)); });
    WaitForPage(@"its new value shows", kState, @"New 2 -");
    __block NSUInteger before = 0;
    MCGuiStep(@"other files change: another page beside it, a note, the folder's own", ^{
        before = Reloader(c.browser).reloads;
        GCHECK(before >= 3);
        MCGuiWriteFile(F(@"dash/other.html"), @"<html><title>Other</title></html>");
        MCGuiWriteFile(F(@"dash/notes.md"), @"# notes\n");
        MCGuiWriteFile(F(@"notes.txt"), @"notes again\n");
    });
    MCGuiPause(1.5);   // a negative check: no reload comes in this time
    MCGuiStep(@"none of them reloaded the page", ^{
        GCHECK(Reloader(c.browser).reloads == before);
        GCHECK(c.window.firstResponder == c.textView);
    });

    // ------------------------------------------------- a page on a server
    MCGuiStep(@"the dashboard from a server on this Mac", ^{
        GCHECK(StartServer());
        [c.browser navigateToString:Served(@"/")];
    });
    WaitForPage(@"the served page loads, with the data it fetched", kState, @"New 2 j1");
    MCGuiWait(@"the window's folder is watched", 10, ^BOOL {
        return [Reloader(c.browser).watchedFolders isEqualToArray:@[Real(gDir)]];
    });
    MCGuiStep(@"the data file it fetched changes", ^{
        before = Reloader(c.browser).reloads;
        MCGuiWriteFile(F(@"dash/data.json"), @"{\"j\": 2}\n");
    });
    WaitForPage(@"the new data shows", kState, @"New 2 j2");
    MCGuiStep(@"the agent rewrites the served page", ^{
        GCHECK(Reloader(c.browser).reloads > before);
        MCGuiWriteFile(F(@"dash/index.html"), Dashboard(@"Served"));
    });
    WaitForPage(@"the new version shows", kState, @"Served 2 j2");
    MCGuiStep(@"a source file nothing served changes", ^{
        before = Reloader(c.browser).reloads;
        MCGuiWriteFile(F(@"src/orders.ts"), @"export const n = 1;\n");
    });
    MCGuiPause(1.5);   // a negative check: no reload comes in this time
    MCGuiStep(@"the page stayed", ^{
        GCHECK(Reloader(c.browser).reloads == before);
        GCHECK(c.window.firstResponder == c.textView);
    });

    // A dev server that reloads its pages itself is left to do it.
    MCGuiStep(@"a page with Vite's client", ^{
        MCGuiWriteFile(F(@"dash/@vite/client"), @"window.viteClient = true;\n");
        MCGuiWriteFile(F(@"dash/hot.html"),
                       @"<html><head><title>Hot</title><script src='/@vite/client'></script>"
                       @"</head><body>hot</body></html>");
        [c.browser navigateToString:Served(@"/hot.html")];
    });
    WaitForPage(@"it loads", @"document.title", @"Hot");
    MCGuiWait(@"nothing is watched for it", 10, ^BOOL {
        return Reloader(c.browser).watchedFolders.count == 0;
    });
    MCGuiStep(@"its file changes", ^{
        before = Reloader(c.browser).reloads;
        MCGuiWriteFile(F(@"dash/hot.html"), @"<html><head><title>Hot 2</title></head></html>");
    });
    MCGuiPause(1.5);   // a negative check: no reload comes in this time
    MCGuiStep(@"it was not reloaded", ^{
        GCHECK(Reloader(c.browser).reloads == before);
        GCHECK_EQ_STR(ShownWeb(c.browser).title, @"Hot");
    });

    // ---------------------------------------------------- a tab let go
    MCGuiStep(@"back to the dashboard, then its tab closes: nothing is watched", ^{
        [c.browser navigateToString:U(@"dash/index.html")];
    });
    MCGuiWait(@"the dashboard's folder is watched again", 20, ^BOOL {
        return [Reloader(c.browser).watchedFolders isEqualToArray:@[Real(F(@"dash"))]];
    });
    MCGuiStep(@"closing the last tab hides the pane and stops watching", ^{
        [c.browser closeTab:0];
        GCHECK(!c.browserVisible);
        GCHECK(Reloader(c.browser).watchedFolders.count == 0);
    });

    MCGuiStep(@"the server stops and the suite's window closes", ^{
        StopServer();
        [c.window close];
        c = gC = nil;
        MCGuiSetKeyWindow(nil);
    });
}
