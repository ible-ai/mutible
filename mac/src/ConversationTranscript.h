// ConversationTranscript.h — Objective-C++. The conversation itself in the
// Antigravity Conversation pane (ConversationPane.h): one read-only text
// view whose text is the core's rows (AcpPane.h's items, AcpRows.h's words)
// in the panel's font.
//
//   - A prompt is plain text in a tinted box; a message is Markdown in the
//     preview's look; a thought is one dimmed line, and a tool call one line
//     with an icon, what it does, an edit's line counts, and its state. A
//     click on a thought or a tool call opens it below its line and closes
//     it again; on a finished edit it opens the file before and after in a
//     comparison (the host's).
//   - Only what changed is put into the text again: a row whose stamp or
//     opened state is another, and of a message the Markdown pieces
//     (MarkdownPage.h) from the first that differs, so a reply streaming
//     into a long conversation lays out its own end.
//   - The view follows the end while it is there, and otherwise keeps what
//     is at its top; the selection stays on its text; nothing is redrawn
//     while the mouse is down in it.
//   - A link's value is an MCConversationLink, never an address, so AppKit
//     has nothing it could open or load on its own: every click comes to
//     clickedOnLink:, and what an agent wrote is one only when the core's
//     readLink says where it goes. Copying gives plain text.
#import <Cocoa/Cocoa.h>

#include <vector>

#include "AcpPane.h"
#include "MarkdownParser.h"

@class MCConversationSession;

NS_ASSUME_NONNULL_BEGIN

// What the window does for it (EditorController+Conversation.mm).
@protocol MCConversationTranscriptHost <NSObject>
// Runs [from, to) drawn as the window's Markdown preview draws them.
- (NSAttributedString *)conversationMarkdown:(const std::vector<MdRun> &)runs
                                        from:(size_t)from
                                          to:(size_t)to;
// A link in a message or a tool call's file, clicked.
- (void)openConversationLink:(const Acp::LinkTarget &)target;
// One file a finished edit changed, clicked: `key` is its call's row.
- (void)openConversationChange:(const Acp::Diff &)change
                          path:(const std::string &)path
                           key:(uint64_t)key
                         index:(size_t)index;
@end

@interface MCConversationTranscript : NSTextView

+ (instancetype)transcriptWithFrame:(NSRect)frame;
@property(nonatomic, weak, nullable) MCConversationSession *session;
@property(nonatomic, weak, nullable) id<MCConversationTranscriptHost> host;

// Brings the text up to the session's model; nothing when it is.
- (void)update;
// The pane's text color; every row is made again (fonts and colors are read
// from the settings as rows are made).
- (void)setTextColorOfRows:(NSColor *)text;
@property(nonatomic, readonly) BOOL atEnd;
- (void)scrollToEnd;

// For the GUI checks.
@property(nonatomic, readonly) NSUInteger rowCount;
- (NSString *)textOfRow:(NSUInteger)row;
- (NSRange)rangeOfRow:(NSUInteger)row;
// The link objects' ranges in it, in order; and a click on one.
- (NSArray<NSValue *> *)linksOfRow:(NSUInteger)row;
- (void)clickLinkAt:(NSUInteger)index;
// Rows and Markdown pieces made since the view was, and the main thread's
// time the last update took, in milliseconds.
@property(nonatomic, readonly) NSUInteger rowsBuilt, piecesBuilt;
@property(nonatomic, readonly) double lastUpdateMilliseconds;

@end

NS_ASSUME_NONNULL_END
