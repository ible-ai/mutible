// Harness.mm — see Harness.h.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"   // MCTab, closeTabEverywhere:prompt:
#import "SessionStore.h"
#include <algorithm>
#include <atomic>
#include <cstdio>
#include <ctime>
#include <crt_externs.h>
#include <fcntl.h>
#include <libproc.h>
#include <mach-o/dyld.h>
#include <pthread.h>
#include <spawn.h>
#include <objc/runtime.h>
#include <string>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/sysctl.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

#import "AppSettings.h"
#import "ControlServer.h"
#import "TreeDetails.h"   // MCAppDefaults
#import "SessionLink.h"
#import "Terminal.h"
#import "TerminalPanel.h"
#import "Keymap.h"
#import "SpotlightFiles.h"   // MCSpotlightFake
#include "Commands.h"
#include "../../../tests/GuiRetry.h"
#include "../../../tests/GuiSplit.h"

// The panel's close without the question (TerminalPanel.mm), for the
// terminals a suite left open: they go between suites, unasked.
@interface MCTerminalPanel (HarnessPutBack)
- (BOOL)removeTerminal:(TerminalView *)terminal;
@end

int mutible_main(int argc, const char *argv[]);   // mac/src/main.mm, renamed

// ------------------------------------------------------------- registry
namespace {
struct Suite { std::string name; void (*body)(void); };
std::vector<Suite> &suites() {
    static std::vector<Suite> s;
    return s;
}
}  // namespace

void MCGuiRegisterSuite(const char *name, void (*body)(void)) {
    suites().push_back({name, body});
}

// ---------------------------------------------------------------- items
typedef NS_ENUM(NSInteger, MCGuiKind) { MCGuiKindStep, MCGuiKindWait, MCGuiKindAsync, MCGuiKindSuite };

@interface MCGuiItem : NSObject
@property(nonatomic) MCGuiKind kind;
@property(nonatomic, copy) NSString *name;
@property(nonatomic, copy) void (^block)(void);
@property(nonatomic, copy) BOOL (^until)(void);
@property(nonatomic, copy) void (^async)(MCGuiDone);
@property(nonatomic) NSTimeInterval timeout;
@end
@implementation MCGuiItem
@end

static NSMutableArray<MCGuiItem *> *gItems;
static int gPass, gFail, gSlow, gLeaks;
static int gSuitePass, gSuiteFail;
static NSString *gSuite;
// When the suite running began: each suite's line ends with its seconds,
// which CI's split into processes is made from (mac/tests/gui/suite-times.txt).
static CFAbsoluteTime gSuiteStarted;
static NSString *gStep;
static NSMutableArray<NSNumber *> *gAnswers;
static NSMutableArray<NSString *> *gPromptTexts;
static NSMutableArray<NSString *> *gAlerts;
static NSMutableArray<NSString *> *gSheets;
static NSMutableArray<NSURL *> *gOpenedURLs;
static NSMutableArray<NSDictionary *> *gOpenedInApps;
static NSMutableArray<NSString *> *gAppleScripts;   // under @synchronized(NSAppleScript.class)
static NSString * (^gAppleScriptAnswer)(NSString *source, int *error);
static NSString *gLastInformative;
static __weak NSWindow *gLastSheetWindow;
static __weak NSWindow *gKeyWindow;
// The last window the app asked to make key (the swizzles do nothing).
static __weak NSWindow *gMadeKey;
// What failed, by suite, for the first stage's retry (tests/GuiRetry.h);
// gOutside while the end's checks or the run's own limit fail.
static GuiRetry::Results gResults;
static BOOL gOutside;

static void Enqueue(MCGuiItem *item) {
    if (!gItems) gItems = [NSMutableArray array];
    [gItems addObject:item];
}

static NSString *Env(NSString *name) { return NSProcessInfo.processInfo.environment[name]; }

// A factor of at least 1 from the environment (CI sets these; see Harness.h).
static double Factor(NSString *name) {
    const double v = Env(name).doubleValue;
    return v > 1 ? v : 1;
}

double MCGuiWaitScale(void) { return Factor(@"MC_GUI_WAIT_SCALE"); }
double MCGuiTimingScale(void) { return Factor(@"MC_TIMING_SCALE"); }

void MCGuiStep(NSString *name, void (^block)(void)) {
    MCGuiItem *i = [MCGuiItem new];
    i.kind = MCGuiKindStep;
    i.name = name;
    i.block = block;
    Enqueue(i);
}

void MCGuiWait(NSString *what, NSTimeInterval timeout, BOOL (^until)(void)) {
    MCGuiItem *i = [MCGuiItem new];
    i.kind = MCGuiKindWait;
    i.name = what;
    i.until = until;
    i.timeout = timeout * MCGuiWaitScale();
    Enqueue(i);
}

void MCGuiAsync(NSString *name, NSTimeInterval timeout, void (^block)(MCGuiDone)) {
    MCGuiItem *i = [MCGuiItem new];
    i.kind = MCGuiKindAsync;
    i.name = name;
    i.async = block;
    i.timeout = timeout * MCGuiWaitScale();
    Enqueue(i);
}

void MCGuiPause(NSTimeInterval seconds) {
    // Timed from when the pause is reached, not from when the suite queued
    // it (every pause used to end at once in a suite running longer).
    __block NSDate *until = nil;
    MCGuiItem *i = [MCGuiItem new];
    i.kind = MCGuiKindWait;
    i.name = [NSString stringWithFormat:@"a pause of %.1f s", seconds];
    i.until = ^BOOL {
        if (!until) until = [NSDate dateWithTimeIntervalSinceNow:seconds];
        return [until timeIntervalSinceNow] <= 0;
    };
    i.timeout = seconds + 5;
    Enqueue(i);
}

void MCGuiWaitQuiet(NSString *what, NSTimeInterval quiet, NSTimeInterval timeout,
                    NSInteger (^value)(void)) {
    __block NSInteger last = 0;
    __block NSDate *since = nil;
    MCGuiItem *i = [MCGuiItem new];
    i.kind = MCGuiKindWait;
    i.name = what;
    i.until = ^BOOL {
        const NSInteger v = value();
        if (!since || v != last) {
            last = v;
            since = [NSDate date];
            return NO;
        }
        return -since.timeIntervalSinceNow >= quiet;
    };
    i.timeout = timeout * MCGuiWaitScale();
    Enqueue(i);
}

static NSWindow *TestKeyWindow(void);

BOOL MCGuiCheck(BOOL ok, NSString *what, const char *file, int line) {
    if (ok) {
        gPass++;
        gSuitePass++;
        gResults.passed++;
    } else {
        gFail++;
        gSuiteFail++;
        const char *slash = strrchr(file, '/');
        std::printf("  FAIL [%s] %s:%d  %s  (in: %s)\n", gSuite.UTF8String ?: "",
                    slash ? slash + 1 : file, line, what.UTF8String, gStep.UTF8String ?: "");
        char text[1024];
        snprintf(text, sizeof text, "%s:%d  %s  (in: %s)", slash ? slash + 1 : file, line,
                 what.UTF8String, gStep.UTF8String ?: "");
        GuiRetry::noteFailure(gResults, gOutside ? "" : (gSuite.UTF8String ?: ""), text);
        std::fflush(stdout);
        // A picture of the test window as it was (CI keeps them when the job
        // fails), the first few only: a run that goes wrong early can fail
        // every check after.
        NSString *dir = Env(@"MC_GUI_SNAPSHOTS");
        if (dir.length && gFail <= 10 && NSThread.isMainThread) {
            NSString *name = [NSString stringWithFormat:@"fail-%d-%@", gFail, gSuite ?: @"start"];
            @try {
                MCGuiSnapshot(TestKeyWindow().contentView, name);
                std::printf("    a picture of the window: %s/%s.png\n", dir.UTF8String, name.UTF8String);
            } @catch (NSException *e) {
                std::printf("    no picture: %s\n", e.reason.UTF8String ?: "");
            }
            std::fflush(stdout);
        }
    }
    return ok;
}

void MCGuiNote(NSString *format, ...) {
    va_list ap;
    va_start(ap, format);
    NSString *s = [[NSString alloc] initWithFormat:format arguments:ap];
    va_end(ap);
    std::printf("    %s\n", s.UTF8String);
    std::fflush(stdout);
}

