// dot_tests.inc — the `dot:*` groups: the DOT model (DotGraph.h), the edit
// planner the Graphviz page's editing calls (DotEdits.h), and the drawing's
// decisions (GraphvizRender.h). Included by run_tests.cpp after
// parser_fuzz.inc, whose FuzzRng and kFuzzScale the fuzz group uses.

#include "DotEdits.h"
#include "DotGraph.h"
#include "GraphvizRender.h"
#include "FileDetails.h"
#include "FileSniff.h"
#include "LineComments.h"
#include "SyntaxHighlighter.h"

namespace {

std::string dotText(const std::string &s, Dot::Range r) {
    return r.end <= s.size() && r.begin <= r.end ? s.substr(r.begin, r.end - r.begin) : "<bad range>";
}

Dot::Target dotNode(const std::string &n) {
    Dot::Target t;
    t.kind = Dot::Target::Kind::Node;
    t.name = n;
    return t;
}

Dot::Target dotEdge(int e) {
    Dot::Target t;
    t.kind = Dot::Target::Kind::Edge;
    t.edge = e;
    return t;
}

Dot::Target dotCluster(const std::string &n) {
    Dot::Target t;
    t.kind = Dot::Target::Kind::Cluster;
    t.name = n;
    return t;
}

Dot::Target dotGraphTarget() {
    Dot::Target t;
    t.kind = Dot::Target::Kind::Graph;
    return t;
}

// The source after a plan, or "<error: ...>"; and it must parse cleanly
// when the source did.
std::string dotAfter(const std::string &src, const Dot::Plan &p) {
    if (!p.ok()) return "<error: " + p.error + ">";
    for (size_t i = 0; i < p.edits.size(); i++) {
        if (p.edits[i].begin > p.edits[i].end || p.edits[i].end > src.size()) return "<bad edit>";
        if (i && p.edits[i].begin < p.edits[i - 1].end) return "<overlapping edits>";
    }
    std::string out = Dot::applyEdits(src, p.edits);
    if (Dot::parse(src).errors.empty() && !Dot::parse(out).errors.empty()) {
        const Dot::Error e = Dot::parse(out).errors[0];
        return "<made an error: " + e.message + " in\n" + out + ">";
    }
    return out;
}

std::string dotEdgeList(const Dot::Graph &g) {
    std::string out;
    for (const auto &e : g.edges) out += (out.empty() ? "" : " ") + e.tail + ">" + e.head;
    return out;
}

}  // namespace

