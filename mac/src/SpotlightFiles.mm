// SpotlightFiles.mm — Objective-C++. Files found by name anywhere on this
// Mac, from Spotlight (see SpotlightFiles.h).
#import "SpotlightFiles.h"

#include <atomic>
#include <memory>

void (^MCSpotlightFake)(NSArray<NSString *> *words, void (^answer)(NSArray<NSString *> *paths)) = nil;

@implementation MCSpotlightSearch {
    NSMetadataQuery *_query;
    NSOperationQueue *_queue;   // the query runs, posts and is read here
    NSMutableArray *_observers;
    void (^_done)(std::vector<QuickOpenElsewhere::Hit>);
    std::shared_ptr<std::atomic<bool>> _cancelled;
    BOOL _finished;   // on _queue
}

+ (MCSpotlightSearch *)searchNamesHolding:(NSArray<NSString *> *)words
                                     done:(void (^)(std::vector<QuickOpenElsewhere::Hit>))done {
    MCSpotlightSearch *s = [MCSpotlightSearch new];
    s->_done = [done copy];
    s->_cancelled = std::make_shared<std::atomic<bool>>(false);
    if (MCSpotlightFake) {
        [s fakeSearch:words];
        return s;
    }
    [s startSpotlight:words];
    return s;
}

// The checks' answers, given back as Spotlight's would be.
- (void)fakeSearch:(NSArray<NSString *> *)words {
    auto cancelled = _cancelled;
    void (^done)(std::vector<QuickOpenElsewhere::Hit>) = _done;
    auto answered = std::make_shared<std::atomic<bool>>(false);
    MCSpotlightFake(words, ^(NSArray<NSString *> *paths) {
        if (answered->exchange(true)) return;
        std::vector<QuickOpenElsewhere::Hit> hits;
        for (NSString *p in paths) {
            QuickOpenElsewhere::Hit h;
            h.path = p.UTF8String ?: "";
            hits.push_back(h);
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            if (!cancelled->load()) done(hits);
        });
    });
}

- (void)startSpotlight:(NSArray<NSString *> *)words {
    NSMutableArray<NSPredicate *> *parts = [NSMutableArray array];
    for (NSString *w in words)
        [parts addObject:[NSPredicate predicateWithFormat:@"kMDItemFSName LIKE[cd] %@",
                                                          [NSString stringWithFormat:@"*%@*", w]]];
    // Files only: a folder, an application or another package is no file
    // to open in a tab.
    [parts addObject:[NSPredicate predicateWithFormat:@"NOT (kMDItemContentTypeTree == 'public.directory')"]];
    _queue = [NSOperationQueue new];
    _queue.maxConcurrentOperationCount = 1;
    _queue.name = @"Quick Open's Spotlight search";
    _queue.qualityOfService = NSQualityOfServiceUserInitiated;
    _query = [NSMetadataQuery new];
    _query.operationQueue = _queue;
    _query.predicate = [NSCompoundPredicate andPredicateWithSubpredicates:parts];
    _query.searchScopes = @[NSMetadataQueryLocalComputerScope];
    // Read with the answers, so reading thousands costs little.
    _query.valueListAttributes = @[@"kMDItemLastUsedDate", NSMetadataItemFSContentChangeDateKey];
    _observers = [NSMutableArray array];
    NSNotificationCenter *nc = [NSNotificationCenter defaultCenter];
    // The search holds itself until it finishes or is cancelled (each ends
    // by taking the observers away).
    [_observers addObject:[nc addObserverForName:NSMetadataQueryGatheringProgressNotification
                                          object:_query
                                           queue:_queue
                                      usingBlock:^(NSNotification *n) {
                                          (void)n;
                                          if (self->_query.resultCount >= QuickOpenElsewhere::kMaxHits)
                                              [self finish];
                                      }]];
    [_observers addObject:[nc addObserverForName:NSMetadataQueryDidFinishGatheringNotification
                                          object:_query
                                           queue:_queue
                                      usingBlock:^(NSNotification *n) {
                                          (void)n;
                                          [self finish];
                                      }]];
    [_queue addOperationWithBlock:^{
        if (self->_cancelled->load()) { [self stop]; return; }
        // Spotlight off: nothing starts, and nothing is found.
        if (![self->_query startQuery]) [self finish];
    }];
}

// On _queue: the query stopped and nothing more posted.
- (void)stop {
    if (_finished) return;
    _finished = YES;
    [_query disableUpdates];
    [_query stopQuery];
    for (id o in _observers) [[NSNotificationCenter defaultCenter] removeObserver:o];
    [_observers removeAllObjects];
}

// On _queue: the answers so far, to the main thread.
- (void)finish {
    if (_finished) return;
    [self stop];
    std::vector<QuickOpenElsewhere::Hit> hits;
    if (!_cancelled->load()) {
        const NSUInteger n = MIN(_query.resultCount, (NSUInteger)QuickOpenElsewhere::kMaxHits);
        hits.reserve(n);
        for (NSUInteger i = 0; i < n; i++) {
            NSMetadataItem *item = [_query resultAtIndex:i];
            NSString *path = [item valueForAttribute:NSMetadataItemPathKey];
            if (!path.length) continue;
            QuickOpenElsewhere::Hit h;
            h.path = path.UTF8String ?: "";
            id used = [_query valueOfAttribute:@"kMDItemLastUsedDate" forResultAtIndex:i];
            id changed = [_query valueOfAttribute:NSMetadataItemFSContentChangeDateKey forResultAtIndex:i];
            if ([used isKindOfClass:[NSDate class]]) h.lastUsed = [used timeIntervalSince1970];
            if ([changed isKindOfClass:[NSDate class]]) h.changed = [changed timeIntervalSince1970];
            hits.push_back(std::move(h));
        }
    }
    auto cancelled = _cancelled;
    void (^done)(std::vector<QuickOpenElsewhere::Hit>) = _done;
    dispatch_async(dispatch_get_main_queue(), ^{
        if (!cancelled->load()) done(hits);
    });
}

- (void)cancel {
    if (_cancelled->exchange(true)) return;
    if (_queue) [_queue addOperationWithBlock:^{ [self stop]; }];
}

@end
