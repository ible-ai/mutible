// GraphvizPage+Editing.mm — MCGraphvizPage: editing a graph from its
// picture (GraphvizPage.h says what the mouse and keys do). Every edit is
// planned by the core (DotEdits.h) on the source the picture was drawn
// from, which must still be the buffer (`currentSource`): a picture of
// older text edits nothing, and is drawn again. The plan goes to `onEdit`
// as UTF-16 ranges, one undo step of the tab's text named for what it did,
// and the picture is drawn from the new text at once, what the edit left
// selected (by name, or the new node or edge) still selected.
//
// The label field is a native text view over the picture, placed by the
// label's box the page's script measures (mcRect); it moves with a scroll,
// and losing the keyboard applies it.
#import "GraphvizPageIvars.h"
#import "AppSettings.h"
#include "DotEdits.h"
#include "DotGraph.h"

namespace {

NSString *NSFromStd(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}

std::string Std(NSString *s) { return s.UTF8String ?: ""; }

Dot::Target NodeTarget(const std::string &name) {
    Dot::Target t;
    t.kind = Dot::Target::Kind::Node;
    t.name = name;
    return t;
}

Dot::Target GraphTarget() {
    Dot::Target t;
    t.kind = Dot::Target::Kind::Graph;
    return t;
}

NSString *Capitalized(const std::string &s) {
    NSString *n = NSFromStd(s);
    return n.length ? [[[n substringToIndex:1] uppercaseString] stringByAppendingString:[n substringFromIndex:1]] : n;
}

NSColor *ColorOf(unsigned rgb) {
    return [NSColor colorWithSRGBRed:((rgb >> 16) & 0xFF) / 255.0 green:((rgb >> 8) & 0xFF) / 255.0
                                blue:(rgb & 0xFF) / 255.0 alpha:1];
}

NSImage *Swatch(NSColor *c) {
    return [NSImage imageWithSize:NSMakeSize(12, 12) flipped:NO drawingHandler:^BOOL(NSRect r) {
        NSBezierPath *p = [NSBezierPath bezierPathWithRoundedRect:NSInsetRect(r, 0.5, 0.5) xRadius:2 yRadius:2];
        [c setFill];
        [p fill];
        [[NSColor colorWithWhite:0.5 alpha:0.6] setStroke];
        [p stroke];
        return YES;
    }];
}

}  // namespace

// ------------------------------------------------------------ the views
@implementation MCGraphvizWebView

- (NSUndoManager *)tabUndo {
    MCGraphvizPage *page = self.page;
    return page.undoManagerProvider ? page.undoManagerProvider() : nil;
}

// The picture follows at once (beside the source it would a moment later).
- (void)redrawFromBuffer {
    MCGraphvizPage *page = self.page;
    if (page.currentSource) [page showSource:page.currentSource()];
}

- (void)undo:(id)sender {
    NSUndoManager *u = [self tabUndo];
    if (!u.canUndo) { NSBeep(); return; }
    [u undo];
    [self redrawFromBuffer];
}

- (void)redo:(id)sender {
    NSUndoManager *u = [self tabUndo];
    if (!u.canRedo) { NSBeep(); return; }
    [u redo];
    [self redrawFromBuffer];
}

- (BOOL)validateUserInterfaceItem:(id<NSValidatedUserInterfaceItem>)item {
    if (item.action == @selector(undo:) || item.action == @selector(redo:)) {
        NSUndoManager *u = [self tabUndo];
        const BOOL undo = item.action == @selector(undo:);
        if ([(id)item isKindOfClass:NSMenuItem.class])
            ((NSMenuItem *)item).title = (undo ? u.undoMenuItemTitle : u.redoMenuItemTitle) ?: (undo ? @"Undo" : @"Redo");
        return undo ? u.canUndo : u.canRedo;
    }
    return [super validateUserInterfaceItem:item];
}

// Menu items are asked here when the view answers this; WKWebView answers
// only validateUserInterfaceItem:, so everything goes there.
- (BOOL)validateMenuItem:(NSMenuItem *)item {
    return [self validateUserInterfaceItem:item];
}

@end

@implementation MCGraphvizMenu
@end

@implementation MCGraphvizField
- (BOOL)resignFirstResponder {
    const BOOL ok = [super resignFirstResponder];
    if (ok && self.onResign) dispatch_async(dispatch_get_main_queue(), self.onResign);
    return ok;
}
@end

BOOL MCGraphvizPageTakesKeyDown(NSEvent *event) {
    NSResponder *fr = event.window.firstResponder;
    if (![fr isKindOfClass:MCGraphvizWebView.class]) return NO;
    MCGraphvizPage *page = ((MCGraphvizWebView *)fr).page;
    if (!page || page.isHiddenOrHasHiddenAncestor) return NO;
    return [page takeKeyDown:event];
}

@implementation MCGraphvizPage (Editing)

// --------------------------------------------------------- lookups
- (NSTextView *)field { return _field; }
- (BOOL)fieldRenames { return _field && _fieldRename; }

