// EditorController+Conversation.mm — EditorController: the Antigravity
// Conversation pane (View > Antigravity Conversation, Control+Command+I;
// ConversationPane.h) in the browser pane's place, beside the editor. The
// pane and its session (ConversationSession.h) are made when it is first
// opened, which starts the agent; closing the window stops it. The slot is
// the browser's: showing the pane hides the browser, and the browser shown
// later takes the slot over the pane, which comes back when the browser
// goes. It has a width of its own, kept with the window's session
// (sideFraction); the rest follows the browser's rules
// (EditorController+Layout.mm: the bar between it and the editor, Maximize
// Pane). Its agent is stopped after agent.conversation-idle-minutes with
// nothing to do, and the next message starts it (ConversationSession.h).
//
// A message's Markdown is drawn by the window's own renderer, and what a
// click in the conversation opens (a file at its lines, a web page by
// browser.open-in, a finished edit's comparison) is opened here.
//
// Its permission requests are MCConversationAsk's (ConversationAsk.h); here
// is what the window does for it: the comparison's tab, unsaved files, and
// Command+Return and Command+Delete, which answer only while the pane or
// that comparison has the keyboard (askHasKeyboardAt:, which Keymap.mm asks).
//
// Which conversation it is: New Conversation, Open Past Conversation… (the
// folder's, in the palette), Open in Conversation from the Agents panel, and
// the one the window had before a restart. That one's pane comes back with
// its title, and its agent starts when the box gets the keyboard or a
// message is sent: an agent is a process of its own for each window (agy:
// about a second and its memory), and several windows come back at once.
// Leaving a turn that runs, or a message not sent, is asked about first.
// The pane says its state to the attention board (TerminalAttention.h).
//
// The chips of the next message are MCConversationContext's
// (ConversationContext.h); here are the editor's selection and files' texts
// for it, and Option+K.
#import "EditorController+ConversationIvars.h"
#import "AppSettings.h"
#import "ConversationAskBar.h"
#import "ConversationContext.h"
#import "ConversationPane.h"
#import "ConversationSession.h"
#import "ConversationTranscript.h"
#import "PalettePanel.h"
#import "TerminalAttention.h"
#import "TreeDetails.h"   // MCCompactAge

#include "AgentHarness.h"
#include "AgentTranscript.h"   // parseTime
#include "IdeLink.h"   // mentionLines

@implementation EditorController (Conversation)

- (MCConversationSession *)conversationSession { return _conversation; }
- (MCConversationPane *)conversationPane { return _conversationPane; }
- (MCConversationAsk *)conversationAsk { return _conversationAsk; }
- (MCConversationContext *)conversationContext { return _conversationContext; }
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
    _conversationPane.transcript.host = self;
    _conversationPane.hidden = YES;
    __weak MCConversationPane *weakPane = _conversationPane;
    _conversationAsk = [[MCConversationAsk alloc] initWithSession:_conversation host:self];
    _conversationPane.askBar = _conversationAsk.bar;
    _conversationContext = [[MCConversationContext alloc] initWithSession:_conversation host:self];
    _conversationContext.pane = _conversationPane;
    __weak MCConversationAsk *weakAsk = _conversationAsk;
    __weak EditorController *weakSelf = self;
    _conversationNumber = [[MCTerminalAttention shared] takePaneNumber];
    if (!_conversationRecord.id.empty())
        [_conversation restore:{_conversationRecord.id, _conversationRecord.title,
                                _conversationRecord.cwd}];
    _conversation.hasDraft = ^BOOL { return [weakPane hasDraft]; };
    _conversation.onChange = ^{
        [weakAsk sessionChanged];
        [weakPane sessionChanged];
        [weakSelf conversationChanged];
    };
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
        ![self leaveMaximizedPaneFor:MCPaneBrowser])
        [self hideConversationPane];
    else
        [self showConversationPane];
}

- (void)hideConversationPane {
    [self leaveMaximizedPaneFor:MCPaneBrowser];
    _conversationWanted = NO;
    [self relayoutRightArea];
    [self collapseRightAreaIfEmpty];
    [self focusAfterClosingPanel];
    if (self.hintsVisible) [self updateHints];
    [self saveSession];
}

