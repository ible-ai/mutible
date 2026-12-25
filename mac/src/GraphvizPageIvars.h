// GraphvizPageIvars.h — MCGraphvizPage's instance variables, shared by
// GraphvizPage.mm (the picture) and GraphvizPage+Editing.mm (editing from
// it), and the web view class the page shows the picture in.
#import "Browser.h"   // MCWebView
#import "GraphvizPage.h"
#include "DotEdits.h"
#include <string>
#include <utility>
#include <vector>

@class MCGraphvizPage;

// The picture's web view: Command+Z while it has the keyboard is the tab's
// text's (the page's undoManagerProvider), not WebKit's.
@interface MCGraphvizWebView : MCWebView
@property(nonatomic, weak) MCGraphvizPage *page;
@end

// The field over a label (or a node's name, renaming): a plain text view,
// themed, whose losing the keyboard applies it.
@interface MCGraphvizField : NSTextView
@property(nonatomic, copy) void (^onResign)(void);
@end

// The right click's menu: what it was made for, which its items act on
// (with the rest of the selection when it is among it).
@interface MCGraphvizMenu : NSMenu
@property(nonatomic) Dot::Target target;
@end

// The value field over the picture, for an option's Custom... (or a group's
// name): a box at the right click with the option's title and a text field.
@interface MCGraphvizValueBox : NSView
@property(nonatomic, strong) NSTextField *title, *field, *hint;
@end

@interface MCGraphvizPage () <NSTextViewDelegate, NSTextFieldDelegate> {
    // The picture (GraphvizPage.mm).
    MCGraphvizWebView *_web;
    NSTextView *_noteView;
    BOOL _making, _pageReady;
    NSString *_wanted;         // the source asked for last
    NSString *_rawSvg;         // the drawer's SVG on show
    NSString *_drawnSource;
    NSString *_pendingSvg;     // themed, waiting for the page to load
    BOOL _drawing, _again;
    NSString *_note, *_noteText, *_noteLink;
    NSString *_highlighted;
    NSUInteger _highlightedCount;
    Dot::Target _hlTarget;     // the selection, outlined: the one clicked last
    std::vector<Dot::Target> _extra;   // the rest of it (Command- or Shift-click)
    NSString *_drawnInput;     // what the drawer was given (the hidden shown, or the source)
    std::vector<std::pair<std::string, Dot::Target>> _matched;
    NSUInteger _shown;
    id _settingsObserver, _downloadObserver, _hiddenObserver;

    // Editing (GraphvizPage+Editing.mm).
    MCGraphvizField *_field;
    Dot::Target _fieldTarget;
    BOOL _fieldRename;
    NSString *_fieldStart;     // what it opened with
    NSPoint _fieldCenter;      // over the label, in the page's points
    CGFloat _fieldMinWidth;
    NSUndoManager *_fieldUndo;
    Dot::Target _pendingField; // opens once the picture with it is drawn
    BOOL _pendingRename;
    std::string _fieldAttr;    // label, headlabel or taillabel
    std::vector<Dot::Target> _colorTargets;   // what the color panel acts on
    NSString *_colorAttr;      // the color panel's attribute, nil when it is not ours
    NSPoint _menuPoint;        // where the last right click was, in the page's points

    // Options (GraphvizPage+Options.mm).
    MCGraphvizValueBox *_valueBox;
    std::string _valueAttr;
    std::vector<Dot::Target> _valueTargets;
}
- (void)applyHighlight;
- (void)setSelectedTargets:(const std::vector<Dot::Target> &)targets;
@end

// Shared by the two editing categories.
@interface MCGraphvizPage (EditingPrivate)
- (BOOL)source:(std::string *)out;
- (BOOL)apply:(const Dot::Plan &)plan to:(const std::string &)src name:(NSString *)name keep:(Dot::Target)keep;
- (BOOL)apply:(const Dot::Plan &)plan to:(const std::string &)src name:(NSString *)name
      keepAll:(const std::vector<Dot::Target> &)keep;
- (void)refuse:(const std::string &)why;
- (void)say:(NSString *)text;
// The menu's target, from one of its items (a submenu's too).
- (Dot::Target)targetOf:(id)sender;
// What an action on `t` acts on: everything selected of t's kind when t is
// among the selection, else t alone.
- (std::vector<Dot::Target>)actingOn:(Dot::Target)t;
- (NSMenuItem *)item:(NSString *)title action:(SEL)action object:(id)object in:(NSMenu *)menu;
- (NSMenu *)colorMenuFor:(NSString *)attr now:(const std::string &)now;
- (void)openFieldFor:(Dot::Target)t rename:(BOOL)rename attr:(const std::string &)attr;
@end

// The option menus, hidden nodes and ranks (GraphvizPage+Options.mm).
@interface MCGraphvizPage (OptionsPrivate)
// The submenus beyond the style menu's for `t` (Layout, Node Options, Edge
// Options) and the hidden and rank items, added to `menu`.
- (void)addOptionsTo:(NSMenu *)menu for:(Dot::Target)t graph:(const Dot::Graph &)g;
- (void)closeValueBox;
@end
