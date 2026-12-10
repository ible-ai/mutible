// LargeFile.h — pure C++, header only. When a file is too large for the
// editor's per-character features, with VS Code's numbers
// (src/vs/editor/common/model/textModel.ts):
//
//   - A text over 20 MB (20 * 1024 * 1024 UTF-16 units, as VS Code counts a
//     JavaScript string) or over 300,000 lines opens in large-file mode
//     (editor.large-file-optimizations, on by default, as VS Code's
//     editor.largeFileOptimizations): no syntax colors, folding or bracket
//     boxes, which VS Code also turns off there ("tokenization, wrapping,
//     folding, codelens, word highlighting and sticky scroll"), and no
//     language server (VS Code still syncs up to 50 MB, but its
//     servers get incremental changes; here each didChange is the whole
//     text). Word wrap is the one feature left as set: VS Code turns it off
//     for its own view's sake, while a TextKit view that does not wrap must
//     lay out all of the text to know its width (a 25 MB file took 5.5 s to
//     open that way, nine tenths of it in sizeToFit; 0.4 s wrapped).
//   - Past 50 MB no language server gets the document even with the mode
//     turned off: VS Code's _MODEL_SYNC_LIMIT, past which extensions never
//     see a model.
//   - Opening a file over 1 GB by hand asks first on the Mac (Open Anyway,
//     Cancel), VS Code's own limit (workbench.editorLargeFileConfirmation)
//     and Zed asks nothing at all. Below it large-file mode keeps a file
//     quick (an 82 MB log was on screen in 0.7 s, scrolled and searched
//     without a stall), so a question there only stood in the way; it
//     asked past 50 MB until 2026-11-16. Past 1 GB the read holds the main
//     thread for several seconds and takes at least the file's size in
//     memory (about six times it until 2026-11-19, when the Mac began
//     holding a large text once: PieceString.h), which is worth a
//     question. The GTK port keeps asking past 50 MB (below).
//   - Lines over 20,000 units are never lexed (kMaxTokenizationLineLength in
//     SyntaxHighlighter.h, VS Code's editor.maxTokenizationLineLength).
//
// The GTK port (linux/src/LargeFile.cpp) reads files as UTF-8 and its buffer
// counts characters, so the same tests come in UTF-8 below, with two things
// of its own:
//   - A file is refused past a size of the port's choosing (openingFor): its
//     windows share one process, and a GtkTextBuffer costs several times a
//     file's size. For the same reason it asks past 50 MB
//     (kAskBeforeOpeningBytes), where the Mac asks past 1 GB.
//   - A line over 10,000 characters is shown 10,000 characters at a time
//     (shownPart), VS Code's editor.stopRenderingLineAfter. GtkTextView lays
//     out a line as one Pango layout: a 5 MB minified line held the main loop
//     for seconds on open and on every keystroke, and past about 260,000
//     characters (2^31 Pango units of width) it is not even drawn right. The
//     rest of the line stays in the buffer, hidden, and the part shown
//     follows the caret.
#pragma once
#include <cstddef>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace LargeFile {

constexpr size_t kSizeThreshold = 20 * 1024 * 1024;     // UTF-16 units
constexpr size_t kLineCountThreshold = 300 * 1000;
constexpr size_t kSyncLimit = 50 * 1024 * 1024;         // UTF-16 units
constexpr uint64_t kAskBeforeOpeningBytes = 50ull * 1024 * 1024;         // the GTK port
constexpr uint64_t kAskBeforeOpeningBytesMac = 1024ull * 1024 * 1024;    // VS Code's 1 GB

// The lines of text[0, n), counted as LineIndex counts them (a line ends
// after '\n', a '\r' not before '\n', or U+2029; a text ending in a break
// has an empty last line), but no further than `stopAt` lines: the caller
// only wants to know whether there are more than a threshold.
inline size_t countLines(const char16_t* text, size_t n, size_t stopAt) {
    size_t lines = 1;
    for (size_t i = 0; i < n && lines <= stopAt; i++) {
        const char16_t c = text[i];
        if (c == u'\n' || c == 0x2029 || (c == u'\r' && (i + 1 >= n || text[i + 1] != u'\n')))
            lines++;
    }
    return lines;
}

