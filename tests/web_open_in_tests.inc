// web_open_in_tests.inc — the `webopenin:*` groups of run_tests.cpp
// (WebOpenIn.h): browser.open-in read, which web addresses go to the app
// it names, and where an app named there is looked for. Included there.

static void testWebOpenIn() {
    using namespace WebOpenIn;

    GROUP("webopenin:parse");
    {
        // The pane: unset, or mutible in any case.
        CHECK(parse("").kind == Kind::Pane && !parse("").outside());
        CHECK(parse("  ").kind == Kind::Pane);
        CHECK(parse("mutible").kind == Kind::Pane && parse("Mutible ").kind == Kind::Pane);
        // The Mac's default browser.
        CHECK(parse("default").kind == Kind::Default && parse("DEFAULT").outside());
        CHECK(parse("default").value.empty());
        // A name, kept as written, ".app" dropped.
        Choice c = parse("Google Chrome");
        CHECK(c.kind == Kind::Name && c.value == "Google Chrome" && c.outside());
        c = parse(" Google Chrome.app ");
        CHECK(c.kind == Kind::Name && c.value == "Google Chrome");
        CHECK(parse("Firefox").kind == Kind::Name);
        CHECK(parse("chrome").value == "chrome");
        // A bundle id: three or more dotted parts, no spaces.
        c = parse("com.google.Chrome");
        CHECK(c.kind == Kind::BundleId && c.value == "com.google.Chrome");
        CHECK(parse("company.thebrowser.Browser").kind == Kind::BundleId);
        CHECK(parse("org.mozilla.firefox-esr").kind == Kind::BundleId);
        // Two parts, a space, an empty part, or ".app": a name.
        CHECK(parse("Chrome.Beta").kind == Kind::Name);
        CHECK(parse("Foo 2.0.1").kind == Kind::Name);
        CHECK(parse("a..b.c").kind == Kind::Name);
        CHECK(parse("Some.Thing.app").kind == Kind::Name && parse("Some.Thing.app").value == "Some.Thing");
        // A path, absolute or from home, a trailing slash dropped.
        c = parse("/Applications/Google Chrome.app/");
        CHECK(c.kind == Kind::Path && c.value == "/Applications/Google Chrome.app");
        CHECK(parse("~/Applications/Chrome.app").kind == Kind::Path);
        CHECK(parse(".app").kind == Kind::Pane);
    }

    GROUP("webopenin:label");
    {
        CHECK(label(parse("")).empty());
        CHECK(label(parse("default")) == "the default browser");
        CHECK(label(parse("Google Chrome.app")) == "Google Chrome");
        CHECK(label(parse("com.google.Chrome")) == "Google Chrome");
        CHECK(label(parse("COM.GOOGLE.CHROME")) == "Google Chrome");
        CHECK(label(parse("com.example.Browser")) == "com.example.Browser");
        CHECK(label(parse("/Applications/Work Chrome.app")) == "Work Chrome");
        CHECK(label(parse("~/Apps/Thing")) == "Thing");
    }

    GROUP("webopenin:places");
    {
        CHECK(knownBundleId("Google Chrome") == "com.google.Chrome");
        CHECK(knownBundleId(" chrome ") == "com.google.Chrome");
        CHECK(knownBundleId("SAFARI") == "com.apple.Safari");
        CHECK(knownBundleId("edge") == "com.microsoft.edgemac");
        CHECK(knownBundleId("Work Chrome").empty());
        std::vector<std::string> p = appPlaces("Google Chrome", "/Users/me");
        CHECK(p.size() == 5);
        CHECK(p[0] == "/Users/me/Applications/Google Chrome.app");
        CHECK(p[1] == "/Applications/Google Chrome.app");
        CHECK(p[4] == "/System/Applications/Utilities/Google Chrome.app");
        CHECK(appPlaces("X", "/Users/me/")[0] == "/Users/me/Applications/X.app");
        CHECK(appPlaces("X", "").size() == 4 && appPlaces("X", "")[0] == "/Applications/X.app");
        // A name with a slash is no name to look up.
        CHECK(appPlaces("../X", "/Users/me").empty() && appPlaces(" ", "/h").empty());
        CHECK(expandHome("~/A.app", "/Users/me") == "/Users/me/A.app");
        CHECK(expandHome("~", "/Users/me") == "/Users/me");
        CHECK(expandHome("/A.app", "/Users/me") == "/A.app");
        CHECK(expandHome("~other/A.app", "/Users/me") == "~other/A.app");
    }

    GROUP("webopenin:route");
    {
        const Choice pane = parse("mutible"), chrome = parse("Google Chrome");
        // The pane takes everything while the setting is unset.
        for (From f : {From::Outside, From::Agent, From::Pane}) {
            CHECK(!goesOutside(pane, "https://example.com/", f));
            CHECK(!goesOutside(pane, "http://localhost:5173/", f));
        }
        // What the user opens from anywhere: every web address, localhost too.
        CHECK(goesOutside(chrome, "https://example.com/a", From::Outside));
        CHECK(goesOutside(chrome, "HTTP://example.com", From::Outside));
        CHECK(goesOutside(chrome, "http://localhost:5173/", From::Outside));
        CHECK(goesOutside(chrome, "http://127.0.0.1:8000/x", From::Outside));
        // Local renders stay: files, about:blank, and no other scheme goes out.
        CHECK(!goesOutside(chrome, "file:///Users/me/report/index.html", From::Outside));
        CHECK(!goesOutside(chrome, "about:blank", From::Outside));
        CHECK(!goesOutside(chrome, "mailto:a@b.c", From::Outside));
        CHECK(!goesOutside(chrome, "javascript:alert(1)", From::Outside));
        CHECK(!goesOutside(chrome, "", From::Outside));
        // An agent's page and the pane keep local pages, and send the rest.
        for (From f : {From::Agent, From::Pane}) {
            CHECK(goesOutside(chrome, "https://example.com/", f));
            CHECK(goesOutside(chrome, "http://localhost@example.com/", f));
            CHECK(goesOutside(chrome, "http://127.0.0.1.example.com/", f));
            CHECK(!goesOutside(chrome, "http://localhost:5173/", f));
            CHECK(!goesOutside(chrome, "http://[::1]:3000/", f));
            CHECK(!goesOutside(chrome, "http://app.localhost/", f));
            CHECK(!goesOutside(chrome, "file:///tmp/a.html", f));
        }
        // The default browser is an app like any other here.
        CHECK(goesOutside(parse("default"), "https://example.com/", From::Pane));
    }

    GROUP("webopenin:open-arguments");
    {
        CHECK(openArguments(parse(""), "/h").empty());
        CHECK(openArguments(parse("default"), "/h").empty());
        CHECK((openArguments(parse("Google Chrome"), "/h") ==
               std::vector<std::string>{"-a", "Google Chrome"}));
        CHECK((openArguments(parse("com.google.Chrome"), "/h") ==
               std::vector<std::string>{"-b", "com.google.Chrome"}));
        CHECK((openArguments(parse("~/Applications/C.app"), "/Users/me") ==
               std::vector<std::string>{"-a", "/Users/me/Applications/C.app"}));
    }

    GROUP("webopenin:linux");
    {
        using V = std::vector<std::string>;
        // Desktop files: as written, a known browser's ids, then a guess.
        CHECK(isDesktopFile("google-chrome.desktop") && isDesktopFile("X.DESKTOP"));
        CHECK(!isDesktopFile(".desktop") && !isDesktopFile("Google Chrome"));
        Choice c = parse("google-chrome.desktop");
        CHECK(c.kind == Kind::Name);
        CHECK(desktopIds(c) == V{"google-chrome.desktop"});
        CHECK(label(c) == "Google Chrome");
        c = parse("org.mozilla.firefox.desktop");   // dotted: an id, as written
        CHECK(c.kind == Kind::BundleId && desktopIds(c) == V{"org.mozilla.firefox.desktop"});
        CHECK(label(c) == "Firefox");
        CHECK(label(parse("work-browser.desktop")) == "work-browser");
        // A Flatpak's id, and the Mac's id of a known browser.
        CHECK(desktopIds(parse("org.example.Browser")) == V{"org.example.Browser.desktop"});
        CHECK((desktopIds(parse("com.google.Chrome")) ==
               V{"com.google.Chrome.desktop", "google-chrome.desktop", "google-chrome-stable.desktop"}));
        // Names: the known browser's ids first, then the guess.
        CHECK((desktopIds(parse("Google Chrome")) ==
               V{"google-chrome.desktop", "google-chrome-stable.desktop", "com.google.Chrome.desktop"}));
        CHECK((desktopIds(parse("firefox")) ==
               V{"firefox.desktop", "firefox-esr.desktop", "org.mozilla.firefox.desktop",
                 "firefox_firefox.desktop"}));
        CHECK(desktopIds(parse("Work Browser")) == V{"work-browser.desktop"});
        CHECK(desktopIds(parse("Safari")) == V{"safari.desktop"});
        // None for the pane, the default or a path.
        CHECK(desktopIds(parse("")).empty() && desktopIds(parse("default")).empty());
        CHECK(desktopIds(parse("/usr/bin/firefox")).empty());
        CHECK(label(parse("/usr/share/applications/firefox.desktop")) == "Firefox");
        CHECK(label(parse("/opt/work/bin/browser")) == "browser");
        // An installed app's name, and a program on the PATH.
        CHECK(namesApplication(parse("Google Chrome"), " google chrome "));
        CHECK(!namesApplication(parse("Google Chrome"), "Chromium"));
        CHECK(!namesApplication(parse("com.google.Chrome"), "com.google.Chrome"));
        CHECK(programName(parse("firefox")) == "firefox");
        CHECK(programName(parse("google-chrome-stable")) == "google-chrome-stable");
        CHECK(programName(parse("Google Chrome")).empty());
        CHECK(programName(parse("google-chrome.desktop")).empty());
        CHECK(programName(parse("/usr/bin/firefox")).empty() && programName(parse("default")).empty());
    }

    GROUP("webopenin:setting");
    {
        std::vector<SettingsError> e;
        Settings s = Settings::parse("browser.open-in = Google Chrome  # the managed one\n", &e);
        CHECK(e.empty() && s.browserOpenIn() == "Google Chrome");
        CHECK(parse(s.browserOpenIn()).kind == Kind::Name);
        s = Settings::parse("browser.open-in = /Applications/Work Chrome.app\n", &e);
        CHECK(e.empty() && s.browserOpenIn() == "/Applications/Work Chrome.app");
        s = Settings::parse("browser.open-in = mutible\n", &e);
        CHECK(e.empty() && s.browserOpenIn().empty());
        CHECK(Settings::parse("").browserOpenIn().empty());
    }
}
