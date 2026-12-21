// EditorController+Conversation.mm — EditorController: the Antigravity
// Conversation pane (View > Antigravity Conversation, Control+Command+I;
// ConversationPane.h) in the browser pane's place, beside the editor. The
// pane and its session (ConversationSession.h) are made when it is first
// opened, which starts the agent; closing the window stops it. The slot is
// the browser's: showing the pane hides the browser, and the browser shown
// later takes the slot over the pane, which comes back when the browser
// goes. The rest follows the browser's rules (EditorController+Layout.mm:
// its width, the bar between it and the editor, Maximize Pane).
#import "EditorController+ConversationIvars.h"
#import "AppSettings.h"
#import "ConversationPane.h"
#import "ConversationSession.h"


@implementation EditorController (Conversation)

- (MCConversationSession *)conversationSession { return _conversation; }
- (MCConversationPane *)conversationPane { return _conversationPane; }
- (BOOL)conversationPaneMade { return _conversationPane != nil; }

// On show in the side slot: wanted, and no browser shown over it.
- (BOOL)conversationShown {
    return _conversationWanted && _conversationPane != nil &&
           !(self.browserVisible && self.browser != nil);
}

- (void)setConversationShown:(BOOL)shown {
    if (shown) {
        [self makeConversationPane];
        // The browser gives up the slot (it keeps its tabs).
        self.browserVisible = NO;
    }
    _conversationWanted = shown;
}

- (BOOL)conversationHasKeyboard {
    return _conversationPane && !_conversationPane.hidden && [_conversationPane hasKeyboard];
}

- (BOOL)viewIsInConversation:(NSView *)v {
    return v && _conversationPane && [v isDescendantOf:_conversationPane];
}

- (void)focusConversation {
    if (_conversationPane) [_conversationPane focusComposer];
}

- (void)makeConversationPane {
    if (_conversationPane) return;
    _conversation = [[MCConversationSession alloc] initWithFolder:self.rootPath];
    _conversationPane = [[MCConversationPane alloc] initWithFrame:NSZeroRect];
    _conversationPane.session = _conversation;
    _conversationPane.hidden = YES;
    __weak MCConversationPane *weakPane = _conversationPane;
    _conversation.onChange = ^{ [weakPane sessionChanged]; };
    [self.rightArea addSubview:_conversationPane positioned:NSWindowBelow relativeTo:self.termDivider];
    [self makeSideDivider];
    [self applyConversationColors];
}

// View > Antigravity Conversation, Control+Command+I. Hidden: shows the
// pane with the keyboard in its composer (starting the agent the first
// time). Shown without the keyboard: gives it the keyboard. Shown with the
// keyboard: hides it.
- (void)toggleConversation:(id)sender {
    (void)sender;
    if ([self conversationShown] && [self conversationHasKeyboard] &&
        ![self leaveMaximizedPaneFor:MCPaneBrowser]) {
        _conversationWanted = NO;
        [self relayoutRightArea];
        [self collapseRightAreaIfEmpty];
        [self focusAfterClosingPanel];
        if (self.hintsVisible) [self updateHints];
        return;
    }
    const BOOL fresh = _conversationPane == nil;
    [self leaveMaximizedPaneFor:MCPaneBrowser];
    [self setConversationShown:YES];
    [self showRightArea];
    [self relayoutRightArea];
    [_conversationPane redraw];
    [_conversationPane focusComposer];
    if (fresh) [_conversation start];
    if (self.hintsVisible) [self updateHints];
}

- (void)layoutConversationIn:(NSRect)rect shown:(BOOL)shown {
    if (!_conversationPane) return;
    _conversationPane.hidden = !shown;
    if (!shown) return;
    if (!NSEqualRects(_conversationPane.frame, rect)) _conversationPane.frame = rect;
}

- (void)applyConversationColors {
    if (!_conversationPane) return;
    AppSettings *cfg = [AppSettings shared];
    [_conversationPane setBackground:[cfg background:Surface::Browser]
                                text:[cfg text:Surface::Browser]
                               field:[cfg background:Surface::Editor]];
}

// The window is closing: the agent goes with it.
- (void)closeConversation {
    [_conversation close];
}

@end