double MCGuiThreadCpuMs(void) {
    timespec ts{};
    clock_gettime(CLOCK_THREAD_CPUTIME_ID, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

double MCGuiNowMs(void) {
    timespec ts{};
    clock_gettime(CLOCK_UPTIME_RAW, &ts);
    return ts.tv_sec * 1e3 + ts.tv_nsec / 1e6;
}

BOOL MCGuiTimingSkipped(void) {
    NSString *s = NSProcessInfo.processInfo.environment[@"MC_SKIP_TIMING"];
    return s.length && ![s isEqualToString:@"0"];
}

// Every timing check's share of its bound, for the end of the run's list of
// those closest to failing.
namespace {
struct Timed {
    double ratio;
    std::string line;
};
std::vector<Timed> gTimed;
}  // namespace

static void PrintNearestBounds(void) {
    if (gTimed.empty()) return;
    std::sort(gTimed.begin(), gTimed.end(), [](const Timed &a, const Timed &b) { return a.ratio > b.ratio; });
    std::printf("Timing checks closest to their bounds (CPU time over the bound set on a Mac):\n");
    for (size_t i = 0; i < gTimed.size() && i < 10; i++) std::printf("%s\n", gTimed[i].line.c_str());
}

BOOL MCGuiCheckTime(double ms, double bound, NSString *what, const char *file, int line) {
    if (bound > 0) {
        const char *slash = strrchr(file, '/');
        char buf[512];
        snprintf(buf, sizeof buf, "  NEAR [%s] %s:%d  %s: %.0f%% (%.2f of %.0f ms)", gSuite.UTF8String ?: "",
                 slash ? slash + 1 : file, line, what.UTF8String, 100 * ms / bound, ms, bound);
        gTimed.push_back({ms / bound, buf});
    }
    const double scale = MCGuiTimingScale();
    if (!MCGuiTimingSkipped() && ms >= bound && ms < bound * scale) {
        // Over the bound set on a Mac, within the room this runner is given:
        // a pass, said loudly, so a bound that is being outgrown shows in
        // the job's summary before it fails.
        gSlow++;
        const char *slash = strrchr(file, '/');
        std::printf("  SLOW [%s] %s:%d  %s: %.2f ms of CPU, over its bound of %.0f "
                    "(passed within this runner's x%.2g)\n",
                    gSuite.UTF8String ?: "", slash ? slash + 1 : file, line, what.UTF8String, ms,
                    bound, scale);
        std::fflush(stdout);
    }
    NSString *text = scale > 1
        ? [NSString stringWithFormat:@"%@ under %.0f ms of CPU, x%.2g on this runner (%.2f)", what,
                                     bound, scale, ms]
        : [NSString stringWithFormat:@"%@ under %.0f ms of CPU (%.2f)", what, bound, ms];
    return MCGuiCheck(MCGuiTimingSkipped() || ms < bound * scale, text, file, line);
}

// ---------------------------------------------------------------- world
NSString *MCGuiScratch(void) { return Env(@"MC_GUI_SCRATCH"); }
NSString *MCGuiProject(void) { return [MCGuiScratch() stringByAppendingPathComponent:@"project"]; }
NSString *MCGuiProjectFile(NSString *name) { return [MCGuiProject() stringByAppendingPathComponent:name]; }

NSString *MCGuiBuildDir(void) {
    char buf[PATH_MAX];
    uint32_t size = sizeof buf;
    if (_NSGetExecutablePath(buf, &size) != 0) return @"build";
    char real[PATH_MAX];
    if (!realpath(buf, real)) return @"build";
    return [NSString stringWithUTF8String:real].stringByDeletingLastPathComponent;
}

NSArray<EditorController *> *MCGuiControllers(void) {
    id delegate = NSApp.delegate;
    NSArray *list = [delegate valueForKey:@"controllers"];
    return [list isKindOfClass:NSArray.class] ? list : @[];
}

EditorController *MCGuiController(void) { return MCGuiControllers().lastObject; }

static NSWindow *TestKeyWindow(void) {
    NSWindow *w = gKeyWindow;
    return w ?: MCGuiController().window;
}

void MCGuiSetKeyWindow(NSWindow *window) {
    gKeyWindow = window;
    gMadeKey = nil;
}
NSWindow *MCGuiWindowMadeKey(void) { return gMadeKey; }

void MCGuiAnswerAlerts(NSArray<NSNumber *> *answers) {
    if (!gAnswers) gAnswers = [NSMutableArray array];
    [gAnswers addObjectsFromArray:answers];
}
void MCGuiTypeInPrompts(NSArray<NSString *> *texts) {
    if (!gPromptTexts) gPromptTexts = [NSMutableArray array];
    [gPromptTexts addObjectsFromArray:texts];
}
NSArray<NSString *> *MCGuiAlertsShown(void) { return [gAlerts copy] ?: @[]; }
NSArray<NSString *> *MCGuiSheetsShown(void) { return [gSheets copy] ?: @[]; }
NSArray<NSURL *> *MCGuiOpenedURLs(void) { return [gOpenedURLs copy] ?: @[]; }
NSArray<NSDictionary *> *MCGuiOpenedInApps(void) { return [gOpenedInApps copy] ?: @[]; }
NSArray<NSString *> *MCGuiAppleScripts(void) {
    @synchronized(NSAppleScript.class) { return [gAppleScripts copy] ?: @[]; }
}
void MCGuiSetAppleScriptAnswer(NSString * (^answer)(NSString *source, int *error)) {
    @synchronized(NSAppleScript.class) { gAppleScriptAnswer = answer; }
}
NSString *MCGuiLastAlertInformative(void) { return gLastInformative ?: @""; }
NSWindow *MCGuiLastSheetWindow(void) { return gLastSheetWindow; }

void MCGuiWriteFile(NSString *path, NSString *text) {
    [[NSFileManager defaultManager] createDirectoryAtPath:path.stringByDeletingLastPathComponent
                              withIntermediateDirectories:YES attributes:nil error:nil];
    [text writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
}

void MCGuiSetSettings(NSString *text) {
    MCGuiWriteFile(Env(@"MUTIBLE_SETTINGS"), text);
    [[AppSettings shared] reload];
}

static NSString *FakeLspDir(void) { return [MCGuiScratch() stringByAppendingPathComponent:@"fakelsp"]; }

NSString *MCGuiFakeLsp(NSString *name, id script, NSString *program, NSString *words) {
    NSString *dir = FakeLspDir();
    NSFileManager *fm = [NSFileManager defaultManager];
    [fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
    NSString *scriptPath = [dir stringByAppendingPathComponent:[name stringByAppendingPathExtension:@"json"]];
    NSString *logPath = [dir stringByAppendingPathComponent:[name stringByAppendingPathExtension:@"log"]];
    NSError *error = nil;
    NSData *json = [NSJSONSerialization dataWithJSONObject:script options:0 error:&error];
    if (!json) MCGuiCheck(NO, [NSString stringWithFormat:@"the %@ script is JSON: %@", name, error],
                          __FILE__, __LINE__);
    // Written beside and renamed, so the server never reads half a script.
    NSString *tmp = [scriptPath stringByAppendingString:@".tmp"];
    [json writeToFile:tmp atomically:NO];
    rename(tmp.fileSystemRepresentation, scriptPath.fileSystemRepresentation);
    NSString *exe = [MCGuiBuildDir() stringByAppendingPathComponent:@"fakelsp"];
    if (![fm isExecutableFileAtPath:exe])
        MCGuiCheck(NO, @"build/fakelsp is built (make fakelsp)", __FILE__, __LINE__);
    if (program.length) {
        NSString *bin = [dir stringByAppendingPathComponent:[@"bin-" stringByAppendingString:name]];
        [fm createDirectoryAtPath:bin withIntermediateDirectories:YES attributes:nil error:nil];
        NSString *link = [bin stringByAppendingPathComponent:program];
        [fm removeItemAtPath:link error:nil];
        [fm createSymbolicLinkAtPath:link withDestinationPath:exe error:nil];
        exe = link;
    }
    return [NSString stringWithFormat:@"%@%@%@ --script %@ --log %@", exe, words.length ? @" " : @"",
                                      words ?: @"", scriptPath, logPath];
}

NSArray<NSDictionary *> *MCGuiFakeLspReceived(NSString *name, NSString *method) {
    NSString *log = [FakeLspDir() stringByAppendingPathComponent:[name stringByAppendingPathExtension:@"log"]];
    NSString *text = [NSString stringWithContentsOfFile:log encoding:NSUTF8StringEncoding error:nil];
    NSMutableArray *out = [NSMutableArray array];
    for (NSString *line in [text componentsSeparatedByString:@"\n"]) {
        if (!line.length) continue;
        id m = [NSJSONSerialization JSONObjectWithData:[line dataUsingEncoding:NSUTF8StringEncoding]
                                               options:0 error:nil];
        if (![m isKindOfClass:NSDictionary.class]) continue;
        if (method && ![m[@"method"] isEqual:method]) continue;
        [out addObject:m];
    }
    return out;
}

void MCGuiFakeLspClearLog(NSString *name) {
    NSString *log = [FakeLspDir() stringByAppendingPathComponent:[name stringByAppendingPathExtension:@"log"]];
    truncate(log.fileSystemRepresentation, 0);
}

// AppKit's own stand-ins (a table's rows and their cells) answer only the
// older attribute calls; everything else the NSAccessibility protocol.
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static id AXAttr(id e, NSString *attribute) {
    return [e respondsToSelector:@selector(accessibilityAttributeValue:)]
               ? [e accessibilityAttributeValue:attribute] : nil;
}
#pragma clang diagnostic pop

id MCGuiAXFind(id root, NSAccessibilityRole role, NSString *label) {
    if (!root) return nil;
    NSMutableArray *queue = [NSMutableArray arrayWithObject:root];
    for (NSUInteger i = 0; i < queue.count && i < 20000; i++) {
        id e = queue[i];
        const BOOL modern = [e respondsToSelector:@selector(accessibilityRole)];
        id r = modern ? [e accessibilityRole] : AXAttr(e, NSAccessibilityRoleAttribute);
        id l = modern ? [e accessibilityLabel] : AXAttr(e, NSAccessibilityDescriptionAttribute);
        if ([r isEqual:role] && (!label || [l isEqual:label])) return e;
        id kids = modern ? [e accessibilityChildren] : AXAttr(e, NSAccessibilityChildrenAttribute);
        if ([kids isKindOfClass:NSArray.class]) [queue addObjectsFromArray:kids];
    }
    return nil;
}

void MCGuiSnapshot(NSView *view, NSString *name) {
    NSString *dir = Env(@"MC_GUI_SNAPSHOTS");
    if (!dir.length || !view || NSIsEmptyRect(view.bounds)) return;
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES
                                               attributes:nil error:nil];
    NSBitmapImageRep *rep = [view bitmapImageRepForCachingDisplayInRect:view.bounds];
    [view cacheDisplayInRect:view.bounds toBitmapImageRep:rep];
    NSData *png = [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
    [png writeToFile:[dir stringByAppendingPathComponent:[name stringByAppendingPathExtension:@"png"]]
          atomically:YES];
}

// ------------------------------------------------------- what a suite leaves
// A suite starts from what the one before left, so what one leaves behind
// fails later suites that never touched it (2026-11-14: daily_work left the
// key window pinned to its own window, and git_gutter, git_panel,
// git_actions, git_verbs and git_sync failed on CI). The runner looks at the
// world as each suite starts and again as it ends, and a difference is a
// LEAK line naming the suite, a failed check of that suite, and put back
// where the harness can put it back, so the suites after it start clean.
// MC_GUI_LEAKS=note prints the lines without failing or putting anything
// back.
static NSString *KeysPath(void) {
    NSString *env = Env(@"MUTIBLE_KEYS");
    return env.length ? env.stringByExpandingTildeInPath
                      : [NSHomeDirectory() stringByAppendingPathComponent:@".config/mutible/keys.conf"];
}

static NSString *FileText(NSString *path) {
    return [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:nil];
}

static NSString *Short(NSString *s) {
    if (!s) return @"(none)";
    NSString *one = [[s stringByReplacingOccurrencesOfString:@"\n" withString:@"\\n"]
        stringByReplacingOccurrencesOfString:@"\t" withString:@"\\t"];
    return one.length > 120 ? [[one substringToIndex:120] stringByAppendingString:@"..."] : one;
}

namespace {
struct World {
    NSInteger windows = 0, terminals = 0, sheets = 0;
    NSString *settings, *keys;
    double editorZoom = 0, terminalZoom = 0;
    BOOL showHidden = NO;
    NSInteger treeColumns = 0;
    NSString *browser;   // each window's browser pane, and its agent page
    NSHashTable *terminalViews;   // the terminals themselves, held weakly
};
World gWorldAtStart;
}  // namespace

static World LookAtWorld(void) {
    World w;
    NSArray<EditorController *> *cs = MCGuiControllers();
    w.windows = (NSInteger)cs.count;
    NSMutableArray<NSString *> *browsers = [NSMutableArray array];
    w.terminalViews = [NSHashTable weakObjectsHashTable];
    for (EditorController *c in cs) {
        if (c.window.attachedSheet) w.sheets++;
        @try {
            const BOOL shown = [[c valueForKey:@"browserVisible"] boolValue];
            id b = [c valueForKey:@"browser"];
            const BOOL agent = b && [[b valueForKey:@"hasAgentPage"] boolValue];
            const BOOL agentShown = agent && [[b valueForKey:@"agentPageShown"] boolValue];
            if (shown || agent)
                [browsers addObject:[NSString stringWithFormat:@"%@: browser %@%@",
                                     c.rootPath.lastPathComponent ?: @"?", shown ? @"shown" : @"hidden",
                                     agentShown ? @", the agent page on show"
                                     : agent ? @", an agent page behind" : @""]];
        } @catch (NSException *) {
        }
        @try {
            id panel = [c valueForKey:@"terminalPanel"];
            NSArray *list = [panel valueForKey:@"terminals"];
            if ([list isKindOfClass:NSArray.class]) {
                w.terminals += (NSInteger)list.count;
                for (id t in list) [w.terminalViews addObject:t];
            }
        } @catch (NSException *) {
        }
    }
    w.browser = browsers.count ? [browsers componentsJoinedByString:@"; "] : @"none shown";
    w.settings = FileText(Env(@"MUTIBLE_SETTINGS"));
    w.keys = FileText(KeysPath());
    NSUserDefaults *d = MCAppDefaults();
    w.editorZoom = [d doubleForKey:@"MCEditorZoom"];
    // Read without making it: MCTerminalZoom() writes the key when missing.
    w.terminalZoom = [d objectForKey:@"MCTerminalZoom"] ? [d doubleForKey:@"MCTerminalZoom"]
                                                        : w.editorZoom;
    w.showHidden = [d boolForKey:@"MCShowHiddenFiles"];
    w.treeColumns = [d integerForKey:@"MCTreeColumns"];
    return w;
}

// ---- processes the run leaves
// A process the app starts that outlives it is the run's, never anyone
// else's, when its arguments name the scratch folder or its environment
// carries MC_GUI_SCRATCH for it (every child of the app inherits it). A
// lasting host over SSH (`mutible host --folder ... --lasting`, which
// `--stdio` starts detached, so its parent is launchd) is one: it ends
// after its idle time with nothing unsaved or running, and otherwise never
// (2026-12-22: 32 of remote_ssh's, from many runs, each holding main.tex
// unsaved). The suite's end looks for those no longer under the run (a
// LEAK, ended), and the first stage ends whatever of the world is left
// once the run is over, however it ended.
namespace {
struct WorldProcess {
    pid_t pid = 0, ppid = 0;
    std::string command;
};
}  // namespace

// `text` names `root` (as itself or under /private), followed by the end,
// a slash or a quote, never by more of a longer name.
static bool NamesRoot(const std::string &text, const std::string &root) {
    for (const std::string &r : {root, "/private" + root}) {
        for (size_t at = text.find(r); at != std::string::npos; at = text.find(r, at + 1)) {
            const size_t end = at + r.size();
            if (end == text.size() || text[end] == '/' || text[end] == '\'' || text[end] == '"' ||
                text[end] == ' ')
                return true;
        }
    }
    return false;
}

// This user's processes of the world under `root` (not this one), with
// their parents and command lines.
static std::vector<WorldProcess> WorldProcesses(const std::string &root) {
    std::vector<WorldProcess> found;
    if (root.size() < 10) return found;   // "/tmp/mcgui-" and a name, never anything shorter
    const int count = proc_listallpids(nullptr, 0);
    if (count <= 0) return found;
    std::vector<pid_t> pids((size_t)count + 64);
    const int n = proc_listallpids(pids.data(), (int)(pids.size() * sizeof(pid_t)));
    int argmax = 0;
    size_t len = sizeof argmax;
    int mib[3] = {CTL_KERN, KERN_ARGMAX, 0};
    if (sysctl(mib, 2, &argmax, &len, nullptr, 0) != 0 || argmax <= 0) argmax = 1 << 20;
    std::vector<char> buf((size_t)argmax);
    const std::string marker = "MC_GUI_SCRATCH=";
    for (int i = 0; i < n; i++) {
        const pid_t pid = pids[(size_t)i];
        if (pid <= 1 || pid == getpid()) continue;
        struct proc_bsdinfo info = {};
        if (proc_pidinfo(pid, PROC_PIDTBSDINFO, 0, &info, sizeof info) != (int)sizeof info) continue;
        if (info.pbi_uid != getuid()) continue;
        int args[3] = {CTL_KERN, KERN_PROCARGS2, pid};
        size_t size = buf.size();
        if (sysctl(args, 3, buf.data(), &size, nullptr, 0) != 0 || size < sizeof(int)) continue;
        int argc = 0;
        memcpy(&argc, buf.data(), sizeof argc);
        // The executable's path, its padding, argc arguments, then the
        // environment, each ended by a NUL.
        size_t at = sizeof argc;
        while (at < size && buf[at]) at++;
        while (at < size && !buf[at]) at++;
        std::string command;
        bool ours = false;
        for (int a = 0; at < size; a++) {
            const std::string item(buf.data() + at);
            at += item.size() + 1;
            if (a < argc) {
                if (NamesRoot(item, root)) ours = true;
                if (command.size() < 300) command += (a ? " " : "") + item;
            } else if (item.empty()) {
                break;
            } else if (item.compare(0, marker.size(), marker) == 0 && item.substr(marker.size()) == root) {
                ours = true;
            }
        }
        if (!ours) continue;
        WorldProcess p;
        p.pid = pid;
        p.ppid = (pid_t)info.pbi_ppid;
        p.command = command.empty() ? info.pbi_comm : command;
        found.push_back(p);
    }
    return found;
}

// Whether `pid` is a child, grandchild, ... of `ancestor` now.
static bool DescendsFrom(pid_t pid, pid_t ancestor) {
    for (int depth = 0; pid > 1 && depth < 64; depth++) {
        struct proc_bsdinfo info = {};
        if (proc_pidinfo(pid, PROC_PIDTBSDINFO, 0, &info, sizeof info) != (int)sizeof info) return false;
        pid = (pid_t)info.pbi_ppid;
        if (pid == ancestor) return true;
    }
    return false;
}

// The world's processes no longer under this run (their parent gone, or
// started detached), as their pids and lines naming them.
static std::vector<WorldProcess> LeftOnTheirOwn(void) {
    std::vector<WorldProcess> left;
    NSString *scratch = MCGuiScratch();
    if (!scratch.length) return left;
    for (const WorldProcess &p : WorldProcesses(scratch.UTF8String))
        if (!DescendsFrom(p.pid, getpid())) left.push_back(p);
    return left;
}

// SIGTERM (which a host takes as its stop), then SIGKILL for what is still
// there two seconds later; only to pids that still name the world as each
// signal goes.
static void EndWorldProcesses(const std::string &root, std::vector<pid_t> pids) {
    auto still = [&root](std::vector<pid_t> &pids) {
        std::vector<pid_t> now;
        const std::vector<WorldProcess> world = WorldProcesses(root);
        for (pid_t pid : pids)
            for (const WorldProcess &p : world)
                if (p.pid == pid) now.push_back(pid);
        pids = now;
    };
    still(pids);
    for (pid_t pid : pids) kill(pid, SIGTERM);
    for (int i = 0; i < 20 && !pids.empty(); i++) {
        usleep(100 * 1000);
        still(pids);
    }
    for (pid_t pid : pids) kill(pid, SIGKILL);
}

NSDictionary<NSNumber *, NSString *> *MCGuiProcessesOnTheirOwn(void) {
    NSMutableDictionary<NSNumber *, NSString *> *found = [NSMutableDictionary dictionary];
    for (const WorldProcess &p : LeftOnTheirOwn())
        found[@(p.pid)] = [NSString stringWithUTF8String:p.command.c_str()] ?: @"?";
    return found;
}

void MCGuiEndProcessesOnTheirOwn(void) {
    std::vector<pid_t> pids;
    for (const WorldProcess &p : LeftOnTheirOwn()) pids.push_back(p.pid);
    if (!pids.empty()) EndWorldProcesses(MCGuiScratch().UTF8String, pids);
}

static BOOL LeaksFail(void) { return ![Env(@"MC_GUI_LEAKS") isEqualToString:@"note"]; }
static NSUInteger gAlertsAtStart;

// A LEAK fails the suite (what a later suite trips over: a pin, answers, a
// window, a zoom); a LEFT line only warns (a file the harness puts back
// itself, a terminal left open).
static void Leak(NSString *suite, NSString *what, BOOL fails = YES) {
    if (fails) gLeaks++;
    std::printf("  %s [%s] %s\n", fails ? "LEAK" : "LEFT", suite.UTF8String ?: "", what.UTF8String);
    std::fflush(stdout);
    if (fails && LeaksFail()) {
        gFail++;
        gSuiteFail++;
        GuiRetry::noteFailure(gResults, suite.UTF8String ?: "",
                              std::string("LEAK ") + (what.UTF8String ?: ""));
    }
}

// With the session's host on (editor.session-host, MUTIBLE_SESSION_HOST),
// every tab's text as the host has it must be the tab's own, the editor's
// storage for the tab on show: the mirrors never drift, whatever a suite
// did to them. GTK's harness checks the same (checkSessionMirrors).
static void CheckSessionMirrors(NSString *suite) {
    for (EditorController *c in MCGuiControllers()) {
        NSArray<MCTab *> *tabs = nil;
        @try {
            tabs = [c valueForKey:@"tabs"];
        } @catch (NSException *) {
        }
        if (![tabs isKindOfClass:NSArray.class]) continue;
        NSString *why = MCSessionCheckTabs(tabs);
        if (!why.length) continue;
        std::printf("  FAIL [%s] the session's host and the window it renders differ: %s\n",
                    suite.UTF8String ?: "", why.UTF8String);
        std::fflush(stdout);
        gFail++;
        gSuiteFail++;
        GuiRetry::noteFailure(gResults, suite.UTF8String ?: "",
                              std::string("the session's host and the window it renders differ: ") +
                                  (why.UTF8String ?: ""));
    }
}

// Every terminal not open when the suite started, closed unasked (a shell
// still running a command is hung up, as a window's close does).
static void CloseTerminalsLeft(const World &was) {
    for (EditorController *c in MCGuiControllers()) {
        MCTerminalPanel *panel = nil;
        @try {
            panel = [c valueForKey:@"terminalPanel"];
        } @catch (NSException *) {
        }
        if (![panel isKindOfClass:MCTerminalPanel.class]) continue;
        for (TerminalView *t in [panel.terminals copy])
            if (![was.terminalViews containsObject:t]) [panel removeTerminal:t];
    }
}

// Every tab left with unsaved changes, or on a file no longer on disk (which
// the window marks unsaved once it notices), closed unasked. Left open, the
// next suite's Close All or window close asks about it and the harness's
// answer saves it, and a settings tab left so was saved over the next
// suite's settings at its first tab switch (2026-11-21 soak: symbols'
// deleted renamed.txt, swatch_escape's settings.conf).
static void CloseUnsavedTabsLeft(NSString *suite, BOOL putBack) {
    NSFileManager *fm = [NSFileManager defaultManager];
    for (EditorController *c in [MCGuiControllers() copy]) {
        NSArray<MCTab *> *tabs = nil;
        @try {
            tabs = [c valueForKey:@"tabs"];
        } @catch (NSException *) {
        }
        if (![tabs isKindOfClass:NSArray.class]) continue;
        NSMutableArray<MCTab *> *left = [NSMutableArray array];
        NSMutableArray<NSString *> *names = [NSMutableArray array];
        for (MCTab *t in tabs) {
            const BOOL missing = t.loaded && t.fileModDate && t.currentPath.length && !t.isDiff &&
                                 ![fm fileExistsAtPath:t.currentPath];
            if (!t.dirty && !t.gone && !missing) continue;
            [left addObject:t];
            [names addObject:[NSString stringWithFormat:@"%@%@", t.currentPath.lastPathComponent ?: @"untitled",
                                                        t.dirty ? @"" : @" (deleted)"]];
        }
        if (!left.count) continue;
        Leak(suite, [NSString stringWithFormat:@"left %lu tab(s) unsaved in %@, closed unasked: %@",
                                               (unsigned long)left.count,
                                               c.rootPath.lastPathComponent ?: @"a window",
                                               [names componentsJoinedByString:@", "]], NO);
        if (!putBack) continue;
        // A color pick's save, still waiting, would land in the next tab.
        [NSObject cancelPreviousPerformRequestsWithTarget:c selector:@selector(saveCurrentFile:)
                                                   object:nil];
        for (MCTab *t in left) [c closeTabEverywhere:t prompt:NO];
    }
}

static void CheckWhatSuiteLeft(NSString *suite) {
    // A "_" suite runs alone in a process of its own, which it may end.
    // A second app's suite (MC_GUI_SECOND_APP, set by MCGuiRunChildWith) is
    // checked by the suite that started it, not here: its world's processes
    // include that suite's run, which does not descend from it, so the
    // check below took the run for a process left on its own and sent it
    // SIGTERM (pane_windows' child started with --dock-item, 2026-12-24).
    // Not MC_GUI_CHILD: every run has it, set when main re-runs the program
    // in its scratch world, so testing it turned this check off for every
    // suite of every run (#475 to #478): settings, terminals and the
    // session's hosts were no longer put back between suites, and latex
    // and terminal_host met host_reattach's headless session host.
    if (!suite || [suite hasPrefix:@"_"] || getenv("MC_GUI_SECOND_APP")) return;
    CheckSessionMirrors(suite);
    // What windows that closed left on the session's hosts (their documents,
    // terminals and records) is ended, so one suite's never comes back in
    // the next suite's window on the same folder (GTK's endDetached).
    MCSession::endDetached();
    const BOOL putBack = LeaksFail();
    if (gKeyWindow) {
        Leak(suite, @"left the key window pinned (MCGuiSetKeyWindow(nil) at its end)");
        if (putBack) gKeyWindow = nil;
    }
    if (gAnswers.count) {
        NSArray *shown = gAlerts.count > gAlertsAtStart
            ? [gAlerts subarrayWithRange:NSMakeRange(gAlertsAtStart, gAlerts.count - gAlertsAtStart)]
            : @[];
        Leak(suite, [NSString stringWithFormat:@"left %lu alert answer(s) unused, which would answer "
                                               @"a later suite's questions (questions it saw: \"%@\")",
                                               (unsigned long)gAnswers.count,
                                               [shown componentsJoinedByString:@"\", \""]]);
        if (putBack) [gAnswers removeAllObjects];
    }
    if (gPromptTexts.count) {
        Leak(suite, [NSString stringWithFormat:@"left %lu prompt text(s) unused, which would be typed into a later "
                                               @"suite's prompts",
                                               (unsigned long)gPromptTexts.count]);
        if (putBack) [gPromptTexts removeAllObjects];
    }
    World now = LookAtWorld(), was = gWorldAtStart;
    if (now.windows != was.windows)
        Leak(suite, [NSString stringWithFormat:@"left %ld editor window(s) where it found %ld",
                                               (long)now.windows, (long)was.windows]);
    if (now.sheets > was.sheets)
        Leak(suite, [NSString stringWithFormat:@"left %ld sheet(s) open on its windows", (long)now.sheets]);
    if (now.terminals > was.terminals) {
        Leak(suite, [NSString stringWithFormat:@"left %ld terminal(s) open where it found %ld, closed",
                                               (long)now.terminals, (long)was.terminals], NO);
        // Closed, as the two files are put back: the next suite finds the
        // terminals this one found (2026-11-18: run_file, terminal_vt,
        // daily_work, palette and keymap each left some, and control,
        // counting its own from none, failed in every soak round).
        if (putBack) CloseTerminalsLeft(was);
    }
    // Before the two files: closing a settings tab may write it (a color
    // pick's save), which the settings check below then puts back.
    CloseUnsavedTabsLeft(suite, putBack);
    // The two files are the harness's to put back between suites, so a suite
    // that changes them needs no step of its own to undo it; said, not failed.
    if (!(now.settings == was.settings || [now.settings isEqualToString:was.settings])) {
        Leak(suite, [NSString stringWithFormat:@"left settings.conf changed, put back: \"%@\" (was \"%@\")",
                                               Short(now.settings), Short(was.settings)], NO);
        if (putBack && was.settings) MCGuiSetSettings(was.settings);
    }
    if (!(now.keys == was.keys || [now.keys isEqualToString:was.keys])) {
        Leak(suite, [NSString stringWithFormat:@"left keys.conf changed, put back: \"%@\" (was \"%@\")",
                                               Short(now.keys), Short(was.keys)], NO);
        // The app watches the file and reads it again itself.
        if (putBack) {
            if (was.keys) MCGuiWriteFile(KeysPath(), was.keys);
            else [[NSFileManager defaultManager] removeItemAtPath:KeysPath() error:nil];
        }
    }
    if (now.editorZoom != was.editorZoom || now.terminalZoom != was.terminalZoom)
        Leak(suite, [NSString stringWithFormat:@"left the zoom changed: editor %+g, terminals %+g (was "
                                               @"%+g, %+g)", now.editorZoom, now.terminalZoom,
                                               was.editorZoom, was.terminalZoom]);
    if (now.showHidden != was.showHidden)
        Leak(suite, [NSString stringWithFormat:@"left Show Hidden Files %@", now.showHidden ? @"on" : @"off"]);
    // A browser pane left showing narrows the editor of the window the next
    // suite works in (2026-11-17: control's agent page wrapped
    // markdown_side_sync's lines). A warning for now: how many suites leave
    // one was not known when it was added, and none is put back.
    if (![now.browser isEqualToString:was.browser])
        Leak(suite, [NSString stringWithFormat:@"left the browser pane changed: %@ (was %@)", now.browser,
                                               was.browser], NO);
    if (now.treeColumns != was.treeColumns)
        Leak(suite, [NSString stringWithFormat:@"left the tree's columns changed (%ld, was %ld)",
                                               (long)now.treeColumns, (long)was.treeColumns]);
    // Processes of this world running on their own: what a suite starts
    // detached (a lasting host over SSH) it waits out or stops itself, so
    // one still here is a leak (two seconds for one already ending).
    std::vector<WorldProcess> loose = LeftOnTheirOwn();
    for (int i = 0; i < 20 && !loose.empty(); i++) {
        usleep(100 * 1000);
        loose = LeftOnTheirOwn();
    }
    if (!loose.empty()) {
        NSMutableArray<NSString *> *names = [NSMutableArray array];
        std::vector<pid_t> pids;
        for (const WorldProcess &p : loose) {
            [names addObject:[NSString stringWithFormat:@"%d (parent %d) %s", (int)p.pid, (int)p.ppid,
                                                        p.command.c_str()]];
            pids.push_back(p.pid);
        }
        Leak(suite, [NSString stringWithFormat:@"left %lu process(es) of its world running on their own, which "
                                               @"would outlive the run%@: %@",
                                               (unsigned long)loose.size(), putBack ? @" (ended)" : @"",
                                               [names componentsJoinedByString:@"; "]]);
        if (putBack) EndWorldProcesses(MCGuiScratch().UTF8String, pids);
    }
}

// Windows of this process on screen now; there must never be any.
static int gOnScreen;
static void CountOnScreen(void) {
    CFArrayRef list = CGWindowListCopyWindowInfo(kCGWindowListOptionOnScreenOnly, kCGNullWindowID);
    if (!list) return;
    for (NSDictionary *w in (__bridge NSArray *)list)
        if ([w[(__bridge NSString *)kCGWindowOwnerPID] intValue] == getpid()) gOnScreen++;
    CFRelease(list);
}

// ---------------------------------------------------------------- input
static CGEventFlags CGFlags(NSEventModifierFlags f) {
    CGEventFlags g = 0;
    if (f & NSEventModifierFlagCommand) g |= kCGEventFlagMaskCommand;
    if (f & NSEventModifierFlagShift) g |= kCGEventFlagMaskShift;
    if (f & NSEventModifierFlagOption) g |= kCGEventFlagMaskAlternate;
    if (f & NSEventModifierFlagControl) g |= kCGEventFlagMaskControl;
    return g;
}

// The key as the keyboard layout types it, as hardware sends it. A unicode
// string set on the CGEvent (CGEventKeyboardSetUnicodeString) made the menu
// refuse the event even when the characters read back the same ("=" for
// Cmd+=, "o" for Shift+Cmd+O), so the string is set only when the layout
// gives other characters than the ones asked for.
static NSEvent *MenuKeyEvent(unsigned short keyCode, NSEventModifierFlags flags, NSString *chars,
                             BOOL setString) {
    CGEventRef cg = CGEventCreateKeyboardEvent(NULL, keyCode, true);
    CGEventSetFlags(cg, CGFlags(flags));
    if (setString && chars.length) {
        unichar buf[8];
        NSUInteger n = MIN(chars.length, (NSUInteger)8);
        [chars getCharacters:buf range:NSMakeRange(0, n)];
        CGEventKeyboardSetUnicodeString(cg, n, buf);
    }
    NSEvent *e = [NSEvent eventWithCGEvent:cg];
    CFRelease(cg);
    return e;
}

NSRect MCGuiLineTextRect(NSTextView *tv, NSUInteger index) {
    NSLayoutManager *lm = tv.layoutManager;
    const NSUInteger n = tv.string.length;
    if (n == 0) return NSZeroRect;
    index = MIN(index, n - 1);
    [lm ensureLayoutForCharacterRange:lm.allowsNonContiguousLayout ? NSMakeRange(index, 1)
                                                                   : NSMakeRange(0, index + 1)];
    const NSRect r = [lm lineFragmentUsedRectForGlyphAtIndex:[lm glyphIndexForCharacterAtIndex:index]
                                              effectiveRange:nil];
    const NSPoint o = tv.textContainerOrigin;
    return NSOffsetRect(r, o.x, o.y);
}

NSUInteger MCGuiLinesUnder(NSTextView *tv, NSRect rect) {
    NSLayoutManager *lm = tv.layoutManager;
    const NSPoint o = tv.textContainerOrigin;
    const NSRect in = NSOffsetRect(rect, -o.x, -o.y);
    // A little above and below, so a line just past an edge is looked at.
    const NSRect around = NSInsetRect(in, 0, -40);
    [lm ensureLayoutForBoundingRect:around inTextContainer:tv.textContainer];
    const NSRange glyphs = [lm glyphRangeForBoundingRect:around inTextContainer:tv.textContainer];
    __block NSUInteger covered = 0;
    [lm enumerateLineFragmentsForGlyphRange:glyphs
                                 usingBlock:^(NSRect, NSRect used, NSTextContainer *, NSRange, BOOL *) {
        if (NSMinY(used) < NSMaxY(in) - 0.5 && NSMaxY(used) > NSMinY(in) + 0.5) covered++;
    }];
    return covered;
}

BOOL MCGuiPerformMenuKey(NSWindow *window, unsigned short keyCode, NSEventModifierFlags flags,
                         NSString *chars, NSString *charsIgnoringModifiers) {
    NSEvent *e = MenuKeyEvent(keyCode, flags, chars, NO);
    const BOOL asked = (chars.length && ![e.characters isEqualToString:chars]) ||
                       (charsIgnoringModifiers.length &&
                        ![e.charactersIgnoringModifiers isEqualToString:charsIgnoringModifiers] &&
                        ![e.charactersIgnoringModifiers.lowercaseString
                            isEqualToString:charsIgnoringModifiers.lowercaseString]);
    if (asked) e = MenuKeyEvent(keyCode, flags, chars.length ? chars : charsIgnoringModifiers, YES);
    if ([window performKeyEquivalent:e]) return YES;
    return [NSApp.mainMenu performKeyEquivalent:e];
}

void MCGuiSendKeyToApp(NSWindow *window, unsigned short keyCode, NSEventModifierFlags flags,
                       NSString *chars, NSString *charsIgnoringModifiers) {
    NSEvent *e = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
                             modifierFlags:flags
                                 timestamp:NSProcessInfo.processInfo.systemUptime
                              windowNumber:window.windowNumber context:nil
                                characters:chars charactersIgnoringModifiers:charsIgnoringModifiers
                                 isARepeat:NO keyCode:keyCode];
    [NSApp sendEvent:e];
}

BOOL MCGuiPressKey(NSWindow *window, unsigned short keyCode, NSEventModifierFlags flags) {
    NSEvent *made = MenuKeyEvent(keyCode, flags, nil, NO);
    // The same press, addressed to the window, for the monitor's question
    // of what has the keyboard.
    NSEvent *e = [NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint
                             modifierFlags:made.modifierFlags timestamp:0
                              windowNumber:window.windowNumber context:nil
                                characters:made.characters
               charactersIgnoringModifiers:made.charactersIgnoringModifiers
                                 isARepeat:NO keyCode:keyCode];
    if (MCKeymapHandleKeyDown(e)) return YES;
    return MCGuiPerformMenuKey(window, keyCode, flags, nil, nil);
}

void MCGuiUndoGroup(NSUndoManager *undo, void (^block)(void)) {
    BOOL byEvent = undo.groupsByEvent;
    undo.groupsByEvent = NO;
    [undo beginUndoGrouping];
    block();
    [undo endUndoGrouping];
    undo.groupsByEvent = byEvent;
}

static NSMenuItem *MenuItemWhere(NSMenu *menu, BOOL (^match)(NSMenuItem *)) {
    for (NSMenuItem *it in menu.itemArray) {
        if (match(it)) return it;
        if (it.submenu)
            if (NSMenuItem *found = MenuItemWhere(it.submenu, match)) return found;
    }
    return nil;
}

NSMenuItem *MCGuiMenuItemWhere(BOOL (^match)(NSMenuItem *item)) {
    return MenuItemWhere(NSApp.mainMenu, match);
}

static void MenuKeyItems(NSMenu *menu, BOOL windowMenu, NSMutableArray<NSMenuItem *> *out) {
    windowMenu = windowMenu || menu == NSApp.windowsMenu;
    for (NSMenuItem *it in menu.itemArray) {
        if (it.submenu) MenuKeyItems(it.submenu, windowMenu, out);
        if (!it.keyEquivalent.length || it.isAlternate) continue;
        if (it.action == NSSelectorFromString(@"orderFrontCharacterPalette:") ||
            it.action == NSSelectorFromString(@"startDictation:"))
            continue;
        if (it.keyEquivalentModifierMask & NSEventModifierFlagFunction) continue;   // tiling
        // In the Window menu, only the registry's rows (Minimize, Zoom, Bring
        // All to Front) are mutible's: AppKit fills in the rest.
        if (windowMenu && (!it.action || !Commands::findBySelector(
                                             NSStringFromSelector(it.action).UTF8String, (int)it.tag)))
            continue;
        [out addObject:it];
    }
}

NSArray<NSMenuItem *> *MCGuiMenuKeyItems(void) {
    NSMutableArray<NSMenuItem *> *items = [NSMutableArray array];
    MenuKeyItems(NSApp.mainMenu, NO, items);
    return items;
}

NSString *MCGuiMenuKeyName(NSEventModifierFlags mask, NSString *key) {
    NSEventModifierFlags m = mask & (NSEventModifierFlagCommand | NSEventModifierFlagShift |
                                     NSEventModifierFlagOption | NSEventModifierFlagControl);
    if (![key.lowercaseString isEqualToString:key]) {
        m |= NSEventModifierFlagShift;
        key = key.lowercaseString;
    }
    return [NSString stringWithFormat:@"%lu:%@", (unsigned long)m, key];
}

NSDictionary<NSString *, NSArray<NSString *> *> *MCGuiMenuKeys(void) {
    NSMutableDictionary<NSString *, NSMutableArray<NSString *> *> *keys = [NSMutableDictionary dictionary];
    for (NSMenuItem *it in MCGuiMenuKeyItems()) {
        NSString *k = MCGuiMenuKeyName(it.keyEquivalentModifierMask, it.keyEquivalent);
        if (!keys[k]) keys[k] = [NSMutableArray array];
        [keys[k] addObject:it.title];
    }
    return keys;
}

// ------------------------------------------------------------ processes
void MCGuiRunProcess(NSArray<NSString *> *argv, NSDictionary<NSString *, NSString *> *env,
                     void (^done)(int status, NSString *out, NSString *err)) {
    NSTask *task = [NSTask new];
    task.executableURL = [NSURL fileURLWithPath:argv.firstObject];
    task.arguments = [argv subarrayWithRange:NSMakeRange(1, argv.count - 1)];
    NSMutableDictionary *e = [NSProcessInfo.processInfo.environment mutableCopy];
    [e addEntriesFromDictionary:env ?: @{}];
    task.environment = e;
    task.currentDirectoryURL = [NSURL fileURLWithPath:MCGuiProject()];
    NSPipe *outPipe = [NSPipe pipe], *errPipe = [NSPipe pipe];
    task.standardOutput = outPipe;
    task.standardError = errPipe;
    task.standardInput = [NSFileHandle fileHandleWithNullDevice];
    NSError *error = nil;
    if (![task launchAndReturnError:&error]) {
        done(-1, @"", error.localizedDescription ?: @"could not start");
        return;
    }
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        __block NSData *errData = nil;
        dispatch_group_t g = dispatch_group_create();
        dispatch_group_async(g, dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            errData = [errPipe.fileHandleForReading readDataToEndOfFile];
        });
        NSData *outData = [outPipe.fileHandleForReading readDataToEndOfFile];
        dispatch_group_wait(g, DISPATCH_TIME_FOREVER);
        [task waitUntilExit];
        int status = task.terminationStatus;
        NSString *out = [[NSString alloc] initWithData:outData encoding:NSUTF8StringEncoding] ?: @"";
        NSString *err = [[NSString alloc] initWithData:errData encoding:NSUTF8StringEncoding] ?: @"";
        dispatch_async(dispatch_get_main_queue(), ^{
            @try { done(status, out, err); }
            @catch (NSException *e) {
                MCGuiCheck(NO, [NSString stringWithFormat:@"exception: %@ %@", e.name, e.reason],
                           __FILE__, __LINE__);
            }
        });
    });
}

