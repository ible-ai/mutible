// DotGraph.h — pure C++, no dependencies, no I/O. Graphviz's DOT language
// read into a model that remembers where every piece came from in the
// source: each statement, ID, attribute name and value has its byte range,
// so a picture of the graph can lead back to the text that made it, and the
// edit planner (DotEdits.h) can change exactly the bytes it must.
//
// The reader is tolerant, as a preview of half-typed text has to be: it
// reads what it can, records each problem with its place (line and
// column), and keeps going, so a graph missing its closing brace, an edge
// with nothing after its arrow or an unclosed attribute list still has
// every statement before the problem (and most after it). It never decides
// whether Graphviz would draw the file; the renderer's own complaint says
// that (GraphvizRender.h).
//
// What it reads, as https://graphviz.org/doc/info/lang.html defines it:
// strict, graph and digraph (keywords in any case); subgraphs, named or
// not, cluster_* ones among them; node, edge and attribute statements,
// graph/node/edge [...] defaults and ID = ID assignments; edge chains
// (a -> b -> c) whose operands may be subgraphs; ports (a:p, a:p:n, a:n);
// attribute lists, several in a row, with , or ; between attributes; IDs as
// bare words, numerals, "quoted strings" (\" escapes a quote, a backslash
// before a line break joins the lines, and "a" + "b" joins strings) and
// <HTML strings> (nested <...> counted); // and /* */ comments, and lines
// starting with # (C preprocessor output, which Graphviz skips).
//
// Offsets are bytes of the UTF-8 source; utf16Offset converts for a port
// that counts UTF-16 units.
#pragma once
#include <cstddef>
#include <string>
#include <unordered_map>
#include <vector>

