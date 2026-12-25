// DotGraph.cpp — see DotGraph.h.
#include "DotGraph.h"
#include <algorithm>
#include <cctype>
#include <cstring>
#include <set>

namespace Dot {

namespace {

bool isNameStart(unsigned char c) { return std::isalpha(c) || c == '_' || c >= 0x80; }
bool isNameChar(unsigned char c) { return std::isalnum(c) || c == '_' || c >= 0x80; }
bool isDigit(unsigned char c) { return c >= '0' && c <= '9'; }
bool isSpace(unsigned char c) {
    return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f' || c == '\v';
}

std::string lower(const std::string &s) {
    std::string out = s;
    for (char &c : out) c = (char)std::tolower((unsigned char)c);
    return out;
}

bool keywordIs(const std::string &src, const Range &r, const char *kw) {
    const size_t n = std::strlen(kw);
    if (r.size() != n) return false;
    for (size_t i = 0; i < n; i++)
        if (std::tolower((unsigned char)src[r.begin + i]) != kw[i]) return false;
    return true;
}

}  // namespace

bool isKeyword(const std::string &word) {
    const std::string w = lower(word);
    return w == "strict" || w == "graph" || w == "digraph" || w == "subgraph" || w == "node" ||
           w == "edge";
}

// ------------------------------------------------------------------ lexer
Lexed lex(const std::string &s) {
    Lexed out;
    const size_t n = s.size();
    size_t i = 0;
    auto err = [&](size_t at, const std::string &m) {
        Error e;
        e.offset = at;
        e.message = m;
        out.errors.push_back(e);
    };
    while (i < n) {
        const unsigned char c = (unsigned char)s[i];
        if (isSpace(c)) {
            i++;
            continue;
        }
        // A line starting with # is the C preprocessor's, skipped.
        if (c == '#' && (i == 0 || s[i - 1] == '\n')) {
            size_t e = i;
            while (e < n && s[e] != '\n') e++;
            out.comments.push_back({i, e});
            i = e;
            continue;
        }
        if (c == '/' && i + 1 < n && s[i + 1] == '/') {
            size_t e = i;
            while (e < n && s[e] != '\n') e++;
            out.comments.push_back({i, e});
            i = e;
            continue;
        }
        if (c == '/' && i + 1 < n && s[i + 1] == '*') {
            size_t e = s.find("*/", i + 2);
            if (e == std::string::npos) {
                err(i, "unclosed /* comment");
                out.comments.push_back({i, n});
                i = n;
            } else {
                out.comments.push_back({i, e + 2});
                i = e + 2;
            }
            continue;
        }
        Token t;
        t.range.begin = i;
        if (c == '"') {
            size_t e = i + 1;
            while (e < n && s[e] != '"') {
                if (s[e] == '\\' && e + 1 < n) e++;
                e++;
            }
            if (e >= n) {
                err(i, "unclosed string");
                t.closed = false;
                e = n;
            } else {
                e++;
            }
            t.kind = Token::Kind::Quoted;
            t.range.end = e;
            i = e;
        } else if (c == '<') {
            int depth = 0;
            size_t e = i;
            for (; e < n; e++) {
                if (s[e] == '<') depth++;
                else if (s[e] == '>' && --depth == 0) break;
            }
            if (e >= n) {
                err(i, "unclosed <HTML> string");
                t.closed = false;
                e = n;
            } else {
                e++;
            }
            t.kind = Token::Kind::Html;
            t.range.end = e;
            i = e;
        } else if (c == '-' && i + 1 < n && (s[i + 1] == '>' || s[i + 1] == '-')) {
            t.kind = Token::Kind::EdgeOp;
            t.range.end = i + 2;
            i += 2;
        } else if (isDigit(c) || ((c == '.' || c == '-') && i + 1 < n &&
                                  (isDigit((unsigned char)s[i + 1]) ||
                                   (c == '-' && s[i + 1] == '.' && i + 2 < n &&
                                    isDigit((unsigned char)s[i + 2]))))) {
            size_t e = i;
            if (s[e] == '-') e++;
            while (e < n && isDigit((unsigned char)s[e])) e++;
            if (e < n && s[e] == '.') {
                e++;
                while (e < n && isDigit((unsigned char)s[e])) e++;
            }
            t.kind = Token::Kind::Numeral;
            t.range.end = e;
            i = e;
        } else if (isNameStart(c)) {
            size_t e = i;
            while (e < n && isNameChar((unsigned char)s[e])) e++;
            t.range.end = e;
            t.kind = Token::Kind::Name;
            for (const char *kw : {"strict", "graph", "digraph", "subgraph", "node", "edge"})
                if (keywordIs(s, t.range, kw)) t.kind = Token::Kind::Keyword;
            i = e;
        } else {
            switch (c) {
            case '{': t.kind = Token::Kind::LBrace; break;
            case '}': t.kind = Token::Kind::RBrace; break;
            case '[': t.kind = Token::Kind::LBracket; break;
            case ']': t.kind = Token::Kind::RBracket; break;
            case '=': t.kind = Token::Kind::Equals; break;
            case ';': t.kind = Token::Kind::Semicolon; break;
            case ',': t.kind = Token::Kind::Comma; break;
            case ':': t.kind = Token::Kind::Colon; break;
            case '+': t.kind = Token::Kind::Plus; break;
            default: t.kind = Token::Kind::Other; break;
            }
            // A whole UTF-8 character stays one token.
            size_t e = i + 1;
            if (t.kind == Token::Kind::Other)
                while (e < n && ((unsigned char)s[e] & 0xC0) == 0x80) e++;
            t.range.end = e;
            i = e;
        }
        out.tokens.push_back(t);
    }
    return out;
}

// ----------------------------------------------------------------- parser
namespace {

using K = Token::Kind;

// What a quoted string's text is to Graphviz: without the quotes, \" made
// ", and a backslash before a line break dropped with the break.
std::string unquote(const std::string &s, Range r, bool closed) {
    std::string out;
    size_t b = r.begin + 1, e = closed ? r.end - 1 : r.end;
    for (size_t i = b; i < e; i++) {
        if (s[i] == '\\' && i + 1 < e) {
            if (s[i + 1] == '"') { out += '"'; i++; continue; }
            if (s[i + 1] == '\\') { out += "\\\\"; i++; continue; }   // a pair, kept
            if (s[i + 1] == '\n') { i++; continue; }
            if (s[i + 1] == '\r' && i + 2 < e && s[i + 2] == '\n') { i += 2; continue; }
        }
        out += s[i];
    }
    return out;
}

class Parser {
public:
    Parser(const std::string &src, const std::vector<Token> &toks, Graph &g)
        : s_(src), t_(toks), g_(g) {}

