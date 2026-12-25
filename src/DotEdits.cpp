// DotEdits.cpp — see DotEdits.h.
#include "DotEdits.h"
#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace Dot {

std::string applyEdits(const std::string &src, const std::vector<TextEdit> &edits) {
    std::string out;
    size_t at = 0;
    for (const TextEdit &e : edits) {
        const size_t b = std::min(std::max(e.begin, at), src.size());
        const size_t en = std::min(std::max(e.end, b), src.size());
        out.append(src, at, b - at);
        out += e.text;
        at = en;
    }
    out.append(src, at, std::string::npos);
    return out;
}

std::string nextFreeId(const Graph &g, const std::string &prefix) {
    for (int i = 1;; i++) {
        const std::string id = prefix + std::to_string(i);
        if (g.nodeIndex(id) < 0 && g.subgraphIndex(id) < 0) return id;
    }
}

namespace {

// ------------------------------------------------------------- the text
size_t lineStartOf(const std::string &s, size_t pos) {
    pos = std::min(pos, s.size());
    while (pos > 0 && s[pos - 1] != '\n') pos--;
    return pos;
}

size_t lineEndOf(const std::string &s, size_t pos) {   // at the '\n' (or the end)
    while (pos < s.size() && s[pos] != '\n') pos++;
    return pos;
}

bool blank(char c) { return c == ' ' || c == '\t' || c == '\r'; }

bool onlyBlankBetween(const std::string &s, size_t a, size_t b) {
    for (size_t i = a; i < b && i < s.size(); i++)
        if (!blank(s[i])) return false;
    return true;
}

// The blanks a line starts with, up to `pos` or its first other character.
std::string indentAt(const std::string &s, size_t pos) {
    const size_t ls = lineStartOf(s, pos);
    size_t e = ls;
    while (e < s.size() && (s[e] == ' ' || s[e] == '\t')) e++;
    return s.substr(ls, e - ls);
}

// Whether `pos` is the first thing on its line.
bool startsLine(const std::string &s, size_t pos) {
    return onlyBlankBetween(s, lineStartOf(s, pos), pos);
}

// After `pos` on its line: nothing, or only a comment.
bool restOfLineIsBlankOrComment(const std::string &s, size_t pos) {
    size_t i = pos;
    while (i < s.size() && blank(s[i])) i++;
    if (i >= s.size() || s[i] == '\n') return true;
    return s.compare(i, 2, "//") == 0 || s.compare(i, 2, "/*") == 0;
}

// The file's indentation step: a tab when its first indented line starts
// with one, else that line's spaces (2 to 8), else four.
std::string indentUnit(const std::string &s) {
    for (size_t ls = 0; ls < s.size();) {
        size_t e = ls;
        while (e < s.size() && (s[e] == ' ' || s[e] == '\t')) e++;
        if (e > ls && e < s.size() && s[e] != '\n' && s[e] != '\r') {
            if (s[ls] == '\t') return "\t";
            const size_t n = std::min<size_t>(std::max<size_t>(e - ls, 2), 8);
            return std::string(n, ' ');
        }
        ls = lineEndOf(s, ls) + 1;
    }
    return "    ";
}

// What to delete for a statement: its whole lines when nothing else is on
// them, else it and the blanks after (or before) it.
Range deletionRange(const std::string &s, Range full, Range within) {
    const size_t ls = lineStartOf(s, full.begin);
    const size_t le = lineEndOf(s, full.end);
    Range r = full;
    if (onlyBlankBetween(s, ls, full.begin) && restOfLineIsBlankOrComment(s, full.end) &&
        onlyBlankBetween(s, full.end, le)) {
        r = {ls, le < s.size() ? le + 1 : le};
    } else {
        size_t e = full.end;
        while (e < s.size() && blank(s[e])) e++;
        if (e > full.end) r.end = e;
        else {
            size_t b = full.begin;
            while (b > 0 && blank(s[b - 1])) b--;
            r.begin = b;
        }
    }
    r.begin = std::max(r.begin, within.begin);
    r.end = std::min(r.end, within.end);
    return r;
}

std::string text(const std::string &s, Range r) {
    return r.end > r.begin && r.end <= s.size() ? s.substr(r.begin, r.end - r.begin) : std::string();
}

Plan refuse(const std::string &why) {
    Plan p;
    p.error = why;
    return p;
}

// Sorted, checked apart.
Plan finish(std::vector<TextEdit> edits) {
    std::stable_sort(edits.begin(), edits.end(),
                     [](const TextEdit &a, const TextEdit &b) { return a.begin < b.begin; });
    for (size_t i = 1; i < edits.size(); i++)
        if (edits[i].begin < edits[i - 1].end) return refuse("the edit overlaps itself");
    Plan p;
    p.edits = std::move(edits);
    return p;
}

std::string targetWords(const Graph &g, const Target &t) {
    switch (t.kind) {
    case Target::Kind::Node: return "node " + t.name;
    case Target::Kind::Cluster: return "subgraph " + t.name;
    case Target::Kind::Edge:
        if (t.edge >= 0 && t.edge < (int)g.edges.size())
            return "edge " + g.edges[t.edge].tail + (g.directed ? " -> " : " -- ") + g.edges[t.edge].head;
        return "edge";
    case Target::Kind::Graph: return "graph";
    default: return "nothing";
    }
}

// ------------------------------------------------------------- context
struct Ctx {
    const std::string &s;
    Graph g;
    std::string unit;
    bool semis;
    explicit Ctx(const std::string &src) : s(src), g(parse(src)), unit(indentUnit(src)) {
        size_t with = 0;
        for (const Stmt &st : g.stmts)
            if (st.full.end > st.range.end) with++;
        semis = g.stmts.empty() || with * 2 >= g.stmts.size();
    }
    std::string sep() const { return semis ? ";" : ""; }

    const std::vector<int> &bodyStmts(int sub) const {
        return sub < 0 ? g.top : g.subgraphs[sub].stmts;
    }
    Range bodyRange(int sub) const { return sub < 0 ? g.body : g.subgraphs[sub].body; }
    // Where the body's owner (the graph's header, the subgraph) starts.
    size_t ownerStart(int sub) const {
        if (sub >= 0) return g.subgraphs[sub].range.begin;
        return g.hasHeader ? g.header.begin : 0;
    }
    bool hasOpen(int sub) const { return sub < 0 ? !g.open.empty() : !g.subgraphs[sub].open.empty(); }
    bool closed(int sub) const { return sub < 0 ? g.closed : g.subgraphs[sub].closed; }

    // The indentation of a statement in the body.
    std::string indentFor(int sub) const {
        for (int si : bodyStmts(sub)) {
            const size_t b = g.stmts[si].range.begin;
            if (startsLine(s, b)) return indentAt(s, b);
        }
        if (sub < 0 && !g.hasHeader) return "";
        return indentAt(s, ownerStart(sub)) + unit;
    }

    // A statement put at the end of a body.
    TextEdit appendToBody(int sub, const std::string &stmt) const {
        const Range body = bodyRange(sub);
        const std::vector<int> &stmts = bodyStmts(sub);
        const std::string ind = indentFor(sub);
        TextEdit e;
        if (!stmts.empty()) {
            const Stmt &last = g.stmts[stmts.back()];
            size_t pos = last.full.end;
            const size_t le = lineEndOf(s, pos);
            const bool closeOnLine = closed(sub) && body.end >= pos && body.end <= le;
            if (closeOnLine) {
                // { a; b } on one line: on it too.
                e.begin = e.end = pos;
                e.text = (last.full.end > last.range.end ? " " : sep() + " ") + stmt + sep();
                return e;
            }
            if (restOfLineIsBlankOrComment(s, pos)) pos = le;
            e.begin = e.end = pos;
            e.text = "\n" + ind + stmt + sep();
            return e;
        }
        // An empty body.
        if (!hasOpen(sub)) {   // no braces at all (a fragment): at the end
            e.begin = e.end = s.size();
            e.text = (s.empty() || s.back() == '\n' ? "" : "\n") + ind + stmt + sep() + "\n";
            return e;
        }
        const size_t openEnd = body.begin;
        const size_t le = lineEndOf(s, openEnd);
        if (closed(sub) && body.end <= le) {
            // {} or { } on one line: opened onto lines of their own.
            e.begin = openEnd;
            e.end = body.end;
            e.text = "\n" + ind + stmt + sep() + "\n" + indentAt(s, ownerStart(sub));
            return e;
        }
        e.begin = e.end = restOfLineIsBlankOrComment(s, openEnd) ? le : openEnd;
        e.text = "\n" + ind + stmt + sep();
        return e;
    }

