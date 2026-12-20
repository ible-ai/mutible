// WebDrive.cpp — see WebDrive.h.
#include "WebDrive.h"

#include <algorithm>
#include <cmath>
#include <sstream>

namespace WebDrive {

namespace {

std::string lower(std::string s) {
    for (char& c : s)
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
    return s;
}

bool startsWith(const std::string& s, const std::string& p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (s[a] == ' ' || s[a] == '\n' || s[a] == '\r' || s[a] == '\t')) a++;
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\n' || s[b - 1] == '\r' || s[b - 1] == '\t'))
        b--;
    return s.substr(a, b - a);
}

std::vector<std::string> words(const std::string& s) {
    std::vector<std::string> out;
    std::istringstream in(s);
    std::string w;
    while (in >> w) out.push_back(w);
    return out;
}

// The tab `tabId` looked for in every window, `body` run with `w` its
// window and `i` its index there; after the loop, `after`.
std::string eachTab(const std::string& tabId, const std::string& body) {
    return "\trepeat with w in windows\n"
           "\t\tset ids to id of tabs of w\n"
           "\t\trepeat with i from 1 to count of ids\n"
           "\t\t\tif (item i of ids as text) is " + quote(tabId) + " then\n" +
           body +
           "\t\t\tend if\n"
           "\t\tend repeat\n"
           "\tend repeat\n";
}

std::string app(const std::string& bundleId) { return "application id " + quote(bundleId); }

}  // namespace

bool chromiumFamily(const std::string& bundleId) {
    const std::string id = lower(trim(bundleId));
    static const char* const kExact[] = {"org.chromium.chromium", "com.vivaldi.vivaldi"};
    for (const char* e : kExact)
        if (id == e) return true;
    // Each with its channels: com.google.Chrome.beta, com.microsoft.edgemac.Dev, ...
    static const char* const kFamilies[] = {"com.google.chrome", "com.microsoft.edgemac",
                                            "com.brave.browser"};
    for (const char* f : kFamilies) {
        const std::string family = f;
        if (id == family || startsWith(id, family + ".")) return true;
    }
    return false;
}

bool drives(Settings::BrowserDrive setting, const std::string& bundleId) {
    if (trim(bundleId).empty()) return false;
    switch (setting) {
    case Settings::BrowserDrive::Off: return false;
    case Settings::BrowserDrive::On: return true;
    case Settings::BrowserDrive::Auto: break;
    }
    return chromiumFamily(bundleId);
}

std::string quote(const std::string& s) {
    std::string out = "\"";
    for (char c : s) {
        if ((unsigned char)c < 0x20 || c == 0x7f) continue;
        if (c == '"' || c == '\\') out += '\\';
        out += c;
    }
    return out + "\"";
}

Bounds toBounds(const Rect& r, double primaryHeight) {
    Bounds b;
    b.left = std::lround(r.x);
    b.right = std::lround(r.x + r.w);
    b.top = std::lround(primaryHeight - (r.y + r.h));
    b.bottom = std::lround(primaryHeight - r.y);
    return b;
}

Bounds beside(const Rect& window, const Rect& visible, double primaryHeight, double paneFraction) {
    if (window.w <= 0 || window.h <= 0) return Bounds();
    Rect r;
    const double right = (visible.x + visible.w) - (window.x + window.w);
    const double left = window.x - visible.x;
    if (right >= kMinWidth) {
        r.x = window.x + window.w;
        r.w = right;
    } else if (left >= kMinWidth) {
        r.x = visible.x;
        r.w = left;
    } else {
        r.w = std::min(window.w, std::max(kMinWidth, window.w * paneFraction));
        r.x = window.x + window.w - r.w;
    }
    // The window's top and bottom, on the screen.
    double bottom = window.y, top = window.y + window.h;
    if (visible.w > 0 && visible.h > 0) {
        bottom = std::max(bottom, visible.y);
        top = std::min(top, visible.y + visible.h);
        if (top - bottom < 200) {   // mostly off the screen: the screen's height
            bottom = visible.y;
            top = visible.y + visible.h;
        }
    }
    r.y = bottom;
    r.h = top - bottom;
    return toBounds(r, primaryHeight);
}

