// PageReload.cpp — see PageReload.h.
#include "PageReload.h"

#include <algorithm>

#include "PageCheck.h"

namespace PageReload {

namespace {

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

bool startsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

bool endsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

int hexDigit(char c) {
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

// %-escapes decoded; a "%" not followed by two hex digits stays as it is.
std::string decode(const std::string& s) {
    std::string out;
    out.reserve(s.size());
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == '%' && i + 2 < s.size()) {
            const int hi = hexDigit(s[i + 1]), lo = hexDigit(s[i + 2]);
            if (hi >= 0 && lo >= 0) {
                out += (char)(hi * 16 + lo);
                i += 2;
                continue;
            }
        }
        out += s[i];
    }
    return out;
}

// An address split as a browser reads it: "http://Host:1/a/b?q#f" is
// origin "http://host:1" and path "/a/b". False for one without "//".
bool split(const std::string& url, std::string* origin, std::string* path) {
    const size_t colon = url.find(':');
    if (colon == std::string::npos || url.compare(colon, 3, "://") != 0) return false;
    const size_t authStart = colon + 3;
    size_t pathStart = url.find_first_of("/?#", authStart);
    if (pathStart == std::string::npos) pathStart = url.size();
    *origin = lower(url.substr(0, pathStart));
    std::string p = url.substr(pathStart);
    p = p.substr(0, p.find_first_of("?#"));
    if (p.empty()) p = "/";
    *path = decode(p);
    return true;
}

std::string folderOf(const std::string& path) {
    const size_t slash = path.rfind('/');
    if (slash == std::string::npos) return "";
    return slash == 0 ? "/" : path.substr(0, slash);
}

// Whether `path` is `dir` or inside it.
bool under(const std::string& path, const std::string& dir) {
    if (dir.empty()) return false;
    if (dir == "/") return startsWith(path, "/");
    return path == dir || (startsWith(path, dir) && path[dir.size()] == '/');
}

// A file beside a page that the page plausibly reads: a stylesheet, a
// script, data, or a picture. Another page is not.
bool assetName(const std::string& name) {
    static const char* const kEndings[] = {".css", ".js",  ".mjs", ".json", ".csv", ".tsv",
                                           ".svg", ".png", ".jpg", ".jpeg", ".gif", ".webp"};
    const std::string n = lower(name);
    for (const char* e : kEndings)
        if (endsWith(n, e)) return true;
    return false;
}

// A client that reloads the page itself, from the address of something
// the page loaded.
bool selfReloading(const std::string& path) {
    static const char* const kClients[] = {"/@vite/client", "/@react-refresh",
                                           "webpack-dev-server", ".hot-update.",
                                           "livereload", "browser-sync"};
    for (const char* k : kClients)
        if (path.find(k) != std::string::npos) return true;
    return false;
}

void addOnce(std::vector<std::string>& v, const std::string& s) {
    if (std::find(v.begin(), v.end(), s) == v.end()) v.push_back(s);
}

}  // namespace

Page describe(const std::string& url, const std::vector<std::string>& resources) {
    Page page;
    if (!PageCheck::isLocalAddress(url)) return page;
    std::string origin, path;
    if (!split(url, &origin, &path)) return page;
    if (startsWith(origin, "file:")) {
        // file:///a/b.html (an empty host) or file://localhost/a/b.html.
        if (origin != "file://" && origin != "file://localhost") return page;
        if (path.empty() || path.back() == '/') return page;
        page.kind = Kind::File;
        page.file = path;
        page.files.push_back(path);
        for (const std::string& r : resources) {
            std::string o, p;
            if (!split(r, &o, &p) || (o != "file://" && o != "file://localhost")) continue;
            if (!p.empty() && p.back() != '/') addOnce(page.files, p);
        }
        return page;
    }
    page.kind = Kind::Local;
    auto add = [&](std::string p) {
        if (selfReloading(p)) page.reloadsItself = true;
        if (p.back() == '/') p += "index.html";
        addOnce(page.paths, p);
    };
    add(path);
    for (const std::string& r : resources) {
        std::string o, p;
        if (split(r, &o, &p) && o == origin) add(p);
    }
    return page;
}

