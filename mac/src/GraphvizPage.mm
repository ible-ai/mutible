// GraphvizPage.mm — see GraphvizPage.h.
#import "GraphvizPage.h"
#import "AppSettings.h"
#import "GraphvizPageIvars.h"
#import "GraphvizDraw.h"
#import "PageZoom.h"  // MCZoomStep
#include "DotEdits.h"
#include "GraphvizRender.h"

static NSString *NSFromStd(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}

static NSString *MCHexColor(NSColor *c) {
    NSColor *rgb = [c colorUsingColorSpace:NSColorSpace.sRGBColorSpace] ?: NSColor.grayColor;
    return [NSString stringWithFormat:@"#%02X%02X%02X", (int)lround(rgb.redComponent * 255),
                                      (int)lround(rgb.greenComponent * 255), (int)lround(rgb.blueComponent * 255)];
}

// ------------------------------------------- graphviz.show-hidden
NSString *const MCGraphvizHiddenDidChangeNotification = @"MCGraphvizHiddenDidChange";
static int gHiddenOverride = -1, gHiddenSetting = -1;

BOOL MCGraphvizShowsHidden(void) {
    const int setting = [AppSettings shared].settings.graphvizShowHidden() ? 1 : 0;
    // The setting changed since the toggle: the setting's new value wins.
    if (gHiddenOverride >= 0 && setting != gHiddenSetting) gHiddenOverride = -1;
    return gHiddenOverride >= 0 ? gHiddenOverride == 1 : setting == 1;
}

void MCGraphvizToggleShowHidden(void) {
    const BOOL now = MCGraphvizShowsHidden();
    gHiddenSetting = [AppSettings shared].settings.graphvizShowHidden() ? 1 : 0;
    gHiddenOverride = now ? 0 : 1;
    [[NSNotificationCenter defaultCenter] postNotificationName:MCGraphvizHiddenDidChangeNotification object:nil];
}

