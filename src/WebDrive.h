// WebDrive.h — browser.open-in's browser driven through its AppleScript
// dictionary (browser.open-in.drive), so the pages a window sends out
// share one tab of the browser rather than a new tab each, that tab
// reloads when the files its page follows change, and a window it opens
// can sit beside mutible's. Pure C++, no I/O: which apps are driven, the
// AppleScript text, what the scripts answered, the window's place, and
// which tab is whose. The Mac only runs the scripts
// (mac/src/BrowserDriver.h); WebOpenIn.h still says which addresses go out.
//
// The dictionary is the Chromium family's (Google Chrome, Chromium,
// Microsoft Edge, Brave, Vivaldi): windows with an id, an index, bounds,
// mode ("normal" or "incognito") and an active tab index; tabs with an
// id, a URL and `reload`. Ids are text in Chrome's dictionary and were
// numbers in older ones, so every comparison is made as text. `execute
// javascript` is not used: policy often turns it off.
//
// One tab per window and role: the first address a window sends out opens
// a tab (a window of its own with browser.open-in.place = beside) and its
// id is kept; later ones load in that tab and bring it forward; a tab the
// user closed is replaced by a fresh one. An agent's pages (`mutible
// browse`) have a tab of their own beside the user's, loaded without
// bringing the browser forward or changing the tab on show.
//
// Reloading: a page from this Mac's own server follows its files as the
// pane's do (PageReload.h), its resources read from its HTML. When a file
// that may matter changes, the tab is asked where it is (locateScript):
// still there, or moved to another local page (which is then described
// instead), it reloads when PageReload says the change touches it; gone,
// it is forgotten.
//
// Refused (the user declined the Automation prompt, or a policy blocks
// Apple Events) or not scriptable, driving stops for that app until the
// settings change, and each address opens as a plain open does; the
// status bar says so once.
#pragma once

#include <string>
#include <vector>

#include "PageReload.h"
#include "Settings.h"

namespace WebDrive {

// The Chromium family, by bundle id: Google Chrome and its Beta, Dev and
// Canary, Chromium, Microsoft Edge and its channels, Brave and its
// channels, Vivaldi. Case does not matter.
bool chromiumFamily(const std::string& bundleId);

// Whether the app is driven: Auto for the Chromium family, On for any app
// with a bundle id, Off never.
bool drives(Settings::BrowserDrive setting, const std::string& bundleId);

// An AppleScript string literal: quoted, with '"' and '\' escaped and
// control characters dropped.
std::string quote(const std::string& s);

// What asked for a page: the user (from anywhere) or an agent.
enum class Role { User, Agent };

// A rectangle in Cocoa's coordinates (points, the origin at the primary
// screen's bottom left, y up).
struct Rect {
    double x = 0, y = 0, w = 0, h = 0;
};

// A window's bounds as AppleScript gives them: {left, top, right,
// bottom}, the origin at the primary screen's top left, y down.
struct Bounds {
    long left = 0, top = 0, right = 0, bottom = 0;
    bool valid() const { return right > left && bottom > top; }
};

// `r` in AppleScript's coordinates; `primaryHeight` is the primary
// screen's height.
Bounds toBounds(const Rect& r, double primaryHeight);

// The narrowest a browser window is put beside mutible's.
constexpr double kMinWidth = 480;

// Where the browser's window goes beside mutible's `window`, on the screen
// whose usable area (without the menu bar and the Dock) is `visible`: the
// room to its right when that is kMinWidth or more, else the room to its
// left, else over the right part of `window` where the browser pane would
// be (`paneFraction` of it, kMinWidth at least). The window's top and
// bottom, kept on the screen. Invalid bounds for an empty window.
Bounds beside(const Rect& window, const Rect& visible, double primaryHeight,
              double paneFraction = 0.45);

// What to open: `url` in the app `bundleId`, in the tab `tabId` while it
// is there, else a new one.
struct Open {
    std::string bundleId;
    std::string url;
    std::string tabId;        // the window's tab; "" for none yet
    bool bringForward = true; // the user's: the tab shown, the app brought forward
    bool newWindow = false;   // a new tab gets a window of its own
    Bounds bounds;            // where that window goes, when valid
};

// The script for `open`. Its answer is "reused TAB WINDOW" or "opened TAB
// WINDOW" (parseOpened). A browser not running is started by it; one just
// started has its blank new tab used rather than another made. A new tab
// goes in the front normal (not incognito) window, or a new window.
std::string openScript(const Open& open);

struct Opened {
    bool ok = false;
    bool reused = false;
    std::string tabId, windowId;
};
Opened parseOpened(const std::string& answer);

// Where the tab `tabId` is: "at URL", or "gone" when it was closed or the
// browser is not running (which it does not start). parseLocated.
std::string locateScript(const std::string& bundleId, const std::string& tabId);
struct Located {
    bool gone = false;
    bool ok = false;
    std::string url;
};
Located parseLocated(const std::string& answer);

// Reloads the tab `tabId`: "reloaded", or "gone" (as locateScript). The
// browser keeps the page's place.
std::string reloadScript(const std::string& bundleId, const std::string& tabId);
bool parseReloaded(const std::string& answer);

// Why a script failed, from AppleScript's error number.
enum class Failure {
    None,
    Refused,         // -1743, -1744, -10004: the Automation prompt declined, or policy
    NotScriptable,   // -2740, -2741, -1708: no dictionary, so no such terms
    NoAnswer,        // -1712, -600, -609, -903: timed out, quit, not answering
    Other,           // anything else: a tab closed mid-script, say
};
Failure classify(int errorNumber);

// Whether a failure stops driving the app (until the settings change).
bool stopsDriving(Failure f);

// The status bar's line for a failure (`label`: "Google Chrome"); "" for
// None.
std::string failureNote(Failure f, const std::string& label);

// An address as the same page: the scheme and host in lowercase, an
// empty path as "/", the fragment dropped. "http://Localhost:5173#x" and
// "http://localhost:5173/" are the same page.
std::string pageAddress(const std::string& url);

// Each window's tabs, by workspace (the window's folder, "" for none) and
// role, with the page each shows as PageReload describes it.
class Tabs {
public:
    struct Entry {
        std::string workspace;
        Role role = Role::User;
        std::string bundleId;
        std::string tabId, windowId;
        std::string url;          // the page it was last seen at
        PageReload::Page page;    // `url` described
    };