// Whether a text of `length` UTF-16 units and `lines` lines is a large file
// (VS Code's _isTooLargeForTokenization).
inline bool isLarge(size_t length, size_t lines) {
    return length > kSizeThreshold || lines > kLineCountThreshold;
}

// Whether text[0, n) is a large file. Counts lines only when it could hold
// more than the threshold, and stops counting there.
inline bool isLargeText(const char16_t* text, size_t n) {
    if (n > kSizeThreshold) return true;
    if (n < kLineCountThreshold) return false;   // n units hold at most n + 1 lines
    return countLines(text, n, kLineCountThreshold) > kLineCountThreshold;
}

// What a file opened with `optimizations` (the setting) gets, and whether
// the user turned the features on for its tab (`forced`).
struct Mode {
    bool large = false;          // over the thresholds
    bool featuresOff = false;    // large, with the setting on, not forced
    bool languageServer = true;  // a server may have the document
};
inline Mode modeFor(size_t length, bool large, bool optimizations, bool forced) {
    Mode m;
    m.large = large;
    m.featuresOff = large && optimizations && !forced;
    m.languageServer = !m.featuresOff && length <= kSyncLimit;
    return m;
}

// ---- UTF-8 (the GTK port)

// UTF-16 units of the valid UTF-8 text[0, n): one a character, two for a
// character past U+FFFF (a four-byte sequence), as VS Code counts.
inline size_t utf16Length(const char* text, size_t n) {
    size_t units = 0;
    for (size_t i = 0; i < n; i++) {
        const unsigned char c = (unsigned char)text[i];
        if ((c & 0xC0) != 0x80) units += c >= 0xF0 ? 2 : 1;
    }
    return units;
}

// Whether a UTF-8 line break ends at text[i]: '\n', a '\r' not before '\n',
// or U+2029 (E2 80 A9, ending at its last byte). Returns the break's bytes,
// counted back from i, or 0.
inline size_t breakEndingAt(const char* text, size_t n, size_t i) {
    const unsigned char c = (unsigned char)text[i];
    if (c == '\n') return i > 0 && text[i - 1] == '\r' ? 2 : 1;
    if (c == '\r') return i + 1 < n && text[i + 1] == '\n' ? 0 : 1;
    if (c == 0xA9 && i >= 2 && (unsigned char)text[i - 1] == 0x80 &&
        (unsigned char)text[i - 2] == 0xE2)
        return 3;
    return 0;
}

// countLines over UTF-8, lines ending as breakEndingAt says.
inline size_t countLinesUtf8(const char* text, size_t n, size_t stopAt) {
    size_t lines = 1;
    for (size_t i = 0; i < n && lines <= stopAt; i++)
        if (breakEndingAt(text, n, i)) lines++;
    return lines;
}

// isLargeText over UTF-8. Lines are counted only when there could be more
// than the threshold of them (n bytes hold at most n + 1 lines).
inline bool isLargeUtf8(const char* text, size_t n) {
    if (n > kSizeThreshold && utf16Length(text, n) > kSizeThreshold) return true;
    if (n < kLineCountThreshold) return false;
    return countLinesUtf8(text, n, kLineCountThreshold) > kLineCountThreshold;
}

// Opening a file of `bytes` by hand: at once, after asking (over `askAbove`,
// the port's question), or not at all (over `maxBytes`, the port's limit).
enum class Opening { Open, Ask, TooLarge };
inline Opening openingFor(uint64_t bytes, uint64_t maxBytes,
                          uint64_t askAbove = kAskBeforeOpeningBytes) {
    if (bytes > maxBytes) return Opening::TooLarge;
    if (bytes > askAbove) return Opening::Ask;
    return Opening::Open;
}

