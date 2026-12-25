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
// A click on a node, edge or cluster selects it (outlined in the theme's
// link color, and scrolled into view); beside the source the source follows
// (`onSelect`). Command-click or Shift-click adds it to the selection (or
// takes it out), and the menus, Delete and Same Rank act on everything
// selected. Option-click asks `onJump` to show its statement in the
// source. Pinch, Command+= and Command+- zoom the picture (the web view's
// magnification), Command+0 puts it back.
//
// Invisible nodes and edges (style=invis) draw nothing, so nothing could
// click them. With View > Show Hidden Nodes and Edges (graphviz.show-hidden)
// the drawer is given Dot::withHiddenShown's copy, which draws them dashed
// with a class the page ghosts them by (a ring round a hidden point), and
// they are selected, connected, renamed and deleted as anything else; the
// file is not changed, and the picture is still matched to the file.
//
// The picture edits its source (GraphvizPage+Editing.mm, the planner is the
// core's DotEdits.h): a double-click on a node, an edge or a cluster's label
// opens a field over the label (Return applies, Shift+Return a new line,
// Tab the next node's, Esc cancels); a double-click on empty canvas adds a
// node (in the cluster whose box it is in) with its label field open; a
// drag from one node to another connects them, a rubber band following the
// pointer, and a drop on empty canvas makes a new node at the end of the
// edge; Delete removes what is selected, F2 renames a node or cluster, and a
// right click gives the style menu (shape, colors, style, arrowhead, the
// graph's background) with Layout on the canvas, Node Options and Edge
// Options (GraphvizPage+Options.mm: presets, and Custom... in a value field
// at the click, Return applies, Esc cancels), Add Invisible Node, Make
// Invisible or Visible, Same Rank and Remove from Same Rank. Every change
// goes to `onEdit` as one undo step of the tab's text.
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

// A Command-click on a node, edge or cluster, or Show in Source: what it
// is, by the source the picture was drawn from.
@property(nonatomic, copy) void (^onJump)(Dot::Target target);
// Outlines the object on show for `target` (Kind::None for none),
// scrolling it into view when it is out of it. The outlined object is the
// selection the editing acts on.
- (void)highlightTarget:(Dot::Target)target;
// The one selected last (Kind::None for none), and everything selected,
// that one last.
@property(nonatomic, readonly) Dot::Target selection;
@property(nonatomic, readonly) std::vector<Dot::Target> selectedTargets;
// A Command- or Shift-click's: `target` added to the selection, or taken
// out when it is in it.
- (void)toggleSelected:(Dot::Target)target;

// ---- editing (GraphvizPage+Editing.mm)
// The buffer as it is now: an edit is planned on it (and refused for an
// edge while the picture is of older text).
@property(nonatomic, copy) NSString * (^currentSource)(void);
// Makes one change to the buffer: the UTF-16 ranges of the source (ascending
// and apart), their new strings, the source it gives, and the undo step's
// name ("Edit Label"). YES when it was made.
@property(nonatomic, copy) BOOL (^onEdit)(NSArray<NSValue *> *ranges, NSArray<NSString *> *strings,
                                         NSString *newSource, NSString *actionName);
// A click selected something (Kind::None for the canvas), or an edit left
// something selected: beside the source, the source shows it.
@property(nonatomic, copy) void (^onSelect)(Dot::Target target);
// Words for the status bar: why an edit was refused.
@property(nonatomic, copy) void (^onNote)(NSString *text);
// The tab's undo manager, for Command+Z while the picture has the keyboard.
@property(nonatomic, copy) NSUndoManager * (^undoManagerProvider)(void);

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
// What the drawer was given for it: the source, or its copy with the
// hidden shown.
@property(nonatomic, readonly, copy) NSString *drawnInput;
@property(nonatomic, readonly, copy) NSString *note;
@property(nonatomic, readonly) NSTextView *noteView;
@property(nonatomic, readonly, copy) NSString *highlighted;
@property(nonatomic, readonly) NSUInteger shown;
- (const std::vector<std::pair<std::string, Dot::Target>> &)matched;
@end