std::string openScript(const Open& o) {
    const std::string a = app(o.bundleId);
    const bool fwd = o.bringForward;
    std::string s;
    s += "set wanted to " + quote(o.tabId) + "\n";
    s += "set address to " + quote(o.url) + "\n";
    s += "set launched to not (" + a + " is running)\n";
    s += "tell " + a + "\n";
    if (!o.tabId.empty()) {
        std::string body = "\t\t\t\tset wid to (id of w as text)\n"
                           "\t\t\t\tset URL of tab i of w to address\n";
        if (fwd)
            body += "\t\t\t\tset active tab index of w to i\n"
                    "\t\t\t\tif minimized of w then set minimized of w to false\n"
                    "\t\t\t\tset index of w to 1\n"
                    "\t\t\t\tactivate\n";
        body += "\t\t\t\treturn \"reused \" & wanted & \" \" & wid\n";
        s += eachTab(o.tabId, body);
    }
    if (o.newWindow) {
        s += "\tset w to make new window\n";
        if (o.bounds.valid())
            s += "\ttry\n\t\tset bounds of w to {" + std::to_string(o.bounds.left) + ", " +
                 std::to_string(o.bounds.top) + ", " + std::to_string(o.bounds.right) + ", " +
                 std::to_string(o.bounds.bottom) + "}\n\tend try\n";
        s += "\tset t to active tab of w\n"
             "\tset URL of t to address\n";
    } else {
        s += "\tset w to missing value\n"
             "\trepeat with x in windows\n"
             "\t\tif mode of x is \"normal\" then\n"
             "\t\t\tset w to contents of x\n"
             "\t\t\texit repeat\n"
             "\t\tend if\n"
             "\tend repeat\n"
             "\tif w is missing value then\n"
             "\t\tset w to make new window\n"
             "\t\tset t to active tab of w\n"
             "\t\tset URL of t to address\n"
             "\telse if launched and (count of tabs of w) is 1 and "
             "(URL of active tab of w contains \"://newtab\") then\n"
             "\t\tset t to active tab of w\n"
             "\t\tset URL of t to address\n"
             "\telse\n";
        if (!fwd) s += "\t\tset shown to active tab index of w\n";
        s += "\t\tset t to make new tab at end of tabs of w with properties {URL:address}\n";
        if (!fwd) s += "\t\tset active tab index of w to shown\n";
        s += "\tend if\n";
    }
    s += "\tset tid to (id of t as text)\n"
         "\tset wid to (id of w as text)\n";
    if (fwd)
        s += "\tif minimized of w then set minimized of w to false\n"
             "\tset index of w to 1\n"
             "\tactivate\n";
    s += "\treturn \"opened \" & tid & \" \" & wid\n";
    s += "end tell\n";
    return s;
}

Opened parseOpened(const std::string& answer) {
    Opened o;
    const std::vector<std::string> w = words(answer);
    if (w.size() != 3 || (w[0] != "opened" && w[0] != "reused")) return o;
    o.ok = true;
    o.reused = w[0] == "reused";
    o.tabId = w[1];
    o.windowId = w[2];
    return o;
}

std::string locateScript(const std::string& bundleId, const std::string& tabId) {
    const std::string a = app(bundleId);
    return "if not (" + a + " is running) then return \"gone\"\n"
           "with timeout of 20 seconds\n"
           "tell " + a + "\n" +
           eachTab(tabId, "\t\t\t\treturn \"at \" & (URL of tab i of w)\n") +
           "end tell\n"
           "end timeout\n"
           "return \"gone\"\n";
}

Located parseLocated(const std::string& answer) {
    Located l;
    const std::string a = trim(answer);
    if (a == "gone") {
        l.gone = true;
        l.ok = true;
    } else if (startsWith(a, "at ")) {
        l.ok = true;
        l.url = trim(a.substr(3));
    }
    return l;
}

