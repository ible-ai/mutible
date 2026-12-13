// TermLinks.cpp — see TermLinks.h.
#include "TermLinks.h"

#include <algorithm>
#include <cctype>

namespace TermLinks {
namespace {

bool isSpace(char c) { return c == ' ' || c == '\t'; }

// Characters a path is made of. Anything outside ASCII counts too, so a
// path with accented or CJK names is found whole.
bool isPathChar(char c) {
    const auto u = static_cast<unsigned char>(c);
    return u >= 0x80 || std::isalnum(u) || c == '/' || c == '.' || c == '_' ||
           c == '-' || c == '~' || c == '+' || c == '@' || c == '\\';
}

// Punctuation that ends a sentence rather than a URL, and Markdown's
// emphasis around a bare one (`**https://x.y**`), which GitHub's autolinks
// leave out too.
bool isTrailing(char c) {
    return c == '.' || c == ',' || c == ';' || c == ':' || c == '!' ||
           c == '?' || c == '\'' || c == '"' || c == ')' || c == ']' ||
           c == '>' || c == '}' || c == '*';
}

// Reads 1-based digits at `i`; returns the number and moves `i` past them,
// or 0 with `i` unchanged when there are none.
int readNumber(const std::string& s, size_t& i) {
    size_t j = i;
    long n = 0;
    while (j < s.size() && std::isdigit(static_cast<unsigned char>(s[j])) &&
           j - i < 9)
        n = n * 10 + (s[j++] - '0');
    if (j == i) return 0;
    i = j;
    return static_cast<int>(n);
}

// Whether a word looks like a file rather than a plain word: it has a
// slash, or a dot followed by an extension-like tail ("main.cpp", not "e.g"
// at a sentence end, which the caller trims). A bare word is never a file.
bool looksLikePath(const std::string& p) {
    if (p.empty() || p == "." || p == "..") return false;
    if (p.find('/') != std::string::npos) {
        // A lone slash or a run of dots and slashes is not a file.
        for (char c : p)
            if (std::isalnum(static_cast<unsigned char>(c))) return true;
        return false;
    }
    const size_t dot = p.rfind('.');
    if (dot == std::string::npos || dot == 0 || dot + 1 >= p.size()) return false;
    for (size_t k = dot + 1; k < p.size(); k++)
        if (!std::isalnum(static_cast<unsigned char>(p[k]))) return false;
    // "1.5" and "v2.0" are numbers, not files.
    bool letter = false;
    for (size_t k = dot + 1; k < p.size(); k++)
        if (std::isalpha(static_cast<unsigned char>(p[k]))) letter = true;
    return letter;
}

size_t urlEnd(const std::string& s, size_t i) {
    size_t j = i;
    int parens = 0, brackets = 0;
    while (j < s.size()) {
        const char c = s[j];
        if (isSpace(c) || c == '"' || c == '<' || c == '>' || c == '`') break;
        if (c == '(') parens++;
        if (c == ')' && parens-- == 0) break;
        // Square brackets the same way: an IPv6 host's are the URL's own, and
        // an unmatched ']' is Markdown's, `[https://a.b](https://a.b)` being
        // two URLs, not one running through the text's bracket.
        if (c == '[') brackets++;
        if (c == ']' && brackets-- == 0) break;
        j++;
    }
    // A ')' or ']' still inside the span closed one the URL opened (an
    // unmatched one ended the loop above), so it belongs to the URL:
    // Foo_(bar), http://[::1].
    while (j > i && isTrailing(s[j - 1]) && s[j - 1] != ')' && s[j - 1] != ']')
        j--;
    return j;
}

}  // namespace

std::vector<Link> find(const std::string& s) {
    std::vector<Link> out;
    size_t i = 0;
    while (i < s.size()) {
        // URLs first: they contain colons and slashes a path would claim.
        if ((s.compare(i, 7, "http://") == 0 || s.compare(i, 8, "https://") == 0 ||
             s.compare(i, 7, "file://") == 0) &&
            (i == 0 || !isPathChar(s[i - 1]))) {
            const size_t end = urlEnd(s, i);
            const size_t scheme = s.find("://", i) + 3;
            if (end > scheme) {
                out.push_back({Link::Url, i, end - i, s.substr(i, end - i)});
                i = end;
                continue;
            }
        }

        // Python: File "path", line N
        if (s.compare(i, 6, "File \"") == 0) {
            const size_t open = i + 6;
            const size_t close = s.find('"', open);
            if (close != std::string::npos && s.compare(close, 8, "\", line ") == 0) {
                size_t k = close + 8;
                const int line = readNumber(s, k);
                if (line > 0) {
                    out.push_back({Link::File, open, close - open,
                                   s.substr(open, close - open), line, 0});
                    i = k;
                    continue;
                }
            }
        }

        if (!isPathChar(s[i]) || (i > 0 && isPathChar(s[i - 1]))) {
            i++;
            continue;
        }

        // A word of path characters, then an optional :line[:col] or
        // (line[,col]) right after it.
        size_t j = i;
        while (j < s.size() && isPathChar(s[j])) j++;
        size_t pathEnd = j;
        // Trailing dots belong to the sentence ("see main.cpp.").
        while (pathEnd > i && s[pathEnd - 1] == '.') pathEnd--;
        std::string path = s.substr(i, pathEnd - i);

        int line = 0, column = 0;
        size_t end = pathEnd;
        if (pathEnd == j && j < s.size() && s[j] == ':') {
            size_t k = j + 1;
            line = readNumber(s, k);
            if (line > 0) {
                end = k;
                if (k < s.size() && s[k] == ':') {
                    size_t m = k + 1;
                    const int col = readNumber(s, m);
                    if (col > 0) { column = col; end = m; }
                }
            }
        } else if (pathEnd == j && j < s.size() && s[j] == '(') {
            size_t k = j + 1;
            const int l = readNumber(s, k);
            if (l > 0) {
                int c = 0;
                if (k < s.size() && s[k] == ',') {
                    size_t m = k + 1;
                    c = readNumber(s, m);
                    if (c > 0) k = m;
                }
                if (k < s.size() && s[k] == ')') {
                    line = l;
                    column = c;
                    end = k + 1;
                }
            }
        }

        // False positives ("e.g.") are cheap: a port shows a link only
        // when the path names a file that exists.
        if (looksLikePath(path))
            out.push_back({Link::File, i, end - i, path, line, column});
        i = end > j ? end : j;
    }
    return out;
}

namespace {

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower(static_cast<unsigned char>(c));
    return s;
}

bool startsNoCase(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && lower(s.substr(0, prefix.size())) == prefix;
}

std::string withoutLocal(std::string host) {
    host = lower(host);
    if (host.size() > 6 && host.compare(host.size() - 6, 6, ".local") == 0)
        host.resize(host.size() - 6);
    return host;
}

int hexValue(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

}  // namespace

bool hyperlink(const std::string& uri, const std::string& localHost, Link& out) {
    out = Link{Link::Url, 0, 0, "", 0, 0};
    if (startsNoCase(uri, "http://") || startsNoCase(uri, "https://")) {
        if (uri.find("://") + 3 >= uri.size()) return false;
        out.target = uri;
        return true;
    }
    if (!startsNoCase(uri, "file://")) return false;
    const size_t slash = uri.find('/', 7);
    if (slash == std::string::npos) return false;
    const std::string host = uri.substr(7, slash - 7);
    if (!host.empty() && lower(host) != "localhost" &&
        (localHost.empty() || withoutLocal(host) != withoutLocal(localHost)))
        return false;
    // The path ends at a query or fragment; %XX is decoded, and a %00 or a
    // bad escape makes it no path at all.
    std::string raw = uri.substr(slash);
    raw = raw.substr(0, raw.find_first_of("?#"));
    std::string path;
    for (size_t i = 0; i < raw.size(); i++) {
        if (raw[i] != '%') { path += raw[i]; continue; }
        if (i + 2 >= raw.size()) return false;
        const int hi = hexValue(raw[i + 1]), lo = hexValue(raw[i + 2]);
        if (hi < 0 || lo < 0 || (hi == 0 && lo == 0)) return false;
        path += (char)(hi * 16 + lo);
        i += 2;
    }
    out.kind = Link::File;
    out.target = path;
    return true;
}

std::string browserAddress(const std::string& url) {
    size_t scheme = url.find("://");
    if (scheme == std::string::npos ||
        !(startsNoCase(url, "http://") || startsNoCase(url, "https://")))
        return url;
    const size_t host = scheme + 3;
    for (const char* any : {"0.0.0.0", "[::]"}) {
        const size_t n = std::string(any).size();
        if (url.compare(host, n, any) != 0) continue;
        const size_t after = host + n;
        if (after == url.size() || url[after] == ':' || url[after] == '/' ||
            url[after] == '?' || url[after] == '#')
            return url.substr(0, host) + "localhost" + url.substr(after);
    }
    return url;
}

std::string restHint(bool mac, const std::string& address) {
    std::string hint = mac ? "\xE2\x8C\x98-click to open" : "Ctrl+click to open";
    if (!address.empty()) hint += "\n" + address;
    return hint;
}

const Link* at(const std::vector<Link>& links, size_t offset) {
    for (const Link& l : links)
        if (offset >= l.start && offset < l.start + l.length) return &l;
    return nullptr;
}

bool urlAt(const std::string& s, size_t offset, Link& out) {
    if (offset >= s.size() || isSpace(s[offset])) return false;
    // The run of characters that are not spaces around the offset: it holds
    // the whole of any URL covering it, and starts where find() starts
    // afresh (after a space, or at the line's start).
    size_t a = offset;
    while (a > 0 && !isSpace(s[a - 1])) {
        if (offset - a >= kUrlReach) return false;
        a--;
    }
    size_t b = offset;
    while (b < s.size() && !isSpace(s[b])) {
        if (b - offset >= kUrlReach) return false;
        b++;
    }
    for (Link l : find(s.substr(a, b - a))) {
        if (l.kind != Link::Url) continue;
        l.start += a;
        if (offset >= l.start && offset < l.start + l.length) {
            out = l;
            return true;
        }
    }
    return false;
}

namespace {

// The character starting at unit `i` of `t`, as UTF-8 at the end of `out`;
// returns its units (a lone surrogate is one, and becomes U+FFFD).
size_t appendUtf8(std::string& out, const std::u16string& t, size_t i) {
    char32_t c = t[i];
    size_t units = 1;
    if (c >= 0xD800 && c < 0xE000) {
        const bool pair = c < 0xDC00 && i + 1 < t.size() && t[i + 1] >= 0xDC00 && t[i + 1] < 0xE000;
        if (pair) {
            c = 0x10000 + ((c - 0xD800) << 10) + (t[i + 1] - 0xDC00);
            units = 2;
        } else {
            c = 0xFFFD;
        }
    }
    if (c < 0x80) {
        out += (char)c;
    } else if (c < 0x800) {
        out += (char)(0xC0 | (c >> 6));
        out += (char)(0x80 | (c & 0x3F));
    } else if (c < 0x10000) {
        out += (char)(0xE0 | (c >> 12));
        out += (char)(0x80 | ((c >> 6) & 0x3F));
        out += (char)(0x80 | (c & 0x3F));
    } else {
        out += (char)(0xF0 | (c >> 18));
        out += (char)(0x80 | ((c >> 12) & 0x3F));
        out += (char)(0x80 | ((c >> 6) & 0x3F));
        out += (char)(0x80 | (c & 0x3F));
    }
    return units;
}

}  // namespace

bool urlAt(size_t length, const Utf16Reader& read, size_t offset, Link& out) {
    if (offset >= length) return false;
    const size_t reach = kUrlReach + 1;
    const size_t from = offset > reach ? offset - reach : 0;
    const size_t to = length - offset > reach ? offset + reach + 1 : length;
    std::u16string piece(to - from, u'\0');
    read(from, piece.size(), &piece[0]);
    // The run around the offset that holds no blank and no line break, the
    // only characters a URL in it can be made of. Its units are never more
    // than its bytes, so a side longer than the reach in units is in bytes.
    const auto ends = [](char16_t c) {
        return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == 0x2028 || c == 0x2029;
    };
    const size_t at = offset - from;
    if (ends(piece[at])) return false;
    size_t a = at, b = at;
    while (a > 0 && !ends(piece[a - 1])) a--;
    while (b < piece.size() && !ends(piece[b])) b++;
    if (at - a > kUrlReach || b - at > kUrlReach) return false;
    const std::u16string run = piece.substr(a, b - a);
    // The run in UTF-8, and the byte each of its units starts at (both
    // halves of a pair at the pair's).
    std::string bytes;
    std::vector<size_t> byteOf;
    byteOf.reserve(run.size() + 1);
    for (size_t i = 0; i < run.size();) {
        const size_t byte = bytes.size();
        const size_t units = appendUtf8(bytes, run, i);
        byteOf.insert(byteOf.end(), units, byte);
        i += units;
    }
    byteOf.push_back(bytes.size());
    Link l;
    if (!urlAt(bytes, byteOf[at - a], l)) return false;
    const auto unitAt = [&](size_t byte) {
        return (size_t)(std::lower_bound(byteOf.begin(), byteOf.end(), byte) - byteOf.begin());
    };
    const size_t first = unitAt(l.start), last = unitAt(l.start + l.length);
    l.start = from + a + first;
    l.length = last - first;
    out = l;
    return true;
}

}  // namespace TermLinks
