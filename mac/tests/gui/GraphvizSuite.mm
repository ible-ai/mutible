// GraphvizSuite.mm — `make guitest SUITES=graphviz`.
//
// graphviz: a .dot file opens as its picture (GraphvizPage.h), drawn by a
// stand-in dot (MUTIBLE_DOT) that prints a known SVG and records how it was
// run, or fails as dot does on a graph that does not parse: the picture's
// objects matched to the source, themed, and the picture from before kept
// under a line saying what is wrong and where. Beside the source
// (Control+Command+V), the caret outlines what it is in and a click on the
// picture selects its statement's name in the source; on the full page a
// Command-click does, and brings the source back. graphviz.preview =
// false opens the source. Without dot, the line offering the WebAssembly
// Graphviz, its download (one not matching the checksum refused), and a
// stand-in viz.js drawing in a WebKit view that loads nothing. A ```dot
// block in Markdown is a picture, a broken one code with dot's words. When
// a real dot is installed, a real graph with a cluster is drawn and
// matched too.
#import "Harness.h"
#import "AppSettings.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "FileViewers.h"
#import "GraphvizDraw.h"
#import "GraphvizPage.h"
#import "MarkdownImage.h"
#import <CommonCrypto/CommonDigest.h>
#include "DotGraph.h"
#include "GraphvizRender.h"
#include <string>
#include <sys/stat.h>

namespace {

NSString *const kSource = @"digraph G {\n    a -> b;\n}\n";

// What the stand-in prints, from dot 16.1's own output for kSource.
NSString *const kSvg =
    @"<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"no\"?>\n"
    @"<svg width=\"62pt\" height=\"116pt\"\n"
    @" viewBox=\"0.00 0.00 62.00 116.00\" xmlns=\"http://www.w3.org/2000/svg\" "
    @"xmlns:xlink=\"http://www.w3.org/1999/xlink\">\n"
    @"<g id=\"graph0\" class=\"graph\" transform=\"scale(1 1) rotate(0) translate(4 112)\">\n"
    @"<title>G</title>\n"
    @"<polygon fill=\"white\" stroke=\"none\" points=\"-4,4 -4,-112 58,-112 58,4 -4,4\"/>\n"
    @"<g id=\"node1\" class=\"node\">\n<title>a</title>\n"
    @"<ellipse fill=\"none\" stroke=\"black\" cx=\"27\" cy=\"-90\" rx=\"27\" ry=\"18\"/>\n"
    @"<text xml:space=\"preserve\" text-anchor=\"middle\" x=\"27\" y=\"-84.95\" "
    @"font-family=\"Times,serif\" font-size=\"14.00\">a</text>\n</g>\n"
    @"<g id=\"node2\" class=\"node\">\n<title>b</title>\n"
    @"<ellipse fill=\"none\" stroke=\"black\" cx=\"27\" cy=\"-18\" rx=\"27\" ry=\"18\"/>\n"
    @"<text xml:space=\"preserve\" text-anchor=\"middle\" x=\"27\" y=\"-12.95\" "
    @"font-family=\"Times,serif\" font-size=\"14.00\">b</text>\n</g>\n"
    @"<g id=\"edge1\" class=\"edge\">\n<title>a&#45;&gt;b</title>\n"
    @"<path fill=\"none\" stroke=\"black\" d=\"M27,-71.7C27,-64.41 27,-55.73 27,-47.54\"/>\n"
    @"<polygon fill=\"black\" stroke=\"black\" points=\"30.5,-47.62 27,-37.62 23.5,-47.62 30.5,-47.62\"/>\n"
    @"</g>\n</g>\n</svg>\n";

NSString *gDir, *gLog, *gSettingsBefore;

MCGraphvizPage *FullPage(EditorController *c) {
    return [(MCFileViewers *)[c valueForKey:@"viewers"] graph];
}

NSTextView *Text(EditorController *c) { return [c valueForKey:@"textView"]; }

// The page's element id for `t`, or nil.
NSString *IdFor(MCGraphvizPage *page, const Dot::Target &t) {
    if (!page) return nil;
    for (const auto &m : [page matched])
        if (m.second == t) return [NSString stringWithUTF8String:m.first.c_str()];
    return nil;
}

BOOL Drawn(MCGraphvizPage *page, NSString *source) {
    return page && [page.drawnSource isEqualToString:source] && page.shown > 0 && [page matched].size() == 3;
}

// What the editor should select for `t` in `source`, as a UTF-16 range.
NSRange SelectionFor(NSString *source, const Dot::Target &t) {
    const std::string s = source.UTF8String;
    const Dot::Range r = Dot::parse(s).selectionFor(t);
    const size_t a = Dot::utf16Offset(s, r.begin), b = Dot::utf16Offset(s, r.end);
    return NSMakeRange(a, b - a);
}

// A click on the picture's element `elementId` (on its first shape), as
// the page's own script sees one.
void Click(MCGraphvizPage *page, NSString *elementId, BOOL command, void (^done)(void)) {
    NSString *js = [NSString stringWithFormat:
        @"(() => { const g = document.getElementById('%@'); if (!g) return false;"
        @" const shape = g.querySelector('ellipse, path, polygon') || g;"
        @" shape.dispatchEvent(new MouseEvent('click', {bubbles: true, metaKey: %@}));"
        @" return true; })()", elementId, command ? @"true" : @"false"];
    [page.webView evaluateJavaScript:js inFrame:nil inContentWorld:WKContentWorld.pageWorld
                   completionHandler:^(id result, NSError *error) {
        GCHECK([result boolValue]);
        if (error) MCGuiNote(@"the click: %@", error);
        done();
    }];
}

void Replace(NSTextView *tv, NSRange range, NSString *text) {
    MCGuiUndoGroup(tv.undoManager, ^{
        [tv insertText:text replacementRange:range];
    });
}

NSString *Sha256(NSString *path) {
    NSData *bytes = [NSData dataWithContentsOfFile:path];
    unsigned char digest[32];
    CC_SHA256(bytes.bytes, (CC_LONG)bytes.length, digest);
    NSMutableString *hex = [NSMutableString string];
    for (int i = 0; i < 32; i++) [hex appendFormat:@"%02x", digest[i]];
    return hex;
}

MCMarkdownImage *FirstPicture(NSTextView *tv) {
    NSTextStorage *st = tv.textStorage;
    __block MCMarkdownImage *pic = nil;
    [st enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0, st.length) options:0
                usingBlock:^(id value, NSRange range, BOOL *stop) {
        (void)range;
        if ([value isKindOfClass:MCMarkdownImage.class]) { pic = value; *stop = YES; }
    }];
    return pic;
}

}  // namespace