// Where the piece of the UTF-8 text[0, n) that starts at `at` ends, when a
// big file is put in its buffer a piece at a time (the GTK port's
// Document::putPieces): about `piece` bytes, cut after the last '\n' in
// them, so "\r\n" is never parted (GTK takes a '\n' put in after a lone
// '\r' for a break of its own); with none in them, inside a long line, up
// to the line's end or `linePiece` bytes, whichever is first, at the start
// of a character and never between "\r\n". GTK joins a piece put in at a
// line's end to the text before it, copying all of it, so pieces of a long
// line are bigger. Always past `at` while at < n.
inline size_t pieceEnd(const char* text, size_t n, size_t at, size_t piece, size_t linePiece) {
    size_t end = at + piece < n ? at + piece : n;
    if (end >= n) return n;
    size_t cut = end;
    while (cut > at && text[cut - 1] != '\n') cut--;
    if (cut > at) return cut;
    const size_t far = at + linePiece < n ? at + linePiece : n;
    end = far;
    for (size_t i = at + piece; i < far; i++)
        if (text[i] == '\n') {
            end = i + 1;
            break;
        }
    auto parts = [&](size_t e) {   // a cut at e would part a character or "\r\n"
        return e < n && (((unsigned char)text[e] & 0xC0) == 0x80 ||
                         (text[e - 1] == '\r' && text[e] == '\n'));
    };
    while (end > at + 1 && parts(end)) end--;
    while (parts(end)) end++;   // nothing earlier will do: the next place that does
    return end;
}

// ---- Long lines (the GTK port)

constexpr size_t kLongLineShown = 10000;   // characters, VS Code's stopRenderingLineAfter
constexpr size_t kNoCaret = (size_t)-1;

// The part [start, end) of a line of `length` characters that is shown: all
// of a line up to kLongLineShown, else kLongLineShown characters from
// `start`, moved only when `caret` (a position in the line, 0 to length, or
// kNoCaret) is outside it, to put the caret in its middle; a part that would
// run past the line's end (the line got shorter) moves back.
struct Shown {
    size_t start = 0, end = 0;
};
inline Shown shownPart(size_t length, size_t start, size_t caret = kNoCaret) {
    Shown s;
    if (length <= kLongLineShown) {
        s.end = length;
        return s;
    }
    if (caret != kNoCaret && (caret < start || caret > start + kLongLineShown))
        start = caret > kLongLineShown / 2 ? caret - kLongLineShown / 2 : 0;
    if (start > length - kLongLineShown) start = length - kLongLineShown;
    s.start = start;
    s.end = start + kLongLineShown;
    return s;
}

// The lines of the UTF-8 text[0, n) with more than `minChars` characters, as
// (line number in the text from 0, characters without its break), lines
// ending as breakEndingAt says. A line never holds more characters than
// bytes, so only lines longer than minChars bytes are counted through.
inline std::vector<std::pair<size_t, size_t>> longLinesUtf8(const char* text, size_t n,
                                                             size_t minChars) {
    std::vector<std::pair<size_t, size_t>> out;
    size_t line = 0, start = 0;
    auto close = [&](size_t end) {
        if (end - start <= minChars) return;
        size_t chars = 0;
        for (size_t i = start; i < end; i++)
            if (((unsigned char)text[i] & 0xC0) != 0x80) chars++;
        if (chars > minChars) out.push_back({line, chars});
    };
    for (size_t i = 0; i < n; i++) {
        const size_t brk = breakEndingAt(text, n, i);
        if (!brk) continue;
        close(i + 1 - brk);
        start = i + 1;
        line++;
    }
    close(n);
    return out;
}

