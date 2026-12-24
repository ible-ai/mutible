// EditorController+Graphviz.mm — EditorController: a Graphviz graph (.dot or
// .gv) and its picture. The picture is a viewer over the tab's text
// (MCViewerGraphviz, GraphvizPage.h), or beside the source
// (EditorController+PageSide.mm); this category goes between the picture
// and the source: a click on the picture selects the name of what was
// clicked in the source, and the caret's place says what the picture
// outlines. The DOT model and its lookups are the core's (DotGraph.h).
#import "EditorController+Private.h"
#import "EditorTab.h"
#import "FileViewers.h"
#import "GraphvizDraw.h"
#include "DotGraph.h"
#include <string>

@implementation EditorController (Graphviz)

// graphviz.preview: whether a graph opens as its picture.
- (BOOL)graphvizOpensAsPicture {
    return [AppSettings shared].settings.graphvizPreview();
}

// What the caret is in (a node's name, an edge, a cluster's statement), by
// the buffer as it is now.
- (Dot::Target)graphvizTargetAtCaret {
    NSTextView *tv = self.textView;
    if (!tv.editable) return Dot::Target();
    const std::string src = tv.string.UTF8String ?: "";
    const Dot::Graph g = Dot::parse(src);
    return g.targetAt(Dot::byteOffset(src, tv.selectedRange.location));
}

// A click on the picture: the source, with the name of what was clicked
// selected (a node's first declaration, else its first mention; an edge's
// ends; a cluster's name), in view and with the keyboard. From the full
// picture the source comes back first.
- (void)graphvizShowInSource:(Dot::Target)target {
    if (target.kind == Dot::Target::Kind::None || self.viewerKind != MCViewerGraphviz) return;
    if (self.previewMode) [self togglePreview:nil];
    NSTextView *tv = self.textView;
    if (!tv.editable) return;
    NSString *text = tv.string ?: @"";
    const std::string src = text.UTF8String ?: "";
    const Dot::Graph g = Dot::parse(src);
    const Dot::Range r = g.selectionFor(target);
    if (r.end < r.begin || r.end > src.size() || (r.empty() && target.kind != Dot::Target::Kind::Graph)) {
        NSBeep();
        return;
    }
    const size_t a = Dot::utf16Offset(src, r.begin), b = Dot::utf16Offset(src, r.end);
    if (b > text.length) return;
    const NSRange sel = NSMakeRange(a, b - a);
    [self.window makeFirstResponder:tv];
    tv.selectedRange = sel;
    [tv scrollRangeToVisible:sel];
    [tv showFindIndicatorForRange:sel];
}

// "Download Graphviz" above a Markdown page's first ```dot block: viz.js is
// fetched and checked, and the page on show is built again, saying so
// meanwhile and drawing its graphs once it is there.
- (void)downloadGraphvizForPreview {
    if (MCGraphvizDownloading()) return;
    __weak EditorController *weakSelf = self;
    MCDownloadGraphviz(^(NSString *problem) {
        (void)problem;   // the line above the graph says it (MCGraphvizDownloadProblem)
        [weakSelf renderShownMarkdownKeepingPlace];
    });
    [self renderShownMarkdownKeepingPlace];   // "Downloading..."
}

@end
