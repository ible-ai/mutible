// PageReload.h — pure C++. Which changes on disk reload a page of the
// browser pane, so a page an agent regenerates shows its new version
// without a manual reload (round 13, task 10: the agent rewrote its
// dashboard and the pane kept the old one). The Mac's BrowserView
// (BrowserReload.mm) watches the folders this names and reloads the pages
// it says, keeping their scroll; nothing here does I/O.
//
// Two kinds of page follow their files:
//   - a file:// page: its own file, every file:// resource it loaded (as
//     the page's Resource Timing names them), and a stylesheet, script,
//     data file or picture directly beside it (WebKit may not list a
//     file:// resource);
//   - a page on this Mac's own server (localhost, 127.0.0.1, [::1], a
//     name under .localhost): a file under the window's folder whose path
//     ends with the page's address path or one of its same-origin
//     resources' ("/" read as "/index.html"), so "/index.html" served from
//     dashboard/ matches dashboard/index.html whichever folder the server
//     serves. Not under .git or node_modules. A page whose dev server
//     reloads it itself (Vite's client, webpack-dev-server, livereload,
//     browser-sync) is left to it, so its own hot update keeps the page's
//     state.
// Any other page (a web site, about:blank, a data: page) never reloads.
#pragma once

#include <string>
#include <vector>

namespace PageReload {

enum class Kind { None, File, Local };

struct Page {
    Kind kind = Kind::None;
    std::string file;                 // File: the page's own file
    std::vector<std::string> files;   // File: it, then each file:// resource, as paths
    std::vector<std::string> paths;   // Local: the address paths, decoded ("/index.html")
    bool reloadsItself = false;       // Local: its dev server reloads it
};

// The page at `url` and what it loaded (`resources`: addresses, as
// performance.getEntriesByType("resource") names them). Query strings and
// fragments are dropped, %-escapes decoded; a path ending in "/" gets
// "index.html".
Page describe(const std::string& url, const std::vector<std::string>& resources);

// The folders to watch for the page, each with everything under it: a file
// page's folder and the folder of each of its files outside that; a local
// page's `root` (the window's folder), none without one or when it reloads
// itself. Sorted, without one inside another.
std::vector<std::string> watchFolders(const Page& page, const std::string& root);

// `folders` sorted, each once, a folder inside another left out.
std::vector<std::string> mergeFolders(std::vector<std::string> folders);

// Whether a change to the file at `path` (absolute; made, written, renamed
// or removed) reloads the page. `root` is the window's folder.
bool reloads(const Page& page, const std::string& path, const std::string& root);

// What a page from this Mac's own server loads, read from its HTML where
// the page cannot be asked (a page sent to another browser, which mutible
// cannot run a script in; WebDrive.h): each <script src>, <img src>,
// <source src>, <iframe src> and <link href> (a stylesheet, a module
// preloaded, an icon), as an absolute address resolved against `url`.
// Fragments, data:, javascript: and mailto: addresses are left out, and
// so is anything inside a comment. For describe()'s `resources`.
std::vector<std::string> htmlResources(const std::string& html, const std::string& url);

// Whether a change to `path` may matter to a page from this Mac's own
// server that has moved on since it was described: under `root`, not under
// .git or node_modules, and a page or a file pages load (.html, .css,
// .js, data, a picture), or one reloads() names. False for other pages.
bool mayMatter(const Page& page, const std::string& path, const std::string& root);

}  // namespace PageReload
