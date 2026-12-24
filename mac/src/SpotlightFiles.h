// SpotlightFiles.h — Objective-C++. Files found by name anywhere on this
// Mac, from Spotlight (NSMetadataQuery), for Quick Open's "Elsewhere on
// this Mac" section (QuickOpenElsewhere.h decides what is listed and in
// what order).
//
// A search asks Spotlight for files (not folders or packages) whose names
// hold every word, case and diacritics ignored, on every local volume. It
// runs on a queue of its own, reads at most QuickOpenElsewhere::kMaxHits
// answers (it stops gathering there: two letters match tens of thousands),
// and calls `done` once on the main thread. Spotlight turned off, or a
// volume not indexed, simply finds nothing there. `cancel` stops it, and
// `done` never comes after it.
#import <Foundation/Foundation.h>

#include "QuickOpenElsewhere.h"
#include <vector>

@interface MCSpotlightSearch : NSObject
+ (MCSpotlightSearch *)searchNamesHolding:(NSArray<NSString *> *)words
                                     done:(void (^)(std::vector<QuickOpenElsewhere::Hit> hits))done;
- (void)cancel;
@end

// The seam the GUI checks feed results through, since Spotlight does not
// index their scratch folders: when set, a search calls it with the words
// instead of asking Spotlight, and `answer` (any thread, any time; at most
// once is used) gives the paths found. nil: Spotlight.
extern void (^MCSpotlightFake)(NSArray<NSString *> *words, void (^answer)(NSArray<NSString *> *paths));
