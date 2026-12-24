// GraphvizPage.mm — see GraphvizPage.h.
#import "GraphvizPage.h"
#import "AppSettings.h"
#import "Browser.h"   // MCWebView
#import "GraphvizDraw.h"
#import "PageZoom.h"  // MCZoomStep
#include "GraphvizRender.h"

static NSString *NSFromStd(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}

static NSString *MCHexColor(NSColor *c) {
    NSColor *rgb = [c colorUsingColorSpace:NSColorSpace.sRGBColorSpace] ?: NSColor.grayColor;
    return [NSString stringWithFormat:@"#%02X%02X%02X", (int)lround(rgb.redComponent * 255),
                                      (int)lround(rgb.greenComponent * 255), (int)lround(rgb.blueComponent * 255)];
}

// The page's script, in a world of its own: putting the SVG in, listing
// its objects, outlining one, and passing clicks on.
static NSString *const kPageScript =
    @"(function () {\n"
    @"  const box = () => document.getElementById('mc-graph');\n"
    @"  window.mcSetSvg = function (svg) { box().innerHTML = svg; return !!box().querySelector('svg'); };\n"
    @"  window.mcClear = function () { box().innerHTML = ''; };\n"
    @"  window.mcItems = function () {\n"
    @"    const out = [];\n"
    @"    box().querySelectorAll('g.node, g.edge, g.cluster').forEach(e => {\n"
    @"      const t = e.querySelector(':scope > title');\n"
    @"      const kind = e.classList.contains('node') ? 'node' : e.classList.contains('edge') ? 'edge' : 'cluster';\n"
    @"      out.push([kind, t ? t.textContent : '', e.id || '']);\n"
    @"    });\n"
    @"    return out;\n"
    @"  };\n"
    @"  window.mcHighlight = function (id, accent) {\n"
    @"    document.documentElement.style.setProperty('--mc-hl', accent);\n"
    @"    box().querySelectorAll('.mc-hl').forEach(e => e.classList.remove('mc-hl'));\n"
    @"    const e = id ? document.getElementById(id) : null;\n"
    @"    if (!e) return false;\n"
    @"    e.classList.add('mc-hl');\n"
    @"    const r = e.getBoundingClientRect();\n"
    @"    if (r.top < 0 || r.left < 0 || r.bottom > innerHeight || r.right > innerWidth)\n"
    @"      e.scrollIntoView({block: 'center', inline: 'center'});\n"
    @"    return true;\n"
    @"  };\n"
    @"  document.addEventListener('click', ev => {\n"
    @"    const t = ev.target;\n"
    @"    if (!t || !t.closest) return;\n"
    @"    if (t.closest('a')) ev.preventDefault();\n"
    @"    const e = t.closest('g.node, g.edge, g.cluster');\n"
    @"    if (e) window.webkit.messageHandlers.mutible.postMessage({id: e.id || '', meta: !!ev.metaKey});\n"
    @"  }, true);\n"
    @"})();\n";

static NSString *const kPageHtml =
    @"<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
    @"<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'\">"
    @"<style>"
    @":root{--mc-hl:#4DAAFC}"
    @"html,body{margin:0;padding:0;background:transparent}"
    @"#mc-graph{box-sizing:border-box;padding:24px;min-width:100%;width:max-content}"
    @"#mc-graph svg{display:block;margin:0 auto}"
    @"g.mc-hl polygon,g.mc-hl ellipse,g.mc-hl path,g.mc-hl polyline,g.mc-hl rect,g.mc-hl circle"
    @"{stroke:var(--mc-hl)!important;stroke-width:3px!important}"
    @"</style></head><body><div id=\"mc-graph\"></div></body></html>";

// Holds the page weakly: WebKit keeps its message handler.
@interface MCGraphvizMessages : NSObject <WKScriptMessageHandler>
@property(nonatomic, weak) MCGraphvizPage *page;
@end

@interface MCGraphvizPage () <WKNavigationDelegate, NSTextViewDelegate>
- (void)clicked:(NSDictionary *)message;
@end