std::vector<std::string> mergeFolders(std::vector<std::string> folders) {
    folders.erase(std::remove(folders.begin(), folders.end(), std::string()), folders.end());
    std::sort(folders.begin(), folders.end());
    folders.erase(std::unique(folders.begin(), folders.end()), folders.end());
    std::vector<std::string> out;
    for (const std::string& f : folders) {
        bool inside = false;
        for (const std::string& o : out)
            if (under(f, o)) { inside = true; break; }
        if (!inside) out.push_back(f);
    }
    return out;
}

std::vector<std::string> watchFolders(const Page& page, const std::string& root) {
    std::vector<std::string> folders;
    if (page.kind == Kind::File) {
        for (const std::string& f : page.files) folders.push_back(folderOf(f));
    } else if (page.kind == Kind::Local && !page.reloadsItself && !root.empty()) {
        folders.push_back(root);
    }
    return mergeFolders(folders);
}

bool reloads(const Page& page, const std::string& path, const std::string& root) {
    if (path.empty() || path[0] != '/') return false;
    if (page.kind == Kind::File) {
        if (std::find(page.files.begin(), page.files.end(), path) != page.files.end()) return true;
        return folderOf(path) == folderOf(page.file) &&
               assetName(path.substr(path.rfind('/') + 1));
    }
    if (page.kind != Kind::Local || page.reloadsItself || root.empty() || root == "/" ||
        !under(path, root) || path == root)
        return false;
    const std::string rel = path.substr(root.size());   // starts with "/"
    if (rel.find("/.git/") != std::string::npos || rel.find("/node_modules/") != std::string::npos)
        return false;
    for (const std::string& p : page.paths)
        if (p.size() > 1 && endsWith(rel, p)) return true;
    return false;
}

bool mayMatter(const Page& page, const std::string& path, const std::string& root) {
    if (page.kind != Kind::Local || page.reloadsItself || root.empty() || root == "/" ||
        path.empty() || !under(path, root) || path == root)
        return false;
    const std::string rel = path.substr(root.size());
    if (rel.find("/.git/") != std::string::npos || rel.find("/node_modules/") != std::string::npos)
        return false;
    if (reloads(page, path, root)) return true;
    const std::string name = lower(path.substr(path.rfind('/') + 1));
    return assetName(name) || endsWith(name, ".html") || endsWith(name, ".htm");
}

