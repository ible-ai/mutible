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

}  // namespace PageReload