- (void)showConversationPane {
    const BOOL fresh = _conversationPane == nil;
    [self leaveMaximizedPaneFor:MCPaneBrowser];
    [self setConversationShown:YES];
    [self showRightArea];
    [self relayoutRightArea];
    [_conversationPane redraw];
    [_conversationPane focusComposer];
    if (fresh) [_conversation start];
    if (self.hintsVisible) [self updateHints];
    [self conversationLookedAt];
    [self saveSession];
}

- (void)layoutConversationIn:(NSRect)rect shown:(BOOL)shown {
    if (!_conversationPane) return;
    _conversationPane.hidden = !shown;
    if (!shown) return;
    if (!NSEqualRects(_conversationPane.frame, rect)) _conversationPane.frame = rect;
    [_conversationContext editorChanged];   // what it missed while hidden
}

- (CGFloat)conversationFraction {
    return _conversationFraction > 0 ? _conversationFraction : 0.5;
}

- (CGFloat)sideFraction {
    return [self conversationShown] ? [self conversationFraction] : self.browserFraction;
}

- (void)setSideFraction:(CGFloat)fraction {
    if ([self conversationShown]) _conversationFraction = fraction;
    else self.browserFraction = fraction;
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
    if (_conversationNumber) [[MCTerminalAttention shared] paneClosed:_conversationNumber];
    [_conversationAsk close];
    [_conversation close];
}

// ---------------------------------------------------- which conversation
static NSString *ConversationText(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}

- (NSInteger)conversationNumber { return _conversationNumber; }

- (TabSessions::Conversation)conversationRecord {
    TabSessions::Conversation c = _conversationRecord;
    if (_conversationRecalled) return c;   // not put back yet
    if (_conversation) {
        const Acp::SavedSession now = _conversation.model.saved();
        c.id = now.id;
        c.title = now.title;
        c.cwd = now.cwd == (self.rootPath.UTF8String ?: "") ? "" : now.cwd;
    }
    c.shown = _conversationWanted;
    c.fraction = _conversationFraction;
    return c;
}

// The window whose conversation is that session, made or yet to be.
static EditorController *WindowWithSession(const std::string &sessionId) {
    if (sessionId.empty()) return nil;
    for (NSWindow *w in NSApp.windows) {
        if (![w.delegate isKindOfClass:EditorController.class]) continue;
        EditorController *c = (EditorController *)w.delegate;
        if (!c->_closing && [c conversationRecord].id == sessionId) return c;
    }
    return nil;
}

- (void)recallConversation:(const TabSessions::Conversation &)c {
    if (_conversationPane || c.empty()) return;
    _conversationRecord = c;
    _conversationRecalled = YES;
}

- (void)restoreConversation {
    if (!_conversationRecalled) return;
    _conversationRecalled = NO;
    const TabSessions::Conversation c = _conversationRecord;
    // Its own width, whichever window has the conversation.
    if (c.fraction > 0.05 && c.fraction < 0.95) _conversationFraction = c.fraction;
    // Two windows on one folder: the conversation is the one's that has it,
    // since two agents would write one session.
    _conversationRecord = TabSessions::Conversation();   // not this window's yet
    if (WindowWithSession(c.id)) return;
    _conversationRecord = c;
    _conversationRecord.shown = NO;
    if (!c.shown || !MCConversationAvailable()) return;
    [self makeConversationPane];
    _conversationWanted = YES;   // a browser that came back too is over it
    [self showRightArea];
    [self relayoutRightArea];
    [_conversationPane redraw];
}

// After every line of the agent's and every press: the board, the session's
// record when it is another conversation or title, and the list waited for.
- (void)conversationChanged {
    const Acp::Pane &m = _conversation.model;
    const Acp::PaneNews news = m.news();
    [[MCTerminalAttention shared]
             pane:_conversationNumber
               is:news == Acp::PaneNews::Waiting ? MCAttentionWaiting
                  : news == Acp::PaneNews::Done  ? MCAttentionDone
                                                 : MCAttentionNone
          message:news == Acp::PaneNews::Waiting ? ConversationText(m.status()) : @""
          session:ConversationText(m.sessionId())
              cwd:ConversationText(m.folder())];
    [self conversationLookedAt];
    const TabSessions::Conversation now = [self conversationRecord];
    if (now.id != _conversationRecord.id || now.title != _conversationRecord.title) {
        _conversationRecord = now;
        [self saveSession];
    }
    if (_pastWanted && m.past().state != Acp::PastList::State::Loading) {
        _pastWanted = NO;
        [self showPastConversations];
    }
}