std::string reloadScript(const std::string& bundleId, const std::string& tabId) {
    const std::string a = app(bundleId);
    return "if not (" + a + " is running) then return \"gone\"\n"
           "with timeout of 20 seconds\n"
           "tell " + a + "\n" +
           eachTab(tabId, "\t\t\t\treload tab i of w\n"
                          "\t\t\t\treturn \"reloaded\"\n") +
           "end tell\n"
           "end timeout\n"
           "return \"gone\"\n";
}

bool parseReloaded(const std::string& answer) { return trim(answer) == "reloaded"; }

Failure classify(int n) {
    switch (n) {
    case 0: return Failure::None;
    case -1743:    // errAEEventNotPermitted: the user said no, or policy
    case -1744:    // errAEEventWouldRequireUserConsent
    case -10004:   // errAEPrivilegeError
        return Failure::Refused;
    case -2740:    // a syntax error: the terms are not the app's
    case -2741:
    case -1708:    // errAEEventNotHandled: "doesn't understand"
        return Failure::NotScriptable;
    case -1712:    // errAETimeout
    case -600:     // procNotFound: it quit
    case -609:     // connectionInvalid
    case -903:     // noPortErr
        return Failure::NoAnswer;
    default: return Failure::Other;
    }
}

bool stopsDriving(Failure f) { return f == Failure::Refused || f == Failure::NotScriptable; }

std::string failureNote(Failure f, const std::string& label) {
    const std::string app = "“" + label + "”";
    switch (f) {
    case Failure::None: return "";
    case Failure::Refused:
        return "browser.open-in: macOS did not let mutible control " + app +
               ", so pages open in new tabs; allow it in System Settings > Privacy & "
               "Security > Automation";
    case Failure::NotScriptable:
        return "browser.open-in: " + app +
               " cannot be driven by AppleScript, so pages open in new tabs";
    case Failure::NoAnswer:
        return "browser.open-in: " + app + " did not answer in time, so the page opened in a new tab";
    case Failure::Other:
        return "browser.open-in: " + app + " did not take the page by AppleScript, so it opened "
               "in a new tab";
    }
    return "";
}

std::string pageAddress(const std::string& url) {
    std::string u = url.substr(0, url.find('#'));
    const size_t sep = u.find("://");
    if (sep == std::string::npos) return u;
    const size_t pathAt = u.find_first_of("/?", sep + 3);
    std::string head = lower(u.substr(0, pathAt));
    std::string rest = pathAt == std::string::npos ? "" : u.substr(pathAt);
    if (rest.empty() || rest[0] == '?') rest = "/" + rest;
    return head + rest;
}

// ------------------------------------------------------------- Tabs

const Tabs::Entry* Tabs::find(const std::string& workspace, Role role,
                              const std::string& bundleId) const {
    for (const Entry& e : entries_)
        if (e.workspace == workspace && e.role == role && e.bundleId == bundleId) return &e;
    return nullptr;
}

const Tabs::Entry* Tabs::byTab(const std::string& tabId) const {
    for (const Entry& e : entries_)
        if (e.tabId == tabId) return &e;
    return nullptr;
}

void Tabs::opened(const std::string& workspace, Role role, const std::string& bundleId,
                  const Opened& o, const std::string& url) {
    if (!o.ok || o.tabId.empty()) return;
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&](const Entry& e) {
                                      return (e.tabId == o.tabId && e.bundleId == bundleId) ||
                                             (e.workspace == workspace && e.role == role &&
                                              e.bundleId == bundleId);
                                  }),
                   entries_.end());
    Entry e;
    e.workspace = workspace;
    e.role = role;
    e.bundleId = bundleId;
    e.tabId = o.tabId;
    e.windowId = o.windowId;
    e.url = url;
    e.page = PageReload::describe(url, {});
    entries_.push_back(e);
}