// The page's script, in a world of its own: putting the SVG in, listing
// its objects, outlining one, measuring a label for its field, and passing
// the mouse on: a click, a double-click, a drag from a node (drawing the
// rubber band itself) and a right click, each as a message
// (GraphvizPage+Editing.mm's pageMessage:).
static NSString *const kPageScript =
    @"(function () {\n"
    @"  const box = () => document.getElementById('mc-graph');\n"
    @"  const post = m => window.webkit.messageHandlers.mutible.postMessage(m);\n"
    @"  const itemOf = t => t && t.closest ? t.closest('g.node, g.edge, g.cluster') : null;\n"
    // Thin edges are hard to hit: a wide transparent copy of each path. A
    // hidden node drawn while hidden ones show (class mchidden,
    // Dot::withHiddenShown) gets a dashed ring to see and click it by,
    // however small its point.
    @"  window.mcSetSvg = function (svg, dim) {\n"
    @"    box().innerHTML = svg;\n"
    @"    if (dim) document.documentElement.style.setProperty('--mc-dim', dim);\n"
    @"    box().querySelectorAll('g.node.mchidden').forEach(n => {\n"
    @"      const b = n.getBBox();\n"
    @"      const c = document.createElementNS('http://www.w3.org/2000/svg', 'circle');\n"
    @"      c.setAttribute('class', 'mc-ring');\n"
    @"      c.setAttribute('cx', b.x + b.width / 2); c.setAttribute('cy', b.y + b.height / 2);\n"
    @"      c.setAttribute('r', Math.max(7, Math.min(b.width, b.height) / 2 + 3));\n"
    @"      n.appendChild(c);\n"
    @"    });\n"
    @"    box().querySelectorAll('g.edge > path').forEach(p => {\n"
    @"      const hit = p.cloneNode(false);\n"
    @"      hit.setAttribute('class', 'mc-hit'); hit.setAttribute('stroke', 'transparent');\n"
    @"      hit.setAttribute('stroke-width', '10'); hit.setAttribute('fill', 'none');\n"
    @"      p.parentNode.insertBefore(hit, p);\n"
    @"    });\n"
    @"    return !!box().querySelector('svg');\n"
    @"  };\n"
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
    // Everything selected outlined; the one clicked last scrolled to.
    @"  window.mcHighlight = function (ids, id, accent) {\n"
    @"    document.documentElement.style.setProperty('--mc-hl', accent);\n"
    @"    box().querySelectorAll('.mc-hl').forEach(e => e.classList.remove('mc-hl'));\n"
    @"    (ids || []).forEach(i => { const x = document.getElementById(i); if (x) x.classList.add('mc-hl'); });\n"
    @"    const e = id ? document.getElementById(id) : null;\n"
    @"    if (!e) return false;\n"
    @"    const r = e.getBoundingClientRect();\n"
    @"    if (r.top < 0 || r.left < 0 || r.bottom > innerHeight || r.right > innerWidth)\n"
    @"      e.scrollIntoView({block: 'center', inline: 'center'});\n"
    @"    return true;\n"
    @"  };\n"
    // Where a label is (its text, else the whole object; the graph's own
    // label for the graph), in the page's CSS pixels, with the visual
    // viewport's offset and scale, and its font's size in CSS pixels.
    @"  window.mcRect = function (id) {\n"
    @"    const e = id ? document.getElementById(id) : box().querySelector('svg > g');\n"
    @"    if (!e) return null;\n"
    @"    const texts = Array.from(e.querySelectorAll(':scope > text, :scope > a > text, :scope > g > a > text'));\n"
    @"    let l = Infinity, t = Infinity, r = -Infinity, b = -Infinity, font = 14;\n"
    @"    texts.forEach(x => { const q = x.getBoundingClientRect(); l = Math.min(l, q.left); t = Math.min(t, q.top);\n"
    @"      r = Math.max(r, q.right); b = Math.max(b, q.bottom); });\n"
    @"    if (texts.length) {\n"
    // The drawn size against the SVG's own (getBBox): in CSS pixels, as
    // the box is. The screen CTM counts the view's magnification too,
    // which pageRectOf: applies again.
    @"      const bb = texts[0].getBBox(), q = texts[0].getBoundingClientRect();\n"
    @"      font = (parseFloat(texts[0].getAttribute('font-size')) || 14) * (bb.height > 0 ? q.height / bb.height : 1);\n"
    @"    } else {\n"
    @"      const q = (id ? e : box().querySelector('svg')).getBoundingClientRect();\n"
    @"      l = q.left; t = q.top; r = q.right; b = q.bottom;\n"
    @"      if (!id) { t = b - 24; }\n"
    @"    }\n"
    @"    const v = window.visualViewport;\n"
    @"    return [l, t, r - l, b - t, font, v ? v.offsetLeft : 0, v ? v.offsetTop : 0, v ? v.scale : 1];\n"
    @"  };\n"
    // The innermost cluster whose box holds a point (clientX, clientY).
    @"  const clusterAt = (x, y) => {\n"
    @"    let best = null, area = Infinity;\n"
    @"    box().querySelectorAll('g.cluster').forEach(c => {\n"
    @"      const s = c.querySelector(':scope > polygon, :scope > path') || c;\n"
    @"      const q = s.getBoundingClientRect();\n"
    @"      if (x >= q.left && x <= q.right && y >= q.top && y <= q.bottom && q.width * q.height < area) {\n"
    @"        best = c; area = q.width * q.height;\n"
    @"      }\n"
    @"    });\n"
    @"    return best ? best.id : '';\n"
    @"  };\n"
    @"  const nodeAt = (x, y) => { const e = document.elementFromPoint(x, y); return e && e.closest ? e.closest('g.node') : null; };\n"
    // The rubber band: a line from the node's middle to the pointer, in a
    // fixed layer that takes no clicks.
    @"  let drag = null, swallow = false;\n"
    @"  const band = () => {\n"
    @"    let s = document.getElementById('mc-band');\n"
    @"    if (!s) {\n"
    @"      s = document.createElementNS('http://www.w3.org/2000/svg', 'svg');\n"
    @"      s.id = 'mc-band';\n"
    @"      s.appendChild(document.createElementNS('http://www.w3.org/2000/svg', 'line'));\n"
    @"      document.body.appendChild(s);\n"
    @"    }\n"
    @"    return s;\n"
    @"  };\n"
    @"  const unmark = () => box().querySelectorAll('.mc-drop').forEach(e => e.classList.remove('mc-drop'));\n"
    @"  window.mcCancelDrag = function () {\n"
    @"    const had = !!(drag && drag.moved);\n"
    @"    drag = null; unmark(); document.body.classList.remove('mc-dragging');\n"
    @"    const s = document.getElementById('mc-band'); if (s) s.remove();\n"
    @"    return had;\n"
    @"  };\n"
    @"  document.addEventListener('mousedown', ev => {\n"
    @"    swallow = false;\n"
    @"    if (ev.button !== 0 || ev.detail > 1 || ev.metaKey || ev.ctrlKey || ev.shiftKey || ev.altKey) return;\n"
    @"    const n = ev.target && ev.target.closest ? ev.target.closest('g.node') : null;\n"
    @"    if (!n) return;\n"
    @"    ev.preventDefault();\n"
    @"    drag = {id: n.id, x: ev.clientX, y: ev.clientY, moved: false};\n"
    @"  }, true);\n"
    @"  document.addEventListener('mousemove', ev => {\n"
    @"    if (!drag) return;\n"
    @"    if (!(ev.buttons & 1)) { window.mcCancelDrag(); return; }\n"
    @"    if (!drag.moved && Math.hypot(ev.clientX - drag.x, ev.clientY - drag.y) < 5) return;\n"
    @"    drag.moved = true;\n"
    @"    document.body.classList.add('mc-dragging');\n"
    @"    const from = document.getElementById(drag.id);\n"
    @"    if (!from) { window.mcCancelDrag(); return; }\n"
    @"    const q = from.getBoundingClientRect();\n"
    @"    const line = band().firstChild;\n"
    @"    line.setAttribute('x1', q.left + q.width / 2); line.setAttribute('y1', q.top + q.height / 2);\n"
    @"    line.setAttribute('x2', ev.clientX); line.setAttribute('y2', ev.clientY);\n"
    @"    unmark();\n"
    @"    const over = nodeAt(ev.clientX, ev.clientY);\n"
    @"    if (over && over !== from) over.classList.add('mc-drop');\n"
    @"  }, true);\n"
    @"  document.addEventListener('mouseup', ev => {\n"
    @"    if (!drag) return;\n"
    @"    const d = drag;\n"
    @"    const moved = d.moved;\n"
    @"    window.mcCancelDrag();\n"
    @"    if (!moved) return;\n"
    @"    swallow = true; setTimeout(() => { swallow = false; }, 0);\n"
    @"    const over = nodeAt(ev.clientX, ev.clientY);\n"
    @"    post({type: 'connect', from: d.id, to: over ? over.id : '',\n"
    @"          cluster: over ? '' : clusterAt(ev.clientX, ev.clientY)});\n"
    @"  }, true);\n"
    @"  document.addEventListener('click', ev => {\n"
    @"    const t = ev.target;\n"
    @"    if (!t || !t.closest) return;\n"
    @"    if (t.closest('a')) ev.preventDefault();\n"
    @"    if (swallow) { swallow = false; return; }\n"
    @"    const e = itemOf(t);\n"
    @"    post({type: 'click', id: e ? e.id || '' : '', add: !!(ev.metaKey || ev.shiftKey), jump: !!ev.altKey});\n"
    @"  }, true);\n"
    // On a cluster, only its label edits it; elsewhere in its box a
    // double-click adds a node there.
    @"  document.addEventListener('dblclick', ev => {\n"
    @"    const t = ev.target;\n"
    @"    if (!t || !t.closest) return;\n"
    @"    ev.preventDefault();\n"
    @"    const e = itemOf(t);\n"
    @"    let id = e ? e.id || '' : '';\n"
    @"    if (e && e.classList.contains('cluster') && !t.closest('text')) id = '';\n"
    @"    post({type: 'dblclick', id: id, cluster: id ? '' : clusterAt(ev.clientX, ev.clientY)});\n"
    @"  }, true);\n"
    @"  document.addEventListener('contextmenu', ev => {\n"
    @"    ev.preventDefault();\n"
    @"    const e = itemOf(ev.target);\n"
    @"    post({type: 'menu', id: e ? e.id || '' : clusterAt(ev.clientX, ev.clientY)});\n"
    @"  }, true);\n"
    @"  let scrolled = false;\n"
    @"  window.addEventListener('scroll', () => {\n"
    @"    if (scrolled) return;\n"
    @"    scrolled = true;\n"
    @"    requestAnimationFrame(() => { scrolled = false; post({type: 'scroll'}); });\n"
    @"  }, {passive: true});\n"
    @"})();\n";