static void testDotGraph() {
    using namespace Dot;
    // Block-scope names win over the global Token and friends.
    using Dot::Token; using Dot::Lexed; using Dot::Graph; using Dot::Range; using Dot::Error;
    using Dot::Id; using Dot::Stmt; using Dot::Target; using Dot::SvgItem; using Dot::Plan;

    GROUP("dot:lex");
    {
        const std::string s =
            "digraph G { a -> b [label=\"x \\\"y\\\"\" w=-1.5 h=.5]; // c\n"
            "# pre\n/* block */ c -- <<b>d</b>> }";
        Lexed l = lex(s);
        CHECK(l.errors.empty());
        CHECK(l.comments.size() == 3);
        std::vector<std::string> kinds;
        for (const Token &t : l.tokens) kinds.push_back(dotText(s, t.range));
        CHECK(kinds.size() == 22);
        if (kinds.size() == 22) {
            CHECK(kinds[0] == "digraph" && l.tokens[0].kind == Token::Kind::Keyword);
            CHECK(kinds[3] == "a" && l.tokens[3].kind == Token::Kind::Name);
            CHECK(kinds[4] == "->" && l.tokens[4].kind == Token::Kind::EdgeOp);
            CHECK(kinds[9] == "\"x \\\"y\\\"\"" && l.tokens[9].kind == Token::Kind::Quoted);
            CHECK(kinds[12] == "-1.5" && l.tokens[12].kind == Token::Kind::Numeral);
            CHECK(kinds[15] == ".5" && l.tokens[15].kind == Token::Kind::Numeral);
            CHECK(kinds[20] == "<<b>d</b>>" && l.tokens[20].kind == Token::Kind::Html);
        }
        // Keywords are any case; # starts a comment only at a line's start.
        Lexed k = lex("DiGraph { a#b }");
        CHECK(!k.tokens.empty() && k.tokens[0].kind == Token::Kind::Keyword);
        CHECK(k.comments.empty());
        // Unclosed things are errors, the token kept to the end.
        Lexed u = lex("a \"open");
        CHECK(u.errors.size() == 1 && u.tokens.size() == 2 && !u.tokens[1].closed);
        CHECK(lex("<a <b>").errors.size() == 1);
        CHECK(lex("/* never").errors.size() == 1 && lex("/* never").comments.size() == 1);
        // Bytes past ASCII are name characters.
        Lexed utf = lex("caf\xC3\xA9 -> \xE2\x86\x92x");
        CHECK(utf.tokens.size() == 3 && utf.tokens[0].kind == Token::Kind::Name &&
              utf.tokens[2].kind == Token::Kind::Name);
    }

    GROUP("dot:parse");
    {
        const std::string s =
            "strict digraph \"My G\" {\n"
            "    graph [rankdir=LR];\n"
            "    node [shape=box]\n"
            "    label = \"Top\"\n"
            "    a [label=\"A\", color=red; style=filled]\n"
            "    a -> b -> c:p:n [color=blue]\n"
            "    subgraph cluster_x {\n"
            "        label=\"X\"\n"
            "        d; e\n"
            "        d -> e\n"
            "    }\n"
            "    c -> { f g } -> h\n"
            "    \"multi\" + \"part\"\n"
            "}\n";
        Graph g = parse(s);
        CHECK(g.errors.empty());
        for (const Error &e : g.errors) std::fprintf(stderr, "  %d:%d %s\n", e.line, e.column, e.message.c_str());
        CHECK(g.strict && g.directed && g.hasHeader && g.closed);
        CHECK(g.name.text == "My G" && g.name.kind == Id::Kind::Quoted);
        CHECK(dotText(s, g.header) == "strict digraph \"My G\"");
        CHECK(g.top.size() == 8);
        CHECK(g.subgraphs.size() == 2);
        CHECK(g.subgraphs[0].isCluster() && !g.subgraphs[1].isCluster());
        CHECK(g.subgraphs[0].stmts.size() == 4);
        CHECK(dotText(s, g.subgraphs[0].name.range) == "cluster_x");
        // Nodes in the order they are first named.
        std::string names;
        for (const auto &n : g.nodes) names += n.name + ",";
        CHECK(names == "a,b,c,d,e,f,g,h,multipart,");
        // Edges in Graphviz's order: c -> f, c -> g, f -> h, g -> h.
        CHECK(dotEdgeList(g) == "a>b b>c d>e c>f c>g f>h g>h");
        const int a = g.nodeIndex("a");
        CHECK(a >= 0 && g.nodes[a].decls.size() == 1 && g.nodes[a].uses.size() == 2);
        const Stmt &decl = g.stmts[g.nodes[a].decls[0]];
        CHECK(decl.kind == Stmt::Kind::Node && decl.lists.size() == 1 && decl.lists[0].attrs.size() == 3);
        CHECK(decl.lists[0].attrs[2].name.text == "style" && decl.lists[0].attrs[2].value.text == "filled");
        const int c = g.nodeIndex("c");
        CHECK(c >= 0 && g.nodes[c].decls.empty() && g.nodes[c].uses.size() == 2);
        const Stmt &chain = g.stmts[g.edges[1].stmt];
        CHECK(chain.operands.size() == 3 && chain.ops.size() == 2);
        CHECK(chain.operands[2].node.port.text == "p" && chain.operands[2].node.compass.text == "n");
        CHECK(dotText(s, g.edges[1].range) == "b -> c:p:n");
        CHECK(dotText(s, g.edges[1].headId) == "c");
        // Attribute statements and assignments.
        CHECK(g.stmts[g.top[0]].kind == Stmt::Kind::Attr && g.stmts[g.top[0]].target == Stmt::Target::Graph);
        CHECK(g.stmts[g.top[1]].target == Stmt::Target::Node);
        CHECK(g.stmts[g.top[2]].kind == Stmt::Kind::Assign && g.stmts[g.top[2]].assign.value.text == "Top");
        // "multi" + "part" is one ID.
        CHECK(g.nodeIndex("multipart") >= 0);
        // The statement's range leaves out its ';', full keeps it.
        const Stmt &first = g.stmts[g.top[0]];
        CHECK(dotText(s, first.range) == "graph [rankdir=LR]" && dotText(s, first.full) == "graph [rankdir=LR];");
        // Undirected, unnamed.
        Graph u = parse("graph { a -- b }");
        CHECK(!u.directed && !u.name.present() && u.errors.empty() && u.edges.size() == 1);
        // Escapes in quoted IDs: \" is a quote, a backslash line break joins.
        Graph q = parse("digraph { \"say \\\"hi\\\"\" -> \"lo\\\nng\" }");
        CHECK(q.nodes.size() == 2 && q.nodes[0].name == "say \"hi\"" && q.nodes[1].name == "long");
        // HTML IDs keep their markup without the outer < >.
        Graph h = parse("digraph { a [label=<<b>B</b>>] }");
        CHECK(!h.nodes.empty() && h.attribute(dotNode("a"), "label").kind == Id::Kind::Html &&
              h.attribute(dotNode("a"), "label").text == "<b>B</b>");
        // An edge to a subgraph named again without a body: its nodes.
        Graph again = parse("digraph { subgraph s { x y } a -> subgraph s }");
        CHECK(dotEdgeList(again) == "a>x a>y");
    }

    GROUP("dot:tolerant");
    {
        // Half typed: the parse keeps what it can, errors carry positions.
        const std::string s = "digraph {\n  a -> b\n  c [label=\"x\"\n  d -> \n";
        Graph g = parse(s);
        CHECK(g.errors.size() >= 3);
        CHECK(g.nodes.size() == 4 && g.edges.size() == 1);
        bool sawMissingBrace = false, sawList = false;
        for (const Error &e : g.errors) {
            if (e.message.find("}") != std::string::npos && e.line == 1) sawMissingBrace = true;
            if (e.message == "unclosed [" && e.line == 3 && e.column == 5) sawList = true;
        }
        CHECK(sawMissingBrace && sawList);
        // A wrong edge op is an error, the edge still made.
        Graph w = parse("graph { a -> b }");
        CHECK(w.errors.size() == 1 && w.errors[0].column == 11 && w.edges.size() == 1);
        // Junk between statements is skipped.
        Graph j = parse("digraph { a ] = ; b }");
        CHECK(!j.errors.empty() && j.nodeIndex("a") >= 0 && j.nodeIndex("b") >= 0);
        // No header: a fragment, read as a body.
        Graph f = parse("a -> b");
        CHECK(!f.hasHeader && f.errors.size() == 1 && f.edges.size() == 1);
        // Empty and blank sources have no errors and nothing in them.
        CHECK(parse("").errors.empty() && parse("  \n// c\n").errors.empty());
        CHECK(parse("").nodes.empty());
        // Deep nesting stops at a cap without overflowing the stack.
        std::string deep = "digraph { ";
        for (int i = 0; i < 5000; i++) deep += "{ ";
        deep += "x";
        Graph d = parse(deep);
        CHECK(!d.errors.empty());
        // Line and column count characters, not bytes.
        Graph col = parse("digraph {\n  \xC3\xA9\xC3\xA9 -> \"\n}");
        CHECK(col.errors.size() == 2 && col.errors[1].message == "unclosed string" &&
              col.errors[1].line == 2 && col.errors[1].column == 9);
    }

    GROUP("dot:lookups");
    {
        const std::string s =
            "digraph G {\n"
            "  rankdir=LR\n"
            "  a [label=\"A\"]\n"
            "  a -> b -> c\n"
            "  subgraph cluster_x { label=\"X\"; d }\n"
            "}\n";
        Graph g = parse(s);
        auto at = [&](const std::string &needle, size_t plus = 0) { return s.find(needle) + plus; };
        CHECK(g.targetAt(at("a [")) == dotNode("a"));
        CHECK(g.targetAt(at("A\"")).kind == Target::Kind::Node);   // inside a's statement
        Target e = g.targetAt(at("-> b"));
        CHECK(e.kind == Target::Kind::Edge && e.edge == 0);
        e = g.targetAt(at("-> c"));
        CHECK(e.kind == Target::Kind::Edge && e.edge == 1);
        CHECK(g.targetAt(at("cluster_x")) == dotCluster("cluster_x"));
        CHECK(g.targetAt(at("label=\"X\"")) == dotCluster("cluster_x"));
        CHECK(g.targetAt(at("rankdir")).kind == Target::Kind::Graph);
        CHECK(g.targetAt(at("digraph")).kind == Target::Kind::Graph);
        CHECK(g.targetAt(s.size()).kind == Target::Kind::None);
        // Selections: a node's first declaration's ID, an edge's ends.
        CHECK(dotText(s, g.selectionFor(dotNode("a"))) == "a" && g.selectionFor(dotNode("a")).begin == at("a ["));
        CHECK(dotText(s, g.selectionFor(dotNode("b"))) == "b");
        CHECK(dotText(s, g.selectionFor(dotEdge(1))) == "b -> c");
        CHECK(dotText(s, g.selectionFor(dotCluster("cluster_x"))) == "cluster_x");
        CHECK(dotText(s, g.selectionFor(dotGraphTarget())) == "G");
        CHECK(g.selectionFor(dotNode("zz")).empty());
        CHECK(g.stmtFor(dotEdge(0)) == g.stmtFor(dotEdge(1)));
        CHECK(g.attribute(dotNode("a"), "label").text == "A");
        CHECK(g.attribute(dotCluster("cluster_x"), "label").text == "X");
        CHECK(g.attribute(dotGraphTarget(), "rankdir").text == "LR");
        CHECK(!g.attribute(dotNode("b"), "label").present());
        // UTF-16 offsets for the GUI's selections.
        const std::string u = "\xC3\xA9\xF0\x9F\x98\x80x";   // é, an emoji, x
        CHECK(utf16Offset(u, 2) == 1 && utf16Offset(u, 6) == 3 && utf16Offset(u, 7) == 4);
        CHECK(byteOffset(u, 1) == 2 && byteOffset(u, 3) == 6 && byteOffset(u, 99) == 7);
        CHECK(utf16Offset(u, 3) == 1);   // inside the emoji: its start
    }

    GROUP("dot:svg-match");
    {
        const std::string s = "digraph { a -> b; a:p -> b; b -> c:q:n; subgraph cluster_k { c } }";
        Graph g = parse(s);
        std::vector<SvgItem> items = {
            {Target::Kind::Cluster, "cluster_k"}, {Target::Kind::Node, "a"},
            {Target::Kind::Node, "b"},            {Target::Kind::Node, "c"},
            {Target::Kind::Edge, "a->b"},         {Target::Kind::Edge, "a:p->b"},
            {Target::Kind::Edge, "b->c:q:n"},     {Target::Kind::Node, "ghost"},
            {Target::Kind::Edge, "a->b"},   // a third a -> b: none left
        };
        std::vector<Target> m = match(g, items);
        CHECK(m.size() == items.size());
        if (m.size() == items.size()) {
            CHECK(m[0] == dotCluster("cluster_k"));
            CHECK(m[1] == dotNode("a") && m[3] == dotNode("c"));
            CHECK(m[4].kind == Target::Kind::Edge && m[4].edge == 0);
            CHECK(m[5].kind == Target::Kind::Edge && m[5].edge == 1);
            CHECK(m[6].kind == Target::Kind::Edge && m[6].edge == 2);
            CHECK(m[7].kind == Target::Kind::None && m[8].kind == Target::Kind::None);
        }
        CHECK(edgeTitleMatches("a--b", "a", "b", false) && !edgeTitleMatches("a->b", "a", "b", false));
        CHECK(edgeTitleMatches("a:p->b:q", "a", "b", true));
        CHECK(!edgeTitleMatches("ab->b", "a", "b", true) && !edgeTitleMatches("a->bc", "a", "b", true));
    }

    GROUP("dot:ids");
    {
        CHECK(isBareId("abc_1") && isBareId("-1.5") && isBareId(".5") && isBareId("7"));
        CHECK(!isBareId("") && !isBareId("a b") && !isBareId("1a") && !isBareId("node") &&
              !isBareId("Graph") && !isBareId("-") && !isBareId("a-b"));
        CHECK(formatId("x") == "x" && formatId("a b") == "\"a b\"" && formatId("edge") == "\"edge\"");
        CHECK(formatId("say \"hi\"") == "\"say \\\"hi\\\"\"");
        CHECK(formatId("ends\\") == "\"ends\\\\\"");
        // Every formatted ID reads back as itself.
        // (A name cannot end in one backslash: Graphviz keeps \\ as two.)
        for (const char *v : {"x", "a b", "-3", "say \"hi\"", "line\\nbreak", "node", "é"}) {
            Graph g = parse(std::string("digraph { ") + formatId(v) + " }");
            CHECK(g.errors.empty() && g.nodes.size() == 1 && g.nodes[0].name == v);
        }
        CHECK(labelSource("two\nlines") == "\"two\\nlines\"");
        CHECK(labelSource("a \"q\" \\") == "\"a \\\"q\\\" \\\\\"");
        Id lab;
        lab.kind = Id::Kind::Quoted;
        lab.text = "one\\ntwo\\lthree\\\\";
        CHECK(labelText(lab) == "one\ntwo\nthree\\");
        // A label set through labelSource reads back through labelText.
        for (const char *t : {"plain", "two\nlines", "q \"x\"", "back\\slash", "\\n literal"}) {
            Graph g = parse(std::string("digraph { a [label=") + labelSource(t) + "] }");
            CHECK(g.errors.empty() && labelText(g.attribute(dotNode("a"), "label")) == t);
        }
    }
}