    void run();

private:
    const std::string &s_;
    const std::vector<Token> &t_;
    Graph &g_;
    size_t p_ = 0;
    int depth_ = 0;

    bool more() const { return p_ < t_.size(); }
    K kind(size_t k = 0) const { return p_ + k < t_.size() ? t_[p_ + k].kind : K::Other; }
    bool at(K k) const { return more() && t_[p_].kind == k; }
    bool atKeyword(const char *kw, size_t k = 0) const {
        return p_ + k < t_.size() && t_[p_ + k].kind == K::Keyword && keywordIs(s_, t_[p_ + k].range, kw);
    }
    bool isIdKind(K k) const { return k == K::Name || k == K::Numeral || k == K::Quoted || k == K::Html; }
    bool atId(size_t k = 0) const { return p_ + k < t_.size() && isIdKind(t_[p_ + k].kind); }
    size_t here() const { return more() ? t_[p_].range.begin : s_.size(); }
    size_t lastEnd() const { return p_ ? t_[p_ - 1].range.end : 0; }

    void error(size_t at, const std::string &m) {
        Error e;
        e.offset = at;
        e.message = m;
        g_.errors.push_back(e);
    }
    std::string tokenText(size_t k) const {
        const Range r = t_[k].range;
        std::string w = s_.substr(r.begin, std::min<size_t>(r.size(), 24));
        return w;
    }