- (Dot::Target)targetForElement:(NSString *)elementId {
    if (!elementId.length) return Dot::Target();
    const std::string want = Std(elementId);
    for (const auto &m : _matched)
        if (m.first == want) return m.second;
    return Dot::Target();
}

- (NSString *)elementForTarget:(Dot::Target)t {
    for (const auto &m : _matched)
        if (m.second == t) return NSFromStd(m.first);
    return nil;
}

- (void)say:(NSString *)text {
    if (self.onNote) self.onNote(text);
}

- (void)refuse:(const std::string &)why {
    NSBeep();
    [self say:Capitalized(why)];
}

// The source to plan an edit on: the picture's, which must be the buffer's
// now. Otherwise the picture is drawn again from the buffer and the edit
// waits for the user to try once more.
- (BOOL)source:(std::string *)out {
    NSString *now = self.currentSource ? self.currentSource() : nil;
    if (!_drawnSource || !now) {
        NSBeep();
        return NO;
    }
    if (![now isEqualToString:_drawnSource]) {
        [self showSource:now];
        NSBeep();
        [self say:_note ? @"The graph has an error (the line above the picture says where): edit it in the source"
                        : @"The picture is being drawn again from the text: try once more when it is"];
        return NO;
    }
    *out = Std(now);
    return YES;
}

// One undo step: the plan made on `src`, the picture drawn from the result
// with `keep` selected.
- (BOOL)apply:(const Dot::Plan &)plan to:(const std::string &)src name:(NSString *)name keep:(Dot::Target)keep {
    std::vector<Dot::Target> all;
    if (keep.kind != Dot::Target::Kind::None) all.push_back(keep);
    return [self apply:plan to:src name:name keepAll:all];
}

- (BOOL)apply:(const Dot::Plan &)plan to:(const std::string &)src name:(NSString *)name
      keepAll:(const std::vector<Dot::Target> &)keepAll {
    const Dot::Target keep = keepAll.empty() ? Dot::Target() : keepAll.back();
    if (!plan.ok()) {
        [self refuse:plan.error];
        return NO;
    }
    if (plan.edits.empty()) return YES;
    NSMutableArray<NSValue *> *ranges = [NSMutableArray array];
    NSMutableArray<NSString *> *strings = [NSMutableArray array];
    for (const Dot::TextEdit &e : plan.edits) {
        const size_t a = Dot::utf16Offset(src, e.begin), b = Dot::utf16Offset(src, e.end);
        [ranges addObject:[NSValue valueWithRange:NSMakeRange(a, b - a)]];
        [strings addObject:NSFromStd(e.text)];
    }
    NSString *after = NSFromStd(Dot::applyEdits(src, plan.edits));
    if (!self.onEdit || !self.onEdit(ranges, strings, after, name)) {
        NSBeep();
        return NO;
    }
    [self setSelectedTargets:keepAll];
    [self showSource:after];
    if (self.onSelect) self.onSelect(keep);
    return YES;
}

- (Dot::Target)targetOf:(id)sender {
    NSMenu *m = [sender isKindOfClass:NSMenuItem.class] ? ((NSMenuItem *)sender).menu : nil;
    while (m && ![m isKindOfClass:MCGraphvizMenu.class]) m = m.supermenu;
    if (m) return ((MCGraphvizMenu *)m).target;
    return _hlTarget;
}

- (std::vector<Dot::Target>)actingOn:(Dot::Target)t {
    const std::vector<Dot::Target> sel = self.selectedTargets;
    if (std::find(sel.begin(), sel.end(), t) == sel.end()) return {t};
    std::vector<Dot::Target> out;
    for (const Dot::Target &s : sel)
        if (s.kind == t.kind) out.push_back(s);
    return out;
}

- (void)selectTarget:(Dot::Target)t {
    [self highlightTarget:t];
}

