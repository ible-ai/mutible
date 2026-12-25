// GraphvizSuite.mm — `make guitest SUITES=graphviz`.
//
// graphviz: a .dot file opens as its picture (GraphvizPage.h), drawn by a
// stand-in dot (MUTIBLE_DOT) that prints a known SVG and records how it was
// run, or fails as dot does on a graph that does not parse: the picture's
// objects matched to the source, themed, and the picture from before kept
// under a line saying what is wrong and where. Beside the source
// (Control+Command+V), the caret outlines what it is in and a click on the
// picture selects its statement's name in the source; on the full page an
// Option-click does, and brings the source back. graphviz.preview =
// false opens the source. Without dot, the line offering the WebAssembly
// Graphviz, its download (one not matching the checksum refused), and a
// stand-in viz.js drawing in a WebKit view that loads nothing. A ```dot
// block in Markdown is a picture, a broken one code with dot's words. When
// a real dot is installed, a real graph with a cluster is drawn and
// matched too.
// Editing from the picture (GraphvizPage+Editing.mm), each change checked
// against the core's own plan for it and undone as one named step: a
// double-click on a label opens its field over it, as wide as its text
// (the label's, then what is typed, a line at a time; zoomed in too, its
// font the label's drawn size), two lines, Return applies; a
// double-click on the canvas adds a node, drawn with its label field open;
// a drag from a to b through the page's mouse handlers connects them (the
// rubber band and the drop target marked on the way), and a drop on the
// canvas makes a node at the edge's end; a click selects b and Delete,
// through the app's key monitor, deletes it; F2 renames a, a name in use
// refused with the field kept; the style menu's Shape, Fill Color and
// Remove Style write their attributes, the selection kept across the
// picture drawn again; beside the source the edit is the text view's own
// step, undone from the picture.
// The options (GraphvizPage+Options.mm): Layout > Engine writes layout=
// and dot is run with -K for it; Custom… opens the value field, a word
// refused and a number applied with Return, Esc cancelling; Add Invisible
// Node; Show Hidden Nodes and Edges draws the copy with the hidden shown
// (dot given class=mchidden) and leaves the file alone, the hidden node
// ringed, clicked and dragged from to connect it; Make Invisible on an
// edge; a Shift-click adding b to a's selection, both outlined, and Same
// Rank putting them in one rank=same group.
#import "Harness.h"
#import "AppSettings.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "FileViewers.h"
#import "GraphvizDraw.h"
#import "GraphvizPage.h"
#import "MarkdownImage.h"
#import <CommonCrypto/CommonDigest.h>
#include "DotEdits.h"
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

// kSvg with a third node, n1, for the picture of the graph with a node
// added.
NSString *Svg3() {
    return [kSvg stringByReplacingOccurrencesOfString:@"<g id=\"edge1\" class=\"edge\">"
                                           withString:@"<g id=\"node3\" class=\"node\">\n<title>n1</title>\n"
        @"<ellipse fill=\"none\" stroke=\"black\" cx=\"90\" cy=\"-18\" rx=\"27\" ry=\"18\"/>\n"
        @"<text text-anchor=\"middle\" x=\"90\" y=\"-12.95\" font-family=\"Times,serif\" "
        @"font-size=\"14.00\">n1</text>\n</g>\n<g id=\"edge1\" class=\"edge\">"];
}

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
// `modifier` is the event's flag held ("altKey", "shiftKey"), nil for none.
void Click(MCGraphvizPage *page, NSString *elementId, NSString *modifier, void (^done)(void)) {
    NSString *js = [NSString stringWithFormat:
        @"(() => { const g = document.getElementById('%@'); if (!g) return false;"
        @" const shape = g.querySelector('ellipse, path, polygon') || g;"
        @" shape.dispatchEvent(new MouseEvent('click', {bubbles: true%@}));"
        @" return true; })()", elementId, modifier ? [NSString stringWithFormat:@", %@: true", modifier] : @""];
    [page.webView evaluateJavaScript:js inFrame:nil inContentWorld:WKContentWorld.pageWorld
                   completionHandler:^(id result, NSError *error) {
        GCHECK([result boolValue]);
        if (error) MCGuiNote(@"the click: %@", error);
        done();
    }];
}

// A mouse event of `type` on the element's first shape (the canvas for
// nil), at its middle, as the page's own script sees one.
void Mouse(MCGraphvizPage *page, NSString *elementId, NSString *type, void (^done)(void)) {
    NSString *js = [NSString stringWithFormat:
        @"(() => { const g = %@; if (!g) return false;"
        @" const shape = %@ ? (g.querySelector('ellipse, path, polygon') || g) : g;"
        @" const r = shape.getBoundingClientRect();"
        @" shape.dispatchEvent(new MouseEvent('%@', {bubbles: true, clientX: r.left + r.width / 2,"
        @" clientY: r.top + r.height / 2, detail: 2}));"
        @" return true; })()",
        elementId ? [NSString stringWithFormat:@"document.getElementById('%@')", elementId]
                  : @"document.getElementById('mc-graph')", elementId ? @"true" : @"false", type];
    [page.webView evaluateJavaScript:js inFrame:nil inContentWorld:WKContentWorld.pageWorld
                   completionHandler:^(id result, NSError *error) {
        GCHECK([result boolValue]);
        if (error) MCGuiNote(@"the %@: %@", type, error);
        done();
    }];
}

