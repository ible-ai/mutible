// ConversationAsk.mm — see ConversationAsk.h.
#import "ConversationAsk.h"
#import "CompareView.h"
#import "ConversationAskBar.h"
#import "ConversationSession.h"
#import "EditorTab.h"
#import "Keymap.h"

#include "AcpAsk.h"

#include <memory>
#include <sys/stat.h>

// Bigger than this a file is not compared (openDiff's limit, IdeLinkServer.mm).
static const unsigned long long kMostBytes = 16ull << 20;

static NSString *AKNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}
static std::string AKStd(NSString *s) {
    NSData *d = [s dataUsingEncoding:NSUTF8StringEncoding];
    return d ? std::string((const char *)d.bytes, d.length) : std::string();
}

// The edit's file as the core places a change in it: `unsaved`, or what is
// on disk. Safe off the main thread.
static Acp::FileNow ReadFile(NSString *path, NSString *unsaved) {
    Acp::FileNow f;
    struct stat st;
    f.exists = stat(path.fileSystemRepresentation, &st) == 0;
    const std::string name = Acp::plainlyShown(AKStd(path.lastPathComponent), true);
    if (unsaved) {
        f.exists = true;
        f.unsaved = true;
        f.text = AKStd(unsaved);
        return f;
    }
    if (!f.exists) return f;
    if (!S_ISREG(st.st_mode)) {
        f.why = name + " is not a plain file";
        return f;
    }
    MCDiskText *d = MCReadDiskText(path, kMostBytes);
    if (d.text) f.text = AKStd(d.text);
    else f.why = name + (d.tooLarge ? " is larger than 16 MB" : " cannot be read as text");
    return f;
}

@implementation MCConversationAsk {
    MCConversationSession *_session;
    __weak id<MCConversationAskHost> _host;
    Acp::Ask _ask;
    std::unique_ptr<Acp::EditPlan> _plan;     // what is on show for an edit
    std::vector<std::string> _unsaved;        // its files with unsaved changes, as shown
    uint64_t _showing;
    NSUInteger _reads;       // the latest read's number; an older one is dropped
    BOOL _settled, _closed;
    NSUInteger _settles;
}

- (instancetype)initWithSession:(MCConversationSession *)session
                           host:(id<MCConversationAskHost>)host {
    if (!(self = [super init])) return nil;
    _session = session;
    _host = host;
    _settleTime = 0.4;
    _bar = [[MCConversationAskBar alloc] initWithFrame:NSZeroRect];
    _bar.hidden = YES;
    __weak MCConversationAsk *weakSelf = self;
    _bar.onOption = ^(const std::string &option) { [weakSelf press:option]; };
    _bar.onReasonReturn = ^{ [weakSelf answerAllowing:NO]; };
    _bar.onReasonChange = ^{
        weakSelf.bar.note = @"";
        [weakSelf titleComparison:weakSelf.comparison];
    };
    _bar.onShowChange = ^{ [weakSelf showChange]; };
    _bar.onStop = ^{ [weakSelf stopTurn]; };
    return self;
}

- (BOOL)isEdit { return _ask.kind == Acp::Ask::Kind::Edit; }
- (BOOL)ready { return _showing && _settled && (![self isEdit] || _plan); }

// ----------------------------------------------------------- what is shown
- (void)sessionChanged {
    if (_closed) return;
    const Acp::Pane &m = _session.model;
    const uint64_t now = m.askId();
    if (now == _showing) {
        if (now) _bar.more = AKNS(Acp::moreWaiting(m.asksWaiting() - 1));
        return;
    }
    // The one on show was answered, cancelled or replaced: it goes with its
    // comparison, and the next takes its place.
    MCComparison *old = _comparison;
    _comparison = nil;
    _plan.reset();
    _unsaved.clear();
    _reads++;
    _showing = now;
    _bar.note = @"";
    _bar.reason = @"";
    if (now) {
        m.ask(&_ask);
        _bar.more = AKNS(Acp::moreWaiting(m.asksWaiting() - 1));
        [self settle];
        if ([self isEdit]) _unsaved = [self unsavedFiles];
        [self draw];
        [_host askBarShown:YES];
        if ([self isEdit]) [self readAgain];
    } else {
        _ask = Acp::Ask();
        [_host askBarShown:NO];
    }
    if (old) [_host closeAskComparison:old];
}