// ------------------------------------------------------- the mouse
- (void)pageMessage:(NSDictionary *)m {
    if (![m isKindOfClass:NSDictionary.class]) return;
    NSString *(^str)(NSString *) = ^NSString *(NSString *key) {
        return [m[key] isKindOfClass:NSString.class] ? m[key] : @"";
    };
    NSString *type = str(@"type").length ? str(@"type") : @"click";
    if ([type isEqualToString:@"scroll"]) {
        [self placeField];
        return;
    }
    const Dot::Target t = [self targetForElement:str(@"id")];
    if ([type isEqualToString:@"click"]) {
        if ([m[@"jump"] boolValue]) {   // Option-click
            if (t.kind != Dot::Target::Kind::None && self.onJump) self.onJump(t);
            return;
        }
        if ([m[@"add"] boolValue]) {    // Command- or Shift-click
            [self toggleSelected:t];
            return;
        }
        [self selectTarget:t];
        if (self.onSelect) self.onSelect(t);
    } else if ([type isEqualToString:@"dblclick"]) {
        if (t.kind != Dot::Target::Kind::None) {
            [self selectTarget:t];
            [self editLabelOf:t];
        } else {
            const Dot::Target in = [self targetForElement:str(@"cluster")];
            [self addNodeInCluster:in.kind == Dot::Target::Kind::Cluster ? NSFromStd(in.name) : nil];
        }
    } else if ([type isEqualToString:@"connect"]) {
        const Dot::Target from = [self targetForElement:str(@"from")];
        const Dot::Target to = [self targetForElement:str(@"to")];
        const Dot::Target in = [self targetForElement:str(@"cluster")];
        if (from.kind != Dot::Target::Kind::Node) return;
        [self connect:NSFromStd(from.name)
                   to:to.kind == Dot::Target::Kind::Node ? NSFromStd(to.name) : nil
              cluster:in.kind == Dot::Target::Kind::Cluster ? NSFromStd(in.name) : nil];
    } else if ([type isEqualToString:@"menu"]) {
        const Dot::Target what = t.kind == Dot::Target::Kind::None ? GraphTarget() : t;
        // As in Finder: a right click on something selected keeps the
        // selection, on anything else selects it alone.
        const std::vector<Dot::Target> sel = self.selectedTargets;
        if (t.kind != Dot::Target::Kind::None && std::find(sel.begin(), sel.end(), t) == sel.end())
            [self selectTarget:t];
        NSMenu *menu = [self menuForTarget:what];
        NSPoint at = [self convertPoint:[self.window mouseLocationOutsideOfEventStream] fromView:nil];
        _menuPoint = at;
        if (self.window) [menu popUpMenuPositioningItem:nil atLocation:at inView:self];
    }
}

// ------------------------------------------------------- the edits
- (void)addNodeInCluster:(NSString *)cluster {
    std::string src;
    if (![self source:&src]) return;
    const Dot::Plan plan = Dot::addNode(src, "", {}, Std(cluster));
    const Dot::Target keep = NodeTarget(plan.id);
    if ([self apply:plan to:src name:@"Add Node" keep:keep]) {
        _pendingField = keep;   // its label field, once it is drawn
        _pendingRename = NO;
    }
}

- (void)connect:(NSString *)tail to:(NSString *)head cluster:(NSString *)cluster {
    std::string src;
    if (!tail.length || [tail isEqualToString:head] || ![self source:&src]) return;
    if (!head) {
        const Dot::Plan plan = Dot::addNodeFrom(src, Std(tail), Std(cluster));
        const Dot::Target keep = NodeTarget(plan.id);
        if ([self apply:plan to:src name:@"Connect" keep:keep]) {
            _pendingField = keep;
            _pendingRename = NO;
        }
        return;
    }
    const Dot::Plan plan = Dot::addEdge(src, Std(tail), Std(head));
    if (!plan.ok()) {
        [self refuse:plan.error];
        return;
    }
    // The new edge: the last one, as it ends the graph's body.
    const Dot::Graph after = Dot::parse(Dot::applyEdits(src, plan.edits));
    Dot::Target keep;
    keep.kind = Dot::Target::Kind::Edge;
    keep.edge = (int)after.edges.size() - 1;
    [self apply:plan to:src name:@"Connect" keep:keep];
}

// The target, with the rest of the selection when it is among it.
- (void)deleteTarget:(Dot::Target)t {
    if (t.kind == Dot::Target::Kind::None) {
        NSBeep();
        return;
    }
    std::string src;
    if (![self source:&src]) return;
    const std::vector<Dot::Target> sel = self.selectedTargets;
    std::vector<Dot::Target> all = {t};
    if (std::find(sel.begin(), sel.end(), t) != sel.end()) all = sel;
    [self apply:Dot::deleteTargets(src, all) to:src name:@"Delete" keep:Dot::Target()];
}

- (void)editLabelOf:(Dot::Target)t {
    if (t.kind == Dot::Target::Kind::None) {
        NSBeep();
        return;
    }
    [self openFieldFor:t rename:NO attr:"label"];
}

- (void)renameTarget:(Dot::Target)t {
    if (t.kind != Dot::Target::Kind::Node && t.kind != Dot::Target::Kind::Cluster) {
        [self refuse:t.kind == Dot::Target::Kind::Edge ? "an edge has no name; rename its nodes"
                                                       : "select a node to rename"];
        return;
    }
    [self openFieldFor:t rename:YES attr:"label"];
}

// The style menu's: on the target and the rest of its kind selected. A
// style word goes on for all when the target lacks it, else off for all.
- (void)setAttribute:(const std::string &)name value:(const std::string &)value on:(Dot::Target)t {
    std::string src;
    if (![self source:&src]) return;
    const std::vector<Dot::Target> all = [self actingOn:t];
    const std::string now = Dot::parse(src).attribute(t, "style").text;
    const bool line = value == "solid" || value == "dashed" || value == "dotted" || value == "invis";
    const bool on = line || !Dot::styleHas(now, value);
    const Dot::Plan plan = Dot::onEach(src, all, [&](const std::string &s, const Dot::Target &x) {
        if (name == "fillcolor") return Dot::setFillColor(s, x, value);
        if (name == "style") return Dot::setStyleWord(s, x, value, on);
        return Dot::setAttribute(s, x, name, value);
    });
    [self apply:plan to:src name:@"Style" keepAll:self.selectedTargets];
}

