// GraphvizPageIvars.h — MCGraphvizPage's instance variables, shared by
// GraphvizPage.mm (the picture) and GraphvizPage+Editing.mm (editing from
// it), and the web view class the page shows the picture in.
#import "Browser.h"   // MCWebView
#import "GraphvizPage.h"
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

@interface MCGraphvizPage () <NSTextViewDelegate> {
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
    Dot::Target _hlTarget;     // the selection, outlined
    std::vector<std::pair<std::string, Dot::Target>> _matched;
    NSUInteger _shown;
    id _settingsObserver, _downloadObserver;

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
    Dot::Target _menuTarget;   // what the menu on show (or the color panel) acts on
    NSString *_colorAttr;      // the color panel's attribute, nil when it is not ours
}
- (void)applyHighlight;
@end