    // A statement put after statement `si`, in the same body.
    TextEdit insertAfter(int si, const std::string &stmt) const {
        const Stmt &st = g.stmts[si];
        TextEdit e;
        const size_t pos = st.full.end;
        const size_t le = lineEndOf(s, pos);
        const Range body = bodyRange(st.parent);
        const bool closeOnLine = closed(st.parent) && body.end >= pos && body.end <= le;
        if (startsLine(s, st.range.begin) && restOfLineIsBlankOrComment(s, pos) && !closeOnLine) {
            e.begin = e.end = le;
            e.text = "\n" + indentAt(s, st.range.begin) + stmt + sep();
        } else {
            e.begin = e.end = pos;
            e.text = (st.full.end > st.range.end ? " " : sep() + " ") + stmt + sep();
        }
        return e;
    }

    // A statement put first in a body (after the graph attributes already
    // at its top).
    TextEdit insertAtTop(int sub, const std::string &stmt) const {
        const std::vector<int> &stmts = bodyStmts(sub);
        int lastAttr = -1;
        for (int si : stmts) {
            const Stmt &st = g.stmts[si];
            if (st.kind == Stmt::Kind::Assign ||
                (st.kind == Stmt::Kind::Attr && st.target == Stmt::Target::Graph))
                lastAttr = si;
            else
                break;
        }
        if (lastAttr >= 0) return insertAfter(lastAttr, stmt);
        if (stmts.empty()) return appendToBody(sub, stmt);
        const Stmt &first = g.stmts[stmts.front()];
        TextEdit e;
        if (startsLine(s, first.range.begin)) {
            e.begin = e.end = lineStartOf(s, first.range.begin);
            e.text = indentAt(s, first.range.begin) + stmt + sep() + "\n";
        } else {
            e.begin = e.end = first.range.begin;
            e.text = stmt + sep() + " ";
        }
        return e;
    }

    // How a node is written: its first mention as the file spells it.
    std::string spelling(const std::string &node) const {
        const int k = g.nodeIndex(node);
        if (k >= 0 && !g.nodes[k].uses.empty()) return text(s, g.nodes[k].uses[0]);
        return formatId(node);
    }
};

// ----------------------------------------------------- attribute lists
// Sets `name` in a statement's lists: replaces every value it has there,
// else adds it to the last list, else adds a list at `after`.
void setInLists(const std::vector<AttrList> &lists, const std::string &name, const std::string &valueSource, bool *found,
                std::vector<TextEdit> &edits) {
    for (const AttrList &l : lists)
        for (const Attr &a : l.attrs) {
            if (a.name.text != name) continue;
            *found = true;
            TextEdit e;
            if (a.value.present()) {
                e.begin = a.value.range.begin;
                e.end = a.value.range.end;
                e.text = valueSource;
            } else if (!a.equals.empty()) {
                e.begin = e.end = a.equals.end;
                e.text = valueSource;
            } else {
                e.begin = e.end = a.name.range.end;
                e.text = "=" + valueSource;
            }
            edits.push_back(e);
        }
}

void addToLists(const Ctx &c, const std::vector<AttrList> &lists, size_t after,
                const std::string &name, const std::string &valueSource,
                std::vector<TextEdit> &edits) {
    const std::string entry = formatId(name) + "=" + valueSource;
    TextEdit e;
    if (lists.empty()) {
        e.begin = e.end = after;
        e.text = " [" + entry + "]";
    } else {
        const AttrList &l = lists.back();
        if (!l.attrs.empty()) {
            e.begin = e.end = l.attrs.back().range.end;
            // The file's own separator: what follows the first attribute.
            std::string sepText = ", ";
            if (l.attrs.size() >= 2) {
                const size_t a = l.attrs[0].range.end, b = l.attrs[1].range.begin;
                std::string between = text(c.s, {a, b});
                if (between.find(';') != std::string::npos) sepText = "; ";
                else if (between.find(',') == std::string::npos) sepText = " ";
            }
            e.text = sepText + entry;
        } else {
            e.begin = e.end = l.range.begin + 1;
            e.text = entry;
        }
    }
    edits.push_back(e);
}

// Removes `name` from a statement's lists; *emptied says whether every list
// went (each was nothing but `name`).
void removeFromLists(const Ctx &c, const std::vector<AttrList> &lists, const std::string &name,
                     std::vector<TextEdit> &edits, bool *emptied) {
    size_t gone = 0;
    for (const AttrList &l : lists) {
        std::vector<bool> drop(l.attrs.size());
        size_t n = 0;
        for (size_t i = 0; i < l.attrs.size(); i++)
            if (l.attrs[i].name.text == name) { drop[i] = true; n++; }
        if (!n) continue;
        if (n == l.attrs.size()) {
            // The whole list, and the blanks before it.
            size_t b = l.range.begin;
            while (b > 0 && blank(c.s[b - 1])) b--;
            TextEdit e;
            e.begin = b;
            e.end = l.range.end;
            edits.push_back(e);
            gone++;
            continue;
        }
        for (size_t i = 0; i < l.attrs.size();) {
            if (!drop[i]) { i++; continue; }
            size_t j = i;
            while (j + 1 < l.attrs.size() && drop[j + 1]) j++;
            TextEdit e;
            if (j + 1 < l.attrs.size()) {
                e.begin = l.attrs[i].range.begin;
                e.end = l.attrs[j + 1].range.begin;
            } else {
                e.begin = l.attrs[i - 1].range.end;   // i > 0: not all of them go
                e.end = l.attrs[j].range.end;
            }
            edits.push_back(e);
            i = j + 1;
        }
    }
    *emptied = gone == lists.size() && !lists.empty();
}

// The texts of an edge statement's lists, as one.
std::string listsText(const Ctx &c, const Stmt &st) {
    if (st.lists.empty()) return "";
    return text(c.s, {st.lists.front().range.begin, st.lists.back().range.end});
}

int edgesOfStmt(const Graph &g, int si) {
    int n = 0;
    for (const Graph::Edge &e : g.edges)
        if (e.stmt == si) n++;
    return n;
}

bool hasSubgraphOperand(const Stmt &st) {
    for (const Stmt::Operand &o : st.operands)
        if (o.subgraph >= 0) return true;
    return false;
}

// How pieces of a statement split in two or more are joined: on lines of
// their own at its indentation when it starts a line, else on its line.
std::string joiner(const Ctx &c, const Stmt &st) {
    const std::string semi = st.full.end > st.range.end ? ";" : (c.semis ? ";" : "");
    if (startsLine(c.s, st.range.begin)) return semi + "\n" + indentAt(c.s, st.range.begin);
    return semi.empty() ? std::string(" ") : semi + " ";
}

// An edit on one edge alone: on its statement when that makes no other
// edge; else on the edge's own piece of its chain, split out.
using EdgeFn = Plan (*)(const std::string &, const Target &, const std::string &, const std::string &);

Plan onEdgeAlone(const std::string &src, const Target &t, const std::string &name,
                 const std::string &value, EdgeFn fn) {
    Ctx c(src);
    if (t.edge < 0 || t.edge >= (int)c.g.edges.size()) return refuse("there is no such edge");
    const Graph::Edge &ed = c.g.edges[t.edge];
    const Stmt &st = c.g.stmts[ed.stmt];
    if (edgesOfStmt(c.g, ed.stmt) == 1) return fn(src, t, name, value);
    if (hasSubgraphOperand(st))
        return refuse("the " + targetWords(c.g, t) + " is one of several a { } group makes in one "
                      "statement; edit that statement in the source");
    // The chain, one statement an edge: o0 -> o1 [l]; o1 -> o2 [l]; ...
    const std::string lists = listsText(c, st);
    std::vector<std::string> pieces;
    for (size_t k = 0; k + 1 < st.operands.size(); k++) {
        std::string piece = text(c.s, {st.operands[k].range.begin, st.operands[k + 1].range.end});
        if (!lists.empty()) piece += " " + lists;
        if ((int)k == ed.op) {
            const std::string head = c.g.directed ? "digraph {\n" : "graph {\n";
            const std::string wrapped = head + piece + "\n}\n";
            Target only;
            only.kind = Target::Kind::Edge;
            only.edge = 0;
            Plan inner = fn(wrapped, only, name, value);
            if (!inner.ok()) return inner;
            const std::string done = applyEdits(wrapped, inner.edits);
            const size_t b = head.size();
            const size_t e = done.rfind("\n}\n");
            piece = e != std::string::npos && e >= b ? done.substr(b, e - b) : piece;
        }
        pieces.push_back(piece);
    }
    std::string joined;
    const std::string join = joiner(c, st);
    for (size_t i = 0; i < pieces.size(); i++) joined += (i ? join : "") + pieces[i];
    TextEdit e;
    e.begin = st.range.begin;
    e.end = st.range.end;
    e.text = joined;
    return finish({e});
}

// ------------------------------------------------- set and remove
Plan setRawOn(const std::string &src, const Target &t, const std::string &name,
              const std::string &valueSource) {
    Ctx c(src);
    const Graph &g = c.g;
    std::vector<TextEdit> edits;
    bool found = false;
    switch (t.kind) {
    case Target::Kind::Node: {
        const int k = g.nodeIndex(t.name);
        if (k < 0) return refuse("there is no node named " + t.name);
        const Graph::Node &n = g.nodes[k];
        for (int si : n.decls) setInLists(g.stmts[si].lists, name, valueSource, &found, edits);
        if (found) break;
        if (!n.decls.empty()) {
            const Stmt &d = g.stmts[n.decls[0]];
            addToLists(c, d.lists, d.node.range.end, name, valueSource, edits);
            break;
        }
        // Named only by edges: a statement of its own, after the first one
        // naming it, in that statement's body (out of any { } operand).
        int si = n.uses.empty() ? -1 : g.stmtAt(n.uses[0].begin);
        while (si >= 0 && g.stmts[si].parent >= 0) {
            const int owner = g.subgraphs[g.stmts[si].parent].stmt;
            if (owner < 0 || g.stmts[owner].kind != Stmt::Kind::Edge) break;
            si = owner;
        }
        const std::string stmt = c.spelling(t.name) + " [" + formatId(name) + "=" + valueSource + "]";
        edits.push_back(si >= 0 ? c.insertAfter(si, stmt) : c.appendToBody(-1, stmt));
        break;
    }
    case Target::Kind::Edge: {
        if (t.edge < 0 || t.edge >= (int)g.edges.size()) return refuse("there is no such edge");
        const Stmt &st = g.stmts[g.edges[t.edge].stmt];
        setInLists(st.lists, name, valueSource, &found, edits);
        if (!found)
            addToLists(c, st.lists, st.operands.empty() ? st.range.end : st.operands.back().range.end,
                       name, valueSource, edits);
        break;
    }
    case Target::Kind::Cluster:
    case Target::Kind::Graph: {
        const int sub = t.kind == Target::Kind::Cluster ? g.subgraphIndex(t.name) : -1;
        if (t.kind == Target::Kind::Cluster && sub < 0) return refuse("there is no subgraph named " + t.name);
        if (sub >= 0 && !g.subgraphs[sub].hasBody) return refuse("subgraph " + t.name + " has no body");
        for (int si : c.bodyStmts(sub)) {
            const Stmt &st = g.stmts[si];
            if (st.kind == Stmt::Kind::Assign && st.assign.name.text == name) {
                found = true;
                TextEdit e;
                if (st.assign.value.present()) {
                    e.begin = st.assign.value.range.begin;
                    e.end = st.assign.value.range.end;
                } else {
                    e.begin = e.end = st.assign.equals.end;
                }
                e.text = valueSource;
                edits.push_back(e);
            } else if (st.kind == Stmt::Kind::Attr && st.target == Stmt::Target::Graph) {
                setInLists(st.lists, name, valueSource, &found, edits);
            }
        }
        if (!found) edits.push_back(c.insertAtTop(sub, formatId(name) + "=" + valueSource));
        break;
    }
    default: return refuse("nothing is chosen");
    }
    return finish(edits);
}

Plan removeOn(const std::string &src, const Target &t, const std::string &name, const std::string &) {
    Ctx c(src);
    const Graph &g = c.g;
    std::vector<TextEdit> edits;
    bool emptied = false;
    switch (t.kind) {
    case Target::Kind::Node: {
        const int k = g.nodeIndex(t.name);
        if (k < 0) return refuse("there is no node named " + t.name);
        for (int si : g.nodes[k].decls) removeFromLists(c, g.stmts[si].lists, name, edits, &emptied);
        break;
    }
    case Target::Kind::Edge: {
        if (t.edge < 0 || t.edge >= (int)g.edges.size()) return refuse("there is no such edge");
        removeFromLists(c, g.stmts[g.edges[t.edge].stmt].lists, name, edits, &emptied);
        break;
    }
    case Target::Kind::Cluster:
    case Target::Kind::Graph: {
        const int sub = t.kind == Target::Kind::Cluster ? g.subgraphIndex(t.name) : -1;
        if (t.kind == Target::Kind::Cluster && sub < 0) return refuse("there is no subgraph named " + t.name);
        const Range within = sub >= 0 ? g.subgraphs[sub].body : Range{0, src.size()};
        for (int si : c.bodyStmts(sub)) {
            const Stmt &st = g.stmts[si];
            if (st.kind == Stmt::Kind::Assign && st.assign.name.text == name) {
                const Range r = deletionRange(src, st.full, within);
                edits.push_back({r.begin, r.end, ""});
            } else if (st.kind == Stmt::Kind::Attr && st.target == Stmt::Target::Graph) {
                std::vector<TextEdit> mine;
                bool all = false;
                removeFromLists(c, st.lists, name, mine, &all);
                if (all) {
                    const Range r = deletionRange(src, st.full, within);
                    edits.push_back({r.begin, r.end, ""});
                } else {
                    edits.insert(edits.end(), mine.begin(), mine.end());
                }
            }
        }
        break;
    }
    default: return refuse("nothing is chosen");
    }
    return finish(edits);
}

}  // namespace

