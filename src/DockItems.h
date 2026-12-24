// DockItems.h — the Dock icon's own items (2026-12-24, the owner's: "if
// mutible is not yet opened, I don't see the new window, new browser, etc.
// options. It's only once an instance is open that I do. It should always
// be there").
//
// One list, read by the running app's Dock menu (the Mac's MCDockMenu,
// RecentFolders.mm) and by the Dock tile plug-in that shows the same items
// while mutible is not running (mac/dockplugin/MutibleDockTile.mm), so the
// two cannot drift apart. Each item has an id, which is what a launch is
// told when the plug-in starts mutible for it (`--dock-item terminal`), and
// its title. What each id does is the app's: the Mac maps it to an
// AppDelegate action (MCDockItemAction, RecentFolders.mm).
//
// Header only, with nothing to link, so the plug-in compiles it without the
// rest of the core; tests/dock_items_tests.inc holds it (dock:*).
#pragma once

#include <cstddef>
#include <cstring>
#include <string>
#include <vector>

namespace DockItems {

struct Item {
    const char *id;
    const char *title;
};

// In the order the Dock shows them.
inline constexpr Item kItems[] = {
    {"window", "New Window"},
    {"terminal", "New Terminal Window"},
    {"browser", "New Browser Window"},
    {"explorer", "New File Explorer Window"},
    {"agents", "Agents Dashboard"},
    {"folder", "Open Folder\u2026"},
};
inline constexpr size_t kCount = sizeof(kItems) / sizeof(kItems[0]);

// The launch argument the plug-in passes, followed by an item's id.
inline constexpr const char *kArgument = "--dock-item";

// The item with this id, or nullptr.
inline const Item *find(const char *id) {
    if (!id) return nullptr;
    for (const Item &it : kItems)
        if (std::strcmp(it.id, id) == 0) return &it;
    return nullptr;
}
inline const Item *find(const std::string &id) { return find(id.c_str()); }

// Whether a launch's arguments (argv without the program's own path) are
// the plug-in's request: they start with `--dock-item`. When they do, *item
// is the id if they are exactly `--dock-item <id>` and it names an item,
// else "" (an older or newer plug-in's id this copy lacks, or no id), and
// the arguments are never taken as paths to open: such a launch opens as a
// launch with nothing named. Anything else (no arguments, paths) is not the
// request, and *item is left alone.
inline bool fromArguments(const std::vector<std::string> &args, std::string *item) {
    if (args.empty() || args[0] != kArgument) return false;
    if (item) *item = args.size() == 2 && find(args[1]) ? args[1] : std::string();
    return true;
}

}  // namespace DockItems
