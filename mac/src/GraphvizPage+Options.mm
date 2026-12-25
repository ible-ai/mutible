// GraphvizPage+Options.mm — MCGraphvizPage: the picture's menus beyond the
// style menu (GraphvizPage.h says what they hold). The canvas's Layout
// submenu writes the graph's attributes (the engine, splines, spacing,
// packing, ...), Node Options and Edge Options a node's or an edge's (each
// on everything of its kind selected), every option as the core's
// Dot::Option lists them (DotEdits.h): presets, Default to remove it, and
// Custom… for a value of one's own, typed in a box at the right click
// (Return applies, Esc cancels, a value the core refuses keeps the box).
// Hidden nodes and edges: Add Invisible Node, Make Invisible or Visible,
// and Show Hidden Nodes and Edges (GraphvizPage.mm draws them). Ranks:
// Same Rank on the nodes selected, Remove from Same Rank, and a node's
// rank (min, max, source, sink). Every change is one undo step, the
// selection kept.
#import "GraphvizPageIvars.h"
#import "AppSettings.h"
#include "DotEdits.h"
#include "DotGraph.h"

namespace {

NSString *NSFromStd(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}

std::string Std(NSString *s) { return s.UTF8String ?: ""; }

std::vector<std::string> NodeNames(const std::vector<Dot::Target> &targets) {
    std::vector<std::string> out;
    for (const Dot::Target &t : targets)
        if (t.kind == Dot::Target::Kind::Node) out.push_back(t.name);
    return out;
}

}  // namespace

@implementation MCGraphvizValueBox
- (BOOL)isFlipped { return YES; }
@end

@implementation MCGraphvizPage (Options)

// ------------------------------------------------------- the edits
- (void)setOption:(NSString *)attr value:(NSString *)value on:(const std::vector<Dot::Target> &)targets {
    if (targets.empty()) {
        NSBeep();
        return;
    }
    std::string src;
    if (![self source:&src]) return;
    const Dot::Option *o = Dot::findOption(targets[0].kind, Std(attr));
    NSString *name = o ? NSFromStd(o->title) : attr;
    [self apply:Dot::setOption(src, targets, Std(attr), Std(value)) to:src name:name keepAll:self.selectedTargets];
}

- (void)addInvisibleNodeInCluster:(NSString *)cluster {
    std::string src;
    if (![self source:&src]) return;
    const Dot::Plan plan = Dot::addInvisibleNode(src, Std(cluster));
    Dot::Target keep;
    keep.kind = Dot::Target::Kind::Node;
    keep.name = plan.id;
    if ([self apply:plan to:src name:@"Add Invisible Node" keep:keep] && !MCGraphvizShowsHidden())
        [self say:[NSString stringWithFormat:@"%@ added, invisible: View > Show Hidden Nodes and Edges shows it",
                                             NSFromStd(plan.id)]];
}

- (void)setInvisible:(BOOL)invisible on:(const std::vector<Dot::Target> &)targets {
    std::string src;
    if (![self source:&src]) return;
    [self apply:Dot::setInvisible(src, targets, invisible) to:src
           name:invisible ? @"Make Invisible" : @"Make Visible" keepAll:self.selectedTargets];
    if (invisible && !MCGraphvizShowsHidden())
        [self say:@"Made invisible: View > Show Hidden Nodes and Edges shows it to select"];
}

- (void)sameRankOf:(const std::vector<Dot::Target> &)targets {
    std::string src;
    if (![self source:&src]) return;
    [self apply:Dot::setRank(src, NodeNames(targets), "same") to:src name:@"Same Rank" keepAll:self.selectedTargets];
}

- (void)removeFromRank:(const std::vector<Dot::Target> &)targets {
    std::string src;
    if (![self source:&src]) return;
    [self apply:Dot::removeFromRank(src, NodeNames(targets)) to:src name:@"Remove from Same Rank"
        keepAll:self.selectedTargets];
}