Plan setAttributeRaw(const std::string &src, const Target &t, const std::string &name,
                     const std::string &valueSource) {
    if (name.empty()) return refuse("an attribute needs a name");
    if (t.kind == Target::Kind::Edge) return onEdgeAlone(src, t, name, valueSource, setRawOn);
    return setRawOn(src, t, name, valueSource);
}

Plan setAttribute(const std::string &src, const Target &t, const std::string &name,
                  const std::string &value) {
    return setAttributeRaw(src, t, name, formatId(value));
}

Plan removeAttribute(const std::string &src, const Target &t, const std::string &name) {
    if (t.kind == Target::Kind::Edge) return onEdgeAlone(src, t, name, "", removeOn);
    return removeOn(src, t, name, "");
}

Plan setLabel(const std::string &src, const Target &t, const std::string &text, const std::string &attr) {
    const Graph g = parse(src);
    const Id now = g.attribute(t, attr);
    const std::string value = now.kind == Id::Kind::Html ? "<" + text + ">" : labelSource(text);
    return setAttributeRaw(src, t, attr, value);
}

// ------------------------------------------------------- add
namespace {

std::string listFor(const Attrs &attrs) {
    if (attrs.empty()) return "";
    std::string out = " [";
    for (size_t i = 0; i < attrs.size(); i++)
        out += (i ? ", " : "") + formatId(attrs[i].first) + "=" + formatId(attrs[i].second);
    return out + "]";
}

bool blankSource(const Ctx &c) {
    return !c.g.hasHeader && c.g.stmts.empty() && c.g.errors.empty();
}

}  // namespace

Plan addNode(const std::string &src, const std::string &wanted, const Attrs &attrs,
             const std::string &cluster) {
    Ctx c(src);
    const std::string id = wanted.empty() ? nextFreeId(c.g) : wanted;
    if (c.g.nodeIndex(id) >= 0) return refuse("a node named " + id + " is there already");
    const std::string stmt = formatId(id) + listFor(attrs);
    Plan p;
    if (blankSource(c)) {
        TextEdit e;
        e.begin = e.end = src.size();
        e.text = (src.empty() || src.back() == '\n' ? "" : "\n") + std::string("digraph {\n    ") + stmt +
                 ";\n}\n";
        p = finish({e});
    } else {
        if (!c.g.hasHeader) return refuse("the file has no graph to add to (digraph { ... })");
        int sub = -1;
        if (!cluster.empty()) {
            sub = c.g.subgraphIndex(cluster);
            if (sub < 0) return refuse("there is no subgraph named " + cluster);
            // The last one of that name with a body.
            for (int k = (int)c.g.subgraphs.size() - 1; k >= 0; k--)
                if (c.g.subgraphs[k].hasBody && c.g.subgraphs[k].name.present() &&
                    c.g.subgraphs[k].name.text == cluster) {
                    sub = k;
                    break;
                }
            if (!c.g.subgraphs[sub].hasBody) return refuse("subgraph " + cluster + " has no body");
        }
        p = finish({c.appendToBody(sub, stmt)});
    }
    p.id = id;
    return p;
}