// ------------------------------------------------------- the field
- (void)openFieldFor:(Dot::Target)t rename:(BOOL)rename attr:(const std::string &)attr {
    if (![self commitField]) return;
    std::string src;
    if (![self source:&src]) return;
    const Dot::Graph g = Dot::parse(src);
    NSString *text = rename ? NSFromStd(t.name) : NSFromStd(Dot::labelForEditing(g, t, nullptr, attr));
    NSString *elementId = t.kind == Dot::Target::Kind::Graph ? @"" : [self elementForTarget:t];
    if (!elementId || !_pageReady) {
        NSBeep();
        return;
    }
    __weak MCGraphvizPage *weakSelf = self;
    NSString *drawn = _drawnSource;
    [_web callAsyncJavaScript:@"return mcRect(id);" arguments:@{@"id": elementId} inFrame:nil
               inContentWorld:WKContentWorld.defaultClientWorld
            completionHandler:^(id result, NSError *error) {
        (void)error;
        MCGraphvizPage *me = weakSelf;
        if (!me || ![drawn isEqualToString:me->_drawnSource]) return;
        NSArray *r = [result isKindOfClass:NSArray.class] && [result count] >= 8 ? result : nil;
        [me showField:text for:t rename:rename box:r];
        me->_fieldAttr = attr;
    }];
}

// The label's box from mcRect, in the page's points.
- (NSRect)pageRectOf:(NSArray *)r font:(CGFloat *)font {
    if (!r) {
        if (font) *font = 14;
        const NSRect b = _web.frame;
        return NSMakeRect(NSMidX(b) - 40, NSMidY(b) - 10, 80, 20);
    }
    // The visual viewport's scale is the pinch; when WebKit leaves it at 1
    // the view's magnification is the zoom.
    double scale = [r[7] doubleValue];
    if (fabs(scale - 1) < 0.01) scale = _web.magnification;
    const double x = ([r[0] doubleValue] - [r[5] doubleValue]) * scale;
    const double y = ([r[1] doubleValue] - [r[6] doubleValue]) * scale;
    const double w = [r[2] doubleValue] * scale, h = [r[3] doubleValue] * scale;
    if (font) *font = [r[4] doubleValue] * scale;
    NSRect inWeb = NSMakeRect(x, y, w, h);
    if (!_web.isFlipped) inWeb.origin.y = NSHeight(_web.bounds) - y - h;
    return [self convertRect:inWeb fromView:_web];
}

- (void)showField:(NSString *)text for:(Dot::Target)t rename:(BOOL)rename box:(NSArray *)box {
    [self cancelField];
    CGFloat fontSize = 14;
    const NSRect label = [self pageRectOf:box font:&fontSize];
    AppSettings *app = [AppSettings shared];
    MCGraphvizField *f = [[MCGraphvizField alloc] initWithFrame:NSMakeRect(0, 0, 100, 24)];
    f.richText = NO;
    f.importsGraphics = NO;
    f.allowsUndo = YES;
    f.automaticQuoteSubstitutionEnabled = NO;
    f.automaticDashSubstitutionEnabled = NO;
    f.automaticTextReplacementEnabled = NO;
    f.automaticSpellingCorrectionEnabled = NO;
    f.continuousSpellCheckingEnabled = NO;
    f.font = [NSFont systemFontOfSize:MIN(MAX(fontSize, 11), 36)];
    f.alignment = NSTextAlignmentCenter;
    f.textColor = [app text:Surface::Editor];
    f.insertionPointColor = [app text:Surface::Editor];
    f.backgroundColor = [app background:Surface::Editor];
    f.drawsBackground = YES;
    f.textContainerInset = NSMakeSize(4, 3);
    f.horizontallyResizable = NO;
    f.verticallyResizable = NO;
    f.textContainer.widthTracksTextView = YES;
    f.wantsLayer = YES;
    f.layer.cornerRadius = 4;
    f.layer.borderWidth = 1.5;
    f.layer.borderColor = [app markdown:MarkdownColor::Link].CGColor;
    f.delegate = self;
    f.string = text ?: @"";
    f.toolTip = rename ? @"Return renames it everywhere it is used, Esc cancels"
                       : @"Return applies, Shift+Return starts a new line, Tab goes to the next node, Esc cancels";
    __weak MCGraphvizPage *weakSelf = self;
    __weak MCGraphvizField *weakField = f;
    f.onResign = ^{
        MCGraphvizPage *me = weakSelf;
        // Still the field on show and not given the keyboard back: applied.
        if (me && me->_field == weakField && me.window.firstResponder != weakField) [me settleField];
    };
    _field = f;
    _fieldTarget = t;
    _fieldRename = rename;
    _fieldStart = [text copy] ?: @"";
    _fieldCenter = NSMakePoint(NSMidX(label), NSMidY(label));
    _fieldMinWidth = MAX(NSWidth(label) + 16, 72);
    _fieldUndo = [NSUndoManager new];
    [self addSubview:f positioned:NSWindowAbove relativeTo:nil];
    [self sizeField];
    [self.window makeFirstResponder:f];
    [f selectAll:nil];
}