- (void)conversationLookedAt {
    if (_conversationNumber && [self conversationShown] && self.window.isKeyWindow)
        [[MCTerminalAttention shared] paneSeen:_conversationNumber];
}

// Whether to go to another conversation: asked when something would be lost.
- (BOOL)mayLeaveConversation {
    const std::string warning = _conversation ? _conversation.model.switchWarning() : "";
    if (warning.empty()) return YES;
    NSAlert *a = [NSAlert new];
    a.messageText = @"Leave this conversation?";
    a.informativeText = ConversationText(warning);
    [a addButtonWithTitle:@"Leave"];
    [a addButtonWithTitle:@"Cancel"];
    return [a runModal] == NSAlertFirstButtonReturn;
}

- (void)newConversation:(id)sender {
    (void)sender;
    if (!MCConversationAvailable() || ![self mayLeaveConversation]) return;
    [self makeConversationPane];
    _conversation.folder = self.rootPath;
    [_conversation newConversation];
    [self showConversationPane];
}

- (void)openConversation:(const Acp::SavedSession &)saved {
    EditorController *has = WindowWithSession(saved.id);
    if (has && has != self) {
        [has.window makeKeyAndOrderFront:nil];
        [has showConversationPane];
        return;
    }
    if (!has && ![self mayLeaveConversation]) return;
    [self makeConversationPane];
    if (!has) [_conversation open:saved];
    [self showConversationPane];
}

- (BOOL)canOpenInConversation:(MCAgentWork *)session {
    return MCConversationAvailable() && ![self remoteWorkspace] &&
           [session.agent isEqualToString:
               ConversationText(AgentHarness::info([AppSettings shared].settings.agentKind()).name)];
}

- (void)openInConversation:(MCAgentWork *)session {
    NSString *title = session.title.length ? session.title : session.name;
    [self openConversation:{session.sessionId.UTF8String ?: "", title.UTF8String ?: "",
                            session.cwd.UTF8String ?: ""}];
}

// The agent's list for the folder, in the palette once it has answered.
- (void)openPastConversation:(id)sender {
    (void)sender;
    if (!MCConversationAvailable()) return;
    [self showConversationPane];
    _conversation.folder = self.rootPath;
    _pastWanted = YES;
    [_conversation listPast];
}

- (void)showPastConversations {
    if (!self.window) return;
    const Acp::Pane &m = _conversation.model;
    const Acp::PastList &past = m.past();
    std::vector<Acp::SavedSession> sessions;
    NSMutableArray<NSString *> *labels = [NSMutableArray array], *details = [NSMutableArray array];
    NSDate *now = NSDate.date;
    for (const Acp::SessionSummary &s : past.sessions) {
        if (s.sessionId == m.sessionId()) continue;   // on show
        sessions.push_back({s.sessionId, s.title, s.cwd});
        [labels addObject:s.title.empty() ? @"Untitled conversation" : ConversationText(s.title)];
        NSMutableArray<NSString *> *more = [NSMutableArray array];
        if (WindowWithSession(s.sessionId)) [more addObject:@"open in another window"];
        NSString *cwd = ConversationText(s.cwd);
        if (cwd.length && ![cwd.stringByResolvingSymlinksInPath
                              isEqualToString:self.rootPath.stringByResolvingSymlinksInPath])
            [more addObject:cwd.lastPathComponent];
        const double when = AgentTranscript::parseTime(s.updatedAt);
        if (when > 0) [more addObject:MCCompactAge([NSDate dateWithTimeIntervalSince1970:when], now)];
        [details addObject:[more componentsJoinedByString:@" · "]];
    }
    MCPalettePick *pick = [MCPalettePick new];
    pick.placeholder = @"Select a past conversation to open";
    pick.labels = labels;
    pick.details = details;
    pick.emptyText = labels.count            ? @"No conversation matches"
                     : past.message.empty()  ? @"No other past conversations in this folder."
                                             : ConversationText(past.message);
    __weak EditorController *weakSelf = self;
    pick.choose = ^(NSInteger i) {
        if (i >= 0 && (size_t)i < sessions.size()) [weakSelf openConversation:sessions[(size_t)i]];
    };
    MCPaletteContext *ctx = [MCPaletteContext new];
    ctx.pick = pick;
    MCShowPalette(self.window, @"", ctx);
}