@implementation MCGraphvizMessages
- (void)userContentController:(WKUserContentController *)controller
      didReceiveScriptMessage:(WKScriptMessage *)message {
    if ([message.body isKindOfClass:NSDictionary.class]) [self.page clicked:message.body];
}
@end

@implementation MCGraphvizPage {
    MCWebView *_web;
    NSTextView *_noteView;
    BOOL _making, _pageReady;
    NSString *_wanted;         // the source asked for last
    NSString *_rawSvg;         // the drawer's SVG on show
    NSString *_drawnSource;
    NSString *_pendingSvg;     // themed, waiting for the page to load
    BOOL _drawing, _again;
    NSString *_note, *_noteText, *_noteLink;
    NSString *_highlighted;
    Dot::Target _hlTarget;
    std::vector<std::pair<std::string, Dot::Target>> _matched;
    NSUInteger _shown;
    id _settingsObserver, _downloadObserver;
}

- (instancetype)initWithFrame:(NSRect)frame {
    if ((self = [super initWithFrame:frame])) {
        _noteView = [[NSTextView alloc] initWithFrame:NSMakeRect(0, 0, frame.size.width, 0)];
        _noteView.editable = NO;
        _noteView.selectable = YES;
        _noteView.drawsBackground = NO;
        _noteView.textContainerInset = NSMakeSize(12, 6);
        _noteView.delegate = self;
        _noteView.hidden = YES;
        [self addSubview:_noteView];
        __weak MCGraphvizPage *weakSelf = self;
        _settingsObserver = [[NSNotificationCenter defaultCenter]
            addObserverForName:MCSettingsDidChangeNotification object:nil queue:nil
                    usingBlock:^(NSNotification *n) {
                        (void)n;
                        [weakSelf settingsChanged];
                    }];
        _downloadObserver = [[NSNotificationCenter defaultCenter]
            addObserverForName:MCGraphvizDownloadedNotification object:nil queue:nil
                    usingBlock:^(NSNotification *n) {
                        (void)n;
                        [weakSelf redraw];
                    }];
    }
    return self;
}

- (void)dealloc {
    [[NSNotificationCenter defaultCenter] removeObserver:_settingsObserver];
    [[NSNotificationCenter defaultCenter] removeObserver:_downloadObserver];
}

- (BOOL)isFlipped { return YES; }

- (void)drawRect:(NSRect)dirty {
    [[[AppSettings shared] background:Surface::Editor] setFill];
    NSRectFill(dirty);
}

- (WKWebView *)webView { return _web; }
- (NSTextView *)noteView { return _noteView; }
- (NSString *)drawnSource { return _drawnSource; }
- (NSString *)note { return _note; }
- (NSString *)highlighted { return _highlighted; }
- (NSUInteger)shown { return _shown; }
- (const std::vector<std::pair<std::string, Dot::Target>> &)matched { return _matched; }

// ----------------------------------------------------------- the view
- (void)makeWebView {
    if (_web || _making) return;
    _making = YES;
    NSString *rules = @"[{\"trigger\":{\"url-filter\":\".*\",\"resource-type\":[\"image\","
                      @"\"style-sheet\",\"script\",\"font\",\"raw\",\"svg-document\",\"media\","
                      @"\"popup\"]},\"action\":{\"type\":\"block\"}}]";
    __weak MCGraphvizPage *weakSelf = self;
    [WKContentRuleListStore.defaultStore
        compileContentRuleListForIdentifier:@"mutible-graphviz-page-no-loads"
                     encodedContentRuleList:rules
                          completionHandler:^(WKContentRuleList *list, NSError *error) {
        (void)error;
        [weakSelf madeRules:list];
    }];
}

