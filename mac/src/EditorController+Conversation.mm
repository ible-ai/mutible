// EditorController+Conversation.mm — EditorController: the Antigravity
// Conversation pane (View > Antigravity Conversation, Control+Command+I;
// ConversationPane.h) in the browser pane's place, beside the editor. The
// pane and its session (ConversationSession.h) are made when it is first
// opened, which starts the agent; closing the window stops it. The slot is
// the browser's: showing the pane hides the browser, and the browser shown
// later takes the slot over the pane, which comes back when the browser
// goes. The rest follows the browser's rules (EditorController+Layout.mm:
// its width, the bar between it and the editor, Maximize Pane).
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

#include "AgentHarness.h"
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
    _conversation.onChange = ^{
        [weakAsk sessionChanged];
        [weakPane sessionChanged];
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
    [_conversationContext editorChanged];   // what it missed while hidden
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
    [_conversationAsk close];
    [_conversation close];
}

// --------------------------------------------------------- the conversation
- (NSAttributedString *)conversationMarkdown:(const std::vector<MdRun> &)runs
                                        from:(size_t)from
                                          to:(size_t)to {
    return [self markdownFragmentForRuns:runs from:from to:to width:600];
}

static NSString *ConversationText(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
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
