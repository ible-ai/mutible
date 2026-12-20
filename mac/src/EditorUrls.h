// EditorUrls.h — Objective-C++. Web addresses in the editor's text, linked
// the way the terminal's are (Terminal.mm): ⌘-click on a URL opens it in
// the browser pane, the keyboard staying in the editor; ⌘ held with the
// pointer over one underlines it and shows the pointing hand; the pointer
// resting on one shows "⌘-click to open" beside it (HoverHint.h).
//
// A URL is what the core finds around the character under the pointer
// (TermLinks::urlAt over the storage's UTF-16), never across the text: one
// window of it is read, so a line of megabytes, and a file in large-file
// mode, cost what a short one does. A plain move looks nothing up: only a
// move with ⌘ held, and the rest, do. Every file's source has them (the
// view editable): plain text, code, Markdown source, settings.conf. A
// rendered page has links of its own.
//
// The text view owns one (CodeTextView urls) and gives it the pointer, a
// press before the carets and before go to definition (onCommandClick), and
// the storage's edits. Only ⌘ alone counts: ⇧⌘-click is the carets' column.
// The underline is drawn over the text, never an attribute, so the storage,
// its layout and undo know nothing of it.
//
// GTK's counterpart is linux/src/EditorUrls.h.
#import <Cocoa/Cocoa.h>

@class CodeTextView;

@interface MCEditorUrls : NSObject
- (instancetype)initWithTextView:(CodeTextView *)tv;

// Where an address goes, as written in the text. Nil: no URL is a link.
@property(nonatomic, copy) void (^onOpen)(NSString *address);

// The URL covering a character, and its characters; nil when none does or
// the view is not a file's source.
- (NSString *)addressAtIndex:(NSUInteger)index range:(NSRange *)range;

// From the text view. A press: YES when it was ⌘-click on a URL, which is
// taken whole (no caret, no selection). The other group of a split editor
// hands its press here too, once the editor has moved there.
- (BOOL)mouseDown:(NSEvent *)event;
- (void)mouseMoved:(NSEvent *)event;
- (void)pointerLeft;
// YES when the hand is up and was set again.
- (BOOL)cursorUpdate;
- (void)keyDown;
// The characters changed, or the view became a page: what was underlined is
// gone. Asks the layout for nothing (it may be called from a storage edit).
- (void)textChanged;
// In a window, or out of one: what watches ⌘ and the scroll.
- (void)viewMovedToWindow;
- (void)drawInRect:(NSRect)dirty;

// For the checks: the characters underlined (NSNotFound for none), the
// lines the last drawing put under them, whether the hand shows, the hint
// on show (nil for none); and ⌘ pressed or let go with the pointer still,
// and the rest's end, as the event monitor and the timer bring them.
@property(nonatomic, readonly) NSRange underlined;
@property(nonatomic, readonly) NSArray<NSValue *> *drawnLines;
@property(nonatomic, readonly) BOOL handShown;
@property(nonatomic, readonly) NSString *hintText;
- (void)modifiersChanged:(NSEventModifierFlags)flags;
- (void)pointerRested;
@end