static NSString *const kPageHtml =
    @"<!DOCTYPE html><html><head><meta charset=\"utf-8\">"
    @"<meta http-equiv=\"Content-Security-Policy\" content=\"default-src 'none'; style-src 'unsafe-inline'\">"
    @"<style>"
    @":root{--mc-hl:#4DAAFC;--mc-dim:#888888}"
    @"html,body{margin:0;padding:0;background:transparent}"
    @"#mc-graph{box-sizing:border-box;padding:24px;min-width:100%;width:max-content}"
    @"#mc-graph svg{display:block;margin:0 auto}"
    @"#mc-graph{-webkit-user-select:none;user-select:none}"
    @"g.node,g.edge,g.cluster>text{cursor:pointer}"
    @"body.mc-dragging,body.mc-dragging *{cursor:crosshair!important}"
    @"g.mchidden{opacity:.6}"
    @"g.mchidden polygon,g.mchidden ellipse,g.mchidden path:not(.mc-hit),g.mchidden polyline"
    @"{stroke:var(--mc-dim)!important;stroke-dasharray:4 3}"
    @"g.mchidden text{fill:var(--mc-dim)!important}"
    @"circle.mc-ring{fill:transparent;stroke:var(--mc-dim);stroke-width:1.5px;stroke-dasharray:3 3}"
    @"g.mc-hl polygon,g.mc-hl ellipse,g.mc-hl path:not(.mc-hit),g.mc-hl polyline,g.mc-hl rect,g.mc-hl circle"
    @"{stroke:var(--mc-hl)!important;stroke-width:3px!important}"
    @"g.mc-drop polygon,g.mc-drop ellipse,g.mc-drop path,g.mc-drop polyline,g.mc-drop rect,g.mc-drop circle"
    @"{stroke:var(--mc-hl)!important;stroke-width:3px!important;stroke-dasharray:4 3}"
    @"#mc-band{position:fixed;left:0;top:0;width:100vw;height:100vh;pointer-events:none;overflow:visible}"
    @"#mc-band line{stroke:var(--mc-hl);stroke-width:2;stroke-dasharray:6 4}"
    @"</style></head><body><div id=\"mc-graph\"></div></body></html>";

