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
Plan setLabel(const std::string &src, const Target &t, const std::string &text);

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

}  // namespace Dot
