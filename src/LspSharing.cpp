// LspSharing.cpp — see LspClient.h, "shared servers". Which servers windows
// on folders of one repository may share (shareableServers, the list as
// data), the key they share under (shareKey), a folder's common git dir
// as `git rev-parse --git-common-dir` gives it (gitCommonDir), which
// windows a shared server's message about a file is for (membersForFile),
// and when a background window's automatic work goes (FrontFirst).
#include "LspClient.h"
#include <algorithm>

namespace Lsp {

namespace {

std::string baseName(const std::string& path) {
    size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string trimSlash(std::string p) {
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    return p;
}

std::string parent(const std::string& p) {
    const std::string d = trimSlash(p);
    size_t slash = d.find_last_of('/');
    if (slash == std::string::npos) return "";
    return slash == 0 ? "/" : d.substr(0, slash);
}

std::string join(const std::string& dir, const std::string& name) {
    if (!name.empty() && name[0] == '/') return name;
    if (dir.empty() || dir == "/") return "/" + name;
    return trimSlash(dir) + "/" + name;
}

std::string trim(const std::string& s) {
    size_t a = 0, b = s.size();
    while (a < b && (unsigned char)s[a] <= ' ') a++;
    while (b > a && (unsigned char)s[b - 1] <= ' ') b--;
    return s.substr(a, b - a);
}

// "a/./b/../c" as "a/c" (a relative commondir is "../.." from a worktree's
// git dir), when realpath cannot say (the folder is gone).
std::string normalize(const std::string& path) {
    std::vector<std::string> parts;
    size_t i = 0;
    while (i <= path.size()) {
        size_t j = path.find('/', i);
        if (j == std::string::npos) j = path.size();
        std::string part = path.substr(i, j - i);
        if (part == "..") {
            if (!parts.empty()) parts.pop_back();
        } else if (!part.empty() && part != ".") {
            parts.push_back(part);
        }
        i = j + 1;
    }
    std::string out;
    for (const std::string& p : parts) out += "/" + p;
    return out.empty() ? "/" : out;
}

// Below `dir` (or `dir` itself).
bool inside(const std::string& path, const std::string& dirIn) {
    const std::string dir = trimSlash(dirIn);
    if (dir.empty()) return false;
    if (dir == "/") return !path.empty() && path[0] == '/';
    return path == dir ||
           (path.size() > dir.size() && path.compare(0, dir.size(), dir) == 0 &&
            path[dir.size()] == '/');
}

}  // namespace

// ------------------------------------------------------------ which servers
const std::vector<ShareableServer>& shareableServers() {
    // Each takes several roots in one process. clangd (one compilation
    // database a process) and anything unknown are left unshared.
    static const std::vector<ShareableServer> list = {
        // tsserver finds each file's tsconfig.json itself.
        {"typescript", "typescript-language-server", true},
        {"python", "basedpyright-langserver", false},
        {"python", "pyright-langserver", false},
        {"go", "gopls", false},
        {"rust", "rust-analyzer", false},
    };
    return list;
}

const ShareableServer* shareableServer(const std::string& key, const std::string& program) {
    const std::string name = baseName(program);
    for (const ShareableServer& s : shareableServers())
        if (key == s.key && name == s.program) return &s;
    return nullptr;
}

// ------------------------------------------------------------ the key
namespace {
// What the folder's server starts with, one JSON array, so no part can run
// into the next.
Json startParts(const ShareKeyInput& in) {
    Json args = Json::array();
    for (const std::string& a : in.args) args.push(a);
    return Json::array()
        .push(in.key)
        .push(in.realProgram)
        .push(args)
        .push(in.typescript)
        .push(in.initializationOptions)
        .push(in.settings)
        .push(serverMayRunProjectCode(in.key) ? in.consent : std::string());
}
}  // namespace

std::string shareKey(const ShareKeyInput& in) {
    if (in.remote || in.commonGitDir.empty() || in.realProgram.empty()) return "";
    if (!shareableServer(in.key, in.program)) return "";
    return Json::array().push(in.commonGitDir).push(startParts(in)).dump();
}

std::string startSignature(const ShareKeyInput& in) {
    if (in.remote || in.realProgram.empty()) return "";
    return startParts(in).dump();
}

bool retryFailedStart(const std::string& failedWith, const std::string& now) {
    return !failedWith.empty() && !now.empty() && now != failedWith;
}

// ------------------------------------------------------------ the repository
std::string gitCommonDir(const std::string& folderIn, const GitFs& fs) {
    std::string folder = trimSlash(folderIn);
    for (int depth = 0; !folder.empty() && depth < 256; depth++) {
        const std::string dotGit = join(folder, ".git");
        std::string gitDir;
        if (fs.isDir(dotGit)) {
            gitDir = dotGit;
        } else {
            const std::string text = trim(fs.read(dotGit));
            if (text.compare(0, 7, "gitdir:") == 0) gitDir = join(folder, trim(text.substr(7)));
        }
        if (!gitDir.empty()) {
            const std::string realGitDir = fs.realpath(gitDir);
            gitDir = realGitDir.empty() ? normalize(gitDir) : realGitDir;
            std::string common = gitDir;
            const std::string named = trim(fs.read(join(gitDir, "commondir")));
            if (!named.empty()) common = join(gitDir, named);
            const std::string real = fs.realpath(common);
            return real.empty() ? normalize(common) : real;
        }
        if (folder == "/") break;
        folder = parent(folder);
    }
    return "";
}

// ------------------------------------------------------------ routing
std::vector<int> membersForFile(const std::string& path, const std::vector<ShareMember>& members) {
    std::vector<int> out;
    for (const ShareMember& m : members)
        if (m.holds) out.push_back(m.id);
    if (!out.empty()) return out;
    const ShareMember* best = nullptr;
    for (const ShareMember& m : members)
        if (inside(path, m.root) && (!best || trimSlash(m.root).size() > trimSlash(best->root).size()))
            best = &m;
    if (best) return {best->id};
    for (const ShareMember& m : members) out.push_back(m.id);
    return out;
}

// ------------------------------------------------------------ the front first
double FrontFirst::hold(int member, int front, double now, bool request) {
    if (front < 0 || member == front) {
        heldSince_.erase(member);
        return 0;
    }
    double wait = kFrontQuiet - (now - frontUsedAt_);
    auto last = lastSent_.find(member);
    if (!request && last != lastSent_.end()) wait = std::max(wait, kBackgroundGap - (now - last->second));
    if (!(wait > 0)) return 0;
    auto since = heldSince_.find(member);
    if (since == heldSince_.end()) {
        heldSince_[member] = now;
        return std::min(wait, kMaxHold);
    }
    // Held long enough: it goes now, however busy the front window is.
    const double left = since->second + kMaxHold - now;
    return left > 0 ? std::min(wait, left) : 0;
}

void FrontFirst::sent(int member, double now) {
    heldSince_.erase(member);
    lastSent_[member] = now;
}

void FrontFirst::forget(int member) {
    heldSince_.erase(member);
    lastSent_.erase(member);
}

}  // namespace Lsp
