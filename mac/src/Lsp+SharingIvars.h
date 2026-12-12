// Lsp+SharingIvars.h — the instance variables only Lsp+Sharing.mm uses,
// which imports it, as does Lsp.mm, which lays them out. See the rule at
// the top of Lsp+Private.h.
#pragma once
#import "Lsp+Private.h"

@interface LspSession () {
    // Automatic work held for the window in front of a shared server
    // (Lsp::FrontFirst), by selector name: each is queued again after its
    // hold, and goes at once when this window comes to the front.
    NSMutableSet<NSString *> *_heldWork;
    // Files changed on disk held the same way, sent together.
    std::vector<Lsp::FileChange> _heldFileChanges;
}
@end
