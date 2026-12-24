// ProjectRoot.h — the folder a file belongs to as a project: the root of
// the git repository that holds it, else the file's own folder. Quick Open
// uses it for a file found elsewhere on the machine (a window opens on that
// folder, QuickOpenElsewhere.h); any place that opens a window for a loose
// file (a Dock "File Explorer", say) can use it the same way.
//
// A repository's root is the nearest folder, at or above the file's, that
// has a ".git" entry: a folder in an ordinary clone, a file in a linked
// worktree or a submodule ("gitdir: ..."). The walk stops at "/". The disk
// is read only through a Probe, so the rules are tested without one; diskProbe
// is the real one (stat).
//
// Pure C++17; diskProbe is the one piece of I/O.
#pragma once
#include <functional>
#include <string>

namespace ProjectRoot {

// What is at a path.
enum class Entry { None, Directory, File };
using Probe = std::function<Entry(const std::string& path)>;

// The nearest folder at or above `folder` (absolute, normalized: no
// trailing '/') with a ".git" entry of either kind, or "" when there is
// none up to and including "/".
std::string gitRootAbove(const std::string& folder, const Probe& probe);

// The folder to open a window on for file (absolute): its repository's
// root (gitRootAbove its folder), except a root that is "/" or home (a
// home folder kept in git for its dotfiles would make every loose file a
// window on all of home), in which case, as with no repository, the
// file's own folder. home may be "".
std::string folderFor(const std::string& file, const std::string& home, const Probe& probe);

// The folder holding path ("/a/b.txt" gives "/a", "/a" gives "/").
std::string parentFolder(const std::string& path);

// The probe of this machine's disk: stat, following symlinks.
Probe diskProbe();

}  // namespace ProjectRoot