// What the editor writes after the part of a long line it shows, for the
// characters left out before and after it: "4,990,000 more characters", or
// with some before, "2,490,000 more characters, 2,500,000 before".
inline std::string hiddenNote(size_t before, size_t after) {
    auto grouped = [](size_t v) {
        const std::string d = std::to_string(v);
        std::string out;
        for (size_t i = 0; i < d.size(); i++) {
            if (i && (d.size() - i) % 3 == 0) out += ',';
            out += d[i];
        }
        return out;
    };
    const std::string more = grouped(after) + (after == 1 ? " more character" : " more characters");
    if (!before) return more;
    if (!after) return grouped(before) + (before == 1 ? " character before" : " characters before");
    return more + ", " + grouped(before) + " before";
}

// ---- A file that grew (the Mac: a clean tab on show following a log)
//
// A clean tab follows its file: each change is read whole and diffed. Past
// 8 MB that is not done live (a log a job appends to changes several times
// a second), and such a tab was read again only when shown or when the
// window came forward, so a 34 MB log on show kept its old last line (two
// testers' report on 1.6.31; VS Code and Zed show appended lines at once).
// Most changes to such a file are lines appended, its old bytes untouched.
// Then only the new bytes are read, from the old end on, and put at the end
// of the text:
//
//   - growthPlan says what to read: nothing when the file is another file
//     (its inode: an atomic save, a log rotated), is no longer than it was
//     (truncated, or rewritten at the same size), or grew by more than
//     kMaxGrowthBytes (read whole when shown, as before); else from
//     kGrowthCheckBytes before the old end (fewer in a shorter text, never
//     into a byte order mark) to the new end, and the text's first
//     kGrowthCheckBytes (those not already in the end's). The bytes at
//     both ends of the old text are the check that it is still there:
//     nothing reads the middle, which would be reading all of it.
//   - growth looks at what was read: the check bytes against the tab's
//     text's first and last bytes in UTF-8 (a file rewritten from its start
//     differs at one end, most likely), then the new bytes, which must be
//     UTF-8 with no NUL (anything else is read whole, which decides the
//     encoding again).
//     A character cut short at the end (a writer between two write()s) is
//     left for the next read: the bytes taken end on a character, and the
//     size the tab records is the old one plus them, so the file still
//     reads as changed and the rest comes next time. A line without its
//     break yet is taken as it is; the break joins it when it comes, as the
//     file would read whole ("\r" now and "\n" later make one "\r\n").
constexpr uint64_t kGrowthCheckBytes = 4096;
constexpr uint64_t kMaxGrowthBytes = 64ull * 1024 * 1024;

struct GrowthPlan {
    bool read = false;     // false: not an append; the file is read whole (when shown)
    uint64_t from = 0;     // the offset to read from
    uint64_t length = 0;   // the bytes to read, to the file's new end
    uint64_t check = 0;    // the first `check` of them end at the old end
    // And the text's start: `head` bytes from `headFrom` (after the mark),
    // 0 when the end's check covers all of the old text.
    uint64_t headFrom = 0, head = 0;
};

// A file that was `oldSize` bytes (inode `oldInode`, `bomBytes` of them a
// byte order mark kept out of the text) and is now `newSize` (`newInode`).
// An inode of 0 is not known: no plan.
inline GrowthPlan growthPlan(uint64_t oldInode, uint64_t oldSize, uint64_t newInode,
                             uint64_t newSize, uint64_t bomBytes) {
    GrowthPlan p;
    if (!oldInode || newInode != oldInode) return p;
    if (newSize <= oldSize || oldSize < bomBytes) return p;
    if (newSize - oldSize > kMaxGrowthBytes) return p;
    const uint64_t text = oldSize - bomBytes;
    p.check = text < kGrowthCheckBytes ? text : kGrowthCheckBytes;
    p.from = oldSize - p.check;
    p.length = newSize - p.from;
    p.headFrom = bomBytes;
    p.head = text - p.check < kGrowthCheckBytes ? text - p.check : kGrowthCheckBytes;
    p.read = true;
    return p;
}