Plan addEdge(const std::string &src, const std::string &tail, const std::string &head,
             const Attrs &attrs) {
    if (tail.empty() || head.empty()) return refuse("an edge needs two nodes");
    Ctx c(src);
    const std::string op = c.g.directed ? " -> " : " -- ";
    if (blankSource(c)) {
        TextEdit e;
        e.begin = e.end = src.size();
        e.text = (src.empty() || src.back() == '\n' ? "" : "\n") + std::string("digraph {\n    ") +
                 formatId(tail) + " -> " + formatId(head) + listFor(attrs) + ";\n}\n";
        return finish({e});
    }
    if (!c.g.hasHeader) return refuse("the file has no graph to add to (digraph { ... })");
    const std::string stmt = c.spelling(tail) + op + c.spelling(head) + listFor(attrs);
    return finish({c.appendToBody(-1, stmt)});
}

// ---------------------------------------------------------- delete
namespace {

// How many of a node's mentions lie outside `r`.
size_t mentionsOutside(const Graph &g, const std::string &node, Range r) {
    const int k = g.nodeIndex(node);
    if (k < 0) return 0;
    size_t n = 0;
    for (const Range &u : g.nodes[k].uses)
        if (u.begin < r.begin || u.end > r.end) n++;
    return n;
}

class NodeDeleter {
public:
    NodeDeleter(const Ctx &c, const std::string &victim) : c_(c), g_(c.g), victim_(victim) {}

    Plan run() {
        // Which other nodes keep a mention once the victim's go: a
        // declaration, or an end of an edge that stays.
        for (const Stmt &st : g_.stmts) {
            if (st.kind == Stmt::Kind::Node && st.node.id.present() && st.node.id.text != victim_)
                kept_.insert(st.node.id.text);
            if (st.kind != Stmt::Kind::Edge) continue;
            std::vector<std::vector<size_t>> runs = runsOf(st);
            for (const auto &run : runs)
                if (run.size() >= 2)
                    for (size_t i : run)
                        if (st.operands[i].subgraph < 0) kept_.insert(st.operands[i].node.id.text);
        }
        std::vector<TextEdit> edits;
        for (int si : g_.top) {
            bool gone = false;
            std::string now;
            if (!rebuild(si, &now, &gone)) continue;
            const Stmt &st = g_.stmts[si];
            if (gone) {
                const Range r = deletionRange(c_.s, st.full, {0, c_.s.size()});
                edits.push_back({r.begin, r.end, ""});
            } else {
                edits.push_back({st.range.begin, st.range.end, now});
            }
        }
        return finish(edits);
    }

private:
    const Ctx &c_;
    const Graph &g_;
    std::string victim_;
    std::set<std::string> kept_, emitted_;

    bool isVictim(const Stmt::Operand &o) const {
        return o.subgraph < 0 && o.node.id.present() && o.node.id.text == victim_;
    }

    // The operands left, in runs the victim's places split.
    std::vector<std::vector<size_t>> runsOf(const Stmt &st) const {
        std::vector<std::vector<size_t>> runs(1);
        for (size_t i = 0; i < st.operands.size(); i++) {
            if (isVictim(st.operands[i])) {
                if (!runs.back().empty()) runs.emplace_back();
                continue;
            }
            runs.back().push_back(i);
        }
        if (runs.back().empty()) runs.pop_back();
        return runs;
    }

    // A subgraph's text with its statements rebuilt; false when unchanged.
    bool rebuildSubgraph(int sg, std::string *out) {
        const Subgraph &sub = g_.subgraphs[sg];
        bool changed = false;
        std::string res;
        size_t at = sub.range.begin;
        for (int si : sub.stmts) {
            std::string now;
            bool gone = false;
            if (!rebuild(si, &now, &gone)) continue;
            changed = true;
            const Stmt &st = g_.stmts[si];
            const Range r = gone ? deletionRange(c_.s, st.full, sub.body) : st.range;
            res += text(c_.s, {at, r.begin});
            if (!gone) res += now;
            at = r.end;
        }
        if (!changed) return false;
        res += text(c_.s, {at, sub.range.end});
        *out = res;
        return true;
    }

    // A statement's new text; false when it stays as it is.
    bool rebuild(int si, std::string *out, bool *gone) {
        const Stmt &st = g_.stmts[si];
        *gone = false;
        switch (st.kind) {
        case Stmt::Kind::Node:
            if (st.node.id.present() && st.node.id.text == victim_) {
                *gone = true;
                return true;
            }
            return false;
        case Stmt::Kind::Subgraph:
            return st.subgraph >= 0 && rebuildSubgraph(st.subgraph, out);
        case Stmt::Kind::Edge: {
            std::vector<std::string> texts(st.operands.size());
            bool changed = false;
            for (size_t i = 0; i < st.operands.size(); i++) {
                const Stmt::Operand &o = st.operands[i];
                if (isVictim(o)) {
                    changed = true;
                    continue;
                }
                if (o.subgraph >= 0 && rebuildSubgraph(o.subgraph, &texts[i])) {
                    changed = true;
                    continue;
                }
                texts[i] = text(c_.s, o.range);
            }
            if (!changed) return false;
            const std::string lists = listsText(c_, st);
            std::vector<std::string> pieces;
            for (const auto &run : runsOf(st)) {
                if (run.size() == 1) {
                    const Stmt::Operand &o = st.operands[run[0]];
                    if (o.subgraph >= 0) {
                        pieces.push_back(texts[run[0]]);
                    } else {
                        const std::string &n = o.node.id.text;
                        if (!kept_.count(n) && emitted_.insert(n).second)
                            pieces.push_back(text(c_.s, o.node.id.range));
                    }
                    continue;
                }
                std::string piece = texts[run[0]];
                for (size_t k = 1; k < run.size(); k++) {
                    // What was between this operand and the one before
                    // (its op and blanks), as written.
                    piece += text(c_.s, {st.operands[run[k] - 1].range.end, st.operands[run[k]].range.begin});
                    piece += texts[run[k]];
                }
                if (!lists.empty()) piece += " " + lists;
                pieces.push_back(piece);
            }
            if (pieces.empty()) {
                *gone = true;
                return true;
            }
            const std::string join = joiner(c_, st);
            std::string res;
            for (size_t i = 0; i < pieces.size(); i++) res += (i ? join : "") + pieces[i];
            *out = res;
            return true;
        }
        default: return false;
        }
    }
};

}  // namespace

Plan deleteNode(const std::string &src, const std::string &name) {
    Ctx c(src);
    if (c.g.nodeIndex(name) < 0) return refuse("there is no node named " + name);
    return NodeDeleter(c, name).run();
}

Plan deleteEdge(const std::string &src, int edge) {
    Ctx c(src);
    const Graph &g = c.g;
    if (edge < 0 || edge >= (int)g.edges.size()) return refuse("there is no such edge");
    const Graph::Edge &ed = g.edges[edge];
    const Stmt &st = g.stmts[ed.stmt];
    Target t;
    t.kind = Target::Kind::Edge;
    t.edge = edge;
    if (edgesOfStmt(g, ed.stmt) > 1 && hasSubgraphOperand(st))
        return refuse("the " + targetWords(g, t) + " is one of several a { } group makes in one "
                      "statement; edit that statement in the source");
    const std::string lists = listsText(c, st);
    std::vector<std::string> pieces;
    auto run = [&](size_t a, size_t b) {   // operands [a, b]
        if (a == b) {
            const Stmt::Operand &o = st.operands[a];
            if (o.subgraph >= 0) pieces.push_back(text(c.s, o.range));
            else if (mentionsOutside(g, o.node.id.text, st.full) == 0)
                pieces.push_back(text(c.s, o.node.id.range));
            return;
        }
        std::string piece = text(c.s, {st.operands[a].range.begin, st.operands[b].range.end});
        if (!lists.empty()) piece += " " + lists;
        pieces.push_back(piece);
    };
    run(0, (size_t)ed.op);
    run((size_t)ed.op + 1, st.operands.size() - 1);
    if (pieces.empty()) {
        const Range within = st.parent >= 0 ? g.subgraphs[st.parent].body : Range{0, src.size()};
        const Range r = deletionRange(src, st.full, within);
        return finish({{r.begin, r.end, ""}});
    }
    const std::string join = joiner(c, st);
    std::string res;
    for (size_t i = 0; i < pieces.size(); i++) res += (i ? join : "") + pieces[i];
    return finish({{st.range.begin, st.range.end, res}});
}

