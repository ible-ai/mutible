// ScratchWorkspace.cpp — temporary workspaces' rules (see the header).
#include "ScratchWorkspace.h"

#include "DockItems.h"

#include <algorithm>
#include <cstdio>

namespace Scratch {

namespace {
std::string trimSlash(std::string s) {
    while (s.size() > 1 && s.back() == '/') s.pop_back();
    return s;
}
std::string parentOf(const std::string &p) {
    const size_t slash = p.rfind('/');
    if (slash == std::string::npos) return "";
    return slash == 0 ? "/" : p.substr(0, slash);
}
std::string lastPart(const std::string &p) {
    const size_t slash = p.rfind('/');
    return slash == std::string::npos ? p : p.substr(slash + 1);
}
}  // namespace

std::string newFolderName(const std::tm &t, const std::function<bool(const std::string &)> &taken) {
    char base[32];
    std::snprintf(base, sizeof base, "%04d-%02d-%02d-%02d%02d%02d", t.tm_year + 1900, t.tm_mon + 1,
                  t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec);
    std::string name = base;
    for (int n = 2; taken && taken(name) && n < 10000; n++) name = std::string(base) + "-" + std::to_string(n);
    return name;
}

bool inside(const std::string &path, const std::string &dir) {
    const std::string p = trimSlash(path), d = trimSlash(dir);
    if (p.empty() || d.empty()) return false;
    if (p == d) return true;
    if (d == "/") return p[0] == '/';
    return p.size() > d.size() && p.compare(0, d.size(), d) == 0 && p[d.size()] == '/';
}

bool isWorkspaceName(const std::string &name) {
    return !name.empty() && name[0] != '.' && name.find('/') == std::string::npos;
}

bool isWorkspace(const std::string &path, const std::string &root) {
    const std::string p = trimSlash(path), r = trimSlash(root);
    if (p.empty() || r.empty() || r == "/") return false;
    return parentOf(p) == r && isWorkspaceName(lastPart(p));
}

bool emptyListing(const std::vector<std::string> &names) {
    for (const std::string &n : names)
        if (n != ".DS_Store" && n != "." && n != "..") return false;
    return true;
}

LaunchPlan planLaunch(Settings::OnLaunch mode, const std::vector<LaunchWindow> &stored,
                      const std::string &dockItem) {
    LaunchPlan plan;
    if (DockItems::find(dockItem)) {
        plan.dockItem = dockItem;
        for (size_t i = 0; i < stored.size(); i++)
            if (stored[i].exists && stored[i].unsaved) plan.restore.push_back(i);
        return plan;
    }
    bool first = true, scratchBack = false;
    for (size_t i = 0; i < stored.size(); i++) {
        const LaunchWindow &w = stored[i];
        if (!w.exists) continue;
        bool take = w.unsaved;
        switch (mode) {
        case Settings::OnLaunch::Restore: take = true; break;
        case Settings::OnLaunch::Last: take = take || first; break;
        case Settings::OnLaunch::Scratch: break;
        }
        first = false;
        if (!take) continue;
        plan.restore.push_back(i);
        if (w.scratch && w.unsaved) scratchBack = true;
    }
    plan.newScratch = mode == Settings::OnLaunch::Scratch && !scratchBack;
    return plan;
}

bool hasUnsaved(const std::string &backupKey, const std::string &realRoot,
                const std::vector<Backups::Entry> &all, const Backups::IsLive &live) {
    for (const Backups::Entry &e : all) {
        if (live && live(e)) continue;
        if (!backupKey.empty() && e.window == backupKey) return true;
        if (e.window.empty() && !realRoot.empty() && trimSlash(e.root) == trimSlash(realRoot)) return true;
    }
    return false;
}

SaveStep saveStep(bool scratchWindow, SaveBy by, bool inWorkspace) {
    if (!scratchWindow || !inWorkspace) return SaveStep::Write;
    switch (by) {
    case SaveBy::User: return SaveStep::KeepFirst;
    case SaveBy::Auto: return SaveStep::Wait;
    case SaveBy::App: return SaveStep::Write;
    }
    return SaveStep::Write;
}

bool panelAfterKeep(bool untitled, bool saveAs) { return untitled || saveAs; }

std::string keepRefusal(const std::string &workspace, const std::string &dest,
                        const std::string &scratchRoot, bool destExists) {
    const std::string d = trimSlash(dest);
    if (d.empty() || d == "/") return "Choose a folder name to keep the workspace under.";
    if (inside(d, workspace)) return "The workspace cannot be kept inside itself.";
    if (!scratchRoot.empty() && inside(d, scratchRoot))
        return "That place is in mutible's own folder of temporary workspaces; choose one of yours.";
    if (destExists) return "“" + lastPart(d) + "” already exists there. Choose another name.";
    return "";
}

std::string reroot(const std::string &path, const std::string &from, const std::string &to) {
    const std::string p = trimSlash(path), f = trimSlash(from), t = trimSlash(to);
    if (f.empty() || t.empty() || !inside(p, f)) return "";
    if (p == f) return t;
    return t + p.substr(f.size());
}

std::vector<std::string> toRemove(const std::vector<Leftover> &found) {
    std::vector<std::string> out;
    for (const Leftover &l : found)
        if (isWorkspaceName(l.name) && l.empty && !l.held && !l.backups) out.push_back(l.name);
    return out;
}

std::vector<std::string> listOrder(std::vector<std::string> names) {
    names.erase(std::remove_if(names.begin(), names.end(),
                               [](const std::string &n) { return !isWorkspaceName(n); }),
                names.end());
    // Newest first: "…-140509-2" after "…-140509" sorts before it too,
    // being made later.
    std::sort(names.begin(), names.end(), [](const std::string &a, const std::string &b) { return a > b; });
    return names;
}

}  // namespace Scratch
