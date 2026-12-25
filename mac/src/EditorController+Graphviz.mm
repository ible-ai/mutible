// EditorController+Graphviz.mm — EditorController: a Graphviz graph (.dot or
// .gv) and its picture. The picture is a viewer over the tab's text
// (MCViewerGraphviz, GraphvizPage.h), or beside the source
// (EditorController+PageSide.mm); this category goes between the picture
// and the source: a click on the picture selects the name of what was
// clicked in the source, the caret's place says what the picture
// outlines, and an edit made on the picture (GraphvizPage+Editing.mm) goes
// into the tab's text as one undo step: through the text view's
// replaceRanges:withStrings:actionName: beside the source, as typing does,
// and as a viewer's edit (setViewerText:, a CSV cell's path) on the full
// picture. The DOT model and its lookups are the core's (DotGraph.h).
#import "EditorController+Private.h"
#import "EditorTab.h"
#import "FileViewers.h"
#import "GraphvizDraw.h"
#import "GraphvizPage.h"
#import "Lsp.h"   // CodeTextView replaceRanges:withStrings:actionName:
#include "DotGraph.h"
#include <string>

@implementation EditorController (Graphviz)

// graphviz.preview: whether a graph opens as its picture.
- (BOOL)graphvizOpensAsPicture {
    return [AppSettings shared].settings.graphvizPreview();
}

// What the caret is in (a node's name, an edge, a cluster's statement), by
// the buffer as it is now. An edge's whole stretch selected (as a click on
// it selects it) is that edge, not the node its first end names.
- (Dot::Target)graphvizTargetAtCaret {
    NSTextView *tv = self.textView;
    if (!tv.editable) return Dot::Target();
    const std::string src = tv.string.UTF8String ?: "";
    const Dot::Graph g = Dot::parse(src);
    const NSRange sel = tv.selectedRange;
    if (sel.length > 0) {
        const size_t a = Dot::byteOffset(src, sel.location), b = Dot::byteOffset(src, NSMaxRange(sel));
        for (size_t i = 0; i < g.edges.size(); i++) {
            Dot::Target e;
            e.kind = Dot::Target::Kind::Edge;
            e.edge = (int)i;
            const Dot::Range r = g.selectionFor(e);
            if (r.begin == a && r.end == b) return e;
        }
    }
    return g.targetAt(Dot::byteOffset(src, sel.location));
}

// The source's UTF-16 range to select for a target, NSNotFound when there
// is none.
- (NSRange)graphvizRangeOf:(Dot::Target)target inText:(NSString *)text {
    const std::string src = text.UTF8String ?: "";
    const Dot::Range r = Dot::parse(src).selectionFor(target);
    if (r.end < r.begin || r.end > src.size() || (r.empty() && target.kind != Dot::Target::Kind::Graph))
        return NSMakeRange(NSNotFound, 0);
    const size_t a = Dot::utf16Offset(src, r.begin), b = Dot::utf16Offset(src, r.end);
    if (b > text.length) return NSMakeRange(NSNotFound, 0);
    return NSMakeRange(a, b - a);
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
    const NSRange sel = [self graphvizRangeOf:target inText:tv.string ?: @""];
    if (sel.location == NSNotFound) {
        NSBeep();
        return;
    }
    [self.window makeFirstResponder:tv];
    tv.selectedRange = sel;
    [tv scrollRangeToVisible:sel];
    [tv showFindIndicatorForRange:sel];
}

// A click on the picture beside the source: what was clicked selected in
// the source too, in view, the picture keeping the keyboard (its Delete,
// F2 and Return act on it). Nothing on the full picture.
- (void)graphvizRevealInSource:(Dot::Target)target {
    if (target.kind == Dot::Target::Kind::None || ![self pageSideShowsGraph]) return;
    NSTextView *tv = self.textView;
    if (!tv.editable) return;
    const NSRange sel = [self graphvizRangeOf:target inText:tv.string ?: @""];
    if (sel.location == NSNotFound) return;
    tv.selectedRange = sel;
    [tv scrollRangeToVisible:sel];
}

// ------------------------------------------------- editing from the picture
// The picture (the full one, or the one beside the source) edits this
// tab's text.
- (void)graphvizWirePage:(MCGraphvizPage *)page {
    __weak EditorController *weakSelf = self;
    page.currentSource = ^NSString * { return [weakSelf graphvizBufferText]; };
    page.onEdit = ^BOOL(NSArray<NSValue *> *ranges, NSArray<NSString *> *strings, NSString *source,
                        NSString *name) {
        return [weakSelf graphvizApplyRanges:ranges strings:strings source:source actionName:name];
    };
    page.onSelect = ^(Dot::Target target) { [weakSelf graphvizRevealInSource:target]; };
    page.onNote = ^(NSString *text) { [weakSelf showStatusNote:text]; };
    page.undoManagerProvider = ^NSUndoManager * {
        EditorController *me = weakSelf;
        return me ? me->_activeTab.undoManager : nil;
    };
}

// The graph's text as it is now: the text view's while it shows the
// source (the page beside it), else the tab's buffer.
- (NSString *)graphvizBufferText {
    if (self.viewerKind != MCViewerGraphviz) return nil;
    if (!self.previewMode && self.textView.editable && !_activeTab.showingMessage) return self.textView.string;
    return self.sourceText;
}