Plan deleteTarget(const std::string &src, const Target &t) {
    if (t.kind == Target::Kind::Node) return deleteNode(src, t.name);
    if (t.kind == Target::Kind::Edge) return deleteEdge(src, t.edge);
    if (t.kind == Target::Kind::Cluster) return refuse("a cluster is deleted in the source");
    return refuse("nothing is chosen");
}

// ---------------------------------------------------------- rename
namespace {

// `name` written in place of the ID at `r`, kept quoted when it was.
std::string respell(const std::string &s, Range r, const std::string &name) {
    if (r.begin < s.size() && s[r.begin] == '"') {
        std::string q = formatId(name);
        if (q.empty() || q[0] != '"') q = "\"" + q + "\"";
        return q;
    }
    return formatId(name);
}

}  // namespace

Plan rename(const std::string &src, const Target &t, const std::string &newName) {
    if (newName.empty()) return refuse("a name cannot be empty");
    Ctx c(src);
    const Graph &g = c.g;
    std::vector<TextEdit> edits;
    switch (t.kind) {
    case Target::Kind::Node: {
        const int k = g.nodeIndex(t.name);
        if (k < 0) return refuse("there is no node named " + t.name);
        if (newName == t.name) return Plan();
        if (g.nodeIndex(newName) >= 0)
            return refuse(newName + " is a node already: renaming " + t.name + " would join the two");
        for (const Range &r : g.nodes[k].uses) edits.push_back({r.begin, r.end, respell(src, r, newName)});
        break;
    }
    case Target::Kind::Cluster: {
        if (g.subgraphIndex(t.name) < 0) return refuse("there is no subgraph named " + t.name);
        if (newName == t.name) return Plan();
        if (g.subgraphIndex(newName) >= 0) return refuse("a subgraph named " + newName + " is there already");
        for (const Subgraph &sg : g.subgraphs)
            if (sg.name.present() && sg.name.text == t.name)
                edits.push_back({sg.name.range.begin, sg.name.range.end, respell(src, sg.name.range, newName)});
        // lhead and ltail name clusters.
        for (const Stmt &st : g.stmts)
            for (const AttrList &l : st.lists)
                for (const Attr &a : l.attrs)
                    if ((a.name.text == "lhead" || a.name.text == "ltail") && a.value.present() &&
                        a.value.text == t.name)
                        edits.push_back({a.value.range.begin, a.value.range.end,
                                         respell(src, a.value.range, newName)});
        break;
    }
    case Target::Kind::Graph:
        if (!g.hasHeader) return refuse("the file has no graph header");
        if (g.name.present()) edits.push_back({g.name.range.begin, g.name.range.end, respell(src, g.name.range, newName)});
        else edits.push_back({g.header.end, g.header.end, " " + formatId(newName)});
        break;
    case Target::Kind::Edge: return refuse("an edge has no name; rename its nodes");
    default: return refuse("nothing is chosen");
    }
    return finish(edits);
}

// ------------------------------------------- several edits as one step
std::vector<TextEdit> editsBetween(const std::string &from, const std::string &to) {
    if (from == to) return {};
    const auto cont = [](unsigned char c) { return (c & 0xC0) == 0x80; };
    size_t pre = 0;
    const size_t most = std::min(from.size(), to.size());
    while (pre < most && from[pre] == to[pre]) pre++;
    // Never inside a character.
    while (pre > 0 && ((pre < from.size() && cont(from[pre])) || (pre < to.size() && cont(to[pre])))) pre--;
    size_t suf = 0;
    while (suf < most - pre && from[from.size() - 1 - suf] == to[to.size() - 1 - suf]) suf++;
    while (suf > 0 && (cont(from[from.size() - suf]) || cont(to[to.size() - suf]))) suf--;
    TextEdit e;
    e.begin = pre;
    e.end = from.size() - suf;
    e.text = to.substr(pre, to.size() - suf - pre);
    return {e};
}

Plan chain(const std::string &src, const std::vector<Step> &steps) {
    std::string now = src;
    std::string id;
    for (const Step &step : steps) {
        Plan p = step(now);
        if (!p.ok()) return p;
        if (!p.id.empty()) id = p.id;
        now = applyEdits(now, p.edits);
    }
    Plan out;
    out.edits = editsBetween(src, now);
    out.id = id;
    return out;
}

Plan addNodeFrom(const std::string &src, const std::string &tail, const std::string &cluster) {
    if (parse(src).nodeIndex(tail) < 0) return refuse("there is no node named " + tail);
    std::string made;
    return chain(src, {
        [&](const std::string &s) {
            Plan p = addNode(s, "", {}, cluster);
            made = p.id;
            return p;
        },
        [&](const std::string &s) { return addEdge(s, tail, made); },
    });
}

// -------------------------------------------------- labels in place
std::string labelForEditing(const Graph &g, const Target &t, bool *html, const std::string &attr) {
    if (html) *html = false;
    const bool main = attr == "label";
    const Id label = g.attribute(t, attr);
    if (label.present()) {
        if (label.kind == Id::Kind::Html) {
            if (html) *html = true;
            return label.text;
        }
        if (main && t.kind == Target::Kind::Node && label.text == "\\N") return t.name;
        return labelText(label);
    }
    return main && t.kind == Target::Kind::Node ? t.name : std::string();
}

Plan editLabel(const std::string &src, const Target &t, const std::string &text, const std::string &attr) {
    const Graph g = parse(src);
    if (text == labelForEditing(g, t, nullptr, attr)) return Plan();
    if (text.empty() && attr != "label") return removeAttribute(src, t, attr);
    return setLabel(src, t, text, attr);
}

// ------------------------------------------------- the style menu
namespace {

bool lineStyle(const std::string &w) {
    return w == "solid" || w == "dashed" || w == "dotted" || w == "invis";
}

std::vector<std::string> styleWords(const std::string &style) {
    std::vector<std::string> out;
    std::string w;
    int depth = 0;   // setlinewidth(2) keeps its parentheses whole
    auto flush = [&] {
        size_t b = w.find_first_not_of(" \t\r\n"), e = w.find_last_not_of(" \t\r\n");
        if (b != std::string::npos) out.push_back(w.substr(b, e - b + 1));
        w.clear();
    };
    for (char c : style) {
        if (c == '(') depth++;
        if (c == ')' && depth > 0) depth--;
        if (c == ',' && depth == 0) flush();
        else w += c;
    }
    flush();
    return out;
}

}  // namespace

std::string styleWith(const std::string &style, const std::string &word, bool on) {
    std::vector<std::string> words = styleWords(style), out;
    const bool line = lineStyle(word);
    for (const std::string &w : words) {
        if (w == word) continue;
        if (on && line && lineStyle(w)) continue;
        out.push_back(w);
    }
    if (on && word != "solid") out.push_back(word);
    std::string joined;
    for (const std::string &w : out) joined += (joined.empty() ? "" : ",") + w;
    return joined;
}

bool styleHas(const std::string &style, const std::string &word) {
    const std::vector<std::string> words = styleWords(style);
    if (word == "solid") {
        for (const std::string &w : words)
            if (lineStyle(w) && w != "solid") return false;
        return true;
    }
    return std::find(words.begin(), words.end(), word) != words.end();
}

namespace {

Plan writeStyle(const std::string &src, const Target &t, const std::string &style) {
    return style.empty() ? removeAttribute(src, t, "style") : setAttribute(src, t, "style", style);
}

}  // namespace

Plan toggleStyle(const std::string &src, const Target &t, const std::string &word) {
    const std::string now = parse(src).attribute(t, "style").text;
    const bool on = lineStyle(word) || !styleHas(now, word);
    const std::string next = styleWith(now, word, on);
    if (next == now) return Plan();
    return writeStyle(src, t, next);
}

Plan setStyleWord(const std::string &src, const Target &t, const std::string &word, bool on) {
    const std::string now = parse(src).attribute(t, "style").text;
    const std::string next = styleWith(now, word, on);
    if (next == now) return Plan();
    return writeStyle(src, t, next);
}