void MCGuiRunChild(NSString *suite, NSString *folder, void (^done)(int status, NSString *out)) {
    MCGuiRunChildWith(suite, folder.length ? @[folder] : @[], nil, done);
}

void MCGuiRunChildWith(NSString *suite, NSArray<NSString *> *arguments,
                       NSDictionary<NSString *, NSString *> *env,
                       void (^done)(int status, NSString *out)) {
    NSString *defaults = [Env(@"MUTIBLE_DEFAULTS_SUITE") stringByAppendingString:@".child"];
    NSString *program = [MCGuiBuildDir() stringByAppendingPathComponent:@"guitest"];
    // MC_GUI_SECOND_APP: a second app in the same world, whose suite
    // leaves the end-of-suite check to this one (CheckWhatSuiteLeft).
    NSMutableDictionary *all = [@{@"MC_GUI_CHILD": @"1", @"MC_GUI_SECOND_APP": @"1",
                                  @"MC_GUI_SUITES": suite, @"MC_GUI_KEEP": @"1",
                                  @"MUTIBLE_DEFAULTS_SUITE": defaults, @"MC_GUI_RESULTS": @"",
                                  @"MC_GUI_SHUFFLE": @""} mutableCopy];
    [all addEntriesFromDictionary:env ?: @{}];
    MCGuiRunProcess([@[program] arrayByAddingObjectsFromArray:arguments ?: @[]], all,
                    ^(int status, NSString *out, NSString *err) {
                        done(status, [out stringByAppendingString:err ?: @""]);
                    });
}

