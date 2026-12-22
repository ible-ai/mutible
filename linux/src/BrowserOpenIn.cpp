// BrowserOpenIn.cpp — see BrowserOpenIn.h.
#include "BrowserOpenIn.h"
#include "Editor.h"
#include "EnvLock.h"

#include <gio/gdesktopappinfo.h>

#include <memory>

namespace BrowserOpenIn {

std::function<std::string()> setting;

namespace {

WebOpenIn::Choice choice() { return WebOpenIn::parse(setting ? setting() : std::string()); }

std::string homeDir() {
    const char* h = g_getenv("HOME");
    return h && *h ? h : (g_get_home_dir() ? g_get_home_dir() : "");
}

// What an app the setting names is: a GIO application, a program run with
// the addresses as its arguments, or the desktop's default browser.
struct Target {
    GAppInfo* app = nullptr;   // owned
    std::string program;
    bool defaultBrowser = false;
    ~Target() {
        if (app) g_object_unref(app);
    }
    bool found() const { return app || !program.empty() || defaultBrowser; }
};

bool isProgram(const std::string& path) {
    return g_file_test(path.c_str(), G_FILE_TEST_IS_EXECUTABLE) &&
           !g_file_test(path.c_str(), G_FILE_TEST_IS_DIR);
}

void find(const WebOpenIn::Choice& c, Target& t) {
    switch (c.kind) {
    case WebOpenIn::Kind::Pane:
        return;
    case WebOpenIn::Kind::Default:
        t.defaultBrowser = true;
        return;
    case WebOpenIn::Kind::Path: {
        const std::string path = WebOpenIn::expandHome(c.value, homeDir());
        if (WebOpenIn::isDesktopFile(path)) {
            if (GDesktopAppInfo* d = g_desktop_app_info_new_from_filename(path.c_str()))
                t.app = G_APP_INFO(d);
        } else if (isProgram(path)) {
            t.program = path;
        }
        return;
    }
    case WebOpenIn::Kind::Name:
    case WebOpenIn::Kind::BundleId:
        break;
    }
    for (const std::string& id : WebOpenIn::desktopIds(c))
        if (GDesktopAppInfo* d = g_desktop_app_info_new(id.c_str())) {
            t.app = G_APP_INFO(d);
            return;
        }
    if (c.kind != WebOpenIn::Kind::Name) return;
    // An installed application by the name its desktop file gives it.
    GList* all = g_app_info_get_all();
    for (GList* l = all; l && !t.app; l = l->next) {
        GAppInfo* a = G_APP_INFO(l->data);
        const char* name = g_app_info_get_name(a);
        const char* shown = g_app_info_get_display_name(a);
        if ((name && WebOpenIn::namesApplication(c, name)) ||
            (shown && WebOpenIn::namesApplication(c, shown)))
            t.app = G_APP_INFO(g_object_ref(a));
    }
    g_list_free_full(all, g_object_unref);
    if (t.app) return;
    // A program on the PATH ("firefox").
    const std::string program = WebOpenIn::programName(c);
    if (program.empty()) return;
    gchar* found;
    {
        EnvLock::EnvRead env;
        found = g_find_program_in_path(program.c_str());
    }
    if (found) t.program = found;
    g_free(found);
}

GAppLaunchContext* launchContext(GtkWindow* parent) {
    GdkDisplay* display = parent ? gtk_widget_get_display(GTK_WIDGET(parent)) : gdk_display_get_default();
    return display ? G_APP_LAUNCH_CONTEXT(gdk_display_get_app_launch_context(display)) : nullptr;
}

// xdg-open, the desktop's own way, when GIO has no default browser.
bool xdgOpen(const std::string& url, std::string* why) {
    const char* argv[] = {"xdg-open", url.c_str(), nullptr};
    GError* err = nullptr;
    const bool ok = g_spawn_async(nullptr, const_cast<char**>(argv), nullptr, G_SPAWN_SEARCH_PATH,
                                  nullptr, nullptr, nullptr, &err);
    if (!ok && why) *why = err ? err->message : "xdg-open could not be run";
    g_clear_error(&err);
    return ok;
}

}  // namespace

bool namesApp() { return choice().outside(); }

std::string appLabel() {
    const WebOpenIn::Choice c = choice();
    return c.outside() ? WebOpenIn::label(c) : std::string();
}

bool goesOutside(const std::string& url, WebOpenIn::From from) {
    return !url.empty() && WebOpenIn::goesOutside(choice(), url, from);
}

bool appFound() {
    const WebOpenIn::Choice c = choice();
    if (!c.outside()) return false;
    Target t;
    find(c, t);
    return t.found();
}

std::vector<std::string> sendOutside(const std::vector<std::string>& urls, WebOpenIn::From from,
                                     GtkWindow* parent,
                                     const std::function<void(const std::string&)>& note) {
    const WebOpenIn::Choice c = choice();
    std::vector<std::string> pane, out;
    for (const std::string& u : urls) {
        if (!u.empty() && WebOpenIn::goesOutside(c, u, from)) out.push_back(u);
        else pane.push_back(u);
    }
    if (out.empty()) return urls;
    const std::string label = WebOpenIn::label(c);
    Target t;
    find(c, t);
    if (!t.found()) {
        if (note)
            note("browser.open-in: \u201c" + label + "\u201d was not found, so the browser pane opened the page");
        return urls;
    }
    std::string why;
    if (t.app) {
        GList* list = nullptr;
        for (const std::string& u : out) list = g_list_append(list, g_strdup(u.c_str()));
        GAppLaunchContext* ctx = launchContext(parent);
        GError* err = nullptr;
        if (!g_app_info_launch_uris(t.app, list, ctx, &err)) why = err ? err->message : "it did not start";
        g_clear_error(&err);
        if (ctx) g_object_unref(ctx);
        g_list_free_full(list, g_free);
    } else if (!t.program.empty()) {
        // The program with every address as an argument, as a browser takes them.
        std::vector<const char*> argv = {t.program.c_str()};
        for (const std::string& u : out) argv.push_back(u.c_str());
        argv.push_back(nullptr);
        GError* err = nullptr;
        if (!g_spawn_async(nullptr, const_cast<char**>(argv.data()), nullptr, G_SPAWN_DEFAULT, nullptr,
                           nullptr, nullptr, &err))
            why = err ? err->message : "it could not be run";
        g_clear_error(&err);
    } else if (Editor::launchUriHook) {
        // The GUI checks' recorder: nothing they do starts another app.
        for (const std::string& u : out) Editor::launchUriHook(u);
    } else {
        GAppLaunchContext* ctx = launchContext(parent);
        for (const std::string& u : out) {
            GError* err = nullptr;
            if (!g_app_info_launch_default_for_uri(u.c_str(), ctx, &err) && !xdgOpen(u, &why) && why.empty())
                why = err ? err->message : "no browser answered";
            g_clear_error(&err);
        }
        if (ctx) g_object_unref(ctx);
    }
    if (!why.empty() && note) note("\u201c" + label + "\u201d did not open the page: " + why);
    return pane;
}

}  // namespace BrowserOpenIn