- (void)madeRules:(WKContentRuleList *)list {
    WKWebViewConfiguration *config = [WKWebViewConfiguration new];
    config.websiteDataStore = WKWebsiteDataStore.nonPersistentDataStore;
    if (list) [config.userContentController addContentRuleList:list];
    WKContentWorld *world = WKContentWorld.defaultClientWorld;
    [config.userContentController addUserScript:[[WKUserScript alloc]
        initWithSource:kPageScript injectionTime:WKUserScriptInjectionTimeAtDocumentEnd
      forMainFrameOnly:YES inContentWorld:world]];
    MCGraphvizMessages *messages = [MCGraphvizMessages new];
    messages.page = self;
    [config.userContentController addScriptMessageHandler:messages contentWorld:world name:@"mutible"];
    _web = [[MCWebView alloc] initWithFrame:self.bounds configuration:config];
    @try {
        [_web setValue:@NO forKey:@"drawsBackground"];   // the editor's background shows
    } @catch (NSException *e) {
        (void)e;
    }
    _web.allowsMagnification = YES;
    _web.navigationDelegate = self;
    [self addSubview:_web positioned:NSWindowBelow relativeTo:_noteView];
    [self layoutPage];
    [_web loadHTMLString:kPageHtml baseURL:nil];
}

- (void)webView:(WKWebView *)webView
    decidePolicyForNavigationAction:(WKNavigationAction *)action
                    decisionHandler:(void (^)(WKNavigationActionPolicy))decisionHandler {
    // Only the empty page, loaded from a string.
    NSString *scheme = action.request.URL.scheme.lowercaseString;
    const BOOL blank = !_pageReady && (scheme.length == 0 || [scheme isEqualToString:@"about"]);
    decisionHandler(blank ? WKNavigationActionPolicyAllow : WKNavigationActionPolicyCancel);
}

- (void)webView:(WKWebView *)webView didFinishNavigation:(WKNavigation *)navigation {
    if (_pageReady) return;
    _pageReady = YES;
    if (_pendingSvg) {
        NSString *svg = _pendingSvg;
        _pendingSvg = nil;
        [self putThemedSvg:svg];
    }
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)webView {
    // Loaded again, and the picture put back.
    _pageReady = NO;
    if (_rawSvg) _pendingSvg = [self themedSvg:_rawSvg];
    [_web loadHTMLString:kPageHtml baseURL:nil];
}

- (void)setFrameSize:(NSSize)size {
    [super setFrameSize:size];
    [self layoutPage];
}

- (void)layoutPage {
    const NSRect b = self.bounds;
    CGFloat noteH = 0;
    if (!_noteView.hidden) {
        _noteView.frame = NSMakeRect(0, 0, NSWidth(b), 1000);
        [_noteView.layoutManager ensureLayoutForTextContainer:_noteView.textContainer];
        noteH = ceil(NSHeight([_noteView.layoutManager usedRectForTextContainer:_noteView.textContainer]) +
                     2 * _noteView.textContainerInset.height);
        _noteView.frame = NSMakeRect(0, 0, NSWidth(b), noteH);
    }
    _web.frame = NSMakeRect(0, noteH, NSWidth(b), MAX(0, NSHeight(b) - noteH));
}

// ----------------------------------------------------------- the note
- (void)setNote:(NSString *)text link:(NSString *)link {
    NSString *all = text && link ? [text stringByAppendingString:link] : text;
    if ((all == _note || [all isEqualToString:_note]) && _noteView.hidden == (all == nil)) return;
    _note = [all copy];
    _noteText = [text copy];
    _noteLink = [link copy];
    _noteView.hidden = all == nil;
    if (all) {
        NSColor *fg = [[AppSettings shared] text:Surface::Editor];
        NSDictionary *plain = @{NSFontAttributeName: [NSFont systemFontOfSize:12],
                                NSForegroundColorAttributeName: [fg colorWithAlphaComponent:0.75]};
        NSMutableAttributedString *s = [[NSMutableAttributedString alloc] initWithString:text attributes:plain];
        if (link) {
            NSMutableDictionary *a = [plain mutableCopy];
            a[NSLinkAttributeName] = MCGraphvizDownloadLink;
            a[NSForegroundColorAttributeName] = [[AppSettings shared] markdown:MarkdownColor::Link];
            [s appendAttributedString:[[NSAttributedString alloc] initWithString:link attributes:a]];
        }
        [_noteView.textStorage setAttributedString:s];
        _noteView.linkTextAttributes = @{NSForegroundColorAttributeName:
                                             [[AppSettings shared] markdown:MarkdownColor::Link],
                                         NSCursorAttributeName: NSCursor.pointingHandCursor};
    }
    [self layoutPage];
}