// --------------------------------------------------------------- runner
@interface MCGuiRunner : NSObject
+ (instancetype)shared;
- (void)start;
- (void)finish;
@end

// The words of a list of suite names (MC_GUI_SUITES, MC_GUI_SKIP_SUITES).
static NSArray<NSString *> *SuiteNames(NSString *list) {
    NSMutableArray<NSString *> *out = [NSMutableArray array];
    NSCharacterSet *blanks = NSCharacterSet.whitespaceAndNewlineCharacterSet;
    for (NSString *w in [list ?: @"" componentsSeparatedByCharactersInSet:blanks])
        if (w.length) [out addObject:w];
    return out;
}

// A main thread that never comes back: a step stuck in a loop (a layout
// that never settles, 2026-12-21) holds the run loop, so neither a wait's
// limit nor the run's own (both on the main thread) can end the run, and
// CI's job was cancelled at its limit with nothing said. A thread of its
// own watches the runner's beat (every 50 ms while a suite waits); when
// none comes for MC_GUI_STUCK_SECONDS (120, times MC_GUI_WAIT_SCALE), it
// says which suite and step, samples the process (the main thread's
// stack, where it is stuck), and ends the run as failed. No retry follows
// (the run did not end itself, tests/GuiRetry.h): it would stick again.
static std::atomic<double> gBeat{0};
static std::atomic<bool> gBeatEnded{false};
static char gBeatSuite[128], gBeatStep[512];