// Command+. with the keyboard in the pane, or in a request's comparison.
- (void)stopAgentTurn:(id)sender {
    (void)sender;
    [_conversation cancel];
    [_conversationPane redraw];
}

// --------------------------------------------------------- the conversation
- (NSAttributedString *)conversationMarkdown:(const std::vector<MdRun> &)runs
                                        from:(size_t)from
                                          to:(size_t)to {
    return [self markdownFragmentForRuns:runs from:from to:to width:600];
}

- (void)openConversationLink:(const Acp::LinkTarget &)target {
    MCTermLink *link = [MCTermLink new];
    if (target.kind == Acp::LinkTarget::Kind::Web) {
        link.isURL = YES;
        link.target = ConversationText(target.url);
        [self openTerminalLink:link];
        return;
    }
    if (target.kind != Acp::LinkTarget::Kind::File) return;
    link.target = ConversationText(target.path).stringByExpandingTildeInPath.stringByStandardizingPath;
    BOOL folder = NO;
    if (!link.target.isAbsolutePath ||
        ![NSFileManager.defaultManager fileExistsAtPath:link.target isDirectory:&folder]) {
        [self showStatusNote:[NSString stringWithFormat:@"%@ is not there",
                              [link.target stringByAbbreviatingWithTildeInPath]]];
        return;
    }
    // A pipe or a device named by an agent would never finish being read.
    NSString *type = [NSFileManager.defaultManager
        attributesOfItemAtPath:link.target.stringByResolvingSymlinksInPath error:nil].fileType;
    if (!folder && ![type isEqualToString:NSFileTypeRegular]) {
        [self showStatusNote:[NSString stringWithFormat:@"%@ is not a file",
                              [link.target stringByAbbreviatingWithTildeInPath]]];
        return;
    }
    link.isDirectory = folder;
    link.line = target.line;
    [self openTerminalLink:link];
    // Its lines selected, when it names more than one and they are on show.
    if (folder || target.endLine <= target.line || self.previewMode || ![self canGoToLine] ||
        ![self.currentPath.stringByResolvingSymlinksInPath
            isEqualToString:link.target.stringByResolvingSymlinksInPath])
        return;
    NSString *text = self.textView.string;
    const NSUInteger start = self.textView.selectedRange.location;
    NSUInteger end = start;
    for (int l = target.line; l <= target.endLine && end < text.length; ++l)
        end = NSMaxRange([text lineRangeForRange:NSMakeRange(end, 0)]);
    if (end > start) self.textView.selectedRange = NSMakeRange(start, end - start);
}

// A finished edit: the whole file before and after it, as the agent said
// them, in a tab that asks nothing (no askPrompt and no decisionPrompt).
- (void)openConversationChange:(const Acp::Diff &)change
                          path:(const std::string &)path
                           key:(uint64_t)key
                         index:(size_t)index {
    if (!_conversationChanges) _conversationChanges = [NSMapTable strongToWeakObjectsMapTable];
    NSString *which = [NSString stringWithFormat:@"%llu/%zu", (unsigned long long)key, index];
    MCComparison *c = [_conversationChanges objectForKey:which];
    if ([self tabOfComparison:c]) {
        [self showAskComparison:c];
        return;
    }
    const std::string &folder = _conversation.model.folder();
    NSString *shown = ConversationText(Acp::shownPath(path, folder));
    NSString *agent = _conversation.model.agent().name.empty()
                          ? @"Antigravity" : ConversationText(_conversation.model.agent().name);
    c = [MCComparison new];
    c.leftText = ConversationText(change.oldText);
    c.rightText = ConversationText(change.newText);
    // The side first: a narrow pane cuts a label's middle.
    c.leftLabel = change.hasOld ? [@"Before: " stringByAppendingString:shown] : @"Before: no file";
    c.rightLabel = [@"After: " stringByAppendingString:shown];
    c.title = [NSString stringWithFormat:@"%@ (edited by %@)", shown.lastPathComponent, agent];
    c.path = ConversationText(path);
    [_conversationChanges setObject:c forKey:which];
    // The comparisons' preview tab, unless a request that waits has it.
    const BOOL asked = [self tabOfComparison:_conversationAsk.comparison] != nil;
    [self showComparison:c preview:!asked quiet:NO];
}

