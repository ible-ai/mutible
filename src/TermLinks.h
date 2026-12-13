// TermLinks.h — pure C++. Finds what is clickable in a line of terminal
// output: URLs, and file references such as `src/foo.cpp:42:7` from a
// compiler, `File "app.py", line 12` from Python, or `foo.ts(42,7)` from
// TypeScript and MSVC. The editor's Ctrl+click (⌘-click on the Mac) on a
// web address in the text (urlAt) reads the same URLs.
//
// It only reads text. Whether a path names a real file depends on where the
// shell was, so each port resolves a FileLink against the shell's directory
// and the project root and drops the ones that do not exist.
#pragma once
#include <cstddef>
#include <functional>
#include <string>
#include <vector>

namespace TermLinks {

struct Link {
    enum Kind { Url, File } kind;
    size_t start, length;   // the clickable span, in bytes of the line
    std::string target;     // the URL, or the path as written
    int line = 0;           // 1-based, 0 when the reference has none
    int column = 0;         // 1-based, 0 when the reference has none
};

// Every link in `line` (UTF-8, no newline), left to right, not overlapping.
std::vector<Link> find(const std::string& line);

// The link covering byte `offset` of `line`, if any.
const Link* at(const std::vector<Link>& links, size_t offset);

// The web address under byte `offset` of a line of an editor's text, which
// Ctrl+click (⌘-click on the Mac) opens in the browser pane: a Url link of
// find(), never a file reference, so a word that looks like a path in a
// source file stays a word. True with the link in `out` (its start and
// length in bytes of `line`); false, `out` untouched, when no URL covers
// the offset.
//
// A URL holds no space or tab, so only the run of other characters around
// the offset is read, and only up to kUrlReach bytes either side: a run
// longer than that (a minified file, base64) has no URL found in it, and a
// line of megabytes costs no more than a short one. `line` may be a piece
// of the line rather than the whole of it, as long as it reaches the line's
// start (or holds more than kUrlReach bytes before the offset) and its end
// (or more than kUrlReach bytes after).
constexpr size_t kUrlReach = 8192;
bool urlAt(const std::string& line, size_t offset, Link& out);

// The same over a whole text in UTF-16, for a port whose text view counts
// those units (the Mac): `length` units, which `read` copies out
// (out[0, n) from `start`), and an offset into them; `out`'s start and
// length are units of the text too, never half a surrogate pair. One read of
// at most kUrlReach + 1 units either side of the offset is made, however
// long the text or its line. A line ends at \n, \r, U+2028 and U+2029, where
// a text view breaks it.
using Utf16Reader = std::function<void(size_t start, size_t n, char16_t* out)>;
bool urlAt(size_t length, const Utf16Reader& read, size_t offset, Link& out);

// What an OSC 8 hyperlink's address opens (TerminalScreen keeps the
// address): an http or https address is a Url with the address as its
// target; a file address on this computer (no host, "localhost", or
// `localHost`, the name gethostname gives, compared without case and with
// or without ".local") is a File with the path percent-decoded. Anything
// else, a file on another host included, gives false.
bool hyperlink(const std::string& uri, const std::string& localHost, Link& out);

// The address to load for a web address from the terminal. A server that
// listens on every interface prints 0.0.0.0 or [::] (Python's http.server
// does), which a browser will not load, so those become localhost, as VS
// Code does; anything else is returned as it is.
std::string browserAddress(const std::string& url);

// What shows beside the pointer resting on a link, since a plain click
// selects text as in every terminal: "⌘-click to open" on the Mac, "Ctrl+click
// to open" elsewhere (the GTK port's spelling of its keys), with an OSC 8
// hyperlink's address on a second line, its text being free to say anything
// (`address` "" for a link read from the text).
std::string restHint(bool mac, const std::string& address);

}  // namespace TermLinks