// Presses count from a moment after what is on show changed.
- (void)settle {
    _settled = NO;
    const NSUInteger mine = ++_settles;
    __weak MCConversationAsk *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(_settleTime * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        MCConversationAsk *s = weakSelf;
        if (!s || s->_settles != mine) return;
        s->_settled = YES;
        [s enable];
    });
}

- (void)enable {
    _bar.canDeny = _showing && _settled;
    _bar.canAllow = self.ready;
    if (_comparison) _comparison.askReady = self.ready;
}

- (void)draw {
    const Acp::AskText text = Acp::askText(_ask, _plan.get(), _unsaved);
    [_bar showText:text isEdit:[self isEdit] agent:AKNS(_ask.agent)];
    _bar.offersChange = _comparison != nil;
    [self enable];
}

- (std::vector<std::string>)unsavedFiles {
    std::vector<std::string> out;
    for (const std::string &p : Acp::editedFiles(_ask))
        if ([_host unsavedTextOfAskedFile:AKNS(p)]) out.push_back(p);
    return out;
}

// The words on the comparison: the request, and its two buttons.
- (void)titleComparison:(MCComparison *)c {
    if (!c) return;
    const Acp::AskText text = Acp::askText(_ask, _plan.get(), _unsaved);
    const Acp::AskButton *yes = text.primary(true), *no = text.primary(false);
    c.askAllowTitle = yes ? [_bar titleOf:*yes] : @"";
    c.askDenyTitle = no ? [_bar titleOf:*no] : @"";
    c.askPrompt = AKNS(text.headline + (text.warning.empty() ? "" : " " + text.warning));
}

// Reads the edit's file, places the change in it and makes the comparison,
// off the main thread, then shows them if the request is still the one on
// show.
- (void)readAgain {
    const NSUInteger mine = ++_reads;
    const Acp::Ask ask = _ask;
    NSString *path = AKNS(ask.path);
    NSString *unsaved = path.length ? [_host unsavedTextOfAskedFile:path] : nil;
    __weak MCConversationAsk *weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        const Acp::FileNow file = path.length ? ReadFile(path, unsaved) : Acp::FileNow();
        auto plan = std::make_shared<Acp::EditPlan>(Acp::placeEdit(ask, file));
        MCComparison *c = nil;
        if (plan->placed) {
            NSString *shown = AKNS(Acp::shownPath(ask.path, ask.folder));
            NSString *name = AKNS(Acp::plainlyShown(AKStd(path.lastPathComponent), true));
            c = [MCComparison new];
            c.leftText = AKNS(plan->before);
            c.rightText = AKNS(plan->after);
            c.leftLabel = [NSString stringWithFormat:unsaved        ? @"%@ (with your unsaved changes)"
                                                     : plan->exists ? @"%@ (on disk)"
                                                                    : @"%@ (a new file)", shown];
            c.rightLabel = [NSString stringWithFormat:@"%@ (%@'s change)", shown, AKNS(ask.agent)];
            c.title = [NSString stringWithFormat:@"%@ (%@)", name, AKNS(ask.agent)];
            c.path = path;
            [c prepare];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            MCConversationAsk *s = weakSelf;
            if (!s || s->_closed || s->_reads != mine || s->_showing != ask.id) return;
            [s took:*plan comparison:c];
        });
    });
}

- (void)took:(const Acp::EditPlan &)plan comparison:(MCComparison *)c {
    const BOOL first = _plan == nullptr;
    const std::vector<std::string> unsaved = [self unsavedFiles];
    if (!first && plan == *_plan && unsaved == _unsaved) return;   // as shown
    _plan = std::make_unique<Acp::EditPlan>(plan);
    _unsaved = unsaved;
    MCComparison *old = _comparison;
    _comparison = c;
    if (c) {
        [self titleComparison:c];
        const uint64_t mine = _showing;
        __weak MCConversationAsk *weakSelf = self;
        c.onAsk = ^(BOOL allowed) {
            MCConversationAsk *s = weakSelf;
            if (s && s->_showing == mine) [s answerAllowing:allowed];
        };
    }
    if (!first) [self settle];
    [self draw];
    if (first && c) [_host showAskComparison:c];
    else if (old && c) [_host replaceAskComparison:old with:c];
    else if (old) [_host closeAskComparison:old];
    else if (c) [_host showAskComparison:c];
}