// ---------------------------------------------------- the next message
// Every window's tab of the file with unsaved changes: the agent writes the
// file whichever window has it open.
static void EachUnsavedTab(NSString *path, void (^found)(EditorController *c, MCTab *t)) {
    NSString *real = path.stringByResolvingSymlinksInPath;
    for (NSWindow *w in NSApp.windows) {
        if (![w.delegate isKindOfClass:EditorController.class]) continue;
        EditorController *c = (EditorController *)w.delegate;
        for (MCTab *t in [c tabs])
            if (t.dirty && t.currentPath &&
                [t.currentPath.stringByResolvingSymlinksInPath isEqualToString:real])
                found(c, t);
    }
}

static std::u16string Units(NSString *s) {
    std::u16string u(s.length, u'\0');
    if (s.length) [s getCharacters:reinterpret_cast<unichar *>(&u[0]) range:NSMakeRange(0, s.length)];
    return u;
}

- (void)conversationSelectionChanged {
    if (_conversationPane && !_conversationPane.hidden) [_conversationContext editorChanged];
}

- (Acp::Draft::Selection)conversationSelection {
    Acp::Draft::Selection out;
    NSTextView *tv = self.textView;
    NSString *s = tv.string;
    const NSRange r = tv.selectedRange;
    // In a window over SSH the file is the host's, and the agent runs here.
    if (!_activeTab || !self.canGoToLine || self.previewMode || [self remoteWorkspace] ||
        NSMaxRange(r) > s.length)
        return out;
    out.path = self.currentPath.UTF8String ?: "";
    out.start = r.location;
    out.end = NSMaxRange(r);
    out.generation = _activeTab.textGeneration;
    out.unsaved = _activeTab.dirty;
    if (!r.length) return out;
    NSDictionary *start = MCLineColumn(s, out.start, self.gutter), *end = MCLineColumn(s, out.end, self.gutter);
    const IdeLink::MentionLines lines =
        IdeLink::mentionLines([start[@"line"] intValue], [start[@"column"] intValue],
                              [end[@"line"] intValue], [end[@"column"] intValue]);
    out.first = lines.start;
    out.last = lines.end;
    return out;
}

- (Acp::FileText)conversationTextOf:(const Acp::Attachment &)a {
    Acp::FileText f;
    NSString *path = ConversationText(a.path);
    __block MCTab *open = nil;
    EachUnsavedTab(path, ^(EditorController *c, MCTab *t) {
        if (!open && ![c remoteWorkspace]) open = t;   // over SSH: another machine's file
    });
    if (open) {
        f.read = f.unsaved = true;
        f.text = Units(open.sourceText ?: @"");
        f.saved = Units(open.savedText ?: @"");
        return f;
    }
    if (a.first <= 0) return f;   // the whole file, as it is on disk
    NSString *real = path.stringByResolvingSymlinksInPath, *text = nil;
    for (MCTab *t in [self tabs])
        if (t.hasSourceText && [t.currentPath.stringByResolvingSymlinksInPath isEqualToString:real])
            text = t.sourceText;
    if (!text) text = MCReadDiskText(path, 16ull << 20).text;
    if (!text) return f;
    f.read = true;
    f.text = Units(text);
    return f;
}

- (NSString *)conversationListsFolder {
    return self.hasNoFolder || [self remoteWorkspace] ? nil : self.rootPath;
}

- (BOOL)mentionInConversation {
    if (!_conversationPane || _conversationPane.hidden || [self remoteWorkspace] ||
        AgentHarness::acpArguments([AppSettings shared].settings.agentKind()).empty())
        return NO;
    if (!_activeTab || !self.canGoToLine) {
        NSBeep();
        [self showStatusNote:@"Nothing to add: no file is on show"];
        return YES;
    }
    const Acp::Draft::Selection s = [self conversationSelection];
    const BOOL lines = s.end > s.start;
    [_conversationContext addFile:self.currentPath first:lines ? s.first : 0 last:lines ? s.last : 0];
    if (_conversationPane.asking)
        [self showStatusNote:[NSString stringWithFormat:@"%@ goes with your next message",
                              self.currentPath.lastPathComponent]];
    else
        [_conversationPane focusComposer];
    return YES;
}

// ----------------------------------------------------- permission requests
// Whether that comparison's own view has the keyboard now.
- (BOOL)comparisonHasKeyboard:(MCComparison *)c {
    NSResponder *fr = self.window.firstResponder;
    return c && !self.compareView.hidden && self.compareView.comparison == c &&
           [fr isKindOfClass:NSView.class] && [(NSView *)fr isDescendantOf:self.compareView];
}