// ------------------------------------------------------- the menu
- (void)addOptionsTo:(NSMenu *)menu for:(Dot::Target)t graph:(const Dot::Graph &)g {
    const BOOL node = t.kind == Dot::Target::Kind::Node, edge = t.kind == Dot::Target::Kind::Edge;
    const BOOL graph = t.kind == Dot::Target::Kind::Graph;
    if (graph || node || edge) {
        NSString *title = graph ? @"Layout" : node ? @"Node Options" : @"Edge Options";
        NSMenu *sub = [[NSMenu alloc] initWithTitle:title];
        bool any = false;
        for (const Dot::Option &o : Dot::optionsFor(t.kind)) {
            [self addOption:o for:t graph:g to:sub];
            any = any || g.attribute(t, o.attr).present();
        }
        if (graph) {
            [sub addItem:[NSMenuItem separatorItem]];
            NSMenuItem *rm = [self item:@"Remove Layout Options" action:@selector(menuRemoveLayout:) object:nil in:sub];
            rm.enabled = any;
        }
        [menu addItemWithTitle:title action:nil keyEquivalent:@""].submenu = sub;
    }
    if (graph) {
        [menu addItem:[NSMenuItem separatorItem]];
        NSMenuItem *show = [self item:@"Show Hidden Nodes and Edges" action:@selector(menuToggleHidden:)
                               object:nil in:menu];
        show.state = MCGraphvizShowsHidden() ? NSControlStateValueOn : NSControlStateValueOff;
        return;
    }
    const std::vector<Dot::Target> acting = [self actingOn:t];
    [self item:Dot::isInvisible(g, t) ? @"Make Visible" : @"Make Invisible" action:@selector(menuToggleInvisible:)
        object:nil in:menu];
    if (!node) return;
    [menu addItem:[NSMenuItem separatorItem]];
    NSMenuItem *same = [self item:@"Same Rank" action:@selector(menuSameRank:) object:nil in:menu];
    same.enabled = NodeNames(acting).size() >= 2;
    int group = -1;
    for (const std::string &n : NodeNames(acting))
        if (group < 0) group = Dot::rankGroupOf(g, n);
    const std::string rank = group >= 0 ? Dot::rankOf(g, group) : "";
    NSMenuItem *out = [self item:rank.empty() || rank == "same" ? @"Remove from Same Rank"
                                 : [NSString stringWithFormat:@"Remove from Rank (%@)", NSFromStd(rank)]
                          action:@selector(menuRemoveFromRank:) object:nil in:menu];
    out.enabled = group >= 0;
    NSMenu *ranks = [[NSMenu alloc] initWithTitle:@"Rank"];
    for (const auto &r : Dot::menuRanks()) {
        NSMenuItem *it = [self item:NSFromStd(r.second) action:@selector(menuSetRank:) object:NSFromStd(r.first)
                                 in:ranks];
        if (rank == r.first) it.state = NSControlStateValueOn;
    }
    [menu addItemWithTitle:@"Rank" action:nil keyEquivalent:@""].submenu = ranks;
}