static void testDotEdits() {
    using namespace Dot;
    // Block-scope names win over the global Token and friends.
    using Dot::Token; using Dot::Lexed; using Dot::Graph; using Dot::Range; using Dot::Error;
    using Dot::Id; using Dot::Stmt; using Dot::Target; using Dot::SvgItem; using Dot::Plan;
    const std::string base =
        "digraph G {\n"
        "    rankdir=LR;\n"
        "    a [label=\"A\"];\n"
        "    a -> b -> c [color=red];\n"
        "    subgraph cluster_x { label=\"X\"; d; c -> d }\n"
        "}\n";

    GROUP("dot:edits-label");
    {
        CHECK(dotAfter(base, setLabel(base, dotNode("a"), "Hi \"x\"\nthere")) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"Hi \\\"x\\\"\\nthere\"];\n"
              "    a -> b -> c [color=red];\n    subgraph cluster_x { label=\"X\"; d; c -> d }\n}\n");
        // A node named only by edges gets a statement of its own after the
        // first one naming it.
        CHECK(dotAfter(base, setLabel(base, dotNode("b"), "Bee")) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"A\"];\n    a -> b -> c [color=red];\n"
              "    b [label=\"Bee\"];\n    subgraph cluster_x { label=\"X\"; d; c -> d }\n}\n");
        CHECK(dotAfter(base, setLabel(base, dotCluster("cluster_x"), "Ex")).find("label=\"Ex\"; d;") !=
              std::string::npos);
        // The graph's label: after its attributes at the top.
        CHECK(dotAfter(base, setLabel(base, dotGraphTarget(), "T")) ==
              "digraph G {\n    rankdir=LR;\n    label=\"T\";\n    a [label=\"A\"];\n"
              "    a -> b -> c [color=red];\n    subgraph cluster_x { label=\"X\"; d; c -> d }\n}\n");
        // An HTML label stays HTML.
        const std::string h = "digraph { a [label=<<b>B</b>>] }";
        CHECK(dotAfter(h, setLabel(h, dotNode("a"), "<i>I</i>")) == "digraph { a [label=<<i>I</i>>] }");
        // An edge in a chain: split out, the others keep their attributes.
        CHECK(dotAfter(base, setLabel(base, dotEdge(1), "bc")) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"A\"];\n    a -> b [color=red];\n"
              "    b -> c [color=red, label=\"bc\"];\n    subgraph cluster_x { label=\"X\"; d; c -> d }\n}\n");
        // An edge alone in its statement: its list.
        const std::string e = "digraph {\n  a -> b\n}\n";
        CHECK(dotAfter(e, setLabel(e, dotEdge(0), "x")) == "digraph {\n  a -> b [label=\"x\"]\n}\n");
        // An edge a { } group makes with others is refused, with reasons.
        const std::string grp = "digraph { a -> {b c} }";
        Plan p = setLabel(grp, dotEdge(1), "x");
        CHECK(!p.ok() && p.error.find("{ }") != std::string::npos);
        // A node not there, a target of no kind.
        CHECK(!setLabel(base, dotNode("zz"), "x").ok() && !setLabel(base, Target(), "x").ok());
    }

    GROUP("dot:edits-attributes");
    {
        CHECK(dotAfter(base, setAttribute(base, dotNode("a"), "shape", "box")) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"A\", shape=box];\n    a -> b -> c [color=red];\n"
              "    subgraph cluster_x { label=\"X\"; d; c -> d }\n}\n");
        // Replaced where it is set, in every declaration.
        const std::string two = "digraph { a [color=red]; a [color=blue]; }";
        CHECK(dotAfter(two, setAttribute(two, dotNode("a"), "color", "#00ff00")) ==
              "digraph { a [color=\"#00ff00\"]; a [color=\"#00ff00\"]; }");
        // A declaration with no list gets one.
        const std::string bare = "digraph { d; }";
        CHECK(dotAfter(bare, setAttribute(bare, dotNode("d"), "style", "filled")) == "digraph { d [style=filled]; }");
        // An empty list is filled.
        const std::string empty = "digraph { d []; }";
        CHECK(dotAfter(empty, setAttribute(empty, dotNode("d"), "style", "filled")) == "digraph { d [style=filled]; }");
        // A separator as the list writes them.
        const std::string semis = "digraph { a [x=1; y=2] }";
        CHECK(dotAfter(semis, setAttribute(semis, dotNode("a"), "z", "3")) == "digraph { a [x=1; y=2; z=3] }");
        // Removing.
        CHECK(dotAfter(two, removeAttribute(two, dotNode("a"), "color")) == "digraph { a; a; }");
        const std::string many = "digraph { a [x=1, color=red, y=2]; b [color=red, y=2]; c [y=2, color=red] }";
        CHECK(dotAfter(many, removeAttribute(many, dotNode("a"), "color")) ==
              "digraph { a [x=1, y=2]; b [color=red, y=2]; c [y=2, color=red] }");
        CHECK(dotAfter(many, removeAttribute(many, dotNode("b"), "color")) ==
              "digraph { a [x=1, color=red, y=2]; b [y=2]; c [y=2, color=red] }");
        CHECK(dotAfter(many, removeAttribute(many, dotNode("c"), "color")) ==
              "digraph { a [x=1, color=red, y=2]; b [color=red, y=2]; c [y=2] }");
        // Nothing to remove: no edits, not an error.
        Plan none = removeAttribute(base, dotNode("b"), "color");
        CHECK(none.ok() && none.edits.empty());
        // The graph's: the assignment goes with its line; graph [...] too.
        CHECK(dotAfter(base, removeAttribute(base, dotGraphTarget(), "rankdir")) ==
              "digraph G {\n    a [label=\"A\"];\n    a -> b -> c [color=red];\n"
              "    subgraph cluster_x { label=\"X\"; d; c -> d }\n}\n");
        const std::string ga = "digraph {\n  graph [rankdir=LR]\n  a\n}\n";
        CHECK(dotAfter(ga, removeAttribute(ga, dotGraphTarget(), "rankdir")) == "digraph {\n  a\n}\n");
        CHECK(dotAfter(ga, setAttribute(ga, dotGraphTarget(), "rankdir", "TB")) ==
              "digraph {\n  graph [rankdir=TB]\n  a\n}\n");
        // The cluster's assignment inside its one-line body.
        CHECK(dotAfter(base, removeAttribute(base, dotCluster("cluster_x"), "label")) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"A\"];\n    a -> b -> c [color=red];\n"
              "    subgraph cluster_x { d; c -> d }\n}\n");
        // An edge's: removing from a chain splits it.
        const std::string chained = dotAfter(base, removeAttribute(base, dotEdge(0), "color"));
        CHECK(chained.find("    a -> b;\n    b -> c [color=red];\n") != std::string::npos);
        // Values that need quotes get them; raw values are written as given.
        CHECK(dotAfter(bare, setAttribute(bare, dotNode("d"), "label", "two words")) ==
              "digraph { d [label=\"two words\"]; }");
        CHECK(dotAfter(bare, setAttributeRaw(bare, dotNode("d"), "label", "<<b>x</b>>")) ==
              "digraph { d [label=<<b>x</b>>]; }");
        CHECK(!setAttribute(bare, dotNode("d"), "", "x").ok());
    }

    GROUP("dot:edits-add");
    {
        Plan p = addNode(base);
        CHECK(p.ok() && p.id == "n1");
        CHECK(dotAfter(base, p) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"A\"];\n    a -> b -> c [color=red];\n"
              "    subgraph cluster_x { label=\"X\"; d; c -> d }\n    n1;\n}\n");
        // The next free one.
        const std::string withN = "digraph { n1; n2 -> n4 }";
        CHECK(addNode(withN).id == "n3");
        CHECK(!addNode(withN, "n1").ok());
        // In a cluster, with attributes.
        CHECK(dotAfter(base, addNode(base, "", {{"shape", "box"}}, "cluster_x")).find(
                  "{ label=\"X\"; d; c -> d; n1 [shape=box]; }") != std::string::npos);
        CHECK(!addNode(base, "", {}, "cluster_none").ok());
        // Empty sources become a graph; a blank body is opened up.
        CHECK(dotAfter("", addNode("")) == "digraph {\n    n1;\n}\n");
        CHECK(dotAfter("digraph {}", addNode("digraph {}")) == "digraph {\n    n1;\n}");
        CHECK(dotAfter("digraph {\n}\n", addNode("digraph {\n}\n")) == "digraph {\n    n1;\n}\n");
        // One line stays one line; no ';' in a file that uses none.
        CHECK(dotAfter("digraph { a b }", addNode("digraph { a b }")) == "digraph { a b n1 }");
        // Tabs where the file indents with tabs.
        const std::string tabs = "digraph {\n\ta;\n}\n";
        CHECK(dotAfter(tabs, addNode(tabs)) == "digraph {\n\ta;\n\tn1;\n}\n");
        // Edges: the graph's op, the file's spelling of the ends.
        CHECK(dotAfter(base, addEdge(base, "a", "d")).find("    a -> d;\n}\n") != std::string::npos);
        const std::string und = "graph {\n  \"x y\"\n}\n";
        CHECK(dotAfter(und, addEdge(und, "x y", "z", {{"color", "red"}})) ==
              "graph {\n  \"x y\"\n  \"x y\" -- z [color=red]\n}\n");
        CHECK(dotAfter("", addEdge("", "a", "b")) == "digraph {\n    a -> b;\n}\n");
        CHECK(!addEdge(base, "", "b").ok());
    }

    GROUP("dot:edits-delete");
    {
        // A node in a chain's middle: the chain goes, the ends kept only
        // when nothing else names them (a is declared, c is in the cluster).
        CHECK(dotAfter(base, deleteNode(base, "b")) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"A\"];\n    subgraph cluster_x { label=\"X\"; d; c -> d }\n}\n");
        CHECK(dotAfter(base, deleteNode(base, "c")) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"A\"];\n    a -> b [color=red];\n"
              "    subgraph cluster_x { label=\"X\"; d; }\n}\n");
        CHECK(dotAfter(base, deleteNode(base, "a")) ==
              "digraph G {\n    rankdir=LR;\n    b -> c [color=red];\n"
              "    subgraph cluster_x { label=\"X\"; d; c -> d }\n}\n");
        // A long chain keeps both sides.
        const std::string chain = "digraph {\n  a -> b -> c -> d -> e\n}\n";
        CHECK(dotAfter(chain, deleteNode(chain, "c")) == "digraph {\n  a -> b\n  d -> e\n}\n");
        // A lone end nothing else names stays as a statement.
        const std::string ends = "digraph {\n  x -> y -> z\n}\n";
        CHECK(dotAfter(ends, deleteNode(ends, "y")) == "digraph {\n  x\n  z\n}\n");
        // In a { } group: the mention goes.
        const std::string grp = "digraph { a -> {b c} }";
        CHECK(dotAfter(grp, deleteNode(grp, "b")) == "digraph { a -> {c} }");
        CHECK(!deleteNode(base, "zz").ok());
        // Edges.
        CHECK(dotAfter(base, deleteEdge(base, 0)) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"A\"];\n    b -> c [color=red];\n"
              "    subgraph cluster_x { label=\"X\"; d; c -> d }\n}\n");
        CHECK(dotAfter(base, deleteEdge(base, 1)).find("    a -> b [color=red];\n") != std::string::npos);
        CHECK(dotAfter(base, deleteEdge(base, 2)).find("{ label=\"X\"; d; }") != std::string::npos);
        // The last edge naming a node keeps the node.
        const std::string lone = "digraph {\n  p -> q\n}\n";
        CHECK(dotAfter(lone, deleteEdge(lone, 0)) == "digraph {\n  p\n  q\n}\n");
        CHECK(dotAfter(ends, deleteEdge(ends, 0)) == "digraph {\n  x\n  y -> z\n}\n");
        CHECK(!deleteEdge(base, 9).ok() && !deleteEdge(grp, 0).ok());
        CHECK(dotAfter(lone, deleteTarget(lone, dotNode("p"))) == "digraph {\n  q\n}\n");
        CHECK(!deleteTarget(base, dotCluster("cluster_x")).ok());
    }

    GROUP("dot:edits-rename");
    {
        CHECK(dotAfter(base, rename(base, dotNode("c"), "see me")) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"A\"];\n    a -> b -> \"see me\" [color=red];\n"
              "    subgraph cluster_x { label=\"X\"; d; \"see me\" -> d }\n}\n");
        // Ports stay; strings naming it do not change.
        const std::string ports = "digraph { a:p -> b; a [label=\"a\"]; \"a\" -> c }";
        CHECK(dotAfter(ports, rename(ports, dotNode("a"), "z")) ==
              "digraph { z:p -> b; z [label=\"a\"]; \"z\" -> c }");
        CHECK(!rename(base, dotNode("a"), "b").ok());
        CHECK(!rename(base, dotNode("a"), "").ok());
        CHECK(rename(base, dotNode("a"), "a").ok() && rename(base, dotNode("a"), "a").edits.empty());
        // A cluster and the lhead naming it.
        const std::string cl = "digraph { compound=true; subgraph cluster_a { x } y -> x [lhead=cluster_a] }";
        CHECK(dotAfter(cl, rename(cl, dotCluster("cluster_a"), "cluster_b")) ==
              "digraph { compound=true; subgraph cluster_b { x } y -> x [lhead=cluster_b] }");
        CHECK(dotAfter(base, rename(base, dotGraphTarget(), "H")).compare(0, 11, "digraph H {") == 0);
        CHECK(dotAfter("digraph { a }", rename("digraph { a }", dotGraphTarget(), "H")) == "digraph H { a }");
        CHECK(!rename(base, dotEdge(0), "x").ok());
    }

    GROUP("dot:edits-picture");
    {
        // Two strings to one edit, never inside a character.
        std::vector<TextEdit> d = editsBetween("abcXdef", "abcYYdef");
        CHECK(d.size() == 1 && d[0].begin == 3 && d[0].end == 4 && d[0].text == "YY");
        CHECK(editsBetween("same", "same").empty());
        CHECK(applyEdits("aaa", editsBetween("aaa", "aaaa")) == "aaaa");
        d = editsBetween("x\xC3\xA9y", "x\xC3\xA8y");   // é to è: the whole character
        CHECK(d.size() == 1 && d[0].begin == 1 && d[0].end == 3 && d[0].text == "\xC3\xA8");
        // A node and the edge to it, one step.
        Plan nf = addNodeFrom(base, "a");
        CHECK(nf.ok() && nf.id == "n1" && nf.edits.size() == 1);
        CHECK(dotAfter(base, nf) ==
              "digraph G {\n    rankdir=LR;\n    a [label=\"A\"];\n    a -> b -> c [color=red];\n"
              "    subgraph cluster_x { label=\"X\"; d; c -> d }\n    n1;\n    a -> n1;\n}\n");
        CHECK(dotAfter(base, addNodeFrom(base, "d", "cluster_x"))
                  .find("{ label=\"X\"; d; c -> d; n1; }\n    d -> n1;\n") != std::string::npos);
        CHECK(!addNodeFrom(base, "zz").ok());
        // A refusal in a chain refuses the lot.
        CHECK(!chain(base, {[](const std::string &s) { return addNode(s, "q"); },
                            [](const std::string &s) { return addNode(s, "q"); }}).ok());
        // What a label field opens with.
        const Graph g = parse("digraph { a [label=\"A\\nB\"]; b; c [label=\"\\N\"]; h [label=<<b>H</b>>];"
                              " a -> b [label=e]; b -> c; subgraph cluster_k { label=K; c } }");
        bool html = true;
        CHECK(labelForEditing(g, dotNode("a"), &html) == "A\nB" && !html);
        CHECK(labelForEditing(g, dotNode("b")) == "b");
        CHECK(labelForEditing(g, dotNode("c")) == "c");
        CHECK(labelForEditing(g, dotNode("h"), &html) == "<b>H</b>" && html);
        CHECK(labelForEditing(g, dotEdge(0)) == "e" && labelForEditing(g, dotEdge(1)).empty());
        CHECK(labelForEditing(g, dotCluster("cluster_k")) == "K");
        // Unchanged writes nothing; a node's own name as its label too.
        const std::string lab = "digraph {\n  a -> b\n}\n";
        CHECK(editLabel(lab, dotNode("a"), "a").ok() && editLabel(lab, dotNode("a"), "a").edits.empty());
        CHECK(dotAfter(lab, editLabel(lab, dotNode("a"), "Start\nhere")) ==
              "digraph {\n  a -> b\n  a [label=\"Start\\nhere\"]\n}\n");
        CHECK(dotAfter(lab, editLabel(lab, dotEdge(0), "go")) == "digraph {\n  a -> b [label=\"go\"]\n}\n");
        // Style words.
        CHECK(styleWith("", "filled", true) == "filled");
        CHECK(styleWith("filled, dashed", "dotted", true) == "filled,dotted");
        CHECK(styleWith("filled,dashed", "solid", true) == "filled");
        CHECK(styleWith("filled,rounded", "filled", false) == "rounded");
        CHECK(styleWith("setlinewidth(2),bold", "bold", false) == "setlinewidth(2)");
        CHECK(styleHas("filled,dashed", "dashed") && !styleHas("filled,dashed", "solid") &&
              styleHas("filled", "solid") && !styleHas("filled", "bold"));
        const std::string st = "digraph {\n  a [style=filled]\n  a -> b\n}\n";
        CHECK(dotAfter(st, toggleStyle(st, dotNode("a"), "rounded")) ==
              "digraph {\n  a [style=\"filled,rounded\"]\n  a -> b\n}\n");
        CHECK(dotAfter(st, toggleStyle(st, dotNode("a"), "filled")) == "digraph {\n  a\n  a -> b\n}\n");
        CHECK(dotAfter(st, toggleStyle(st, dotEdge(0), "dashed")) ==
              "digraph {\n  a [style=filled]\n  a -> b [style=dashed]\n}\n");
        CHECK(toggleStyle(st, dotNode("b"), "solid").edits.empty());
        // A fill color fills.
        CHECK(dotAfter(lab, setFillColor(lab, dotNode("b"), "#FFCC00")) ==
              "digraph {\n  a -> b\n  b [fillcolor=\"#FFCC00\", style=filled]\n}\n");
        CHECK(dotAfter(st, setFillColor(st, dotNode("a"), "pink")) ==
              "digraph {\n  a [style=filled, fillcolor=pink]\n  a -> b\n}\n");
        // Remove Style takes what the menu writes and nothing else.
        const std::string styled = "digraph {\n  a [shape=box, label=A, color=red, style=filled]\n"
                                   "  a -> b [arrowhead=vee, label=x]\n}\n";
        CHECK(dotAfter(styled, removeStyle(styled, dotNode("a"))) ==
              "digraph {\n  a [label=A]\n  a -> b [arrowhead=vee, label=x]\n}\n");
        CHECK(dotAfter(styled, removeStyle(styled, dotEdge(0))) ==
              "digraph {\n  a [shape=box, label=A, color=red, style=filled]\n  a -> b [label=x]\n}\n");
        CHECK(dotAfter(base, removeStyle(base, dotGraphTarget())).find("rankdir") == std::string::npos);
        CHECK(!removeStyle(base, Target()).ok());
        CHECK(styleAttributes(Target::Kind::Edge).size() == 3 && menuStyles(Target::Kind::Edge).size() == 4);
        // The palette's names are Graphviz's, each once.
        std::set<std::string> names;
        for (const NamedColor &c : menuColors()) names.insert(c.name);
        CHECK(names.size() == menuColors().size() && names.count("lightblue"));
        CHECK(std::find(menuShapes().begin(), menuShapes().end(), "cylinder") != menuShapes().end());
    }

    GROUP("dot:round-trip");
    {
        // Every edit on every target of a richer graph re-parses without
        // errors and does what it says.
        const std::string rich =
            "strict digraph \"Flow\" {\n"
            "  // comment\n"
            "  graph [rankdir=TB, fontname=Helvetica]\n"
            "  node [shape=box]\n"
            "  start [label=<<b>Start</b>>, shape=oval]\n"
            "  start -> check -> done [color=gray]\n"
            "  check -> retry:w\n"
            "  retry -> check\n"
            "  subgraph cluster_err {\n"
            "    label = \"Errors\"\n"
            "    fail; \"log it\"\n"
            "    fail -> \"log it\"\n"
            "  }\n"
            "  check -> fail [label=\"no\"]\n"
            "}\n";
        Graph g = parse(rich);
        CHECK(g.errors.empty());
        std::vector<Target> targets;
        for (const auto &n : g.nodes) targets.push_back(dotNode(n.name));
        for (size_t e = 0; e < g.edges.size(); e++) targets.push_back(dotEdge((int)e));
        targets.push_back(dotCluster("cluster_err"));
        targets.push_back(dotGraphTarget());
        int ok = 0;
        for (const Target &t : targets) {
            // setLabel
            std::string out = dotAfter(rich, setLabel(rich, t, "new\nlabel"));
            if (out[0] == '<') {
                std::fprintf(stderr, "  setLabel: %s\n", out.c_str());
                CHECK(false);
                continue;
            }
            Graph after = parse(out);
            Target same = t;
            if (t.kind == Target::Kind::Edge) {
                // Edge indexes do not move: chains split in place.
                CHECK(after.edges.size() == g.edges.size());
                CHECK(dotEdgeList(after) == dotEdgeList(g));
            }
            const Id lab = after.attribute(same, "label");
            const bool html = g.attribute(t, "label").kind == Id::Kind::Html;
            CHECK(html ? lab.text == "new\nlabel" : labelText(lab) == "new\nlabel");
            // set then remove a color
            out = dotAfter(rich, setAttribute(rich, t, "color", "#123456"));
            CHECK(out[0] != '<' && parse(out).attribute(t, "color").text == "#123456");
            const std::string back = dotAfter(out, removeAttribute(out, t, "color"));
            CHECK(back[0] != '<' && !parse(back).attribute(t, "color").present());
            ok++;
        }
        CHECK(ok == (int)targets.size());
        // Deleting each node removes it and only the edges naming it.
        for (const auto &n : g.nodes) {
            const std::string out = dotAfter(rich, deleteNode(rich, n.name));
            CHECK(out[0] != '<');
            Graph after = parse(out);
            CHECK(after.nodeIndex(n.name) < 0);
            std::string want;
            for (const auto &e : g.edges)
                if (e.tail != n.name && e.head != n.name) want += (want.empty() ? "" : " ") + e.tail + ">" + e.head;
            CHECK(dotEdgeList(after) == want);
            if (dotEdgeList(after) != want) std::fprintf(stderr, "  delete %s:\n%s\n", n.name.c_str(), out.c_str());
            CHECK(after.nodes.size() == g.nodes.size() - 1);
        }
        // Deleting each edge removes exactly it and keeps every node.
        for (size_t e = 0; e < g.edges.size(); e++) {
            const std::string out = dotAfter(rich, deleteEdge(rich, (int)e));
            CHECK(out[0] != '<');
            Graph after = parse(out);
            std::string want;
            for (size_t k = 0; k < g.edges.size(); k++)
                if (k != e) want += (want.empty() ? "" : " ") + g.edges[k].tail + ">" + g.edges[k].head;
            CHECK(dotEdgeList(after) == want);
            CHECK(after.nodes.size() == g.nodes.size());
        }
        // Renaming each node keeps the graph's shape.
        for (const auto &n : g.nodes) {
            const std::string out = dotAfter(rich, rename(rich, dotNode(n.name), "renamed one"));
            Graph after = parse(out);
            CHECK(after.nodeIndex(n.name) < 0 && after.nodeIndex("renamed one") >= 0);
            CHECK(after.edges.size() == g.edges.size() && after.nodes.size() == g.nodes.size());
        }
        // Adding nodes and edges one after another.
        std::string grow = rich;
        for (int i = 0; i < 5; i++) {
            Plan p = addNode(grow);
            grow = dotAfter(grow, p);
            grow = dotAfter(grow, addEdge(grow, "start", p.id));
        }
        Graph grown = parse(grow);
        CHECK(grown.errors.empty() && grown.nodes.size() == g.nodes.size() + 5 && grown.edges.size() == g.edges.size() + 5);
    }
}