static void Beat(void) {
    gBeat = CFAbsoluteTimeGetCurrent();
}

static void NoteBeatPlace(void) {
    // Copied out on the main thread, so the watcher reads plain bytes.
    snprintf(gBeatSuite, sizeof gBeatSuite, "%s", gSuite.UTF8String ?: "");
    snprintf(gBeatStep, sizeof gBeatStep, "%s", gStep.UTF8String ?: "");
}

static void *WatchTheMainThread(void *) {
    const double limit =
        (Env(@"MC_GUI_STUCK_SECONDS").doubleValue > 0 ? Env(@"MC_GUI_STUCK_SECONDS").doubleValue : 120) *
        MCGuiWaitScale();
    for (;;) {
        sleep(2);
        if (gBeatEnded) return nullptr;
        const double quiet = CFAbsoluteTimeGetCurrent() - gBeat.load();
        if (quiet < limit) continue;
        std::printf("  FAIL [%s] Harness.mm  the main thread has not come back for %.0f s: the run is "
                    "stuck and ends here  (in: %s)\n",
                    gBeatSuite, quiet, gBeatStep);
        std::fflush(stdout);
        // Where it is stuck: two seconds of samples, the main thread's part.
        char out[] = "/tmp/mcgui-stuck-XXXXXX";
        const int fd = mkstemp(out);
        if (fd >= 0) close(fd);
        char pid[16];
        snprintf(pid, sizeof pid, "%d", getpid());
        const char *argv[] = {"/usr/bin/sample", pid, "2", "-mayDie", "-file", out, nullptr};
        pid_t sampler = 0;
        posix_spawn_file_actions_t hush;   // sample's own chatter
        posix_spawn_file_actions_init(&hush);
        posix_spawn_file_actions_addopen(&hush, 1, "/dev/null", O_WRONLY, 0);
        posix_spawn_file_actions_addopen(&hush, 2, "/dev/null", O_WRONLY, 0);
        const bool spawned = fd >= 0 && posix_spawn(&sampler, argv[0], &hush, nullptr, (char *const *)argv,
                                                     *_NSGetEnviron()) == 0;
        posix_spawn_file_actions_destroy(&hush);
        if (spawned) {
            int st = 0;
            while (waitpid(sampler, &st, 0) < 0 && errno == EINTR) {
            }
            // The main thread's trunk (its first 40 lines), then each of
            // this program's own functions under it, once, in the order
            // they first show: the whole tree is thousands of lines.
            FILE *f = fopen(out, "r");
            char line[4096];
            int shown = 0, trunk = 0;
            bool inMain = false;
            std::vector<std::string> ours;
            char exe[PATH_MAX];
            uint32_t size = sizeof exe;
            _NSGetExecutablePath(exe, &size);
            const char *slash = strrchr(exe, '/');
            const std::string mark = std::string("(in ") + (slash ? slash + 1 : exe) + ")";
            while (f && fgets(line, sizeof line, f)) {
                if (strstr(line, "com.apple.main-thread")) {
                    inMain = true;
                    std::printf("    the main thread, sampled for 2 s:\n");
                    continue;
                } else if (inMain && (line[0] == '\n' || strstr(line, "Thread_"))) {
                    break;
                }
                if (!inMain) continue;
                line[strcspn(line, "\n")] = 0;
                if (trunk < 40) {
                    if (strlen(line) > 220) strcpy(line + 217, "...");
                    std::printf("    %s\n", line);
                    trunk++;
                    shown++;
                }
                const char *in = strstr(line, mark.c_str());
                if (!in) continue;
                // "<tree> <count> <function>  (in guitest) + <offset>"
                const char *p = line;
                while (*p && !isdigit((unsigned char)*p)) p++;
                while (isdigit((unsigned char)*p)) p++;
                while (*p == ' ') p++;
                std::string fn(p, in - p);
                while (!fn.empty() && fn.back() == ' ') fn.pop_back();
                if (!fn.empty() && std::find(ours.begin(), ours.end(), fn) == ours.end() && ours.size() < 40)
                    ours.push_back(fn);
            }
            if (f) fclose(f);
            if (!ours.empty()) std::printf("    this program's functions in it:\n");
            for (const std::string &fn : ours) std::printf("      %s\n", fn.c_str());
            if (!shown) std::printf("    (no sample of the main thread)\n");
        }
        if (fd >= 0) unlink(out);
        // The scratch world goes, as at a run's end (the main thread is
        // not coming back to remove it).
        NSString *scratch = MCGuiScratch();
        if (scratch.length && !Env(@"MC_GUI_KEEP").length && [scratch hasPrefix:@"/tmp/mcgui-"])
            [[NSFileManager defaultManager] removeItemAtPath:scratch error:nil];
        std::printf("\nGUI checks: stuck in %s after %.0f s without the main thread\n", gBeatSuite, quiet);
        std::fflush(stdout);
        _exit(1);
    }
}