    Id readId();
    NodeRef readNodeRef();
    void readLists(std::vector<AttrList> &lists);
    void readStmtList(int parent, std::vector<int> &into, Range *close, bool *closed);
    bool readStmt(int parent, std::vector<int> &into);
    int readSubgraph(int parent, int ownerStmt);
    void skipBraced();
    // Whether the ID at p_ (and any :port parts) is followed by an edge op:
    // a statement's start, not an attribute.
    bool idStartsEdge() const {
        size_t k = 1;
        while (p_ + k + 1 < t_.size() && t_[p_ + k].kind == K::Colon && isIdKind(t_[p_ + k + 1].kind))
            k += 2;
        return p_ + k < t_.size() && t_[p_ + k].kind == K::EdgeOp;
    }
};

Id Parser::readId() {
    Id id;
    const Token &t = t_[p_];
    id.range = t.range;
    switch (t.kind) {
    case K::Name: id.kind = Id::Kind::Name; id.text = s_.substr(t.range.begin, t.range.size()); break;
    case K::Numeral: id.kind = Id::Kind::Numeral; id.text = s_.substr(t.range.begin, t.range.size()); break;
    case K::Html:
        id.kind = Id::Kind::Html;
        id.text = s_.substr(t.range.begin + 1,
                            t.range.size() >= 2 ? t.range.size() - (t.closed ? 2 : 1) : 0);
        break;
    default:
        id.kind = Id::Kind::Quoted;
        id.text = unquote(s_, t.range, t.closed);
        break;
    }
    p_++;
    // "a" + "b": quoted strings joined.
    while (id.kind == Id::Kind::Quoted && at(K::Plus)) {
        if (kind(1) != K::Quoted) {
            error(t_[p_].range.begin, "expected a quoted string after +");
            p_++;
            break;
        }
        p_++;
        id.text += unquote(s_, t_[p_].range, t_[p_].closed);
        id.range.end = t_[p_].range.end;
        p_++;
    }
    return id;
}

NodeRef Parser::readNodeRef() {
    NodeRef r;
    r.id = readId();
    r.range = r.id.range;
    if (at(K::Colon)) {
        if (atId(1)) {
            p_++;
            r.port = readId();
            r.range.end = r.port.range.end;
            if (at(K::Colon)) {
                if (atId(1)) {
                    p_++;
                    r.compass = readId();
                    r.range.end = r.compass.range.end;
                } else {
                    error(t_[p_].range.begin, "expected a compass point after :");
                    r.range.end = t_[p_].range.end;
                    p_++;
                }
            }
        } else {
            error(t_[p_].range.begin, "expected a port after :");
            r.range.end = t_[p_].range.end;
            p_++;
        }
    }
    return r;
}

void Parser::readLists(std::vector<AttrList> &lists) {
    while (at(K::LBracket)) {
        AttrList list;
        list.range = t_[p_].range;
        p_++;
        for (;;) {
            if (!more()) {
                error(list.range.begin, "unclosed [");
                list.closed = false;
                break;
            }
            if (at(K::RBracket)) {
                list.range.end = t_[p_].range.end;
                p_++;
                break;
            }
            // What cannot be in a list ends one left open: a brace, another
            // list, a keyword, an edge op, or a node starting an edge.
            if (at(K::RBrace) || at(K::LBrace) || at(K::LBracket) || at(K::Keyword) ||
                at(K::EdgeOp) || (atId() && idStartsEdge())) {
                error(list.range.begin, "unclosed [");
                list.closed = false;
                break;
            }
            if (at(K::Comma) || at(K::Semicolon)) {
                list.range.end = t_[p_].range.end;
                p_++;
                continue;
            }
            if (!atId()) {
                error(t_[p_].range.begin, "unexpected " + tokenText(p_) + " in an attribute list");
                list.range.end = t_[p_].range.end;
                p_++;
                continue;
            }
            Attr a;
            a.name = readId();
            a.range = a.name.range;
            if (at(K::Equals)) {
                a.equals = t_[p_].range;
                a.range.end = a.equals.end;
                p_++;
                if (atId() && !idStartsEdge()) {
                    a.value = readId();
                    a.range.end = a.value.range.end;
                } else {
                    error(a.equals.end, "expected a value after " + a.name.text + " =");
                }
            } else {
                error(a.name.range.end, "expected = after " + a.name.text);
            }
            list.range.end = a.range.end;
            list.attrs.push_back(a);
        }
        lists.push_back(list);
    }
}

// Skips a { ... } the parser will not read (nested too deeply): to its
// matching brace, or the end.
void Parser::skipBraced() {
    int d = 0;
    while (more()) {
        if (at(K::LBrace)) d++;
        else if (at(K::RBrace) && --d <= 0) {
            p_++;
            return;
        }
        p_++;
    }
}

int Parser::readSubgraph(int parent, int ownerStmt) {
    Subgraph sg;
    sg.parent = parent;
    sg.stmt = ownerStmt;
    sg.range.begin = here();
    if (atKeyword("subgraph")) {
        sg.keyword = t_[p_].range;
        sg.range.end = sg.keyword.end;
        p_++;
        if (atId()) {
            sg.name = readId();
            sg.range.end = sg.name.range.end;
        }
    }
    const int index = (int)g_.subgraphs.size();
    g_.subgraphs.push_back(sg);
    if (!at(K::LBrace)) {
        if (sg.keyword.empty()) error(here(), "expected {");
        return index;   // "subgraph name": an earlier one named again
    }
    Range open = t_[p_].range;
    if (depth_ >= 200) {
        error(open.begin, "subgraphs nested too deeply");
        skipBraced();
        Subgraph &s = g_.subgraphs[index];
        s.open = open;
        s.hasBody = true;
        s.range.end = lastEnd();
        return index;
    }
    p_++;
    depth_++;
    std::vector<int> stmts;
    Range close;
    bool closed = false;
    readStmtList(index, stmts, &close, &closed);
    depth_--;
    Subgraph &s = g_.subgraphs[index];
    s.open = open;
    s.hasBody = true;
    s.closed = closed;
    s.close = close;
    s.body = {open.end, closed ? close.begin : lastEnd()};
    s.range.end = closed ? close.end : lastEnd();
    s.stmts = std::move(stmts);
    if (!closed) error(open.begin, "unclosed { (a } is missing)");
    return index;
}

void Parser::readStmtList(int parent, std::vector<int> &into, Range *close, bool *closed) {
    *closed = false;
    while (more()) {
        if (at(K::RBrace)) {
            *close = t_[p_].range;
            *closed = true;
            p_++;
            return;
        }
        if (at(K::Semicolon)) {
            p_++;
            continue;
        }
        const size_t before = p_;
        if (!readStmt(parent, into) && p_ == before) {
            error(t_[p_].range.begin, "unexpected " + tokenText(p_));
            p_++;
        }
    }
}

bool Parser::readStmt(int parent, std::vector<int> &into) {
    const int index = (int)g_.stmts.size();
    Stmt st;
    st.parent = parent;
    st.range.begin = here();
    if (atKeyword("graph") || atKeyword("node") || atKeyword("edge")) {
        g_.stmts.push_back(Stmt());
        st.kind = Stmt::Kind::Attr;
        st.keyword = t_[p_].range;
        st.target = atKeyword("graph") ? Stmt::Target::Graph
                    : atKeyword("node") ? Stmt::Target::Node : Stmt::Target::Edge;
        p_++;
        if (!at(K::LBracket)) error(st.keyword.end, "expected [ after " + s_.substr(st.keyword.begin, st.keyword.size()));
        readLists(st.lists);
    } else if (atKeyword("subgraph") || at(K::LBrace)) {
        g_.stmts.push_back(Stmt());
        const int sg = readSubgraph(parent, index);
        if (at(K::EdgeOp)) {
            st.kind = Stmt::Kind::Edge;
            Stmt::Operand o;
            o.subgraph = sg;
            o.range = g_.subgraphs[sg].range;
            st.operands.push_back(o);
        } else {
            st.kind = Stmt::Kind::Subgraph;
            st.subgraph = sg;
        }
    } else if (atId()) {
        g_.stmts.push_back(Stmt());
        if (kind(1) == K::Equals) {
            st.kind = Stmt::Kind::Assign;
            st.assign.name = readId();
            st.assign.equals = t_[p_].range;
            st.assign.range = {st.assign.name.range.begin, st.assign.equals.end};
            p_++;
            if (atId()) {
                st.assign.value = readId();
                st.assign.range.end = st.assign.value.range.end;
            } else {
                error(st.assign.equals.end, "expected a value after " + st.assign.name.text + " =");
            }
        } else {
            NodeRef r = readNodeRef();
            if (at(K::EdgeOp)) {
                st.kind = Stmt::Kind::Edge;
                Stmt::Operand o;
                o.node = r;
                o.range = r.range;
                st.operands.push_back(o);
            } else {
                st.kind = Stmt::Kind::Node;
                st.node = r;
                readLists(st.lists);
            }
        }
    } else {
        return false;
    }
    if (st.kind == Stmt::Kind::Edge) {
        while (at(K::EdgeOp)) {
            const Range op = t_[p_].range;
            const bool arrow = s_[op.begin + 1] == '>';
            if (arrow != g_.directed)
                error(op.begin, arrow ? "-> in an undirected graph (use --)"
                                      : "-- in a directed graph (use ->)");
            st.ops.push_back(op);
            p_++;
            Stmt::Operand o;
            if (atKeyword("subgraph") || at(K::LBrace)) {
                o.subgraph = readSubgraph(parent, index);
                o.range = g_.subgraphs[o.subgraph].range;
            } else if (atId()) {
                o.node = readNodeRef();
                o.range = o.node.range;
            } else {
                error(op.end, "expected a node or subgraph after " + s_.substr(op.begin, 2));
                break;
            }
            st.operands.push_back(o);
        }
        readLists(st.lists);
    }
    st.range.end = lastEnd();
    st.full = st.range;
    if (at(K::Semicolon)) {
        st.full.end = t_[p_].range.end;
        p_++;
    }
    g_.stmts[index] = std::move(st);
    into.push_back(index);
    return true;
}

void Parser::run() {
    // [strict] (graph | digraph) [ID] {
    size_t start = p_;
    while (more() && !atKeyword("strict") && !atKeyword("graph") && !atKeyword("digraph")) p_++;
    if (!more()) {
        // No header at all: read what there is as a body, for whatever
        // can be had of a fragment.
        if (!t_.empty()) error(t_[0].range.begin, "a graph starts with graph or digraph");
        p_ = start;
        g_.body = {0, s_.size()};
        g_.range = g_.body;
        Range close;
        bool closed = false;
        readStmtList(-1, g_.top, &close, &closed);
        while (more()) {   // stray }s
            p_++;
            readStmtList(-1, g_.top, &close, &closed);
        }
        return;
    }
    if (p_ > start) error(t_[start].range.begin, "unexpected text before the graph");
    g_.hasHeader = true;
    g_.header.begin = t_[p_].range.begin;
    g_.range.begin = g_.header.begin;
    if (atKeyword("strict")) {
        g_.strict = true;
        p_++;
    }
    if (atKeyword("graph") || atKeyword("digraph")) {
        g_.directed = atKeyword("digraph");
        p_++;
    } else {
        error(here(), "expected graph or digraph after strict");
    }
    g_.header.end = lastEnd();
    if (atId()) {
        g_.name = readId();
        g_.header.end = g_.name.range.end;
    }
    if (!at(K::LBrace)) {
        error(here(), "expected { after the graph's name");
        g_.body = {lastEnd(), s_.size()};
    } else {
        g_.open = t_[p_].range;
        g_.body.begin = g_.open.end;
        p_++;
    }
    Range close;
    bool closed = false;
    readStmtList(-1, g_.top, &close, &closed);
    g_.closed = closed;
    if (closed) {
        g_.close = close;
        g_.body.end = close.begin;
        g_.range.end = close.end;
    } else {
        g_.body.end = s_.size();
        g_.range.end = s_.size();
        error(g_.open.empty() ? g_.header.begin : g_.open.begin, "the graph's } is missing");
    }
    // Another graph may follow (dot draws each); anything else is a mistake.
    if (more() && !atKeyword("strict") && !atKeyword("graph") && !atKeyword("digraph"))
        error(t_[p_].range.begin, "unexpected text after the graph");
}

// ------------------------------------------------------- the derived model
class Builder {
public:
    explicit Builder(Graph &g) : g_(g) {}
    void run() {
        walkBody(g_.top);
    }

private:
    Graph &g_;