// Holds the page weakly: WebKit keeps its message handler.
@interface MCGraphvizMessages : NSObject <WKScriptMessageHandler>
@property(nonatomic, weak) MCGraphvizPage *page;
@end

@interface MCGraphvizPage () <WKNavigationDelegate, NSTextViewDelegate>
@end

@implementation MCGraphvizMessages
- (void)userContentController:(WKUserContentController *)controller
      didReceiveScriptMessage:(WKScriptMessage *)message {
    if ([message.body isKindOfClass:NSDictionary.class]) [self.page pageMessage:message.body];
}
@end

@implementation MCGraphvizPage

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
        _hiddenObserver = [[NSNotificationCenter defaultCenter]
            addObserverForName:MCGraphvizHiddenDidChangeNotification object:nil queue:nil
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
    [[NSNotificationCenter defaultCenter] removeObserver:_hiddenObserver];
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
- (Dot::Target)selection { return _hlTarget; }
- (NSString *)drawnInput { return _drawnInput; }

- (std::vector<Dot::Target>)selectedTargets {
    std::vector<Dot::Target> all = _extra;
    if (_hlTarget.kind != Dot::Target::Kind::None) all.push_back(_hlTarget);
    return all;
}

- (void)setSelectedTargets:(const std::vector<Dot::Target> &)targets {
    _extra.clear();
    _hlTarget = Dot::Target();
    for (const Dot::Target &t : targets) {
        if (t.kind == Dot::Target::Kind::None) continue;
        if (_hlTarget.kind != Dot::Target::Kind::None) _extra.push_back(_hlTarget);
        _hlTarget = t;
    }
}

- (void)toggleSelected:(Dot::Target)t {
    if (t.kind == Dot::Target::Kind::None) return;
    if (t == _hlTarget) {
        _hlTarget = Dot::Target();
        if (!_extra.empty()) {
            _hlTarget = _extra.back();
            _extra.pop_back();
        }
    } else {
        auto at = std::find(_extra.begin(), _extra.end(), t);
        if (at != _extra.end()) {
            _extra.erase(at);
        } else {
            if (_hlTarget.kind != Dot::Target::Kind::None) _extra.push_back(_hlTarget);
            _hlTarget = t;
        }
    }
    [self applyHighlight];
}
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
    _web = [[MCGraphvizWebView alloc] initWithFrame:self.bounds configuration:config];
    _web.page = self;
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
    // Hidden nodes and edges shown: a copy drawing them dashed is drawn, the
    // source itself kept as what the picture is of.
    const BOOL hidden = MCGraphvizShowsHidden();
    NSString *input = hidden ? NSFromStd(Dot::withHiddenShown(source.UTF8String ?: "")) : source;
    MCGraphvizDrawSvg(input, ^(NSString *svg, NSString *problem, NSString *drawer) {
        MCGraphvizPage *me = weakSelf;
        if (!me) return;
        me->_drawing = NO;
        if (hidden != MCGraphvizShowsHidden()) me->_again = YES;
        if (![source isEqualToString:me->_wanted]) {
            // Typed over, set aside or cleared meanwhile: what is wanted
            // now, if anything, is drawn instead.
            me->_again = NO;
            if (me->_wanted) [me draw];
            return;
        }
        if (svg) {
            [me setNote:nil link:nil];
            me->_drawnInput = input;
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
    NSString *dim = MCHexColor([[[AppSettings shared] text:Surface::Editor] colorWithAlphaComponent:1]);
    [_web callAsyncJavaScript:@"mcSetSvg(svg, dim); return mcItems();" arguments:@{@"svg": themed, @"dim": dim}
                      inFrame:nil inContentWorld:WKContentWorld.defaultClientWorld
            completionHandler:^(id result, NSError *error) {
        (void)error;   // an empty list then
        MCGraphvizPage *me = weakSelf;
        if (!me || ![source isEqualToString:me->_drawnSource]) return;
        me->_shown++;
        [me matchItems:[result isKindOfClass:NSArray.class] ? result : @[] source:source];
        [me applyHighlight];
        [me pictureDidShow];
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
        NSString *eid = [it[2] description];
        if (si.kind == Dot::Target::Kind::Edge && [eid hasPrefix:@"edge"]) si.number = [eid substringFromIndex:4].intValue;
        svgItems.push_back(si);
        ids.push_back([it[2] description].UTF8String ?: "");
    }
    const std::vector<Dot::Target> targets = Dot::match(g, svgItems);
    for (size_t i = 0; i < targets.size() && i < ids.size(); i++)
        if (targets[i].kind != Dot::Target::Kind::None && !ids[i].empty())
            _matched.push_back({ids[i], targets[i]});
}

- (void)setAside {
    [self settleField];   // applied to the same tab's text, else dropped
    [self closeValueBox];
    _pendingField = Dot::Target();
    _wanted = nil;
    _again = NO;
    _hlTarget = Dot::Target();
    _extra.clear();
}

- (void)clear {
    [self cancelField];
    [self closeValueBox];
    _pendingField = Dot::Target();
    _wanted = nil;
    [self setNote:nil link:nil];
    [self putSvg:nil source:nil];
    _hlTarget = Dot::Target();
    _extra.clear();
}

// ------------------------------------------------- clicks and the caret
// One thing selected (the caret beside the source, a plain click): the
// rest of a selection made with Command or Shift goes.
- (void)highlightTarget:(Dot::Target)target {
    if (target == _hlTarget) return;
    _hlTarget = target;
    _extra.clear();
    [self applyHighlight];
}

- (void)applyHighlight {
    NSString *found = nil;
    NSMutableArray<NSString *> *all = [NSMutableArray array];
    for (const Dot::Target &t : self.selectedTargets)
        for (const auto &m : _matched)
            if (m.second == t) {
                [all addObject:NSFromStd(m.first)];
                if (t == _hlTarget) found = all.lastObject;
                break;
            }
    if (!found && !_highlighted && all.count == _highlightedCount) return;
    _highlighted = found;
    _highlightedCount = all.count;
    if (!_pageReady) return;
    NSString *accent = MCHexColor([[AppSettings shared] markdown:MarkdownColor::Link]);
    [_web callAsyncJavaScript:@"return mcHighlight(ids, id, accent);"
                    arguments:@{@"ids": all, @"id": found ?: @"", @"accent": accent}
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