// One option's item: a toggle, a label to edit, or a submenu of presets,
// Custom… and Default.
- (void)addOption:(const Dot::Option &)o for:(Dot::Target)t graph:(const Dot::Graph &)g to:(NSMenu *)menu {
    using K = Dot::Option::Kind;
    NSString *title = NSFromStd(Dot::optionTitle(o));
    NSString *attr = NSFromStd(o.attr);
    const Dot::Id now = g.attribute(t, o.attr);
    const std::string cur = now.text;
    if (o.kind == K::Toggle) {
        const bool on = Dot::optionIsOn(o, cur);
        NSMenuItem *it = [self item:title action:@selector(menuSetOption:)
                             object:@[attr, on ? @"" : NSFromStd(o.on)] in:menu];
        it.state = on ? NSControlStateValueOn : NSControlStateValueOff;
        return;
    }
    if (o.kind == K::Label) {
        [self item:[title stringByAppendingString:@"…"] action:@selector(menuEditEndLabel:) object:attr in:menu];
        return;
    }
    NSMenu *sub = nil;
    if (o.kind == K::Color) {
        sub = [self colorMenuFor:attr now:cur];
    } else {
        sub = [[NSMenu alloc] initWithTitle:title];
        std::vector<std::pair<std::string, std::string>> values = o.values;
        if (o.kind == K::Cluster)
            for (const Dot::Subgraph &sg : g.subgraphs)
                if (sg.isCluster() && sg.name.present() && sg.hasBody) values.push_back({sg.name.text, ""});
        if (o.attr == "group") {   // the groups the graph has
            for (const Dot::Graph::Node &n : g.nodes) {
                Dot::Target nt;
                nt.kind = Dot::Target::Kind::Node;
                nt.name = n.name;
                const std::string v = g.attribute(nt, "group").text;
                if (v.empty()) continue;
                bool seen = false;
                for (const auto &x : values) seen = seen || x.first == v;
                if (!seen) values.push_back({v, ""});
            }
        }
        bool preset = false;
        for (const auto &v : values) {
            NSMenuItem *it = [self item:NSFromStd(v.second.empty() ? v.first : v.second)
                                 action:@selector(menuSetOption:) object:@[attr, NSFromStd(v.first)] in:sub];
            if (now.present() && cur == v.first) {
                it.state = NSControlStateValueOn;
                preset = true;
            }
        }
        if (o.kind == K::Cluster && values.empty()) {
            NSMenuItem *none = [sub addItemWithTitle:@"No Clusters" action:nil keyEquivalent:@""];
            none.enabled = NO;
        }
        if (o.custom) {
            if (!values.empty()) [sub addItem:[NSMenuItem separatorItem]];
            NSString *words = o.attr == "group" ? @"New Group…" : @"Custom…";
            if (now.present() && !preset && o.attr != "group")
                words = [NSString stringWithFormat:@"Custom (%@)…", NSFromStd(cur)];
            NSMenuItem *it = [self item:words action:@selector(menuCustomOption:) object:attr in:sub];
            if (now.present() && !preset) it.state = NSControlStateValueOn;
        }
    }
    [sub addItem:[NSMenuItem separatorItem]];
    NSMenuItem *def = [self item:@"Default" action:@selector(menuSetOption:) object:@[attr, @""] in:sub];
    def.enabled = now.present();
    [menu addItemWithTitle:title action:nil keyEquivalent:@""].submenu = sub;
}

- (void)menuSetOption:(NSMenuItem *)sender {
    NSArray *pair = sender.representedObject;
    if (![pair isKindOfClass:NSArray.class] || pair.count != 2) return;
    [self setOption:pair[0] value:pair[1] on:[self actingOn:[self targetOf:sender]]];
}

- (void)menuCustomOption:(NSMenuItem *)sender {
    [self openValueFieldFor:sender.representedObject on:[self actingOn:[self targetOf:sender]] at:_menuPoint];
}

- (void)menuEditEndLabel:(NSMenuItem *)sender {
    [self openFieldFor:[self targetOf:sender] rename:NO attr:Std(sender.representedObject)];
}

- (void)menuRemoveLayout:(id)sender {
    std::string src;
    if (![self source:&src]) return;
    std::vector<Dot::Step> steps;
    Dot::Target g;
    g.kind = Dot::Target::Kind::Graph;
    for (const Dot::Option &o : Dot::optionsFor(Dot::Target::Kind::Graph)) {
        const std::string attr = o.attr;
        steps.push_back([g, attr](const std::string &s) { return Dot::removeAttribute(s, g, attr); });
    }
    [self apply:Dot::chain(src, steps) to:src name:@"Remove Layout Options" keepAll:self.selectedTargets];
}

- (void)menuToggleHidden:(id)sender {
    MCGraphvizToggleShowHidden();
    [self say:MCGraphvizShowsHidden() ? @"Hidden nodes and edges show, ghosted" : @"Hidden nodes and edges are hidden"];
}

- (void)menuAddInvisibleNode:(NSMenuItem *)sender {
    NSString *cluster = [sender.representedObject isKindOfClass:NSString.class] ? sender.representedObject : nil;
    [self addInvisibleNodeInCluster:cluster.length ? cluster : nil];
}

- (void)menuToggleInvisible:(id)sender {
    const Dot::Target t = [self targetOf:sender];
    const Dot::Graph g = Dot::parse(Std(_drawnSource ?: @""));
    [self setInvisible:!Dot::isInvisible(g, t) on:[self actingOn:t]];
}

- (void)menuSameRank:(id)sender { [self sameRankOf:[self actingOn:[self targetOf:sender]]]; }
- (void)menuRemoveFromRank:(id)sender { [self removeFromRank:[self actingOn:[self targetOf:sender]]]; }