static void testGraphvizRender() {
    GROUP("dot:render");
    {
        using namespace Graphviz;
        CHECK(drawer(Engine::Auto, true, true) == kDrawerDot);
        CHECK(drawer(Engine::Auto, false, true) == kDrawerVizJs);
        CHECK(drawer(Engine::Auto, false, false).empty());
        CHECK(drawer(Engine::Dot, false, true).empty() && drawer(Engine::Wasm, true, false).empty());
        CHECK(drawer(Engine::Wasm, true, true) == kDrawerVizJs);
        CHECK(std::string(kDrawerVizJs) == std::string("viz.js ") + kVizJsVersion);
        CHECK(std::string(kVizJsSha256).size() == 64 && kVizJsBytes > 1000000);
        CHECK(std::string(kVizJsUrl).find(kVizJsVersion) != std::string::npos);
        CHECK(dotArguments() == std::vector<std::string>{"-Tsvg"});
        const std::string k = key("digraph{a}", kDrawerDot);
        CHECK(k.size() == 40 && k == key("digraph{a}", kDrawerDot));
        CHECK(k != key("digraph{a}", kDrawerVizJs) && k != key("digraph{b}", kDrawerDot) &&
              k != key("digraph{a}", kDrawerDot, "#ffffff"));
        Problem p = problemFrom("Error: <stdin>: syntax error in line 3 near '--'\n");
        CHECK(p.line == 3 && p.message == "syntax error near '--'");
        p = problemFrom("Warning: node b, port p unrecognized\nError: syntax error in line 12 near 'x'");
        CHECK(p.line == 12 && p.message == "syntax error near 'x'");
        p = problemFrom("Warning: only a warning\n");
        CHECK(p.line == 0 && p.message == "only a warning");
        CHECK(problemFrom("").message.empty());
        CHECK(vizScript().find("Viz.instance()") != std::string::npos);

        const std::string svg =
            "<?xml version=\"1.0\"?>\n<!DOCTYPE svg>\n<!-- Generated -->\n"
            "<svg width=\"62pt\" height=\"116pt\" viewBox=\"0.00 0.00 62.00 116.00\">\n"
            "<g id=\"graph0\" class=\"graph\">\n<title>G</title>\n"
            "<polygon fill=\"white\" stroke=\"none\" points=\"0,0\"/>\n"
            "<g id=\"node1\" class=\"node\">\n<title>a</title>\n"
            "<ellipse fill=\"none\" stroke=\"black\" cx=\"1\"/>\n<text x=\"1\">a</text>\n</g>\n"
            "<g id=\"node2\" class=\"node\">\n<title>b</title>\n"
            "<ellipse fill=\"yellow\" stroke=\"black\" cx=\"1\"/>\n<text x=\"1\">b</text>\n</g>\n"
            "<g id=\"edge1\" class=\"edge\">\n<title>a&#45;&gt;b</title>\n"
            "<path fill=\"none\" stroke=\"red\" d=\"M\"/>\n<polygon fill=\"black\" stroke=\"black\" points=\"0\"/>\n"
            "<text fill=\"blue\" x=\"1\">l</text>\n</g>\n</g>\n</svg>\n";
        CHECK(svgElement(svg).compare(0, 4, "<svg") == 0 && svgElement(svg).size() > 10 &&
              svgElement(svg).substr(svgElement(svg).size() - 6) == "</svg>");
        CHECK(svgElement("no svg here").empty());
        double w = 0, h = 0;
        viewBoxSize(svg, &w, &h);
        CHECK(w == 62 && h == 116);
        // Light theme: only the white sheet goes.
        const std::string light = themed(svg, "");
        CHECK(light.find("fill=\"white\"") == std::string::npos && light.find("stroke=\"black\"") != std::string::npos);
        CHECK(light.find("<title>a&#45;&gt;b</title>") != std::string::npos);
        // Dark: black strokes and fills, and text with no color, made the
        // foreground; text on a filled node and colors the graph set kept.
        const std::string dark = themed(svg, "#cccccc");
        CHECK(dark.find("black") == std::string::npos);
        CHECK(dark.find("<text fill=\"#cccccc\" x=\"1\">a</text>") != std::string::npos);
        CHECK(dark.find("<text x=\"1\">b</text>") != std::string::npos);
        CHECK(dark.find("stroke=\"red\"") != std::string::npos && dark.find("<text fill=\"blue\"") != std::string::npos);
        CHECK(dark.find("fill=\"yellow\"") != std::string::npos);
        CHECK(dark.find("id=\"node1\" class=\"node\"") != std::string::npos);

        const std::string md = "# T\n\n```dot\ndigraph { a -> b }\n```\n\n```graphviz\ngraph { x }\n```\n\n```gv\na\n```\n";
        std::vector<Block> b = blocks(MarkdownParser::parse(md));
        CHECK(b.size() == 3);
        if (b.size() == 3) {
            CHECK(b[0].source == "digraph { a -> b }\n" && b[0].line == 3);
            CHECK(b[1].source == "graph { x }\n");
        }
        CHECK(MarkdownParser::extensionForLanguage("dot") == "dot" &&
              MarkdownParser::extensionForLanguage("graphviz") == "dot");
    }
}

