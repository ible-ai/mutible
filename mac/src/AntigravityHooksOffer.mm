// AntigravityHooksOffer.mm — see AntigravityHooksOffer.h.
#import "AntigravityHooksOffer.h"
#import "Environment.h"
#import "AppSettings.h"
#import "EditorFont.h"
#import "InstallPanel.h"
#import "Lsp.h"
#import "Terminal.h"
#import "TerminalPanel.h"

#include "AntigravityHooks.h"
#include "ControlProtocol.h"
#include <ctime>
#include <string>

NSString *const MCAntigravityHooksOfferKey = @"antigravity-hooks";

// What Antigravity cannot report, said wherever the dots are offered.
static NSString *const kNoPermissionEvent =
    @"Antigravity has no hook event for the prompt it shows before running a tool, so a session "
     "waiting there shows no dot, and a turn that ends by asking in its reply shows as finished.";

static NSString *HNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}
static std::string HU8(NSString *s) { return s.UTF8String ? std::string(s.UTF8String) : ""; }

NSString *MCAntigravityHooksPath(void) {
    const std::string home = HU8(MCEnvironment()[@"HOME"] ?: NSHomeDirectory());
    return HNS(AntigravityHooks::hooksPath([AppSettings shared].settings.antigravityHome(home)));
}

NSString *MCAntigravityHooksCommand(void) {
    if (MCFindProgram(@"mutible")) return HNS(AntigravityHooks::kCommand);
    NSString *launcher = [NSBundle.mainBundle pathForResource:@"mutible" ofType:nil];
    BOOL dir = NO;
    if (!launcher || ![NSFileManager.defaultManager fileExistsAtPath:launcher isDirectory:&dir] || dir)
        return HNS(AntigravityHooks::kCommand);
    return HNS(AntigravityHooks::commandFor(HU8(launcher)));
}

static BOOL ReadHooks(std::string &text, NSString **error) {
    bool exists = false;
    std::string err;
    if (ClaudeHooks::readSettingsFile(HU8(MCAntigravityHooksPath()), text, exists, err)) return YES;
    if (error) *error = HNS(err);
    return NO;
}

BOOL MCAntigravityHooksInstalled(void) {
    std::string text;
    return ReadHooks(text, nil) && AntigravityHooks::installed(text);
}

NSString *MCAntigravityHooksPreview(void) {
    std::string text;
    if (!ReadHooks(text, nil)) return nil;
    const std::string command = HU8(MCAntigravityHooksCommand());
    ClaudeHooks::MergeResult r = AntigravityHooks::merge(text, command);
    if (!r.ok || !r.changed) return nil;
    return HNS(ControlChannel::prettyJson(AntigravityHooks::configuration(command)));
}

// ------------------------------------------------------------- the questions
static NSString *Tilde(NSString *path) { return [path stringByAbbreviatingWithTildeInPath]; }

static void RunAlert(NSAlert *a, NSWindow *window, void (^then)(NSModalResponse)) {
    if (window && !window.attachedSheet) {
        [a beginSheetModalForWindow:window completionHandler:then];
        return;
    }
    then([a runModal]);
}

static NSAlert *Notice(NSString *message, NSString *info) {
    NSAlert *a = [[NSAlert alloc] init];
    a.messageText = message;
    a.informativeText = info ?: @"";
    [a addButtonWithTitle:@"OK"];
    return a;
}

// A read-only box of the JSON that goes in, so nothing is added unseen.
static NSView *PreviewBox(NSString *json) {
    NSFont *font = MCMonoFont(11, NSFontWeightRegular);
    NSUInteger lines = [json componentsSeparatedByString:@"\n"].count;
    CGFloat h = MIN(260, MAX(80, lines * (font.ascender - font.descender + font.leading + 1) + 12));
    NSScrollView *scroll = [[NSScrollView alloc] initWithFrame:NSMakeRect(0, 0, 440, h)];
    scroll.hasVerticalScroller = YES;
    scroll.borderType = NSBezelBorder;
    NSTextView *text = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, 440, h)];
    text.editable = NO;
    text.selectable = YES;
    text.font = font;
    text.string = json;
    text.textContainerInset = NSMakeSize(4, 4);
    text.autoresizingMask = NSViewWidthSizable;
    scroll.documentView = text;
    return scroll;
}