Plan setFillColor(const std::string &src, const Target &t, const std::string &color) {
    return chain(src, {
        [&](const std::string &s) { return setAttribute(s, t, "fillcolor", color); },
        [&](const std::string &s) {
            const std::string now = parse(s).attribute(t, "style").text;
            if (styleHas(now, "filled")) return Plan();
            return writeStyle(s, t, styleWith(now, "filled", true));
        },
    });
}

std::vector<std::string> styleAttributes(Target::Kind kind) {
    switch (kind) {
    case Target::Kind::Node: return {"shape", "color", "fillcolor", "style"};
    case Target::Kind::Edge: return {"color", "style", "arrowhead"};
    case Target::Kind::Cluster: return {"color", "fillcolor", "style"};
    case Target::Kind::Graph: return {"rankdir", "bgcolor"};
    default: return {};
    }
}

Plan removeStyle(const std::string &src, const Target &t) {
    std::vector<Step> steps;
    for (const std::string &name : styleAttributes(t.kind))
        steps.push_back([&t, name](const std::string &s) { return removeAttribute(s, t, name); });
    if (steps.empty()) return refuse("nothing is chosen");
    return chain(src, steps);
}

const std::vector<std::string> &menuShapes() {
    static const std::vector<std::string> shapes = {
        "box", "ellipse", "circle", "diamond", "record", "plaintext", "note", "cylinder",
        "hexagon", "parallelogram", "doublecircle", "point",
    };
    return shapes;
}

std::vector<std::string> menuStyles(Target::Kind kind) {
    if (kind == Target::Kind::Edge) return {"solid", "dashed", "dotted", "bold"};
    return {"solid", "dashed", "dotted", "bold", "filled", "rounded"};
}

const std::vector<std::string> &menuArrowheads() {
    static const std::vector<std::string> heads = {
        "normal", "vee", "empty", "open", "dot", "odot", "diamond", "box", "tee", "none",
    };
    return heads;
}

const std::vector<std::pair<std::string, std::string>> &menuDirections() {
    static const std::vector<std::pair<std::string, std::string>> dirs = {
        {"TB", "Top to Bottom"}, {"LR", "Left to Right"}, {"BT", "Bottom to Top"}, {"RL", "Right to Left"},
    };
    return dirs;
}

const std::vector<NamedColor> &menuColors() {
    // Graphviz's X11 names, as its color table gives them.
    static const std::vector<NamedColor> colors = {
        {"black", 0x000000},     {"gray", 0xC0C0C0},       {"red", 0xFF0000},
        {"orange", 0xFFA500},    {"gold", 0xFFD700},       {"forestgreen", 0x228B22},
        {"blue", 0x0000FF},      {"purple", 0xA020F0},     {"lightgray", 0xD3D3D3},
        {"lightblue", 0xADD8E6}, {"lightyellow", 0xFFFFE0}, {"palegreen", 0x98FB98},
        {"pink", 0xFFC0CB},      {"white", 0xFFFFFF},
    };
    return colors;
}

// ------------------------------------------------ several selected
Plan onEach(const std::string &src, const std::vector<Target> &targets, const TargetEdit &edit) {
    if (targets.empty()) return refuse("nothing is chosen");
    std::vector<Step> steps;
    for (const Target &t : targets)
        steps.push_back([&edit, t](const std::string &s) { return edit(s, t); });
    return chain(src, steps);
}

Plan deleteTargets(const std::string &src, const std::vector<Target> &targets) {
    if (targets.empty()) return refuse("nothing is chosen");
    std::vector<int> edges;
    std::vector<std::string> nodes;
    for (const Target &t : targets) {
        if (t.kind == Target::Kind::Edge) {
            if (std::find(edges.begin(), edges.end(), t.edge) == edges.end()) edges.push_back(t.edge);
        } else if (t.kind == Target::Kind::Node) {
            if (std::find(nodes.begin(), nodes.end(), t.name) == nodes.end()) nodes.push_back(t.name);
        } else {
            return deleteTarget(src, t);   // its refusal
        }
    }
    std::sort(edges.begin(), edges.end(), [](int a, int b) { return a > b; });
    std::vector<Step> steps;
    for (int e : edges) steps.push_back([e](const std::string &s) { return deleteEdge(s, e); });
    for (const std::string &n : nodes) steps.push_back([n](const std::string &s) { return deleteNode(s, n); });
    return chain(src, steps);
}

// ------------------------------------------------- the option menus
namespace {

using Values = std::vector<std::pair<std::string, std::string>>;

Option opt(const char *attr, const char *title, Option::Kind kind, Values values = {}, bool custom = false,
           const char *on = "") {
    Option o;
    o.attr = attr;
    o.title = title;
    o.kind = kind;
    o.values = std::move(values);
    o.custom = custom;
    o.on = on;
    return o;
}

const Values &fontNames() {
    static const Values v = {{"Helvetica", ""}, {"Times-Roman", ""}, {"Courier", ""},
                             {"Arial", ""},     {"Menlo", ""},       {"Helvetica Neue", ""}};
    return v;
}

const Values &fontSizes() {
    static const Values v = {{"8", ""}, {"10", ""}, {"12", ""}, {"14", "14 (default)"}, {"18", ""}, {"24", ""}};
    return v;
}

const Values &penWidths() {
    static const Values v = {{"0.5", ""}, {"1", "1 (default)"}, {"2", ""}, {"3", ""}, {"4", ""}};
    return v;
}

Values compass() {
    return {{"n", "North (n)"}, {"ne", "Northeast (ne)"}, {"e", "East (e)"}, {"se", "Southeast (se)"},
            {"s", "South (s)"}, {"sw", "Southwest (sw)"}, {"w", "West (w)"}, {"nw", "Northwest (nw)"},
            {"c", "Center (c)"}};
}

Values arrowValues() {
    Values v;
    for (const std::string &a : menuArrowheads()) v.push_back({a, ""});
    return v;
}

bool isNumber(std::string w) {
    size_t b = w.find_first_not_of(" \t"), e = w.find_last_not_of(" \t");
    if (b == std::string::npos) return false;
    w = w.substr(b, e - b + 1);
    bool digit = false, dot = false;
    for (char c : w) {
        if (c >= '0' && c <= '9') digit = true;
        else if (c == '.' && !dot) dot = true;
        else return false;
    }
    return digit;
}

}  // namespace