// As wide and tall as its text (within the page), centered on the label.
// The width is the widest line as the font draws it: the layout's used
// rect is no measure, since centred text fills the container's width, and
// the field took the page's whole width after the first key.
- (void)sizeField {
    if (!_field) return;
    NSLayoutManager *lm = _field.layoutManager;
    NSTextContainer *tc = _field.textContainer;
    const NSSize inset = _field.textContainerInset;
    const CGFloat most = MAX(NSWidth(self.bounds) - 16, 80);
    NSDictionary *attrs = @{NSFontAttributeName: _field.font ?: [NSFont systemFontOfSize:14]};
    CGFloat text = 0;
    for (NSString *line in [_field.string componentsSeparatedByCharactersInSet:NSCharacterSet.newlineCharacterSet])
        text = MAX(text, ceil([line sizeWithAttributes:attrs].width));
    // Room for the caret and the next character, so the field does not
    // jump with every key.
    const CGFloat w = MIN(MAX(text + 2 * inset.width + 14, _fieldMinWidth), most);
    // Laid out at that width: more lines than typed only when the page is
    // too narrow for the text.
    tc.size = NSMakeSize(w - 2 * inset.width, CGFLOAT_MAX);
    [lm ensureLayoutForTextContainer:tc];
    const NSRect used = [lm usedRectForTextContainer:tc];
    const CGFloat lineH = [lm defaultLineHeightForFont:_field.font];
    const CGFloat h = ceil(MAX(NSHeight(used), lineH)) + 2 * inset.height;
    NSRect r = NSMakeRect(round(_fieldCenter.x - w / 2), round(_fieldCenter.y - h / 2), w, h);
    r.origin.x = MIN(MAX(r.origin.x, 8), MAX(8, NSWidth(self.bounds) - w - 8));
    r.origin.y = MIN(MAX(r.origin.y, 4), MAX(4, NSHeight(self.bounds) - h - 4));
    _field.frame = r;
    tc.size = NSMakeSize(w - 2 * inset.width, CGFLOAT_MAX);
}

// The picture scrolled: the field moves with its label.
- (void)placeField {
    if (!_field || !_pageReady) return;
    NSString *elementId = _fieldTarget.kind == Dot::Target::Kind::Graph ? @"" : [self elementForTarget:_fieldTarget];
    if (!elementId) return;
    __weak MCGraphvizPage *weakSelf = self;
    MCGraphvizField *f = _field;
    [_web callAsyncJavaScript:@"return mcRect(id);" arguments:@{@"id": elementId} inFrame:nil
               inContentWorld:WKContentWorld.defaultClientWorld
            completionHandler:^(id result, NSError *error) {
        (void)error;
        MCGraphvizPage *me = weakSelf;
        if (!me || me->_field != f || ![result isKindOfClass:NSArray.class] || [result count] < 8) return;
        const NSRect label = [me pageRectOf:result font:nullptr];
        me->_fieldCenter = NSMakePoint(NSMidX(label), NSMidY(label));
        [me sizeField];
    }];
}

- (void)closeField {
    MCGraphvizField *f = _field;
    if (!f) return;
    const BOOL hadKeyboard = self.window.firstResponder == f;
    _field = nil;
    _fieldUndo = nil;
    f.onResign = nil;
    [f removeFromSuperview];
    if (hadKeyboard && _web) {
        _web.grantKeyboard = YES;
        [self.window makeFirstResponder:_web];
        _web.grantKeyboard = NO;
    }
}

- (void)cancelField {
    [self closeField];
}

- (BOOL)commitField {
    if (!_field) return YES;
    NSString *text = _field.string ?: @"";
    const Dot::Target t = _fieldTarget;
    const BOOL rename = _fieldRename;
    if ([text isEqualToString:_fieldStart]) {
        [self closeField];
        return YES;
    }
    std::string src;
    if (![self source:&src]) return NO;   // the field stays, with its text
    const std::string attr = _fieldAttr.empty() ? std::string("label") : _fieldAttr;
    const Dot::Plan plan = rename ? Dot::rename(src, t, Std(text)) : Dot::editLabel(src, t, Std(text), attr);
    if (!plan.ok()) {
        [self refuse:plan.error];   // a name in use: the field stays for another
        return NO;
    }
    Dot::Target keep = t;
    if (rename) keep.name = Std(text);
    [self closeField];
    [self apply:plan to:src name:rename ? @"Rename" : attr == "label" ? @"Edit Label" : @"Edit End Label" keep:keep];
    return YES;
}

- (void)settleField {
    if (!_field) return;
    NSString *now = self.currentSource ? self.currentSource() : nil;
    if (now && _drawnSource && [now isEqualToString:_drawnSource] && [self commitField]) return;
    [self closeField];
}

