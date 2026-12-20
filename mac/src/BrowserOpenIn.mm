// BrowserOpenIn.mm — browser.open-in's dispatch (BrowserOpenIn.h).
#import "BrowserOpenIn.h"
#import "AppSettings.h"
#import "BrowserDriver.h"

#include "WebOpenIn.h"

static WebOpenIn::Choice MCOpenInChoice(void) {
    return WebOpenIn::parse([AppSettings shared].settings.browserOpenIn());
}

static WebOpenIn::From MCCoreFrom(MCWebFrom from) {
    switch (from) {
    case MCWebFromAgent: return WebOpenIn::From::Agent;
    case MCWebFromPane: return WebOpenIn::From::Pane;
    case MCWebFromOutside: break;
    }
    return WebOpenIn::From::Outside;
}

static BOOL MCIsApp(NSString *path) {
    BOOL dir = NO;
    return path.length && [NSFileManager.defaultManager fileExistsAtPath:path isDirectory:&dir] && dir;
}

@implementation MCBrowserOpenIn

+ (BOOL)namesApp { return MCOpenInChoice().outside(); }

+ (NSString *)appLabel {
    const WebOpenIn::Choice c = MCOpenInChoice();
    if (!c.outside()) return nil;
    return [NSString stringWithUTF8String:WebOpenIn::label(c).c_str()] ?: @"";
}

+ (NSURL *)appURL {
    const WebOpenIn::Choice c = MCOpenInChoice();
    NSWorkspace *ws = NSWorkspace.sharedWorkspace;
    NSString *value = [NSString stringWithUTF8String:c.value.c_str()] ?: @"";
    NSString *home = NSHomeDirectory();
    switch (c.kind) {
    case WebOpenIn::Kind::Pane:
        return nil;
    case WebOpenIn::Kind::Default:
        return [ws URLForApplicationToOpenURL:[NSURL URLWithString:@"https://example.com/"]];
    case WebOpenIn::Kind::BundleId:
        return [ws URLForApplicationWithBundleIdentifier:value];
    case WebOpenIn::Kind::Path: {
        NSString *path = [NSString stringWithUTF8String:
                              WebOpenIn::expandHome(c.value, home.fileSystemRepresentation).c_str()];
        return MCIsApp(path) ? [NSURL fileURLWithPath:path isDirectory:YES] : nil;
    }
    case WebOpenIn::Kind::Name: {
        for (const std::string &p : WebOpenIn::appPlaces(c.value, home.fileSystemRepresentation)) {
            NSString *path = [NSString stringWithUTF8String:p.c_str()];
            if (MCIsApp(path)) return [NSURL fileURLWithPath:path isDirectory:YES];
        }
        const std::string known = WebOpenIn::knownBundleId(c.value);
        return known.empty() ? nil
                             : [ws URLForApplicationWithBundleIdentifier:@(known.c_str())];
    }
    }
    return nil;
}

+ (BOOL)goesOutside:(NSString *)url from:(MCWebFrom)from {
    return url.length && WebOpenIn::goesOutside(MCOpenInChoice(), url.UTF8String ?: "", MCCoreFrom(from));
}

+ (NSArray<NSString *> *)sendOutside:(NSArray<NSString *> *)urls
                                from:(MCWebFrom)from
                                note:(void (^)(NSString *))note {
    return [self sendOutside:urls from:from workspace:nil window:nil note:note];
}

+ (NSArray<NSString *> *)sendOutside:(NSArray<NSString *> *)urls
                                from:(MCWebFrom)from
                           workspace:(NSString *)workspace
                              window:(NSWindow *)window
                                note:(void (^)(NSString *))note {
    NSMutableArray<NSString *> *pane = [NSMutableArray array];
    NSMutableArray<NSURL *> *out = [NSMutableArray array];
    for (NSString *u in urls) {
        NSURL *url = [self goesOutside:u from:from] ? [NSURL URLWithString:u] : nil;
        if (url) [out addObject:url];
        else [pane addObject:u];
    }
    if (!out.count) return urls;
    NSString *label = [self appLabel];
    NSURL *app = [self appURL];
    if (!app) {
        if (note)
            note([NSString stringWithFormat:@"browser.open-in: “%@” was not found, so the browser "
                                            @"pane opened the page",
                                            label]);
        return urls;
    }
    // One address at a time goes through the browser's dictionary when it
    // is driven (BrowserDriver.h): the window's own tab, reused. Several
    // (Open All in Tabs) open as tabs, the plain way.
    NSString *bundleId = [NSBundle bundleWithURL:app].bundleIdentifier;
    MCBrowserDriver *driver = MCBrowserDriver.shared;
    if (out.count == 1 && [driver drives:bundleId]) {
        void (^noteCopy)(NSString *) = [note copy];
        NSURL *url = out.firstObject;
        [driver open:url
             bundleId:bundleId
                label:label
                agent:from == MCWebFromAgent
            workspace:workspace
               window:window
                 note:noteCopy
                plain:^{ [self plainOpen:@[ url ] app:app label:label from:from note:noteCopy]; }];
        return pane;
    }
    NSString *stopped = [driver stoppedNote:bundleId label:label];
    if (stopped && note) note(stopped);
    [self plainOpen:out app:app label:label from:from note:note];
    return pane;
}

// The addresses handed to the app with NSWorkspace, as a double click
// would: a new tab each in a browser.
+ (void)plainOpen:(NSArray<NSURL *> *)out
              app:(NSURL *)app
            label:(NSString *)label
             from:(MCWebFrom)from
             note:(void (^)(NSString *))note {
    // A page the user asked for brings the app forward; an agent's does not
    // take the keyboard from what the user is doing.
    NSWorkspaceOpenConfiguration *cfg = [NSWorkspaceOpenConfiguration configuration];
    cfg.activates = from != MCWebFromAgent;
    void (^noteCopy)(NSString *) = [note copy];
    [NSWorkspace.sharedWorkspace openURLs:out
                     withApplicationAtURL:app
                            configuration:cfg
                        completionHandler:^(NSRunningApplication *running, NSError *error) {
        (void)running;
        if (!error || !noteCopy) return;
        NSString *why = error.localizedDescription ?: @"it did not answer";
        dispatch_async(dispatch_get_main_queue(), ^{
            noteCopy([NSString stringWithFormat:@"“%@” did not open the page: %@", label, why]);
        });
    }];
}

@end