    void mention(const NodeRef &r, int stmt, bool decl) {
        if (!r.id.present()) return;
        auto it = g_.nodeByName_.find(r.id.text);
        int k;
        if (it == g_.nodeByName_.end()) {
            k = (int)g_.nodes.size();
            Graph::Node n;
            n.name = r.id.text;
            g_.nodes.push_back(n);
            g_.nodeByName_[r.id.text] = k;
        } else {
            k = it->second;
        }
        g_.nodes[k].uses.push_back(r.id.range);
        if (decl) g_.nodes[k].decls.push_back(stmt);
    }

    void walkBody(const std::vector<int> &stmts) {
        for (int i : stmts) walkStmt(i);
    }

    void walkSubgraph(int sg) {
        if (sg < 0) return;
        // Copied: walking may not move the vector, but stay safe.
        const std::vector<int> stmts = g_.subgraphs[sg].stmts;
        walkBody(stmts);
    }

    // The nodes of an operand: the node, or every node a subgraph names,
    // each once, in the order they are first named (a subgraph named again
    // without a body: every earlier one of that name).
    void nodesOf(const Stmt::Operand &o, std::vector<std::pair<std::string, Range>> &out) {
        if (o.subgraph < 0) {
            if (o.node.id.present()) out.push_back({o.node.id.text, o.node.id.range});
            return;
        }
        std::set<std::string> seen;
        const Subgraph &sg = g_.subgraphs[o.subgraph];
        if (sg.hasBody) {
            collect(o.subgraph, seen, out);
        } else if (sg.name.present()) {
            for (int k = 0; k < o.subgraph; k++)
                if (g_.subgraphs[k].hasBody && g_.subgraphs[k].name.present() &&
                    g_.subgraphs[k].name.text == sg.name.text)
                    collect(k, seen, out);
        }
    }