const std::vector<Option> &optionsFor(Target::Kind kind) {
    using K = Option::Kind;
    static const std::vector<Option> graph = [] {
        Values dirs;
        for (const auto &d : menuDirections()) dirs.push_back(d);
        return std::vector<Option>{
            opt("layout", "Engine", K::Choice,
                {{"dot", "Hierarchical (dot)"}, {"neato", "Spring (neato)"}, {"fdp", "Force-Directed (fdp)"},
                 {"sfdp", "Large Force-Directed (sfdp)"}, {"circo", "Circular (circo)"},
                 {"twopi", "Radial (twopi)"}, {"osage", "Clustered (osage)"},
                 {"patchwork", "Treemap (patchwork)"}}),
            opt("rankdir", "Direction", K::Choice, dirs),
            opt("splines", "Edges", K::Choice,
                {{"spline", "Curved Around Nodes (spline)"}, {"ortho", "Right Angles (ortho)"},
                 {"polyline", "Straight Segments (polyline)"}, {"curved", "Arcs (curved)"},
                 {"line", "Straight Lines (line)"}, {"none", "None"}}),
            opt("nodesep", "Node Spacing", K::Number,
                {{"0.1", ""}, {"0.25", "0.25 (default)"}, {"0.5", ""}, {"1", ""}}, true),
            opt("ranksep", "Rank Spacing", K::Number,
                {{"0.25", ""}, {"0.5", "0.5 (default)"}, {"1", ""}, {"2", ""}}, true),
            opt("pack", "Pack", K::Choice, {{"true", "On"}, {"false", "Off"}, {"8", "8 points apart"},
                                            {"16", "16 points apart"}, {"32", "32 points apart"}}, true),
            opt("packmode", "Pack Mode", K::Choice,
                {{"node", "By Node (node)"}, {"clust", "By Cluster (clust)"}, {"graph", "By Graph (graph)"},
                 {"array", "In Rows (array)"}}, true),
            opt("concentrate", "Merge Parallel Edges", K::Toggle, {}, false, "true"),
            opt("newrank", "Rank Across Clusters", K::Toggle, {}, false, "true"),
            opt("compound", "Edges Clip at Clusters", K::Toggle, {}, false, "true"),
            opt("ordering", "Edge Order", K::Choice, {{"out", "Out-Edges as Written (out)"},
                                                      {"in", "In-Edges as Written (in)"}}),
            opt("overlap", "Overlap", K::Choice,
                {{"false", "Remove (false)"}, {"scale", "Scale Apart (scale)"}, {"prism", "Prism (prism)"},
                 {"compress", "Compress (compress)"}, {"vpsc", "Minimal Moves (vpsc)"},
                 {"ortho", "Orthogonal (ortho)"}, {"true", "Allow (true)"}}, true),
            opt("ratio", "Aspect Ratio", K::Choice,
                {{"fill", ""}, {"compress", ""}, {"expand", ""}, {"auto", ""}, {"1", "Square (1)"},
                 {"0.5", "Wide (0.5)"}, {"2", "Tall (2)"}}, true),
            opt("margin", "Margin", K::Number, {{"0", ""}, {"0.25", ""}, {"0.5", ""}, {"1", ""}}, true),
            opt("fontname", "Font", K::Text, fontNames(), true),
            opt("fontsize", "Font Size", K::Number, fontSizes(), true),
        };
    }();
    static const std::vector<Option> node = {
        opt("width", "Width", K::Number, {{"0.25", ""}, {"0.5", ""}, {"0.75", "0.75 (default)"}, {"1", ""}, {"2", ""}}, true),
        opt("height", "Height", K::Number, {{"0.25", ""}, {"0.5", "0.5 (default)"}, {"1", ""}, {"2", ""}}, true),
        opt("fixedsize", "Fixed Size", K::Toggle, {}, false, "true"),
        opt("fontname", "Font", K::Text, fontNames(), true),
        opt("fontsize", "Font Size", K::Number, fontSizes(), true),
        opt("fontcolor", "Font Color", K::Color),
        opt("penwidth", "Line Width", K::Number, penWidths(), true),
        opt("peripheries", "Outlines", K::Number, {{"0", ""}, {"1", "1 (default)"}, {"2", ""}, {"3", ""}}, true),
        opt("margin", "Margin", K::Number, {{"0", ""}, {"0.05", ""}, {"0.11", "0.11 (default)"}, {"0.2", ""}, {"0.4", ""}}, true),
        opt("group", "Group", K::Text, {}, true),
    };
    static const std::vector<Option> edge = {
        opt("constraint", "Doesn't Affect Ranking", K::Toggle, {}, false, "false"),
        opt("weight", "Weight", K::Number, {{"0", ""}, {"1", "1 (default)"}, {"2", ""}, {"5", ""}, {"10", ""}, {"100", ""}}, true),
        opt("minlen", "Minimum Length", K::Number, {{"0", ""}, {"1", "1 (default)"}, {"2", ""}, {"3", ""}}, true),
        opt("dir", "Arrows", K::Choice, {{"forward", "Forward"}, {"back", "Back"}, {"both", "Both"}, {"none", "None"}}),
        opt("arrowtail", "Arrowtail", K::Choice, arrowValues()),
        opt("penwidth", "Line Width", K::Number, penWidths(), true),
        opt("tailport", "Tail Port", K::Compass, compass()),
        opt("headport", "Head Port", K::Compass, compass()),
        opt("taillabel", "Tail Label", K::Label),
        opt("headlabel", "Head Label", K::Label),
        opt("ltail", "Tail Clips at Cluster", K::Cluster),
        opt("lhead", "Head Clips at Cluster", K::Cluster),
    };
    static const std::vector<Option> none;
    switch (kind) {
    case Target::Kind::Graph: return graph;
    case Target::Kind::Node: return node;
    case Target::Kind::Edge: return edge;
    default: return none;
    }
}

const Option *findOption(Target::Kind kind, const std::string &attr) {
    for (const Option &o : optionsFor(kind))
        if (o.attr == attr) return &o;
    return nullptr;
}

std::string optionTitle(const Option &o) {
    std::string a = o.attr, t = o.title;
    for (char &c : a) c = (char)std::tolower((unsigned char)c);
    for (char &c : t) c = (char)std::tolower((unsigned char)c);
    return a == t ? o.title : o.title + " (" + o.attr + ")";
}

bool optionIsOn(const Option &o, const std::string &value) {
    std::string v = value;
    for (char &c : v) c = (char)std::tolower((unsigned char)c);
    if (v.empty()) return false;
    if (o.on == "true") return v == "true" || v == "yes" || (isNumber(v) && std::stod(v) != 0);
    if (o.on == "false") return v == "false" || v == "no" || v == "0";
    return v == o.on;
}

std::string checkOptionValue(const Option &o, const std::string &value) {
    std::string v = value;
    size_t b = v.find_first_not_of(" \t\r\n"), e = v.find_last_not_of(" \t\r\n");
    v = b == std::string::npos ? "" : v.substr(b, e - b + 1);
    if (v.empty()) return o.title + " needs a value";
    if (o.kind != Option::Kind::Number) return "";
    const std::string example = o.values.empty() ? "1" : o.values[o.values.size() / 2].first;
    const std::string why = o.attr + " takes a number, such as " + example;
    if (o.attr == "ranksep" && v.size() > 8 && v.compare(v.size() - 8, 8, " equally") == 0) v.resize(v.size() - 8);
    const size_t comma = v.find(',');
    if (comma == std::string::npos) return isNumber(v) ? "" : why;
    if (o.attr != "margin" || !isNumber(v.substr(0, comma)) || !isNumber(v.substr(comma + 1))) return why;
    return "";
}

Plan setOption(const std::string &src, const std::vector<Target> &targets, const std::string &attr,
               const std::string &value) {
    if (targets.empty()) return refuse("nothing is chosen");
    if (value.empty())
        return onEach(src, targets,
                      [&attr](const std::string &s, const Target &t) { return removeAttribute(s, t, attr); });
    if (const Option *o = findOption(targets[0].kind, attr)) {
        const std::string why = checkOptionValue(*o, value);
        if (!why.empty()) return refuse(why);
    }
    std::vector<Step> steps;
    for (const Target &t : targets)
        steps.push_back([t, &attr, &value](const std::string &s) { return setAttribute(s, t, attr, value); });
    if (attr == "lhead" || attr == "ltail") {
        steps.push_back([](const std::string &s) {
            Target g;
            g.kind = Target::Kind::Graph;
            const Option *c = findOption(Target::Kind::Graph, "compound");
            if (c && optionIsOn(*c, parse(s).attribute(g, "compound").text)) return Plan();
            return setAttribute(s, g, "compound", "true");
        });
    }
    return chain(src, steps);
}

// ----------------------------------------- hidden nodes and edges
const char *const kHiddenClass = "mchidden";

const Attrs &invisibleNodeAttrs() {
    static const Attrs a = {{"style", "invis"}, {"shape", "point"}, {"width", "0"}, {"height", "0"}, {"label", ""}};
    return a;
}

Plan addInvisibleNode(const std::string &src, const std::string &cluster) {
    return addNode(src, nextFreeId(parse(src), "hidden"), invisibleNodeAttrs(), cluster);
}

bool isInvisible(const Graph &g, const Target &t) {
    return styleHas(g.attribute(t, "style").text, "invis");
}

Plan setInvisible(const std::string &src, const std::vector<Target> &targets, bool invisible) {
    return onEach(src, targets, [invisible](const std::string &s, const Target &t) {
        return setStyleWord(s, t, "invis", invisible);
    });
}

std::string withHiddenShown(const std::string &src) {
    const Graph g = parse(src);
    std::vector<TextEdit> edits;
    auto fix = [&](const Attr &a) {
        if (a.name.text != "style" || !a.value.present() || a.value.kind == Id::Kind::Html) return;
        if (!styleHas(a.value.text, "invis")) return;
        edits.push_back({a.value.range.begin, a.value.range.end,
                         formatId(styleWith(a.value.text, "dashed", true)) + " class=" + kHiddenClass});
    };
    for (const Stmt &st : g.stmts) {
        for (const AttrList &l : st.lists)
            for (const Attr &a : l.attrs) fix(a);
        if (st.kind == Stmt::Kind::Assign) fix(st.assign);
    }
    if (edits.empty()) return src;
    std::sort(edits.begin(), edits.end(), [](const TextEdit &a, const TextEdit &b) { return a.begin < b.begin; });
    return applyEdits(src, edits);
}

