// ProjectRoot.cpp — the folder a file belongs to as a project (see
// ProjectRoot.h).
#include "ProjectRoot.h"

#include <sys/stat.h>

namespace ProjectRoot {

namespace {

std::string trimmed(std::string p) {
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    return p;
}

std::string joined(const std::string& dir, const char* name) {
    return dir == "/" ? std::string("/") + name : dir + "/" + name;
}

}  // namespace

std::string parentFolder(const std::string& path) {
    const std::string p = trimmed(path);
    const size_t slash = p.rfind('/');
    if (slash == std::string::npos) return "";
    if (slash == 0) return "/";
    return p.substr(0, slash);
}

std::string gitRootAbove(const std::string& folder, const Probe& probe) {
    if (!probe || folder.empty() || folder[0] != '/') return "";
    std::string dir = trimmed(folder);
    for (;;) {
        if (probe(joined(dir, ".git")) != Entry::None) return dir;
        if (dir == "/") return "";
        dir = parentFolder(dir);
        if (dir.empty()) return "";
    }
}

std::string folderFor(const std::string& file, const std::string& home, const Probe& probe) {
    const std::string own = parentFolder(file);
    if (own.empty()) return "";
    const std::string root = gitRootAbove(own, probe);
    if (root.empty() || root == "/" || (!home.empty() && root == trimmed(home))) return own;
    return root;
}

Probe diskProbe() {
    return [](const std::string& path) {
        struct stat st;
        if (::stat(path.c_str(), &st) != 0) return Entry::None;
        if (S_ISDIR(st.st_mode)) return Entry::Directory;
        return S_ISREG(st.st_mode) ? Entry::File : Entry::None;
    };
}

}  // namespace ProjectRoot