    void collect(int sg, std::set<std::string> &seen, std::vector<std::pair<std::string, Range>> &out,
                 int depth = 0) {
        if (depth > 256) return;
        for (int si : g_.subgraphs[sg].stmts) {
            const Stmt &st = g_.stmts[si];
            auto add = [&](const NodeRef &r) {
                if (r.id.present() && seen.insert(r.id.text).second) out.push_back({r.id.text, r.id.range});
            };
            if (st.kind == Stmt::Kind::Node) add(st.node);
            else if (st.kind == Stmt::Kind::Subgraph && st.subgraph >= 0) collect(st.subgraph, seen, out, depth + 1);
            else if (st.kind == Stmt::Kind::Edge)
                for (const Stmt::Operand &o : st.operands) {
                    if (o.subgraph < 0) add(o.node);
                    else if (g_.subgraphs[o.subgraph].hasBody) collect(o.subgraph, seen, out, depth + 1);
                }
        }
    }

    void walkStmt(int si) {
        const Stmt st = g_.stmts[si];   // a copy: the vector does not change, but nodes do
        switch (st.kind) {
        case Stmt::Kind::Node: mention(st.node, si, true); break;
        case Stmt::Kind::Subgraph: walkSubgraph(st.subgraph); break;
        case Stmt::Kind::Edge: {
            for (const Stmt::Operand &o : st.operands) {
                if (o.subgraph < 0) mention(o.node, si, false);
                else walkSubgraph(o.subgraph);
            }
            for (size_t k = 0; k + 1 < st.operands.size() && k < st.ops.size(); k++) {
                std::vector<std::pair<std::string, Range>> tails, heads;
                nodesOf(st.operands[k], tails);
                nodesOf(st.operands[k + 1], heads);
                for (const auto &t : tails)
                    for (const auto &h : heads) {
                        Graph::Edge e;
                        e.tail = t.first;
                        e.head = h.first;
                        e.tailId = t.second;
                        e.headId = h.second;
                        e.stmt = si;
                        e.op = (int)k;
                        e.range = {st.operands[k].range.begin, st.operands[k + 1].range.end};
                        g_.edges.push_back(e);
                    }
            }
            break;
        }
        default: break;
        }
    }
};

}  // namespace

bool Subgraph::isCluster() const {
    if (!name.present() || name.text.size() < 7) return false;
    return lower(name.text.substr(0, 7)) == "cluster";
}

void lineColumn(const std::string &src, size_t byte, int *line, int *column) {
    int l = 1, c = 1;
    byte = std::min(byte, src.size());
    for (size_t i = 0; i < byte; i++) {
        const unsigned char ch = (unsigned char)src[i];
        if (ch == '\n') {
            l++;
            c = 1;
        } else if ((ch & 0xC0) != 0x80) {
            c++;
        }
    }
    *line = l;
    *column = c;
}

Graph parse(const std::string &src) {
    Graph g;
    Lexed lx = lex(src);
    g.comments = std::move(lx.comments);
    Parser(src, lx.tokens, g).run();
    for (const Error &e : lx.errors) g.errors.push_back(e);
    std::stable_sort(g.errors.begin(), g.errors.end(),
                     [](const Error &a, const Error &b) { return a.offset < b.offset; });
    // Lines and columns in one pass over the source.
    int line = 1, col = 1;
    size_t at = 0;
    for (Error &e : g.errors) {
        const size_t to = std::min(e.offset, src.size());
        for (; at < to; at++) {
            const unsigned char ch = (unsigned char)src[at];
            if (ch == '\n') { line++; col = 1; }
            else if ((ch & 0xC0) != 0x80) col++;
        }
        e.line = line;
        e.column = col;
    }
    Builder(g).run();
    return g;
}

// ---------------------------------------------------------------- lookups
int Graph::nodeIndex(const std::string &nodeName) const {
    auto it = nodeByName_.find(nodeName);
    return it == nodeByName_.end() ? -1 : it->second;
}

int Graph::subgraphIndex(const std::string &subName) const {
    for (size_t i = 0; i < subgraphs.size(); i++)
        if (subgraphs[i].name.present() && subgraphs[i].name.text == subName) return (int)i;
    return -1;
}

int Graph::stmtAt(size_t offset) const {
    int best = -1;
    for (size_t i = 0; i < stmts.size(); i++) {
        const Range f = stmts[i].full;
        if (f.begin > offset) break;   // they are in the order they start
        if (f.touches(offset)) best = (int)i;
    }
    return best;
}

int Graph::bodyOf(const Target &t) const {
    if (t.kind == Target::Kind::Cluster) return subgraphIndex(t.name);
    return -1;
}

Target Graph::targetAt(size_t offset) const {
    Target t;
    // An ID naming a node.
    for (const Node &n : nodes)
        for (const Range &r : n.uses)
            if (r.touches(offset)) {
                t.kind = Target::Kind::Node;
                t.name = n.name;
                return t;
            }
    // A subgraph's name, keyword or braces.
    for (const Subgraph &sg : subgraphs) {
        if (!sg.name.present()) continue;
        if (sg.keyword.touches(offset) || sg.name.range.touches(offset) ||
            (!sg.open.empty() && sg.open.touches(offset)) || (sg.closed && sg.close.touches(offset))) {
            t.kind = Target::Kind::Cluster;
            t.name = sg.name.text;
            return t;
        }
    }
    for (int si = stmtAt(offset); si >= 0;) {
        const Stmt &st = stmts[si];
        switch (st.kind) {
        case Stmt::Kind::Edge: {
            int op = -1;
            for (size_t k = 0; k < st.ops.size(); k++)
                if (st.ops[k].touches(offset)) op = (int)k;
            int first = -1;
            for (size_t e = 0; e < edges.size(); e++)
                if (edges[e].stmt == si && (op < 0 || edges[e].op == op)) {
                    first = (int)e;
                    break;
                }
            if (first >= 0) {
                t.kind = Target::Kind::Edge;
                t.edge = first;
                return t;
            }
            return t;
        }
        case Stmt::Kind::Node:
            if (st.node.id.present()) {
                t.kind = Target::Kind::Node;
                t.name = st.node.id.text;
            }
            return t;
        case Stmt::Kind::Subgraph: {
            const Subgraph &sg = subgraphs[st.subgraph];
            if (sg.name.present()) {
                t.kind = Target::Kind::Cluster;
                t.name = sg.name.text;
            }
            return t;
        }
        case Stmt::Kind::Assign:
        case Stmt::Kind::Attr:
            if (st.kind == Stmt::Kind::Attr && st.target != Stmt::Target::Graph) return t;
            if (st.parent < 0) {
                t.kind = Target::Kind::Graph;
                t.name = name.text;
                return t;
            }
            if (subgraphs[st.parent].name.present()) {
                t.kind = Target::Kind::Cluster;
                t.name = subgraphs[st.parent].name.text;
                return t;
            }
            // In an anonymous subgraph: whatever holds it.
            si = subgraphs[st.parent].stmt;
            continue;
        }
        break;
    }
    if (hasHeader && header.touches(offset)) {
        t.kind = Target::Kind::Graph;
        t.name = name.text;
    }
    return t;
}

Range Graph::selectionFor(const Target &t) const {
    switch (t.kind) {
    case Target::Kind::Node: {
        const int k = nodeIndex(t.name);
        if (k < 0) return {};
        const Node &n = nodes[k];
        if (!n.decls.empty()) return stmts[n.decls[0]].node.id.range;
        return n.uses.empty() ? Range() : n.uses[0];
    }
    case Target::Kind::Edge:
        return t.edge >= 0 && t.edge < (int)edges.size() ? edges[t.edge].range : Range();
    case Target::Kind::Cluster: {
        const int k = subgraphIndex(t.name);
        if (k < 0) return {};
        const Subgraph &sg = subgraphs[k];
        if (sg.name.present()) return sg.name.range;
        return sg.keyword.empty() ? sg.open : sg.keyword;
    }
    case Target::Kind::Graph:
        return name.present() ? name.range : header;
    default: return {};
    }
}

int Graph::stmtFor(const Target &t) const {
    switch (t.kind) {
    case Target::Kind::Node: {
        const int k = nodeIndex(t.name);
        if (k < 0) return -1;
        if (!nodes[k].decls.empty()) return nodes[k].decls[0];
        return nodes[k].uses.empty() ? -1 : stmtAt(nodes[k].uses[0].begin);
    }
    case Target::Kind::Edge:
        return t.edge >= 0 && t.edge < (int)edges.size() ? edges[t.edge].stmt : -1;
    case Target::Kind::Cluster: {
        const int k = subgraphIndex(t.name);
        return k < 0 ? -1 : subgraphs[k].stmt;
    }
    default: return -1;
    }
}

Id Graph::attribute(const Target &t, const std::string &attr) const {
    Id found;
    auto scanLists = [&](const std::vector<AttrList> &lists) {
        for (const AttrList &l : lists)
            for (const Attr &a : l.attrs)
                if (a.name.text == attr && a.value.present()) found = a.value;
    };
    auto scanBody = [&](const std::vector<int> &bodyStmts) {
        for (int si : bodyStmts) {
            const Stmt &st = stmts[si];
            if (st.kind == Stmt::Kind::Assign && st.assign.name.text == attr && st.assign.value.present())
                found = st.assign.value;
            else if (st.kind == Stmt::Kind::Attr && st.target == Stmt::Target::Graph)
                scanLists(st.lists);
        }
    };
    switch (t.kind) {
    case Target::Kind::Node: {
        const int k = nodeIndex(t.name);
        if (k >= 0)
            for (int si : nodes[k].decls) scanLists(stmts[si].lists);
        break;
    }
    case Target::Kind::Edge:
        if (t.edge >= 0 && t.edge < (int)edges.size()) scanLists(stmts[edges[t.edge].stmt].lists);
        break;
    case Target::Kind::Cluster:
        for (const Subgraph &sg : subgraphs)
            if (sg.name.present() && sg.name.text == t.name) scanBody(sg.stmts);
        break;
    case Target::Kind::Graph: scanBody(top); break;
    default: break;
    }
    return found;
}

// ------------------------------------------------------------ the SVG
bool edgeTitleMatches(const std::string &title, const std::string &tail, const std::string &head,
                      bool directed) {
    const std::string op = directed ? "->" : "--";
    if (title.compare(0, tail.size(), tail) != 0) return false;
    size_t at = tail.size();
    if (title.compare(at, op.size(), op) != 0) {
        // tail:port->head
        if (at >= title.size() || title[at] != ':') return false;
        const size_t found = title.find(op, at);
        if (found == std::string::npos) return false;
        at = found;
    }
    at += op.size();
    if (title.compare(at, head.size(), head) != 0) return false;
    at += head.size();
    return at == title.size() || title[at] == ':';
}

std::vector<Target> match(const Graph &g, const std::vector<SvgItem> &items) {
    std::vector<Target> out(items.size());
    std::vector<bool> used(g.edges.size(), false);
    for (size_t i = 0; i < items.size(); i++) {
        const SvgItem &it = items[i];
        Target &t = out[i];
        if (it.kind == Target::Kind::Node) {
            if (g.nodeIndex(it.title) >= 0) {
                t.kind = Target::Kind::Node;
                t.name = it.title;
            }
        } else if (it.kind == Target::Kind::Cluster) {
            if (g.subgraphIndex(it.title) >= 0) {
                t.kind = Target::Kind::Cluster;
                t.name = it.title;
            }
        } else if (it.kind == Target::Kind::Edge) {
            // Its number, when its title fits; else an exact title first (a
            // name holding ':' or the op), then one with ports.
            const int n = it.number - 1;
            if (n >= 0 && n < (int)g.edges.size() && !used[n] &&
                (it.title == g.edges[n].tail + (g.directed ? "->" : "--") + g.edges[n].head ||
                 edgeTitleMatches(it.title, g.edges[n].tail, g.edges[n].head, g.directed))) {
                used[n] = true;
                t.kind = Target::Kind::Edge;
                t.edge = n;
            }
            for (int pass = 0; pass < 2 && t.kind == Target::Kind::None; pass++)
                for (size_t e = 0; e < g.edges.size(); e++) {
                    if (used[e]) continue;
                    const Graph::Edge &ed = g.edges[e];
                    const bool ok = pass == 0
                        ? it.title == ed.tail + (g.directed ? "->" : "--") + ed.head
                        : edgeTitleMatches(it.title, ed.tail, ed.head, g.directed);
                    if (!ok) continue;
                    used[e] = true;
                    t.kind = Target::Kind::Edge;
                    t.edge = (int)e;
                    break;
                }
        }
    }
    return out;
}

// ------------------------------------------------------ IDs and labels
bool isBareId(const std::string &s) {
    if (s.empty()) return false;
    const unsigned char c0 = (unsigned char)s[0];
    if (isNameStart(c0)) {
        for (unsigned char c : s)
            if (!isNameChar(c)) return false;
        return !isKeyword(s);
    }
    // A numeral: -?(.[0-9]+ | [0-9]+(.[0-9]*)?)
    size_t i = 0;
    if (s[i] == '-') i++;
    bool digits = false;
    while (i < s.size() && isDigit((unsigned char)s[i])) { i++; digits = true; }
    if (i < s.size() && s[i] == '.') {
        i++;
        while (i < s.size() && isDigit((unsigned char)s[i])) { i++; digits = true; }
    }
    return digits && i == s.size();
}

std::string formatId(const std::string &value) {
    if (isBareId(value)) return value;
    std::string out = "\"";
    for (size_t i = 0; i < value.size(); i++) {
        const char c = value[i];
        if (c == '"') out += "\\\"";
        else if (c == '\\' && i + 1 == value.size()) out += "\\\\";   // never escape the closing quote
        else out += c;
    }
    out += '"';
    return out;
}

std::string labelText(const Id &label) {
    if (label.kind == Id::Kind::Html) return label.text;
    std::string out;
    const std::string &s = label.text;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '\\' && i + 1 < s.size()) {
            const char n = s[i + 1];
            if (n == 'n' || n == 'l' || n == 'r') { out += '\n'; i++; continue; }
            if (n == '\\') { out += '\\'; i++; continue; }
        }
        out += s[i];
    }
    return out;
}