void MCInstallAntigravityHooks(NSWindow *window, void (^done)(BOOL installed)) {
    NSString *path = MCAntigravityHooksPath();
    NSString *command = MCAntigravityHooksCommand();
    std::string text;
    NSString *error = nil;
    if (!ReadHooks(text, &error)) {
        RunAlert(Notice(@"Antigravity's hooks file could not be read", error), window,
                 ^(NSModalResponse) { if (done) done(NO); });
        return;
    }
    ClaudeHooks::MergeResult plan = AntigravityHooks::merge(text, HU8(command));
    if (!plan.ok) {
        RunAlert(Notice(@"Antigravity's hooks file was left alone",
                        [NSString stringWithFormat:@"%@ was not changed: %@. Fix the file, then "
                                                    "try again.", Tilde(path), HNS(plan.error)]),
                 window, ^(NSModalResponse) { if (done) done(NO); });
        return;
    }
    if (!plan.changed) {
        RunAlert(Notice(@"The hook is already in",
                        [NSString stringWithFormat:@"%@ already has mutible's hook, \"%s\"; "
                                                    "nothing was changed.", Tilde(path),
                                                    AntigravityHooks::kHookName]),
                 window, ^(NSModalResponse) { if (done) done(YES); });
        return;
    }
    NSAlert *ask = [[NSAlert alloc] init];
    ask.messageText = @"Add mutible's hook to Antigravity's hooks file?";
    ask.informativeText = [NSString stringWithFormat:
        @"This adds the hook below, \"%s\", to %@: Antigravity's %@ events then run `%@`, which marks the "
         "mutible terminal a session runs in when it has finished its turn or asks you a "
         "question or for more permission. %@ Your own hooks stay as they are, the file is backed up first, and mutible "
         "> Remove Antigravity Hooks… takes it out again.",
        AntigravityHooks::kHookName, Tilde(path), HNS(ClaudeHooks::eventList(plan.added)), command,
        kNoPermissionEvent];
    ask.accessoryView = PreviewBox(
        HNS(ControlChannel::prettyJson(AntigravityHooks::configuration(HU8(command)))));
    [ask addButtonWithTitle:@"Add the Hook"];   // 1000, Return
    [ask addButtonWithTitle:@"Cancel"];         // 1001, Esc
    ask.buttons[1].keyEquivalent = @"\033";
    RunAlert(ask, window, ^(NSModalResponse answer) {
        if (answer != NSAlertFirstButtonReturn) {
            if (done) done(NO);
            return;
        }
        // Read and merged again: the file may have changed while the
        // question was up.
        ClaudeHooks::InstallResult r =
            AntigravityHooks::install(HU8(path), HU8(command), (long)time(nullptr));
        NSAlert *told;
        if (!r.ok) {
            told = Notice(@"The hook was not added", HNS(r.error));
        } else if (!r.changed) {
            told = Notice(@"The hook is already in",
                          [NSString stringWithFormat:@"%@ already has it; nothing was changed.",
                                                     Tilde(path)]);
        } else {
            NSString *backup = r.backup.empty() ? @"It is a new file, so there was nothing to back up."
                : [NSString stringWithFormat:@"The file as it was is in %@.", Tilde(HNS(r.backup))];
            told = Notice(@"The hook is on",
                          [NSString stringWithFormat:@"Written to %@. %@ Antigravity sessions started from "
                                                      "now on in mutible's terminals mark their "
                                                      "tabs: orange while one asks you a question "
                                                      "or for more permission, green when its "
                                                      "turn has finished. %@",
                                                      Tilde(path), backup, kNoPermissionEvent]);
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            RunAlert(told, window, ^(NSModalResponse) { if (done) done(r.ok); });
        });
    });
}

void MCRemoveAntigravityHooks(NSWindow *window, void (^done)(BOOL installed)) {
    NSString *path = MCAntigravityHooksPath();
    std::string text;
    NSString *error = nil;
    if (!ReadHooks(text, &error)) {
        RunAlert(Notice(@"Antigravity's hooks file could not be read", error), window,
                 ^(NSModalResponse) { if (done) done(NO); });
        return;
    }
    AntigravityHooks::RemoveResult plan = AntigravityHooks::removeHook(text);
    if (!plan.ok) {
        RunAlert(Notice(@"Antigravity's hooks file was left alone",
                        [NSString stringWithFormat:@"%@ was not changed: %@.", Tilde(path),
                                                    HNS(plan.error)]),
                 window, ^(NSModalResponse) { if (done) done(NO); });
        return;
    }
    if (!plan.changed) {
        RunAlert(Notice(@"The hook is not there",
                        [NSString stringWithFormat:@"%@ has no hook of mutible's; nothing was "
                                                    "changed.", Tilde(path)]),
                 window, ^(NSModalResponse) { if (done) done(NO); });
        return;
    }
    NSAlert *ask = [[NSAlert alloc] init];
    ask.messageText = @"Remove mutible's hook from Antigravity's hooks file?";
    ask.informativeText = [NSString stringWithFormat:
        @"This takes \"%s\" out of %@, after a backup; every other hook stays as it is. Antigravity "
         "sessions then no longer mark mutible's terminals.%@",
        AntigravityHooks::kHookName, Tilde(path),
        plan.empty ? @" Nothing else is in the file, so it is removed." : @""];
    [ask addButtonWithTitle:@"Remove the Hook"];
    [ask addButtonWithTitle:@"Cancel"];
    ask.buttons[1].keyEquivalent = @"\033";
    RunAlert(ask, window, ^(NSModalResponse answer) {
        if (answer != NSAlertFirstButtonReturn) {
            if (done) done(MCAntigravityHooksInstalled());
            return;
        }
        AntigravityHooks::UninstallResult r =
            AntigravityHooks::uninstall(HU8(path), (long)time(nullptr));
        NSAlert *told;
        if (!r.ok) {
            told = Notice(@"The hook was not removed", HNS(r.error));
        } else if (!r.changed) {
            told = Notice(@"The hook is not there",
                          [NSString stringWithFormat:@"%@ has no hook of mutible's; nothing was "
                                                      "changed.", Tilde(path)]);
        } else {
            told = Notice(@"The hook is off",
                          [NSString stringWithFormat:@"%@ %@. The file as it was is in %@.",
                                                     Tilde(path),
                                                     r.removedFile ? @"held only mutible's hook, "
                                                                     @"so it was removed"
                                                                   : @"has the rest of its hooks",
                                                     Tilde(HNS(r.backup))]);
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            RunAlert(told, window, ^(NSModalResponse) {
                if (done) done(MCAntigravityHooksInstalled());
            });
        });
    });
}

