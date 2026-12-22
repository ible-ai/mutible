// EditorController+ConversationIvars.h — the instance variables only the
// Antigravity Conversation pane uses (EditorController+Conversation.mm),
// which imports it, as does EditorController.mm, which lays them out. See
// the rule above the shared block in EditorController+Private.h.
#pragma once
#import "EditorController+Private.h"

#include "TabSessions.h"

@class MCConversationSession, MCConversationPane, MCConversationAsk, MCConversationContext;

@interface EditorController () {
    // The window's conversation (its agent's process and the core's model)
    // and the pane that shows it, both made when the pane is first opened.
    MCConversationSession *_conversation;
    MCConversationPane *_conversationPane;
    // The permission request it waits on: the bar in the pane, and the
    // comparison an edit opens (made with them).
    MCConversationAsk *_conversationAsk;
    // What the next message carries: the chips over the pane's box.
    MCConversationContext *_conversationContext;
    // The pane is wanted in the side slot. The browser, when it is shown
    // after the pane, takes the slot over it (conversationShown), and the
    // pane comes back when the browser goes.
    BOOL _conversationWanted;
    // The comparisons finished edits opened, by their call's row and file.
    // Held weakly: each lives as long as its tab.
    NSMapTable<NSString *, MCComparison *> *_conversationChanges;
    // A look at the asked edit's file is on its way (askedFilesMayHaveChanged).
    BOOL _askLookScheduled;
    // The conversation as the window's session keeps it: what was brought
    // back until the pane is made, then what was last saved.
    TabSessions::Conversation _conversationRecord;
    BOOL _conversationRecalled;      // read, and not put back yet
    NSInteger _conversationNumber;   // on the attention board (TerminalAttention.h); 0 until made
    BOOL _pastWanted;                // Open Past Conversation… waits for the agent's list
    // The pane's own share of the width beside the editor, apart from the
    // browser's (browserFraction): 0 until the bar is dragged while the pane
    // shows, then kept with the window's session (sideFraction).
    CGFloat _conversationFraction;
}
@end
