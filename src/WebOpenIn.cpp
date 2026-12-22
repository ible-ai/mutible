// WebOpenIn.cpp — browser.open-in read and applied (WebOpenIn.h).
#include "WebOpenIn.h"

#include "PageCheck.h"

#include <cctype>

namespace WebOpenIn {

namespace {

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && std::isspace((unsigned char)s[a])) a++;
    while (b > a && std::isspace((unsigned char)s[b - 1])) b--;
    return s.substr(a, b - a);
}

std::string lower(std::string s) {
    for (char& c : s) c = (char)std::tolower((unsigned char)c);
    return s;
}

bool endsWith(const std::string& s, const std::string& end) {
    return s.size() >= end.size() && s.compare(s.size() - end.size(), end.size(), end) == 0;
}

// "com.google.Chrome": three or more parts, each of letters, digits, '-'
// and '_', no spaces.
bool looksLikeBundleId(const std::string& s) {
    int parts = 1;
    size_t partLength = 0;
    for (char c : s) {
        if (c == '.') {
            if (partLength == 0) return false;
            parts++;
            partLength = 0;
        } else if (std::isalnum((unsigned char)c) || c == '-' || c == '_') {
            partLength++;
        } else {
            return false;
        }
    }
    return partLength > 0 && parts >= 3;
}

struct Known {
    const char* names[3];   // lowercase, the app's own name first
    const char* label;
    const char* bundleId;
    // Its desktop files on Linux, the distributions' packages first, then
    // Flatpak's and Snap's (none for a browser with no Linux build).
    const char* desktopIds[5];
};

const Known kKnown[] = {
    {{"google chrome", "chrome", nullptr}, "Google Chrome", "com.google.Chrome",
     {"google-chrome.desktop", "google-chrome-stable.desktop", "com.google.Chrome.desktop", nullptr,
      nullptr}},
    {{"safari", nullptr, nullptr}, "Safari", "com.apple.Safari", {nullptr}},
    {{"firefox", nullptr, nullptr}, "Firefox", "org.mozilla.firefox",
     {"firefox.desktop", "firefox-esr.desktop", "org.mozilla.firefox.desktop",
      "firefox_firefox.desktop", nullptr}},
    {{"microsoft edge", "edge", nullptr}, "Microsoft Edge", "com.microsoft.edgemac",
     {"microsoft-edge.desktop", "microsoft-edge-stable.desktop", "com.microsoft.Edge.desktop",
      nullptr, nullptr}},
    {{"brave browser", "brave", nullptr}, "Brave Browser", "com.brave.Browser",
     {"brave-browser.desktop", "com.brave.Browser.desktop", "brave_brave.desktop", nullptr,
      nullptr}},
    {{"arc", nullptr, nullptr}, "Arc", "company.thebrowser.Browser", {nullptr}},
    {{"chromium", nullptr, nullptr}, "Chromium", "org.chromium.Chromium",
     {"chromium.desktop", "chromium-browser.desktop", "org.chromium.Chromium.desktop",
      "chromium_chromium.desktop", nullptr}},
};

// The known browser a desktop file's id belongs to, or null.
const Known* knownByDesktopId(const std::string& id) {
    const std::string l = lower(id);
    for (const Known& k : kKnown)
        for (const char* d : k.desktopIds)
            if (d && l == lower(d)) return &k;
    return nullptr;
}

bool isWebAddress(const std::string& url) {
    const std::string l = lower(url.substr(0, 8));
    return l.rfind("http://", 0) == 0 || l.rfind("https://", 0) == 0;
}

}  // namespace

Choice parse(const std::string& value) {
    Choice c;
    std::string v = trim(value);
    const std::string l = lower(v);
    if (v.empty() || l == "mutible") return c;
    if (l == "default") {
        c.kind = Kind::Default;
        return c;
    }
    if (v[0] == '/' || v == "~" || v.rfind("~/", 0) == 0) {
        while (v.size() > 1 && v.back() == '/') v.pop_back();
        c.kind = Kind::Path;
        c.value = v;
        return c;
    }
    if (looksLikeBundleId(v) && !endsWith(l, ".app")) {
        c.kind = Kind::BundleId;
        c.value = v;
        return c;
    }
    if (endsWith(l, ".app")) v = trim(v.substr(0, v.size() - 4));
    if (v.empty()) return c;
    c.kind = Kind::Name;
    c.value = v;
    return c;
}

