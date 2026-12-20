// BrowserDrivenSuite.mm — `make guitest SUITES=browser_driven`:
// browser.open-in's browser driven through its AppleScript dictionary
// (WebDrive.h, BrowserDriver.h). With the setting naming an app with a
// bundle id of the suite's own and browser.open-in.drive = on: a terminal
// link opens a tab of the window's own and brings it forward; the next
// link loads in that tab; a tab the user closed is replaced by a new one;
// a stylesheet the page loads (read from its HTML, served by a server
// inside this process) changing on disk reloads the tab, and a note does
// not even ask; an agent's `mutible browse` gets a tab of its own without
// bringing anything forward; browser.open-in.place = beside opens a window
// of its own at the bounds WebDrive::beside gives for the suite's window.
// Refused (-1743, the Automation prompt declined): the address opens the
// plain way, the status bar says so once, and no script is tried again
// until the settings change; browser.open-in.drive = off never drives.
//
// No script reaches an app: the harness swizzles NSAppleScript, records
// each script's source (MCGuiAppleScripts) and answers from FakeChromium
// below, a few lines that keep tabs as Chrome would. NSWorkspace's opening
// is swizzled as well (MCGuiOpenedInApps). Pages sent out never load; the
// server answers the driver's read of the page's HTML on 127.0.0.1.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "BrowserDriver.h"
#import "BrowserOpenIn.h"
#import "ControlCommands.h"
#import "ControlServer.h"
#include <arpa/inet.h>
#include <netinet/in.h>
#include <stdlib.h>
#include <string>
#include <sys/socket.h>
#include <unistd.h>

#include "WebDrive.h"

