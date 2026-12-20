// BrowserOpenInSuite.mm — `make guitest SUITES=browser_open_in`:
// browser.open-in (WebOpenIn.h, BrowserOpenIn.h) sending the web
// addresses mutible opens to another browser application instead of the
// browser pane. With the setting naming an app found by name in
// ~/Applications: a terminal link, the Processes panel's localhost page,
// a bookmark, `mutible https://...` (no browser window made), BROWSER's
// `mutible open-url`, a remote address typed in the pane's bar and a link
// followed in a page of the pane all go to that app, brought forward; an
// agent's `mutible browse` of a remote page goes there too, without
// bringing it forward, while a local one stays in the agent page; a file
// page stays in the pane. With no mutible answering, open-url hands the
// address to /usr/bin/open with -a and the app. An app not found is said
// in the status bar and the pane opens the address; set back to mutible,
// the pane takes everything again.
//
// NSWorkspace's opening is swizzled (MCGuiOpenedInApps): no app is
// launched, and the pages sent out never load. What the pane loads is a
// file or 127.0.0.1's discard port; nothing leaves the Mac.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "Browser.h"
#import "BrowserOpenIn.h"
#import "ControlCommands.h"
#import "ControlServer.h"
#import "ProcessesPanel.h"
#import <WebKit/WebKit.h>
#include <unistd.h>

#include "EditorTabs.h"

namespace {

NSString *CLIPath() { return [MCGuiBuildDir() stringByAppendingPathComponent:@"mutible-cli"]; }

// The last address sent to an app, and how many have been.
NSString *LastOut() {
    NSDictionary *d = MCGuiOpenedInApps().lastObject;
    return [d[@"url"] absoluteString] ?: @"";
}
NSUInteger OutCount() { return MCGuiOpenedInApps().count; }
NSString *LastApp() {
    id app = MCGuiOpenedInApps().lastObject[@"app"];
    return [app isKindOfClass:NSURL.class] ? [app path].stringByResolvingSymlinksInPath : @"";
}
BOOL LastActivates() { return [MCGuiOpenedInApps().lastObject[@"activates"] boolValue]; }

NSString *StatusText(EditorController *c) {
    NSTextField *f = [c valueForKey:@"statusLabel"];
    return f.stringValue ?: @"";
}

WKWebView *UserWeb(BrowserView *b) { return [b valueForKey:@"web"]; }

}  // namespace