// The box of an element's label as drawn (its text), in the page's points,
// as the label field is placed by it.
NSRect gLabelBox;
void LabelBox(MCGraphvizPage *page, NSString *elementId, void (^done)(void)) {
    NSString *js = [NSString stringWithFormat:
        @"(() => { const g = document.getElementById('%@'); const t = g && g.querySelector(':scope > text');"
        @" if (!t) return null; const r = t.getBoundingClientRect(); const v = window.visualViewport;"
        @" return [r.left, r.top, r.width, r.height, v ? v.offsetLeft : 0, v ? v.offsetTop : 0, v ? v.scale : 1]; })()",
        elementId];
    [page.webView evaluateJavaScript:js inFrame:nil inContentWorld:WKContentWorld.pageWorld
                   completionHandler:^(id result, NSError *error) {
        NSArray *r = [result isKindOfClass:NSArray.class] ? result : nil;
        GCHECK(r.count == 7);
        if (error) MCGuiNote(@"the label's box: %@", error);
        if (r.count == 7) {
            WKWebView *web = page.webView;
            double scale = [r[6] doubleValue];
            if (fabs(scale - 1) < 0.01) scale = web.magnification;
            NSRect box = NSMakeRect(([r[0] doubleValue] - [r[4] doubleValue]) * scale,
                                    ([r[1] doubleValue] - [r[5] doubleValue]) * scale,
                                    [r[2] doubleValue] * scale, [r[3] doubleValue] * scale);
            if (!web.isFlipped) box.origin.y = NSHeight(web.bounds) - NSMaxY(box);
            gLabelBox = [page convertRect:box fromView:web];
        }
        done();
    }];
}

// The widest line of the field's text, as its font draws it.
CGFloat FieldTextWidth(NSTextView *f) {
    CGFloat w = 0;
    for (NSString *line in [f.string componentsSeparatedByString:@"\n"])
        w = MAX(w, [line sizeWithAttributes:@{NSFontAttributeName: f.font}].width);
    return w;
}

// The field over a label: centred on it, about as wide as its text (the
// label's when it opens, never under a small minimum), not the page.
void CheckFieldFits(MCGraphvizPage *page, NSString *what) {
    NSTextView *f = page.field;
    const NSRect fr = f.frame, label = gLabelBox;
    const CGFloat text = FieldTextWidth(f);
    MCGuiNote(@"%@: field %@, label %@, text %.1f, page %.0f wide, zoom %.2f, font %.1f", what,
              NSStringFromRect(fr), NSStringFromRect(label), text, NSWidth(page.bounds),
              page.pageZoom, f.font.pointSize);
    GCHECK(NSWidth(fr) < NSWidth(page.bounds) / 2);
    GCHECK(NSWidth(fr) >= text + 8);
    GCHECK(NSWidth(fr) <= MAX(MAX(text, NSWidth(label)) + 40, 80));
    GCHECK(fabs(NSMidX(fr) - NSMidX(label)) < 3);
    GCHECK(fabs(NSMidY(fr) - NSMidY(label)) < NSHeight(fr) / 2 + 3);
}

// A drag from one node's middle to another's: press, two moves with the
// button held, and the release over the second, as a mouse makes them.
void Drag(MCGraphvizPage *page, NSString *from, NSString *to, void (^done)(void)) {
    NSString *js = [NSString stringWithFormat:
        @"(() => { const a = document.getElementById('%@'), b = document.getElementById('%@');"
        @" if (!a || !b) return 'missing';"
        @" const sa = a.querySelector('ellipse') || a, sb = b.querySelector('ellipse') || b;"
        @" const ra = sa.getBoundingClientRect(), rb = sb.getBoundingClientRect();"
        @" const ax = ra.left + ra.width / 2, ay = ra.top + ra.height / 2;"
        @" const bx = rb.left + rb.width / 2, by = rb.top + rb.height / 2;"
        @" const hit = document.elementFromPoint(bx, by);"
        @" if (!hit || !hit.closest || hit.closest('g.node') !== b) return 'not under the pointer: ' + (hit ? hit.tagName : 'nothing');"
        @" sa.dispatchEvent(new MouseEvent('mousedown', {bubbles: true, button: 0, buttons: 1, detail: 1, clientX: ax, clientY: ay}));"
        @" document.dispatchEvent(new MouseEvent('mousemove', {bubbles: true, buttons: 1, clientX: (ax + bx) / 2, clientY: (ay + by) / 2}));"
        @" const banded = !!document.getElementById('mc-band');"
        @" document.dispatchEvent(new MouseEvent('mousemove', {bubbles: true, buttons: 1, clientX: bx, clientY: by}));"
        @" const marked = b.classList.contains('mc-drop');"
        @" hit.dispatchEvent(new MouseEvent('mouseup', {bubbles: true, button: 0, clientX: bx, clientY: by}));"
        @" return banded && marked && !document.getElementById('mc-band') ? 'ok' : 'band ' + banded + ' marked ' + marked;"
        @" })()", from, to];
    [page.webView evaluateJavaScript:js inFrame:nil inContentWorld:WKContentWorld.pageWorld
                   completionHandler:^(id result, NSError *error) {
        MCGuiNote(@"the drag: %@ %@", result, error);
        GCHECK([result isEqual:@"ok"]);
        done();
    }];
}

// The source after a plan the core makes on it.
NSString *After(NSString *source, const Dot::Plan &plan) {
    GCHECK(plan.ok() && !plan.edits.empty());
    return @(Dot::applyEdits(source.UTF8String, plan.edits).c_str());
}

Dot::Target NodeT(const char *name) { return Dot::Target{Dot::Target::Kind::Node, name, -1}; }

NSMenuItem *MenuItem(NSMenu *menu, NSString *path) {
    NSMenuItem *it = nil;
    for (NSString *title in [path componentsSeparatedByString:@" > "]) {
        it = [menu itemWithTitle:title];
        if (!it) return nil;
        menu = it.submenu;
    }
    return it;
}

void Choose(NSMenu *menu, NSString *path) {
    NSMenuItem *it = MenuItem(menu, path);
    GCHECK(it != nil);
    if (it) [it.menu performActionForItemAtIndex:[it.menu indexOfItem:it]];
}