namespace Dot {

// Bytes [begin, end) of the source.
struct Range {
    size_t begin = 0, end = 0;
    bool empty() const { return end <= begin; }
    size_t size() const { return end > begin ? end - begin : 0; }
    // begin <= offset < end.
    bool contains(size_t offset) const { return offset >= begin && offset < end; }
    // begin <= offset <= end: a caret just after the last byte counts.
    bool touches(size_t offset) const { return offset >= begin && offset <= end; }
    bool operator==(const Range &o) const { return begin == o.begin && end == o.end; }
};

// A problem with the source, at a byte offset, with its 1-based line and
// column (in characters, not bytes).
struct Error {
    size_t offset = 0;
    int line = 1, column = 1;
    std::string message;
};

// ----------------------------------------------------------------- tokens
struct Token {
    enum class Kind {
        Name,        // a bare word: letters, digits, _ and any byte past ASCII
        Numeral,     // -1, .5, 3.14
        Quoted,      // "..." (an unclosed one runs to the end of the source)
        Html,        // <...>, nested pairs counted
        Keyword,     // strict graph digraph subgraph node edge, any case
        EdgeOp,      // -> or --
        LBrace, RBrace, LBracket, RBracket,
        Equals, Semicolon, Comma, Colon, Plus,
        Other,       // a byte nothing above starts
    };
    Kind kind = Kind::Other;
    Range range;
    bool closed = true;   // a Quoted or Html token reached its end
};

struct Lexed {
    std::vector<Token> tokens;
    std::vector<Range> comments;   // //, /* */ and # lines, each whole
    std::vector<Error> errors;     // an unclosed string, HTML string or comment
};
Lexed lex(const std::string &src);

// ------------------------------------------------------------------ model
// An ID as written. `text` is what Graphviz reads: a quoted string without
// its quotes, \" made ", a backslash and line break dropped, + parts
// joined; an HTML string without its outer < >; other kinds as written.
struct Id {
    enum class Kind { None, Name, Numeral, Quoted, Html };
    Kind kind = Kind::None;
    std::string text;
    Range range;   // all of it, every part of a concatenation
    bool present() const { return kind != Kind::None; }
};

// name = value, as one entry of an attribute list or an assignment
// statement. A half-typed one may lack the value (and even the =).
struct Attr {
    Id name, value;
    Range equals;   // the '=', empty when missing
    Range range;    // the name to the value's end (or the = or the name)
};

// [ ... ]: `range` covers the brackets; an unclosed list ends at its last
// attribute.
struct AttrList {
    Range range;
    bool closed = true;
    std::vector<Attr> attrs;
};

// A node named in a statement, with its port and compass point if given:
// a, a:p, a:p:ne, a:ne. (Which of p and ne is a compass point Graphviz
// decides by name; here the second of two is `compass`, and one alone is
// `port`.)
struct NodeRef {
    Id id, port, compass;
    Range range;
};

struct Stmt {
    enum class Kind { Node, Edge, Attr, Assign, Subgraph };
    Kind kind = Kind::Node;
    Range range;     // its first token to its last
    Range full;      // through a ';' that ends it
    int parent = -1;   // the subgraph it is directly in (Graph::subgraphs), -1: the graph
    // Node: the node.
    NodeRef node;
    // Edge: its operands, a node or a subgraph each, and the ops between
    // them (ops[i] joins operands[i] and operands[i + 1]).
    struct Operand {
        NodeRef node;        // when subgraph < 0
        int subgraph = -1;   // Graph::subgraphs
        Range range;
    };
    std::vector<Operand> operands;
    std::vector<Range> ops;
    // Attr: graph, node or edge [...], and its keyword.
    enum class Target { Graph, Node, Edge };
    Target target = Target::Graph;
    Range keyword;
    // Assign: name = value directly in a body (a graph attribute).
    Attr assign;
    // Subgraph: the one it writes.
    int subgraph = -1;
    // Node, Edge and Attr: their attribute lists.
    std::vector<AttrList> lists;
};

struct Subgraph {
    Id name;          // absent for an anonymous { ... }
    Range range;      // "subgraph name { ... }", "{ ... }" or "subgraph name"
    Range keyword;    // "subgraph", empty for a bare { ... }
    Range open, close, body;   // the braces and what is between them
    bool hasBody = false;      // "subgraph name" alone names an earlier one
    bool closed = false;       // its } was found
    int parent = -1;           // the subgraph it is in, -1: the graph
    int stmt = -1;             // the statement that writes it (a Subgraph or an Edge)
    std::vector<int> stmts;    // the statements directly in its body
    // A cluster: its name starts with "cluster" (any case, as Graphviz
    // reads it), so Graphviz draws a box round it.
    bool isCluster() const;
};

// What a click on the picture, or the caret in the source, is about.
struct Target {
    enum class Kind { None, Graph, Node, Edge, Cluster };
    Kind kind = Kind::None;
    std::string name;   // a node's or subgraph's name (Cluster covers any named subgraph)
    int edge = -1;      // Graph::edges, for an Edge
    bool operator==(const Target &o) const {
        return kind == o.kind && name == o.name && edge == o.edge;
    }
    bool operator!=(const Target &o) const { return !(*this == o); }
};

struct Graph {
    bool strict = false, directed = true;
    bool hasHeader = false;   // [strict] graph|digraph was found
    Id name;
    Range header;             // strict/graph keyword through the name
    Range open, close, body, range;
    bool closed = false;      // the graph's } was found
    std::vector<Stmt> stmts;  // every statement at any depth, in the order they start
    std::vector<int> top;     // the statements directly in the graph's body
    std::vector<Subgraph> subgraphs;
    std::vector<Range> comments;
    std::vector<Error> errors;   // the lexer's and the parser's, in source order

    // Every node, in the order Graphviz makes them (its first mention).
    struct Node {
        std::string name;
        std::vector<int> decls;    // node statements naming it
        std::vector<Range> uses;   // every ID that names it: declarations and edge operands
    };
    std::vector<Node> nodes;

    // Every edge, in the order Graphviz makes them (and numbers them in
    // its SVG, edge1, edge2, ...): a statement's edges once it ends, after
    // those inside its subgraph operands; a -> {b c} makes a->b and a->c.
    struct Edge {
        std::string tail, head;
        int stmt = -1;       // the edge statement
        int op = -1;         // which of its ops (between operands op and op + 1)
        Range tailId, headId;   // the IDs that name its ends (inside a subgraph operand, the mention there)
        Range range;         // its own stretch of the chain: tail operand to head operand
    };
    std::vector<Edge> edges;

