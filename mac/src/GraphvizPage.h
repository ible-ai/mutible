// GraphvizPage.h — a Graphviz graph (.dot or .gv) shown as its picture: the
// viewer over the tab's text that FileViewers makes for MCViewerGraphviz
// (Shift+Cmd+V flips to the source and back), and the page beside the
// source (Control+Command+V, EditorController+PageSide.mm).
//
// The picture is the SVG GraphvizDraw.h draws from the buffer, shown in a
// web view that loads nothing (a non-persistent data store, a content rule
// list blocking every load, a navigation delegate refusing every
// navigation but its own empty page, and a page whose content security
// policy runs no script of its own: this page's script is a user script in
// a world of its own). The SVG keeps Graphviz's structure (a <g> of class
// node, edge or cluster around each object, its <title> the object's name),
// which is how a click and the caret are matched to the source (Dot::match,
// DotGraph.h), and which the editing from the picture builds on.
//
// On a dark theme what Graphviz drew in its default black is drawn in the
// theme's foreground (Graphviz::themed); colors the graph sets stay. The
// white sheet under the graph goes, so the editor's background shows.
//
// While the graph does not parse, the picture from before stays and a line
// above it says what is wrong and where ("Line 3: syntax error near
// '--'"). With nothing to draw with, that line says so, with a link that
// downloads the WebAssembly Graphviz (or says how the download goes).
//
// A click on a node, edge or cluster (Command-click on the full page, any
// click beside the source) asks `onJump` to show its statement in the
// source; `highlightTarget:` outlines one in the theme's link color and
// scrolls it into view. Pinch, Command+= and Command+- zoom the picture
// (the web view's magnification), Command+0 puts it back.
#import <Cocoa/Cocoa.h>
#import <WebKit/WebKit.h>
#include "DotGraph.h"

@interface MCGraphvizPage : NSView
// Draws `source` (the buffer) now; the picture on show stays until the new
// one is there. The same source again draws nothing.
- (void)showSource:(NSString *)source;
// Nothing on show (another file).
- (void)clear;
// Off the screen for now (the source shows, or another tab): the picture
// is kept for when the same file comes back, and the next showSource:
// draws even the same source again.
- (void)setAside;

// A click on a node, edge or cluster: what it is, by the source the picture
// was drawn from. Called on any click when `jumpsOnClick`, else only on a
// Command-click.
@property(nonatomic, copy) void (^onJump)(Dot::Target target);
@property(nonatomic) BOOL jumpsOnClick;
// Outlines the object on show for `target` (Kind::None for none),
// scrolling it into view when it is out of it.
- (void)highlightTarget:(Dot::Target)target;

// Page Zoom (PageZoom.h): a step in or out, dir 0 for actual size; the
// zoom it is at now.
- (void)pageZoomStep:(int)dir;
@property(nonatomic, readonly) double pageZoom;
// Gives the picture the keyboard: the user asked (Cmd+1).
- (void)takeKeyboard;

@property(nonatomic, readonly) WKWebView *webView;
// For checks: the source the picture on show was drawn from (nil for
// none), the line above it (nil when hidden), the elements matched to the
// source by their ids ("node1" -> its target), what is outlined (an
// element's id, nil for none), and how many pictures were put on show.
@property(nonatomic, readonly, copy) NSString *drawnSource;
@property(nonatomic, readonly, copy) NSString *note;
@property(nonatomic, readonly) NSTextView *noteView;
@property(nonatomic, readonly, copy) NSString *highlighted;
@property(nonatomic, readonly) NSUInteger shown;
- (const std::vector<std::pair<std::string, Dot::Target>> &)matched;
@end