namespace {

NSString *const kFakeId = @"ai.ible.mutible.guitest.FakeChromium";

NSString *gDir;   // the window's folder, which the server serves
int gPort;
int gListen = -1;

NSString *F(NSString *name) { return [gDir stringByAppendingPathComponent:name]; }
NSString *Served(NSString *path) { return [NSString stringWithFormat:@"http://127.0.0.1:%d%@", gPort, path]; }
NSString *Real(NSString *path) {
    char buf[PATH_MAX];
    return realpath(path.fileSystemRepresentation, buf) ? @(buf) : path;
}
NSString *CLIPath() { return [MCGuiBuildDir() stringByAppendingPathComponent:@"mutible-cli"]; }
NSString *StatusText(EditorController *c) {
    NSTextField *f = [c valueForKey:@"statusLabel"];
    return f.stringValue ?: @"";
}
NSUInteger OutCount() { return MCGuiOpenedInApps().count; }
NSUInteger ScriptCount() { return MCGuiAppleScripts().count; }
NSString *LastScript() { return MCGuiAppleScripts().lastObject ?: @""; }
MCBrowserDriver *Driver() { return MCBrowserDriver.shared; }
NSString *UserTab() { return [Driver() tabForWorkspace:gDir agent:NO]; }

// ------------------------------------------------- a Chrome of the suite's
// Tabs by id, as the scripts WebDrive writes ask for them; under
// @synchronized(gTabs), since the driver's queue asks.
NSMutableDictionary<NSString *, NSString *> *gTabs;
int gNextTab;
int gReloads;
BOOL gRefuse;

NSString *Match(NSString *source, NSString *pattern) {
    NSRegularExpression *re = [NSRegularExpression regularExpressionWithPattern:pattern options:0 error:nil];
    NSTextCheckingResult *m = [re firstMatchInString:source options:0 range:NSMakeRange(0, source.length)];
    return m && m.numberOfRanges > 1 && [m rangeAtIndex:1].location != NSNotFound
               ? [source substringWithRange:[m rangeAtIndex:1]]
               : nil;
}

NSString *FakeChromium(NSString *source, int *error) {
    @synchronized(gTabs) {
        if (gRefuse) {
            *error = -1743;
            return nil;
        }
        *error = 0;
        NSString *address = Match(source, @"set address to \"((?:[^\"\\\\]|\\\\.)*)\"\n");
        if (address) {
            NSString *wanted = Match(source, @"set wanted to \"([^\"]*)\"");
            if (wanted.length && gTabs[wanted]) {
                gTabs[wanted] = address;
                return [NSString stringWithFormat:@"reused %@ 1", wanted];
            }
            NSString *tab = [NSString stringWithFormat:@"%d", ++gNextTab];
            gTabs[tab] = address;
            return [NSString stringWithFormat:@"opened %@ 1", tab];
        }
        NSString *tab = Match(source, @"is \"([0-9]+)\" then");
        if (!tab || !gTabs[tab]) return @"gone";
        if ([source containsString:@"reload tab i of w"]) {
            gReloads++;
            return @"reloaded";
        }
        return [@"at " stringByAppendingString:gTabs[tab]];
    }
}
NSString *FakeURL(NSString *tab) { @synchronized(gTabs) { return gTabs[tab]; } }
int FakeReloads() { @synchronized(gTabs) { return gReloads; } }
void FakeClose(NSString *tab) { @synchronized(gTabs) { [gTabs removeObjectForKey:tab]; } }
void FakeRefuse(BOOL refuse) { @synchronized(gTabs) { gRefuse = refuse; } }

// ------------------------------------------------------- the HTTP server
// HTTP/1.0, one request a connection: a file under gDir, or 404.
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
        body = [NSData dataWithContentsOfFile:[gDir stringByAppendingString:@(path.c_str())]];
    const int status = body ? 200 : 404;
    if (!body) body = [@"<html><body>No such page</body></html>" dataUsingEncoding:NSUTF8StringEncoding];
    NSString *head = [NSString stringWithFormat:
        @"HTTP/1.0 %d %@\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %lu\r\n"
        @"Cache-Control: no-store\r\nConnection: close\r\n\r\n",
        status, status == 200 ? @"OK" : @"Not Found", (unsigned long)body.length];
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
    if (bind(gListen, (struct sockaddr *)&a, sizeof a) != 0 || listen(gListen, 64) != 0) return false;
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

MC_GUI_SUITE(browser_driven) {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *app = [NSHomeDirectory() stringByAppendingPathComponent:@"Applications/Fake Chromium.app"];
    NSString *pid = [NSString stringWithFormat:@"%d", getpid()];
    NSString *settings = @"lsp.enabled = false\nbrowser.open-in = Fake Chromium\n"
                         @"browser.open-in.drive = on\n";
    __block EditorController *c = nil;
    __block NSString *wid = nil;
    __block NSUInteger scripts = 0, outs = 0;
    __block int reloads = 0;
    gDir = [MCGuiScratch() stringByAppendingPathComponent:@"driven"];

    MCGuiStep(@"an app with a bundle id, the setting driving it, a served page, and a window", ^{
        GCHECK([fm createDirectoryAtPath:[app stringByAppendingPathComponent:@"Contents"]
              withIntermediateDirectories:YES attributes:nil error:nil]);
        NSDictionary *info = @{@"CFBundleIdentifier": kFakeId, @"CFBundleName": @"Fake Chromium",
                               @"CFBundlePackageType": @"APPL"};
        NSURL *plist = [NSURL fileURLWithPath:[app stringByAppendingPathComponent:@"Contents/Info.plist"]];
        GCHECK([info writeToURL:plist error:nil]);
        MCGuiWriteFile(F(@"index.html"), @"<html><head><title>Site</title>"
                                         @"<link rel=stylesheet href=\"style.css\"></head>"
                                         @"<body>site</body></html>");
        MCGuiWriteFile(F(@"b.html"), @"<html><body>b</body></html>");
        MCGuiWriteFile(F(@"style.css"), @"body { color: black; }\n");
        GCHECK(StartServer());
        gTabs = [NSMutableDictionary dictionary];
        gNextTab = 0;
        gReloads = 0;
        gRefuse = NO;
        MCGuiSetAppleScriptAnswer(^NSString *(NSString *source, int *error) {
            return FakeChromium(source, error);
        });
        MCGuiSetSettings(settings);
        [Driver() reset];
        GCHECK_EQ_STR([NSBundle bundleWithURL:[MCBrowserOpenIn appURL]].bundleIdentifier, kFakeId);
        GCHECK([Driver() drives:kFakeId]);
        [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:gDir];
        c = MCGuiController();
        MCGuiSetKeyWindow(c.window);
        wid = [NSString stringWithFormat:@"%ld", (long)MCControlWindowID(c)];
    });

    MCGuiStep(@"a terminal link opens a tab of the window's own, brought forward", ^{
        scripts = ScriptCount();
        outs = OutCount();
        GCHECK_EQ_STR([c openWebAddressFromTerminal:Served(@"/")], @"Fake Chromium");
        GCHECK(c.browserPane == nil);
    });
    MCGuiWait(@"the tab is kept for the window's folder", 10, ^BOOL { return UserTab() != nil; });
    MCGuiStep(@"the script asked for a new tab with the address, and nothing opened the plain way", ^{
        GCHECK(ScriptCount() == scripts + 1);
        NSString *s = LastScript();
        if (![s containsString:@"set wanted to \"\"\n"]) MCGuiNote(@"the script:\n%@", s);
        NSString *tell = [NSString stringWithFormat:@"tell application id \"%@\"\n", kFakeId];
        NSString *address = [NSString stringWithFormat:@"set address to \"%@\"\n", Served(@"/")];
        GCHECK([s containsString:tell]);
        GCHECK([s containsString:address]);
        GCHECK([s containsString:@"set wanted to \"\"\n"]);
        GCHECK([s containsString:@"make new tab at end of tabs of w"]);
        GCHECK([s containsString:@"\tactivate\n"]);
        GCHECK(![s containsString:@"execute"]);
        GCHECK_EQ_STR(UserTab(), @"1");
        GCHECK(OutCount() == outs);
    });
    MCGuiWait(@"the window's folder is watched for the page", 10, ^BOOL {
        return [Driver().watchedFolders containsObject:Real(gDir)];
    });

    MCGuiStep(@"the next link from the window loads in that tab", ^{
        scripts = ScriptCount();
        [c openWebAddressFromTerminal:Served(@"/b.html")];
    });
    MCGuiWait(@"the tab shows it", 10, ^BOOL { return [FakeURL(@"1") isEqualToString:Served(@"/b.html")]; });
    MCGuiStep(@"the same tab, looked for by its id and brought forward", ^{
        GCHECK(ScriptCount() == scripts + 1);
        NSString *s = LastScript();
        GCHECK([s containsString:@"set wanted to \"1\"\n"]);
        GCHECK([s containsString:@"if (item i of ids as text) is \"1\" then"]);
        GCHECK([s containsString:@"set active tab index of w to i"]);
        GCHECK_EQ_STR(UserTab(), @"1");
        GCHECK(OutCount() == outs);
    });

    MCGuiStep(@"the user closes the tab; the next link opens a fresh one", ^{
        FakeClose(@"1");
        [c openWebAddressFromTerminal:Served(@"/")];
    });
    MCGuiWait(@"the new tab is kept", 10, ^BOOL { return [UserTab() isEqualToString:@"2"]; });
    MCGuiWait(@"its page is read, and the folder watched", 10, ^BOOL {
        return [Driver().watchedFolders containsObject:Real(gDir)];
    });

    MCGuiStep(@"the stylesheet the page loads changes on disk", ^{
        reloads = FakeReloads();
        scripts = ScriptCount();
        MCGuiWriteFile(F(@"style.css"), @"body { color: navy; }\n");
    });
    MCGuiWait(@"the tab reloads", 15, ^BOOL { return FakeReloads() > reloads; });
    MCGuiStep(@"it was asked where it is, then reloaded, by its id", ^{
        NSArray<NSString *> *all = MCGuiAppleScripts();
        NSArray<NSString *> *since = [all subarrayWithRange:NSMakeRange(scripts, all.count - scripts)];
        GCHECK(since.count >= 2);
        GCHECK([since.firstObject containsString:@"return \"at \" & (URL of tab i of w)"]);
        GCHECK([since.firstObject containsString:@"is \"2\" then"]);
        GCHECK([since.lastObject containsString:@"reload tab i of w"]);
        GCHECK([since.lastObject containsString:@"is running) then return \"gone\""]);
        GCHECK(Driver().reloads >= 1);
        scripts = ScriptCount();
        MCGuiWriteFile(F(@"notes.md"), @"# notes\n");
    });
    MCGuiPause(1.5);   // a negative check: no script comes in this time
    MCGuiStep(@"a note changing asks the browser nothing", ^{
        if (ScriptCount() != scripts) MCGuiNote(@"sent: %@", LastScript());
        GCHECK(ScriptCount() == scripts);
    });

    MCGuiAsync(@"an agent's browse gets a tab of its own, nothing brought forward", 60,
               ^(MCGuiDone done) {
        scripts = ScriptCount();
        MCGuiRunProcess(@[CLIPath(), @"browse", @"https://example.com/agent", @"--window", wid,
                          @"--pid", pid], nil, ^(int status, NSString *out, NSString *err) {
            (void)out; (void)err;
            GCHECK(status == 0);
            done();
        });
    });
    MCGuiWait(@"the agent's tab is kept", 10, ^BOOL {
        return [Driver() tabForWorkspace:gDir agent:YES] != nil;
    });
    MCGuiStep(@"its script brought nothing forward and kept the tab on show", ^{
        NSString *s = LastScript();
        GCHECK([s containsString:@"set address to \"https://example.com/agent\""]);
        GCHECK(![s containsString:@"activate"]);
        GCHECK([s containsString:@"set active tab index of w to shown"]);
        GCHECK_EQ_STR([Driver() tabForWorkspace:gDir agent:YES], @"3");
        GCHECK_EQ_STR(UserTab(), @"2");
        GCHECK(OutCount() == outs);
    });

    MCGuiStep(@"placed beside: the first page opens a window of its own beside mutible's", ^{
        MCGuiSetSettings([settings stringByAppendingString:@"browser.open-in.place = beside\n"]);
        [Driver() reset];
        scripts = ScriptCount();
        [c openWebAddressFromTerminal:Served(@"/b.html")];
    });
    MCGuiWait(@"the script ran", 10, ^BOOL { return ScriptCount() > scripts && UserTab() != nil; });
    MCGuiStep(@"at the bounds the core gives for the suite's window", ^{
        NSString *s = LastScript();
        GCHECK([s containsString:@"\tset w to make new window\n"]);
        GCHECK(![s containsString:@"make new tab"]);
        NSScreen *screen = c.window.screen ?: NSScreen.mainScreen;
        const NSRect f = c.window.frame, v = screen.visibleFrame;
        const WebDrive::Bounds b = WebDrive::beside(
            WebDrive::Rect{f.origin.x, f.origin.y, f.size.width, f.size.height},
            WebDrive::Rect{v.origin.x, v.origin.y, v.size.width, v.size.height},
            NSScreen.screens.firstObject.frame.size.height);
        GCHECK(b.valid());
        NSString *want = [NSString stringWithFormat:@"set bounds of w to {%ld, %ld, %ld, %ld}",
                                                    b.left, b.top, b.right, b.bottom];
        if (![s containsString:want]) MCGuiNote(@"wanted %@ in:\n%@", want, s);
        GCHECK([s containsString:want]);
    });

    MCGuiStep(@"refused: the address opens the plain way, and the status bar says so", ^{
        MCGuiSetSettings(settings);
        [Driver() reset];
        FakeRefuse(YES);
        outs = OutCount();
        [c openWebAddressFromTerminal:Served(@"/")];
    });
    MCGuiWait(@"the plain open", 10, ^BOOL { return OutCount() > outs; });
    MCGuiStep(@"said once; the next address opens plainly at once, with no script", ^{
        GCHECK([MCGuiOpenedInApps().lastObject[@"url"] isEqual:[NSURL URLWithString:Served(@"/")]]);
        if (![StatusText(c) containsString:@"Automation"]) MCGuiNote(@"status: %@", StatusText(c));
        GCHECK([StatusText(c) containsString:@"Automation"]);
        GCHECK(![Driver() drives:kFakeId]);
        ((NSTextField *)[c valueForKey:@"statusLabel"]).stringValue = @"";
        scripts = ScriptCount();
        outs = OutCount();
        [c openWebAddressFromTerminal:Served(@"/b.html")];
        GCHECK(OutCount() == outs + 1);
        GCHECK(ScriptCount() == scripts);
        GCHECK(![StatusText(c) containsString:@"Automation"]);
    });

    MCGuiStep(@"the settings changed: driving is tried again", ^{
        FakeRefuse(NO);
        MCGuiSetSettings(@"lsp.enabled = false\nbrowser.open-in = Fake Chromium\n"
                         @"browser.open-in.drive = auto\n");
        // auto drives the Chromium family only, and the suite's app is not one.
        GCHECK(![Driver() drives:kFakeId]);
        MCGuiSetSettings(settings);
        GCHECK([Driver() drives:kFakeId]);
    });

    MCGuiStep(@"browser.open-in.drive = off: a plain open, no script", ^{
        MCGuiSetSettings(@"lsp.enabled = false\nbrowser.open-in = Fake Chromium\n"
                         @"browser.open-in.drive = off\n");
        scripts = ScriptCount();
        outs = OutCount();
        [c openWebAddressFromTerminal:Served(@"/")];
        GCHECK(OutCount() == outs + 1);
        GCHECK(ScriptCount() == scripts);
    });

    MCGuiStep(@"the server stops and the suite's window closes", ^{
        StopServer();
        [Driver() reset];
        MCGuiSetAppleScriptAnswer(nil);
        [c.window close];
        c = nil;
        MCGuiSetKeyWindow(nil);
        MCGuiSetSettings(@"lsp.enabled = false\n");
    });
}