- (void)menuSetRank:(NSMenuItem *)sender {
    std::string src;
    if (![self source:&src]) return;
    const std::vector<std::string> nodes = NodeNames([self actingOn:[self targetOf:sender]]);
    [self apply:Dot::setRank(src, nodes, Std(sender.representedObject)) to:src name:@"Rank"
        keepAll:self.selectedTargets];
}

// ------------------------------------------------ Edit > Graphviz
- (void)graphvizAddInvisibleNode:(id)sender {
    const Dot::Target sel = _hlTarget;
    [self addInvisibleNodeInCluster:sel.kind == Dot::Target::Kind::Cluster ? NSFromStd(sel.name) : nil];
}

- (void)graphvizToggleInvisible:(id)sender {
    if (_hlTarget.kind == Dot::Target::Kind::None || _hlTarget.kind == Dot::Target::Kind::Graph) {
        NSBeep();
        return;
    }
    const Dot::Graph g = Dot::parse(Std(_drawnSource ?: @""));
    [self setInvisible:!Dot::isInvisible(g, _hlTarget) on:[self actingOn:_hlTarget]];
}

- (void)graphvizSameRank:(id)sender { [self sameRankOf:self.selectedTargets]; }
- (void)graphvizRemoveFromRank:(id)sender { [self removeFromRank:self.selectedTargets]; }

- (BOOL)validateOptionsItem:(NSMenuItem *)item handled:(BOOL *)handled {
    const SEL a = item.action;
    *handled = YES;
    const std::vector<Dot::Target> sel = self.selectedTargets;
    if (a == @selector(graphvizAddInvisibleNode:)) return _drawnSource != nil;
    if (a == @selector(graphvizToggleInvisible:)) {
        const Dot::Target::Kind k = _hlTarget.kind;
        const bool ok = k == Dot::Target::Kind::Node || k == Dot::Target::Kind::Edge || k == Dot::Target::Kind::Cluster;
        const bool invisible = ok && Dot::isInvisible(Dot::parse(Std(_drawnSource ?: @"")), _hlTarget);
        item.title = invisible ? @"Make Visible" : @"Make Invisible";
        return ok;
    }
    if (a == @selector(graphvizSameRank:)) return NodeNames(sel).size() >= 2;
    if (a == @selector(graphvizRemoveFromRank:)) {
        const Dot::Graph g = Dot::parse(Std(_drawnSource ?: @""));
        for (const std::string &n : NodeNames(sel))
            if (Dot::rankGroupOf(g, n) >= 0) return YES;
        return NO;
    }
    *handled = NO;
    return NO;
}

// ------------------------------------------------- the value field
- (NSTextField *)valueField { return _valueBox.field; }

- (void)openValueFieldFor:(NSString *)attr on:(const std::vector<Dot::Target> &)targets at:(NSPoint)point {
    [self closeValueBox];
    if (targets.empty() || ![self commitField]) return;
    const Dot::Option *o = Dot::findOption(targets[0].kind, Std(attr));
    const Dot::Graph g = Dot::parse(Std(_drawnSource ?: @""));
    AppSettings *app = [AppSettings shared];
    NSColor *fg = [app text:Surface::Editor];
    MCGraphvizValueBox *box = [[MCGraphvizValueBox alloc] initWithFrame:NSMakeRect(0, 0, 240, 78)];
    box.wantsLayer = YES;
    box.layer.backgroundColor = [app background:Surface::Editor].CGColor;
    box.layer.cornerRadius = 6;
    box.layer.borderWidth = 1.5;
    box.layer.borderColor = [app markdown:MarkdownColor::Link].CGColor;
    box.layer.shadowOpacity = 0.25;
    box.layer.shadowRadius = 6;
    box.layer.shadowOffset = NSMakeSize(0, -2);
    NSString *words = NSFromStd(o ? Dot::optionTitle(*o) : Std(attr));
    if (targets.size() > 1) words = [words stringByAppendingFormat:@", %lu selected", (unsigned long)targets.size()];
    box.title = [NSTextField labelWithString:words];
    box.title.font = [NSFont systemFontOfSize:11 weight:NSFontWeightSemibold];
    box.title.textColor = fg;
    box.title.frame = NSMakeRect(10, 8, 220, 16);
    box.field = [NSTextField textFieldWithString:NSFromStd(g.attribute(targets.back(), Std(attr)).text)];
    box.field.frame = NSMakeRect(10, 28, 220, 22);
    box.field.delegate = self;
    box.field.placeholderString = o && o->kind == Dot::Option::Kind::Number ? @"a number" : @"a value";
    box.hint = [NSTextField labelWithString:@"Return applies, Esc cancels, empty removes it"];
    box.hint.font = [NSFont systemFontOfSize:10];
    box.hint.textColor = [fg colorWithAlphaComponent:0.6];
    box.hint.frame = NSMakeRect(10, 54, 220, 14);
    [box addSubview:box.title];
    [box addSubview:box.field];
    [box addSubview:box.hint];
    // At the click, kept inside the page.
    const NSRect b = self.bounds;
    NSRect r = NSMakeRect(point.x, point.y, NSWidth(box.frame), NSHeight(box.frame));
    r.origin.x = MIN(MAX(r.origin.x, 8), MAX(8, NSWidth(b) - NSWidth(r) - 8));
    r.origin.y = MIN(MAX(r.origin.y, 8), MAX(8, NSHeight(b) - NSHeight(r) - 8));
    box.frame = r;
    _valueBox = box;
    _valueAttr = Std(attr);
    _valueTargets = targets;
    [self addSubview:box positioned:NSWindowAbove relativeTo:nil];
    [self.window makeFirstResponder:box.field];
    [box.field selectText:nil];
}