MC_GUI_SUITE(browser_open_in) {
    NSFileManager *fm = NSFileManager.defaultManager;
    NSString *dir = [MCGuiScratch() stringByAppendingPathComponent:@"openin"];
    NSString *app = [NSHomeDirectory() stringByAppendingPathComponent:@"Applications/Fake Browser.app"];
    NSString *page = [dir stringByAppendingPathComponent:@"page.html"];
    NSString *other = [dir stringByAppendingPathComponent:@"other.html"];
    NSString *bookmark = [dir stringByAppendingPathComponent:@"Work.url"];
    NSString *recorded = [MCGuiScratch() stringByAppendingPathComponent:@"openin-opened.txt"];
    NSString *recorder = [MCGuiScratch() stringByAppendingPathComponent:@"openin-open.sh"];
    NSString *pid = [NSString stringWithFormat:@"%d", getpid()];
    __block EditorController *c = nil;
    __block NSUInteger before = 0;
    __block NSString *wid = nil;
    NSString *settings = @"lsp.enabled = false\nbrowser.open-in = Fake Browser\n";

    MCGuiStep(@"an app in ~/Applications, the setting naming it, and a window of the suite's own", ^{
        GCHECK([fm createDirectoryAtPath:[app stringByAppendingPathComponent:@"Contents"]
              withIntermediateDirectories:YES attributes:nil error:nil]);
        MCGuiWriteFile(page, @"<html><head><title>Mine</title></head><body>"
                             @"<a id=out href=\"https://example.com/followed\">out</a> "
                             @"<a id=here href=\"other.html\">here</a></body></html>");
        MCGuiWriteFile(other, @"<html><head><title>Other</title></head><body>other</body></html>");
        MCGuiWriteFile(bookmark, @"[InternetShortcut]\r\nURL=https://example.net/bookmarked\r\n");
        MCGuiWriteFile(recorder, [NSString stringWithFormat:
                                               @"#!/bin/sh\nprintf '%%s\\n' \"$*\" >> '%@'\n", recorded]);
        chmod(recorder.fileSystemRepresentation, 0755);
        MCGuiSetSettings(settings);
        GCHECK([MCBrowserOpenIn namesApp]);
        GCHECK_EQ_STR([MCBrowserOpenIn appLabel], @"Fake Browser");
        GCHECK_EQ_STR([MCBrowserOpenIn appURL].path.stringByResolvingSymlinksInPath,
                      app.stringByResolvingSymlinksInPath);
        [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:dir];
        c = MCGuiController();
        MCGuiSetKeyWindow(c.window);
        wid = [NSString stringWithFormat:@"%ld", (long)MCControlWindowID(c)];
        GCHECK(c.browserPane == nil);
    });

    MCGuiStep(@"a terminal link goes to the app, brought forward, and no pane is made", ^{
        before = OutCount();
        NSString *to = [c openWebAddressFromTerminal:@"https://example.com/a"];
        GCHECK_EQ_STR(to, @"Fake Browser");
        GCHECK(OutCount() == before + 1);
        GCHECK_EQ_STR(LastOut(), @"https://example.com/a");
        GCHECK_EQ_STR(LastApp(), app.stringByResolvingSymlinksInPath);
        GCHECK(LastActivates());
        GCHECK(c.browserPane == nil);
    });

    MCGuiStep(@"the Processes panel's localhost page goes there too", ^{
        before = OutCount();
        [c processesPanel].onOpenURL(@"http://localhost:5555");
        GCHECK(OutCount() == before + 1);
        GCHECK_EQ_STR(LastOut(), @"http://localhost:5555");
        GCHECK(c.browserPane == nil);
    });

    MCGuiStep(@"a bookmark opens in the app, not in the pane", ^{
        before = OutCount();
        [c openFileAtPath:bookmark from:EditorTabs::treeClick(1, false, false)];
        GCHECK(OutCount() == before + 1);
        GCHECK_EQ_STR(LastOut(), @"https://example.net/bookmarked");
        GCHECK(c.browserPane == nil);
        GCHECK(![c.currentPath isEqualToString:bookmark]);
    });

    MCGuiStep(@"mutible https://... goes to the app and makes no browser window", ^{
        before = OutCount();
        const NSUInteger windows = MCGuiControllers().count;
        id delegate = NSApp.delegate;
        SEL open = NSSelectorFromString(@"openWebAddressesInBrowserWindow:");
        GCHECK([delegate respondsToSelector:open]);
        ((void (*)(id, SEL, NSArray *))[delegate methodForSelector:open])(
            delegate, open, @[@"https://example.com/cli"]);
        GCHECK(OutCount() == before + 1);
        GCHECK_EQ_STR(LastOut(), @"https://example.com/cli");
        GCHECK(MCGuiControllers().count == windows);
    });

    MCGuiStep(@"a file page stays in the pane", ^{
        before = OutCount();
        NSString *to = [c openWebAddressFromTerminal:[NSURL fileURLWithPath:page].absoluteString];
        GCHECK(to == nil);
        GCHECK(OutCount() == before);
        GCHECK(c.browserPane != nil);
    });
    MCGuiWait(@"the file page loads", 20, ^BOOL {
        WKWebView *w = UserWeb(c.browserPane);
        return [w.title isEqualToString:@"Mine"] && !w.isLoading;
    });

    MCGuiStep(@"a link followed in the page goes to the app; the page stays", ^{
        before = OutCount();
        [UserWeb(c.browserPane) evaluateJavaScript:@"document.getElementById('out').click()"
                                 completionHandler:nil];
    });
    MCGuiWait(@"the followed link reaches the app", 10, ^BOOL { return OutCount() > before; });
    MCGuiStep(@"the page is still the file, and the address bar says where the link went", ^{
        GCHECK_EQ_STR(LastOut(), @"https://example.com/followed");
        GCHECK([UserWeb(c.browserPane).URL.absoluteString hasPrefix:@"file://"]);
        GCHECK(!c.browserPane.addressNotice.hidden);
        GCHECK([c.browserPane.addressNotice.stringValue containsString:@"Fake Browser"]);
        // A link to a local page still follows in the pane.
        [UserWeb(c.browserPane) evaluateJavaScript:@"document.getElementById('here').click()"
                                 completionHandler:nil];
    });
    MCGuiWait(@"the local link loads in the pane", 20, ^BOOL {
        WKWebView *w = UserWeb(c.browserPane);
        return [w.title isEqualToString:@"Other"] && !w.isLoading;
    });

    MCGuiStep(@"a remote address typed in the bar goes to the app; a file name loads here", ^{
        before = OutCount();
        BrowserView *b = c.browserPane;
        b.urlBar.stringValue = @"example.org/typed";
        SEL entered = NSSelectorFromString(@"urlEntered:");
        ((void (*)(id, SEL, id))[b methodForSelector:entered])(b, entered, nil);
        GCHECK(OutCount() == before + 1);
        GCHECK_EQ_STR(LastOut(), @"https://example.org/typed");
        GCHECK([UserWeb(b).URL.absoluteString hasSuffix:@"other.html"]);
        GCHECK_EQ_STR(b.addressNotice.stringValue, @"Opened in Fake Browser");
        b.urlBar.stringValue = @"page.html";
        ((void (*)(id, SEL, id))[b methodForSelector:entered])(b, entered, nil);
        GCHECK(OutCount() == before + 1);
    });
    MCGuiWait(@"the typed file name loads in the pane", 20, ^BOOL {
        WKWebView *w = UserWeb(c.browserPane);
        return [w.title isEqualToString:@"Mine"] && !w.isLoading;
    });

    MCGuiAsync(@"an agent's browse of a remote page goes to the app, not brought forward", 60,
               ^(MCGuiDone done) {
        before = OutCount();
        MCGuiRunProcess(@[CLIPath(), @"browse", @"https://example.com/agent", @"--window", wid,
                          @"--pid", pid], nil, ^(int status, NSString *out, NSString *err) {
            (void)out;
            GCHECK(status == 0);
            GCHECK([err containsString:@"browser.open-in"]);
            GCHECK(OutCount() == before + 1);
            GCHECK_EQ_STR(LastOut(), @"https://example.com/agent");
            GCHECK(!LastActivates());
            GCHECK(!c.browserPane.hasAgentPage);
            done();
        });
    });
    MCGuiAsync(@"a local page stays in the agent page", 60, ^(MCGuiDone done) {
        before = OutCount();
        MCGuiRunProcess(@[CLIPath(), @"browse", other, @"--window", wid, @"--pid", pid], nil,
                        ^(int status, NSString *out, NSString *err) {
            (void)out; (void)err;
            GCHECK(status == 0);
            GCHECK(OutCount() == before);
            GCHECK(c.browserPane.hasAgentPage);
            done();
        });
    });

    MCGuiAsync(@"BROWSER's open-url sends even a remote page through mutible to the app", 60,
               ^(MCGuiDone done) {
        before = OutCount();
        MCGuiRunProcess(@[CLIPath(), @"open-url", @"https://example.com/from-a-program", @"--pid", pid],
                        @{@"MUTIBLE_OPEN_FALLBACK": recorder},
                        ^(int status, NSString *out, NSString *err) {
            (void)out; (void)err;
            GCHECK(status == 0);
            GCHECK(OutCount() == before + 1);
            GCHECK_EQ_STR(LastOut(), @"https://example.com/from-a-program");
            GCHECK(![fm fileExistsAtPath:recorded]);
            done();
        });
    });
    MCGuiAsync(@"with no mutible answering, open-url opens it with open -a and the app", 60,
               ^(MCGuiDone done) {
        before = OutCount();
        MCGuiRunProcess(@[CLIPath(), @"open-url", @"https://example.com/no-mutible", @"--pid", @"1"],
                        @{@"MUTIBLE_OPEN_FALLBACK": recorder},
                        ^(int status, NSString *out, NSString *err) {
            (void)out;
            GCHECK(status == 0);
            NSString *line = [NSString stringWithContentsOfFile:recorded encoding:NSUTF8StringEncoding
                                                          error:nil];
            if (![line isEqualToString:@"-a Fake Browser https://example.com/no-mutible\n"])
                MCGuiNote(@"recorded %@, stderr %@", line, err);
            GCHECK_EQ_STR(line, @"-a Fake Browser https://example.com/no-mutible\n");
            GCHECK(OutCount() == before);
            done();
        });
    });

    MCGuiStep(@"an app not found: said in the status bar, and the pane opens the address", ^{
        MCGuiSetSettings(@"lsp.enabled = false\nbrowser.open-in = No Such Browser 9\n");
        GCHECK([MCBrowserOpenIn namesApp] && [MCBrowserOpenIn appURL] == nil);
        before = OutCount();
        NSString *to = [c openWebAddressFromTerminal:@"http://127.0.0.1:9/missing"];
        GCHECK(to == nil);
        GCHECK(OutCount() == before);
        GCHECK([StatusText(c) containsString:@"“No Such Browser 9” was not found"]);
        GCHECK(c.browserVisible && !c.browserPane.agentPageShown);
    });

    MCGuiStep(@"set back to mutible, the pane takes every address", ^{
        MCGuiSetSettings(@"lsp.enabled = false\nbrowser.open-in = mutible\n");
        GCHECK(![MCBrowserOpenIn namesApp] && [MCBrowserOpenIn appLabel] == nil);
        before = OutCount();
        GCHECK([c openWebAddressFromTerminal:@"http://127.0.0.1:9/pane"] == nil);
        GCHECK(OutCount() == before);
    });

    MCGuiStep(@"the suite's window closes", ^{
        [c.window close];
        c = nil;
        MCGuiSetKeyWindow(nil);
        MCGuiSetSettings(@"lsp.enabled = false\n");
    });
}