// Of the UTF-8 bytes text[0, n), how many end on a whole character: n, or
// fewer when the last character is cut short. *ok false, and the bytes
// before it, at a byte that is not UTF-8 there (a stray byte, an overlong
// form, a surrogate, past U+10FFFF) or a NUL.
inline size_t wholeUtf8(const char* text, size_t n, bool* ok) {
    *ok = true;
    size_t i = 0;
    while (i < n) {
        const unsigned char c = (unsigned char)text[i];
        if (c == 0) {
            *ok = false;
            return i;
        }
        if (c < 0x80) {
            i++;
            continue;
        }
        size_t len = 0;
        uint32_t cp = 0, least = 0;
        if ((c & 0xE0) == 0xC0) len = 2, cp = c & 0x1F, least = 0x80;
        else if ((c & 0xF0) == 0xE0) len = 3, cp = c & 0x0F, least = 0x800;
        else if ((c & 0xF8) == 0xF0) len = 4, cp = c & 0x07, least = 0x10000;
        else {
            *ok = false;
            return i;
        }
        size_t k = 1;
        for (; k < len && i + k < n; k++) {
            const unsigned char d = (unsigned char)text[i + k];
            if ((d & 0xC0) != 0x80) {
                *ok = false;
                return i;
            }
            cp = (cp << 6) | (d & 0x3F);
        }
        if (k < len) {
            // Cut short at the end. What is there must be able to begin a
            // character (C0 never can, nor E0 80, nor F4 90: past U+10FFFF).
            const unsigned char d = k > 1 ? (unsigned char)text[i + 1] : 0x80;
            if (c == 0xC0 || c == 0xC1 || c > 0xF4 ||
                (k > 1 && ((c == 0xE0 && d < 0xA0) || (c == 0xED && d > 0x9F) ||
                           (c == 0xF0 && d < 0x90) || (c == 0xF4 && d > 0x8F))))
                *ok = false;
            return i;
        }
        if (cp < least || cp > 0x10FFFF || (cp >= 0xD800 && cp <= 0xDFFF)) {
            *ok = false;
            return i;
        }
        i += len;
    }
    return i;
}

enum class Growth {
    Appended,   // put read[from, from + length) at the end of the text
    Partial,    // only part of a character came: nothing to put in yet
    Changed,    // not an append after all: read whole, as before
};
struct GrowthResult {
    Growth what = Growth::Changed;
    size_t from = 0, length = 0;   // of what was read: the bytes to append
};

// The bytes read and the tab's text as UTF-8, for growth.
struct GrowthRead {
    const char* end = nullptr;     // read at plan.from (plan.length asked for)
    size_t endLength = 0;
    const char* head = nullptr;    // read at plan.headFrom (plan.head asked for)
    size_t headLength = 0;
    const char* textEnd = nullptr;   // the text's last bytes, at least plan.check (or all)
    size_t textEndLength = 0;
    const char* textStart = nullptr;   // its first bytes, at least plan.head
    size_t textStartLength = 0;
};

inline GrowthResult growth(const GrowthPlan& plan, const GrowthRead& g) {
    GrowthResult r;
    const size_t n = g.endLength, m = g.textEndLength;
    if (!plan.read || n != plan.length || n <= plan.check || m < plan.check) return r;
    for (size_t i = 0; i < plan.check; i++)
        if (g.end[i] != g.textEnd[m - plan.check + i]) return r;
    if (g.headLength != plan.head || g.textStartLength < plan.head) return r;
    for (size_t i = 0; i < plan.head; i++)
        if (g.head[i] != g.textStart[i]) return r;
    const char* read = g.end;
    bool ok = true;
    const size_t whole = wholeUtf8(read + plan.check, n - (size_t)plan.check, &ok);
    if (!ok) return r;
    r.from = (size_t)plan.check;
    r.length = whole;
    r.what = whole ? Growth::Appended : Growth::Partial;
    return r;
}

}  // namespace LargeFile
