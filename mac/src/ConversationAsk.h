// ConversationAsk.h — Objective-C++. The permission request a window's
// conversation waits on (Acp::Pane::ask, AcpAsk.h): what its bar shows
// (ConversationAskBar.h, in the composer's place), the comparison an edit
// opens in the editor's slot, and what a press on Allow or Deny does. One
// per window, made with the pane.
//
// A request is answered only by a press on it:
//   - a press carries the number of the request that was on show, and the
//     core answers nothing for any other (cancelled, replaced, answered);
//   - the buttons and keys are off for a moment after a request appears or
//     what it shows changes (settleTime), so a press meant for what was
//     there before cannot land on it, and Allow stays off until an edit's
//     file has been read;
//   - a held key and the second click of a double click answer nothing;
//   - an edit is placed again when Allow is pressed: when the file is not
//     what was shown any more, the new comparison is shown instead and
//     nothing is answered. A file with unsaved changes is saved first, and
//     a save that fails, or that leaves something else on disk than what
//     was shown, allows nothing.
#import <Cocoa/Cocoa.h>

#include <cstdint>

@class MCComparison, MCConversationAskBar, MCConversationSession;

NS_ASSUME_NONNULL_BEGIN

// What the window does for it (EditorController+Conversation.mm).
@protocol MCConversationAskHost <NSObject>
// The comparison in a tab, the keyboard left where it is; on show already,
// its tab is selected.
- (void)showAskComparison:(MCComparison *)comparison;
// The same tab with a newer comparison; nothing when it was closed.
- (void)replaceAskComparison:(MCComparison *)old with:(MCComparison *)comparison;
- (void)closeAskComparison:(MCComparison *)comparison;
// The unsaved text of a file in any window; nil when it has none.
- (nullable NSString *)unsavedTextOfAskedFile:(NSString *)path;
// Writes it; NO when it is still not saved.
- (BOOL)saveAskedFile:(NSString *)path;
// A request came (YES) or the last one went (NO): the bar takes the
// composer's place, or gives it back.
- (void)askBarShown:(BOOL)shown;
@end

@interface MCConversationAsk : NSObject

- (instancetype)initWithSession:(MCConversationSession *)session
                           host:(id<MCConversationAskHost>)host;
- (instancetype)init NS_UNAVAILABLE;

@property(nonatomic, readonly) MCConversationAskBar *bar;
// The request on show, 0 for none.
@property(nonatomic, readonly) uint64_t showing;
// The comparison of the edit on show, open or closed; nil when it has none.
@property(nonatomic, readonly, nullable) MCComparison *comparison;
// Allow would be taken: read, and settled.
@property(nonatomic, readonly) BOOL ready;
// Seconds a request is on show before a press answers it (0.4).
@property(nonatomic) NSTimeInterval settleTime;

// The session's model changed.
- (void)sessionChanged;
// A file may have been edited, saved or changed on disk: an edit on show is
// placed again if its file did.
- (void)filesMayHaveChanged;
// The two keys (Command+Return, Command+Delete), and the comparison's
// buttons: the option that allows once, or that denies once.
- (void)allow;
- (void)deny;
// Show Change: the comparison's tab, opened again when it was closed.
- (void)showChange;
// The window is closing: nothing is shown or answered any more.
- (void)close;

@end

NS_ASSUME_NONNULL_END