- (void)closeValueBox {
    MCGraphvizValueBox *box = _valueBox;
    if (!box) return;
    NSResponder *fr = self.window.firstResponder;
    const BOOL hadKeyboard = fr == box.field ||
        ([fr isKindOfClass:NSTextView.class] && ((NSTextView *)fr).delegate == (id)box.field);
    _valueBox = nil;
    box.field.delegate = nil;
    [box removeFromSuperview];
    _valueTargets.clear();
    if (hadKeyboard && _web) {
        _web.grantKeyboard = YES;
        [self.window makeFirstResponder:_web];
        _web.grantKeyboard = NO;
    }
}

- (void)cancelValueField { [self closeValueBox]; }

- (BOOL)commitValueField {
    if (!_valueBox) return YES;
    NSString *text = [_valueBox.field.stringValue
        stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
    const std::vector<Dot::Target> targets = _valueTargets;
    const Dot::Option *o = targets.empty() ? nullptr : Dot::findOption(targets[0].kind, _valueAttr);
    if (o && text.length) {
        const std::string why = Dot::checkOptionValue(*o, Std(text));
        if (!why.empty()) {
            [self refuse:why];   // the box stays, for another
            return NO;
        }
    }
    std::string src;
    if (![self source:&src]) return NO;
    const Dot::Plan plan = Dot::setOption(src, targets, _valueAttr, Std(text));
    if (!plan.ok()) {
        [self refuse:plan.error];
        return NO;
    }
    NSString *name = o ? NSFromStd(o->title) : NSFromStd(_valueAttr);
    [self closeValueBox];
    [self apply:plan to:src name:name keepAll:self.selectedTargets];
    return YES;
}

// NSTextFieldDelegate: Return and Esc in the value field; leaving it
// cancels.
- (BOOL)control:(NSControl *)control textView:(NSTextView *)textView doCommandBySelector:(SEL)sel {
    if (!_valueBox || control != _valueBox.field) return NO;
    if (sel == @selector(insertNewline:)) {
        [self commitValueField];
        return YES;
    }
    if (sel == @selector(cancelOperation:)) {
        [self cancelValueField];
        return YES;
    }
    return NO;
}

- (void)controlTextDidEndEditing:(NSNotification *)n {
    if (!_valueBox || n.object != _valueBox.field) return;
    MCGraphvizValueBox *box = _valueBox;
    dispatch_async(dispatch_get_main_queue(), ^{
        // Still on show and the keyboard elsewhere: let go of.
        if (self->_valueBox != box) return;
        NSResponder *fr = self.window.firstResponder;
        if (fr == box.field || ([fr isKindOfClass:NSTextView.class] && ((NSTextView *)fr).delegate == (id)box.field))
            return;
        [self closeValueBox];
    });
}

@end
