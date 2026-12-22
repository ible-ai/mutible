// BrowserOpenIn.h — browser.open-in in the GTK port (the Mac's
// mac/src/BrowserOpenIn.h): the one place a web address mutible opens is
// sent to another browser application (a centrally managed Google Chrome,
// say) instead of the browser pane. The core says which addresses go and
// reads the setting (WebOpenIn.h has the rule); this finds the app and
// hands them to it. Every caller that would put an address in the pane
// asks here first and gives the pane only what comes back (main.cpp's
// paneAddressesOf):
//
//   - terminal and Markdown links, the Processes panel's localhost pages
//     and BROWSER's `mutible open-url` (openLink), bookmarks from the
//     tree, the menus and Open All in Browser Tabs, the session's page
//     (showWebAddresses), `mutible https://...` from outside (which then
//     makes no window), and Show Session in Browser;
//   - the `browse` control command (an agent's page: only pages that are
//     not local go, From::Agent);
//   - the pane itself: an address typed in its bar, and a link followed in
//     one of its pages (Browser::leaves, From::Pane).
//
// Where the app is, looked up at each open, so installing it needs no
// relaunch: "default" is the desktop's default for https
// (g_app_info_launch_default_for_uri, else xdg-open); a desktop file's id,
// a name or a bundle id as desktop ids (WebOpenIn::desktopIds, through
// g_desktop_app_info_new), then a name as an installed application's name
// (g_app_info_get_all) and as a program on the PATH
// (WebOpenIn::programName); a path to a .desktop file, or to a program,
// which is run with the addresses as its arguments. An app that cannot be
// found leaves every address to the pane, and `note` says so; one that
// fails to start is said through `note` too.
//
// The Mac's driving of the Chromium family by AppleScript
// (browser.open-in.drive and .place) has no Linux equal and stays the
// Mac's: on Linux every address opens as a new tab of the app's choosing.
#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <string>
#include <vector>

#include "WebOpenIn.h"

namespace BrowserOpenIn {

// The setting as it is now (main.cpp: Settings::browserOpenIn).
extern std::function<std::string()> setting;

// Whether the setting names an app at all.
bool namesApp();
// The app as notes name it ("Google Chrome"); "" while the pane takes
// everything.
std::string appLabel();
// Whether `url` would go to the app, without looking the app up.
bool goesOutside(const std::string& url, WebOpenIn::From from);
// Whether the app the setting names can be found now (always for
// "default").
bool appFound();

// Of `urls`, those the pane is to take; the others went to the app (or,
// when the app is missing, none did and `note` was told). `parent` is the
// window that asked, null for none (its display's launch context).
std::vector<std::string> sendOutside(const std::vector<std::string>& urls, WebOpenIn::From from,
                                     GtkWindow* parent,
                                     const std::function<void(const std::string&)>& note);

}  // namespace BrowserOpenIn
