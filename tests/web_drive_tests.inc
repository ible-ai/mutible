// web_drive_tests.inc — the `webdrive:*` groups of run_tests.cpp
// (WebDrive.h): which browsers are driven, the AppleScript sent to them,
// their answers read, a window placed beside mutible's, the tabs kept for
// each window, and what a failure does; and PageReload's reading of a
// page's HTML for a page sent out. Included there.

static bool webDriveHas(const std::string& s, const std::string& part) {
    return s.find(part) != std::string::npos;
}

static void testWebDrive() {
    using namespace WebDrive;
    using Drive = Settings::BrowserDrive;

    GROUP("webdrive:which");
    {
        CHECK(chromiumFamily("com.google.Chrome"));
        CHECK(chromiumFamily("COM.GOOGLE.CHROME"));
        CHECK(chromiumFamily("com.google.Chrome.canary") && chromiumFamily("com.google.Chrome.beta"));
        CHECK(chromiumFamily("org.chromium.Chromium"));
        CHECK(chromiumFamily("com.microsoft.edgemac") && chromiumFamily("com.microsoft.edgemac.Dev"));
        CHECK(chromiumFamily("com.brave.Browser") && chromiumFamily("com.vivaldi.Vivaldi"));
        CHECK(!chromiumFamily("com.apple.Safari"));
        CHECK(!chromiumFamily("org.mozilla.firefox"));
        CHECK(!chromiumFamily("company.thebrowser.Browser"));   // Arc's dictionary is its own
        CHECK(!chromiumFamily("com.google.Chromecast"));        // not a channel of Chrome
        CHECK(!chromiumFamily(""));
        CHECK(drives(Drive::Auto, "com.google.Chrome"));
        CHECK(!drives(Drive::Auto, "com.apple.Safari"));
        CHECK(drives(Drive::On, "com.example.WorkBrowser"));
        CHECK(!drives(Drive::On, ""));   // nothing to address it by
        CHECK(!drives(Drive::Off, "com.google.Chrome"));
    }

    GROUP("webdrive:setting");
    {
        std::vector<SettingsError> e;
        Settings s = Settings::parse("", &e);
        CHECK(s.browserDrive() == Drive::Auto);
        CHECK(s.browserPlace() == Settings::BrowserPlace::Off);
        s = Settings::parse("browser.open-in.drive = off\nbrowser.open-in.place = beside\n", &e);
        CHECK(e.empty() && s.browserDrive() == Drive::Off &&
              s.browserPlace() == Settings::BrowserPlace::Beside);
        s = Settings::parse("browser.open-in.drive = On\n", &e);
        CHECK(e.empty() && s.browserDrive() == Drive::On);
        s = Settings::parse("browser.open-in.drive = sometimes\nbrowser.open-in.place = left\n", &e);
        CHECK(e.size() == 2);
        CHECK(s.browserDrive() == Drive::Auto && s.browserPlace() == Settings::BrowserPlace::Off);
    }

    GROUP("webdrive:quote");
    {
        CHECK(quote("https://example.com/a?b=1&c=2") == "\"https://example.com/a?b=1&c=2\"");
        CHECK(quote("a\"b\\c") == "\"a\\\"b\\\\c\"");
        // A line break cannot end the string early and start a statement.
        CHECK(quote("x\"\nreturn 1\n\"") == "\"x\\\"return 1\\\"\"");
        CHECK(quote("") == "\"\"");
    }

    GROUP("webdrive:open-script");
    {
        Open o;
        o.bundleId = "com.google.Chrome";
        o.url = "http://localhost:5173/";
        std::string s = openScript(o);
        CHECK(webDriveHas(s, "tell application id \"com.google.Chrome\"\n"));
        CHECK(webDriveHas(s, "set address to \"http://localhost:5173/\"\n"));
        CHECK(webDriveHas(s, "set wanted to \"\"\n"));
        CHECK(!webDriveHas(s, "repeat with w in windows"));   // no tab yet: none looked for
        CHECK(webDriveHas(s, "make new tab at end of tabs of w with properties {URL:address}"));
        CHECK(webDriveHas(s, "if mode of x is \"normal\" then"));   // never an incognito window
        CHECK(webDriveHas(s, "set launched to not (application id \"com.google.Chrome\" is running)"));
        CHECK(webDriveHas(s, "\tactivate\n"));
        CHECK(!webDriveHas(s, "make new window\n\ttry"));
        CHECK(!webDriveHas(s, "execute"));   // policy often turns javascript off
        CHECK(!webDriveHas(s, "set shown to"));
        // The window's tab: looked for first, by id as text, and brought forward.
        o.tabId = "1234";
        s = openScript(o);
        CHECK(webDriveHas(s, "set wanted to \"1234\""));
        CHECK(webDriveHas(s, "if (item i of ids as text) is \"1234\" then"));
        CHECK(webDriveHas(s, "set URL of tab i of w to address"));
        CHECK(webDriveHas(s, "set active tab index of w to i"));
        CHECK(webDriveHas(s, "set index of w to 1"));
        CHECK(webDriveHas(s, "return \"reused \" & wanted & \" \" & wid"));
        // Not found, a new one as before.
        CHECK(webDriveHas(s, "return \"opened \" & tid & \" \" & wid"));
        // An agent's: nothing brought forward, the tab on show kept.
        o.bringForward = false;
        s = openScript(o);
        CHECK(!webDriveHas(s, "activate"));
        CHECK(!webDriveHas(s, "set index of w to 1"));
        CHECK(!webDriveHas(s, "set active tab index of w to i"));
        CHECK(webDriveHas(s, "set shown to active tab index of w"));
        CHECK(webDriveHas(s, "set active tab index of w to shown"));
        // A window of its own, placed.
        o.bringForward = true;
        o.newWindow = true;
        o.bounds = Bounds{1000, 25, 1720, 900};
        s = openScript(o);
        CHECK(webDriveHas(s, "\tset w to make new window\n"));
        CHECK(webDriveHas(s, "set bounds of w to {1000, 25, 1720, 900}"));
        CHECK(!webDriveHas(s, "make new tab"));
        o.bounds = Bounds();
        CHECK(!webDriveHas(openScript(o), "bounds"));
        // An address cannot break out of its string.
        o.url = "https://e.com/\"\nactivate\n\"";
        CHECK(webDriveHas(openScript(o), "set address to \"https://e.com/\\\"activate\\\"\"\n"));
    }

    GROUP("webdrive:answers");
    {
        Opened o = parseOpened("opened 1234 567");
        CHECK(o.ok && !o.reused && o.tabId == "1234" && o.windowId == "567");
        o = parseOpened("reused 1234 567\n");
        CHECK(o.ok && o.reused);
        CHECK(!parseOpened("").ok && !parseOpened("opened 1").ok && !parseOpened("x 1 2").ok);
        std::string s = locateScript("com.google.Chrome", "77");
        CHECK(webDriveHas(s, "if not (application id \"com.google.Chrome\" is running) then return \"gone\""));
        CHECK(webDriveHas(s, "return \"at \" & (URL of tab i of w)"));
        CHECK(webDriveHas(s, "with timeout of 20 seconds"));
        Located l = parseLocated("at http://localhost:5173/a");
        CHECK(l.ok && !l.gone && l.url == "http://localhost:5173/a");
        CHECK(parseLocated("gone").gone && parseLocated("gone").ok);
        CHECK(!parseLocated("??").ok);
        s = reloadScript("com.google.Chrome", "77");
        CHECK(webDriveHas(s, "is running) then return \"gone\""));   // never starts the browser
        CHECK(webDriveHas(s, "reload tab i of w"));
        CHECK(parseReloaded("reloaded") && !parseReloaded("gone"));
    }

    GROUP("webdrive:failures");
    {
        CHECK(classify(0) == Failure::None);
        CHECK(classify(-1743) == Failure::Refused && classify(-1744) == Failure::Refused);
        CHECK(classify(-10004) == Failure::Refused);
        CHECK(classify(-2741) == Failure::NotScriptable && classify(-1708) == Failure::NotScriptable);
        CHECK(classify(-1712) == Failure::NoAnswer && classify(-600) == Failure::NoAnswer);
        CHECK(classify(-1728) == Failure::Other);
        CHECK(stopsDriving(Failure::Refused) && stopsDriving(Failure::NotScriptable));
        CHECK(!stopsDriving(Failure::NoAnswer) && !stopsDriving(Failure::Other));
        CHECK(failureNote(Failure::None, "Google Chrome").empty());
        CHECK(webDriveHas(failureNote(Failure::Refused, "Google Chrome"), "“Google Chrome”"));
        CHECK(webDriveHas(failureNote(Failure::Refused, "Google Chrome"), "Automation"));
    }

    GROUP("webdrive:beside");
    {
        // A 1512 x 982 screen, the menu bar 33 high, no Dock: visible 0,0 1512x949.
        const Rect visible{0, 0, 1512, 949};
        // mutible on the left 900 points: the room to its right.
        Bounds b = beside(Rect{0, 0, 900, 949}, visible, 982);
        CHECK(b.left == 900 && b.right == 1512 && b.top == 33 && b.bottom == 982);
        // On the right: the room to its left.
        b = beside(Rect{700, 100, 812, 800}, visible, 982);
        CHECK(b.left == 0 && b.right == 700 && b.top == 82 && b.bottom == 882);
        // Filling the screen: over the side the pane would take.
        b = beside(Rect{0, 0, 1512, 949}, visible, 982);
        CHECK(b.right == 1512 && b.left == 1512 - 680 && b.top == 33 && b.bottom == 982);
        // A narrow window: kMinWidth at least, but never wider than it.
        b = beside(Rect{300, 0, 900, 949}, visible, 982);
        CHECK(b.right == 1200 && b.left == 720);
        b = beside(Rect{500, 0, 400, 949}, Rect{500, 0, 400, 949}, 982);
        CHECK(b.left == 500 && b.right == 900);
        // A second screen to the right, shorter, its own visible frame.
        b = beside(Rect{1600, 100, 800, 600}, Rect{1512, 0, 1920, 1080}, 982);
        CHECK(b.left == 2400 && b.right == 3432 && b.top == 282 && b.bottom == 882);
        // Mostly off the screen: the screen's height.
        b = beside(Rect{0, 900, 600, 600}, visible, 982);
        CHECK(b.top == 33 && b.bottom == 982);
        CHECK(!beside(Rect{0, 0, 0, 0}, visible, 982).valid());
        Bounds t = toBounds(Rect{10, 20, 300, 400}, 1000);
        CHECK(t.left == 10 && t.right == 310 && t.top == 580 && t.bottom == 980);
    }

    GROUP("webdrive:page-address");
    {
        CHECK(pageAddress("http://Localhost:5173") == "http://localhost:5173/");
        CHECK(pageAddress("http://localhost:5173/#top") == "http://localhost:5173/");
        CHECK(pageAddress("HTTP://A.com/Path?Q=1#x") == "http://a.com/Path?Q=1");
        CHECK(pageAddress("http://a.com?x") == "http://a.com/?x");
    }

    GROUP("webdrive:tabs");
    {
        const std::string chrome = "com.google.Chrome";
        Session session;
        const std::string ws = "/Users/me/site", other = "/Users/me/other";
        // The first address: no tab yet, so a new one.
        Open o = session.request(ws, Role::User, chrome, "http://localhost:8000/", false, Bounds());
        CHECK(o.tabId.empty() && o.bringForward && !o.newWindow);
        Session::Outcome out = session.finished(ws, Role::User, o, "opened 11 1", 0, "Google Chrome");
        CHECK(!out.plainOpen && out.note.empty());
        // The next from the same window reuses it; another window's gets its own.
        o = session.request(ws, Role::User, chrome, "http://localhost:8000/b.html", false, Bounds());
        CHECK(o.tabId == "11");
        session.finished(ws, Role::User, o, "reused 11 1", 0, "Google Chrome");
        CHECK(session.tabs.size() == 1 && session.tabs.byTab("11")->url == "http://localhost:8000/b.html");
        CHECK(session.request(other, Role::User, chrome, "https://e.com/", false, Bounds()).tabId.empty());
        // An agent's page has a tab of its own, not brought forward.
        o = session.request(ws, Role::Agent, chrome, "https://e.com/", false, Bounds());
        CHECK(o.tabId.empty() && !o.bringForward);
        session.finished(ws, Role::Agent, o, "opened 12 1", 0, "Google Chrome");
        CHECK(session.tabs.size() == 2);
        // The user closed the tab: the script made a new one, which is kept.
        o = session.request(ws, Role::User, chrome, "http://localhost:8000/", false, Bounds());
        session.finished(ws, Role::User, o, "opened 13 1", 0, "Google Chrome");
        CHECK(session.tabs.find(ws, Role::User, chrome)->tabId == "13");
        CHECK(!session.tabs.byTab("11") && session.tabs.size() == 2);
        // Placing beside: a window of its own while there is no tab.
        o = session.request(other, Role::User, chrome, "https://e.com/", true, Bounds{1, 2, 3, 4});
        CHECK(o.newWindow && o.bounds.right == 3);
        // An answer that does not read: the page opened, nothing kept.
        out = session.finished(other, Role::User, o, "", 0, "Google Chrome");
        CHECK(!out.plainOpen && !session.tabs.find(other, Role::User, chrome));
        // A tab given an id another window's had: that one let go.
        o = session.request(other, Role::User, chrome, "https://e.com/", false, Bounds());
        session.finished(other, Role::User, o, "opened 12 2", 0, "Google Chrome");
        CHECK(!session.tabs.find(ws, Role::Agent, chrome) && session.tabs.byTab("12")->workspace == other);
        session.tabs.forget("12");
        CHECK(!session.tabs.byTab("12"));
    }

    GROUP("webdrive:reload");
    {
        const std::string chrome = "com.google.Chrome";
        const std::string ws = "/Users/me/site";
        Tabs tabs;
        tabs.opened(ws, Role::User, chrome, parseOpened("opened 5 1"), "http://localhost:8000/");
        tabs.opened(ws, Role::Agent, chrome, parseOpened("opened 6 1"), "https://example.com/");
        // A local page watches the window's folder; a remote one nothing.
        CHECK((tabs.watchFolders() == std::vector<std::string>{ws}));
        // Its HTML read: the stylesheet it loads counts.
        CHECK(tabs.seen("5", "http://localhost:8000/",
                        PageReload::htmlResources("<link rel=stylesheet href=\"css/site.css\">",
                                                  "http://localhost:8000/")));
        CHECK(tabs.reloadsFor("5", {ws + "/index.html"}));
        CHECK(tabs.reloadsFor("5", {ws + "/public/css/site.css"}));
        CHECK(!tabs.reloadsFor("5", {ws + "/src/notes.md"}));
        CHECK(!tabs.reloadsFor("6", {ws + "/index.html"}));
        // Which tabs to ask where they are: a page or a page's file, not a
        // note, nothing under .git, nothing outside the folder.
        CHECK((tabs.toLocate({ws + "/about.html"}) == std::vector<std::string>{"5"}));
        CHECK((tabs.toLocate({ws + "/app.js"}) == std::vector<std::string>{"5"}));
        CHECK(tabs.toLocate({ws + "/notes.md"}).empty());
        CHECK(tabs.toLocate({ws + "/.git/index.html"}).empty());
        CHECK(tabs.toLocate({"/elsewhere/index.html"}).empty());
        // The user went on to another local page there: it is described instead.
        tabs.seen("5", "http://localhost:8000/about.html", {});
        CHECK(tabs.reloadsFor("5", {ws + "/about.html"}));
        CHECK(!tabs.reloadsFor("5", {ws + "/index.html"}));
        // A page whose dev server reloads it: left to that server.
        tabs.seen("5", "http://localhost:5173/",
                  PageReload::htmlResources("<script type=module src=\"/@vite/client\"></script>",
                                            "http://localhost:5173/"));
        CHECK(tabs.watchFolders().empty() && tabs.toLocate({ws + "/index.html"}).empty());
        // On to a web site: nothing.
        tabs.seen("5", "https://example.com/", {});
        CHECK(tabs.toLocate({ws + "/index.html"}).empty());
        CHECK(!tabs.seen("99", "http://localhost/", {}));
    }

    GROUP("webdrive:stopped");
    {
        const std::string chrome = "com.google.Chrome";
        Session session;
        CHECK(session.driving(Drive::Auto, chrome));
        Open o = session.request("/w", Role::User, chrome, "https://e.com/", false, Bounds());
        session.finished("/w", Role::User, o, "opened 1 1", 0, "Google Chrome");
        // Not answering in time: this page opens the plain way, said once.
        Session::Outcome out = session.finished("/w", Role::User, o, "", -1712, "Google Chrome");
        CHECK(out.plainOpen && webDriveHas(out.note, "did not answer"));
        out = session.finished("/w", Role::User, o, "", -1712, "Google Chrome");
        CHECK(out.plainOpen && out.note.empty());
        CHECK(session.driving(Drive::Auto, chrome) && session.tabs.size() == 1);
        // Refused: plain opens from now on, said once, the tabs let go.
        out = session.finished("/w", Role::User, o, "", -1743, "Google Chrome");
        CHECK(out.plainOpen && webDriveHas(out.note, "Automation"));
        CHECK(!session.driving(Drive::Auto, chrome) && session.tabs.size() == 0);
        CHECK(session.failed(chrome, -1743, "Google Chrome").empty());
        // Another app is not held to it.
        CHECK(session.driving(Drive::Auto, "com.brave.Browser"));
        // The settings changed: tried again, and said again should it fail.
        session.settingsChanged();
        CHECK(session.driving(Drive::Auto, chrome));
        CHECK(!session.failed(chrome, -1743, "Google Chrome").empty());
        // Not scriptable stops driving too; another failure does not.
        session.settingsChanged();
        CHECK(!session.failed(chrome, -2741, "X").empty() && !session.driving(Drive::On, chrome));
        session.settingsChanged();
        session.failed(chrome, -1728, "X");
        CHECK(session.driving(Drive::Auto, chrome));
        CHECK(session.stoppedNote(chrome, "X").empty());
        // Refused while reloading, which no window asked for: said at the
        // next address instead, once.
        session.settingsChanged();
        CHECK(session.failed(chrome, -1743, "Google Chrome", false).empty());
        CHECK(!session.driving(Drive::Auto, chrome));
        CHECK(webDriveHas(session.stoppedNote(chrome, "Google Chrome"), "Automation"));
        CHECK(session.stoppedNote(chrome, "Google Chrome").empty());
    }

    GROUP("pagereload:html");
    {
        using PageReload::htmlResources;
        const std::string page = "http://localhost:8000/docs/index.html?x=1";
        std::vector<std::string> r = htmlResources(
            "<!doctype html><html><head>"
            "<link rel=stylesheet href='site.css'>"
            "<LINK REL=\"icon\" HREF=\"/favicon.svg\">"
            "<script src=\"../js/app.js?v=2&amp;t=3\"></script>"
            "<script>var s = '<img src=\"in-a-script.png\">';</script>"
            "<!-- <script src=\"commented.js\"></script> -->"
            "</head><body>"
            "<img src=pic.png alt='a > b'>"
            "<a href=\"other.html\">not loaded</a>"
            "<img src=\"data:image/png;base64,AAAA\"><img src=\"#x\"><img src=\"javascript:void 0\">"
            "<iframe src=\"//localhost:8000/frame.html\"></iframe>"
            "<script src=\"https://cdn.example.com/lib.js\"></script>"
            "<source src=\"./media/./a.mp4#t=1\">"
            "</body></html>",
            page);
        const std::vector<std::string> want = {
            "http://localhost:8000/docs/site.css",
            "http://localhost:8000/favicon.svg",
            "http://localhost:8000/js/app.js?v=2&t=3",
            "http://localhost:8000/docs/pic.png",
            "http://localhost:8000/frame.html",
            "https://cdn.example.com/lib.js",
            "http://localhost:8000/docs/media/a.mp4",
        };
        if (r != want)
            for (const std::string& s : r) std::printf("  read %s\n", s.c_str());
        CHECK(r == want);
        // The page's own folder for a page at "/", and one at a bare origin.
        CHECK((htmlResources("<script src=a.js></script>", "http://localhost:5173") ==
               std::vector<std::string>{"http://localhost:5173/a.js"}));
        CHECK((htmlResources("<script src='../../x.js'></script>", "http://h/a/") ==
               std::vector<std::string>{"http://h/x.js"}));
        CHECK(htmlResources("", page).empty());
        CHECK(htmlResources("<script src=\"unterminated", page).empty());
        CHECK(htmlResources("<<<>>>", page).empty());
        // Described with them: a page served from site/ follows site/docs/site.css.
        PageReload::Page p = PageReload::describe(page, r);
        CHECK(PageReload::reloads(p, "/w/site/docs/site.css", "/w"));
        CHECK(PageReload::reloads(p, "/w/js/app.js", "/w"));
        CHECK(!PageReload::reloads(p, "/w/docs/other.html", "/w"));
        CHECK(PageReload::mayMatter(p, "/w/docs/other.html", "/w"));
        CHECK(!PageReload::mayMatter(p, "/w/node_modules/x/index.js", "/w"));
        CHECK(!PageReload::mayMatter(p, "/w/README.md", "/w"));
        CHECK(!PageReload::mayMatter(PageReload::describe("https://e.com/", {}), "/w/a.html", "/w"));
    }
}
