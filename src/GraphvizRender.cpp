// GraphvizRender.cpp — see GraphvizRender.h.
#include "GraphvizRender.h"
#include "DotGraph.h"
#include "IdeLink.h"   // sha1, toHex
#include <cctype>
#include <cstdlib>

namespace Graphviz {

const int kVersion = 2;   // 2: the layout attribute picks the engine for viz.js too
const int kDotSeconds = 20;

const char *const kDrawerDot = "dot";
const char *const kDrawerVizJs = "viz.js 3.32.0";
const char *const kVizJsVersion = "3.32.0";
const char *const kVizGraphvizVersion = "16.1.3";
const char *const kVizJsUrl = "https://cdn.jsdelivr.net/npm/@viz-js/viz@3.32.0/dist/viz-global.js";
const char *const kVizJsSha256 = "b38fbaae1712eb5bf52e3e34da8f85d0b8cedff55f81bd4e2905f8e1ec77eb96";
const long kVizJsBytes = 1333823;

std::string drawer(Engine engine, bool haveDot, bool haveVizJs) {
    switch (engine) {
    case Engine::Dot: return haveDot ? kDrawerDot : "";
    case Engine::Wasm: return haveVizJs ? kDrawerVizJs : "";
    default: return haveDot ? kDrawerDot : haveVizJs ? kDrawerVizJs : "";
    }
}

std::string layoutEngine(const std::string &source) {
    Dot::Target g;
    g.kind = Dot::Target::Kind::Graph;
    std::string e = Dot::parse(source).attribute(g, "layout").text;
    for (char &c : e) c = (char)std::tolower((unsigned char)c);
    for (const char *known : {"dot", "neato", "fdp", "sfdp", "circo", "twopi", "osage", "patchwork"})
        if (e == known) return e;
    return "dot";
}

std::vector<std::string> dotArguments(const std::string &engine) {
    if (engine.empty() || engine == "dot") return {"-Tsvg"};
    return {"-Tsvg", "-K" + engine};
}

std::string vizScript() {
    return
        "if (!globalThis.__mutibleViz) globalThis.__mutibleViz = await Viz.instance();\n"
        "const r = globalThis.__mutibleViz.render(source, {format: 'svg', engine: engine || 'dot'});\n"
        "const errors = (r.errors || []).map(e => (e.level === 'warning' ? 'Warning: ' : 'Error: ')"
        " + String(e.message || '').trim()).join('\\n');\n"
        "return {ok: r.status === 'success', svg: r.status === 'success' ? String(r.output) : '',"
        " errors: errors};\n";
}

std::string key(const std::string &source, const std::string &drawerName, const std::string &theme) {
    return IdeLink::toHex(IdeLink::sha1(std::to_string(kVersion) + "\n" + drawerName + "\n" + theme +
                                        "\n" + source));
}

static std::string trimmed(const std::string &s) {
    size_t a = s.find_first_not_of(" \t\r\n");
    if (a == std::string::npos) return "";
    size_t b = s.find_last_not_of(" \t\r\n");
    return s.substr(a, b - a + 1);
}

Problem problemFrom(const std::string &text) {
    Problem p;
    std::string firstError, firstOther;
    size_t at = 0;
    while (at <= text.size()) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        const std::string line = trimmed(text.substr(at, nl - at));
        at = nl + 1;
        if (line.empty()) continue;
        if (line.compare(0, 6, "Error:") == 0) {
            if (firstError.empty()) firstError = trimmed(line.substr(6));
        } else if (firstOther.empty() && line.compare(0, 8, "Warning:") != 0) {
            firstOther = line;
        }
        if (firstOther.empty() && line.compare(0, 8, "Warning:") == 0 && firstError.empty())
            firstOther = trimmed(line.substr(8));
    }
    std::string m = !firstError.empty() ? firstError : firstOther;
    // "<stdin>: syntax error in line 3 near 'x'"
    if (m.compare(0, 9, "<stdin>: ") == 0) m = m.substr(9);
    const size_t in = m.find(" in line ");
    if (in != std::string::npos) {
        size_t d = in + 9, e = d;
        while (e < m.size() && std::isdigit((unsigned char)m[e])) e++;
        if (e > d) {
            p.line = std::atoi(m.substr(d, e - d).c_str());
            m = m.substr(0, in) + m.substr(e);
        }
    }
    p.message = trimmed(m);
    return p;
}

std::string svgElement(const std::string &svg) {
    const size_t a = svg.find("<svg");
    if (a == std::string::npos) return "";
    const size_t b = svg.rfind("</svg>");
    if (b == std::string::npos || b < a) return svg.substr(a);
    return svg.substr(a, b + 6 - a);
}

static double numberAt(const std::string &s, size_t &i) {
    while (i < s.size() && (s[i] == ' ' || s[i] == ',' || s[i] == '\t' || s[i] == '\n')) i++;
    const char *b = s.c_str() + i;
    char *e = nullptr;
    const double v = std::strtod(b, &e);
    i += (size_t)(e - b);
    return v;
}

void viewBoxSize(const std::string &svg, double *width, double *height) {
    *width = *height = 0;
    const size_t open = svg.find("<svg");
    if (open == std::string::npos) return;
    const size_t close = svg.find('>', open);
    const size_t vb = svg.find("viewBox=\"", open);
    if (vb == std::string::npos || (close != std::string::npos && vb > close)) return;
    size_t i = vb + 9;
    numberAt(svg, i);
    numberAt(svg, i);
    *width = numberAt(svg, i);
    *height = numberAt(svg, i);
}