// Tab in a label field: applied, then the next node's (Shift+Tab the one
// before), in the order the graph makes them.
- (void)fieldGoesOn:(int)step {
    const Dot::Target from = _fieldTarget;
    std::string before = Std(_drawnSource ?: @"");
    if (![self commitField]) return;
    const std::string src = Std(_wanted ?: _drawnSource ?: @"");
    const Dot::Graph g = Dot::parse(src.empty() ? before : src);
    if (g.nodes.empty()) return;
    int at = from.kind == Dot::Target::Kind::Node ? g.nodeIndex(from.name) : -1;
    const int n = (int)g.nodes.size();
    at = at < 0 ? (step > 0 ? 0 : n - 1) : ((at + step) % n + n) % n;
    const Dot::Target next = NodeTarget(g.nodes[at].name);
    _hlTarget = next;
    _extra.clear();
    if (self.onSelect) self.onSelect(next);
    if (_wanted && ![_wanted isEqualToString:_drawnSource]) {
        _pendingField = next;   // after the picture of the new text
        _pendingRename = NO;
        return;
    }
    [self applyHighlight];
    [self openFieldFor:next rename:NO attr:"label"];
}

- (void)pictureDidShow {
    if (_pendingField.kind == Dot::Target::Kind::None) return;
    const Dot::Target t = _pendingField;
    const BOOL rename = _pendingRename;
    _pendingField = Dot::Target();
    if (![self elementForTarget:t]) return;   // not in this picture
    [self openFieldFor:t rename:rename attr:"label"];
}

// NSTextViewDelegate, for the field.
- (BOOL)textView:(NSTextView *)textView doCommandBySelector:(SEL)sel {
    if (textView != _field) return NO;
    if (sel == @selector(insertNewline:)) {
        if (NSApp.currentEvent.modifierFlags & NSEventModifierFlagShift) {
            if (!_fieldRename) [textView insertNewlineIgnoringFieldEditor:nil];
            return YES;
        }
        [self commitField];
        return YES;
    }
    if (sel == @selector(insertNewlineIgnoringFieldEditor:) || sel == @selector(insertLineBreak:)) {
        if (!_fieldRename) [textView insertNewlineIgnoringFieldEditor:nil];
        return YES;
    }
    if (sel == @selector(cancelOperation:)) {
        [self cancelField];
        return YES;
    }
    if (sel == @selector(insertTab:) || sel == @selector(insertBacktab:)) {
        if (_fieldRename) [self commitField];
        else [self fieldGoesOn:sel == @selector(insertTab:) ? 1 : -1];
        return YES;
    }
    return NO;
}

- (void)textDidChange:(NSNotification *)n {
    if (n.object == _field) [self sizeField];
}

- (NSUndoManager *)undoManagerForTextView:(NSTextView *)view {
    return view == _field ? _fieldUndo : nil;
}

// ------------------------------------------------------- the keys
- (BOOL)takeKeyDown:(NSEvent *)e {
    if (e.modifierFlags & (NSEventModifierFlagCommand | NSEventModifierFlagControl | NSEventModifierFlagOption))
        return NO;
    const Dot::Target sel = _hlTarget;
    switch (e.keyCode) {
    case 51:    // Delete
    case 117:   // forward delete
        if (sel.kind == Dot::Target::Kind::None) return NO;
        [self deleteTarget:sel];
        return YES;
    case 36:    // Return
    case 76:    // Enter
        if (sel.kind == Dot::Target::Kind::None) return NO;
        [self editLabelOf:sel];
        return YES;
    case 48: {  // Tab: the next node selected, Shift+Tab the one before
        std::string src = Std(_drawnSource ?: @"");
        const Dot::Graph g = Dot::parse(src);
        if (g.nodes.empty()) return NO;
        const int n = (int)g.nodes.size(), step = (e.modifierFlags & NSEventModifierFlagShift) ? -1 : 1;
        int at = sel.kind == Dot::Target::Kind::Node ? g.nodeIndex(sel.name) : -1;
        at = at < 0 ? (step > 0 ? 0 : n - 1) : ((at + step) % n + n) % n;
        const Dot::Target next = NodeTarget(g.nodes[at].name);
        [self selectTarget:next];
        if (self.onSelect) self.onSelect(next);
        return YES;
    }
    case 53:    // Esc: a drag let go, else the selection
        if (_pageReady)
            [_web callAsyncJavaScript:@"return mcCancelDrag();" arguments:@{} inFrame:nil
                       inContentWorld:WKContentWorld.defaultClientWorld completionHandler:nil];
        if (sel.kind == Dot::Target::Kind::None) return NO;
        [self selectTarget:Dot::Target()];
        if (self.onSelect) self.onSelect(Dot::Target());
        return YES;
    default:
        return NO;
    }
}

