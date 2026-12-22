// WebOpenIn.h — browser.open-in: where the web addresses mutible opens
// go, the built-in browser pane or another browser application (a
// centrally managed Google Chrome, say, where web browsing must go
// through it). Pure C++, no I/O: the setting read, which addresses go out
// for what asked, and where an app named in it may be found. The ports
// only dispatch (the Mac's is mac/src/BrowserOpenIn.h).
//
// The rule, for every system: while the setting names an app, a web
// address the user opens from anywhere in mutible (a terminal or
// Markdown link, a bookmark, the Processes panel's localhost page,
// `mutible https://...`, BROWSER's `open-url`, a session's page) goes to
// that app, localhost included; the pane keeps the local pages it renders
// (file:// pages and about:blank). An agent's `mutible browse` keeps
// local pages (file, localhost, 127.0.0.1, [::1], *.localhost) in the
// agent page, since `mutible page` reads them through the pane, and sends
// any other address to the app. So does the pane itself, for a remote
// address typed in its bar or a link followed in it: while the setting
// names an app, no remote page loads in the pane.
#pragma once

#include <string>
#include <vector>

namespace WebOpenIn {

constexpr const char* kSetting = "browser.open-in";

enum class Kind {
    Pane,       // "" or "mutible": the built-in browser pane, as before
    Default,    // "default": the Mac's default browser
    BundleId,   // "com.google.Chrome"
    Path,       // "/Applications/Google Chrome.app", "~/Applications/X.app"
    Name,       // "Google Chrome", "Firefox" (".app" dropped)
};

struct Choice {
    Kind kind = Kind::Pane;
    std::string value;   // the id, path or name, trimmed; empty for Pane and Default
    bool outside() const { return kind != Kind::Pane; }
};

// The setting's value read. Case does not matter for "mutible" and
// "default"; a value with a slash at its start or "~/" is a path; one
// word of dot-separated parts (at least three, each letters, digits, '-'
// or '_') is a bundle id; anything else is an application's name, with a
// trailing ".app" dropped.
Choice parse(const std::string& value);

// The app as notes name it: "Google Chrome" for the name, "X" for
// ".../X.app", the browser's name for a bundle id this file knows
// (com.google.Chrome is "Google Chrome") else the id, and "the default
// browser". Empty for the pane.
std::string label(const Choice& choice);

// The bundle id of a browser known by name ("Google Chrome", "chrome",
// "Safari", "Firefox", "Microsoft Edge", "edge", "Brave Browser", "brave",
// "Arc", "Chromium"; case and outer spaces ignored), else "".
std::string knownBundleId(const std::string& name);

// Where an application called `name` may be, in the order to look:
// ~/Applications (`home`'s), /Applications, /Applications/Utilities,
// /System/Applications, /System/Applications/Utilities. Then, by
// knownBundleId, wherever the system has it.
std::vector<std::string> appPlaces(const std::string& name, const std::string& home);

// A path as written, with "~/" (or "~" alone) put under `home`.
std::string expandHome(const std::string& path, const std::string& home);

// What asked for an address.
enum class From {
    Outside,   // the user, from anywhere but the pane: links, bookmarks, ports, open-url
    Agent,     // an agent's `mutible browse`
    Pane,      // the pane itself: its address bar, a link followed in a page
};

// Whether `url` goes to the app rather than the pane, by the rule above.
// Only http and https addresses ever go out; the pane keeps the rest.
bool goesOutside(const Choice& choice, const std::string& url, From from);

// The arguments /usr/bin/open takes before the address to open it with
// the app: {"-a", name or path}, {"-b", id}, or none for the default
// browser (and the pane). For the command line's `open-url` when no
// mutible answers.
std::vector<std::string> openArguments(const Choice& choice, const std::string& home);

// ---- Linux (the GTK port's BrowserOpenIn, linux/src): an app there is a
// desktop file, found by its id (GIO's g_desktop_app_info_new), and
// "default" is the desktop's default for https (GIO, else xdg-open). The
// setting is read as above; on Linux a bundle-id-shaped value is a desktop
// file's id (a Flatpak's is "org.mozilla.firefox"), and a value ending in
// ".desktop" is one as written ("google-chrome.desktop", or a path to the
// file).

// Whether a value names a desktop file: it ends in ".desktop" (any case).
bool isDesktopFile(const std::string& value);
// The desktop-file ids to look for, in order, for a name or an id: the
// value itself when it ends in ".desktop"; for an id, the id with
// ".desktop" added, then the Linux ids of the browser this file knows by
// that bundle id; for a name, the Linux ids of the browser this file knows
// by that name ("Google Chrome": google-chrome.desktop,
// com.google.Chrome.desktop, ...), then the name in lower case with its
// spaces as '-' and ".desktop" added ("Brave Browser":
// brave-browser.desktop). None for the pane, the default or a path; no id
// twice.
std::vector<std::string> desktopIds(const Choice& choice);
// Whether an installed application's name (a desktop file's Name=) is the
// app a name choice names: equal with case and outer spaces ignored. False
// for any other kind.
bool namesApplication(const Choice& choice, const std::string& applicationName);
// The program a name choice may be run as when no desktop file answers
// ("firefox", "google-chrome-stable"): the name when it is one word, with
// no slash, and not a desktop file's id; else "".
std::string programName(const Choice& choice);

}  // namespace WebOpenIn