// --------------------------------------------------------- ranks
std::string rankOf(const Graph &g, int sub) {
    if (sub < 0 || sub >= (int)g.subgraphs.size()) return "";
    const Subgraph &sg = g.subgraphs[sub];
    if (!sg.hasBody || sg.isCluster()) return "";
    std::string rank;
    for (int si : sg.stmts) {
        const Stmt &st = g.stmts[si];
        if (st.kind == Stmt::Kind::Assign && st.assign.name.text == "rank" && st.assign.value.present())
            rank = st.assign.value.text;
        else if (st.kind == Stmt::Kind::Attr && st.target == Stmt::Target::Graph)
            for (const AttrList &l : st.lists)
                for (const Attr &a : l.attrs)
                    if (a.name.text == "rank" && a.value.present()) rank = a.value.text;
    }
    return rank;
}

namespace {

// Whether the subgraph's body names the node in a node statement of its own.
bool holdsNode(const Graph &g, int sub, const std::string &node) {
    for (int si : g.subgraphs[sub].stmts) {
        const Stmt &st = g.stmts[si];
        if (st.kind == Stmt::Kind::Node && st.node.id.text == node) return true;
    }
    return false;
}

// Whether an edge statement directly in the body names the node.
bool edgeHolds(const Graph &g, int sub, const std::string &node) {
    for (int si : g.subgraphs[sub].stmts) {
        const Stmt &st = g.stmts[si];
        if (st.kind != Stmt::Kind::Edge) continue;
        for (const Stmt::Operand &o : st.operands)
            if (o.subgraph < 0 && o.node.id.text == node) return true;
    }
    return false;
}

bool among(const std::vector<std::string> &names, const std::string &n) {
    return std::find(names.begin(), names.end(), n) != names.end();
}

// The innermost cluster holding every node's first statement, -1 for the
// graph.
int homeOf(const Graph &g, const std::vector<std::string> &nodes) {
    std::vector<int> common;
    bool first = true;
    for (const std::string &n : nodes) {
        Target t;
        t.kind = Target::Kind::Node;
        t.name = n;
        std::vector<int> chainOf;
        const int si = g.stmtFor(t);
        for (int sub = si >= 0 ? g.stmts[si].parent : -1; sub >= 0; sub = g.subgraphs[sub].parent)
            if (g.subgraphs[sub].isCluster() && g.subgraphs[sub].hasBody) chainOf.insert(chainOf.begin(), sub);
        if (first) {
            common = chainOf;
            first = false;
            continue;
        }
        size_t k = 0;
        while (k < common.size() && k < chainOf.size() && common[k] == chainOf[k]) k++;
        common.resize(k);
    }
    return common.empty() ? -1 : common.back();
}

// The nodes taken out of every rank group but `except`: their statements
// there deleted (a group left with no member goes), and those that set
// attributes, or that alone named their node, written again after the
// group. `*moved` says whether any was in a group.
Plan leaveGroups(const std::string &src, const std::vector<std::string> &nodes, int except, bool *moved) {
    Ctx c(src);
    const Graph &g = c.g;
    std::vector<TextEdit> edits;
    if (moved) *moved = false;
    for (int k = 0; k < (int)g.subgraphs.size(); k++) {
        if (k == except || rankOf(g, k).empty()) continue;
        const Subgraph &sg = g.subgraphs[k];
        std::vector<int> victims;
        int others = 0;
        for (int si : sg.stmts) {
            const Stmt &st = g.stmts[si];
            if (st.kind == Stmt::Kind::Node && among(nodes, st.node.id.text)) victims.push_back(si);
            else if (st.kind == Stmt::Kind::Node || st.kind == Stmt::Kind::Edge || st.kind == Stmt::Kind::Subgraph)
                others++;
        }
        for (const std::string &n : nodes)
            if (edgeHolds(g, k, n))
                return refuse(n + " is in an edge inside its rank group; edit that group in the source");
        if (victims.empty()) continue;
        if (moved) *moved = true;
        const int owner = sg.stmt;
        if (owner < 0 || g.stmts[owner].kind != Stmt::Kind::Subgraph)
            return refuse("the rank group holding " + g.stmts[victims[0]].node.id.text +
                          " is part of an edge; edit it in the source");
        std::vector<std::string> keep;
        for (int si : victims) {
            const Stmt &st = g.stmts[si];
            if (!st.lists.empty() || mentionsOutside(g, st.node.id.text, sg.range) == 0)
                keep.push_back(text(src, st.range));
        }
        std::string kept;
        for (const std::string &k2 : keep) kept += (kept.empty() ? "" : "; ") + k2;
        const Stmt &os = g.stmts[owner];
        if (others == 0) {
            if (kept.empty()) {
                const Range within = os.parent >= 0 ? g.subgraphs[os.parent].body : Range{0, src.size()};
                const Range r = deletionRange(src, os.full, within);
                edits.push_back({r.begin, r.end, ""});
            } else {
                edits.push_back({os.range.begin, os.range.end, kept});
            }
            continue;
        }
        for (int si : victims) {
            const Range r = deletionRange(src, g.stmts[si].full, sg.body);
            edits.push_back({r.begin, r.end, ""});
        }
        if (!kept.empty()) edits.push_back(c.insertAfter(owner, kept));
    }
    return finish(edits);
}

}  // namespace

int rankGroupOf(const Graph &g, const std::string &node) {
    for (int k = 0; k < (int)g.subgraphs.size(); k++)
        if (!rankOf(g, k).empty() && (holdsNode(g, k, node) || edgeHolds(g, k, node))) return k;
    return -1;
}

const std::vector<std::pair<std::string, std::string>> &menuRanks() {
    static const std::vector<std::pair<std::string, std::string>> ranks = {
        {"min", "Top Rank (min)"}, {"max", "Bottom Rank (max)"},
        {"source", "Alone at the Top (source)"}, {"sink", "Alone at the Bottom (sink)"},
    };
    return ranks;
}

Plan setRank(const std::string &src, const std::vector<std::string> &wanted, const std::string &rank) {
    bool known = rank == "same";
    for (const auto &r : menuRanks()) known = known || r.first == rank;
    if (!known) return refuse("rank " + rank + " is not same, min, max, source or sink");
    std::vector<std::string> nodes;
    for (const std::string &n : wanted)
        if (!among(nodes, n)) nodes.push_back(n);
    if (nodes.empty()) return refuse("select the nodes to rank");
    const Graph g = parse(src);
    for (const std::string &n : nodes)
        if (g.nodeIndex(n) < 0) return refuse("there is no node named " + n);
    const int home = homeOf(g, nodes);
    int target = -1;
    for (int k = 0; k < (int)g.subgraphs.size() && target < 0; k++) {
        if (rankOf(g, k) != rank || g.subgraphs[k].stmt < 0 ||
            g.stmts[g.subgraphs[k].stmt].kind != Stmt::Kind::Subgraph)
            continue;
        if (rank == "same") {
            for (const std::string &n : nodes)
                if (holdsNode(g, k, n)) target = k;
        } else if (g.subgraphs[k].parent == home) {
            target = k;
        }
    }
    if (rank == "same" && target < 0 && nodes.size() < 2) return refuse("select two or more nodes for the same rank");
    return chain(src, {
        [&](const std::string &s) {
            Ctx c(s);
            std::string names;
            for (const std::string &n : nodes)
                if (target < 0 || !holdsNode(c.g, target, n)) names += (names.empty() ? "" : "; ") + c.spelling(n);
            if (names.empty()) return Plan();
            if (target >= 0) return finish({c.appendToBody(target, names)});
            return finish({c.appendToBody(home, "{rank=" + rank + "; " + names + "}")});
        },
        [&](const std::string &s) {
            const Graph now = parse(s);
            int keep = -1;
            for (int k = 0; k < (int)now.subgraphs.size() && keep < 0; k++) {
                if (rankOf(now, k) != rank) continue;
                bool all = true;
                for (const std::string &n : nodes) all = all && holdsNode(now, k, n);
                if (all) keep = k;
            }
            return leaveGroups(s, nodes, keep, nullptr);
        },
    });
}

Plan removeFromRank(const std::string &src, const std::vector<std::string> &nodes) {
    if (nodes.empty()) return refuse("select the nodes to take out of their rank");
    bool moved = false;
    Plan p = leaveGroups(src, nodes, -1, &moved);
    if (p.ok() && !moved)
        return refuse(nodes.size() == 1 ? nodes[0] + " is in no rank group" : "none of them is in a rank group");
    return p;
}

}  // namespace Dot