static void testDotFiles() {
    GROUP("dot:files");
    {
        // Highlighting: keywords and edge ops Keyword, attribute names
        // Attribute, strings and their escapes, numbers, comments, and an
        // HTML label's markup.
        const std::string s =
            "// top\n#line 1\nDiGraph G {\n  a -> b [label=\"x\\ny\", w=1.5]\n"
            "  c [label=<<b>B</b>&amp;\n  more>]\n  /* c\n  */ d -- e\n}\n";
        std::vector<Token> toks = SyntaxHighlighter::highlight(s, "dot");
        auto styleAt = [&](const std::string &needle, size_t plus = 0) {
            const size_t at = s.find(needle) + plus;
            for (const Token &t : toks)
                if (at >= t.start && at < t.start + t.length) return t.style;
            return TokenStyle::Plain;
        };
        CHECK(styleAt("// top") == TokenStyle::Comment && styleAt("#line") == TokenStyle::Comment);
        CHECK(styleAt("DiGraph") == TokenStyle::Keyword && styleAt("->") == TokenStyle::Keyword &&
              styleAt("--") == TokenStyle::Keyword);
        CHECK(styleAt("G {") == TokenStyle::Plain && styleAt("a ->") == TokenStyle::Plain);
        CHECK(styleAt("label=\"x") == TokenStyle::Attribute && styleAt("w=") == TokenStyle::Attribute);
        CHECK(styleAt("\"x") == TokenStyle::String && styleAt("\\ny") == TokenStyle::Escape);
        CHECK(styleAt("1.5") == TokenStyle::Number);
        CHECK(styleAt("<<b>") == TokenStyle::TagBracket && styleAt("b>B", 0) == TokenStyle::Tag);
        CHECK(styleAt("B</b>") == TokenStyle::String && styleAt("&amp;") == TokenStyle::Escape);
        CHECK(styleAt("more>") == TokenStyle::String);   // the label goes on over the line break
        CHECK(styleAt("/* c") == TokenStyle::Comment && styleAt("  */", 2) == TokenStyle::Comment);
        CHECK(styleAt("d --") == TokenStyle::Plain);
        CHECK(SyntaxHighlighter::supports("gv") && SyntaxHighlighter::supports("dot"));
        // Comments, icons, and which files open as a graph (a Word 97
        // template is binary and goes to Quick Look).
        CHECK(LineComments::markerFor("flow.dot") == "//" && LineComments::markerFor("a.gv") == "//");
        CHECK(std::string(FileIcon::typeName(FileIcon::typeOf("a/flow.gv"))) == "graphviz");
        CHECK(std::string(FileIcon::typeName(FileIcon::typeOf("a/flow.dot"))) == "graphviz");
        CHECK(FileSniff::classify("/a/flow.dot", std::string("digraph { a -> b }")) == FileSniff::Kind::Graphviz);
        CHECK(FileSniff::classify("/a/flow.gv", std::string()) == FileSniff::Kind::Graphviz);
        CHECK(FileSniff::classify("/a/Normal.dot", std::string("\xD0\xCF\x11\xE0\0\0\0\0", 8)) ==
              FileSniff::Kind::QuickLook);
        CHECK(std::string(FileSniff::kindName(FileSniff::Kind::Graphviz)) == "graphviz");
    }
}