- (BOOL)textView:(NSTextView *)textView clickedOnLink:(id)link atIndex:(NSUInteger)charIndex {
    if (![link isEqual:MCGraphvizDownloadLink]) return NO;
    if (!MCGraphvizDownloading()) {
        MCDownloadGraphviz(^(NSString *problem) { (void)problem; });   // the note says how it went
        [self noteMissing];
    }
    return YES;
}

- (BOOL)noteMissing {
    NSString *link = nil;
    NSString *missing = MCGraphvizMissingNote(&link);
    if (missing) [self setNote:missing link:link];
    return missing != nil;
}

// ----------------------------------------------------------- drawing
- (void)showSource:(NSString *)source {
    source = source ?: @"";
    if ([source isEqualToString:_wanted]) return;
    _wanted = [source copy];
    [self draw];
}

- (void)redraw {
    if (!_wanted) return;
    [self draw];
}

- (void)settingsChanged {
    // Another theme, or another engine: drawn again (from memory when it
    // can be), and themed again.
    if (_rawSvg) {
        _pendingSvg = nil;
        [self putSvg:_rawSvg source:_drawnSource];
    }
    if (_note) {   // the note in the new colors
        NSString *text = _noteText, *link = _noteLink;
        _note = nil;
        [self setNote:text link:link];
    }
    [self redraw];
    [self setNeedsDisplay:YES];
}

- (void)draw {
    if (_drawing) {
        _again = YES;
        return;
    }
    NSString *source = _wanted;
    if ([source stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].length == 0) {
        [self setNote:nil link:nil];
        [self putSvg:nil source:nil];
        return;
    }
    if ([self noteMissing]) return;   // the picture from before, if any, stays
    [self makeWebView];
    _drawing = YES;
    __weak MCGraphvizPage *weakSelf = self;
    MCGraphvizDrawSvg(source, ^(NSString *svg, NSString *problem, NSString *drawer) {
        MCGraphvizPage *me = weakSelf;
        if (!me) return;
        me->_drawing = NO;
        if (![source isEqualToString:me->_wanted]) {
            // Typed over, set aside or cleared meanwhile: what is wanted
            // now, if anything, is drawn instead.
            me->_again = NO;
            if (me->_wanted) [me draw];
            return;
        }
        if (svg) {
            [me setNote:nil link:nil];
            [me putSvg:svg source:source];
        } else if (!drawer) {
            [me noteMissing];
        } else {
            const Graphviz::Problem p = Graphviz::problemFrom(problem.UTF8String ?: "");
            NSString *what = NSFromStd(p.message.empty() ? std::string("the graph could not be drawn") : p.message);
            NSString *text = p.line > 0 ? [NSString stringWithFormat:@"Line %d: %@", p.line, what] : what;
            if (me->_rawSvg) text = [text stringByAppendingString:@" (the picture is from before)"];
            [me setNote:text link:nil];
        }
        if (me->_again) {   // asked again meanwhile (another theme, engine or drawer)
            me->_again = NO;
            [me draw];
        }
    });
}

- (NSString *)themedSvg:(NSString *)svg {
    const Settings &cfg = [AppSettings shared].settings;
    const std::string fg = cfg.isDark() ? MCHexColor([[AppSettings shared] text:Surface::Editor]).UTF8String : "";
    return NSFromStd(Graphviz::themed(svg.UTF8String ?: "", fg));
}

- (void)putSvg:(NSString *)svg source:(NSString *)source {
    _rawSvg = [svg copy];
    _drawnSource = [source copy];
    if (!svg) {
        _matched.clear();
        _highlighted = nil;
        _pendingSvg = nil;
        if (_pageReady) [_web callAsyncJavaScript:@"mcClear()" arguments:@{} inFrame:nil
                                   inContentWorld:WKContentWorld.defaultClientWorld completionHandler:nil];
        return;
    }
    NSString *themed = [self themedSvg:svg];
    if (!_pageReady) {
        _pendingSvg = themed;
        [self makeWebView];
        return;
    }
    [self putThemedSvg:themed];
}