// The registry's page keys (Commands.cpp: Command+Return, F2,
// Command+Delete) and the Edit > Graphviz menu, while the picture or its
// field has the keyboard; the controller forwards the menu's from
// elsewhere (EditorController+Graphviz.mm).
- (void)graphvizAddNode:(id)sender {
    const Dot::Target sel = _hlTarget;
    [self addNodeInCluster:sel.kind == Dot::Target::Kind::Cluster ? NSFromStd(sel.name) : nil];
}
- (void)graphvizEditLabel:(id)sender { [self editLabelOf:_hlTarget.kind == Dot::Target::Kind::None ? GraphTarget() : _hlTarget]; }
- (void)graphvizRename:(id)sender { [self renameTarget:_hlTarget]; }
- (void)graphvizDelete:(id)sender { [self deleteTarget:_hlTarget]; }
- (void)graphvizShowSelectionInSource:(id)sender {
    if (_hlTarget.kind != Dot::Target::Kind::None && self.onJump) self.onJump(_hlTarget);
    else NSBeep();
}
- (void)graphvizAddNodeInPicture:(id)sender { [self graphvizAddNode:sender]; }
- (void)graphvizRenameInPicture:(id)sender { [self graphvizRename:sender]; }
- (void)graphvizDeleteInPicture:(id)sender { [self graphvizDelete:sender]; }

- (BOOL)validateMenuItem:(NSMenuItem *)item {
    BOOL handled = NO;
    const BOOL ok = [self validateOptionsItem:item handled:&handled];
    if (handled) return ok;
    const SEL a = item.action;
    const Dot::Target::Kind k = _hlTarget.kind;
    if (a == @selector(graphvizAddNode:) || a == @selector(graphvizAddNodeInPicture:) ||
        a == @selector(graphvizEditLabel:))
        return _drawnSource != nil;
    if (a == @selector(graphvizRename:) || a == @selector(graphvizRenameInPicture:))
        return k == Dot::Target::Kind::Node || k == Dot::Target::Kind::Cluster;
    if (a == @selector(graphvizDelete:) || a == @selector(graphvizDeleteInPicture:))
        return k == Dot::Target::Kind::Node || k == Dot::Target::Kind::Edge;
    if (a == @selector(graphvizShowSelectionInSource:)) return k != Dot::Target::Kind::None;
    return YES;
}

// ------------------------------------------------------- the menu
- (NSMenuItem *)item:(NSString *)title action:(SEL)action object:(id)object in:(NSMenu *)menu {
    NSMenuItem *it = [menu addItemWithTitle:title action:action keyEquivalent:@""];
    it.target = self;
    it.representedObject = object;
    return it;
}

- (NSMenu *)colorMenuFor:(NSString *)attr now:(const std::string &)now {
    NSMenu *m = [[NSMenu alloc] initWithTitle:attr];
    for (const Dot::NamedColor &c : Dot::menuColors()) {
        NSString *name = @(c.name);
        NSMenuItem *it = [self item:name action:@selector(menuSetAttribute:) object:@[attr, name] in:m];
        it.image = Swatch(ColorOf(c.rgb));
        if (now == c.name) it.state = NSControlStateValueOn;
    }
    [m addItem:[NSMenuItem separatorItem]];
    [self item:@"Other…" action:@selector(menuOtherColor:) object:attr in:m];
    return m;
}

