// MarkdownHtml.h — pure C++. A Markdown file as a standalone HTML page, for
// File > Export as HTML… (VS Code has no built-in export; this is mutible's
// own). It is written from the parser's runs, the same ones the preview
// draws, so the page says what the preview says: headings carry GitHub's
// anchors (MarkdownParser::anchor, repeats numbered as GitHub numbers them),
// lists nest as they do in the preview, quotes and the code and lists inside
// them keep their places, tables are tables with their columns' alignment,
// GitHub's alerts are its markup (a div of class markdown-alert-note and the
// like, a title with a small SVG icon, colored by the stylesheet), front
// matter is a table of class front-matter,
// footnotes are a numbered list at the end with links both ways, task boxes
// are disabled checkboxes, a fenced block's language is its code element's
// class (language-python) and the rest of its info string (a notebook's
// "In [3]") a small line above it, and math is a picture of the formula
// typeset where the caller has one (MathPictures: the Mac's are tectonic's,
// the preview's own, as PNG data addresses), with its TeX as the picture's
// alt text and again, hidden, after it, so a copy of the page's text still
// has the TeX; a formula without a picture is its TeX between \( \) or \[ \],
// as a page that loads MathJax or KaTeX would want (none is loaded: the
// page fetches nothing). Pictures keep their addresses as written when those are
// relative, https or data:image; any other address shows the alt text.
// Links keep relative, #, http, https and mailto addresses; any other
// scheme (javascript: and the like) leaves the text without a link. The
// scheme is read as a browser reads it (leading and trailing controls and
// spaces stripped, tabs and line breaks removed anywhere, and again with
// character references decoded), so " java\tscript:" is javascript:. All
// text is escaped; the page carries a small stylesheet of its own that
// follows the reader's light or dark appearance.
#pragma once
#include <functional>
#include <string>
#include <utility>
#include <vector>

#include "MarkdownParser.h"

namespace MarkdownHtml {

// `text` with &, <, > and " escaped, for an element's text or an attribute.
std::string escape(const std::string& text);

// A formula typeset as a picture, for the page to show in its place. Sizes
// are in ems of the text around the formula, so a formula in a heading
// grows with it.
struct MathPicture {
    std::string src;     // a data:image address; any other keeps the TeX
    double width = 0;    // the picture's width, its side margins included
    double depth = 0;    // how far it reaches below the baseline
    double side = 0;     // the blank margin on each side, let overlap its neighbours
};

// The picture for a formula's TeX (`display` for $$...$$ and the like), or
// false to keep its TeX.
using MathPictures = std::function<bool(const std::string& tex, bool display, MathPicture& out)>;

// How a page's formulas were written: as pictures, or as their TeX.
struct MathCount {
    int pictures = 0;
    int tex = 0;
};

// The page for `runs` (MarkdownParser::parse's), titled `title`, each
// formula a picture where `math` gives one. `count`, when given, says how
// many were.
std::string render(const std::vector<MdRun>& runs, const std::string& title,
                   const MathPictures& math = nullptr, MathCount* count = nullptr);

// The same from Markdown source.
std::string page(const std::string& markdown, const std::string& title,
                 const MathPictures& math = nullptr, MathCount* count = nullptr);

// Every formula in `runs`, each (TeX, display) once, in order: what a
// page's MathPictures will be asked for.
std::vector<std::pair<std::string, bool>> formulas(const std::vector<MdRun>& runs);

// `v` with at most three decimals, '.' whatever the locale, no trailing
// zeros ("1.25", "-0.5", "3").
std::string decimal(double v);

// The title a page gets: the first level-one heading's text, else the
// first heading's, else `fallback` (the file's name).
std::string titleFor(const std::vector<MdRun>& runs, const std::string& fallback);

}  // namespace MarkdownHtml