@implementation MCGuiRunner {
    NSUInteger _index;
    MCGuiItem *_waiting;
    NSDate *_deadline;
    BOOL _asyncDone;
    NSDate *_started;
}

+ (instancetype)shared {
    static MCGuiRunner *r;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ r = [MCGuiRunner new]; });
    return r;
}

- (void)start {
    _started = [NSDate date];
    Beat();
    pthread_t watcher;
    if (pthread_create(&watcher, nullptr, WatchTheMainThread, nullptr) == 0) pthread_detach(watcher);
    NSString *only = Env(@"MC_GUI_SUITES");
    NSArray<NSString *> *wanted = SuiteNames(only);
    // MC_GUI_SKIP_SUITES leaves suites out: CI runs the list as two
    // processes at once, one naming its half and the other skipping it, so
    // a new suite lands in the second without anyone listing it.
    NSArray<NSString *> *skipped = SuiteNames(Env(@"MC_GUI_SKIP_SUITES"));
    // A name in either list that no suite has is a failure, not a silent
    // skip: a suite renamed after CI's list named it would otherwise run in
    // neither half.
    NSMutableSet<NSString *> *known = [NSMutableSet set];
    for (const Suite &s : suites()) [known addObject:[NSString stringWithUTF8String:s.name.c_str()]];
    for (NSString *w in [wanted arrayByAddingObjectsFromArray:skipped])
        if (![known containsObject:w])
            MCGuiCheck(NO, [NSString stringWithFormat:@"no suite is named \"%@\"", w], __FILE__, __LINE__);
    std::vector<const Suite *> chosen;
    for (const Suite &s : suites()) {
        NSString *name = [NSString stringWithUTF8String:s.name.c_str()];
        if (wanted.count && ![wanted containsObject:name]) continue;
        if ([skipped containsObject:name]) continue;
        // A suite named with a leading underscore is a part another suite
        // runs in a process of its own (BackupsSuite): only when named.
        if (!wanted.count && [name hasPrefix:@"_"]) continue;
        chosen.push_back(&s);
    }
    // MC_GUI_SHARD=<k>/<n>: this process's share of the chosen suites, CI
    // running n processes at once (.github/workflows/ci.yml), split by the
    // time each suite took on CI (tests/GuiSplit.h) as the table says,
    // MC_GUI_SUITE_TIMES or mac/tests/gui/suite-times.txt beside the build.
    // Suites named (a retry, a "_" child app, `guitest a b`) are run
    // whole: the share is of the full list only.
    NSString *shard = Env(@"MC_GUI_SHARD");
    if (shard.length && !wanted.count) {
        int k = 0, n = 0;
        if (!GuiSplit::parseShard(shard.UTF8String, &k, &n)) {
            MCGuiCheck(NO, [NSString stringWithFormat:@"MC_GUI_SHARD is \"%@\", not <k>/<n>", shard],
                       __FILE__, __LINE__);
        } else {
            NSString *tablePath = Env(@"MC_GUI_SUITE_TIMES");
            if (!tablePath.length) {
                char exe[PATH_MAX];
                uint32_t size = sizeof exe;
                _NSGetExecutablePath(exe, &size);
                tablePath = [[[[NSString stringWithUTF8String:exe] stringByResolvingSymlinksInPath]
                    stringByDeletingLastPathComponent]
                    stringByAppendingPathComponent:@"../mac/tests/gui/suite-times.txt"];
            }
            NSString *text = [NSString stringWithContentsOfFile:tablePath encoding:NSUTF8StringEncoding
                                                          error:NULL];
            MCGuiCheck(text != nil, [NSString stringWithFormat:@"the suites' times, %@, can be read",
                                     tablePath], __FILE__, __LINE__);
            const auto times = GuiSplit::parseTimes(text.UTF8String ?: "");
            std::vector<std::string> names;
            for (const Suite *s : chosen) names.push_back(s->name);
            const std::vector<int> where = GuiSplit::split(names, times, n);
            std::vector<const Suite *> mine;
            double seconds = 0;
            std::string lacking;
            for (size_t i = 0; i < chosen.size(); i++) {
                if (where[i] != k - 1) continue;
                mine.push_back(chosen[i]);
                const auto t = times.find(names[i]);
                seconds += t != times.end() ? t->second : GuiSplit::unknownTime(times);
                if (t == times.end()) lacking += " " + names[i];
            }
            std::printf("Share %d of %d: %zu of %zu suites, %.0f s by their times on CI%s%s\n", k, n,
                        mine.size(), chosen.size(), seconds,
                        lacking.empty() ? "" : "; not in the table yet, so counted at its median:",
                        lacking.c_str());
            std::fflush(stdout);
            chosen = mine;
        }
    }
    // MC_GUI_SHUFFLE=<seed>: the chosen suites in the order the seed gives
    // (tests/GuiRetry.h), the same on every machine, so the soak
    // workflow's rounds can be replayed. Otherwise the order they are
    // linked in.
    NSString *shuffle = Env(@"MC_GUI_SHUFFLE");
    if (shuffle.length) {
        uint64_t seed = 0;
        if (!GuiRetry::parseSeed(shuffle.UTF8String, &seed)) {
            MCGuiCheck(NO, [NSString stringWithFormat:@"MC_GUI_SHUFFLE is \"%@\", not a number", shuffle],
                       __FILE__, __LINE__);
        } else {
            std::vector<const Suite *> order;
            for (size_t i : GuiRetry::shuffledOrder(chosen.size(), seed)) order.push_back(chosen[i]);
            chosen = order;
            std::printf("Suite order shuffled with MC_GUI_SHUFFLE=%llu (the same seed and suites "
                        "replay it)\n", (unsigned long long)seed);
            std::fflush(stdout);
        }
    }
    int ran = 0;
    for (const Suite *s : chosen) {
        MCGuiItem *marker = [MCGuiItem new];
        marker.kind = MCGuiKindSuite;
        marker.name = [NSString stringWithUTF8String:s->name.c_str()];
        Enqueue(marker);
        s->body();
        ran++;
    }
    if (!ran) {
        std::printf("No suite matched \"%s\".\n", only.UTF8String ?: "");
        [self finish];
        return;
    }
    [self schedule];
}

- (void)schedule {
    [self performSelector:@selector(next) withObject:nil afterDelay:0.01
                  inModes:@[NSRunLoopCommonModes]];
}

- (void)endSuite {
    if (gSuite)
        std::printf("%s: %d passed, %d failed (%.1f s)\n", gSuite.UTF8String, gSuitePass, gSuiteFail,
                    CFAbsoluteTimeGetCurrent() - gSuiteStarted);
    std::fflush(stdout);
}

