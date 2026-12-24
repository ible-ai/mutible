// ScratchWorkspace.h — temporary workspaces (2026-12-23, the owner's: "when
// I launch mutible, I should open into my last used workspace (though,
// there should be a config setting to decide you want this behavior) or to
// launch into a temporary folder. Upon trying to save, the user should be
// prompted to save the directory into a permanent location").
//
// A launch with nothing to open goes by window.on-launch
// (Settings::OnLaunch): scratch, the default, opens one window on a new
// folder of its own, a temporary workspace, in the Scratch folder beside
// the app's other data (the Mac's ~/Library/Application
// Support/Mutible/Scratch: it survives a reboot and macOS never purges it,
// as it would $TMPDIR). The window is an ordinary folder window (tree,
// terminals, agents); only its title says "temporary workspace". The
// user's first save of a file in it (Save, Save As, Save All, the Save of
// a close question) first asks where to keep the workspace and under what
// name; the whole folder moves there and the window follows it. Auto-save
// and the app's own saves (Run File's, an agent's) never ask: auto-save
// waits, its text kept in the backups, and the app's own write in place.
//
// What a launch brings back, whether a save needs that step, and how paths
// follow the move are decided here, with no I/O, so the ports can follow;
// tests/scratch_workspace_tests.inc holds them to it (scratch:*).
#pragma once

#include "Backups.h"
#include "Settings.h"

#include <ctime>
#include <functional>
#include <string>
#include <vector>

namespace Scratch {

// The window title's word for a temporary workspace's folder, in place of
// its made-up name (WindowTitle::Input::folderLabel).
constexpr const char *kTitleLabel = "temporary workspace";
// The name the keep panel suggests for the folder, as Finder names a new
// folder.
constexpr const char *kSuggestedName = "untitled folder";

// A new temporary workspace's folder name, from the local time it is made:
// "2026-12-23-140509", then "-2", "-3", ... while `taken` refuses one.
std::string newFolderName(const std::tm &local, const std::function<bool(const std::string &)> &taken);

// Whether `path` is the folder `dir` or lies inside it (both spelled the
// same way, resolved; a trailing slash is ignored).
bool inside(const std::string &path, const std::string &dir);

// Whether `path` is a temporary workspace: a folder directly inside the
// Scratch folder `root`, whose name does not start with a dot (the
// workspaces' lock files are dotfiles beside them).
bool isWorkspace(const std::string &path, const std::string &root);
bool isWorkspaceName(const std::string &name);

// Whether a folder's listing leaves it empty: nothing at all, or only
// Finder's .DS_Store.
bool emptyListing(const std::vector<std::string> &names);

// One window of the stored record (TabSessions::Window), as a launch sees
// it: whether its folder is still there, whether it is a temporary
// workspace, and whether unsaved buffers of it wait in the backups.
struct LaunchWindow {
    bool exists = true;
    bool scratch = false;
    bool unsaved = false;
};
// What a launch with nothing to open does: the stored windows to bring
// back (indexes into the record, front first) and whether to open a new
// temporary workspace in front of them.
//   - Restore: every window whose folder is still there.
//   - Last: the first such window (the one in front at the last quit).
//   - Scratch: a new temporary workspace, unless a temporary workspace
//     with unsaved changes comes back to be that window.
// Last and Scratch also bring back every window with unsaved changes, so
// a launch never leaves typed work in the backups unseen.
//
// A launch for one of the Dock icon's items (`dockItem`, an id of
// DockItems.h, from the Dock tile plug-in's `--dock-item`) opens that
// item's window in place of all this, whatever the mode: only the windows
// with unsaved changes come back, behind it, and no temporary workspace
// is made. An id DockItems does not know is a launch without one.
struct LaunchPlan {
    std::vector<size_t> restore;
    bool newScratch = false;
    std::string dockItem;   // the item to open in front, or ""
};
LaunchPlan planLaunch(Settings::OnLaunch mode, const std::vector<LaunchWindow> &stored,
                      const std::string &dockItem = std::string());

// Whether a stored window has unsaved buffers waiting: a backup no
// running process holds that names the window (`backupKey`), or that
// names no window and was written for its folder (`realRoot`, resolved),
// as older backups and the session's host write them.
bool hasUnsaved(const std::string &backupKey, const std::string &realRoot,
                const std::vector<Backups::Entry> &all, const Backups::IsLive &live);

// Who is saving: the user (Save, Save As, Save All, a close question's
// Save), mutible itself for something the user asked (Run File saving the
// file first, an agent's accepted edit, a formatter's finished save), or
// auto-save.
enum class SaveBy { User, App, Auto };
// What a save of one file does: write it, keep the workspace first (ask
// where, move it there), or wait (auto-save in a temporary workspace: the
// text stays in the backups until the user saves).
enum class SaveStep { Write, KeepFirst, Wait };
// `inWorkspace`: the file is inside the window's temporary workspace, or
// is an untitled buffer of it. A file from elsewhere shown in such a
// window saves where it is, and nothing is asked in any other window.
SaveStep saveStep(bool scratchWindow, SaveBy by, bool inWorkspace);

// Once the workspace is kept: whether the save goes on through the save
// panel, opened in the kept folder (an untitled buffer, which has no
// name of its own there yet, or Save As), or writes the file where the
// move put it.
bool panelAfterKeep(bool untitled, bool saveAs);

// Why `dest` cannot take the workspace `workspace` (resolved paths;
// `scratchRoot` the Scratch folder), or "" when it can: a place inside the
// workspace itself, a place in the Scratch folder (still temporary), or a
// name already taken there.
std::string keepRefusal(const std::string &workspace, const std::string &dest,
                        const std::string &scratchRoot, bool destExists);

// A path inside `from` (or `from` itself) respelled inside `to`, as the
// move left it; "" when it is not inside `from`.
std::string reroot(const std::string &path, const std::string &from, const std::string &to);

// A temporary workspace found at launch: whether nothing is in it, whether
// a window (of any running mutible) holds it, and whether any backup was
// written for it.
struct Leftover {
    std::string name;
    bool empty = false;
    bool held = false;
    bool backups = false;
};
// The names a launch removes: empty, held by no window, and with no
// backup, so a buffer never on disk (an untitled tab's text in the
// backups) keeps its folder. Folders with anything in them are kept.
std::vector<std::string> toRemove(const std::vector<Leftover> &found);

// The kept workspaces as File > Open Temporary Workspace… lists them,
// newest first (their names sort by the time they were made), the lock
// files and anything hidden left out.
std::vector<std::string> listOrder(std::vector<std::string> names);

}  // namespace Scratch