    // ---- lookups
    // The node's index in `nodes`, -1 if none has that name.
    int nodeIndex(const std::string &nodeName) const;
    // The first subgraph with that name, -1 if none.
    int subgraphIndex(const std::string &subName) const;
    // The innermost statement whose `full` range holds `offset` (a caret
    // just after it counts too), -1 if none.
    int stmtAt(size_t offset) const;
    // What the caret at `offset` is on: the node whose ID it is in (a
    // declaration or an edge's end), else the edge whose op or attribute
    // list it is in (the first edge of a chain's list), else the subgraph
    // whose name, keyword or braces it is on (named ones), else a node
    // statement's node, else the graph (in its header or an assignment at
    // the top), else None.
    Target targetAt(size_t offset) const;
    // The bytes the source should select for a target: a node's first
    // declaration's ID (else its first mention), an edge's stretch of its
    // chain, a subgraph's name (else its keyword or brace), the graph's
    // name (else its header).
    Range selectionFor(const Target &t) const;
    // The statement a target is written in (a node's first declaration,
    // else its first mention's statement), -1 if none.
    int stmtFor(const Target &t) const;
    // The value of attribute `name` set on the target itself (the last one
    // set wins, as in Graphviz): a node's declarations, an edge's statement,
    // a subgraph's or the graph's assignments and graph [...] statements
    // directly in its body. Defaults (node [...]) are not looked at. An Id
    // of kind None when unset.
    Id attribute(const Target &t, const std::string &name) const;
    // The subgraph a cluster or graph target's body is: Graph::subgraphs
    // index, -1 for the graph itself (and for anything else).
    int bodyOf(const Target &t) const;

    std::unordered_map<std::string, int> nodeByName_;   // filled by parse
};

Graph parse(const std::string &src);

// ------------------------------------------------- the picture's SVG
// Graphviz writes each node, edge and cluster as a <g class="node|edge|
// cluster"> whose first child is a <title>: the node's name, the cluster's
// name, or tail->head (tail--head undirected), each end followed by :port
// when the edge had one. The page reads those (in document order, edges
// sorted by their edgeN id) and `match` names the model's object behind
// each, by name for nodes and clusters and, for edges, the first edge not
// yet matched whose ends and direction make that title: duplicates match in
// the order they were made. An edge whose group id gives its number (edgeN,
// counting from 1 in the order Graphviz made them, invisible ones included
// though it draws no group for them) is that edge when its title fits, so
// an invisible edge left out of the picture does not shift its duplicates.
struct SvgItem {
    Target::Kind kind = Target::Kind::None;   // Node, Edge or Cluster
    std::string title;
    int number = 0;   // N of an edge's "edgeN" id, 0 when unknown
};
std::vector<Target> match(const Graph &g, const std::vector<SvgItem> &items);
// Whether an SVG edge title names an edge from `tail` to `head`.
bool edgeTitleMatches(const std::string &title, const std::string &tail,
                      const std::string &head, bool directed);

// ------------------------------------------------------ IDs and labels
// The keywords, compared in any case.
bool isKeyword(const std::string &word);
// Whether `s` can be written as a bare ID: a word of letters, digits and _
// (any byte past ASCII counts as a letter) not starting with a digit and not
// a keyword, or a numeral.
bool isBareId(const std::string &s);
// `value` written as an ID: bare when it can be, else in double quotes
// with each " escaped (and nothing else: a backslash stays, as Graphviz
// reads escString attributes).
std::string formatId(const std::string &value);
// What a label shows, from the ID Graphviz reads: \n, \l and \r line
// breaks, \\ a backslash; other escapes (\N, \G) as written. An HTML label
// comes back as written.
std::string labelText(const Id &label);
// A label that shows `text`, as a quoted ID: backslashes doubled, quotes
// escaped, line breaks as \n.
std::string labelSource(const std::string &text);

// UTF-16 units before byte `byte` of `src` (a byte inside a character
// counts from that character's start), and back.
size_t utf16Offset(const std::string &src, size_t byte);
size_t byteOffset(const std::string &src, size_t utf16);
// The 1-based line and column (in characters) of a byte offset.
void lineColumn(const std::string &src, size_t byte, int *line, int *column);

}  // namespace Dot