- (void)next {
    Beat();
    if (_waiting) {
        BOOL finished = NO, timedOut = [_deadline timeIntervalSinceNow] < 0;
        if (_waiting.kind == MCGuiKindWait) {
            @try { finished = _waiting.until(); }
            @catch (NSException *e) {
                MCGuiCheck(NO, [NSString stringWithFormat:@"exception: %@", e.reason], __FILE__, __LINE__);
                finished = YES;
            }
        } else {
            finished = _asyncDone;
        }
        if (!finished && !timedOut) {
            [self performSelector:@selector(next) withObject:nil afterDelay:0.05
                          inModes:@[NSRunLoopCommonModes]];
            return;
        }
        if (!finished)
            MCGuiCheck(NO, [NSString stringWithFormat:@"timed out after %.0f s: %@",
                            _waiting.timeout, _waiting.name], __FILE__, __LINE__);
        _waiting = nil;
    }
    if (_index >= gItems.count) {
        gStep = @"what the suite left";
        CheckWhatSuiteLeft(gSuite);
        [self endSuite];
        [self finish];
        return;
    }
    CountOnScreen();
    MCGuiItem *item = gItems[_index++];
    gStep = item.name;
    NoteBeatPlace();
    switch (item.kind) {
    case MCGuiKindSuite:
        gStep = @"what the suite left";
        CheckWhatSuiteLeft(gSuite);
        gStep = item.name;
        [self endSuite];
        gSuite = item.name;
        gSuitePass = gSuiteFail = 0;
        gSuiteStarted = CFAbsoluteTimeGetCurrent();
        gWorldAtStart = LookAtWorld();
        gAlertsAtStart = gAlerts.count;
        std::printf("Suite %s\n", item.name.UTF8String);
        std::fflush(stdout);
        NoteBeatPlace();
        // The app's current event is the last one the run loop took, which
        // a suite's synthetic clicks and keys can leave behind: compare's
        // left one with Command held, and find_bar after it read its plain
        // Return in the replace field as Command+Return, Replace All
        // (2026-12-22, when CI's split first ran them in that order). An
        // event of no kind, taken before the suite's first step, is the
        // current one instead.
        [NSApp postEvent:[NSEvent otherEventWithType:NSEventTypeApplicationDefined location:NSZeroPoint
                                       modifierFlags:0 timestamp:0 windowNumber:0 context:nil
                                             subtype:0 data1:0 data2:0]
                 atStart:YES];
        break;
    case MCGuiKindStep:
        if (Env(@"MC_GUI_VERBOSE").length) MCGuiNote(@"%@", item.name);
        @try { item.block(); }
        @catch (NSException *e) {
            MCGuiCheck(NO, [NSString stringWithFormat:@"exception: %@ %@", e.name, e.reason],
                       __FILE__, __LINE__);
        }
        break;
    case MCGuiKindWait:
        _waiting = item;
        _deadline = [NSDate dateWithTimeIntervalSinceNow:item.timeout];
        break;
    case MCGuiKindAsync: {
        _waiting = item;
        _deadline = [NSDate dateWithTimeIntervalSinceNow:item.timeout];
        _asyncDone = NO;
        __weak MCGuiRunner *weakSelf = self;
        MCGuiItem *mine = item;
        @try {
            item.async(^{
                MCGuiRunner *s = weakSelf;
                if (s && s->_waiting == mine) s->_asyncDone = YES;
            });
        } @catch (NSException *e) {
            MCGuiCheck(NO, [NSString stringWithFormat:@"exception: %@", e.reason], __FILE__, __LINE__);
            _asyncDone = YES;
        }
        break;
    }
    }
    [self schedule];
}

- (void)finish {
    gBeatEnded = true;
    CountOnScreen();
    gStep = @"the end";
    gOutside = YES;
    MCGuiCheck(gOnScreen == 0, @"no window of this process was ever on screen", __FILE__, __LINE__);
    std::printf("\nGUI checks: %d passed, %d failed (%.1f s)\n", gPass, gFail,
                -[_started timeIntervalSinceNow]);
    if (gSlow || gLeaks)
        std::printf("Also: %d timing check(s) over their bound within this runner's room, "
                    "%d leak(s) between suites\n", gSlow, gLeaks);
    PrintNearestBounds();
    std::fflush(stdout);
    // The windows go (their shells hung up and reaped), then the world.
    for (EditorController *c in [MCGuiControllers() copy]) [c.window close];
    // What closing them wrote down (the last window's record, kept) is in
    // sessions.json before the process goes, as quitting flushes it: a
    // child app's parent reads the file next.
    MCSessionsFlush();
    MCControlServerStop();
    NSString *suite = Env(@"MUTIBLE_DEFAULTS_SUITE");
    if (suite.length) [[NSUserDefaults standardUserDefaults] removePersistentDomainForName:suite];
    NSString *scratch = MCGuiScratch();
    if (scratch.length && !Env(@"MC_GUI_KEEP").length && [scratch hasPrefix:@"/tmp/mcgui-"])
        [[NSFileManager defaultManager] removeItemAtPath:scratch error:nil];
    else if (scratch.length)
        std::printf("Scratch kept in %s\n", scratch.UTF8String);
    std::fflush(stdout);
    // What failed, for the first stage, which may retry a failed suite
    // (MC_GUI_RETRIES; "_" children are given none to write).
    gResults.complete = YES;
    if (Env(@"MC_GUI_RESULTS").length) GuiRetry::writeResults(Env(@"MC_GUI_RESULTS").UTF8String, gResults);
    _exit(gFail ? 1 : 0);
}
@end

// -------------------------------------------------------------- swizzles
static void Replace(Class c, SEL sel, id block) {
    Method m = class_getInstanceMethod(c, sel);
    IMP imp = imp_implementationWithBlock(block);
    if (m && class_addMethod(c, sel, imp, method_getTypeEncoding(m))) return;   // a subclass's own
    if (m) method_setImplementation(m, imp);
}

static void ReplaceClass(Class c, SEL sel, id block) {
    Method m = class_getClassMethod(c, sel);
    if (m) method_setImplementation(m, imp_implementationWithBlock(block));
}

// An exception AppKit cannot recover from (one thrown in drawRect: or a
// layout pass) ends the process through +[NSApplication _crashOnException:]
// with only "Trace/BPT trap" to show for it. Say which exception, in which
// suite and step, and where it was thrown, before letting it crash.
static void ReportFatalException(NSException *e) {
    std::fprintf(stdout, "\nFATAL exception in [%s] (step: %s): %s: %s\n%s\n",
                 gSuite.UTF8String ?: "?", gStep.UTF8String ?: "?",
                 e.name.UTF8String ?: "?", e.reason.UTF8String ?: "",
                 [e.callStackSymbols componentsJoinedByString:@"\n"].UTF8String ?: "");
    std::fflush(stdout);
}

static void InstallExceptionReporting(void) {
    NSSetUncaughtExceptionHandler([](NSException *e) { ReportFatalException(e); });
    Class meta = object_getClass(NSApplication.class);
    SEL sel = NSSelectorFromString(@"_crashOnException:");
    Method m = class_getInstanceMethod(meta, sel);
    if (!m) return;
    typedef void (*Crash)(id, SEL, NSException *);
    Crash original = (Crash)method_getImplementation(m);
    method_setImplementation(m, imp_implementationWithBlock(^(id cls, NSException *e) {
        ReportFatalException(e);
        original(cls, sel, e);
    }));
}

static void InstallSwizzles(void) {
    InstallExceptionReporting();
    // Quick Open never asks this machine's Spotlight: it finds nothing
    // unless a suite answers for it (QuickOpenElsewhereSuite.mm).
    MCSpotlightFake = ^(NSArray<NSString *> *words, void (^answer)(NSArray<NSString *> *paths)) {
        (void)words;
        answer(@[]);
    };
    Class W = NSWindow.class;
    Replace(W, @selector(makeKeyAndOrderFront:), ^(NSWindow *w, id) { gMadeKey = w; });
    Replace(W, @selector(orderFront:), ^(id, id) {});
    Replace(W, @selector(orderFrontRegardless), ^(id) {});
    Replace(W, @selector(orderWindow:relativeTo:), ^(id, NSWindowOrderingMode, NSInteger) {});
    Replace(W, @selector(makeKeyWindow), ^(NSWindow *w) { gMadeKey = w; });
    Replace(W, @selector(makeMainWindow), ^(id) {});
    Replace(W, @selector(addChildWindow:ordered:), ^(id, NSWindow *, NSWindowOrderingMode) {});
    Replace(W, @selector(isKeyWindow), ^BOOL(NSWindow *w) { return w == TestKeyWindow(); });
    Replace(W, @selector(isMainWindow), ^BOOL(NSWindow *w) { return w == TestKeyWindow(); });
    Class A = NSApplication.class;
    Replace(A, @selector(keyWindow), ^NSWindow *(id) { return TestKeyWindow(); });
    Replace(A, @selector(mainWindow), ^NSWindow *(id) { return TestKeyWindow(); });
    Replace(A, @selector(activateIgnoringOtherApps:), ^(id, BOOL) {});
    Replace(A, @selector(activate), ^(id) {});
    {
        Method m = class_getInstanceMethod(A, @selector(setActivationPolicy:));
        typedef BOOL (*SetPolicy)(id, SEL, NSApplicationActivationPolicy);
        SetPolicy original = (SetPolicy)method_getImplementation(m);
        method_setImplementation(m, imp_implementationWithBlock(^BOOL(id app, NSApplicationActivationPolicy) {
            return original(app, @selector(setActivationPolicy:),
                            NSApplicationActivationPolicyProhibited);
        }));
    }
    Replace(NSAlert.class, @selector(runModal), ^NSModalResponse(NSAlert *a) {
        if (!gAlerts) gAlerts = [NSMutableArray array];
        [gAlerts addObject:a.messageText ?: @""];
        gLastInformative = [a.informativeText copy];
        if (gPromptTexts.count && [a.accessoryView isKindOfClass:NSTextField.class]) {
            ((NSTextField *)a.accessoryView).stringValue = gPromptTexts.firstObject;
            [gPromptTexts removeObjectAtIndex:0];
        }
        if (gAnswers.count) {
            NSModalResponse r = gAnswers.firstObject.integerValue;
            [gAnswers removeObjectAtIndex:0];
            return r;
        }
        return NSAlertFirstButtonReturn;
    });
    Replace(NSAlert.class, @selector(beginSheetModalForWindow:completionHandler:),
            ^(NSAlert *a, NSWindow *window, void (^handler)(NSModalResponse)) {
        if (!gSheets) gSheets = [NSMutableArray array];
        [gSheets addObject:a.messageText ?: @""];
        gLastSheetWindow = window;
        NSModalResponse r = [a runModal];
        if (handler) dispatch_async(dispatch_get_main_queue(), ^{ handler(r); });
    });
    ReplaceClass(NSPasteboard.class, @selector(generalPasteboard), ^NSPasteboard *(id) {
        return [NSPasteboard pasteboardWithName:Env(@"MUTIBLE_PASTEBOARD") ?: @"ai.ible.mutible.guitest"];
    });
    Replace(NSWorkspace.class, @selector(openURL:), ^BOOL(id, NSURL *url) {
        if (!gOpenedURLs) gOpenedURLs = [NSMutableArray array];
        if (url) [gOpenedURLs addObject:url];
        return YES;
    });
    Replace(NSWorkspace.class, @selector(openURLs:withApplicationAtURL:configuration:completionHandler:),
            ^(id, NSArray<NSURL *> *urls, NSURL *app, NSWorkspaceOpenConfiguration *cfg,
              void (^handler)(NSRunningApplication *, NSError *)) {
        if (!gOpenedInApps) gOpenedInApps = [NSMutableArray array];
        for (NSURL *url in urls)
            [gOpenedInApps addObject:@{@"url": url, @"app": app ?: (id)NSNull.null,
                                       @"activates": @(cfg ? cfg.activates : YES)}];
        if (handler)
            dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{ handler(nil, nil); });
    });
    // No AppleScript runs (browser.open-in.drive): its source is recorded
    // and the suite's block answers, so no Apple Event reaches an app and
    // no Automation prompt can show.
    Replace(NSAppleScript.class, @selector(executeAndReturnError:),
            ^NSAppleEventDescriptor *(NSAppleScript *script, NSDictionary *__autoreleasing *info) {
        NSString *source = script.source ?: @"";
        NSString * (^answer)(NSString *, int *) = nil;
        @synchronized(NSAppleScript.class) {
            if (!gAppleScripts) gAppleScripts = [NSMutableArray array];
            [gAppleScripts addObject:source];
            answer = gAppleScriptAnswer;
        }
        int error = -1743;
        NSString *text = answer ? answer(source, &error) : nil;
        if (answer && text && error == 0) return [NSAppleEventDescriptor descriptorWithString:text];
        if (error == 0) error = -2700;
        if (info)
            *info = @{NSAppleScriptErrorNumber: @(error),
                      NSAppleScriptErrorMessage: @"refused by the GUI checks' harness"};
        return nil;
    });
    Replace(NSAppleScript.class, @selector(compileAndReturnError:),
            ^BOOL(NSAppleScript *script, NSDictionary *__autoreleasing *info) {
        (void)script;
        if (info) *info = @{NSAppleScriptErrorNumber: @(-2700)};
        return NO;
    });
}

