// AntigravityUsageModel.mm — see AntigravityUsageModel.h.
#import "AntigravityUsageModel.h"
#import "AppSettings.h"
#import "Environment.h"
#import "Lsp.h"         // MCSearchDirs
#import "UsageView.h"   // MCUsageModelDidChangeNotification

#include "AntigravityUsage.h"
#include <ctime>
#include <string>
#include <vector>

static NSString *GNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}
static std::string GU8(NSString *s) { return s.UTF8String ? std::string(s.UTF8String) : ""; }

// How long agy may take to answer before it is stopped.
static const double kUsageTimeout = 30;

@interface MCAntigravityUsageModel ()
@property(nonatomic, readwrite, copy) NSArray<NSString *> *lines;
@property(nonatomic, readwrite, copy) NSString *tip;
@property(nonatomic, readwrite) BOOL loaded;
@property(nonatomic, readwrite) NSInteger runs;
@end

@implementation MCAntigravityUsageModel {
    dispatch_queue_t _queue;
    // Only on the main thread.
    BOOL _busy, _again;
    NSDate *_last;
    NSString *_lastLine;   // the shell line _last ran: another program is asked at once
    NSMutableArray *_waiting;
}

+ (instancetype)shared {
    static MCAntigravityUsageModel *model;
    static dispatch_once_t once;
    dispatch_once(&once, ^{ model = [MCAntigravityUsageModel new]; });
    return model;
}

- (instancetype)init {
    if ((self = [super init])) {
        _queue = dispatch_queue_create("mutible.agy-usage", DISPATCH_QUEUE_SERIAL);
        _lines = @[];
        _tip = @"";
        _waiting = [NSMutableArray array];
    }
    return self;
}

- (void)refresh {
    if (_busy) return;
    if (_last && -[_last timeIntervalSinceNow] < AntigravityUsage::kMinInterval &&
        [_lastLine isEqualToString:[MCAntigravityUsageModel shellLine]])
        return;
    [self look:nil];
}

// The line that asks the configured program (agent.command's, `agy` by
// default), and that program's name for the messages.
+ (NSString *)shellLine {
    return GNS(AntigravityUsage::shellLine([AppSettings shared].settings.agentCommand()));
}

+ (NSString *)programName {
    const Settings &s = [AppSettings shared].settings;
    return GNS(AgentHarness::programName(AgentHarness::Kind::Antigravity, s.agentCommand()));
}

- (void)refreshThen:(void (^)(void))done {
    [self look:done ?: ^{}];
}

- (void)look:(void (^)(void))done {
    if (done) [_waiting addObject:[done copy]];
    if (_busy) {
        _again = YES;
        return;
    }
    _busy = YES;
    _again = NO;
    _last = [NSDate date];
    self.runs = self.runs + 1;
    NSArray *callbacks = [_waiting copy];
    [_waiting removeAllObjects];
    // What to run and how, read on the main thread (settings and the
    // environment can change).
    NSString *line = [MCAntigravityUsageModel shellLine];
    NSString *program = [MCAntigravityUsageModel programName];
    _lastLine = line;
    NSMutableDictionary *env = [MCEnvironment() mutableCopy];
    NSString *path = env[@"PATH"] ?: @"/usr/bin:/bin:/usr/sbin:/sbin";
    env[@"PATH"] = [[MCSearchDirs() componentsJoinedByString:@":"] stringByAppendingFormat:@":%@", path];
    env[@"NO_COLOR"] = @"1";
    dispatch_async(_queue, ^{
        std::vector<std::string> lines;
        std::string tip;
        [self runLine:line program:GU8(program) environment:env lines:lines tip:tip];
        NSMutableArray<NSString *> *shown = [NSMutableArray array];
        for (const std::string &l : lines) [shown addObject:GNS(l)];
        NSString *tipText = GNS(tip);
        dispatch_async(dispatch_get_main_queue(), ^{
            self.lines = shown;
            self.tip = tipText;
            self.loaded = YES;
            self->_busy = NO;
            [NSNotificationCenter.defaultCenter postNotificationName:MCUsageModelDidChangeNotification
                                                              object:self];
            for (void (^cb)(void) in callbacks) cb();
            if (self->_waiting.count) [self look:nil];
            else self->_again = NO;
        });
    });
}

// On _queue: runs the program and reads what it says; `program` is its
// name for the messages.
- (void)runLine:(NSString *)line
        program:(const std::string &)program
    environment:(NSDictionary *)env
          lines:(std::vector<std::string> &)lines
            tip:(std::string &)tip {
    NSTask *task = [NSTask new];
    task.executableURL = [NSURL fileURLWithPath:@"/bin/zsh"];
    task.arguments = @[@"-l", @"-c", line];
    task.currentDirectoryURL = [NSURL fileURLWithPath:NSHomeDirectory()];
    task.environment = env;
    NSPipe *out = [NSPipe pipe], *err = [NSPipe pipe];
    task.standardInput = [NSFileHandle fileHandleWithNullDevice];
    task.standardOutput = out;
    task.standardError = err;
    NSError *error = nil;
    if (![task launchAndReturnError:&error]) {
        lines = {"Antigravity's usage could not be read: " + GU8(error.localizedDescription)};
        return;
    }
    // Both pipes drained at once, so a chatty stderr cannot hold agy up.
    __block NSData *outData = nil, *errData = nil;
    dispatch_group_t group = dispatch_group_create();
    dispatch_queue_t q = dispatch_get_global_queue(QOS_CLASS_UTILITY, 0);
    dispatch_group_async(group, q, ^{ outData = [out.fileHandleForReading readDataToEndOfFile]; });
    dispatch_group_async(group, q, ^{ errData = [err.fileHandleForReading readDataToEndOfFile]; });
    if (dispatch_group_wait(group, dispatch_time(DISPATCH_TIME_NOW,
                                                 (int64_t)(kUsageTimeout * NSEC_PER_SEC))) != 0) {
        [task terminate];
        dispatch_group_wait(group, DISPATCH_TIME_FOREVER);
        [task waitUntilExit];
        lines = {"Antigravity's usage could not be read: " + program +
                 " did not answer within 30 seconds."};
        return;
    }
    [task waitUntilExit];
    const std::string output((const char *)outData.bytes, outData.length);
    const std::string errText((const char *)errData.bytes, errData.length);
    AntigravityUsage::Report report;
    if (AntigravityUsage::parse(output, report, program) || task.terminationStatus == 0) {
        // agy's answer, or what it said was wrong with it.
        lines = AntigravityUsage::describe(report, (double)time(nullptr));
        tip = report.description;
    } else {
        lines = {AntigravityUsage::failureLine(task.terminationStatus, errText, program)};
    }
}
@end
