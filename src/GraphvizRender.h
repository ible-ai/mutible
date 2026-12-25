// GraphvizRender.h — pure C++, no I/O. The decisions behind drawing a DOT
// graph (a .dot or .gv file's page, a ```dot block in Markdown): which
// drawer, its command line, what of its complaint to show, the pinned
// WebAssembly Graphviz the app downloads on request, a picture's cache key,
// and the SVG made to sit on the editor's theme.
//
// mutible draws no graph itself and bundles no Graphviz (it has no
// third-party code at all): a graph is drawn by the user's own `dot` when it
// is installed (Homebrew's graphviz), else by one pinned build of Graphviz
// compiled to WebAssembly (the @viz-js/viz package's viz-global.js) that the
// user downloads from the page, checked against kVizJsSha256 as mermaid.js
// and tectonic are, and run in a web view that loads nothing else
// (GraphvizRender.mm, macOS; the other ports show the source).
#pragma once
#include "MarkdownParser.h"
#include <string>
#include <vector>

namespace Graphviz {

// Bumped whenever what is drawn changes: it is in every cache key.
extern const int kVersion;

// What drew a picture, which its key holds.
extern const char *const kDrawerDot;     // "dot"
extern const char *const kDrawerVizJs;   // "viz.js <kVizJsVersion>"

// The pinned download: @viz-js/viz's dist/viz-global.js (Graphviz
// kVizGraphvizVersion in WebAssembly, inside the script), from jsDelivr's
// mirror of the npm package, and the SHA-256 the file must have. Checked
// on 2026-12-24 against the npm registry's tarball, whose own sha512
// integrity matched the registry's record, and against jsDelivr's copy.
extern const char *const kVizJsVersion;
extern const char *const kVizGraphvizVersion;
extern const char *const kVizJsUrl;
extern const char *const kVizJsSha256;
extern const long kVizJsBytes;

// The settings' graphviz.engine: which drawer may be used. Auto prefers dot
// and falls back on viz.js.
enum class Engine { Auto, Dot, Wasm };
// The drawer to use now, given which there are: kDrawerDot, kDrawerVizJs,
// or "" for none.
std::string drawer(Engine engine, bool haveDot, bool haveVizJs);

// The layout engine the graph asks for: its layout attribute when that
// names one of Graphviz's (dot, neato, fdp, sfdp, circo, twopi, osage,
// patchwork), else "dot". dot reads the attribute itself; it is passed to
// both drawers anyway (dot's -K, viz.js's engine), so they always agree.
std::string layoutEngine(const std::string &source);
// dot's arguments after the program: the graph on stdin, SVG on stdout,
// and -K<engine> for an engine other than dot.
std::vector<std::string> dotArguments(const std::string &engine = "dot");
// The seconds a dot run may take before it is stopped (a graph that lays
// out forever must not hold up the next).
extern const int kDotSeconds;

// The body of the async function the web view runs for one graph, given
// `source` (and `engine`, layoutEngine's): it makes viz.js's instance once, renders
// SVG, and returns {ok, svg, errors}, errors one line each ("Error: ...",
// "Warning: ...").
std::string vizScript();

// A cache key (hex) for a graph's picture: kVersion, the drawer, the
// theme's foreground when the picture was made for one ("" for the raw
// SVG), and the source.
std::string key(const std::string &source, const std::string &drawer, const std::string &theme = "");

// What a drawer's complaint says, made short: the line it names (0 when
// none) and the message ("syntax error near 'x'"). From dot's stderr
// ("Error: <stdin>: syntax error in line 3 near 'x'") or viz.js's lines.
// Warnings count only when nothing else is said.
struct Problem {
    int line = 0;
    std::string message;
};
Problem problemFrom(const std::string &text);

// The <svg> element of a drawer's output, without the XML declaration,
// DOCTYPE and comments before it; "" when there is none.
std::string svgElement(const std::string &svg);

// The width and height of an SVG's viewBox (0 when it has none).
void viewBoxSize(const std::string &svg, double *width, double *height);

// The SVG for a page of the editor's theme. The white sheet Graphviz lays
// under a graph that sets no bgcolor goes (the page's own background shows).
// On a dark theme (`foreground` given, a color such as "#CCCCCC") what
// Graphviz drew in its default black is drawn in the foreground instead:
// strokes and fills of "black", and text with no color of its own, except
// text on a node or cluster that is filled (with a color other than black),
// whose black stays readable on its fill. Colors the graph sets are kept.
std::string themed(const std::string &svg, const std::string &foreground);

// ```dot and ```graphviz blocks of a Markdown page (```gv too), as
// MermaidDiagram::blocks finds ```mermaid ones.
bool isGraphvizRun(const MdRun &r);
struct Block {
    size_t first = 0, end = 0;   // runs [first, end)
    std::string source;
    int line = -1;
};
std::vector<Block> blocks(const std::vector<MdRun> &runs);

}  // namespace Graphviz