// One edit from the picture, as one undo step named `name`. A drag or a
// click arrives as the page's script message, outside any event: the group
// NSUndoManager opens by event would then stay open, and the user's next
// edit join it, undone together (MCUndoStepOfItsOwn).
- (BOOL)graphvizApplyRanges:(NSArray<NSValue *> *)ranges strings:(NSArray<NSString *> *)strings
                     source:(NSString *)source actionName:(NSString *)name {
    if (self.viewerKind != MCViewerGraphviz) return NO;
    CodeTextView *tv = self.textView;
    if (!self.previewMode && tv.editable && !_activeTab.showingMessage) {
        return MCUndoStepOfItsOwn(tv.undoManager, ^BOOL {
            if (![tv replaceRanges:ranges withStrings:strings actionName:name]) return NO;
            [tv.undoManager setActionName:name];   // the event's group too, which the menu names
            if (![tv.string isEqualToString:source]) NSLog(@"graphviz: the edit left other text than planned");
            return YES;
        });
    }
    if (!self.previewMode) return NO;
    return MCUndoStepOfItsOwn(_activeTab.undoManager, ^BOOL {
        [self setViewerText:source actionName:name reshow:NO];
        return YES;
    });
}

// The picture on show for this tab: the full one, or the one beside the
// source.
- (MCGraphvizPage *)graphvizPageOnShow {
    if (self.viewerKind != MCViewerGraphviz) return nil;
    if (self.previewMode) {
        MCGraphvizPage *page = self.viewers.graph;
        return page && !page.hidden ? page : nil;
    }
    return [self pageSideGraph];
}

// Edit > Graphviz from elsewhere in the window (the source beside the
// picture, the palette): the picture on show acts. While the picture or
// its field has the keyboard it answers these itself.
- (void)graphvizAddNode:(id)sender {
    MCGraphvizPage *page = [self graphvizPageOnShow];
    if (page) [page graphvizAddNode:sender];
    else NSBeep();
}
- (void)graphvizEditLabel:(id)sender {
    MCGraphvizPage *page = [self graphvizPageOnShow];
    if (page) [page graphvizEditLabel:sender];
    else NSBeep();
}
- (void)graphvizRename:(id)sender {
    MCGraphvizPage *page = [self graphvizPageOnShow];
    if (page) [page graphvizRename:sender];
    else NSBeep();
}
- (void)graphvizDelete:(id)sender {
    MCGraphvizPage *page = [self graphvizPageOnShow];
    if (page) [page graphvizDelete:sender];
    else NSBeep();
}
- (void)graphvizShowSelectionInSource:(id)sender {
    MCGraphvizPage *page = [self graphvizPageOnShow];
    if (page) [page graphvizShowSelectionInSource:sender];
    else NSBeep();
}

- (void)graphvizAddInvisibleNode:(id)sender {
    MCGraphvizPage *page = [self graphvizPageOnShow];
    if (page) [page graphvizAddInvisibleNode:sender];
    else NSBeep();
}
- (void)graphvizToggleInvisible:(id)sender {
    MCGraphvizPage *page = [self graphvizPageOnShow];
    if (page) [page graphvizToggleInvisible:sender];
    else NSBeep();
}
- (void)graphvizSameRank:(id)sender {
    MCGraphvizPage *page = [self graphvizPageOnShow];
    if (page) [page graphvizSameRank:sender];
    else NSBeep();
}
- (void)graphvizRemoveFromRank:(id)sender {
    MCGraphvizPage *page = [self graphvizPageOnShow];
    if (page) [page graphvizRemoveFromRank:sender];
    else NSBeep();
}

// View > Show Hidden Nodes and Edges: every window's pictures, until the
// app quits (graphviz.show-hidden is the default).
- (void)toggleGraphvizHidden:(id)sender {
    (void)sender;
    MCGraphvizToggleShowHidden();
    [self showStatusNote:MCGraphvizShowsHidden() ? @"Hidden nodes and edges show, ghosted"
                                                 : @"Hidden nodes and edges are hidden"];
}

- (BOOL)validateGraphvizItem:(NSMenuItem *)item enabled:(BOOL *)enabled {
    const SEL a = item.action;
    if (a == @selector(toggleGraphvizHidden:)) {
        item.state = MCGraphvizShowsHidden() ? NSControlStateValueOn : NSControlStateValueOff;
        *enabled = YES;
        return YES;
    }
    if (a != @selector(graphvizAddNode:) && a != @selector(graphvizEditLabel:) && a != @selector(graphvizRename:) &&
        a != @selector(graphvizDelete:) && a != @selector(graphvizShowSelectionInSource:) &&
        a != @selector(graphvizAddInvisibleNode:) && a != @selector(graphvizToggleInvisible:) &&
        a != @selector(graphvizSameRank:) && a != @selector(graphvizRemoveFromRank:))
        return NO;
    MCGraphvizPage *page = [self graphvizPageOnShow];
    *enabled = page && [(id)page validateMenuItem:item];
    return YES;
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