namespace {

// The value of attribute `name` in a start tag's text, and where it is.
bool attrOf(const std::string &tag, const std::string &name, std::string *value, size_t *vb, size_t *ve) {
    size_t from = 0;
    for (;;) {
        const size_t at = tag.find(name + "=\"", from);
        if (at == std::string::npos) return false;
        if (at > 0 && !std::isspace((unsigned char)tag[at - 1])) {
            from = at + 1;
            continue;
        }
        const size_t b = at + name.size() + 2;
        const size_t e = tag.find('"', b);
        if (e == std::string::npos) return false;
        if (value) *value = tag.substr(b, e - b);
        if (vb) *vb = b;
        if (ve) *ve = e;
        return true;
    }
}

bool isBlack(const std::string &v) {
    std::string l;
    for (char c : v) l += (char)std::tolower((unsigned char)c);
    return l == "black" || l == "#000000" || l == "#000";
}

bool paints(const std::string &fill) {
    std::string l;
    for (char c : fill) l += (char)std::tolower((unsigned char)c);
    return !l.empty() && l != "none" && l != "transparent" && !isBlack(l);
}

}  // namespace

std::string themed(const std::string &svgIn, const std::string &foreground) {
    const std::string svg = svgElement(svgIn);
    std::string out;
    out.reserve(svg.size() + svg.size() / 8);
    const bool dark = !foreground.empty();
    struct Group { std::string cls; bool filled = false; };
    std::vector<Group> groups;
    bool sheetSeen = false;
    size_t at = 0;
    while (at < svg.size()) {
        const size_t lt = svg.find('<', at);
        if (lt == std::string::npos) {
            out.append(svg, at, std::string::npos);
            break;
        }
        out.append(svg, at, lt - at);
        // Comments and the like pass as they are.
        if (svg.compare(lt, 4, "<!--") == 0) {
            size_t e = svg.find("-->", lt);
            e = e == std::string::npos ? svg.size() : e + 3;
            out.append(svg, lt, e - lt);
            at = e;
            continue;
        }
        size_t gt = svg.find('>', lt);
        if (gt == std::string::npos) gt = svg.size() - 1;
        std::string tag = svg.substr(lt, gt + 1 - lt);
        at = gt + 1;
        if (tag.compare(0, 2, "</") == 0) {
            if (tag.compare(0, 4, "</g>") == 0 && !groups.empty()) groups.pop_back();
            out += tag;
            continue;
        }
        size_t ne = 1;
        while (ne < tag.size() && !std::isspace((unsigned char)tag[ne]) && tag[ne] != '>' && tag[ne] != '/') ne++;
        const std::string name = tag.substr(1, ne - 1);
        const bool selfClosing = tag.size() >= 2 && tag[tag.size() - 2] == '/';
        if (name == "g") {
            Group g;
            std::string cls;
            if (attrOf(tag, "class", &cls, nullptr, nullptr)) {
                const size_t sp = cls.find(' ');
                g.cls = sp == std::string::npos ? cls : cls.substr(0, sp);
            }
            if (!selfClosing) groups.push_back(g);
            out += tag;
            continue;
        }
        const bool shape = name == "polygon" || name == "ellipse" || name == "path" || name == "polyline" ||
                           name == "rect" || name == "circle";
        // The white sheet under the whole graph: the graph group's first
        // polygon, filled white, with no stroke.
        if (shape && !sheetSeen && !groups.empty() && groups.back().cls == "graph" && name == "polygon") {
            sheetSeen = true;
            std::string fill, stroke;
            size_t vb = 0, ve = 0;
            if (attrOf(tag, "fill", &fill, &vb, &ve) && (fill == "white" || fill == "#ffffff") &&
                attrOf(tag, "stroke", &stroke, nullptr, nullptr) && stroke == "none") {
                tag.replace(vb, ve - vb, "none");
            }
            out += tag;
            continue;
        }
        if (shape && !groups.empty() && (groups.back().cls == "node" || groups.back().cls == "cluster")) {
            std::string fill;
            if (attrOf(tag, "fill", &fill, nullptr, nullptr) && paints(fill)) groups.back().filled = true;
        }
        if (dark) {
            for (const char *attr : {"stroke", "fill"}) {
                std::string v;
                size_t vb = 0, ve = 0;
                if (attrOf(tag, attr, &v, &vb, &ve) && isBlack(v)) tag.replace(vb, ve - vb, foreground);
            }
            if (name == "text" && !attrOf(tag, "fill", nullptr, nullptr, nullptr)) {
                bool onFill = false;
                for (const Group &g : groups)
                    if ((g.cls == "node" || g.cls == "cluster") && g.filled) onFill = true;
                if (!onFill) tag.insert(ne, " fill=\"" + foreground + "\"");
            }
        }
        out += tag;
    }
    return out;
}

bool isGraphvizRun(const MdRun &r) {
    if (!r.codeBlock) return false;
    std::string l;
    for (char c : r.lang) l += (char)std::tolower((unsigned char)c);
    return l == "dot" || l == "graphviz" || l == "gv";
}

std::vector<Block> blocks(const std::vector<MdRun> &runs) {
    std::vector<Block> out;
    for (size_t i = 0; i < runs.size();) {
        if (!isGraphvizRun(runs[i])) { i++; continue; }
        Block b;
        b.first = i;
        b.line = runs[i].line;
        while (i < runs.size() && isGraphvizRun(runs[i])) b.source += runs[i++].text;
        b.end = i;
        out.push_back(std::move(b));
    }
    return out;
}

}  // namespace Graphviz