// ---------------------------------------------------------------- setup
// The first stage's run, and a stop signal it passed on to it.
static volatile pid_t gRunPid;
static volatile sig_atomic_t gStopSignal;
static void PassStopToRun(int sig) {
    gStopSignal = sig;
    if (gRunPid > 0) kill(gRunPid, sig);
}

// Once the run is over, whatever of its world still runs (a lasting host
// over SSH, a server or shell the app's exit left, the processes of a run
// killed partway) is said and ended, so no run leaves one on the Mac.
// Said, not failed: a suite's own are failed by its LEAK line, and the
// app's _exit leaves its servers' and shells' ends to here.
static void EndWhatTheRunLeft(const std::string &root) {
    const std::vector<WorldProcess> left = WorldProcesses(root);
    if (left.empty()) return;
    std::vector<pid_t> pids;
    std::printf("guitest: %zu process(es) of the run's world still running, ended:\n", left.size());
    for (const WorldProcess &p : left) {
        std::printf("  %d %s\n", (int)p.pid, p.command.c_str());
        pids.push_back(p.pid);
    }
    std::fflush(stdout);
    EndWorldProcesses(root, pids);
}

// The scratch world, made before the real run (see Harness.h).
static NSString *MakeWorld(void) {
    char tmpl[] = "/tmp/mcgui-XXXXXX";
    if (!mkdtemp(tmpl)) { perror("mkdtemp"); exit(2); }
    NSString *root = [NSString stringWithUTF8String:tmpl];
    NSFileManager *fm = [NSFileManager defaultManager];
    for (NSString *d in @[@"home", @"zdot", @"t", @"backups", @"project/src"])
        [fm createDirectoryAtPath:[root stringByAppendingPathComponent:d]
      withIntermediateDirectories:YES attributes:nil error:nil];
    MCGuiWriteFile([root stringByAppendingPathComponent:@"zdot/.zshrc"],
                   @"HISTFILE=$ZDOTDIR/.zsh_history\nPS1='%% '\n");
    MCGuiWriteFile([root stringByAppendingPathComponent:@"settings.conf"],
                   @"lsp.enabled = false\n");
    NSMutableString *big = [NSMutableString string];
    for (int i = 1; i <= 400; i++) [big appendFormat:@"line %d of big.txt\n", i];
    MCGuiWriteFile([root stringByAppendingPathComponent:@"project/big.txt"], big);
    MCGuiWriteFile([root stringByAppendingPathComponent:@"project/README.md"],
                   @"# Project\n\nA scratch project for the GUI checks.\n");
    return root;
}

int main(int argc, const char *argv[]) {
    @autoreleasepool {
        if (!getenv("MC_GUI_CHILD")) {
            // The environment as started, for a retry's fresh run (below).
            std::vector<std::string> startEnv;
            for (char **e = *_NSGetEnviron(); e && *e; e++) startEnv.push_back(*e);
            // Re-run this program in the scratch world, so nothing the app
            // reads at startup (home, defaults, settings) is the user's.
            NSString *root = MakeWorld();
            NSString *suite = [NSString stringWithFormat:@"ai.ible.mutible.guitest.%d", getpid()];
            NSDictionary *env = @{
                @"MC_GUI_CHILD": @"1",
                @"MC_GUI_SCRATCH": root,
                @"HOME": [root stringByAppendingPathComponent:@"home"],
                @"CFFIXED_USER_HOME": [root stringByAppendingPathComponent:@"home"],
                @"ZDOTDIR": [root stringByAppendingPathComponent:@"zdot"],
                @"TMPDIR": [[root stringByAppendingPathComponent:@"t"] stringByAppendingString:@"/"],
                @"MUTIBLE_SETTINGS": [root stringByAppendingPathComponent:@"settings.conf"],
                @"MUTIBLE_DEFAULTS_SUITE": suite,
                @"MUTIBLE_BACKUP_DIR": [root stringByAppendingPathComponent:@"backups"],
                @"MUTIBLE_PASTEBOARD": [suite stringByAppendingString:@".pasteboard"],
                @"MUTIBLE_MATH_CACHE": [root stringByAppendingPathComponent:@"math"],
                // Claude Code's settings and lock files, never ~/.claude's.
                @"CLAUDE_CONFIG_DIR": [root stringByAppendingPathComponent:@"claude"],
                @"GIT_CONFIG_GLOBAL": @"/dev/null",
                @"GIT_CONFIG_NOSYSTEM": @"1",
                @"GIT_AUTHOR_NAME": @"GUI Check", @"GIT_AUTHOR_EMAIL": @"gui@example.invalid",
                @"GIT_COMMITTER_NAME": @"GUI Check",
                @"GIT_COMMITTER_EMAIL": @"gui@example.invalid",
            };
            for (NSString *k in env) MCSetEnv(k.UTF8String, [env[k] UTF8String]);
            NSMutableString *wanted = [NSMutableString string];
            for (int i = 1; i < argc; i++) [wanted appendFormat:@"%s%s", i > 1 ? " " : "", argv[i]];
            MCSetEnv("MC_GUI_SUITES", wanted.UTF8String);
            // A socket left by a process that is gone, as kill -9 leaves one:
            // the app must remove it when it starts.
            pid_t dead = fork();
            if (dead == 0) _exit(0);
            waitpid(dead, nullptr, 0);
            NSString *folder = [root stringByAppendingPathComponent:@"t/Mutible"];
            mkdir(folder.fileSystemRepresentation, 0700);
            NSString *stale = [folder stringByAppendingFormat:@"/%d.sock", dead];
            int fd = socket(AF_UNIX, SOCK_STREAM, 0);
            struct sockaddr_un addr = {};
            addr.sun_family = AF_UNIX;
            strlcpy(addr.sun_path, stale.fileSystemRepresentation, sizeof addr.sun_path);
            bind(fd, (struct sockaddr *)&addr, sizeof addr);
            close(fd);
            MCSetEnv("MC_GUI_STALE_SOCKET", stale.UTF8String);
            char self[PATH_MAX];
            uint32_t size = sizeof self;
            _NSGetExecutablePath(self, &size);
            // What failed goes beside the scratch folder, which the run
            // removes as it ends.
            NSString *results = [root stringByAppendingString:@".results"];
            MCSetEnv("MC_GUI_RESULTS", results.fileSystemRepresentation);
            const char *child[] = {self, [root stringByAppendingPathComponent:@"project"].UTF8String,
                                   nullptr};
            // The run is a child, so that this process can retry a suite
            // that failed (MC_GUI_RETRIES, tests/GuiRetry.h) once it ends.
            std::fflush(stdout);
            const pid_t run = fork();
            if (run == 0) {
                execv(self, (char *const *)child);
                perror("execv");
                _exit(2);
            }
            // Stopped (SIGTERM, Ctrl+C, a hang-up), this stage passes the
            // signal to the run and still ends what the run leaves.
            if (run > 0) {
                gRunPid = run;
                struct sigaction sa = {};
                sa.sa_handler = PassStopToRun;
                sigemptyset(&sa.sa_mask);
                for (int sig : {SIGTERM, SIGINT, SIGHUP}) sigaction(sig, &sa, nullptr);
            }
            int status = 2;
            bool signalled = false;
            if (run > 0) {
                int st = 0;
                while (waitpid(run, &st, 0) < 0 && errno == EINTR) {
                }
                status = WIFEXITED(st) ? WEXITSTATUS(st) : 128 + (WIFSIGNALED(st) ? WTERMSIG(st) : 0);
                signalled = WIFSIGNALED(st);
                if (signalled) {
                    std::printf("\nguitest: the run ended with signal %d\n", WTERMSIG(st));
                    std::fflush(stdout);
                }
            }
            EndWhatTheRunLeft(root.UTF8String);
            // A run a signal ended never removed its world: it goes here,
            // as the run's end would have removed it.
            if ((signalled || gStopSignal) && !getenv("MC_GUI_KEEP"))
                [[NSFileManager defaultManager] removeItemAtPath:root error:nil];
            if (gStopSignal) {   // stopped: no retry
                unlink(results.fileSystemRepresentation);
                return 128 + (int)gStopSignal;
            }
            const char *retries = getenv("MC_GUI_RETRIES");
            status = GuiRetry::retryFailedSuites(status, results.fileSystemRepresentation,
                                                 retries ? atoi(retries) : 0, self, startEnv, stdout);
            unlink(results.fileSystemRepresentation);
            return status == 0 ? 0 : 1;
        }
        InstallSwizzles();
        // MC_GUI_SCROLLBARS=always: scroll bars that always take room, as
        // on a Mac without a trackpad and on CI's runners.
        if ([Env(@"MC_GUI_SCROLLBARS") isEqualToString:@"always"])
            [[NSUserDefaults standardUserDefaults]
                setVolatileDomain:@{@"AppleShowScrollBars": @"Always"} forName:NSArgumentDomain];
        // The checks start once the app has opened its window, and the whole
        // run has 25 minutes (MC_GUI_TOTAL_SECONDS), a backstop only: every
        // wait has its own limit. Ten minutes was hit by full runs on a
        // machine loaded by several builds (the run was about 5 minutes
        // unloaded on 2026-11-08 and grows with every suite).
        [[NSNotificationCenter defaultCenter]
            addObserverForName:NSApplicationDidFinishLaunchingNotification object:nil
                         queue:nil usingBlock:^(NSNotification *) {
            dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.3 * NSEC_PER_SEC)),
                           dispatch_get_main_queue(), ^{ [[MCGuiRunner shared] start]; });
        }];
        const double total = Env(@"MC_GUI_TOTAL_SECONDS").doubleValue > 0
                                 ? Env(@"MC_GUI_TOTAL_SECONDS").doubleValue : 1500;
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(total * NSEC_PER_SEC)),
                       dispatch_get_main_queue(), ^{
            gOutside = YES;
            MCGuiCheck(NO, [NSString stringWithFormat:@"the whole run took over %.0f s", total],
                       __FILE__, __LINE__);
            [[MCGuiRunner shared] finish];
        });
    }
    return mutible_main(argc, argv);
}
