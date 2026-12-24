// QuickOpenElsewhereSuite.mm — `make guitest SUITES=quick_open_elsewhere`:
// Quick Open's "Elsewhere on this Mac" section (QuickOpenElsewhere.h,
// SpotlightFiles.h). Spotlight does not index the scratch folder, so the
// harness's seam (MCSpotlightFake) answers as Spotlight would, from real
// files: names holding every word. Checked: one letter asks nothing; the
// folder's own rows show at once, before Spotlight is asked (a moment after
// typing stops) and before it answers; the section comes after them under
// its heading, without the window's own files or the noise; an answer to
// an older query never shows; and where a chosen file opens: a window
// whose folder holds it (brought to the front), a new window on its git
// repository's root (a .git folder, a worktree's .git file), the window
// already on that root, a new window on the file's own folder when no
// repository holds it, and the window asked from when another spelling
// of its folder holds it. search.quick-open-spotlight = off: no section,
// nothing asked.
#import "Harness.h"
#import "EditorController.h"
#import "EditorController+Private.h"   // MCTab, closeTab:prompt:
#import "PalettePanel.h"
#import "ControlServer.h"
#import "SpotlightFiles.h"

#include <climits>
#include <cstdlib>

namespace {
NSString *Base(void) { return [MCGuiScratch() stringByAppendingPathComponent:@"elsewhere"]; }
NSString *At(NSString *rel) { return [Base() stringByAppendingPathComponent:rel]; }
// As Spotlight spells a path: every link resolved (/private/tmp).
NSString *Real(NSString *p) {
    char buf[PATH_MAX];
    return realpath(p.fileSystemRepresentation, buf) ? @(buf) : p;
}
// As the windows compare folders.
NSString *Comparable(NSString *p) { return p.stringByResolvingSymlinksInPath; }
NSString *Current(EditorController *e) { return [e valueForKey:@"currentPath"]; }
NSView *Palette(EditorController *c) { return MCCommandPaletteIn(c.window); }
NSArray<NSString *> *Labels(EditorController *c) { return MCCommandPaletteLabels(Palette(c)); }
NSString *Selected(EditorController *c) {
    NSInteger i = MCCommandPaletteSelection(Palette(c));
    NSArray *l = Labels(c);
    return i >= 0 && i < (NSInteger)l.count ? l[(NSUInteger)i] : nil;
}
void Type(EditorController *c, NSString *s) {
    NSTextView *ed = (NSTextView *)MCCommandPaletteField(Palette(c)).currentEditor;
    [ed insertText:s replacementRange:ed.selectedRange];
}
void Command(EditorController *c, SEL sel) {
    [(NSTextView *)MCCommandPaletteField(Palette(c)).currentEditor doCommandBySelector:sel];
}
BOOL HasLabelEnding(NSArray<NSString *> *labels, NSString *end) {
    for (NSString *l in labels)
        if ([l hasSuffix:end]) return YES;
    return NO;
}
EditorController *RootedAt(NSString *dir) {
    for (EditorController *e in MCGuiControllers())
        if (!e.hasNoFolder && [Comparable(e.rootPath) isEqualToString:Comparable(dir)]) return e;
    return nil;
}

// Every file the fake index knows, and the words it was asked for.
NSArray<NSString *> *gIndexed;
NSMutableArray<NSString *> *gAsked;
// Words answered late, how late, and with what (the older query of a
// pair, answered with a file the index otherwise never gives).
NSString *gSlowWords;
double gSlowSeconds;
NSArray<NSString *> *gSlowAnswer;

void InstallFakeSpotlight(void) {
    gAsked = [NSMutableArray array];
    MCSpotlightFake = ^(NSArray<NSString *> *words, void (^answer)(NSArray<NSString *> *paths)) {
        NSString *key = [words componentsJoinedByString:@" "];
        [gAsked addObject:key];
        NSMutableArray<NSString *> *found = [NSMutableArray array];
        for (NSString *p in gIndexed) {
            BOOL all = YES;
            for (NSString *w in words)
                all = all && [p.lastPathComponent rangeOfString:w options:NSCaseInsensitiveSearch].location != NSNotFound;
            if (all) [found addObject:Real(p)];
        }
        const BOOL slow = [key isEqualToString:gSlowWords];
        NSArray<NSString *> *given = slow ? gSlowAnswer : [found copy];
        dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)((slow ? gSlowSeconds : 0) * NSEC_PER_SEC)),
                       dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{ answer(given); });
    };
}