- (NSMenu *)menuForTarget:(Dot::Target)t {
    MCGraphvizMenu *menu = [[MCGraphvizMenu alloc] initWithTitle:@"Graph"];
    menu.target = t;
    menu.autoenablesItems = NO;
    const Dot::Graph g = Dot::parse(Std(_drawnSource ?: @""));
    auto now = [&](const char *name) { return g.attribute(t, name).text; };
    auto submenu = [&](NSString *title, NSMenu *sub) {
        NSMenuItem *it = [menu addItemWithTitle:title action:nil keyEquivalent:@""];
        it.submenu = sub;
    };
    auto choices = [&](NSString *title, const char *attr, const std::vector<std::string> &values) {
        NSMenu *sub = [[NSMenu alloc] initWithTitle:title];
        const std::string cur = now(attr);
        for (const std::string &v : values) {
            NSMenuItem *it = [self item:NSFromStd(v) action:@selector(menuSetAttribute:)
                                 object:@[@(attr), NSFromStd(v)] in:sub];
            if (cur == v) it.state = NSControlStateValueOn;
        }
        submenu(title, sub);
    };
    const BOOL node = t.kind == Dot::Target::Kind::Node, edge = t.kind == Dot::Target::Kind::Edge;
    const BOOL cluster = t.kind == Dot::Target::Kind::Cluster, graph = t.kind == Dot::Target::Kind::Graph;
    if (graph || cluster) {
        [self item:cluster ? @"Add Node Here" : @"Add Node" action:@selector(menuAddNode:)
            object:cluster ? NSFromStd(t.name) : @"" in:menu];
        [self item:cluster ? @"Add Invisible Node Here" : @"Add Invisible Node"
            action:@selector(menuAddInvisibleNode:) object:cluster ? NSFromStd(t.name) : @"" in:menu];
    }
    NSMenuItem *label = [self item:graph ? @"Edit Graph Label" : @"Edit Label" action:@selector(menuEditLabel:)
                            object:nil in:menu];
    if (!graph) {
        label.keyEquivalent = @"\r";
        label.keyEquivalentModifierMask = 0;
    }
    if (node || cluster) {
        NSMenuItem *rn = [self item:@"Rename…" action:@selector(menuRename:) object:nil in:menu];
        rn.keyEquivalent = [NSString stringWithFormat:@"%C", (unichar)NSF2FunctionKey];
        rn.keyEquivalentModifierMask = 0;
    }
    [menu addItem:[NSMenuItem separatorItem]];
    if (node) choices(@"Shape", "shape", Dot::menuShapes());
    if (!graph) submenu(@"Color", [self colorMenuFor:@"color" now:now("color")]);
    if (node || cluster) submenu(@"Fill Color", [self colorMenuFor:@"fillcolor" now:now("fillcolor")]);
    if (!graph) {
        NSMenu *sub = [[NSMenu alloc] initWithTitle:@"Style"];
        const std::string cur = now("style");
        for (const std::string &w : Dot::menuStyles(t.kind)) {
            NSMenuItem *it = [self item:Capitalized(w) action:@selector(menuSetAttribute:)
                                 object:@[@"style", NSFromStd(w)] in:sub];
            if (Dot::styleHas(cur, w)) it.state = NSControlStateValueOn;
        }
        submenu(@"Style", sub);
    }
    if (edge) choices(@"Arrowhead", "arrowhead", Dot::menuArrowheads());
    if (graph) submenu(@"Background Color", [self colorMenuFor:@"bgcolor" now:now("bgcolor")]);
    NSMenuItem *remove = [self item:@"Remove Style" action:@selector(menuRemoveStyle:) object:nil in:menu];
    bool styled = false;
    for (const std::string &a : Dot::styleAttributes(t.kind)) styled = styled || g.attribute(t, a).present();
    remove.enabled = styled;
    [self addOptionsTo:menu for:t graph:g];
    if (node || edge) {
        [menu addItem:[NSMenuItem separatorItem]];
        NSMenuItem *del = [self item:@"Delete" action:@selector(menuDelete:) object:nil in:menu];
        del.keyEquivalent = [NSString stringWithFormat:@"%C", (unichar)NSBackspaceCharacter];
        del.keyEquivalentModifierMask = 0;
    }
    if (!graph) {
        [menu addItem:[NSMenuItem separatorItem]];
        [self item:@"Show in Source" action:@selector(menuShowInSource:) object:nil in:menu];
    }
    return menu;
}

- (void)menuAddNode:(NSMenuItem *)sender {
    NSString *cluster = [sender.representedObject isKindOfClass:NSString.class] ? sender.representedObject : nil;
    [self addNodeInCluster:cluster.length ? cluster : nil];
}
- (void)menuEditLabel:(id)sender { [self editLabelOf:[self targetOf:sender]]; }
- (void)menuRename:(id)sender { [self renameTarget:[self targetOf:sender]]; }
- (void)menuDelete:(id)sender { [self deleteTarget:[self targetOf:sender]]; }
- (void)menuShowInSource:(id)sender {
    if (self.onJump) self.onJump([self targetOf:sender]);
}
- (void)menuRemoveStyle:(id)sender {
    std::string src;
    if (![self source:&src]) return;
    const Dot::Plan plan = Dot::onEach(src, [self actingOn:[self targetOf:sender]], Dot::removeStyle);
    [self apply:plan to:src name:@"Remove Style" keepAll:self.selectedTargets];
}
- (void)menuSetAttribute:(NSMenuItem *)sender {
    NSArray *pair = sender.representedObject;
    if (![pair isKindOfClass:NSArray.class] || pair.count != 2) return;
    [self setAttribute:Std(pair[0]) value:Std(pair[1]) on:[self targetOf:sender]];
}

// Other…: the system's color panel, its color written as #RRGGBB when the
// user lets go of it.
- (void)menuOtherColor:(NSMenuItem *)sender {
    _colorAttr = [sender.representedObject copy];
    _colorTargets = [self actingOn:[self targetOf:sender]];
    NSColorPanel *panel = NSColorPanel.sharedColorPanel;
    panel.continuous = NO;
    panel.showsAlpha = NO;
    [panel setTarget:self];
    [panel setAction:@selector(colorPanelChanged:)];
    [panel orderFront:nil];
}

- (void)colorPanelChanged:(NSColorPanel *)panel {
    if (!_colorAttr || _colorTargets.empty()) return;
    NSColor *c = [panel.color colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (!c) return;
    NSString *hex = [NSString stringWithFormat:@"#%02X%02X%02X", (int)lround(c.redComponent * 255),
                                               (int)lround(c.greenComponent * 255), (int)lround(c.blueComponent * 255)];
    std::string src;
    if (![self source:&src]) return;
    const std::string attr = Std(_colorAttr), value = Std(hex);
    const Dot::Plan plan = Dot::onEach(src, _colorTargets, [&](const std::string &s, const Dot::Target &x) {
        return attr == "fillcolor" ? Dot::setFillColor(s, x, value) : Dot::setAttribute(s, x, attr, value);
    });
    [self apply:plan to:src name:@"Style" keepAll:self.selectedTargets];
}

@end
