// Lsp+IdleIvars.h — the instance variables only Lsp+Idle.mm uses, which
// imports it, as does Lsp.mm, which lays them out. See the rule at the top
// of Lsp+Private.h.
#pragma once
#import "Lsp+Private.h"

@interface LspSession () {
    double _lastUse;          // when the window was last used (IdleNow, seconds)
    double _idleCheckAt;      // when the queued idle check runs, or < 0 for none
    NSUInteger _idleCheckToken;   // bumped by each queueing, so an older one does nothing
    BOOL _waking;             // its paused servers are being started again
}
@end