// ------------------------------------------------------------------- the bar
static NSHashTable<MCInstallBar *> *Bars(void) {
    static NSHashTable *bars;
    if (!bars) bars = [NSHashTable weakObjectsHashTable];
    return bars;
}

static void ColorBar(MCInstallBar *bar) {
    AppSettings *cfg = [AppSettings shared];
    [bar setBackground:[cfg background:Surface::Sidebar] text:[cfg text:Surface::Sidebar]];
}

static void RemoveBars(void) {
    for (MCInstallBar *bar in Bars().allObjects) {
        for (NSView *v = bar.superview; v; v = v.superview)
            if ([v isKindOfClass:MCTerminalPanel.class]) {
                if (((MCTerminalPanel *)v).noticeBar == bar) ((MCTerminalPanel *)v).noticeBar = nil;
                break;
            }
        [bar removeFromSuperview];
    }
    [Bars() removeAllObjects];
}

static MCTerminalPanel *PanelOf(NSView *view) {
    for (NSView *v = view.superview; v; v = v.superview)
        if ([v isKindOfClass:MCTerminalPanel.class]) return (MCTerminalPanel *)v;
    return nil;
}

BOOL MCOfferAntigravityHooksForTerminal(TerminalView *terminal) {
    MCTerminalPanel *panel = PanelOf(terminal);
    if (!panel || panel.noticeBar) return NO;
    if (MCInstallBarMuted(MCAntigravityHooksOfferKey) || MCAntigravityHooksInstalled()) return NO;
    if (!MCInstallBarTakeOffer(MCAntigravityHooksOfferKey)) return NO;
    MCInstallBar *bar = [[MCInstallBar alloc] initWithFrame:NSMakeRect(0, 0, 400, kMCInstallBarHeight)];
    [bar showMessage:@"mutible can show which Antigravity session has finished or asks you something."
                 tip:[NSString stringWithFormat:
                         @"A hook in Antigravity's hooks file then puts a green dot on a "
                          "terminal's tab when its Antigravity session has finished its turn, and an "
                          "orange one while it asks you a question or for more permission. %@ Turn On shows what goes "
                          "into %@ before anything is written. Not Now "
                          "stops this offer; mutible > Install Antigravity Hooks… keeps it.",
                         kNoPermissionEvent, Tilde(MCAntigravityHooksPath())]
              button:@"Turn On…"
                mute:@"Not Now"
               close:@"Close (it stays closed until mutible starts again)"];
    ColorBar(bar);
    __weak MCInstallBar *weakBar = bar;
    bar.onInstall = ^(NSButton *sender) {
        (void)sender;
        MCInstallAntigravityHooks(weakBar.window, ^(BOOL installed) {
            if (installed) RemoveBars();
        });
    };
    bar.onMute = ^{
        MCInstallBarSetMuted(MCAntigravityHooksOfferKey, YES);
        RemoveBars();
    };
    bar.onClose = ^{ RemoveBars(); };
    [Bars() addObject:bar];
    panel.noticeBar = bar;
    return YES;
}

// ---------------------------------------------------------------- listening
@interface MCAntigravityHooksOfferListener : NSObject
@end

@implementation MCAntigravityHooksOfferListener
+ (void)load {
    static MCAntigravityHooksOfferListener *listener;
    listener = [MCAntigravityHooksOfferListener new];
    NSNotificationCenter *nc = NSNotificationCenter.defaultCenter;
    [nc addObserver:listener selector:@selector(agyStarted:)
               name:MCTerminalAntigravityDidStartNotification object:nil];
    [nc addObserver:listener selector:@selector(settingsChanged:)
               name:MCSettingsDidChangeNotification object:nil];
}

- (void)agyStarted:(NSNotification *)n {
    if ([n.object isKindOfClass:TerminalView.class]) MCOfferAntigravityHooksForTerminal(n.object);
}

- (void)settingsChanged:(NSNotification *)n {
    (void)n;
    for (MCInstallBar *bar in Bars().allObjects) ColorBar(bar);
}
@end