    // The tab for the workspace and role in `bundleId`, or null.
    const Entry* find(const std::string& workspace, Role role, const std::string& bundleId) const;
    // The tab `tabId` (of any workspace), or null.
    const Entry* byTab(const std::string& tabId) const;

    // An address opened (or loaded again) in tab `tabId` for the workspace
    // and role: kept, its page described from the address alone. A tab of
    // another workspace that was given the same id is let go.
    void opened(const std::string& workspace, Role role, const std::string& bundleId,
                const Opened& opened, const std::string& url);
    // The tab seen at `url`, with what that page loads (`resources`, as
    // htmlResources reads them): described again. False when no tab has
    // that id.
    bool seen(const std::string& tabId, const std::string& url,
              const std::vector<std::string>& resources);
    void forget(const std::string& tabId);
    // Every tab of `bundleId` let go (driving it stopped), or every one.
    void forgetApp(const std::string& bundleId);
    void clear() { entries_.clear(); }
    size_t size() const { return entries_.size(); }
    const std::vector<Entry>& entries() const { return entries_; }

    // The folders to watch for every tab's page (PageReload::watchFolders
    // with the workspace as the root), merged.
    std::vector<std::string> watchFolders() const;
    // The tabs to ask where they are after `paths` changed: each whose
    // page those changes may matter to (PageReload::mayMatter).
    std::vector<std::string> toLocate(const std::vector<std::string>& paths) const;
    // Whether `tabId`'s page, as last seen, reloads for one of `paths`.
    bool reloadsFor(const std::string& tabId, const std::vector<std::string>& paths) const;

private:
    std::vector<Entry> entries_;
};

// The session's state on one Mac: the tabs, the apps driving stopped for,
// and the notes already said.
class Session {
public:
    Tabs tabs;

    // Whether to drive `bundleId` now, by the setting and what happened.
    bool driving(Settings::BrowserDrive setting, const std::string& bundleId) const;

    // What to send for `url` from the workspace and role.
    Open request(const std::string& workspace, Role role, const std::string& bundleId,
                 const std::string& url, bool placeBeside, const Bounds& bounds) const;

    // What the open script answered (`errorNumber` 0 when it ran). Kept in
    // the tabs on success; on failure, driving stops when it should.
    // `note` gets the status bar's line the first time a failure of that
    // kind is met for the app, "" after; `plainOpen` says the address must
    // still be opened the plain way.
    struct Outcome {
        bool plainOpen = false;
        std::string note;
    };
    Outcome finished(const std::string& workspace, Role role, const Open& sent,
                     const std::string& answer, int errorNumber, const std::string& label);
    // A script failed: driving stops when it should, and the note is as
    // finished()'s. With `say` false (a reload, which no window asked
    // for) nothing is said now; stoppedNote says it at the next address.
    std::string failed(const std::string& bundleId, int errorNumber, const std::string& label,
                       bool say = true);
    // Why driving `bundleId` stopped, said once: "" when it has not, or
    // when it was said already.
    std::string stoppedNote(const std::string& bundleId, const std::string& label);

    // The settings changed: driving may be tried again, and the notes said
    // again.
    void settingsChanged();

private:
    std::vector<std::pair<std::string, Failure>> stopped_;   // bundle id, why
    std::vector<std::string> noted_;     // "bundle id\nfailure"
    std::string noteOnce(const std::string& bundleId, Failure f, const std::string& label);
};

}  // namespace WebDrive