namespace {

bool isSpace(char c) { return c == ' ' || c == '\t' || c == '\n' || c == '\r' || c == '\f'; }

bool isLetter(char c) { return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z'); }

// "a/./b/../c" read as a browser reads it: "a/c". `path` starts with "/".
std::string withoutDots(const std::string& path) {
    std::vector<std::string> parts;
    size_t i = 1;
    bool endsInFolder = false;
    while (i <= path.size()) {
        size_t j = path.find('/', i);
        if (j == std::string::npos) j = path.size();
        const std::string part = path.substr(i, j - i);
        endsInFolder = j < path.size() ? false : (part == "." || part == "..");
        if (part == "..") {
            if (!parts.empty()) parts.pop_back();
        } else if (part != ".") {
            parts.push_back(part);
        }
        i = j + 1;
        if (j == path.size()) break;
    }
    std::string out;
    for (const std::string& p : parts) out += "/" + p;
    if (out.empty() || endsInFolder) out += "/";
    return out;
}

// The few entities an address in an attribute is written with.
std::string unescapeEntities(std::string s) {
    static const std::pair<const char*, const char*> kEntities[] = {
        {"&amp;", "&"}, {"&#38;", "&"}, {"&quot;", "\""}, {"&#39;", "'"}, {"&apos;", "'"}};
    for (const auto& e : kEntities) {
        const std::string from = e.first, to = e.second;
        for (size_t at = s.find(from); at != std::string::npos; at = s.find(from, at + to.size()))
            s.replace(at, from.size(), to);
    }
    return s;
}

// `ref` resolved against the page at `url`; "" for none to follow.
std::string resolve(const std::string& ref, const std::string& url) {
    size_t a = 0, b = ref.size();
    while (a < b && isSpace(ref[a])) a++;
    while (b > a && isSpace(ref[b - 1])) b--;
    std::string r = unescapeEntities(ref.substr(a, b - a));
    r = r.substr(0, r.find('#'));
    if (r.empty()) return "";
    // A scheme: only http, https and file are followed.
    size_t colon = r.find(':');
    if (colon != std::string::npos && colon > 0 && isLetter(r[0]) &&
        r.find_first_of("/?") > colon) {
        const std::string scheme = lower(r.substr(0, colon));
        bool plain = true;
        for (char c : scheme)
            if (!(isLetter(c) || (c >= '0' && c <= '9') || c == '+' || c == '-' || c == '.'))
                plain = false;
        if (plain)
            return scheme == "http" || scheme == "https" || scheme == "file" ? r : "";
    }
    const size_t sep = url.find("://");
    if (sep == std::string::npos) return "";
    const size_t pathAt = url.find_first_of("/?#", sep + 3);
    const std::string origin = url.substr(0, pathAt);
    std::string pagePath = pathAt == std::string::npos ? "/" : url.substr(pathAt);
    pagePath = pagePath.substr(0, pagePath.find('#'));
    if (startsWith(r, "//")) return url.substr(0, sep + 1) + r;
    if (r[0] == '?') return origin + pagePath.substr(0, pagePath.find('?')) + r;
    std::string path, query;
    const size_t q = r.find('?');
    if (q != std::string::npos) {
        query = r.substr(q);
        r = r.substr(0, q);
    }
    if (r.empty()) {
        path = pagePath.substr(0, pagePath.find('?'));
    } else if (r[0] == '/') {
        path = r;
    } else {
        std::string base = pagePath.substr(0, pagePath.find('?'));
        if (base.empty() || base[0] != '/') base = "/" + base;
        path = base.substr(0, base.rfind('/') + 1) + r;
    }
    return origin + withoutDots(path) + query;
}

}  // namespace

std::vector<std::string> htmlResources(const std::string& html, const std::string& url) {
    std::vector<std::string> out;
    const size_t n = html.size();
    size_t i = 0;
    while (i < n) {
        const size_t lt = html.find('<', i);
        if (lt == std::string::npos) break;
        if (html.compare(lt, 4, "<!--") == 0) {
            const size_t end = html.find("-->", lt + 4);
            if (end == std::string::npos) break;
            i = end + 3;
            continue;
        }
        size_t j = lt + 1;
        while (j < n && (isLetter(html[j]) || (html[j] >= '0' && html[j] <= '9'))) j++;
        const std::string tag = lower(html.substr(lt + 1, j - lt - 1));
        if (tag.empty()) {
            i = lt + 1;
            continue;
        }
        const char* wanted = tag == "link" ? "href"
                           : (tag == "script" || tag == "img" || tag == "source" || tag == "iframe")
                               ? "src"
                               : nullptr;
        // The tag's attributes, to its '>'.
        while (j < n && html[j] != '>') {
            while (j < n && (isSpace(html[j]) || html[j] == '/')) j++;
            const size_t nameAt = j;
            while (j < n && !isSpace(html[j]) && html[j] != '=' && html[j] != '>' && html[j] != '/') j++;
            const std::string name = lower(html.substr(nameAt, j - nameAt));
            while (j < n && isSpace(html[j])) j++;
            std::string value;
            bool hasValue = false;
            if (j < n && html[j] == '=') {
                j++;
                while (j < n && isSpace(html[j])) j++;
                if (j < n && (html[j] == '"' || html[j] == '\'')) {
                    const char quote = html[j];
                    const size_t end = html.find(quote, j + 1);
                    if (end == std::string::npos) {
                        j = n;
                        break;
                    }
                    value = html.substr(j + 1, end - j - 1);
                    j = end + 1;
                } else {
                    const size_t at = j;
                    while (j < n && !isSpace(html[j]) && html[j] != '>') j++;
                    value = html.substr(at, j - at);
                }
                hasValue = true;
            }
            if (name.empty() && !hasValue && j == nameAt) j++;   // a stray character
            if (wanted && hasValue && name == wanted) {
                const std::string address = resolve(value, url);
                if (!address.empty()) addOnce(out, address);
            }
        }
        i = j < n ? j + 1 : n;
        // A script's or style's text is not markup.
        if (tag == "script" || tag == "style") {
            const std::string close = "</" + tag;
            size_t k = i;
            while (k < n) {
                k = html.find("</", k);
                if (k == std::string::npos) {
                    k = n;
                    break;
                }
                if (lower(html.substr(k, close.size())) == close) break;
                k += 2;
            }
            i = k;
        }
    }
    return out;
}

}  // namespace PageReload