std::string labelSource(const std::string &text) {
    std::string out = "\"";
    for (size_t i = 0; i < text.size(); i++) {
        const char c = text[i];
        if (c == '\\') out += "\\\\";
        else if (c == '"') out += "\\\"";
        else if (c == '\r') {
            if (i + 1 < text.size() && text[i + 1] == '\n') i++;
            out += "\\n";
        } else if (c == '\n') out += "\\n";
        else out += c;
    }
    out += '"';
    return out;
}

size_t utf16Offset(const std::string &src, size_t byte) {
    size_t units = 0;
    byte = std::min(byte, src.size());
    for (size_t i = 0; i < byte;) {
        const unsigned char c = (unsigned char)src[i];
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        if (i + len > byte) break;   // inside a character: count from its start
        units += len == 4 ? 2 : 1;
        i += len;
    }
    return units;
}

size_t byteOffset(const std::string &src, size_t utf16) {
    size_t units = 0, i = 0;
    while (i < src.size() && units < utf16) {
        const unsigned char c = (unsigned char)src[i];
        size_t len = c < 0x80 ? 1 : (c >> 5) == 6 ? 2 : (c >> 4) == 14 ? 3 : (c >> 3) == 30 ? 4 : 1;
        if (i + len > src.size()) len = src.size() - i;
        units += len == 4 ? 2 : 1;
        i += len;
    }
    return i;
}

}  // namespace Dot