- (void)filesMayHaveChanged {
    if (_closed || !_showing || ![self isEdit] || !_plan) return;
    [self readAgain];
}

- (void)showChange {
    if (_comparison) [_host showAskComparison:_comparison];
}

// ----------------------------------------------------------------- presses
// A held key, or the second click of a double click whose first click was
// for the request before.
static BOOL Repeated(void) {
    NSEvent *e = NSApp.currentEvent;
    if (e.type == NSEventTypeKeyDown) return e.isARepeat;
    if (e.type == NSEventTypeLeftMouseUp || e.type == NSEventTypeLeftMouseDown)
        return e.clickCount > 1;
    return NO;
}

- (void)allow {
    if (_bar.hasReason) {
        // Command+Return in the reason field must not allow what the user
        // is writing against.
        _bar.note = @"A reason is written: Return denies with it. Clear it to allow with the key.";
        NSBeep();
        return;
    }
    [self answerAllowing:YES];
}
- (void)deny { [self answerAllowing:NO]; }

- (void)answerAllowing:(BOOL)allows {
    if (!_showing) return;
    const Acp::AskText text = Acp::askText(_ask, _plan.get(), _unsaved);
    const Acp::AskButton *b = text.primary(allows);
    if (b) [self press:b->optionId];
    else NSBeep();   // the agent offered no such option: its other buttons
}

- (void)press:(const std::string &)optionId {
    if (_closed || !_showing || !_settled || Repeated()) return;
    bool found = false, allows = false;
    for (const Acp::AskButton &b : Acp::askText(_ask, _plan.get(), _unsaved).buttons)
        if (b.optionId == optionId) {
            found = true;
            allows = b.allows;
        }
    if (!found) return;
    const uint64_t mine = _showing;
    const std::string option = optionId;
    if (allows) {
        if (!self.ready) return;
        if ([self isEdit] && ![self stillAsShown]) return;
        // An alert may have been up meanwhile, and the request gone.
        if (_showing != mine) return;
    }
    [_session answer:mine option:option reason:allows ? @"" : _bar.reason];
}

- (NSString *)namesOf:(const std::vector<std::string> &)paths {
    NSMutableArray *names = [NSMutableArray array];
    for (const std::string &p : paths) [names addObject:AKNS(p).lastPathComponent];
    return [names componentsJoinedByString:@", "];
}

// An edit about to be allowed: its unsaved files are saved (the button said
// so), and the change is placed in what is then on disk. NO, with a note
// and the change as it is now, when that is not what was on show.
- (BOOL)stillAsShown {
    const uint64_t mine = _showing;
    const std::vector<std::string> files = Acp::editedFiles(_ask);
    const std::vector<std::string> unsaved = [self unsavedFiles];
    NSString *changed = [NSString stringWithFormat:@"%@ changed since this was shown, so nothing was "
                                                   @"answered. Look again.", [self namesOf:files]];
    if (unsaved != _unsaved || ![self shownIsNow]) {
        _bar.note = changed;
        [self readAgain];
        return NO;
    }
    if (unsaved.empty()) return YES;
    for (const std::string &p : unsaved) {
        const BOOL saved = [_host saveAskedFile:AKNS(p)];
        if (_closed || _showing != mine) return NO;   // gone while an alert was up
        if (saved) continue;
        _bar.note = [NSString stringWithFormat:@"%@ was not saved, so nothing was allowed.",
                                               [self namesOf:{p}]];
        [self readAgain];
        return NO;
    }
    if ([self unsavedFiles].empty() && [self shownIsNow]) return YES;
    _bar.note = changed;
    [self readAgain];
    return NO;
}

- (BOOL)shownIsNow {
    if (!_plan) return NO;
    if (_ask.path.empty()) return YES;   // several files: the changes alone are shown
    NSString *path = AKNS(_ask.path);
    return Acp::placeEdit(_ask, ReadFile(path, [_host unsavedTextOfAskedFile:path])) == *_plan;
}

- (void)stopTurn {
    if (!_closed && _showing) [_session cancel];
}

- (void)close {
    _closed = YES;
    _showing = 0;
    _reads++;
    _settles++;
    _comparison.onAsk = nil;
    _comparison = nil;
    _bar.onOption = nil;
    _bar.onReasonReturn = nil;
    _bar.onReasonChange = nil;
    _bar.onShowChange = nil;
    _bar.onStop = nil;
    _bar.hidden = YES;
}

@end