MC_GUI_SUITE(graphviz) {
    MCGuiStep(@"a stand-in dot and a graph", ^{
        gDir = [MCGuiScratch() stringByAppendingPathComponent:@"graphviz"];
        [[NSFileManager defaultManager] createDirectoryAtPath:gDir withIntermediateDirectories:YES
                                                   attributes:nil error:nil];
        gLog = [gDir stringByAppendingPathComponent:@"runs.log"];
        NSString *svg = [gDir stringByAppendingPathComponent:@"graph.svg"];
        MCGuiWriteFile(svg, kSvg);
        NSString *script = [NSString stringWithFormat:
            @"#!/bin/sh\n"
            @"echo \"$@\" >> '%@'\n"
            @"in=$(cat)\n"
            @"case \"$in\" in *bad*) echo \"Error: <stdin>: syntax error in line 2 near 'bad'\" >&2; exit 1;; esac\n"
            @"cat '%@'\n", gLog, svg];
        NSString *dot = [gDir stringByAppendingPathComponent:@"dot"];
        MCGuiWriteFile(dot, script);
        chmod(dot.fileSystemRepresentation, 0755);
        MCSetEnv("MUTIBLE_DOT", dot.fileSystemRepresentation);
        MCSetEnv("MUTIBLE_VIZJS", "/nonexistent/viz.js");
        gSettingsBefore = [NSString stringWithContentsOfFile:NSProcessInfo.processInfo.environment[@"MUTIBLE_SETTINGS"]
                                                    encoding:NSUTF8StringEncoding error:nil] ?: @"";
        MCGuiWriteFile(MCGuiProjectFile(@"g.dot"), kSource);
        EditorController *c = MCGuiController();
        GCHECK([c showFile:MCGuiProjectFile(@"g.dot")]);
        GCHECK(c.viewerKind == MCViewerGraphviz);
        GCHECK(c.previewMode);
        GCHECK(FullPage(c) != nil && !FullPage(c).hidden);
    });
    MCGuiWait(@"the picture is drawn and matched to the source", 15, ^BOOL {
        return Drawn(FullPage(MCGuiController()), kSource);
    });
    MCGuiAsync(@"its nodes and edge matched, themed, run as dot -Tsvg", 10, ^(MCGuiDone done) {
        MCGraphvizPage *page = FullPage(MCGuiController());
        Dot::Target a{Dot::Target::Kind::Node, "a", -1}, b{Dot::Target::Kind::Node, "b", -1};
        Dot::Target e{Dot::Target::Kind::Edge, "", 0};
        GCHECK([IdFor(page, a) isEqualToString:@"node1"]);
        GCHECK([IdFor(page, b) isEqualToString:@"node2"]);
        GCHECK([IdFor(page, e) isEqualToString:@"edge1"]);
        GCHECK(page.note == nil);
        NSString *runs = [NSString stringWithContentsOfFile:gLog encoding:NSUTF8StringEncoding error:nil];
        GCHECK([runs hasPrefix:@"-Tsvg"]);
        const BOOL dark = [AppSettings shared].settings.isDark();
        [page.webView evaluateJavaScript:
            @"[document.querySelector('#node1 ellipse').getAttribute('stroke'),"
            @" document.querySelectorAll('polygon[fill=\"white\"]').length]"
                                 inFrame:nil inContentWorld:WKContentWorld.pageWorld
                       completionHandler:^(id result, NSError *error) {
            MCGuiNote(@"the picture: %@ %@", result, error);
            NSArray *r = result;
            GCHECK([r isKindOfClass:NSArray.class] && r.count == 2);
            if (r.count == 2) {
                // The white sheet is gone; on a dark theme black is the foreground.
                GCHECK([r[1] intValue] == 0);
                GCHECK(dark == ![r[0] isEqual:@"black"]);
            }
            done();
        }];
    });

    MCGuiStep(@"a graph that does not parse: the line says where, the picture stays", ^{
        EditorController *c = MCGuiController();
        [c togglePreview:nil];
        GCHECK(!c.previewMode);
        NSTextView *tv = Text(c);
        NSRange at = [tv.string rangeOfString:@"a -> b;"];
        GCHECK(at.location != NSNotFound);
        Replace(tv, NSMakeRange(NSMaxRange(at), 0), @" bad --");
        [c togglePreview:nil];
        GCHECK(c.previewMode);
    });
    MCGuiWait(@"the complaint", 15, ^BOOL { return FullPage(MCGuiController()).note != nil; });
    MCGuiStep(@"the line, and the picture from before", ^{
        MCGraphvizPage *page = FullPage(MCGuiController());
        MCGuiNote(@"the line: %@", page.note);
        GCHECK([page.note hasPrefix:@"Line 2: syntax error near 'bad'"]);
        GCHECK([page.note containsString:@"from before"]);
        GCHECK([page.drawnSource isEqualToString:kSource]);
        GCHECK(!page.noteView.hidden);
    });

    MCGuiStep(@"put right, and beside the source", ^{
        EditorController *c = MCGuiController();
        [c togglePreview:nil];
        NSTextView *tv = Text(c);
        Replace(tv, NSMakeRange(0, tv.string.length), kSource);
        GCHECK(!c.previewMode);
        [c toggleSidePreview:nil];
        GCHECK([c pageSideShowing]);
        GCHECK([c pageSideShowsGraph]);
    });
    MCGuiWait(@"the picture beside the source", 15, ^BOOL {
        return Drawn([MCGuiController() pageSideGraph], kSource);
    });
    MCGuiStep(@"the caret in a: a is outlined", ^{
        EditorController *c = MCGuiController();
        NSTextView *tv = Text(c);
        [c.window makeFirstResponder:tv];
        tv.selectedRange = NSMakeRange([tv.string rangeOfString:@"a -> b"].location, 0);
    });
    MCGuiWait(@"the outline", 5, ^BOOL {
        EditorController *c = MCGuiController();
        NSTextView *tv = Text(c);
        const std::string s = tv.string.UTF8String;
        const Dot::Target t = Dot::parse(s).targetAt(Dot::byteOffset(s, tv.selectedRange.location));
        NSString *want = IdFor([c pageSideGraph], t);
        return want && [[c pageSideGraph].highlighted isEqualToString:want];
    });
    MCGuiAsync(@"outlined in the page too", 10, ^(MCGuiDone done) {
        MCGraphvizPage *page = [MCGuiController() pageSideGraph];
        NSString *js = [NSString stringWithFormat:@"document.getElementById('%@').classList.contains('mc-hl')",
                                                  page.highlighted];
        [page.webView evaluateJavaScript:js inFrame:nil inContentWorld:WKContentWorld.pageWorld
                       completionHandler:^(id result, NSError *error) {
            (void)error;
            GCHECK([result boolValue]);
            done();
        }];
    });
    MCGuiAsync(@"a click on the edge beside the source", 10, ^(MCGuiDone done) {
        Click([MCGuiController() pageSideGraph], @"edge1", NO, done);
    });
    MCGuiWait(@"the edge's stretch selected in the source", 5, ^BOOL {
        NSRange want = SelectionFor(kSource, Dot::Target{Dot::Target::Kind::Edge, "", 0});
        return NSEqualRanges(Text(MCGuiController()).selectedRange, want);
    });
    MCGuiStep(@"the source has the keyboard", ^{
        EditorController *c = MCGuiController();
        GCHECK(c.window.firstResponder == Text(c));
        NSRange sel = Text(c).selectedRange;
        GCHECK([[Text(c).string substringWithRange:sel] isEqualToString:@"a -> b"]);
        [c toggleSidePreview:nil];
        GCHECK(![c pageSideShowing]);
        [c togglePreview:nil];
        GCHECK(c.previewMode);
    });
    MCGuiWait(@"the full picture again", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });
    MCGuiAsync(@"a plain click on the full picture does nothing", 10, ^(MCGuiDone done) {
        Click(FullPage(MCGuiController()), @"node2", NO, done);
    });
    // Negative: nothing comes back from a plain click; the next step's
    // Command-click is waited for, so a stray jump would show there too.
    MCGuiPause(0.3);
    MCGuiAsync(@"a Command-click on b", 10, ^(MCGuiDone done) {
        GCHECK(MCGuiController().previewMode);
        Click(FullPage(MCGuiController()), @"node2", YES, done);
    });
    MCGuiWait(@"the source, with b selected", 5, ^BOOL {
        EditorController *c = MCGuiController();
        NSRange want = SelectionFor(kSource, Dot::Target{Dot::Target::Kind::Node, "b", -1});
        return !c.previewMode && NSEqualRanges(Text(c).selectedRange, want);
    });

    MCGuiStep(@"graphviz.preview = false opens the source", ^{
        MCGuiSetSettings([gSettingsBefore stringByAppendingString:@"\ngraphviz.preview = false\n"]);
        MCGuiWriteFile(MCGuiProjectFile(@"h.gv"), kSource);
        EditorController *c = MCGuiController();
        GCHECK([c showFile:MCGuiProjectFile(@"h.gv")]);
        GCHECK(c.viewerKind == MCViewerGraphviz);
        GCHECK(!c.previewMode);
        GCHECK([Text(c).string isEqualToString:kSource]);
        MCGuiSetSettings(gSettingsBefore);
    });

    MCGuiStep(@"a ```dot block in Markdown is a picture; a broken one is code with dot's words", ^{
        MCGuiWriteFile(MCGuiProjectFile(@"graphs.md"),
                       [NSString stringWithFormat:@"# Graphs\n\nBefore.\n\n```dot\n%@```\n\n"
                                                  @"Between.\n\n```graphviz\ndigraph {\n  bad\n}\n```\n\nAfter.\n",
                                                  kSource]);
        GCHECK([MCGuiController() showFile:MCGuiProjectFile(@"graphs.md")]);
    });
    MCGuiWait(@"the picture, and the broken one's complaint", 15, ^BOOL {
        NSTextView *tv = Text(MCGuiController());
        if ([tv.string containsString:@"a -> b"]) return NO;
        NSRange broken = [tv.string rangeOfString:@"bad"];
        if (broken.location == NSNotFound) return NO;
        return [[tv.textStorage attribute:NSToolTipAttributeName atIndex:broken.location
                           effectiveRange:nil] length] > 0;
    });
    MCGuiStep(@"the picture at the graph's size, from its line; the complaint is dot's", ^{
        NSTextView *tv = Text(MCGuiController());
        MCMarkdownImage *pic = FirstPicture(tv);
        GCHECK(pic != nil);
        MCGuiNote(@"picture %@", NSStringFromSize(pic.picture.size));
        GCHECK(fabs(pic.picture.size.width - 62) < 2 && fabs(pic.picture.size.height - 116) < 2);
        NSRange broken = [tv.string rangeOfString:@"bad"];
        NSString *tip = broken.location == NSNotFound ? nil
            : [tv.textStorage attribute:NSToolTipAttributeName atIndex:broken.location effectiveRange:nil];
        MCGuiNote(@"the complaint: %@", tip);
        GCHECK([tip containsString:@"syntax error"]);
    });

    // Without dot: the pinned viz.js, downloaded from the page. A stand-in
    // plays it here (the real file is 1.3 MB from the web).
    static NSString *standIn, *standInHash;
    MCGuiStep(@"no dot and no viz.js: the line offers the download", ^{
        MCSetEnv("MUTIBLE_DOT", "/nonexistent/dot");
        GCHECK(MCGraphvizDrawer() == nil && MCGraphvizDrawerState() == 0);
        MCGuiWriteFile(MCGuiProjectFile(@"web.dot"), kSource);
        EditorController *c = MCGuiController();
        GCHECK([c showFile:MCGuiProjectFile(@"web.dot")]);
        MCGraphvizPage *page = FullPage(c);
        MCGuiNote(@"the line: %@", page.note);
        GCHECK([page.note containsString:@"Download Graphviz"]);
        NSTextStorage *st = page.noteView.textStorage;
        NSRange link = [st.string rangeOfString:@"Download Graphviz"];
        if (link.location != NSNotFound)
            GCHECK([[st attribute:NSLinkAttributeName atIndex:link.location effectiveRange:nil]
                       isEqual:MCGraphvizDownloadLink]);
    });
    MCGuiAsync(@"a download that does not match the checksum is refused", 20, ^(MCGuiDone done) {
        NSString *support = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory,
                                                                NSUserDomainMask, YES).firstObject;
        const BOOL safe = [support hasPrefix:MCGuiScratch()] ||
                          [support hasPrefix:[@"/private" stringByAppendingString:MCGuiScratch()]];
        GCHECK(safe);
        if (!safe) { done(); return; }
        standIn = [gDir stringByAppendingPathComponent:@"viz-global.js"];
        // kSvg as a JavaScript string (the first of a JSON array).
        NSString *svgJs = [[[NSString alloc]
            initWithData:[NSJSONSerialization dataWithJSONObject:@[kSvg] options:0 error:nil]
                encoding:NSUTF8StringEncoding] stringByAppendingString:@"[0]"];
        // Draws kSvg for any graph but a bad one, and tries to load from
        // the web first (refused: the view loads nothing).
        MCGuiWriteFile(standIn, [NSString stringWithFormat:
            @"globalThis.Viz = { async instance() {\n"
            @"  const f = document.createElement('iframe');\n"
            @"  f.src = 'https://pictures.mutible-test.invalid/frame';\n"
            @"  document.body.appendChild(f);\n"
            @"  return { render(src, opts) {\n"
            @"    if (src.includes('bad')) return {status: 'failure', output: undefined,\n"
            @"      errors: [{level: 'error', message: 'syntax error in line 2 near \\'bad\\''}]};\n"
            @"    return {status: opts.format === 'svg' ? 'success' : 'failure', output: %@, errors: []};\n"
            @"  } };\n"
            @"} };\n", svgJs]);
        standInHash = Sha256(standIn);
        MCSetEnv("MUTIBLE_VIZJS_DOWNLOAD", [NSURL fileURLWithPath:standIn].absoluteString.UTF8String);
        MCDownloadGraphviz(^(NSString *problem) {
            MCGuiNote(@"the download said: %@", problem);
            GCHECK([problem containsString:@"checksum"]);
            GCHECK(MCGraphvizJsPath() == nil && MCGraphvizDrawerState() == 2);
            done();
        });
    });
    MCGuiStep(@"the line says so, and offers another try", ^{
        MCGraphvizPage *page = FullPage(MCGuiController());
        MCGuiNote(@"the line: %@", page.note);
        GCHECK([page.note containsString:@"checksum"] && [page.note containsString:@"Try again"]);
    });
    MCGuiAsync(@"one that matches is kept; a copy not matching the pinned release is still not used", 20,
               ^(MCGuiDone done) {
        MCSetEnv("MUTIBLE_VIZJS_SHA256", standInHash.UTF8String);
        MCDownloadGraphviz(^(NSString *problem) {
            GCHECK(problem == nil);
            NSString *support = NSSearchPathForDirectoriesInDomains(NSApplicationSupportDirectory,
                                                                    NSUserDomainMask, YES).firstObject;
            NSString *kept = [support stringByAppendingPathComponent:
                [NSString stringWithFormat:@"Mutible/graphviz/viz-%s.js", Graphviz::kVizJsVersion]];
            GCHECK([[NSFileManager defaultManager] fileExistsAtPath:kept]);
            MCSetEnv("MUTIBLE_VIZJS", nullptr);
            GCHECK(MCGraphvizJsPath() == nil);   // the stand-in is not viz.js 3.32.0
            [[NSFileManager defaultManager] removeItemAtPath:kept error:nil];
            MCSetEnv("MUTIBLE_VIZJS_SHA256", nullptr);
            MCSetEnv("MUTIBLE_VIZJS_DOWNLOAD", nullptr);
            done();
        });
    });
    MCGuiStep(@"with viz.js: the graph goes to it", ^{
        MCSetEnv("MUTIBLE_VIZJS", standIn.fileSystemRepresentation);
        GCHECK(MCGraphvizDrawerState() == 3);
        MCGuiWriteFile(MCGuiProjectFile(@"web2.dot"), [kSource stringByAppendingString:@"// by viz.js\n"]);
        GCHECK([MCGuiController() showFile:MCGuiProjectFile(@"web2.dot")]);
    });
    MCGuiWait(@"viz.js's picture, matched", 30, ^BOOL {
        return Drawn(FullPage(MCGuiController()), [kSource stringByAppendingString:@"// by viz.js\n"]);
    });
    MCGuiStep(@"nothing loaded; no line", ^{
        MCGraphvizPage *page = FullPage(MCGuiController());
        GCHECK(page.note == nil);
        GCHECK(MCGraphvizWebLoadsRefused() >= 1);   // the frame it tried to open
        MCSetEnv("MUTIBLE_VIZJS", nullptr);
        MCSetEnv("MUTIBLE_DOT", nullptr);
    });

    // With Graphviz installed (a developer's Mac; CI's runner has none), a
    // real graph with a cluster and ports is drawn and every object matched.
    NSString *real = nil;
    for (NSString *p in @[@"/opt/homebrew/bin/dot", @"/usr/local/bin/dot"])
        if ([[NSFileManager defaultManager] isExecutableFileAtPath:p]) { real = p; break; }
    if (real) {
        static NSString *const kReal =
            @"digraph R {\n    subgraph cluster_k {\n        label = \"K\";\n        c [shape=box];\n    }\n"
            @"    a -> b -> c;\n    a -> c [color=red];\n}\n";
        MCGuiStep(@"a real dot draws a real graph", ^{
            MCSetEnv("MUTIBLE_DOT", real.fileSystemRepresentation);
            MCGuiWriteFile(MCGuiProjectFile(@"real.dot"), kReal);
            GCHECK([MCGuiController() showFile:MCGuiProjectFile(@"real.dot")]);
        });
        MCGuiWait(@"the real picture, every object matched", 20, ^BOOL {
            MCGraphvizPage *page = FullPage(MCGuiController());
            // A cluster, three nodes and three edges.
            return [page.drawnSource isEqualToString:kReal] && page.shown > 0 && [page matched].size() == 7;
        });
        MCGuiStep(@"a picture of it", ^{
            MCGuiSnapshot(MCGuiController().window.contentView, @"graphviz-real");
            MCSetEnv("MUTIBLE_DOT", nullptr);
        });
    }
}
