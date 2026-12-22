// LargeFileSuite.mm — `make guitest SUITES=large_file`: large-file mode
// (EditorController+LargeFile.mm, VS Code's thresholds in LargeFile.h): a
// 25 MB file opens plain, unfolded and kept from the language servers,
// with the status bar's note, and typing in it stays under the
// keystroke suite's bounds; a 300,001-line file counts as large too, and the
// note's click turns everything on for that tab; a 300,001-line file
// opened and placed far down in one turn (Go to Line, a terminal link, the
// tab's own place, Go Back) keeps the line where the jump put it once the
// line numbers widen, and opening with the numbers widening costs what it
// does with them kept; the setting turned off opens it as any file; a file over 50 MB asks before it is read; lines
// appended to a large log on show come into its tab at once. Then the
// lexer's limits in an ordinary file: a 5,000,000-character line stays plain
// and a keystroke in it is cheap, and a file with old Mac breaks colors as
// its '\n' twin.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "ControlServer.h"
#import "EditorFind.h"
#import "FindWidget.h"
#import "PieceString.h"
#import "SourceStorage.h"
#import "Terminal.h"
#include <objc/runtime.h>
#include <mach/mach.h>
#include <mach/mach_time.h>
#include <fcntl.h>
#include <unistd.h>
#include <vector>

namespace {

double Ms() {
    static mach_timebase_info_data_t tb;
    if (!tb.denom) mach_timebase_info(&tb);
    return (double)mach_absolute_time() * tb.numer / tb.denom / 1e6;
}

CodeTextView *Editor(EditorController *c) { return [c valueForKey:@"textView"]; }
MCTab *Active(EditorController *c) { return [c valueForKey:@"activeTab"]; }

// The process's physical footprint (what Activity Monitor's Memory column
// and `footprint` report), in MB.
double FootprintMB() {
    task_vm_info_data_t info;
    mach_msg_type_number_t n = TASK_VM_INFO_COUNT;
    if (task_info(mach_task_self(), TASK_VM_INFO, (task_info_t)&info, &n) != KERN_SUCCESS) return 0;
    return (double)info.phys_footprint / 1048576.0;
}

// A server log of about `bytes` (timestamps, levels, messages; ASCII, as
// logs are), its last line holding NEEDLE-4242.
void WriteLog(NSString *path, size_t bytes) {
    FILE *f = fopen(path.fileSystemRepresentation, "w");
    if (!f) return;
    const char *levels[] = {"INFO ", "INFO ", "DEBUG", "WARN ", "ERROR"};
    size_t written = 0;
    for (unsigned i = 0; written < bytes; i++) {
        written += (size_t)fprintf(f, "2026-11-18T%02u:%02u:%02u.%03uZ %s worker-%02u request id=%08u "
                                      "path=/api/items/%u took=%ums\n",
                                   (i / 3600) % 24, (i / 60) % 60, i % 60, i % 1000, levels[i % 5],
                                   i % 32, i, i % 9973, (i * 7919) % 1000);
    }
    fprintf(f, "2026-11-18T23:59:59.999Z ERROR worker-07 NEEDLE-4242 payment failed\n");
    fclose(f);
}

BOOL FullPerf() { return NSProcessInfo.processInfo.environment[@"MC_GUI_FULL_PERF"].length > 0; }

// Whether a text ends with `end`, reading no more than that of it. A
// -hasSuffix: that is false searches an MCPieceString backwards whole: 300 ms
// of CPU at 22 MB, on each poll of a wait.
BOOL EndsWith(NSString *text, NSString *end) {
    return text.length >= end.length &&
           [[text substringFromIndex:text.length - end.length] isEqualToString:end];
}

// The character at the top left of the editor's visible rect.
NSUInteger TopCharacter(NSTextView *tv) {
    const NSRect v = tv.visibleRect;
    return [tv characterIndexForInsertionAtPoint:NSMakePoint(NSMinX(v) + 20, NSMinY(v) + 1)];
}

NSUInteger LineOf(NSString *s, NSUInteger i) {
    __block NSUInteger n = 0;
    [s enumerateSubstringsInRange:NSMakeRange(0, MIN(i, s.length))
                          options:NSStringEnumerationByLines | NSStringEnumerationSubstringNotRequired
                       usingBlock:^(NSString *l, NSRange r, NSRange e, BOOL *stop) {
        (void)l; (void)r; (void)e; (void)stop; n++;
    }];
    return n;
}

// The foreground colors' runs over a range.
NSUInteger ColorRunCount(NSTextStorage *ts, NSRange r) {
    __block NSUInteger n = 0;
    [ts enumerateAttribute:NSForegroundColorAttributeName inRange:r options:0
                usingBlock:^(id v, NSRange rr, BOOL *stop) { (void)v; (void)rr; (void)stop; n++; }];
    return n;
}

NSColor *ColorAt(NSTextStorage *ts, NSUInteger i) {
    return [ts attribute:NSForegroundColorAttributeName atIndex:i effectiveRange:NULL];
}

// Each keystroke's main-thread CPU time in ms (as KeystrokeSuite's).
std::vector<double> TypeChars(NSTextView *tv, NSString *text) {
    std::vector<double> times;
    for (NSUInteger i = 0; i < text.length; i++) {
        NSString *ch = [text substringWithRange:NSMakeRange(i, 1)];
        const double c0 = MCGuiThreadCpuMs();
        MCGuiUndoGroup(tv.undoManager, ^{ [tv insertText:ch replacementRange:tv.selectedRange]; });
        times.push_back(MCGuiThreadCpuMs() - c0);
    }
    return times;
}

void Bounds(const std::vector<double> &times, NSString *what, double medianBound, double p95Bound,
            const char *file, int line) {
    std::vector<double> v = times;
    std::sort(v.begin(), v.end());
    const double med = v.empty() ? 0 : v[v.size() / 2];
    const double p95 = v.empty() ? 0 : v[v.size() * 95 / 100];
    MCGuiNote(@"%@: %lu keystrokes, median %.2f ms of CPU, 95th percentile %.2f ms", what,
              (unsigned long)v.size(), med, p95);
    MCGuiCheckTime(med, medianBound, [NSString stringWithFormat:@"%@: the median", what], file, line);
    MCGuiCheckTime(p95, p95Bound, [NSString stringWithFormat:@"%@: the 95th percentile", what],
                   file, line);
}

// MC_GUI_SAMPLE=<folder>: /usr/bin/sample on the process for the next
// `seconds`, into <folder>/<tag>.txt, to see where a step's time goes.
void SampleFor(NSString *tag, int seconds) {
    NSString *dir = NSProcessInfo.processInfo.environment[@"MC_GUI_SAMPLE"];
    if (!dir.length) return;
    [NSTask launchedTaskWithLaunchPath:@"/usr/bin/sample"
                             arguments:@[[NSString stringWithFormat:@"%d", getpid()],
                                         [NSString stringWithFormat:@"%d", seconds], @"1", @"-file",
                                         [dir stringByAppendingPathComponent:
                                                  [tag stringByAppendingPathExtension:@"txt"]]]];
    [NSThread sleepForTimeInterval:0.5];
}

// When the main thread took appended lines in (appendDiskGrowth:toCleanTab:,
// wrapped once a process): its CPU time and the time at the first call's
// start, the CPU the calls took, and how many there were.
struct AppendSeen {
    double cpu = 0, at = 0, callCpu = 0;
    int calls = 0;
};
AppendSeen gAppendSeen;
IMP gAppendOriginal = nullptr;

BOOL SeenAppend(id self, SEL cmd, id growth, id tab) {
    const double c0 = MCGuiThreadCpuMs();
    if (!gAppendSeen.calls) {
        gAppendSeen.cpu = c0;
        gAppendSeen.at = MCGuiNowMs();
    }
    const BOOL taken = ((BOOL (*)(id, SEL, id, id))gAppendOriginal)(self, cmd, growth, tab);
    gAppendSeen.callCpu += MCGuiThreadCpuMs() - c0;
    gAppendSeen.calls++;
    return taken;
}

void WatchAppends() {
    gAppendSeen = AppendSeen();
    if (gAppendOriginal) return;
    Method m = class_getInstanceMethod(EditorController.class,
                                       NSSelectorFromString(@"appendDiskGrowth:toCleanTab:"));
    if (m) gAppendOriginal = method_setImplementation(m, (IMP)SeenAppend);
}

}  // namespace