void RemoveFakeSpotlight(void) {
    MCSpotlightFake = ^(NSArray<NSString *> *words, void (^answer)(NSArray<NSString *> *paths)) {
        (void)words;
        answer(@[]);
    };
}
}  // namespace

MC_GUI_SUITE(quick_open_elsewhere) {
    __block EditorController *c = nil, *other = nil, *repoWin = nil;
    __block NSUInteger windows = 0;
    __block NSUInteger asked = 0;
    NSString *inside = MCGuiProjectFile(@"elsewhere-inside.txt");
    NSString *otherFile = At(@"other/x/elsewhere-other.txt");
    NSString *repoA = At(@"repo/sub/elsewhere-repo-a.txt");
    NSString *repoB = At(@"repo/elsewhere-repo-b.txt");
    NSString *wtFile = At(@"wt/deep/elsewhere-wt.txt");
    NSString *loose = At(@"loose/elsewhere-loose.txt");
    NSString *looseOld = At(@"loose/elsewhere-loose-old.txt");
    NSString *noise = At(@"stuff/node_modules/pkg/elsewhere-noise.txt");

    // Each opening starts from the project's window, with a fresh palette.
    void (^openPalette)(void) = ^{
        MCGuiSetKeyWindow(c.window);
        GCHECK(MCGuiPerformMenuKey(c.window, 35 /* P */, NSEventModifierFlagCommand, nil, nil));
        GCHECK(Palette(c) != nil);
    };

    MCGuiStep(@"files in a repository, a worktree, a loose folder and another window's folder", ^{
        MCGuiWriteFile(inside, @"inside\n");
        for (NSString *f in @[otherFile, repoA, repoB, wtFile, loose, looseOld, noise])
            MCGuiWriteFile(f, @"x\n");
        [[NSFileManager defaultManager] createDirectoryAtPath:At(@"repo/.git")
                                  withIntermediateDirectories:YES attributes:nil error:nil];
        MCGuiWriteFile(At(@"wt/.git"), [NSString stringWithFormat:@"gitdir: %@\n", At(@"repo/.git/worktrees/wt")]);
        gIndexed = @[inside, otherFile, repoA, repoB, wtFile, loose, noise];
        InstallFakeSpotlight();
        c = MCGuiController();
        [c refreshTree:nil];
        other = [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:At(@"other")];
        GCHECK(other != nil && other != c);
        windows = MCGuiControllers().count;
        openPalette();
    });
    MCGuiWait(@"the folder listed", 10, ^BOOL { return MCCommandPaletteFilesListed(Palette(c)); });
    MCGuiStep(@"one letter asks Spotlight nothing", ^{
        Type(c, @"e");
        GCHECK(!MCCommandPaletteSearchingElsewhere(Palette(c)));
    });
    MCGuiStep(@"the folder's own rows at once, Spotlight not yet asked", ^{
        Type(c, @"lsewhere");
        GCHECK([Labels(c) containsObject:@"elsewhere-inside.txt"]);
        GCHECK_EQ_STR(Selected(c), @"elsewhere-inside.txt");
        GCHECK(MCCommandPaletteSearchingElsewhere(Palette(c)));
        GCHECK(![Labels(c) containsObject:MCQuickOpenElsewhereHeading]);
    });
    MCGuiWait(@"the section, under its heading", 5, ^BOOL {
        return [Labels(c) containsObject:MCQuickOpenElsewhereHeading];
    });
    MCGuiStep(@"after the folder's rows: the files elsewhere, not the window's own or the noise", ^{
        NSArray<NSString *> *l = Labels(c);
        MCGuiNote(@"rows: %@", l);
        GCHECK_EQ_STR(gAsked.lastObject, @"elsewhere");
        GCHECK(gAsked.count == 1);   // typed at once: asked once
        const NSUInteger heading = [l indexOfObject:MCQuickOpenElsewhereHeading];
        GCHECK(heading != NSNotFound && heading > [l indexOfObject:@"elsewhere-inside.txt"]);
        for (NSString *f in @[@"other/x/elsewhere-other.txt", @"repo/sub/elsewhere-repo-a.txt",
                              @"repo/elsewhere-repo-b.txt", @"wt/deep/elsewhere-wt.txt",
                              @"loose/elsewhere-loose.txt"])
            GCHECK(HasLabelEnding(l, [@"/elsewhere/" stringByAppendingString:f]));
        GCHECK(!HasLabelEnding(l, @"elsewhere-noise.txt"));
        // The window's own file only once, in its own section.
        NSUInteger insides = 0;
        for (NSString *s in l) insides += [s hasSuffix:@"elsewhere-inside.txt"];
        GCHECK(insides == 1);
        // Still on the folder's row: Spotlight's answer moved nothing.
        GCHECK_EQ_STR(Selected(c), @"elsewhere-inside.txt");
        Command(c, @selector(cancelOperation:));
        GCHECK(Palette(c) == nil);
    });

    // -------------------------------------------------- an older answer
    MCGuiStep(@"an answer for an older query comes after the newer one", ^{
        gSlowWords = @"elsewhere-lo";
        gSlowSeconds = 1.0;
        gSlowAnswer = @[Real(looseOld)];
        openPalette();
        Type(c, @"elsewhere-lo");
    });
    MCGuiWait(@"Spotlight asked for elsewhere-lo", 5, ^BOOL {
        return [gAsked.lastObject isEqualToString:@"elsewhere-lo"];
    });
    MCGuiStep(@"typed further while that search is out", ^{ Type(c, @"ose"); });
    MCGuiWait(@"the newer answer listed", 5, ^BOOL {
        return HasLabelEnding(Labels(c), @"/loose/elsewhere-loose.txt");
    });
    // Negative: the older answer's second has to pass with nothing shown.
    MCGuiPause(1.5);
    MCGuiStep(@"the older answer never shows", ^{
        MCGuiNote(@"rows: %@", Labels(c));
        GCHECK(!HasLabelEnding(Labels(c), @"elsewhere-loose-old.txt"));
        gSlowWords = nil;
        Command(c, @selector(cancelOperation:));
    });

    // ------------------------------------------------------- where it opens
    void (^choose)(NSString *, NSString *) = ^(NSString *query, NSString *end) {
        MCGuiStep([NSString stringWithFormat:@"\"%@\": the file elsewhere selected", query], ^{
            openPalette();
            Type(c, query);
        });
        MCGuiWait([NSString stringWithFormat:@"%@ listed and selected", end], 5, ^BOOL {
            return [Selected(c) hasSuffix:end];
        });
        MCGuiStep(@"Return", ^{
            Command(c, @selector(insertNewline:));
            GCHECK(Palette(c) == nil);
        });
    };
    choose(@"elsewhere-other", @"/elsewhere-other.txt");
    MCGuiWait(@"opened in the window whose folder holds it", 5, ^BOOL {
        return [Current(other) hasSuffix:@"/elsewhere-other.txt"];
    });
    MCGuiStep(@"that window to the front; no new window; this one unchanged", ^{
        GCHECK(MCGuiWindowMadeKey() == other.window);
        GCHECK(MCGuiControllers().count == windows);
        GCHECK(![Current(c) hasSuffix:@"/elsewhere-other.txt"]);
    });

    choose(@"elsewhere-repo-a", @"/elsewhere-repo-a.txt");
    MCGuiWait(@"a new window on the repository's root", 5, ^BOOL {
        return RootedAt(At(@"repo")) != nil;
    });
    MCGuiStep(@"the file in a tab there, the keyboard in it", ^{
        repoWin = RootedAt(At(@"repo"));
        GCHECK(MCGuiControllers().count == windows + 1);
        GCHECK([Current(repoWin) hasSuffix:@"/repo/sub/elsewhere-repo-a.txt"]);
        GCHECK(MCGuiWindowMadeKey() == repoWin.window);
        GCHECK(repoWin.window.firstResponder == [repoWin valueForKey:@"textView"]);
        windows = MCGuiControllers().count;
    });

    choose(@"elsewhere-repo-b", @"/elsewhere-repo-b.txt");
    MCGuiWait(@"opened in the window already on that root", 5, ^BOOL {
        return [Current(repoWin) hasSuffix:@"/repo/elsewhere-repo-b.txt"];
    });
    MCGuiStep(@"no new window", ^{ GCHECK(MCGuiControllers().count == windows); });

    choose(@"elsewhere-wt", @"/elsewhere-wt.txt");
    MCGuiWait(@"a new window on the worktree's root (its .git a file)", 5, ^BOOL {
        return [Current(RootedAt(At(@"wt"))) hasSuffix:@"/wt/deep/elsewhere-wt.txt"];
    });
    MCGuiStep(@"one more window", ^{
        GCHECK(MCGuiControllers().count == windows + 1);
        windows = MCGuiControllers().count;
    });

    choose(@"elsewhere-loose.txt", @"/elsewhere-loose.txt");
    MCGuiWait(@"no repository: a new window on the file's own folder", 5, ^BOOL {
        return [Current(RootedAt(At(@"loose"))) hasSuffix:@"/loose/elsewhere-loose.txt"];
    });
    MCGuiStep(@"one more window; the scratch folder above it got none", ^{
        GCHECK(MCGuiControllers().count == windows + 1);
        GCHECK(RootedAt(Base()) == nil);
        windows = MCGuiControllers().count;
    });

    MCGuiStep(@"the window's own file, spelled as Spotlight spells it, opens in this window", ^{
        MCGuiSetKeyWindow(c.window);
        SEL sel = NSSelectorFromString(@"openFileFromElsewhere:askedIn:");
        GCHECK([NSApp.delegate respondsToSelector:sel]);
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Warc-performSelector-leaks"
        [(NSObject *)NSApp.delegate performSelector:sel withObject:Real(inside) withObject:c];
#pragma clang diagnostic pop
    });
    MCGuiWait(@"opened in this window", 5, ^BOOL {
        return [Current(c) hasSuffix:@"/elsewhere-inside.txt"];
    });
    MCGuiStep(@"no new window", ^{ GCHECK(MCGuiControllers().count == windows); });

    // ------------------------------------------------------- the setting
    MCGuiStep(@"search.quick-open-spotlight = off", ^{
        MCGuiSetSettings(@"lsp.enabled = false\nsearch.quick-open-spotlight = off\n");
        asked = gAsked.count;
        openPalette();
    });
    MCGuiWait(@"listed", 10, ^BOOL { return MCCommandPaletteFilesListed(Palette(c)); });
    MCGuiStep(@"typed", ^{
        Type(c, @"elsewhere");
        GCHECK(!MCCommandPaletteSearchingElsewhere(Palette(c)));
    });
    // Negative: longer than a search takes to be asked and answered.
    MCGuiPause(0.8);
    MCGuiStep(@"no section, nothing asked", ^{
        GCHECK([Labels(c) containsObject:@"elsewhere-inside.txt"]);
        GCHECK(![Labels(c) containsObject:MCQuickOpenElsewhereHeading]);
        GCHECK(gAsked.count == asked);
        Command(c, @selector(cancelOperation:));
    });

    MCGuiStep(@"put back: settings, the seam, the windows, the files", ^{
        MCGuiSetSettings(@"lsp.enabled = false\n");
        RemoveFakeSpotlight();
        MCGuiSetKeyWindow(nil);
        for (NSString *dir in @[@"other", @"repo", @"wt", @"loose"])
            [RootedAt(At(dir)).window close];
        // The project's file opened above, closed before it goes.
        for (MCTab *t in [[c tabs] copy])
            if ([t.currentPath hasSuffix:@"/elsewhere-inside.txt"]) [c closeTab:t prompt:NO];
        [[NSFileManager defaultManager] removeItemAtPath:Base() error:nil];
        [[NSFileManager defaultManager] removeItemAtPath:inside error:nil];
    });
}
