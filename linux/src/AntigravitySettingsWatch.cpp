// AntigravitySettingsWatch.cpp — see AntigravitySettingsWatch.h.
#include "AntigravitySettingsWatch.h"

#include <gio/gio.h>
#include <sys/stat.h>

#include <map>

#include "AgentModel.h"

namespace AntigravitySettingsWatch {
namespace {

const off_t kMostRead = 4 << 20;

struct Watch {
    bool made = false;
    std::string folder, path, watchedFolder;
    AntigravityGrants::Rules rules;
    GFileMonitor* file = nullptr;
    GFileMonitor* dir = nullptr;
    guint queued = 0;
    // The file as last read: its inode, size and time, so the events of a
    // busy folder (agy's own files beside it) read it only when it moved.
    struct stat seen {};
    bool seenFile = false;
    std::map<int, std::function<void()>> listeners;
    int nextId = 1;
};

Watch& W() {
    static Watch w;
    return w;
}

void point() {
    Watch& w = W();
    w.folder = AgentModel::defaultAntigravityDir();
    w.path = w.folder.empty() ? std::string() : w.folder + "/settings.json";
}

AntigravityGrants::Rules readRules() {
    Watch& w = W();
    struct stat st {};
    w.seenFile = !w.path.empty() && stat(w.path.c_str(), &st) == 0;
    w.seen = w.seenFile ? st : (struct stat){};
    if (!w.seenFile || !S_ISREG(st.st_mode) || st.st_size > kMostRead) return {};
    gchar* text = nullptr;
    gsize len = 0;
    if (!g_file_get_contents(w.path.c_str(), &text, &len, nullptr)) return {};
    AntigravityGrants::Rules r = AntigravityGrants::parseSettings(std::string(text, len));
    g_free(text);
    return r;
}

bool fileMoved() {
    Watch& w = W();
    struct stat st {};
    const bool there = !w.path.empty() && stat(w.path.c_str(), &st) == 0;
    if (there != w.seenFile) return true;
    if (!there) return false;
    return st.st_ino != w.seen.st_ino || st.st_dev != w.seen.st_dev || st.st_size != w.seen.st_size ||
           st.st_mtim.tv_sec != w.seen.st_mtim.tv_sec || st.st_mtim.tv_nsec != w.seen.st_mtim.tv_nsec;
}

std::string nearestFolder() {
    Watch& w = W();
    std::string dir = w.path;
    const size_t slash = dir.rfind('/');
    dir = slash == std::string::npos ? std::string() : dir.substr(0, slash);
    while (dir.size() > 1 && !g_file_test(dir.c_str(), G_FILE_TEST_IS_DIR)) {
        const size_t s = dir.rfind('/');
        dir = s == std::string::npos || s == 0 ? std::string("/") : dir.substr(0, s);
    }
    return dir;
}

void tell() {
    // A copy: a listener may stop listening.
    std::map<int, std::function<void()>> now = W().listeners;
    for (auto& [id, fn] : now)
        if (fn) fn();
}

void arm();

gboolean rereadLater(gpointer) {
    W().queued = 0;
    reread();
    return G_SOURCE_REMOVE;
}

// Several events of one save are read once, a moment later.
void somethingMoved(GFileMonitor*, GFile*, GFile*, GFileMonitorEvent, gpointer) {
    Watch& w = W();
    if (!w.queued) w.queued = g_timeout_add(150, rereadLater, nullptr);
}

void disarm() {
    Watch& w = W();
    for (GFileMonitor** m : {&w.file, &w.dir})
        if (*m) {
            g_signal_handlers_disconnect_by_func(*m, (gpointer)somethingMoved, nullptr);
            g_file_monitor_cancel(*m);
            g_object_unref(*m);
            *m = nullptr;
        }
}

GFileMonitor* watch(const std::string& path, bool folder) {
    GFile* f = g_file_new_for_path(path.c_str());
    GFileMonitor* m = folder ? g_file_monitor_directory(f, G_FILE_MONITOR_WATCH_MOVES, nullptr, nullptr)
                             : g_file_monitor_file(f, G_FILE_MONITOR_WATCH_MOVES, nullptr, nullptr);
    g_object_unref(f);
    if (m) g_signal_connect(m, "changed", G_CALLBACK(somethingMoved), nullptr);
    return m;
}

// The file, whether or not it is there (inotify watches its folder for it),
// and the nearest folder above it that is.
void arm() {
    Watch& w = W();
    disarm();
    w.watchedFolder.clear();
    if (w.path.empty()) return;
    w.file = watch(w.path, false);
    const std::string dir = nearestFolder();
    if (!dir.empty()) w.dir = watch(dir, true);
    if (w.dir) w.watchedFolder = dir;
}

void make() {
    Watch& w = W();
    if (w.made) return;
    w.made = true;
    point();
    w.rules = readRules();
    arm();
}

}  // namespace

const std::string& folder() {
    make();
    return W().folder;
}

const std::string& path() {
    make();
    return W().path;
}

const AntigravityGrants::Rules& rules() {
    make();
    return W().rules;
}

void reread() {
    Watch& w = W();
    if (!w.made) {
        make();
        tell();
        return;
    }
    if (!fileMoved()) {
        if (nearestFolder() != w.watchedFolder) arm();
        return;
    }
    AntigravityGrants::Rules now = readRules();
    arm();
    if (now == w.rules) return;
    w.rules = std::move(now);
    tell();
}

void homeMayHaveMoved() {
    Watch& w = W();
    if (!w.made || AgentModel::defaultAntigravityDir() == w.folder) return;
    point();
    w.rules = readRules();
    arm();
    tell();
}

int listen(std::function<void()> fn) {
    Watch& w = W();
    const int id = w.nextId++;
    w.listeners[id] = std::move(fn);
    return id;
}

void unlisten(int id) { W().listeners.erase(id); }

}  // namespace AntigravitySettingsWatch
