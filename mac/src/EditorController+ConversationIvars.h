// EditorController+ConversationIvars.h — the instance variables only the
// Antigravity Conversation pane uses (EditorController+Conversation.mm),
// which imports it, as does EditorController.mm, which lays them out. See
// the rule above the shared block in EditorController+Private.h.
#pragma once
#import "EditorController+Private.h"

@class MCConversationSession, MCConversationPane;

@interface EditorController () {
    // The window's conversation (its agent's process and the core's model)
    // and the pane that shows it, both made when the pane is first opened.
    MCConversationSession *_conversation;
    MCConversationPane *_conversationPane;
    // The pane is wanted in the side slot. The browser, when it is shown
    // after the pane, takes the slot over it (conversationShown), and the
    // pane comes back when the browser goes.
    BOOL _conversationWanted;
}
@end
