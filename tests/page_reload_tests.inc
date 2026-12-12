// page_reload_tests.inc — the `pagereload:*` groups of run_tests.cpp
// (PageReload.h): which changes on disk reload a page of the browser pane.
// Included there.

static void testPageReload() {
    using namespace PageReload;

    GROUP("pagereload:describe");
    {
        // A file page: its own file, then its file:// resources, decoded,
        // each once; a web resource and a query or fragment left out.
        Page p = describe("file:///w/dash/index%20page.html?x=1#top",
                          {"file:///w/dash/style.css", "file:///w/dash/style.css?v=2",
                           "file:///w/shared/chart.js", "https://cdn.example.com/lib.js",
                           "file:///w/dash/data%2Bmore.json"});
        CHECK(p.kind == Kind::File);
        CHECK(p.file == "/w/dash/index page.html");
        CHECK((p.files == std::vector<std::string>{"/w/dash/index page.html", "/w/dash/style.css",
                                                   "/w/shared/chart.js", "/w/dash/data+more.json"}));
        CHECK(p.paths.empty() && !p.reloadsItself);
        CHECK(describe("file://localhost/w/a.html", {}).kind == Kind::File);
        // A folder's address, or another machine's file, is no page to follow.
        CHECK(describe("file:///w/dash/", {}).kind == Kind::None);
        CHECK(describe("file://server/w/a.html", {}).kind == Kind::None);

        // A local server's page: its path and its same-origin resources'.
        p = describe("http://localhost:4173/",
                     {"http://localhost:4173/app.js?v=3", "http://LOCALHOST:4173/css/site.css",
                      "http://localhost:5000/other.js", "https://fonts.example.com/f.woff2",
                      "http://localhost:4173/reports/", "http://localhost:4173/data%20set.json#x"});
        CHECK(p.kind == Kind::Local && !p.reloadsItself);
        CHECK((p.paths == std::vector<std::string>{"/index.html", "/app.js", "/css/site.css",
                                                   "/reports/index.html", "/data set.json"}));
        p = describe("http://127.0.0.1:8000/board.html", {});
        CHECK(p.kind == Kind::Local && p.paths == std::vector<std::string>{"/board.html"});
        CHECK(describe("http://[::1]:3000", {}).paths == std::vector<std::string>{"/index.html"});
        CHECK(describe("http://app.localhost:5173/x/", {}).kind == Kind::Local);

        // A dev server that reloads the page itself.
        CHECK(describe("http://localhost:5173/", {"http://localhost:5173/@vite/client"}).reloadsItself);
        CHECK(describe("http://localhost:8080/", {"http://localhost:8080/livereload.js?port=35729"})
                  .reloadsItself);
        CHECK(describe("http://localhost:3000/",
                       {"http://localhost:3000/main.4f2a.hot-update.json"}).reloadsItself);
        CHECK(describe("http://localhost:3000/", {"http://localhost:3000/browser-sync/browser-sync-client.js"})
                  .reloadsItself);

        // Anything else never reloads.
        for (const char* u : {"https://example.com/", "about:blank", "", "data:text/html,hi",
                              "http://localhost.example.com/", "http://127.0.0.1.evil.com/a.html"})
            CHECK(describe(u, {"file:///w/a.css"}).kind == Kind::None);
    }

    GROUP("pagereload:folders");
    {
        CHECK((mergeFolders({"/w/b", "/w", "/w/a/c", "", "/x", "/w"}) ==
               std::vector<std::string>{"/w", "/x"}));
        CHECK((mergeFolders({"/w/ab", "/w/a"}) == std::vector<std::string>{"/w/a", "/w/ab"}));
        CHECK(mergeFolders({"/", "/w"}) == std::vector<std::string>{"/"});
        // A file page: its folder, and its files' folders outside it.
        Page p = describe("file:///w/dash/index.html",
                          {"file:///w/dash/css/a.css", "file:///w/lib/chart.js"});
        CHECK((watchFolders(p, "/w") == std::vector<std::string>{"/w/dash", "/w/lib"}));
        CHECK((watchFolders(p, "") == std::vector<std::string>{"/w/dash", "/w/lib"}));
        // A local page: the window's folder, none without one or when its
        // own server reloads it.
        p = describe("http://localhost:4173/", {});
        CHECK(watchFolders(p, "/w/shop") == std::vector<std::string>{"/w/shop"});
        CHECK(watchFolders(p, "").empty());
        CHECK(watchFolders(describe("http://localhost:5173/", {"http://localhost:5173/@vite/client"}),
                           "/w/shop").empty());
        CHECK(watchFolders(describe("https://example.com/", {}), "/w").empty());
    }

    GROUP("pagereload:reloads");
    {
        // A file page: its files, and stylesheets, scripts, data and pictures
        // directly beside it; not another page beside it, nor a file further down.
        Page p = describe("file:///w/dash/index.html",
                          {"file:///w/lib/chart.js", "file:///w/dash/img/logo.png"});
        for (const char* f : {"/w/dash/index.html", "/w/lib/chart.js", "/w/dash/img/logo.png",
                              "/w/dash/style.css", "/w/dash/app.js", "/w/dash/data.json",
                              "/w/dash/rows.CSV", "/w/dash/chart.svg"})
            CHECK(reloads(p, f, "/w"));
        for (const char* f : {"/w/dash/other.html", "/w/dash/notes.md", "/w/dash/sub/data.json",
                              "/w/lib/other.js", "/w/index.html", "/w/dash", "w/dash/index.html", ""})
            CHECK(!reloads(p, f, "/w"));
        // With no window folder too.
        CHECK(reloads(p, "/w/dash/index.html", ""));

        // A local page: a file under the window's folder whose path ends
        // with one of the page's paths, whatever folder the server serves.
        p = describe("http://localhost:4173/", {"http://localhost:4173/js/app.js",
                                                "http://localhost:4173/data.json"});
        for (const char* f : {"/w/shop/dashboard/index.html", "/w/shop/index.html",
                              "/w/shop/dashboard/js/app.js", "/w/shop/dist/data.json"})
            CHECK(reloads(p, f, "/w/shop"));
        for (const char* f : {"/w/shop/dashboard/app.js",          // not under js/
                              "/w/shop/dashboard/xindex.html",     // a longer name
                              "/w/shop/src/orders.ts",             // nothing the page loaded
                              "/w/shop/.git/index.html", "/w/shop/node_modules/x/index.html",
                              "/w/other/index.html",               // outside the window's folder
                              "/w/shopping/index.html", "/w/shop"})
            CHECK(!reloads(p, f, "/w/shop"));
        CHECK(!reloads(p, "/w/shop/index.html", ""));
        CHECK(!reloads(p, "/index.html", "/"));
        // Its own server reloads it.
        p = describe("http://localhost:5173/", {"http://localhost:5173/@vite/client",
                                                "http://localhost:5173/src/main.ts"});
        CHECK(!reloads(p, "/w/shop/src/main.ts", "/w/shop"));
        CHECK(!reloads(p, "/w/shop/index.html", "/w/shop"));
        // A web page: never.
        CHECK(!reloads(describe("https://example.com/", {}), "/w/shop/index.html", "/w/shop"));
    }
}