// The page or the source, as the menu item flips them: leaving the source
// writes the text view's text into the tab's buffer as an undo step
// (endTextSessionOfTab:), which outside an event would stay an open group
// that the picture's next edit joins, undone together.
void TogglePreview(EditorController *c) {
    MCGuiUndoGroup(Text(c).undoManager, ^{ [c togglePreview:nil]; });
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
        TogglePreview(c);
        GCHECK(!c.previewMode);
        NSTextView *tv = Text(c);
        NSRange at = [tv.string rangeOfString:@"a -> b;"];
        GCHECK(at.location != NSNotFound);
        Replace(tv, NSMakeRange(NSMaxRange(at), 0), @" bad --");
        TogglePreview(c);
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
        TogglePreview(c);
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
        Click([MCGuiController() pageSideGraph], @"edge1", nil, done);
    });
    MCGuiWait(@"the edge's stretch selected in the source", 5, ^BOOL {
        NSRange want = SelectionFor(kSource, Dot::Target{Dot::Target::Kind::Edge, "", 0});
        return NSEqualRanges(Text(MCGuiController()).selectedRange, want);
    });
    MCGuiWait(@"the edge outlined, as the source's selection is it", 5, ^BOOL {
        MCGraphvizPage *page = [MCGuiController() pageSideGraph];
        return page.selection == (Dot::Target{Dot::Target::Kind::Edge, "", 0}) &&
               [page.highlighted isEqualToString:@"edge1"];
    });
    MCGuiStep(@"the edge's text selected; the side page closed", ^{
        EditorController *c = MCGuiController();
        NSRange sel = Text(c).selectedRange;
        GCHECK([[Text(c).string substringWithRange:sel] isEqualToString:@"a -> b"]);
        [c toggleSidePreview:nil];
        GCHECK(![c pageSideShowing]);
        TogglePreview(c);
        GCHECK(c.previewMode);
    });
    MCGuiWait(@"the full picture again", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });
    MCGuiAsync(@"a plain click on the full picture does nothing", 10, ^(MCGuiDone done) {
        Click(FullPage(MCGuiController()), @"node2", nil, done);
    });
    // Negative: nothing comes back from a plain click; the next step's
    // Option-click is waited for, so a stray jump would show there too.
    MCGuiPause(0.3);
    MCGuiAsync(@"an Option-click on b", 10, ^(MCGuiDone done) {
        GCHECK(MCGuiController().previewMode);
        Click(FullPage(MCGuiController()), @"node2", @"altKey", done);
    });
    MCGuiWait(@"the source, with b selected", 5, ^BOOL {
        EditorController *c = MCGuiController();
        NSRange want = SelectionFor(kSource, Dot::Target{Dot::Target::Kind::Node, "b", -1});
        return !c.previewMode && NSEqualRanges(Text(c).selectedRange, want);
    });


    // ---- editing from the picture (GraphvizPage+Editing.mm)
    MCGuiStep(@"the full picture again, for editing", ^{
        EditorController *c = MCGuiController();
        GCHECK([Text(c).string isEqualToString:kSource]);
        TogglePreview(c);
        GCHECK(c.previewMode);
    });
    MCGuiWait(@"the picture", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });
    MCGuiAsync(@"a double-click on a's label", 10, ^(MCGuiDone done) {
        Mouse(FullPage(MCGuiController()), @"node1", @"dblclick", done);
    });
    MCGuiWait(@"its field, holding its name", 5, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return page.field && !page.fieldRenames && [page.field.string isEqualToString:@"a"];
    });
    MCGuiAsync(@"a's label as drawn", 10, ^(MCGuiDone done) {
        LabelBox(FullPage(MCGuiController()), @"node1", done);
    });
    MCGuiStep(@"the field fits the label, and grows with the text, a line at a time", ^{
        MCGraphvizPage *page = FullPage(MCGuiController());
        NSTextView *f = page.field;
        CheckFieldFits(page, @"opened");
        const CGFloat w0 = NSWidth(f.frame), h0 = NSHeight(f.frame);
        [f insertText:@"Alpha beta gamma" replacementRange:NSMakeRange(0, f.string.length)];
        CheckFieldFits(page, @"typed");
        GCHECK(NSWidth(f.frame) > w0);
        GCHECK(fabs(NSHeight(f.frame) - h0) < 1);
        [f doCommandBySelector:@selector(insertNewlineIgnoringFieldEditor:)];
        [f insertText:@"One" replacementRange:f.selectedRange];
        CheckFieldFits(page, @"two lines");
        GCHECK(NSHeight(f.frame) > h0 + f.font.pointSize * 0.8);
    });
    MCGuiStep(@"two lines typed, Return applies them", ^{
        MCGraphvizPage *page = FullPage(MCGuiController());
        NSTextView *f = page.field;
        GCHECK(f.window.firstResponder == f);
        GCHECK(f.superview == page && !NSIsEmptyRect(f.frame));
        [f insertText:@"Alpha" replacementRange:NSMakeRange(0, f.string.length)];
        [f doCommandBySelector:@selector(insertNewlineIgnoringFieldEditor:)];
        [f insertText:@"One" replacementRange:f.selectedRange];
        GCHECK([f.string isEqualToString:@"Alpha\nOne"]);
        [f doCommandBySelector:@selector(insertNewline:)];
        GCHECK(page.field == nil);
        EditorController *c = MCGuiController();
        NSString *want = After(kSource, Dot::editLabel(kSource.UTF8String, NodeT("a"), "Alpha\nOne"));
        MCGuiNote(@"after the label: %@", c.sourceText);
        GCHECK([c.sourceText isEqualToString:want]);
        GCHECK([c.sourceText containsString:@"a [label=\"Alpha\\nOne\"]"]);
        GCHECK([[c valueForKey:@"dirty"] boolValue]);
    });
    MCGuiStep(@"one undo, named, puts it back, from the picture's keyboard", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        NSUndoManager *u = page.undoManagerProvider();
        GCHECK_EQ_STR(u.undoMenuItemTitle, @"Undo Edit Label");
        GCHECK([page.webView respondsToSelector:@selector(undo:)]);
        [(id)page.webView undo:nil];
        GCHECK([c.sourceText isEqualToString:kSource]);
    });
    MCGuiWait(@"the picture of the text undone", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });

    // Zoomed in, the field fits the label as it is drawn now.
    MCGuiStep(@"the picture zoomed in", ^{
        MCGraphvizPage *page = FullPage(MCGuiController());
        [page pageZoomStep:1];
        [page pageZoomStep:1];
        [page pageZoomStep:1];
        MCGuiNote(@"zoom %.2f", page.pageZoom);
        GCHECK(page.pageZoom > 1.4);
    });
    MCGuiAsync(@"a double-click on a's label, zoomed", 10, ^(MCGuiDone done) {
        Mouse(FullPage(MCGuiController()), @"node1", @"dblclick", done);
    });
    MCGuiWait(@"its field, zoomed", 5, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return page.field && [page.field.string isEqualToString:@"a"];
    });
    MCGuiAsync(@"a's label as drawn, zoomed", 10, ^(MCGuiDone done) {
        LabelBox(FullPage(MCGuiController()), @"node1", done);
    });
    MCGuiStep(@"zoomed: the field fits the label, its text as large as the label's", ^{
        MCGraphvizPage *page = FullPage(MCGuiController());
        NSTextView *f = page.field;
        CheckFieldFits(page, @"zoomed");
        // dot's 14-point label, at CSS's 4/3 pixels a point, zoomed.
        GCHECK(fabs(f.font.pointSize - 14 * 4.0 / 3 * page.pageZoom) < 2);
        [f insertText:@"Alpha beta gamma" replacementRange:NSMakeRange(0, f.string.length)];
        CheckFieldFits(page, @"zoomed, typed");
        [page cancelField];
        GCHECK(page.field == nil);
        [page pageZoomStep:0];
        GCHECK(fabs(page.pageZoom - 1) < 0.01);
    });

    // A node added by a double-click on the canvas: the picture with it
    // drawn (the stand-in prints one with n1 now), its label field open.
    MCGuiAsync(@"a double-click on the empty canvas", 10, ^(MCGuiDone done) {
        MCGuiWriteFile([gDir stringByAppendingPathComponent:@"graph.svg"], Svg3());
        Mouse(FullPage(MCGuiController()), nil, @"dblclick", done);
    });
    MCGuiWait(@"n1 added, drawn, and its label field open", 15, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return page.field && [page.field.string isEqualToString:@"n1"] && [page matched].size() == 4;
    });
    MCGuiStep(@"the node's statement; it is selected; a label typed", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        GCHECK([c.sourceText isEqualToString:After(kSource, Dot::addNode(kSource.UTF8String))]);
        GCHECK(page.selection == NodeT("n1"));
        GCHECK_EQ_STR(page.undoManagerProvider().undoMenuItemTitle, @"Undo Add Node");
        [page.field insertText:@"New" replacementRange:NSMakeRange(0, page.field.string.length)];
        [page.field doCommandBySelector:@selector(insertNewline:)];
        GCHECK([c.sourceText containsString:@"n1 [label=New]"] || [c.sourceText containsString:@"n1 [label=\"New\"]"]);
    });
    MCGuiStep(@"undone: the label", ^{ [(id)FullPage(MCGuiController()).webView undo:nil]; });
    MCGuiStep(@"undone: the node", ^{
        EditorController *c = MCGuiController();
        [(id)FullPage(c).webView undo:nil];
        GCHECK([c.sourceText isEqualToString:kSource]);
        MCGuiWriteFile([gDir stringByAppendingPathComponent:@"graph.svg"], kSvg);
    });
    MCGuiWait(@"the first picture", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });

    // Connect: a drag from a to b through the page's own mouse handlers.
    MCGuiAsync(@"a dragged onto b", 10, ^(MCGuiDone done) {
        Drag(FullPage(MCGuiController()), @"node1", @"node2", done);
    });
    MCGuiWait(@"a second edge", 5, ^BOOL {
        return [MCGuiController().sourceText isEqualToString:After(kSource, Dot::addEdge(kSource.UTF8String, "a", "b"))];
    });
    MCGuiStep(@"the new edge selected, the step named", ^{
        MCGraphvizPage *page = FullPage(MCGuiController());
        GCHECK(page.selection == (Dot::Target{Dot::Target::Kind::Edge, "", 1}));
        GCHECK_EQ_STR(page.undoManagerProvider().undoMenuItemTitle, @"Undo Connect");
    });
    MCGuiStep(@"undone", ^{
        [(id)FullPage(MCGuiController()).webView undo:nil];
        GCHECK([MCGuiController().sourceText isEqualToString:kSource]);
    });
    MCGuiWait(@"the first picture", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });
    MCGuiStep(@"dropped on empty canvas: a new node at the edge's end, one step", ^{
        EditorController *c = MCGuiController();
        [FullPage(c) pageMessage:@{@"type": @"connect", @"from": @"node2", @"to": @"", @"cluster": @""}];
        GCHECK([c.sourceText isEqualToString:After(kSource, Dot::addNodeFrom(kSource.UTF8String, "b"))]);
        GCHECK([c.sourceText containsString:@"b -> n1"]);
        GCHECK(FullPage(c).selection == NodeT("n1"));
    });
    MCGuiStep(@"one undo takes both back", ^{
        EditorController *c = MCGuiController();
        GCHECK_EQ_STR(FullPage(c).undoManagerProvider().undoMenuItemTitle, @"Undo Connect");
        [(id)FullPage(c).webView undo:nil];
        GCHECK([c.sourceText isEqualToString:kSource]);
    });
    MCGuiWait(@"the first picture", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });

    // Delete: b clicked (selected, outlined), the keyboard in the picture,
    // Delete through the app's key monitor.
    MCGuiAsync(@"a click on b", 10, ^(MCGuiDone done) {
        Click(FullPage(MCGuiController()), @"node2", nil, done);
    });
    MCGuiWait(@"b selected and outlined", 5, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return page.selection == NodeT("b") && [page.highlighted isEqualToString:@"node2"];
    });
    MCGuiStep(@"Delete deletes it", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        [page takeKeyboard];
        GCHECK(c.window.firstResponder == page.webView);
        MCGuiSendKeyToApp(c.window, 51, 0, @"\x7f", @"\x7f");
        GCHECK([c.sourceText isEqualToString:After(kSource, Dot::deleteNode(kSource.UTF8String, "b"))]);
        GCHECK(page.selection.kind == Dot::Target::Kind::None);
    });
    MCGuiStep(@"undone, by name", ^{
        EditorController *c = MCGuiController();
        GCHECK_EQ_STR(FullPage(c).undoManagerProvider().undoMenuItemTitle, @"Undo Delete");
        [(id)FullPage(c).webView undo:nil];
        GCHECK([c.sourceText isEqualToString:kSource]);
    });
    MCGuiWait(@"the first picture", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });

    // Rename: F2 (the registry's page key) on a; a name in use refused.
    MCGuiAsync(@"a click on a", 10, ^(MCGuiDone done) {
        Click(FullPage(MCGuiController()), @"node1", nil, done);
    });
    MCGuiWait(@"a selected", 5, ^BOOL { return FullPage(MCGuiController()).selection == NodeT("a"); });
    MCGuiStep(@"F2", ^{
        EditorController *c = MCGuiController();
        [FullPage(c) takeKeyboard];
        MCGuiSendKeyToApp(c.window, 120 /* F2 */, NSEventModifierFlagFunction,
                          [NSString stringWithFormat:@"%C", (unichar)NSF2FunctionKey],
                          [NSString stringWithFormat:@"%C", (unichar)NSF2FunctionKey]);
    });
    MCGuiWait(@"the rename field", 5, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return page.field && page.fieldRenames && [page.field.string isEqualToString:@"a"];
    });
    MCGuiStep(@"b is taken: refused, the field stays", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        [page.field insertText:@"b" replacementRange:NSMakeRange(0, page.field.string.length)];
        GCHECK(![page commitField]);
        GCHECK(page.field != nil && page.fieldRenames);
        GCHECK([c.sourceText isEqualToString:kSource]);
        GCHECK(!Dot::rename(kSource.UTF8String, NodeT("a"), "b").ok());
    });
    MCGuiStep(@"a free name: every use follows, the node still selected", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        [page.field insertText:@"start" replacementRange:NSMakeRange(0, page.field.string.length)];
        [page.field doCommandBySelector:@selector(insertNewline:)];
        GCHECK(page.field == nil);
        GCHECK([c.sourceText isEqualToString:After(kSource, Dot::rename(kSource.UTF8String, NodeT("a"), "start"))]);
        GCHECK(page.selection == NodeT("start"));
    });
    MCGuiStep(@"undone, by name", ^{
        EditorController *c = MCGuiController();
        GCHECK_EQ_STR(FullPage(c).undoManagerProvider().undoMenuItemTitle, @"Undo Rename");
        [(id)FullPage(c).webView undo:nil];
        GCHECK([c.sourceText isEqualToString:kSource]);
    });
    MCGuiWait(@"the first picture", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });

    // The style menu: a's Shape > box, its Fill Color, and the selection
    // kept on a across the picture drawn again.
    static NSUInteger shownBefore;
    MCGuiStep(@"Shape > box from a's menu", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        [page highlightTarget:NodeT("a")];
        NSMenu *menu = [page menuForTarget:NodeT("a")];
        for (NSString *title in @[@"Edit Label", @"Rename…", @"Shape", @"Color", @"Fill Color", @"Style",
                                  @"Remove Style", @"Delete", @"Show in Source"])
            GCHECK([menu itemWithTitle:title] != nil);
        GCHECK(![menu itemWithTitle:@"Remove Style"].enabled);   // nothing styled yet
        GCHECK([MenuItem([page menuForTarget:Dot::Target{Dot::Target::Kind::Edge, "", 0}], @"Arrowhead > vee") isKindOfClass:NSMenuItem.class]);
        GCHECK(MenuItem([page menuForTarget:Dot::Target{Dot::Target::Kind::Graph, "", -1}], @"Layout > Direction (rankdir) > Left to Right") != nil);
        shownBefore = page.shown;
        Choose(menu, @"Shape > box");
        GCHECK([c.sourceText isEqualToString:After(kSource, Dot::setAttribute(kSource.UTF8String, NodeT("a"), "shape", "box"))]);
    });
    MCGuiWait(@"drawn again, a still outlined", 15, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return page.shown > shownBefore && [page.drawnSource isEqualToString:MCGuiController().sourceText] &&
               [page.highlighted isEqualToString:@"node1"];
    });
    MCGuiStep(@"its menu shows the shape; Fill Color > lightblue fills it", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        GCHECK_EQ_STR(page.undoManagerProvider().undoMenuItemTitle, @"Undo Style");
        NSMenu *menu = [page menuForTarget:NodeT("a")];
        GCHECK(MenuItem(menu, @"Shape > box").state == NSControlStateValueOn);
        GCHECK(MenuItem(menu, @"Remove Style").enabled);
        NSString *before = c.sourceText;
        Choose(menu, @"Fill Color > lightblue");
        GCHECK([c.sourceText isEqualToString:After(before, Dot::setFillColor(before.UTF8String, NodeT("a"), "lightblue"))]);
        GCHECK([c.sourceText containsString:@"fillcolor=lightblue"] && [c.sourceText containsString:@"style=filled"]);
    });
    // The page refuses an edit while the picture is being drawn again from
    // the text ("try once more when it is"): on CI's slower Mac, Remove
    // Style came before Fill Color's drawing and changed nothing
    // (2026-12-24).
    MCGuiWait(@"drawn again with the fill", 15, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return [page.drawnSource isEqualToString:MCGuiController().sourceText];
    });
    MCGuiStep(@"Remove Style takes them away", ^{
        EditorController *c = MCGuiController();
        Choose([FullPage(c) menuForTarget:NodeT("a")], @"Remove Style");
        MCGuiNote(@"after Remove Style: %@", c.sourceText);
        GCHECK(![c.sourceText containsString:@"shape"] && ![c.sourceText containsString:@"fill"]);
    });
    MCGuiStep(@"undone, three steps", ^{ [(id)FullPage(MCGuiController()).webView undo:nil]; });
    MCGuiStep(@"undone, two", ^{ [(id)FullPage(MCGuiController()).webView undo:nil]; });
    MCGuiStep(@"undone, one", ^{
        [(id)FullPage(MCGuiController()).webView undo:nil];
        if (![MCGuiController().sourceText isEqualToString:kSource])
            MCGuiNote(@"after three undos: %@ (undo: %@)", MCGuiController().sourceText,
                      FullPage(MCGuiController()).undoManagerProvider().undoMenuItemTitle);
        GCHECK([MCGuiController().sourceText isEqualToString:kSource]);
    });

    // Beside the source: the edit is the text view's own step.
    MCGuiStep(@"the picture beside the source", ^{
        EditorController *c = MCGuiController();
        TogglePreview(c);
        GCHECK(!c.previewMode);
        [c toggleSidePreview:nil];
        GCHECK([c pageSideShowsGraph]);
    });
    MCGuiWait(@"drawn beside it", 15, ^BOOL { return Drawn([MCGuiController() pageSideGraph], kSource); });
    MCGuiAsync(@"a double-click on b beside the source", 10, ^(MCGuiDone done) {
        Mouse([MCGuiController() pageSideGraph], @"node2", @"dblclick", done);
    });
    MCGuiWait(@"b's field", 5, ^BOOL {
        MCGraphvizPage *page = [MCGuiController() pageSideGraph];
        return page.field && [page.field.string isEqualToString:@"b"];
    });
    MCGuiStep(@"applied in the text view, b selected there", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = [c pageSideGraph];
        [page.field insertText:@"Bee" replacementRange:NSMakeRange(0, page.field.string.length)];
        [page.field doCommandBySelector:@selector(insertNewline:)];
        NSString *want = After(kSource, Dot::editLabel(kSource.UTF8String, NodeT("b"), "Bee"));
        GCHECK([Text(c).string isEqualToString:want]);
        GCHECK(NSEqualRanges(Text(c).selectedRange, SelectionFor(want, NodeT("b"))));
    });
    MCGuiStep(@"Command+Z from the picture undoes it in the text", ^{
        EditorController *c = MCGuiController();
        GCHECK_EQ_STR(Text(c).undoManager.undoMenuItemTitle, @"Undo Edit Label");
        [(id)[c pageSideGraph].webView undo:nil];
        GCHECK([Text(c).string isEqualToString:kSource]);
        [c toggleSidePreview:nil];
        GCHECK(![c pageSideShowing]);
    });

    // ---- the options, hidden nodes and ranks (GraphvizPage+Options.mm)
    MCGuiStep(@"the full picture, for the options", ^{
        EditorController *c = MCGuiController();
        GCHECK([Text(c).string isEqualToString:kSource]);
        TogglePreview(c);
        GCHECK(c.previewMode);
    });
    MCGuiWait(@"drawn", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });
    static NSUInteger runsBefore;
    MCGuiStep(@"Layout > Engine > Circular writes layout=circo", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        NSMenu *menu = [page menuForTarget:Dot::Target{Dot::Target::Kind::Graph, "", -1}];
        for (NSString *path in @[@"Layout > Edges (splines) > Right Angles (ortho)", @"Layout > Pack > On",
                                 @"Layout > Pack Mode (packmode) > By Cluster (clust)",
                                 @"Layout > Merge Parallel Edges (concentrate)", @"Layout > Node Spacing (nodesep) > Custom…",
                                 @"Layout > Overlap > Scale Apart (scale)", @"Add Invisible Node",
                                 @"Show Hidden Nodes and Edges"])
            GCHECK(MenuItem(menu, path) != nil);
        GCHECK(!MenuItem(menu, @"Layout > Node Spacing (nodesep) > Default").enabled);   // not set
        runsBefore = [[NSString stringWithContentsOfFile:gLog encoding:NSUTF8StringEncoding error:nil]
                          componentsSeparatedByString:@"\n"].count;
        Choose(menu, @"Layout > Engine (layout) > Circular (circo)");
        Dot::Target g{Dot::Target::Kind::Graph, "", -1};
        GCHECK([c.sourceText isEqualToString:After(kSource, Dot::setOption(kSource.UTF8String, {g}, "layout", "circo"))]);
        GCHECK([c.sourceText containsString:@"layout=circo"]);
        GCHECK_EQ_STR(page.undoManagerProvider().undoMenuItemTitle, @"Undo Engine");
    });
    MCGuiWait(@"drawn by dot -Kcirco", 15, ^BOOL {
        NSString *runs = [NSString stringWithContentsOfFile:gLog encoding:NSUTF8StringEncoding error:nil];
        NSArray *lines = [runs componentsSeparatedByString:@"\n"];
        return lines.count > runsBefore && [runs containsString:@"-Tsvg -Kcirco"] &&
               [FullPage(MCGuiController()).drawnSource isEqualToString:MCGuiController().sourceText];
    });
    MCGuiStep(@"its menu shows it; Custom… opens the value field", ^{
        MCGraphvizPage *page = FullPage(MCGuiController());
        NSMenu *menu = [page menuForTarget:Dot::Target{Dot::Target::Kind::Graph, "", -1}];
        GCHECK(MenuItem(menu, @"Layout > Engine (layout) > Circular (circo)").state == NSControlStateValueOn);
        GCHECK(MenuItem(menu, @"Layout > Engine (layout) > Default").enabled);
        Choose(menu, @"Layout > Node Spacing (nodesep) > Custom…");
        GCHECK(page.valueField != nil);
        GCHECK(page.valueField.currentEditor != nil);   // it has the keyboard
        GCHECK(page.valueField.superview.superview == page);
    });
    MCGuiStep(@"a word is refused, the field kept; a number and Return apply it", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        NSString *before = c.sourceText;
        page.valueField.stringValue = @"wide";
        GCHECK(![page commitValueField]);
        GCHECK(page.valueField != nil && [c.sourceText isEqualToString:before]);
        page.valueField.stringValue = @"0.8";
        NSText *editor = page.valueField.currentEditor;
        GCHECK(editor != nil);
        [editor doCommandBySelector:@selector(insertNewline:)];
        GCHECK(page.valueField == nil);
        Dot::Target g{Dot::Target::Kind::Graph, "", -1};
        GCHECK([c.sourceText isEqualToString:After(before, Dot::setOption(before.UTF8String, {g}, "nodesep", "0.8"))]);
        GCHECK_EQ_STR(page.undoManagerProvider().undoMenuItemTitle, @"Undo Node Spacing");
        GCHECK(c.window.firstResponder == page.webView);   // the keyboard back in the picture
    });
    MCGuiStep(@"Esc cancels the field", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        NSString *before = c.sourceText;
        Dot::Target g{Dot::Target::Kind::Graph, "", -1};
        const std::vector<Dot::Target> graphOnly = {g};
        [page openValueFieldFor:@"ranksep" on:graphOnly at:NSMakePoint(40, 40)];
        GCHECK(page.valueField != nil);
        page.valueField.stringValue = @"3";
        [page.valueField.currentEditor doCommandBySelector:@selector(cancelOperation:)];
        GCHECK(page.valueField == nil && [c.sourceText isEqualToString:before]);
    });
    MCGuiStep(@"undone: the spacing", ^{ [(id)FullPage(MCGuiController()).webView undo:nil]; });
    MCGuiStep(@"undone: the engine", ^{
        [(id)FullPage(MCGuiController()).webView undo:nil];
        GCHECK([MCGuiController().sourceText isEqualToString:kSource]);
    });
    MCGuiWait(@"the first picture", 15, ^BOOL { return Drawn(FullPage(MCGuiController()), kSource); });

    // An invisible node; then Show Hidden draws it (the stand-in prints it
    // ghosted, as dot does for the copy) and the file stays as it was.
    static NSString *withHidden;
    MCGuiStep(@"Add Invisible Node", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        GCHECK(!MCGraphvizShowsHidden());
        Choose([page menuForTarget:Dot::Target{Dot::Target::Kind::Graph, "", -1}], @"Add Invisible Node");
        withHidden = After(kSource, Dot::addInvisibleNode(kSource.UTF8String));
        GCHECK([c.sourceText isEqualToString:withHidden]);
        GCHECK([c.sourceText containsString:@"hidden1 [style=invis, shape=point, width=0, height=0, label=\"\"]"]);
        GCHECK(page.selection == NodeT("hidden1"));
        GCHECK_EQ_STR(page.undoManagerProvider().undoMenuItemTitle, @"Undo Add Invisible Node");
    });
    MCGuiWait(@"drawn without it", 15, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return [page.drawnSource isEqualToString:withHidden] && [page.drawnInput isEqualToString:withHidden];
    });
    MCGuiStep(@"View > Show Hidden Nodes and Edges", ^{
        MCGuiWriteFile([gDir stringByAppendingPathComponent:@"graph.svg"],
            [kSvg stringByReplacingOccurrencesOfString:@"<g id=\"edge1\" class=\"edge\">"
                                            withString:@"<g id=\"node3\" class=\"node mchidden\">\n<title>hidden1</title>\n"
                @"<ellipse fill=\"black\" stroke=\"black\" stroke-dasharray=\"5,2\" cx=\"90\" cy=\"-54\" rx=\"0.36\" ry=\"0.36\"/>\n"
                @"</g>\n<g id=\"edge1\" class=\"edge\">"]);
        EditorController *c = MCGuiController();
        NSMenuItem *item = [[NSMenuItem alloc] initWithTitle:@"Show Hidden Nodes and Edges"
                                                      action:@selector(toggleGraphvizHidden:) keyEquivalent:@""];
        GCHECK([c validateMenuItem:item] && item.state == NSControlStateValueOff);
        [c toggleGraphvizHidden:nil];
        GCHECK(MCGraphvizShowsHidden());
        GCHECK([c validateMenuItem:item] && item.state == NSControlStateValueOn);
    });
    MCGuiWait(@"the copy drawn, the file as it was", 15, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return [page.drawnInput containsString:@"class=mchidden"] && [page.drawnSource isEqualToString:withHidden] &&
               IdFor(page, NodeT("hidden1")) != nil;
    });
    MCGuiAsync(@"the hidden node ghosted and ringed; the text unchanged", 10, ^(MCGuiDone done) {
        EditorController *c = MCGuiController();
        GCHECK([c.sourceText isEqualToString:withHidden] && ![c.sourceText containsString:@"mchidden"]);
        GCHECK([FullPage(c).drawnInput isEqualToString:@(Dot::withHiddenShown(withHidden.UTF8String).c_str())]);
        [FullPage(c).webView evaluateJavaScript:
            @"[document.getElementById('node3').classList.contains('mchidden'),"
            @" !!document.querySelector('#node3 circle.mc-ring'), getComputedStyle(document.getElementById('node3')).opacity]"
                                       inFrame:nil inContentWorld:WKContentWorld.pageWorld
                             completionHandler:^(id result, NSError *error) {
            MCGuiNote(@"the hidden node: %@ %@", result, error);
            NSArray *r = result;
            GCHECK([r isKindOfClass:NSArray.class] && r.count == 3 && [r[0] boolValue] && [r[1] boolValue] &&
                   [r[2] doubleValue] < 1);
            done();
        }];
    });
    MCGuiAsync(@"a click on it", 10, ^(MCGuiDone done) {
        Click(FullPage(MCGuiController()), @"node3", nil, done);
    });
    MCGuiWait(@"it is selected and outlined", 5, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return page.selection == NodeT("hidden1") && [page.highlighted isEqualToString:@"node3"];
    });
    MCGuiAsync(@"dragged from it onto b", 10, ^(MCGuiDone done) {
        Drag(FullPage(MCGuiController()), @"node3", @"node2", done);
    });
    MCGuiWait(@"hidden1 -> b", 5, ^BOOL {
        return [MCGuiController().sourceText isEqualToString:After(withHidden, Dot::addEdge(withHidden.UTF8String, "hidden1", "b"))];
    });
    MCGuiStep(@"undone: the edge", ^{
        EditorController *c = MCGuiController();
        GCHECK_EQ_STR(FullPage(c).undoManagerProvider().undoMenuItemTitle, @"Undo Connect");
        [(id)FullPage(c).webView undo:nil];
        GCHECK([c.sourceText isEqualToString:withHidden]);
    });
    MCGuiWait(@"drawn again", 15, ^BOOL {
        return [FullPage(MCGuiController()).drawnSource isEqualToString:withHidden];
    });
    // Make Invisible on the edge, from its menu.
    MCGuiStep(@"Make Invisible on a -> b", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        Dot::Target e{Dot::Target::Kind::Edge, "", 0};
        NSMenu *menu = [page menuForTarget:e];
        for (NSString *path in @[@"Edge Options > Doesn't Affect Ranking (constraint)", @"Edge Options > Weight > 5",
                                 @"Edge Options > Head Port (headport) > South (s)",
                                 @"Edge Options > Head Label (headlabel)…", @"Edge Options > Arrows (dir) > Both"])
            GCHECK(MenuItem(menu, path) != nil);
        Choose(menu, @"Make Invisible");
        GCHECK([c.sourceText isEqualToString:After(withHidden, Dot::setInvisible(withHidden.UTF8String, {e}, true))]);
        GCHECK([c.sourceText containsString:@"a -> b [style=invis]"]);
        GCHECK_EQ_STR(page.undoManagerProvider().undoMenuItemTitle, @"Undo Make Invisible");
    });
    MCGuiWait(@"drawn, the edge drawn as hidden", 15, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return [page.drawnSource isEqualToString:MCGuiController().sourceText] &&
               [page.drawnInput containsString:@"a -> b [style=dashed class=mchidden]"];
    });
    MCGuiStep(@"its menu says Make Visible; undone", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        GCHECK(MenuItem([page menuForTarget:Dot::Target{Dot::Target::Kind::Edge, "", 0}], @"Make Visible") != nil);
        GCHECK(MenuItem([page menuForTarget:Dot::Target{Dot::Target::Kind::Edge, "", 0}], @"Make Invisible") == nil);
        [(id)page.webView undo:nil];
        GCHECK([c.sourceText isEqualToString:withHidden]);
    });
    MCGuiWait(@"drawn again", 15, ^BOOL {
        return [FullPage(MCGuiController()).drawnSource isEqualToString:withHidden];
    });
    // Same Rank: a clicked, b Shift-clicked, both outlined.
    MCGuiAsync(@"a click on a", 10, ^(MCGuiDone done) {
        Click(FullPage(MCGuiController()), @"node1", nil, done);
    });
    MCGuiWait(@"a selected", 5, ^BOOL { return FullPage(MCGuiController()).selection == NodeT("a"); });
    MCGuiAsync(@"a Shift-click on b", 10, ^(MCGuiDone done) {
        Click(FullPage(MCGuiController()), @"node2", @"shiftKey", done);
    });
    MCGuiWait(@"a and b selected", 5, ^BOOL {
        return FullPage(MCGuiController()).selectedTargets.size() == 2;
    });
    MCGuiAsync(@"both outlined", 10, ^(MCGuiDone done) {
        MCGraphvizPage *page = FullPage(MCGuiController());
        GCHECK(page.selectedTargets[0] == NodeT("a") && page.selectedTargets[1] == NodeT("b"));
        [page.webView evaluateJavaScript:@"document.querySelectorAll('#mc-graph .mc-hl').length"
                                 inFrame:nil inContentWorld:WKContentWorld.pageWorld
                       completionHandler:^(id result, NSError *error) {
            MCGuiNote(@"outlined: %@ %@", result, error);
            GCHECK([result intValue] == 2);
            done();
        }];
    });
    MCGuiStep(@"Same Rank from b's menu", ^{
        EditorController *c = MCGuiController();
        MCGraphvizPage *page = FullPage(c);
        NSMenu *menu = [page menuForTarget:NodeT("b")];
        GCHECK(MenuItem(menu, @"Same Rank").enabled);
        GCHECK(!MenuItem(menu, @"Remove from Same Rank").enabled);
        GCHECK(MenuItem(menu, @"Node Options > Group > New Group…") != nil);
        GCHECK(MenuItem(menu, @"Rank > Top Rank (min)") != nil);
        Choose(menu, @"Same Rank");
        GCHECK([c.sourceText isEqualToString:After(withHidden, Dot::setRank(withHidden.UTF8String, {"a", "b"}, "same"))]);
        GCHECK([c.sourceText containsString:@"{rank=same; a; b}"]);
        GCHECK_EQ_STR(page.undoManagerProvider().undoMenuItemTitle, @"Undo Same Rank");
        GCHECK(page.selectedTargets.size() == 2);   // kept
    });
    MCGuiStep(@"undone: the rank", ^{
        EditorController *c = MCGuiController();
        [(id)FullPage(c).webView undo:nil];
        GCHECK([c.sourceText isEqualToString:withHidden]);
    });
    MCGuiStep(@"undone: the hidden node; Show Hidden off again", ^{
        EditorController *c = MCGuiController();
        [(id)FullPage(c).webView undo:nil];
        GCHECK([c.sourceText isEqualToString:kSource]);
        [c toggleGraphvizHidden:nil];
        GCHECK(!MCGraphvizShowsHidden());
        MCGuiWriteFile([gDir stringByAppendingPathComponent:@"graph.svg"], kSvg);
    });
    MCGuiWait(@"the first picture, as drawn without the hidden", 15, ^BOOL {
        MCGraphvizPage *page = FullPage(MCGuiController());
        return Drawn(page, kSource) && [page.drawnInput isEqualToString:kSource];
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