MC_GUI_SUITE(large_file) {
    __block EditorController *c = nil;
    __block CodeTextView *tv = nil;
    __block std::vector<double> freshKeys;   // the first typing's, to compare with later
    __block NSUInteger typedAt = 0;
    __block double openBase = 0;             // the first step's baseline, ms of CPU
    // A window of its own on a folder of its own: what earlier suites left
    // open (tabs, servers, trees watching the project) does not time this
    // suite's keystrokes, and 85 MB of files do not land in their folder.
    NSString *dir = [MCGuiScratch() stringByAppendingPathComponent:@"large-files"];
    [[NSFileManager defaultManager] createDirectoryAtPath:dir withIntermediateDirectories:YES
                                               attributes:nil error:nil];
    NSString *big = [dir stringByAppendingPathComponent:@"big25.py"];
    NSString *lines = [dir stringByAppendingPathComponent:@"lines300k.py"];
    NSString *huge = [dir stringByAppendingPathComponent:@"huge60.txt"];
    NSString *minified = [dir stringByAppendingPathComponent:@"minified.js"];
    NSString *mac = [dir stringByAppendingPathComponent:@"oldmac.py"];

    MCGuiStep(@"a 25 MB Python file opens in large-file mode", ^{
        NSMutableString *s = [NSMutableString stringWithCapacity:26 << 20];
        for (int i = 0; s.length < (25u << 20); i++)
            [s appendFormat:@"value_%d = [1, 2.5, 'three', None]  # note (%d)\n", i, i];
        MCGuiWriteFile(big, s);
        [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:dir];
        for (EditorController *w in MCGuiControllers())
            if ([w.rootPath isEqualToString:dir]) c = w;
        GCHECK(c != nil);
        MCGuiSetKeyWindow(c.window);
        tv = Editor(c);
        [c focusEditor:nil];
        // A baseline from this run: reading the file and making a plain
        // text storage of it, the least an open does, on the same thread
        // and so on the same kind of core.
        double base = MCGuiThreadCpuMs();
        @autoreleasepool {
            NSString *read = [NSString stringWithContentsOfFile:big encoding:NSUTF8StringEncoding
                                                          error:nil];
            NSTextStorage *plain = [[NSTextStorage alloc] initWithString:read ?: @""
                attributes:@{NSForegroundColorAttributeName: NSColor.textColor}];
            __block NSUInteger n = 0;
            [read enumerateLinesUsingBlock:^(NSString *l, BOOL *stop) { (void)l; (void)stop; n++; }];
            GCHECK(plain.length == read.length && n > 0);
        }
        base = MCGuiThreadCpuMs() - base;
        openBase = base;
        SampleFor(@"open25", 7);
        const double t0 = Ms(), c0 = MCGuiThreadCpuMs();
        GCHECK([c showFile:big]);
        const double opened = Ms() - t0;
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(0, 4000)];
        const double shown = Ms() - t0, shownCpu = MCGuiThreadCpuMs() - c0;
        MCGuiNote(@"opening 25 MB (%lu lines): %.0f ms, its first screen laid out by %.0f ms "
                  @"(%.0f ms of main-thread CPU; the baseline %.0f ms, %.1f times it)",
                  (unsigned long)[s componentsSeparatedByString:@"\n"].count - 1, opened, shown,
                  shownCpu, base, shownCpu / MAX(base, 1));
        // Made a text storage and highlighted plain: about 0.25 s of the
        // main thread's CPU, under the baseline (0.3 s), against 2.2 s with
        // the mode off (a full lex and attribute pass of 470,000 lines;
        // measured by turning the mode off in noteLargeFileText:). Font
        // substitution reading all 25 MB for missing glyphs made it 1.8 to
        // 2.6 s, six or seven times the baseline (MCSourceStorage now skips
        // it for plain ASCII). The open is on the main thread, so its CPU
        // time is the bound; the old 3 s of wall time let the mode off pass.
        // On a loaded Mac the thread may run on an efficiency core, several
        // times slower in CPU time too, and the baseline with it: so 1 s or
        // three times the baseline, whichever is more.
        GCHECK_TIME(shownCpu, MAX(1000, 3 * base), @"a 25 MB file shows");
        MCTab *t = Active(c);
        GCHECK(t.largeFile && !t.largeFileFeatures && [c largeFileFeaturesOff]);
        GCHECK(tv.string.length > (25u << 20) - 100);
        // Plain: one run of one color over the first lines, comments and
        // numbers included.
        GCHECK(ColorRunCount(tv.textStorage, NSMakeRange(0, 4000)) == 1);
        // No folds, no bracket boxes, no server, the note on show. Word
        // wrap stays as set: VS Code turns it off for its own view's sake,
        // but here a view that does not wrap must lay out all of the text
        // to know its width (sizeToFit), nine tenths of the 5.5 s this open
        // took that way.
        GCHECK(tv.folds.fileName == nil);
        GCHECK(![c bracketMatchingApplies]);
        GCHECK(tv.layoutManager.allowsNonContiguousLayout);   // laid out only where shown
        GCHECK(tv.textContainer.widthTracksTextView == MCEditorWordWrap());
        GCHECK([c languageServerPath:big] == nil && ![c languageServerMayRead:t]);
        GCHECK(c.lsp.bufferText(big) == nil);
        NSTextField *note = [c valueForKey:@"largeFileNote"];
        GCHECK(note && !note.hidden && [note.stringValue containsString:@"Large file"]);
        GCHECK([note.toolTip containsString:@"big25.py"]);
        GCHECK(NSMaxX(note.frame) <= NSMinX(c.lspLabel.frame) && note.frame.size.width > 40);
    });
    // MC_GUI_FULL_PERF=1: what the same file costs with the mode off, to
    // compare (a full lex and attribute pass on the main thread).
    if (FullPerf()) MCGuiStep(@"the same 25 MB file with large-file mode off", ^{
        MCTab *t = Active(c);
        MCGuiSetSettings(@"lsp.enabled = false\neditor.large-file-optimizations = off\n");
        GCHECK([c closeTab:t prompt:NO]);
        const double t0 = Ms(), c0 = MCGuiThreadCpuMs();
        GCHECK([c showFile:big]);
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(0, 4000)];
        MCGuiNote(@"opening 25 MB with large-file mode off: %.0f ms (%.0f ms of main-thread CPU)",
                  Ms() - t0, MCGuiThreadCpuMs() - c0);
        GCHECK(!Active(c).largeFile);
        NSRange mid = [tv.string rangeOfString:@"value_300000 = "];
        tv.selectedRange = NSMakeRange(mid.location + 6, 0);
        [tv scrollRangeToVisible:tv.selectedRange];
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(mid.location, 2000)];
        std::vector<double> times = TypeChars(tv, @"ab cd ab cd ab cd ab cd ");
        std::sort(times.begin(), times.end());
        MCGuiNote(@"typing in it with the mode off: median %.2f ms", times[times.size() / 2]);
        GCHECK([c closeTab:Active(c) prompt:NO]);
        MCGuiSetSettings(@"lsp.enabled = false\n");
    });

    MCGuiStep(@"typing in it stays under the keystroke suite's bounds", ^{
        NSRange mid = [tv.string rangeOfString:@"value_300000 = "];
        GCHECK(mid.location != NSNotFound);
        const NSUInteger at = mid.location + 6;
        tv.selectedRange = NSMakeRange(at, 0);
        [tv scrollRangeToVisible:tv.selectedRange];
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(at, 2000)];
        SampleFor(@"type25", 6);
        std::vector<double> times =
            TypeChars(tv, [@"" stringByPaddingToLength:200 withString:@"ab cd " startingAtIndex:0]);
        GCHECK([[tv.string substringWithRange:NSMakeRange(at, 6)] isEqualToString:@"ab cd "]);
        Bounds(times, @"a 25 MB file in large-file mode", 20, 60, __FILE__, __LINE__);
        freshKeys = times;
        GCHECK(ColorRunCount(tv.textStorage, NSMakeRange(at - 100, 400)) == 1);   // still plain
        GCHECK(Active(c).dirty);
        [tv.undoManager undo];   // one group per character: undo a few, then close unsaved
        typedAt = at;
    });

    // Leaving the tab hides the line numbers, which widens the text view;
    // with the 25 MB still in the storage that laid all of it out (about
    // 1.3 s). makeEditorReadOnly lets go of a long text first.
    NSString *small = [dir stringByAppendingPathComponent:@"beside.py"];
    NSString *page = [dir stringByAppendingPathComponent:@"page.md"];
    MCGuiStep(@"switching away from it lays none of it out", ^{
        MCTab *bigTab = Active(c);
        // Where the typing left it: line 300,000 at the top of the pane.
        const NSRange selection = tv.selectedRange;
        const NSUInteger topLine = LineOf(tv.string, TopCharacter(tv));
        GCHECK(topLine > 290000 && tv.undoManager.canUndo);
        MCGuiWriteFile(small, @"x = 1\n");
        double c0 = MCGuiThreadCpuMs();
        GCHECK([c showFile:small]);   // a new tab, read for the first time
        const double toNew = MCGuiThreadCpuMs() - c0;
        GCHECK(Active(c) != bigTab && [tv.string isEqualToString:@"x = 1\n"]);
        GCHECK(!tv.layoutManager.allowsNonContiguousLayout);   // a small file's rects are exact
        SampleFor(@"back25", 5);
        c0 = MCGuiThreadCpuMs();
        GCHECK([c showFile:big]);
        const double back = MCGuiThreadCpuMs() - c0;
        GCHECK(Active(c) == bigTab && bigTab.dirty);
        GCHECK([[tv.string substringWithRange:NSMakeRange(typedAt, 5)] isEqualToString:@"ab cd"]);
        // The caret, the top line and the undo steps as they were.
        GCHECK(NSEqualRanges(tv.selectedRange, selection));
        const NSUInteger topAgain = LineOf(tv.string, TopCharacter(tv));
        MCGuiNote(@"the top line %lu before, %lu shown again", (unsigned long)topLine,
                  (unsigned long)topAgain);
        GCHECK(topAgain + 1 >= topLine && topAgain <= topLine + 1);
        GCHECK(tv.undoManager.canUndo && tv.layoutManager.allowsNonContiguousLayout);
        c0 = MCGuiThreadCpuMs();
        GCHECK([c showFile:small]);   // a tab shown again
        const double toShown = MCGuiThreadCpuMs() - c0;
        MCGuiNote(@"from the 25 MB tab to a new tab: %.0f ms of CPU, back to it %.0f ms, "
                  @"away again %.0f ms", toNew, back, toShown);
        GCHECK_TIME(toNew, 250, @"switching from the 25 MB tab to a new tab");
        GCHECK_TIME(toShown, 250, @"switching from the 25 MB tab to a tab shown before");
        // Showing it again at line 300,000 laid out every line above it
        // (contiguous layout) and read all 25 MB for font substitution: 13
        // to 18 s of CPU, against about 0.25 s now, as much as the first
        // open. The bound is the open's own, from this run's baseline.
        GCHECK_TIME(back, MAX(1000, 3 * openBase), @"showing the 25 MB tab again at line 300,000");
        GCHECK([c closeTab:Active(c) prompt:NO]);
        GCHECK(Active(c) == bigTab);
    });

    // The same let-go with a language server: a 2 MB file is no large file,
    // so it is open on its server, and the emptied storage must never reach
    // the server as an edit of it (whatever shows next lets the session go
    // of the document in the same turn, before the 0.3 s didChange).
    NSString *served = [dir stringByAppendingPathComponent:@"served2.py"];
    MCGuiStep(@"a 2 MB file open on a server, then a tab without one", ^{
        NSMutableString *s = [NSMutableString stringWithCapacity:2200000];
        for (int i = 0; s.length < 2100000; i++) [s appendFormat:@"value_%d = %d  # served\n", i, i];
        MCGuiWriteFile(served, s);
        NSString *cmd = MCGuiFakeLsp(@"letgo", @{@"name": @"fakelsp", @"capabilities": @{
            @"textDocumentSync": @{@"openClose": @YES, @"change": @2}}, @"rules": @[]}, nil, nil);
        MCGuiSetSettings([NSString stringWithFormat:
            @"lsp.enabled = true\nlsp.python = %@\nlsp.python.also = off\n", cmd]);
        GCHECK([c showFile:served]);
        GCHECK(!Active(c).largeFile && tv.editable);
    });
    MCGuiWait(@"the server has the file", 20, ^BOOL {
        return MCGuiFakeLspReceived(@"letgo", @"textDocument/didOpen").count > 0;
    });
    MCGuiStep(@"switching away and back sends it nothing", ^{
        MCGuiFakeLspClearLog(@"letgo");
        NSString *notes = [dir stringByAppendingPathComponent:@"notes.txt"];
        MCGuiWriteFile(notes, @"plain text, no server\n");
        GCHECK([c showFile:small]);    // a new tab (beside.py was closed): read afresh
        GCHECK([c showFile:served]);
        GCHECK([c showFile:notes]);    // a new tab with no server
        GCHECK([c showFile:served]);
        GCHECK([c showFile:small]);    // a tab shown before
        GCHECK([c showFile:served]);
        // A picture's tab shows no text: its own documentOpened:nil is what
        // keeps the emptying from going out as an edit.
        NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL
            pixelsWide:4 pixelsHigh:4 bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
            colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
        NSString *picture = [dir stringByAppendingPathComponent:@"dot.png"];
        GCHECK([[rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}]
                   writeToFile:picture atomically:YES]);
        GCHECK([c showFile:picture]);
        GCHECK(Active(c).isImage);
    });
    MCGuiPause(1.0);   // a negative check: a didChange would have gone 0.3 s after an edit
    MCGuiStep(@"no didChange or didClose reached the server", ^{
        NSArray *changes = MCGuiFakeLspReceived(@"letgo", @"textDocument/didChange");
        NSArray *closes = MCGuiFakeLspReceived(@"letgo", @"textDocument/didClose");
        MCGuiNote(@"%lu didChange, %lu didClose", (unsigned long)changes.count,
                  (unsigned long)closes.count);
        GCHECK(changes.count == 0 && closes.count == 0);
        GCHECK([c showFile:served]);
        GCHECK(tv.editable && [tv.string hasPrefix:@"value_0 = 0"]);
        for (MCTab *t in [(NSArray *)[c valueForKey:@"tabs"] copy])
            if (![t.currentPath isEqualToString:big]) GCHECK([c closeTab:t prompt:NO]);
        MCGuiSetSettings(@"lsp.enabled = false\n");
    });

    // A Markdown page in the editor's view (its quotes, code boxes, h1 and
    // h2 rules, and tables are text blocks) left TextKit recalculating the
    // used rect over every laid-out line on each later keystroke: 16 to
    // 48 ms a key here in the window earlier suites had used, 9 ms with the
    // caret where this suite types (forgetTextBlockLayout).
    MCGuiStep(@"after a Markdown page in the window, typing in it costs as much", ^{
        MCGuiWriteFile(page, @"# Title\n\n> a quote\n\n```\ncode\n```\n\n| a | b |\n|---|---|\n| 1 | 2 |\n");
        GCHECK([c showFile:page]);
        GCHECK(!tv.editable);   // the preview
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(0, tv.string.length)];
        GCHECK([c showFile:big]);
        GCHECK(Active(c).largeFile);
        tv.selectedRange = NSMakeRange(typedAt, 0);
        [tv scrollRangeToVisible:tv.selectedRange];
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(typedAt, 2000)];
        SampleFor(@"type25used", 6);
        std::vector<double> times =
            TypeChars(tv, [@"" stringByPaddingToLength:200 withString:@"ab cd " startingAtIndex:0]);
        // Against this run's fresh keystrokes, so the bound holds on any
        // core: about the same cost, where the block table made the median
        // four times as much.
        std::vector<double> fresh = freshKeys;
        std::sort(fresh.begin(), fresh.end());
        const double freshMed = fresh.empty() ? 0 : fresh[fresh.size() / 2];
        const double freshP95 = fresh.empty() ? 0 : fresh[fresh.size() * 95 / 100];
        Bounds(times, @"a 25 MB file after a Markdown page", MAX(5, 2.5 * freshMed),
               MAX(10, 3 * freshP95), __FILE__, __LINE__);
        for (NSUInteger i = 0; i < times.size(); i++) [tv.undoManager undo];
        GCHECK([c closeTab:Active(c) prompt:NO]);
        GCHECK([c closeTab:Active(c) prompt:NO]);   // the page
    });

    MCGuiStep(@"300,001 short lines count as large; the note turns it all on", ^{
        NSMutableString *s = [NSMutableString stringWithCapacity:3 << 20];
        [s appendString:@"def f(x):\n    return (x)\n"];
        for (int i = 2; i < 300001; i++) [s appendString:@"x = 1\n"];
        MCGuiWriteFile(lines, s);   // 300,001 lines, the last one empty
        GCHECK([c showFile:lines]);
        MCTab *t = Active(c);
        GCHECK(t.largeFile && [c largeFileFeaturesOff]);
        GCHECK(ColorRunCount(tv.textStorage, NSMakeRange(0, 30)) == 1);
        const double t0 = Ms();
        [c turnOnLargeFileFeatures:nil];
        MCGuiNote(@"turning everything on for 300,001 lines: %.0f ms", Ms() - t0);
        GCHECK(t.largeFileFeatures && ![c largeFileFeaturesOff]);
        GCHECK(ColorRunCount(tv.textStorage, NSMakeRange(0, 30)) > 1);   // "def" and the numbers
        GCHECK([tv.folds.fileName isEqualToString:lines]);
        GCHECK(tv.textContainer.widthTracksTextView == MCEditorWordWrap());
        GCHECK([c bracketMatchingApplies]);
        GCHECK([c languageServerPath:lines] != nil && c.lsp.bufferText(lines) != nil);
        NSTextField *note = [c valueForKey:@"largeFileNote"];
        GCHECK(note.hidden);
    });
    MCGuiWait(@"its folds", 10, ^BOOL { return [tv.folds lineStartsRegion:0]; });
    MCGuiStep(@"the note comes back only for a large tab", ^{
        GCHECK([c closeTab:Active(c) prompt:NO]);
        NSTextField *note = [c valueForKey:@"largeFileNote"];
        GCHECK(note.hidden);
    });

    // A large file opened and placed far down in one turn, by the paths
    // that do it: Go to Line on a file just opened, a terminal link
    // file:line, a tab shown again at its own place, and Go Back. Each
    // comes from a small file, whose line numbers are three digits wide;
    // 300,001 lines need six. The width used to change on the turn after
    // the text went in (Gutter's updateThicknessLater): with non-contiguous
    // layout the narrower text's estimates moved the line from where the
    // jump had put it, and the last line of the file below the pane
    // (editor_links found it). Now the width is the text's before anything
    // places it (MCLineGutter settleThickness).
    NSString *smallFile = [dir stringByAppendingPathComponent:@"small.py"];
    NSString *jump = [dir stringByAppendingPathComponent:@"jump300k.log"];
    __block CGFloat narrowGutter = 0, placedAt = 0;
    __block NSUInteger jumpTarget = 0;
    // The start of 1-based line `n` of the jump file, whose lines are all
    // "line NNNNNN of the log\n" (23 characters), the last with no break.
    NSUInteger (^lineStart)(NSUInteger) = ^NSUInteger(NSUInteger n) { return (n - 1) * 23; };
    // The line fragment of the jump's line, in the view.
    NSRect (^jumpLineRect)(void) = ^NSRect {
        NSLayoutManager *lm = tv.layoutManager;
        const NSUInteger g = [lm glyphIndexForCharacterAtIndex:jumpTarget];
        return NSOffsetRect([lm lineFragmentRectForGlyphAtIndex:g effectiveRange:NULL],
                            tv.textContainerOrigin.x, tv.textContainerOrigin.y);
    };
    // Where the jump put its line, from the top of the pane, in its own turn.
    void (^placed)(NSUInteger) = ^(NSUInteger line) {
        jumpTarget = lineStart(line);
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(jumpTarget, 0)));
        GCHECK(c.gutter.ruleThickness > narrowGutter);   // already the text's width
        placedAt = NSMinY(jumpLineRect()) - NSMinY(tv.visibleRect);
    };
    // The jump's line, once the gutter is settled and the pane drawn: still
    // where the jump put it, whole in the pane, the caret on it.
    void (^stillPlaced)(NSString *) = ^(NSString *how) {
        [c.window displayIfNeeded];
        const NSRect line = jumpLineRect();
        const CGFloat at = NSMinY(line) - NSMinY(tv.visibleRect);
        MCGuiNote(@"%@: its line %.0f points down the pane (put at %.0f), the line %@ in the pane "
                  @"%@, the gutter %.0f (%.0f for the small file)", how, at, placedAt,
                  NSStringFromRect(line), NSStringFromRect(tv.visibleRect), c.gutter.ruleThickness,
                  narrowGutter);
        GCHECK([c.currentPath isEqualToString:jump]);
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(jumpTarget, 0)));
        GCHECK(fabs(at - placedAt) <= 1);
        GCHECK(NSContainsRect(tv.visibleRect, line));
    };
    // The gutter is settled once its width stops changing.
    NSInteger (^gutterWidth)(void) = ^NSInteger { return (NSInteger)c.gutter.ruleThickness; };
    MCGuiStep(@"Go to Line to the last line of a 300,001-line file in the turn it opens", ^{
        NSMutableString *py = [NSMutableString string];
        for (int i = 0; i < 20; i++) [py appendFormat:@"x_%d = %d\n", i, i];
        MCGuiWriteFile(smallFile, py);
        NSMutableString *s = [NSMutableString stringWithCapacity:300001 * 23];
        for (int i = 1; i <= 300001; i++) [s appendFormat:@"line %06d of the log\n", i];
        [s deleteCharactersInRange:NSMakeRange(s.length - 1, 1)];
        MCGuiWriteFile(jump, s);
        GCHECK([c showFile:smallFile]);
        narrowGutter = c.gutter.ruleThickness;
        GCHECK([c showFile:jump]);
        GCHECK(Active(c).largeFile && [c largeFileFeaturesOff]);
        [c goToLine:300001 column:0];
        placed(300001);
    });
    MCGuiWaitQuiet(@"the gutter settles", 0.3, 5, gutterWidth);
    MCGuiStep(@"its line stays on show", ^{ stillPlaced(@"Go to Line"); });
    // Each from the small file, its narrower numbers settled.
    void (^smallFirst)(void) = ^{
        MCGuiStep(@"the small file on show", ^{ GCHECK([c showFile:smallFile]); });
        MCGuiWaitQuiet(@"the gutter settles", 0.3, 5, gutterWidth);
        MCGuiStep(@"its numbers are narrower", ^{ GCHECK(c.gutter.ruleThickness == narrowGutter); });
    };
    smallFirst();
    MCGuiStep(@"a terminal link file:line to it from a small file", ^{
        MCTermLink *link = [MCTermLink new];
        link.target = jump;
        link.line = 299990;
        [c openTerminalLink:link];
        placed(299990);
    });
    MCGuiWaitQuiet(@"the gutter settles", 0.3, 5, gutterWidth);
    MCGuiStep(@"its line stays on show", ^{ stillPlaced(@"a terminal link"); });
    smallFirst();
    MCGuiStep(@"its tab shown again from a small file, at its own place", ^{
        GCHECK([c showFile:jump]);
        placed(299990);
    });
    MCGuiWaitQuiet(@"the gutter settles", 0.3, 5, gutterWidth);
    MCGuiStep(@"its place stays on show", ^{ stillPlaced(@"the tab shown again"); });
    MCGuiStep(@"the place Go Back comes back to, then the small file", ^{
        [c goToLine:300001 column:0];
        [c.navigator jump:^{ GCHECK([c showFile:smallFile]); }];
    });
    MCGuiWaitQuiet(@"the gutter settles", 0.3, 5, gutterWidth);
    MCGuiStep(@"Go Back to it from the small file", ^{
        GCHECK(c.gutter.ruleThickness == narrowGutter);
        [c.navigator goBack];
        placed(300001);
    });
    MCGuiWaitQuiet(@"the gutter settles", 0.3, 5, gutterWidth);
    MCGuiStep(@"its place stays on show", ^{ stillPlaced(@"Go Back"); });
    // What settling the width in the showing turn costs: a file opened and
    // placed far down from the small file (the numbers widen) against the
    // same from a file as wide (they do not), each a new tab, on this
    // thread in this run. Before, the width changed a turn later and the
    // layout to the place was made again at the new width; now the text is
    // laid out once, so the widening open costs about the baseline. In
    // large-file mode nothing lays out the whole text.
    NSArray<NSString *> *(^copies)(NSString *, NSString *, int, int) =
        ^NSArray<NSString *> *(NSString *stem, NSString *format, int lines, int count) {
        NSMutableString *s = [NSMutableString string];
        for (int i = 1; i <= lines; i++) [s appendFormat:format, i];
        NSMutableArray<NSString *> *paths = [NSMutableArray array];
        for (int k = 0; k < count; k++) {
            NSString *path = [dir stringByAppendingPathComponent:
                                      [NSString stringWithFormat:@"%@-%d.txt", stem, k]];
            MCGuiWriteFile(path, s);
            [paths addObject:path];
        }
        return paths;
    };
    __block NSArray<NSString *> *sized = nil;
    __block double baseMs = 0, baseAfter = 0, stepCpu = 0;
    // Opens `path` (a new tab) and goes to `line`, drawn: its main-thread CPU.
    double (^openAndJump)(NSString *, int) = ^double(NSString *path, int line) {
        const double c0 = MCGuiThreadCpuMs();
        GCHECK([c showFile:path]);
        [c goToLine:line column:0];
        [c.window displayIfNeeded];
        return MCGuiThreadCpuMs() - c0;
    };
    struct Sized { NSString *what, *stem, *format; int lines, line; BOOL large; };
    for (const Sized &z : {Sized{@"60,000 lines (not large)", @"normal60k", @"line %06d of the code\n",
                                 60000, 59000, NO},
                           Sized{@"300,001 lines (large-file mode)", @"large300k",
                                 @"line %06d of the log\n", 300001, 290000, YES}}) {
        NSString *what = z.what, *stem = z.stem, *format = z.format;
        const int lines = z.lines, line = z.line;
        const BOOL large = z.large;
        MCGuiStep([NSString stringWithFormat:@"%@: one file on show, its numbers settled", what], ^{
            sized = copies(stem, format, lines, 3);
            GCHECK([c showFile:sized[0]]);
        });
        MCGuiWaitQuiet(@"the gutter settles", 0.3, 5, gutterWidth);
        MCGuiStep([NSString stringWithFormat:@"%@: another opened and placed, the width kept", what], ^{
            const CGFloat wide = c.gutter.ruleThickness;
            stepCpu = MCGuiThreadCpuMs();
            baseMs = openAndJump(sized[1], line);
            GCHECK(c.gutter.ruleThickness == wide);
            GCHECK(Active(c).largeFile == large);
        });
        MCGuiWaitQuiet(@"the gutter settles", 0.3, 5, gutterWidth);
        MCGuiStep([NSString stringWithFormat:@"%@: the small file on show", what], ^{
            baseAfter = MCGuiThreadCpuMs() - stepCpu;
            MCGuiNote(@"%@ opened at line %d, the width kept: %.1f ms of CPU in the turn, %.1f "
                      @"with the turns after", what, line, baseMs, baseAfter);
            GCHECK([c showFile:smallFile]);
        });
        MCGuiWaitQuiet(@"the gutter settles", 0.3, 5, gutterWidth);
        __block double ms = 0;
        MCGuiStep([NSString stringWithFormat:@"%@: a third opened and placed, the numbers widening", what], ^{
            GCHECK(c.gutter.ruleThickness == narrowGutter);
            stepCpu = MCGuiThreadCpuMs();
            ms = openAndJump(sized[2], line);
            GCHECK(c.gutter.ruleThickness > narrowGutter);
            NSLayoutManager *lm = tv.layoutManager;
            if (large) {
                // Laid out at the top and around the place, never all of it.
                GCHECK(lm.hasNonContiguousLayout);
                GCHECK(lm.firstUnlaidCharacterIndex < tv.string.length);
            }
        });
        MCGuiWaitQuiet(@"the gutter settles", 0.3, 5, gutterWidth);
        MCGuiStep([NSString stringWithFormat:@"%@: as cheap as with the width kept", what], ^{
            const double after = MCGuiThreadCpuMs() - stepCpu;
            MCGuiNote(@"%@ opened at line %d from the small file: %.1f ms of CPU in the turn, %.1f "
                      @"with the turns after (%.1f and %.1f with the width kept)", what, line, ms,
                      after, baseMs, baseAfter);
            // Measured 2026-12-21 at 60,000 lines: 560 against 545 in the
            // turn, 600 against 590 with the turns after; before, the width
            // changed a turn later and laid the text out to the place again,
            // 2,260 against 940. At 300,001 lines in large-file mode about
            // the same either way (130 and 135).
            GCHECK_TIME(ms, baseMs * 1.5 + 10,
                        ([NSString stringWithFormat:@"%@ opened and placed, the numbers widening", what]));
            GCHECK_TIME(after, baseAfter * 1.5 + 20,
                        ([NSString stringWithFormat:@"%@ opened and placed, the numbers widening, "
                                                    @"with the turns after", what]));
            for (int k = 0; k < 3; k++) {
                GCHECK([c showFile:sized[k]]);
                GCHECK([c closeTab:Active(c) prompt:NO]);
                unlink(sized[k].fileSystemRepresentation);
            }
        });
    }
    MCGuiStep(@"the jump file's tab closes", ^{
        GCHECK([c showFile:jump]);
        GCHECK([c closeTab:Active(c) prompt:NO]);
        GCHECK([c showFile:smallFile]);
        GCHECK([c closeTab:Active(c) prompt:NO]);
        unlink(jump.fileSystemRepresentation);
    });

    MCGuiStep(@"editor.large-file-optimizations = off opens it as any file", ^{
        MCGuiSetSettings(@"lsp.enabled = false\neditor.large-file-optimizations = off\n");
        GCHECK([c showFile:lines]);
        GCHECK(!Active(c).largeFile && ![c largeFileFeaturesOff]);
        GCHECK(ColorRunCount(tv.textStorage, NSMakeRange(0, 30)) > 1);
        GCHECK([c closeTab:Active(c) prompt:NO]);
        MCGuiSetSettings(@"lsp.enabled = false\n");
    });

    // C3 and C4 (round 8): what Finder sends (Open With, a double-click)
    // goes through the app delegate's open handler, as here.
    MCGuiStep(@"a lone script from Finder: caret at 1:1, the keyboard in its text", ^{
        NSString *lonely = [dir stringByAppendingPathComponent:@"lonely.py"];
        NSMutableString *py = [NSMutableString string];
        for (int i = 0; i < 33; i++) [py appendFormat:@"value_%d = %d  # line %d\n", i, i, i + 1];
        MCGuiWriteFile(lonely, py);
        [c.window makeFirstResponder:c.outline];   // where a new window has it
        [(id<NSApplicationDelegate>)NSApp.delegate application:NSApp
                                                      openURLs:@[[NSURL fileURLWithPath:lonely]]];
        GCHECK([c.currentPath.lastPathComponent isEqualToString:@"lonely.py"]);
        MCGuiNote(@"caret %@ of %lu, first responder %@", NSStringFromRange(tv.selectedRange),
                  (unsigned long)tv.string.length, c.window.firstResponder.className);
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(0, 0)));
        GCHECK(c.window.firstResponder == tv);
        GCHECK(NSMinY(tv.visibleRect) <= 1);
        GCHECK([c closeTab:Active(c) prompt:NO]);
    });

    MCGuiStep(@"a 60 MB log from Finder opens with no question, at its start", ^{
        {
            // 60 MB of text (a sparse file of NULs would go to Quick Look).
            NSMutableData *d = [NSMutableData dataWithCapacity:(60u << 20) + 64];
            const char line[] = "a line of a log that keeps going on and on and on\n";
            while (d.length < (60u << 20)) [d appendBytes:line length:sizeof line - 1];
            GCHECK([d writeToFile:huge atomically:NO]);
        }
        const NSUInteger asked = MCGuiAlertsShown().count;
        [c.window makeFirstResponder:c.outline];
        const double t0 = Ms();
        [(id<NSApplicationDelegate>)NSApp.delegate application:NSApp
                                                      openURLs:@[[NSURL fileURLWithPath:huge]]];
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(0, 4000)];
        MCGuiNote(@"opening 60 MB from Finder: %.0f ms", Ms() - t0);
        GCHECK(MCGuiAlertsShown().count == asked);
        GCHECK([c.currentPath.lastPathComponent isEqualToString:@"huge60.txt"]);
        GCHECK(Active(c).largeFile && [c largeFileFeaturesOff]);
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(0, 0)));
        GCHECK(c.window.firstResponder == tv);
        GCHECK([c closeTab:Active(c) prompt:NO]);
        unlink(huge.fileSystemRepresentation);
    });

    // Round 9's grading: a 259 MB log took 1.7 GB, the text held four
    // times over (read bytes, the tab's string, a copy made to set the
    // storage, the storage's own) and copied to UTF-16 for each line
    // index, and macOS keeps a freed block that size in the footprint. Now
    // the file's bytes are the tab's string and the storage edits over it
    // (PieceString.h): about the file's size.
    NSString *log100 = [dir stringByAppendingPathComponent:@"server100.log"];
    __block double logFootprint = 0, logMB = 0;
    __block NSData *logBytes = nil;
    MCGuiStep(@"a 100 MB log opens in about its size, its first screen quickly", ^{
        WriteLog(log100, 100u << 20);
        logMB = (double)MCStampOfFile(log100).size / 1048576.0;
        // A baseline from this run: reading the file into a string and
        // counting its lines, the least an open does, on this thread.
        double base = MCGuiThreadCpuMs();
        @autoreleasepool {
            NSData *d = [NSData dataWithContentsOfFile:log100];
            NSString *read = [[NSString alloc] initWithData:d encoding:NSUTF8StringEncoding];
            std::vector<unichar> buf(1 << 16);
            size_t lines = 0;
            for (NSUInteger at = 0; at < read.length; at += buf.size()) {
                const NSUInteger k = MIN(buf.size(), read.length - at);
                [read getCharacters:buf.data() range:NSMakeRange(at, k)];
                for (NSUInteger i = 0; i < k; i++) lines += buf[i] == '\n';
            }
            GCHECK(lines > 1000000);
        }
        base = MCGuiThreadCpuMs() - base;
        logFootprint = FootprintMB();
        const double t0 = Ms(), c0 = MCGuiThreadCpuMs();
        GCHECK([c showFile:log100]);
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(0, 4000)];
        const double shown = Ms() - t0, shownCpu = MCGuiThreadCpuMs() - c0;
        const double grown = FootprintMB() - logFootprint;
        MCGuiNote(@"opening a %.0f MB log: its first screen laid out by %.0f ms (%.0f ms of "
                  @"main-thread CPU; the baseline %.0f ms); the footprint %.0f MB more",
                  logMB, shown, shownCpu, base, grown);
        GCHECK(Active(c).largeFile && [c largeFileFeaturesOff]);
        GCHECK([tv.string hasPrefix:@"2026-11-18T00:00:00.000Z INFO  worker-00"]);
        GCHECK([tv.string hasSuffix:@"NEEDLE-4242 payment failed\n"]);
        // The storage holds the tab's string itself, unedited.
        GCHECK([(MCSourceStorage *)tv.textStorage holdsLargeText]);
        GCHECK([tv.string isKindOfClass:MCPieceString.class] && ((MCPieceString *)tv.string).isOriginal);
        GCHECK([tv.string copy] == Active(c).sourceText);
        MCGuiNote(@"caret %@, top of the pane %.0f", NSStringFromRange(tv.selectedRange),
                  NSMinY(tv.visibleRect));
        // Under a second of the main thread, or three times the baseline on a
        // slow core (the 25 MB file's rule).
        GCHECK_TIME(shownCpu, MAX(1000, 3 * base), @"a 100 MB log shows its first screen");
    });
    MCGuiStep(@"its memory stays near its size", ^{
        // A turn later, so what the open left for the run loop has run.
        const double grown = FootprintMB() - logFootprint;
        MCGuiNote(@"the footprint grew %.0f MB for a %.0f MB log (%.2f times its size; 1.7 GB "
                  @"for 259 MB, 6.5 times, before)", grown, logMB, grown / logMB);
        GCHECK(grown < 1.5 * logMB);
    });
    MCGuiStep(@"typed in, it is dirty; typed back, it is not", ^{
        logBytes = [NSData dataWithContentsOfFile:log100];
        const NSUInteger at = tv.string.length / 2;
        tv.selectedRange = NSMakeRange(at, 0);
        [tv scrollRangeToVisible:tv.selectedRange];
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(at, 2000)];
        std::vector<double> times = TypeChars(tv, @"ab cd ab cd ab cd ab cd ");
        Bounds(times, @"a 100 MB log", 20, 60, __FILE__, __LINE__);
        GCHECK(Active(c).dirty);
        // Deleted again, the text is the file's: not dirty, found without
        // reading the 100 MB (the pieces join back into the original).
        for (int i = 0; i < 24; i++)
            MCGuiUndoGroup(tv.undoManager, ^{ [tv deleteBackward:nil]; });
        const double c0 = MCGuiThreadCpuMs();
        GCHECK(!Active(c).dirty);
        GCHECK(((MCPieceString *)tv.string).isOriginal);
        MCGuiNote(@"back to the file's text: dirty %d, %.2f ms", Active(c).dirty,
                  MCGuiThreadCpuMs() - c0);
    });
    // Round 9's C3 (1.6.5): Cmd+F searched the word at the caret ("2026")
    // over the whole log at once, its marks stayed on every line while the
    // next query ran, and the last line took about 2 s to find. Now the
    // seed waits for Return, the old marks go with the query, and the
    // search reads the file's bytes (TextScan.h): the first match at once,
    // the count after it, off the main thread.
    __block NSRange needle = NSMakeRange(NSNotFound, 0);
    __block double findBase = 0, queryAt = 0;
    MCGuiStep(@"Cmd+F seeds the word at the caret of a large log and waits", ^{
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        GCHECK(((MCPieceString *)tv.string).isOriginal);
        NSUInteger held = 0;
        GCHECK(MCHeldAsciiBytes([tv.string copy], &held) != NULL && held == tv.string.length);
        tv.selectedRange = NSMakeRange(0, 0);
        [tv scrollRangeToVisible:tv.selectedRange];
        [c.window makeFirstResponder:tv];
        GCHECK(MCGuiPerformMenuKey(c.window, 3, NSEventModifierFlagCommand, nil, nil));
        GCHECK(find.shown);
        GCHECK_EQ_STR(find.bar.findField.stringValue, @"2026");
        GCHECK(find.seedPending && !find.counting);
        GCHECK(find.matchRanges.count == 0 && find.markedRangesOnScreen.count == 0);
        GCHECK_EQ_STR(find.bar.countLabel.stringValue, @"");
    });
    MCGuiPause(0.3);   // a negative check: nothing is searched meanwhile
    MCGuiStep(@"nothing searched until asked", ^{
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        GCHECK(find.seedPending && find.markedRangesOnScreen.count == 0);
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(0, 0)));
        // Return (Find Next): on from the word, to the next line's date.
        GCHECK([find performFindAction:NSTextFinderActionNextMatch]);
        GCHECK(!find.seedPending);
    });
    MCGuiWait(@"Return goes to the next 2026", 20, ^BOOL {
        return tv.selectedRange.location > 0;
    });
    MCGuiStep(@"the seeded word's next occurrence is selected", ^{
        const NSUInteger second = [tv.string rangeOfString:@"\n"].location + 1;
        MCGuiNote(@"selected %@", NSStringFromRange(tv.selectedRange));
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(second, 4)));
    });
    MCGuiWait(@"the 2026 marks on screen", 20, ^BOOL {
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        return find.markedRangesOnScreen.count > 1;
    });
    MCGuiStep(@"a new query clears the old marks at once", ^{
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        // The least any search of the text does: a memchr pass over its
        // bytes for its lines, on this thread.
        NSUInteger n = 0;
        const char *bytes = MCHeldAsciiBytes([tv.string copy], &n);
        double b0 = MCGuiThreadCpuMs();
        size_t lines = 0;
        for (const char *p = bytes, *e = bytes + n; p && p < e; lines++) {
            p = (const char *)memchr(p, '\n', (size_t)(e - p));
            if (p) p++;
        }
        findBase = MCGuiThreadCpuMs() - b0;
        GCHECK(lines > 1000000);
        needle = [tv.string rangeOfString:@"NEEDLE-4242" options:NSBackwardsSearch];
        tv.selectedRange = NSMakeRange(0, 0);
        [tv scrollRangeToVisible:tv.selectedRange];
        [find.bar.window makeFirstResponder:find.bar.findField];
        NSTextView *ed = (NSTextView *)find.bar.findField.currentEditor;
        [ed selectAll:nil];
        const double c0 = MCGuiThreadCpuMs();
        queryAt = MCGuiNowMs();
        [ed insertText:@"NEEDLE-4242" replacementRange:ed.selectedRange];
        const double typed = MCGuiThreadCpuMs() - c0;
        // No 2026 mark is left on screen while the new query is searched.
        NSArray<NSValue *> *marks = find.markedRangesOnScreen;
        MCGuiNote(@"marks on screen right after the query changed: %lu; typing it took %.1f ms "
                  @"of the main thread", (unsigned long)marks.count, typed);
        GCHECK(marks.count == 0);
        GCHECK_TIME(typed, 100, @"changing the query in a 100 MB log");
    });
    MCGuiWait(@"the last line's match selected", 20, ^BOOL {
        return NSEqualRanges(tv.selectedRange, needle);
    });
    MCGuiStep(@"found at once, from the bytes", ^{
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        const double wall = MCGuiNowMs() - queryAt;
        MCGuiNote(@"NEEDLE-4242 on the last line of a 100 MB log: selected %.0f ms after the "
                  @"query (wall), %.1f ms of the search queue's CPU; the memchr baseline %.1f ms; "
                  @"the count reads \"%@\"",
                  wall, find.firstMatchCpuMs, findBase, find.bar.countLabel.stringValue);
        GCHECK([find.bar.countLabel.stringValue hasPrefix:@"1 of "]);
        GCHECK(find.firstMatchCpuMs >= 0);
        GCHECK_TIME(find.firstMatchCpuMs, MAX(150, 8 * findBase),
                    @"the first match of a plain query in a 100 MB log");
    });
    MCGuiWait(@"the count done", 20, ^BOOL {
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        return find.resultsCurrent && !find.counting;
    });
    MCGuiStep(@"one match, and only its mark", ^{
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        GCHECK(find.matchRanges.count == 1);
        GCHECK_EQ_STR(find.bar.countLabel.stringValue, @"1 of 1");
        for (NSValue *v in find.markedRangesOnScreen)
            GCHECK([[tv.string substringWithRange:v.rangeValue] isEqualToString:@"NEEDLE-4242"]);
    });
    __block NSTimer *stallTimer = nil;
    __block double busiest = 0, lastCpu = 0;
    __block NSUInteger fires = 0, firesCounting = 0;
    MCGuiStep(@"counting a match on every line leaves the main thread free", ^{
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        tv.selectedRange = NSMakeRange(0, 0);
        [tv scrollRangeToVisible:tv.selectedRange];
        lastCpu = MCGuiThreadCpuMs();
        // The main thread's CPU between two fires of a 2 ms timer
        // (lsp_progress's meter): a stall, not the gap a loaded Mac makes.
        stallTimer = [NSTimer timerWithTimeInterval:0.002 repeats:YES block:^(NSTimer *t) {
            (void)t;
            const double now = MCGuiThreadCpuMs();
            busiest = MAX(busiest, now - lastCpu);
            lastCpu = now;
            fires++;
            MCEditorFind *f = [c valueForKey:@"editorFind"];
            if (f.counting) firesCounting++;
        }];
        stallTimer.tolerance = 0;
        [[NSRunLoop mainRunLoop] addTimer:stallTimer forMode:NSRunLoopCommonModes];
        [find.bar.window makeFirstResponder:find.bar.findField];
        NSTextView *ed = (NSTextView *)find.bar.findField.currentEditor;
        [ed selectAll:nil];
        [ed insertText:@"request" replacementRange:ed.selectedRange];
        GCHECK(find.markedRangesOnScreen.count == 0);
    });
    MCGuiWait(@"every line counted", 60, ^BOOL {
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        return find.resultsCurrent && !find.counting;
    });
    MCGuiStep(@"the count, and the main thread never held", ^{
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        [stallTimer invalidate];
        stallTimer = nil;
        __block NSUInteger lines = 0;
        NSUInteger n = 0;
        const char *bytes = MCHeldAsciiBytes([tv.string copy], &n);
        for (const char *p = bytes, *e = bytes + n; p && p < e;) {
            p = (const char *)memchr(p, '\n', (size_t)(e - p));
            if (p) {
                p++;
                lines++;
            }
        }
        // "request" is on every line but the last one's.
        NSString *want = [NSString stringWithFormat:@"1 of %lu", (unsigned long)(lines - 1)];
        MCGuiNote(@"counted: \"%@\" (%@ expected); the timer fired %lu times, %lu while "
                  @"counting; the most main-thread CPU between two fires %.1f ms",
                  find.bar.countLabel.stringValue, want, (unsigned long)fires,
                  (unsigned long)firesCounting, busiest);
        GCHECK_EQ_STR(find.bar.countLabel.stringValue, want);
        GCHECK(firesCounting > 0);
        GCHECK_TIME(busiest, 50, @"the main thread between two timer fires while counting");
        // The marks on screen are the new query's.
        GCHECK(find.markedRangesOnScreen.count > 1);
        for (NSValue *v in find.markedRangesOnScreen)
            GCHECK([[tv.string substringWithRange:v.rangeValue] isEqualToString:@"request"]);
        [find close];
    });
    MCGuiStep(@"an edit saves exactly", ^{
        const NSUInteger at = tv.string.length / 3;
        tv.selectedRange = NSMakeRange(at, 5);
        MCGuiUndoGroup(tv.undoManager, ^{ [tv insertText:@"EDITED" replacementRange:tv.selectedRange]; });
        GCHECK(Active(c).dirty);
        [c saveCurrentFile:nil];
        GCHECK(!Active(c).dirty);
        NSMutableData *want = [logBytes mutableCopy];
        [want replaceBytesInRange:NSMakeRange(at, 5) withBytes:"EDITED" length:6];
        NSData *saved = [NSData dataWithContentsOfFile:log100];
        MCGuiNote(@"saved %lu bytes, %lu expected", (unsigned long)saved.length,
                  (unsigned long)want.length);
        GCHECK([saved isEqualToData:want]);
        logBytes = nil;
    });
    MCGuiStep(@"Cmd+F finds its last line without holding the main thread", ^{
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        tv.selectedRange = NSMakeRange(0, 0);
        [c.window makeFirstResponder:tv];
        GCHECK(MCGuiPerformMenuKey(c.window, 3, NSEventModifierFlagCommand, nil, nil));
        GCHECK(find.shown);
        NSTextView *ed = (NSTextView *)find.bar.findField.currentEditor;
        const double c0 = MCGuiThreadCpuMs();
        [ed insertText:@"NEEDLE-4242" replacementRange:ed.selectedRange];
        const double typed = MCGuiThreadCpuMs() - c0;
        MCGuiNote(@"the query typed: %.1f ms of the main thread", typed);
        GCHECK_TIME(typed, 100, @"typing a query in a 100 MB log");
    });
    MCGuiWait(@"the search reaches the end of the log", 60, ^BOOL {
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        return find.resultsCurrent && find.matchRanges.count == 1;
    });
    MCGuiStep(@"its one match, at the end", ^{
        MCEditorFind *find = [c valueForKey:@"editorFind"];
        const NSRange m = find.matchRanges.firstObject.rangeValue;
        GCHECK(m.location == [tv.string rangeOfString:@"NEEDLE-4242" options:NSBackwardsSearch].location);
        GCHECK(NSEqualRanges(tv.selectedRange, m));
        [find close];
        GCHECK([c closeTab:Active(c) prompt:NO]);
        unlink(log100.fileSystemRepresentation);
    });

    // Two testers on 1.6.31: lines appended to a 34 MB log on show stayed
    // out of the tab ("too large to follow live") until it was shown again.
    // Now a file that only grew has the new bytes read from its old end and
    // put at the end of the text (LargeFile.h's growth), from the window's
    // FSEvents, with no call from here.
    NSString *serverLog = [dir stringByAppendingPathComponent:@"server.log"];
    NSString *threeLines = @"2026-12-10T10:00:00.000Z WARN  worker-01 appended one\n"
                           @"2026-12-10T10:00:00.001Z INFO  worker-02 appended two\n"
                           @"2026-12-10T10:00:00.002Z ERROR worker-03 APPENDED-3 last\n";
    __block NSUInteger oldLength = 0, keptCaret = 0, keptTop = 0;
    __block double appendCpu = 0, appendAt = 0, keptY = 0;
    __block NSUInteger appendRead = 0;
    MCGuiStep(@"a large log on show at its end", ^{
        WriteLog(serverLog, 22u << 20);
        GCHECK([c showFile:serverLog]);
        GCHECK(Active(c).largeFile && [(MCSourceStorage *)tv.textStorage holdsLargeText]);
        NSString *s = tv.string;
        oldLength = s.length;
        // The caret at the start of the last line, the pane at the end.
        keptCaret = [s lineRangeForRange:NSMakeRange(oldLength - 1, 0)].location;
        tv.selectedRange = NSMakeRange(keptCaret, 0);
        [tv scrollRangeToVisible:NSMakeRange(oldLength, 0)];
    });
    // A step of its own, so what the open left for the run loop (drawing
    // the end) is not counted as the append's.
    MCGuiStep(@"three lines appended to it outside", ^{
        WatchAppends();
        appendRead = MCPieceOriginalCharactersRead();
        appendCpu = MCGuiThreadCpuMs();
        appendAt = MCGuiNowMs();
        FILE *f = fopen(serverLog.fileSystemRepresentation, "a");   // as `echo ... >> server.log`
        GCHECK(f != NULL);
        if (f) {
            fputs(threeLines.UTF8String, f);
            fclose(f);
        }
    });
    MCGuiWait(@"the appended lines in the tab on show", 10, ^BOOL {
        return EndsWith(tv.string, @"APPENDED-3 last\n");
    });
    MCGuiStep(@"put at the end: the caret kept, the view following the end", ^{
        const double now = MCGuiThreadCpuMs();
        const NSUInteger read = MCPieceOriginalCharactersRead() - appendRead;
        const double taken = gAppendSeen.calls ? now - gAppendSeen.cpu : -1;
        MCTab *t = Active(c);
        NSTextField *status = [c valueForKey:@"settingsLabel"];
        MCGuiNote(@"three lines appended to a 22 MB log: on show %.0f ms after the write (wall), taken "
                  @"in at %.0f ms; main-thread CPU %.1f ms from the write, %.1f from the take-in (the "
                  @"call %.1f, %d call(s)); %lu characters of the text read; status \"%@\"",
                  MCGuiNowMs() - appendAt, gAppendSeen.calls ? gAppendSeen.at - appendAt : -1,
                  now - appendCpu, taken, gAppendSeen.callCpu, gAppendSeen.calls,
                  (unsigned long)read, status.stringValue);
        GCHECK(gAppendSeen.calls >= 1);
        GCHECK([t.currentPath isEqualToString:serverLog]);
        GCHECK(tv.string.length == oldLength + threeLines.length);
        GCHECK(!t.dirty && !t.tooLargeToFollow);
        GCHECK(![status.stringValue containsString:@"too large to follow"]);
        // The text is still the bytes first read with one piece added: the
        // file was not read whole again.
        GCHECK([(MCSourceStorage *)tv.textStorage holdsLargeText]);
        GCHECK([tv.string isKindOfClass:MCPieceString.class] &&
               ((MCPieceString *)tv.string).pieceCount == 2);
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(keptCaret, 0)));
        // The new last line on screen.
        NSLayoutManager *lm = tv.layoutManager;
        const NSUInteger last = [tv.string rangeOfString:@"APPENDED-3" options:NSBackwardsSearch].location;
        const NSRange glyphs = [lm glyphRangeForCharacterRange:NSMakeRange(last, 1) actualCharacterRange:NULL];
        const NSRect r = NSOffsetRect([lm boundingRectForGlyphRange:glyphs inTextContainer:tv.textContainer],
                                      tv.textContainerOrigin.x, tv.textContainerOrigin.y);
        MCGuiNote(@"the last line at y %.0f, the pane %@", NSMinY(r), NSStringFromRect(tv.visibleRect));
        GCHECK(NSIntersectsRect(r, tv.visibleRect));
        GCHECK_EQ_STR(tv.undoManager.undoActionName, @"Reload from Disk");
        // No pass over the text: what the main thread read of it from the
        // write to here is counted (MCPieceOriginalCharactersRead), not
        // timed. Measured 2026-12-22: an append reads about 4,700
        // characters (the lines laid out and drawn at the end); one pass
        // over the 23 million, put into
        // appendDiskGrowth:toCleanTab: to try it, costs 10 ms of CPU on
        // this Mac and a reloadCleanTab: there 29, so the 25 ms bound this
        // check had (PR #456) failed only the second, while on CI's runner
        // the same window read 47 to 116 ms with no such pass (PR #462's
        // three runs, every first try): it counted all the main thread did
        // for the 0.2 to 0.3 s the wait lasted, not the append's work
        // (the call itself 1 to 3.5 ms, here and under `taskpolicy -b`,
        // where the window read up to 83 ms the same way). The CPU stays
        // in the note above, the window's and the take-in's.
        if (read >= oldLength / 10)
            MCGuiNote(@"read %lu characters of a text of %lu", (unsigned long)read, (unsigned long)oldLength);
        GCHECK(read < oldLength / 10);
    });
    MCGuiStep(@"scrolled away from the end, another line appended", ^{
        tv.selectedRange = NSMakeRange(1000, 0);
        [tv scrollRangeToVisible:tv.selectedRange];
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(0, 4000)];
        keptTop = TopCharacter(tv);
        keptY = NSMinY(tv.visibleRect);
        FILE *f = fopen(serverLog.fileSystemRepresentation, "a");
        GCHECK(f != NULL);
        if (f) {
            fputs("2026-12-10T10:00:01.000Z INFO  worker-04 APPENDED-4 more\n", f);
            fclose(f);
        }
    });
    MCGuiWait(@"the fourth line in the tab", 10, ^BOOL {
        return EndsWith(tv.string, @"APPENDED-4 more\n");
    });
    MCGuiStep(@"the view and the caret stay; undo takes the line back", ^{
        MCGuiNote(@"the top %lu then %lu, at y %.0f then %.0f", (unsigned long)keptTop,
                  (unsigned long)TopCharacter(tv), keptY, NSMinY(tv.visibleRect));
        GCHECK(TopCharacter(tv) == keptTop && fabs(NSMinY(tv.visibleRect) - keptY) < 1);
        GCHECK(NSEqualRanges(tv.selectedRange, NSMakeRange(1000, 0)));
        GCHECK(!Active(c).dirty);
        // One step: the line goes, and the text no longer matches the disk.
        // No event came between the two appends, so this needs the group
        // NSUndoManager left open closed by each (it undid both before).
        [tv.undoManager undo];
        GCHECK([tv.string hasSuffix:@"APPENDED-3 last\n"]);
        GCHECK(Active(c).dirty);
        GCHECK([c closeTab:Active(c) prompt:NO]);
        unlink(serverLog.fileSystemRepresentation);
    });
    MCGuiStep(@"large files not in ASCII: UTF-8 and Windows-1252", ^{
        // Past the size read into pages of their own: UTF-8 with an accent
        // becomes UTF-16 (the pages let go), and bytes that are not UTF-8
        // go to the ordinary read, which takes them as Windows-1252.
        NSString *utf8 = [dir stringByAppendingPathComponent:@"accents.log"];
        NSString *latin = [dir stringByAppendingPathComponent:@"latin1.log"];
        NSMutableData *u = [NSMutableData data], *l = [NSMutableData data];
        const char lineU[] = "caf\xC3\xA9 line of a log\n", lineL[] = "caf\xE9 line of a log\n";
        while (u.length < (6u << 20)) [u appendBytes:lineU length:sizeof lineU - 1];
        while (l.length < (6u << 20)) [l appendBytes:lineL length:sizeof lineL - 1];
        GCHECK([u writeToFile:utf8 atomically:NO] && [l writeToFile:latin atomically:NO]);
        GCHECK([c showFile:utf8]);
        GCHECK([tv.string hasPrefix:@"café line"] && Active(c).encoding == MCTextEncodingUtf8);
        GCHECK(tv.string.length == u.length - u.length / (sizeof lineU - 1));
        GCHECK([c showFile:latin]);
        GCHECK([tv.string hasPrefix:@"café line"] &&
               Active(c).encoding == MCTextEncodingWindows1252);
        GCHECK(tv.string.length == l.length);
        GCHECK([c closeTab:Active(c) prompt:NO]);
        GCHECK([c closeTab:Active(c) prompt:NO]);
        unlink(utf8.fileSystemRepresentation);
        unlink(latin.fileSystemRepresentation);
    });

    MCGuiStep(@"past 1 GB it still asks before anything is read", ^{
        // Sparse past its first lines: 1 GB and a byte on paper, a few KB
        // on disk, and text where the sniffer looks.
        NSString *giant = [dir stringByAppendingPathComponent:@"giant.log"];
        NSMutableString *head = [NSMutableString string];
        while (head.length < 16384) [head appendString:@"a line of a giant log\n"];
        MCGuiWriteFile(giant, head);
        const int fd = open(giant.fileSystemRepresentation, O_WRONLY);
        GCHECK(fd >= 0 && ftruncate(fd, (off_t)(1ull << 30) + 1) == 0);
        if (fd >= 0) close(fd);
        const NSUInteger asked = MCGuiAlertsShown().count;
        MCGuiAnswerAlerts(@[@(NSAlertSecondButtonReturn)]);   // Cancel
        GCHECK(![c showFile:giant]);
        GCHECK(MCGuiAlertsShown().count == asked + 1);
        GCHECK([MCGuiAlertsShown().lastObject containsString:@"giant.log"]);
        GCHECK([MCGuiAlertsShown().lastObject containsString:@"GB"]);
        GCHECK(![c.currentPath isEqualToString:giant]);
        unlink(giant.fileSystemRepresentation);
    });

    MCGuiStep(@"a 5,000,000-character line: plain, and cheap to type in", ^{
        NSMutableString *s = [NSMutableString stringWithString:@"function f(a) { return a + 1; } // top\n"];
        NSMutableString *longLine = [NSMutableString stringWithCapacity:5000100];
        [longLine appendString:@"var m = ["];
        while (longLine.length < 5000000) [longLine appendString:@"\"x\",1,{\"k\":true},"];
        [longLine appendString:@"0];\n"];
        [s appendString:longLine];
        [s appendString:@"const tail = 'end'; // bottom\n"];
        MCGuiWriteFile(minified, s);
        const double t0 = Ms();
        GCHECK([c showFile:minified]);
        MCGuiNote(@"opening a 5 MB line: %.0f ms", Ms() - t0);
        GCHECK(!Active(c).largeFile);   // 5 MB, three lines: an ordinary file
        NSTextStorage *ts = tv.textStorage;
        const NSUInteger a = [tv.string rangeOfString:@"var m"].location;
        const NSUInteger b = [tv.string rangeOfString:@"const tail"].location;
        GCHECK(ColorRunCount(ts, NSMakeRange(a, b - 1 - a)) == 1);         // the long line: plain
        GCHECK(ColorRunCount(ts, NSMakeRange(0, a)) > 1);                  // the first: colored
        GCHECK(ColorRunCount(ts, NSMakeRange(b, ts.length - b)) > 1);      // the last too
        GCHECK(![ColorAt(ts, b) isEqual:ColorAt(ts, a)]);                  // "const" is a keyword
        const NSUInteger at = a + 2500000;
        tv.selectedRange = NSMakeRange(at, 0);
        [tv scrollRangeToVisible:tv.selectedRange];
        [tv.layoutManager ensureLayoutForCharacterRange:NSMakeRange(at, 200)];
        SampleFor(@"typelong", 8);
        std::vector<double> times = TypeChars(tv, @"abcdefghijklmnopqrst");
        // Noted, not bounded: what is left of a keystroke here is TextKit
        // typesetting the 5 MB paragraph again (NSATSTypesetter and Core
        // Text in every sample), which no highlighting change reaches. The
        // highlighter's share is 3 units read (syntax:long-line).
        std::sort(times.begin(), times.end());
        MCGuiNote(@"a keystroke in a 5,000,000-character line: median %.0f ms (TextKit's layout)",
                  times[times.size() / 2]);
        GCHECK(ColorRunCount(ts, NSMakeRange(a, b + 20 - 1 - a)) == 1);
        GCHECK([c closeTab:Active(c) prompt:NO]);
    });

    MCGuiStep(@"old Mac breaks color as '\\n' does", ^{
        MCGuiWriteFile(mac, @"# a comment\rdef f(x):\r    return 42\r");
        GCHECK([c showFile:mac]);
        NSTextStorage *ts = tv.textStorage;
        NSString *str = tv.string;
        const NSUInteger def = [str rangeOfString:@"def"].location;
        const NSUInteger num = [str rangeOfString:@"42"].location;
        // The comment ends at its '\r': "def" and 42 have colors of their
        // own, not the comment's (the old highlighter read one line).
        GCHECK(![ColorAt(ts, def) isEqual:ColorAt(ts, 0)]);
        GCHECK(![ColorAt(ts, num) isEqual:ColorAt(ts, 0)]);
        GCHECK(![ColorAt(ts, num) isEqual:ColorAt(ts, def)]);
        // Typing a '\n' after the first '\r' makes "\r\n": still colored right.
        tv.selectedRange = NSMakeRange([str rangeOfString:@"\r"].location + 1, 0);
        MCGuiUndoGroup(tv.undoManager, ^{ [tv insertText:@"\n" replacementRange:tv.selectedRange]; });
        str = tv.string;
        GCHECK(![ColorAt(ts, [str rangeOfString:@"def"].location) isEqual:ColorAt(ts, 0)]);
        [tv.undoManager undo];
        GCHECK([c closeTab:Active(c) prompt:NO]);
    });

    MCGuiStep(@"the suite's window closes, and its files go", ^{
        [c.window close];
        c = nil;
        tv = nil;
        MCGuiSetKeyWindow(nil);
        [[NSFileManager defaultManager] removeItemAtPath:dir error:nil];
    });
}
