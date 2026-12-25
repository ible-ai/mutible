// DotEdits.h — pure C++, no I/O. The edits a picture of a graph can make to
// its DOT source (the Graphviz page's editing, macOS first): each takes the
// source as it is now and gives the smallest text edits that make the
// change, or a reason it cannot. Nothing here keeps state; the caller
// applies the edits (as one undo step) and draws the graph again.
//
// Every edit reads the source with Dot::parse (DotGraph.h), so a Target
// passed in must come from a parse of that same source (an edge is known
// by its index in Graph::edges).
//
// What the edits keep: the file's own spelling of everything they do not
// change (quoting, ports, comments, line breaks), its indentation (a new
// statement is indented as the statements beside it, with tabs when the file
// uses them), and whether its statements end in ';'. What they never do:
// touch a name inside a string (a label naming a node is left as written),
// drop a node by accident (deleting an edge keeps a node that edge alone
// named, as a statement of its own), or reorder edges (Graphviz numbers them
// in order, and a picture's edges are matched to the source that way).
//
// Edges written as a chain (a -> b -> c [color=red]) share one statement and
// its attributes. An edit to one of them splits the chain at that edge into
// statements of their own, the others keeping the attributes they had. An
// edge made by a { } group (a -> {b c}) shares its statement with its
// siblings in a way no split keeps, so such an edit is refused, with
// words saying so, unless the statement makes that edge alone.
#pragma once
#include "DotGraph.h"
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace Dot {

// Replace bytes [begin, end) of the source with `text`.
struct TextEdit {
    size_t begin = 0, end = 0;
    std::string text;
};

struct Plan {
    std::vector<TextEdit> edits;   // ascending and apart, in the source's bytes
    std::string error;             // why it cannot be done (edits empty then)
    std::string id;                // addNode: the new node's name
    bool ok() const { return error.empty(); }
};

// The source with `edits` (ascending and apart) made. (Not named apply:
// argument-dependent lookup finds std::apply for a std::string.)
std::string applyEdits(const std::string &src, const std::vector<TextEdit> &edits);

// The first of n1, n2, ... (or `prefix`1, ...) that names no node.
std::string nextFreeId(const Graph &g, const std::string &prefix = "n");

using Attrs = std::vector<std::pair<std::string, std::string>>;

// The label of a node, an edge, a cluster or the graph, set to show `text`
// (a quoted string, line breaks as \n, labelSource). An HTML label stays
// HTML: `text` is then written between < > as given, its markup included.
Plan setLabel(const std::string &src, const Target &t, const std::string &text,
              const std::string &attr = "label");

// Attribute `name` set to `value` (as Graphviz reads it; written bare when
// it can be, else quoted, formatId) on a node (every declaration that sets it
// already, else its first, else a new statement naming it beside the first
// statement that mentions it), an edge (its statement's list), or a cluster
// or the graph (an assignment in its body, replaced where one exists, else
// added at the body's top). setAttributeRaw writes `valueSource` exactly as
// given (an HTML string, a quoted string made elsewhere).
Plan setAttribute(const std::string &src, const Target &t, const std::string &name,
                  const std::string &value);
Plan setAttributeRaw(const std::string &src, const Target &t, const std::string &name,
                     const std::string &valueSource);
// Attribute `name` removed from wherever setAttribute would set it (every
// declaration of a node; a list left empty goes, and a graph [...]
// statement left empty goes too). Nothing to remove is not an error: the
// plan has no edits.
Plan removeAttribute(const std::string &src, const Target &t, const std::string &name);

// A new node statement at the end of the graph's body, or of the cluster
// named `cluster`: `id` (nextFreeId when empty; an id already used is
// refused) with `attrs`. An empty source becomes "digraph {\n    n1;\n}".
// The plan's `id` names the node.
Plan addNode(const std::string &src, const std::string &id = "", const Attrs &attrs = {},
             const std::string &cluster = "");
// A new edge statement at the end of the graph's body: tail -> head (-- in
// an undirected graph) with `attrs`.
Plan addEdge(const std::string &src, const std::string &tail, const std::string &head,
             const Attrs &attrs = {});

// The node gone: its declarations, and every edge naming it. A chain loses
// the edges on either side of it (a -> b -> c without b leaves a and c, each
// kept as a statement of its own when nothing else names it; a -> b -> c -> d
// leaves c -> d); a { } group drops its mention.
Plan deleteNode(const std::string &src, const std::string &name);
// The edge gone (by its index in Graph::edges). The chain around it is
// split; an end no other statement names stays as a node statement.
Plan deleteEdge(const std::string &src, int edge);
// deleteNode or deleteEdge, by the target's kind (others are refused).
Plan deleteTarget(const std::string &src, const Target &t);

// A node's name changed everywhere it is used, as an ID: declarations and
// edge ends, ports kept, quoted ones kept quoted; never inside a string (a
// label). A cluster's (every subgraph of that name, and the lhead and ltail
// attributes naming it) or the graph's name the same way. A new name already
// in use is refused (it would merge two nodes).
Plan rename(const std::string &src, const Target &t, const std::string &newName);

// ------------------------------------------- several edits as one step
// One edit taking `from` to `to`: the bytes between their common start and
// their common end (none when they are equal).
std::vector<TextEdit> editsBetween(const std::string &from, const std::string &to);
// Each step run on the source the one before it left; the plan makes the
// whole change at once (editsBetween the source and the last step's), so
// the picture's gestures that make two changes (a node and the edge to
// it) are one undo step. Its id is the last id a step gave; the first
// refusal refuses the lot.
using Step = std::function<Plan(const std::string &)>;
Plan chain(const std::string &src, const std::vector<Step> &steps);

// A new node (nextFreeId, in subgraph `cluster` when given) and an edge to
// it from `tail`: a drag from a node dropped on empty canvas. The plan's id
// names the new node.
Plan addNodeFrom(const std::string &src, const std::string &tail, const std::string &cluster = "");

// -------------------------------------------------- labels in place
// What a label field opens with for a target: its label as it shows
// (labelText), else for a node its name (Graphviz shows the name when no
// label is set, and for \N), else "". `html` (may be null) says the label
// is an HTML one, given as its markup.
// `attr` names another label attribute (an edge's headlabel or
// taillabel), which shows nothing when unset.
std::string labelForEditing(const Graph &g, const Target &t, bool *html = nullptr,
                            const std::string &attr = "label");
// The label set from a label field's text: no edits when the text is what
// labelForEditing gave (Return on an unchanged field writes nothing). An
// emptied headlabel or taillabel is removed.
Plan editLabel(const std::string &src, const Target &t, const std::string &text,
               const std::string &attr = "label");

// ------------------------------------------------- the style menu
// The words of a style attribute (comma separated, as Graphviz reads
// "filled,rounded" or "dashed, bold"), with `word` put in or taken out. A
// line style (solid, dashed, dotted, invis) replaces any other, and solid,
// the default, is never written; the rest are kept once each. Spaces after
// commas go; the words' order stays.
std::string styleWith(const std::string &style, const std::string &word, bool on);
// Whether the style holds the word (solid: when it holds no line style).
bool styleHas(const std::string &style, const std::string &word);
// The target's style with `word` turned on, or off when it is on already
// (a line style is only ever turned on; solid takes the others away). An
// empty style is removed.
Plan toggleStyle(const std::string &src, const Target &t, const std::string &word);
// The style with `word` put in (on) or taken out, whatever it was; an
// empty style is removed.
Plan setStyleWord(const std::string &src, const Target &t, const std::string &word, bool on);
// The fill color set and "filled" added to the style, as a fill shows only
// then.
Plan setFillColor(const std::string &src, const Target &t, const std::string &color);
// The attributes the menu writes on a target of this kind (Node: shape,
// color, fillcolor, style; Edge: color, style, arrowhead; Cluster: color,
// fillcolor, style; Graph: rankdir, bgcolor), and every one of them removed
// as one step.
std::vector<std::string> styleAttributes(Target::Kind kind);
Plan removeStyle(const std::string &src, const Target &t);

// The menu's choices, in its order: shapes, the style words for a kind
// (edges have no fill or corners), arrowheads, rankdir's directions with
// their words ("TB" "Top to Bottom"), and a short palette of Graphviz's
// color names with their sRGB values for the swatches.
const std::vector<std::string> &menuShapes();
std::vector<std::string> menuStyles(Target::Kind kind);
const std::vector<std::string> &menuArrowheads();
const std::vector<std::pair<std::string, std::string>> &menuDirections();
struct NamedColor {
    const char *name;
    unsigned rgb;   // 0xRRGGBB
};
const std::vector<NamedColor> &menuColors();

// ------------------------------------------------ several selected
// `edit` made on each target in turn, as one plan (chain): the picture's
// menus acting on everything selected. A target the source no longer has
// refuses the lot. With no targets, refused.
using TargetEdit = std::function<Plan(const std::string &, const Target &)>;
Plan onEach(const std::string &src, const std::vector<Target> &targets, const TargetEdit &edit);
// Every target deleted as one step: edges first, the last first (so the
// others keep their numbers), then nodes. A cluster refuses the lot.
Plan deleteTargets(const std::string &src, const std::vector<Target> &targets);

// ------------------------------------------------- the option menus
// One attribute the picture's menus offer beyond the style menu: Layout
// (the graph's, on the canvas), Node Options and Edge Options. Each is
// set, and removed again ("Default" in its submenu), as setAttribute and
// removeAttribute do.
struct Option {
    enum class Kind {
        Choice,    // one of `values` (and a typed one when `custom`)
        Number,    // a number: `values` are presets, Custom... types one
        Toggle,    // on writes `on`, off removes the attribute
        Text,      // typed (presets in `values`, if any)
        Color,     // the style menu's colors
        Compass,   // a port's compass point: n ne e se s sw w nw c
        Cluster,   // a cluster's name (lhead, ltail; compound=true follows)
        Label,     // edited in place, as a label is (headlabel, taillabel)
    };
    std::string attr;    // "nodesep"
    std::string title;   // "Node Spacing"
    Kind kind = Kind::Choice;
    // The presets, in the menu's order: the value written, and its words
    // ("" shows the value itself).
    std::vector<std::pair<std::string, std::string>> values;
    bool custom = false;   // Custom... opens a field for any value
    std::string on;        // a Toggle's value when on ("true"; constraint's "false")
};
// The options for a kind of target (Graph, Node, Edge; none for others),
// in the menus' order, and one of them by attribute (null when none).
const std::vector<Option> &optionsFor(Target::Kind kind);
const Option *findOption(Target::Kind kind, const std::string &attr);
// The submenu's title: the option's words with its attribute after them
// when they differ ("Node Spacing (nodesep)").
std::string optionTitle(const Option &o);
// Whether a toggle is on for the value set ("" when unset): its `on`
// value, and for "true" any of Graphviz's spellings of true (yes, 1, ...).
bool optionIsOn(const Option &o, const std::string &value);
// Why a value typed in the option's field cannot be written ("" when it
// can): a Number takes a number (or two separated by a comma, as margin
// may, and ranksep's "1.2 equally"), never a negative one; the others any
// text but an empty one.
std::string checkOptionValue(const Option &o, const std::string &value);
// The option set to `value` on every target, or removed from every one
// when `value` is empty. An lhead or ltail also sets the graph's
// compound=true when it is not set already: Graphviz ignores them
// otherwise. A value checkOptionValue refuses is refused.
Plan setOption(const std::string &src, const std::vector<Target> &targets, const std::string &attr,
               const std::string &value);

// ----------------------------------------- hidden nodes and edges
// The attributes an invisible node is made with: style=invis, shape=point,
// width=0, height=0 and label="", a point as small as Graphviz draws one
// with no name showing even when the style changes, so it bends the edges
// through it and takes no room.
const Attrs &invisibleNodeAttrs();
// A new invisible node named hidden1, hidden2, ... (nextFreeId), at the end
// of the graph's body or of the cluster named. The plan's id names it.
Plan addInvisibleNode(const std::string &src, const std::string &cluster = "");
// Whether the target's own style holds invis.
bool isInvisible(const Graph &g, const Target &t);
// invis put into (or taken out of) each target's style, the other words
// kept (a line style it had goes, as only one shows; taken out, the style
// is left without one, solid).
Plan setInvisible(const std::string &src, const std::vector<Target> &targets, bool invisible);
// The class Graphviz puts on the SVG group of a node, edge or cluster
// withHiddenShown drew, for the page to draw it ghosted.
extern const char *const kHiddenClass;   // "mchidden"
// The source drawn while hidden nodes and edges show: every style holding
// invis (a node's, an edge's, a cluster's, a node [...] or edge [...]
// default's) drawn dashed instead, with class=kHiddenClass. Nothing else
// changes, and not the order of anything, so the picture still matches the
// real source (Dot::match). Never written to the file.
std::string withHiddenShown(const std::string &src);

// --------------------------------------------------------- ranks
// The rank a subgraph that is not a cluster gives its nodes (its rank
// attribute: same, min, max, source, sink), "" for none; and the rank group
// holding a node directly (as a statement in its body), -1 for none.
std::string rankOf(const Graph &g, int subgraph);
int rankGroupOf(const Graph &g, const std::string &node);
// The ranks setRank writes, with their words ("min" "Top").
const std::vector<std::pair<std::string, std::string>> &menuRanks();
// The nodes put in one rank group. For "same", an existing rank=same group
// holding any of them takes the others (two or more needed between them),
// else a new { rank=same; a; b } goes at the end of the innermost cluster
// holding them all (the graph when none does). For min, max, source and
// sink, a group of that rank in that body takes them, else a new one. Each
// leaves any other rank group it was in, and a group left with no node goes.
Plan setRank(const std::string &src, const std::vector<std::string> &nodes, const std::string &rank);
// The nodes out of their rank groups; a group left with no node goes. A
// node the group alone named, or whose statement there set attributes,
// keeps its statement, after the group. A node in an edge inside a rank
// group is refused (edit that in the source).
Plan removeFromRank(const std::string &src, const std::vector<std::string> &nodes);

}  // namespace Dot