static void testDotFuzz() {
    GROUP("fuzz:dot");
    {
        // Cut and mutated graphs: the parse never reads out of bounds, every
        // range lies inside the source, and every edit plan on whatever was
        // parsed applies inside it.
        const std::string seeds[] = {
            "strict digraph \"G\" {\n  graph [rankdir=LR]\n  a [label=<<b>x</b>>]\n  a -> b -> c:p:n [color=red]\n"
            "  subgraph cluster_x { label=\"X\"; d; c -> d }\n  c -> { e f } -> g\n}\n",
            "graph { a -- b; b -- c; \"q \\\" r\" -- a [w=1.5]; /* c */ # x\n}\n",
            "digraph { a; subgraph s { b } a -> subgraph s; \"a\" + \"b\" -> c }",
        };
        const std::string alphabet = "{}[]=;,:+-><\"\\/#*\n abcgdnoe0.";
        FuzzRng r(20261224);
        const int rounds = 1500 * kFuzzScale;
        int planned = 0;
        for (int i = 0; i < rounds; i++) {
            std::string s = seeds[r.below(3)];
            if (r.chance(2)) s = s.substr(0, r.below(s.size() + 1));
            else s = fuzzMutate(r, s, alphabet);
            Dot::Graph g = Dot::parse(s);
            bool inside = true;
            auto in = [&](Dot::Range x) { inside = inside && x.begin <= x.end && x.end <= s.size(); };
            for (const auto &st : g.stmts) { in(st.range); in(st.full); }
            for (const auto &n : g.nodes) for (const auto &u : n.uses) in(u);
            for (const auto &e : g.edges) { in(e.range); in(e.tailId); in(e.headId); }
            for (const auto &e : g.errors) inside = inside && e.offset <= s.size() && e.line >= 1;
            CHECK(inside);
            if (!inside) break;
            for (size_t off = 0; off <= s.size(); off += 1 + r.below(8)) (void)g.targetAt(off);
            // A few edits on what is there.
            std::vector<Dot::Plan> plans;
            if (!g.nodes.empty()) {
                const std::string &n = g.nodes[r.below(g.nodes.size())].name;
                plans.push_back(Dot::setLabel(s, dotNode(n), "x"));
                plans.push_back(Dot::deleteNode(s, n));
                plans.push_back(Dot::rename(s, dotNode(n), "zz9"));
            }
            if (!g.edges.empty()) {
                const int e = (int)r.below(g.edges.size());
                plans.push_back(Dot::setAttribute(s, dotEdge(e), "color", "red"));
                plans.push_back(Dot::deleteEdge(s, e));
            }
            plans.push_back(Dot::addNode(s));
            plans.push_back(Dot::setLabel(s, dotGraphTarget(), "t"));
            for (const Dot::Plan &p : plans) {
                size_t at = 0;
                for (const auto &e : p.edits) {
                    inside = inside && e.begin >= at && e.begin <= e.end && e.end <= s.size();
                    at = e.end;
                }
                if (p.ok()) {
                    planned++;
                    (void)Dot::parse(Dot::applyEdits(s, p.edits));
                }
            }
            CHECK(inside);
            if (!inside) break;
        }
        CHECK(planned > rounds);
        // Truncations at every byte of the richest seed.
        for (size_t n = 0; n <= seeds[0].size(); n++) {
            Dot::Graph g = Dot::parse(seeds[0].substr(0, n));
            CHECK(g.errors.empty() == (n == 0 || n == seeds[0].size() || n == seeds[0].size() - 1));
        }
    }
}