bool Tabs::seen(const std::string& tabId, const std::string& url,
                const std::vector<std::string>& resources) {
    for (Entry& e : entries_)
        if (e.tabId == tabId) {
            e.url = url;
            e.page = PageReload::describe(url, resources);
            return true;
        }
    return false;
}

void Tabs::forget(const std::string& tabId) {
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&](const Entry& e) { return e.tabId == tabId; }),
                   entries_.end());
}

void Tabs::forgetApp(const std::string& bundleId) {
    entries_.erase(std::remove_if(entries_.begin(), entries_.end(),
                                  [&](const Entry& e) { return e.bundleId == bundleId; }),
                   entries_.end());
}

std::vector<std::string> Tabs::watchFolders() const {
    std::vector<std::string> all;
    for (const Entry& e : entries_) {
        const std::vector<std::string> f = PageReload::watchFolders(e.page, e.workspace);
        all.insert(all.end(), f.begin(), f.end());
    }
    return PageReload::mergeFolders(all);
}

std::vector<std::string> Tabs::toLocate(const std::vector<std::string>& paths) const {
    std::vector<std::string> out;
    for (const Entry& e : entries_)
        for (const std::string& p : paths)
            if (PageReload::mayMatter(e.page, p, e.workspace)) {
                out.push_back(e.tabId);
                break;
            }
    return out;
}

bool Tabs::reloadsFor(const std::string& tabId, const std::vector<std::string>& paths) const {
    const Entry* e = byTab(tabId);
    if (!e) return false;
    for (const std::string& p : paths)
        if (PageReload::reloads(e->page, p, e->workspace)) return true;
    return false;
}

// ---------------------------------------------------------- Session

bool Session::driving(Settings::BrowserDrive setting, const std::string& bundleId) const {
    if (!drives(setting, bundleId)) return false;
    for (const auto& s : stopped_)
        if (s.first == bundleId) return false;
    return true;
}

Open Session::request(const std::string& workspace, Role role, const std::string& bundleId,
                      const std::string& url, bool placeBeside, const Bounds& bounds) const {
    Open o;
    o.bundleId = bundleId;
    o.url = url;
    if (const Tabs::Entry* e = tabs.find(workspace, role, bundleId)) o.tabId = e->tabId;
    o.bringForward = role == Role::User;
    o.newWindow = placeBeside;
    if (placeBeside) o.bounds = bounds;
    return o;
}

std::string Session::noteOnce(const std::string& bundleId, Failure f, const std::string& label) {
    const std::string key = bundleId + "\n" + std::to_string((int)f);
    if (std::find(noted_.begin(), noted_.end(), key) != noted_.end()) return "";
    noted_.push_back(key);
    return failureNote(f, label);
}

std::string Session::failed(const std::string& bundleId, int errorNumber, const std::string& label,
                            bool say) {
    const Failure f = classify(errorNumber);
    if (f == Failure::None) return "";
    if (stopsDriving(f)) {
        bool already = false;
        for (const auto& s : stopped_)
            if (s.first == bundleId) already = true;
        if (!already) stopped_.push_back({bundleId, f});
        tabs.forgetApp(bundleId);
    }
    return say ? noteOnce(bundleId, f, label) : "";
}

std::string Session::stoppedNote(const std::string& bundleId, const std::string& label) {
    for (const auto& s : stopped_)
        if (s.first == bundleId) return noteOnce(bundleId, s.second, label);
    return "";
}

Session::Outcome Session::finished(const std::string& workspace, Role role, const Open& sent,
                                   const std::string& answer, int errorNumber,
                                   const std::string& label) {
    Outcome out;
    if (errorNumber == 0) {
        // It ran: the page is open, whether or not the answer reads.
        tabs.opened(workspace, role, sent.bundleId, parseOpened(answer), sent.url);
        return out;
    }
    out.plainOpen = true;
    out.note = failed(sent.bundleId, errorNumber, label);
    return out;
}

void Session::settingsChanged() {
    stopped_.clear();
    noted_.clear();
}

}  // namespace WebDrive