- (BOOL)askHasKeyboardAt:(NSResponder *)responder {
    if (!_conversationAsk.showing || ![responder isKindOfClass:NSView.class]) return NO;
    NSView *v = (NSView *)responder;
    if ([v isKindOfClass:NSTextView.class] && ((NSTextView *)v).isEditable) {
        // The reason's field editor; any other text field keeps its keys.
        return ((NSTextView *)v).isFieldEditor &&
               ((NSTextView *)v).delegate == (id)_conversationAsk.bar.reasonField;
    }
    if (_conversationPane && !_conversationPane.hidden && [v isDescendantOf:_conversationPane])
        return YES;
    return v == self.window.firstResponder && [self comparisonHasKeyboard:_conversationAsk.comparison];
}

- (BOOL)validateAskCommand:(NSMenuItem *)item {
    NSResponder *fr = self.window.firstResponder;
    if (![self askHasKeyboardAt:fr]) return NO;
    // Command+Delete in the reason with text in it deletes text, as in any
    // field.
    if (item.action == @selector(denyAgentRequest:) && [fr isKindOfClass:NSTextView.class] &&
        ((NSTextView *)fr).isEditable)
        return ((NSTextView *)fr).string.length == 0;
    return YES;
}

- (void)allowAgentRequest:(id)sender {
    (void)sender;
    [_conversationAsk allow];
}
- (void)denyAgentRequest:(id)sender {
    (void)sender;
    [_conversationAsk deny];
}

- (void)askBarShown:(BOOL)shown {
    _conversationPane.asking = shown;
    if (shown && ![self conversationShown])
        [self showStatusNote:@"Antigravity waits for your answer in its conversation"];
    if (self.hintsVisible) [self updateHints];
}

- (MCTab *)tabOfComparison:(MCComparison *)c {
    for (MCTab *t in [self tabs])
        if (c && t.comparison == c) return t;
    return nil;
}

- (void)showAskComparison:(MCComparison *)comparison {
    MCTab *open = [self tabOfComparison:comparison];
    if (!open) {
        [self showComparison:comparison preview:YES quiet:YES];
        return;
    }
    [self keepKeyboardDuring:^{
        [self revealEditor];
        [self activateTab:open];
    }];
}

- (void)replaceAskComparison:(MCComparison *)old with:(MCComparison *)comparison {
    MCTab *t = [self tabOfComparison:old];
    if (!t) return;
    t.comparison = comparison;
    if (self.compareView.comparison != old) return;
    const NSPoint at = self.compareView.scrollOrigin;
    self.compareView.comparison = comparison;
    self.compareView.scrollOrigin = at;
}

// Its tab goes, in either group. A keyboard that was in it goes to the
// pane, so the next Command+Return cannot land in the file shown instead.
- (void)closeAskComparison:(MCComparison *)comparison {
    MCTab *t = [self tabOfComparison:comparison];
    if (!t) return;
    const BOOL had = [self comparisonHasKeyboard:comparison];
    if (had) [self closeTabEverywhere:t prompt:NO];
    else [self keepKeyboardDuring:^{ [self closeTabEverywhere:t prompt:NO]; }];
    if (had && [self conversationShown]) [self focusConversation];
}

- (NSString *)unsavedTextOfAskedFile:(NSString *)path {
    __block NSString *text = nil;
    EachUnsavedTab(path, ^(EditorController *c, MCTab *t) {
        (void)c;
        if (!text) text = [t.sourceText copy] ?: @"";
    });
    return text;
}

- (BOOL)saveAskedFile:(NSString *)path {
    __block BOOL ok = YES;
    EachUnsavedTab(path, ^(EditorController *c, MCTab *t) {
        if (ok) ok = [c saveTab:t] && !t.dirty;
    });
    return ok;
}

- (void)askedFilesMayHaveChanged {
    [self conversationSelectionChanged];
    if (!_conversationAsk.showing || _askLookScheduled) return;
    _askLookScheduled = YES;
    __weak EditorController *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 5), dispatch_get_main_queue(), ^{
        EditorController *s = weakSelf;
        if (!s) return;
        s->_askLookScheduled = NO;
        [s->_conversationAsk filesMayHaveChanged];
    });
}

@end
