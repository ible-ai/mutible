// MarkdownGraphviz.h — Graphviz graphs in the Markdown preview (macOS): a
// ```dot or ```graphviz block (```gv too) shows as its picture, as a
// ```mermaid block shows as its diagram (MarkdownMermaid.h), drawn by the
// same drawer as a .dot file's page (GraphvizDraw.h: the user's dot, else
// the downloaded WebAssembly Graphviz) and turned into a PDF at its own size
// in the drawing view, so it stays sharp at any zoom. On a dark theme what
// Graphviz drew in black is drawn in the theme's foreground
// (Graphviz::themed). Pictures are kept in memory by a key of their source,
// drawer and theme. Until a picture arrives, and for good when nothing can
// draw or the graph does not parse, the block shows as its source (a
// failed one with the drawer's complaint as its tooltip); with nothing to
// draw with, a line above the page's first graph offers the download.
#import <Cocoa/Cocoa.h>
#include "MarkdownParser.h"
#include <vector>

// Whether the graph with this key is drawn and ready to show.
BOOL MCGraphvizPictureIsReady(NSString *key);

@interface MCMarkdownGraphviz : NSObject
// A render of the preview begins.
- (void)beginPageDark:(BOOL)dark;
// As MCMarkdownMermaid's: at run `i`, the first of a ```dot block, the
// picture as a paragraph of its own (carrying the block's line in
// `lineKey`), with *end the run after the block; else nil, with *complaint
// the drawer's when the graph failed, or *key the picture's while it is
// drawn (the runs carry it as MCMarkdownMermaidAttribute, which keeps the
// page's place when it arrives).
- (NSAttributedString *)pictureForRuns:(const std::vector<MdRun> &)runs
                                    at:(size_t)i
                                   end:(size_t *)end
                               lineKey:(NSAttributedStringKey)lineKey
                             complaint:(NSString **)complaint
                                   key:(NSString **)key;
// With nothing to draw with: the line to put above the page's first graph
// (what is missing and a Download Graphviz link, MCGraphvizDownloadLink, or
// how the download goes). nil otherwise.
- (NSAttributedString *)downloadNoteForRuns:(const std::vector<MdRun> &)runs
                                         at:(size_t)i
                                       font:(NSFont *)font
                                      color:(NSColor *)color
                                  linkColor:(NSColor *)linkColor;
// The render is done: graphs it is missing are drawn.
- (void)endPage;
// Called (on the main thread, once for pictures arriving together) when a
// picture the last page waited for is ready.
@property(nonatomic, copy) void (^onArrived)(void);
- (void)forget;
@end