// Editing from the picture (GraphvizPage+Editing.mm).
@interface MCGraphvizPage (Editing)
// The edits, as the mouse, the keys, the menus and the checks make them.
// addNode: in the cluster named (nil or "" for the graph), its label field
// then open. connect: an edge from node `tail` to node `head`, or to a new
// node (in `cluster`) when `head` is nil.
- (void)addNodeInCluster:(NSString *)cluster;
- (void)connect:(NSString *)tail to:(NSString *)head cluster:(NSString *)cluster;
- (void)editLabelOf:(Dot::Target)target;
- (void)renameTarget:(Dot::Target)target;
- (void)deleteTarget:(Dot::Target)target;
// The right click's menu for a target (Kind::Graph for the canvas).
- (NSMenu *)menuForTarget:(Dot::Target)target;
// The label or rename field on show, nil for none; Return and Esc in it.
@property(nonatomic, readonly) NSTextView *field;
@property(nonatomic, readonly) BOOL fieldRenames;
- (BOOL)commitField;
- (void)cancelField;
// What the page's script says (a click, a double-click, a drag's drop, a
// right click, a scroll), as a dictionary: how the mouse reaches the page.
- (void)pageMessage:(NSDictionary *)message;
// A key the picture takes while it has the keyboard (Delete, Return, Tab,
// Esc, without Command, Control or Option); YES when taken.
- (BOOL)takeKeyDown:(NSEvent *)event;
// Edit > Graphviz's items, on the selection (Add Node in a selected
// cluster); the controller sends them here from elsewhere in the window.
- (void)graphvizAddNode:(id)sender;
- (void)graphvizEditLabel:(id)sender;
- (void)graphvizRename:(id)sender;
- (void)graphvizDelete:(id)sender;
- (void)graphvizShowSelectionInSource:(id)sender;
// GraphvizPage.mm's: a new picture is on show and matched (a field waiting
// for it opens); the page leaves the screen (the field applied when the
// picture is still the buffer's, else dropped without a word).
- (void)pictureDidShow;
- (void)settleField;
@end

// The option menus, hidden nodes and edges, and ranks
// (GraphvizPage+Options.mm), as the menus and the checks use them.
@interface MCGraphvizPage (Options)
// An option (Dot::Option's attribute) set on `targets` (removed for an
// empty value), as one undo step named for it.
- (void)setOption:(NSString *)attr value:(NSString *)value on:(const std::vector<Dot::Target> &)targets;
// The value field for an option over the picture at `point` (the page's
// points), opened with the value it has now. Return applies, Esc cancels.
- (void)openValueFieldFor:(NSString *)attr on:(const std::vector<Dot::Target> &)targets at:(NSPoint)point;
@property(nonatomic, readonly) NSTextField *valueField;   // nil when none shows
- (BOOL)commitValueField;
- (void)cancelValueField;
- (void)addInvisibleNodeInCluster:(NSString *)cluster;
- (void)setInvisible:(BOOL)invisible on:(const std::vector<Dot::Target> &)targets;
- (void)sameRankOf:(const std::vector<Dot::Target> &)targets;
- (void)removeFromRank:(const std::vector<Dot::Target> &)targets;
// Edit > Graphviz's and the palette's, on the selection.
- (void)graphvizAddInvisibleNode:(id)sender;
- (void)graphvizToggleInvisible:(id)sender;
- (void)graphvizSameRank:(id)sender;
- (void)graphvizRemoveFromRank:(id)sender;
- (BOOL)validateOptionsItem:(NSMenuItem *)item handled:(BOOL *)handled;
@end

// graphviz.show-hidden as it is now: the setting, or View > Show Hidden
// Nodes and Edges's flip of it until the app quits (the setting changed
// since wins again), which every page draws again for.
BOOL MCGraphvizShowsHidden(void);
void MCGraphvizToggleShowHidden(void);
extern NSString *const MCGraphvizHiddenDidChangeNotification;

// The app's key monitor, before the keymap: a key for the Graphviz picture
// that has the keyboard (takeKeyDown:). YES when it was taken.
BOOL MCGraphvizPageTakesKeyDown(NSEvent *event);