- (void)putThemedSvg:(NSString *)themed {
    __weak MCGraphvizPage *weakSelf = self;
    NSString *source = _drawnSource;
    [_web callAsyncJavaScript:@"mcSetSvg(svg); return mcItems();" arguments:@{@"svg": themed}
                      inFrame:nil inContentWorld:WKContentWorld.defaultClientWorld
            completionHandler:^(id result, NSError *error) {
        (void)error;   // an empty list then
        MCGraphvizPage *me = weakSelf;
        if (!me || ![source isEqualToString:me->_drawnSource]) return;
        me->_shown++;
        [me matchItems:[result isKindOfClass:NSArray.class] ? result : @[] source:source];
        [me applyHighlight];
    }];
}

// The SVG's objects, matched to the source they were drawn from.
- (void)matchItems:(NSArray *)items source:(NSString *)source {
    _matched.clear();
    const Dot::Graph g = Dot::parse(source.UTF8String ?: "");
    std::vector<Dot::SvgItem> svgItems;
    std::vector<std::string> ids;
    for (NSArray *it in items) {
        if (![it isKindOfClass:NSArray.class] || it.count < 3) continue;
        Dot::SvgItem si;
        NSString *kind = it[0];
        si.kind = [kind isEqualToString:@"node"] ? Dot::Target::Kind::Node
                : [kind isEqualToString:@"edge"] ? Dot::Target::Kind::Edge : Dot::Target::Kind::Cluster;
        si.title = [it[1] description].UTF8String ?: "";
        svgItems.push_back(si);
        ids.push_back([it[2] description].UTF8String ?: "");
    }
    const std::vector<Dot::Target> targets = Dot::match(g, svgItems);
    for (size_t i = 0; i < targets.size() && i < ids.size(); i++)
        if (targets[i].kind != Dot::Target::Kind::None && !ids[i].empty())
            _matched.push_back({ids[i], targets[i]});
}

- (void)setAside {
    _wanted = nil;
    _again = NO;
    _hlTarget = Dot::Target();
}

- (void)clear {
    _wanted = nil;
    [self setNote:nil link:nil];
    [self putSvg:nil source:nil];
    _hlTarget = Dot::Target();
}

// ------------------------------------------------- clicks and the caret
- (void)clicked:(NSDictionary *)message {
    NSString *elementId = [message[@"id"] isKindOfClass:NSString.class] ? message[@"id"] : nil;
    if (!elementId.length || !self.onJump) return;
    if (!self.jumpsOnClick && ![message[@"meta"] boolValue]) return;
    const std::string want = elementId.UTF8String ?: "";
    for (const auto &m : _matched)
        if (m.first == want) {
            self.onJump(m.second);
            return;
        }
}

- (void)highlightTarget:(Dot::Target)target {
    if (target == _hlTarget) return;
    _hlTarget = target;
    [self applyHighlight];
}

- (void)applyHighlight {
    NSString *found = nil;
    if (_hlTarget.kind != Dot::Target::Kind::None)
        for (const auto &m : _matched)
            if (m.second == _hlTarget) {
                found = NSFromStd(m.first);
                break;
            }
    if (!found && !_highlighted) return;
    _highlighted = found;
    if (!_pageReady) return;
    NSString *accent = MCHexColor([[AppSettings shared] markdown:MarkdownColor::Link]);
    [_web callAsyncJavaScript:@"return mcHighlight(id, accent);"
                    arguments:@{@"id": found ?: @"", @"accent": accent}
                      inFrame:nil inContentWorld:WKContentWorld.defaultClientWorld completionHandler:nil];
}

// ------------------------------------------------------------- zoom
- (void)pageZoomStep:(int)dir {
    if (!_web) return;
    const double z = MCZoomStep(_web.magnification, dir);
    [_web setMagnification:z centeredAtPoint:NSMakePoint(NSMidX(_web.bounds), NSMidY(_web.bounds))];
}

- (double)pageZoom { return _web ? _web.magnification : 1.0; }

- (void)takeKeyboard {
    if (!_web || _web.isHiddenOrHasHiddenAncestor || !self.window) return;
    _web.grantKeyboard = YES;
    [self.window makeFirstResponder:_web];
    _web.grantKeyboard = NO;
}

@end