std::string label(const Choice& choice) {
    switch (choice.kind) {
    case Kind::Pane: return "";
    case Kind::Default: return "the default browser";
    case Kind::Name:
    case Kind::BundleId: {
        // A desktop file's id (Linux): its browser's name, else the id
        // without ".desktop".
        if (isDesktopFile(choice.value)) {
            if (const Known* k = knownByDesktopId(choice.value)) return k->label;
            return choice.value.substr(0, choice.value.size() - 8);
        }
        if (choice.kind == Kind::Name) return choice.value;
        for (const Known& k : kKnown)
            if (lower(choice.value) == lower(k.bundleId)) return k.label;
        return choice.value;
    }
    case Kind::Path: {
        std::string name = choice.value.substr(choice.value.rfind('/') + 1);
        if (endsWith(lower(name), ".app")) name = name.substr(0, name.size() - 4);
        else if (isDesktopFile(name)) {
            if (const Known* k = knownByDesktopId(name)) return k->label;
            name = name.substr(0, name.size() - 8);
        }
        return name.empty() ? choice.value : name;
    }
    }
    return "";
}

std::string knownBundleId(const std::string& name) {
    const std::string l = lower(trim(name));
    for (const Known& k : kKnown)
        for (const char* n : k.names)
            if (n && l == n) return k.bundleId;
    return "";
}

std::vector<std::string> appPlaces(const std::string& name, const std::string& home) {
    std::vector<std::string> out;
    const std::string app = trim(name) + ".app";
    if (trim(name).empty() || name.find('/') != std::string::npos) return out;
    if (!home.empty()) out.push_back(home + (endsWith(home, "/") ? "" : "/") + "Applications/" + app);
    for (const char* dir : {"/Applications/", "/Applications/Utilities/", "/System/Applications/",
                            "/System/Applications/Utilities/"})
        out.push_back(dir + app);
    return out;
}

std::string expandHome(const std::string& path, const std::string& home) {
    if (path == "~") return home;
    if (path.rfind("~/", 0) == 0 && !home.empty())
        return home + (endsWith(home, "/") ? "" : "/") + path.substr(2);
    return path;
}

bool goesOutside(const Choice& choice, const std::string& url, From from) {
    if (!choice.outside() || !isWebAddress(url)) return false;
    if (from == From::Outside) return true;
    return !PageCheck::isLocalAddress(url);
}

std::vector<std::string> openArguments(const Choice& choice, const std::string& home) {
    switch (choice.kind) {
    case Kind::Name: return {"-a", choice.value};
    case Kind::Path: return {"-a", expandHome(choice.value, home)};
    case Kind::BundleId: return {"-b", choice.value};
    case Kind::Pane:
    case Kind::Default: return {};
    }
    return {};
}

bool isDesktopFile(const std::string& value) {
    return value.size() > 8 && endsWith(lower(value), ".desktop");
}

std::vector<std::string> desktopIds(const Choice& choice) {
    std::vector<std::string> out;
    auto add = [&out](const std::string& id) {
        if (id.empty()) return;
        for (const std::string& o : out)
            if (o == id) return;
        out.push_back(id);
    };
    if (choice.kind != Kind::Name && choice.kind != Kind::BundleId) return out;
    const std::string v = trim(choice.value);
    if (v.empty()) return out;
    if (isDesktopFile(v)) {
        if (v.find('/') == std::string::npos) add(v);
        return out;
    }
    if (choice.kind == Kind::BundleId) {
        add(v + ".desktop");
        for (const Known& k : kKnown)
            if (lower(v) == lower(k.bundleId))
                for (const char* d : k.desktopIds)
                    if (d) add(d);
        return out;
    }
    const std::string bundle = knownBundleId(v);
    for (const Known& k : kKnown)
        if (!bundle.empty() && bundle == k.bundleId)
            for (const char* d : k.desktopIds)
                if (d) add(d);
    if (v.find('/') != std::string::npos) return out;
    std::string guess = lower(v);
    for (char& c : guess)
        if (std::isspace((unsigned char)c)) c = '-';
    add(guess + ".desktop");
    return out;
}

bool namesApplication(const Choice& choice, const std::string& applicationName) {
    if (choice.kind != Kind::Name) return false;
    const std::string want = lower(trim(choice.value)), have = lower(trim(applicationName));
    return !want.empty() && want == have;
}

std::string programName(const Choice& choice) {
    if (choice.kind != Kind::Name) return "";
    const std::string v = trim(choice.value);
    if (v.empty() || isDesktopFile(v) || v.find('/') != std::string::npos) return "";
    for (char c : v)
        if (std::isspace((unsigned char)c)) return "";
    return v;
}

}  // namespace WebOpenIn
