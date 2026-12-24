// GraphvizDraw.h — drawing Graphviz graphs as SVG (macOS), for a .dot or
// .gv file's page (GraphvizPage.h) and Markdown's ```dot blocks
// (MarkdownGraphviz.h). The decisions are the core's (GraphvizRender.h).
//
// A graph is drawn by the user's own `dot` (Homebrew's graphviz), run off
// the main thread in its own process group with the graph on stdin, and
// stopped after Graphviz::kDotSeconds; or, without dot (or with
// graphviz.engine = wasm), by one pinned Graphviz compiled to WebAssembly
// (@viz-js/viz's viz-global.js), which the page offers to download once
// (1.3 MB, kept in ~/Library/Application Support/Mutible/graphviz, checked
// against Graphviz::kVizJsSha256 as mermaid.js is) and which then runs in
// one WebKit view that is never in a window, keeps no data, refuses every
// load and loads nothing but an empty page. Pictures are kept in memory by
// a key of their source and drawer, so a graph drawn once comes back at
// once (switching tabs, typing back what was undone).
#import <Cocoa/Cocoa.h>

// dot: $MUTIBLE_DOT (for checks), else found on PATH and the usual folders
// (MCFindProgram); nil when there is none.
NSString *MCGraphvizDotPath(void);
// The pinned viz.js: $MUTIBLE_VIZJS (a file used as it is, for checks),
// else the downloaded copy when it is there and still matches its checksum;
// nil otherwise.
NSString *MCGraphvizJsPath(void);
// Downloads the pinned viz.js (from $MUTIBLE_VIZJS_DOWNLOAD instead, for
// checks, held to $MUTIBLE_VIZJS_SHA256 when that is set too) into
// Application Support; `done` gets nil or why it failed, on the main
// thread. One download at a time.
void MCDownloadGraphviz(void (^done)(NSString *problem));
BOOL MCGraphvizDownloading(void);
// Why the last download failed, until the next one starts; nil otherwise.
NSString *MCGraphvizDownloadProblem(void);
// The link that downloads viz.js, on a page's note line and above a
// Markdown page's first ```dot block.
extern NSString *const MCGraphvizDownloadLink;
// Posted on the main thread when a download ends (either way).
extern NSNotificationName const MCGraphvizDownloadedNotification;

// What draws graphs now, by graphviz.engine and what is installed:
// Graphviz::kDrawerDot, kDrawerVizJs, or nil for nothing.
NSString *MCGraphvizDrawer(void);
// How graphs can be drawn now, for a page to know it must be built again:
// 0 not at all, 1 downloading viz.js, 2 a failed download, 3 by viz.js,
// 4 by dot.
int MCGraphvizDrawerState(void);
// What the note line says when nothing can draw (state 0, 1 or 2, or
// graphviz.engine naming one that is not there): the words, and the
// link's words (nil for no link). nil when something can draw.
NSString *MCGraphvizMissingNote(NSString **linkText);

// Draws `source` as SVG: `done` (on the main thread) gets the SVG, or nil
// and the drawer's complaint (Graphviz::problemFrom reads it), and the
// drawer it used (nil when none could). From memory when drawn before.
void MCGraphvizDrawSvg(NSString *source, void (^done)(NSString *svg, NSString *problem, NSString *drawer));
// Whether `source` is drawn and in memory (its SVG, or its complaint).
NSString *MCGraphvizCachedSvg(NSString *source);

// A PDF of an SVG at its own size (in the drawing view), for a picture in
// a Markdown page; `done` on the main thread.
void MCGraphvizPdfOfSvg(NSString *svg, void (^done)(NSData *pdf, NSString *error));

// For checks: how many graphs were drawn (not from memory), and how many
// loads the drawing view was asked to make, every one refused but its
// empty page.
NSUInteger MCGraphvizDrawsMade(void);
NSUInteger MCGraphvizWebLoadsRefused(void);
