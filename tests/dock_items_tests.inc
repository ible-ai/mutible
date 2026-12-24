// dock_items_tests.inc — the `dock:*` groups of run_tests.cpp: the Dock
// icon's own items (src/DockItems.h), shared by the running app's Dock menu
// and the Dock tile plug-in shown while mutible is not running: the list,
// the plug-in's launch argument, and that both menus read the one list.
// What such a launch brings back is scratch:launch-dock-item's. Included
// there.
#include "DockItems.h"

#include <fstream>
#include <set>
#include <sstream>

static void testDockItems() {
    GROUP("dock:items");
    {
        // The order the Dock shows, as the owner asked for it (2026-12-23).
        const char *want[] = {"New Window", "New Terminal Window", "New Browser Window",
                              "New File Explorer Window", "Agents Dashboard", "Open Folder\u2026"};
        CHECK(DockItems::kCount == sizeof(want) / sizeof(want[0]));
        std::set<std::string> ids;
        for (size_t i = 0; i < DockItems::kCount && i < sizeof(want) / sizeof(want[0]); i++) {
            const DockItems::Item &it = DockItems::kItems[i];
            CHECK(std::string(it.title) == want[i]);
            CHECK(it.id && *it.id);
            // An id is one plain word: it travels as a launch argument.
            bool plain = true;
            for (const char *p = it.id; *p; p++) plain = plain && *p >= 'a' && *p <= 'z';
            CHECK(plain);
            ids.insert(it.id);
            CHECK(DockItems::find(it.id) == &it);
            CHECK(DockItems::find(std::string(it.id)) == &it);
        }
        CHECK(ids.size() == DockItems::kCount);
        CHECK(DockItems::find("") == nullptr);
        CHECK(DockItems::find("Terminal") == nullptr);
        CHECK(DockItems::find(static_cast<const char *>(nullptr)) == nullptr);
    }

    GROUP("dock:arguments");
    {
        std::string item = "untouched";
        // Not the plug-in's request: nothing, a path, a flag of another kind.
        CHECK(!DockItems::fromArguments({}, &item));
        CHECK(!DockItems::fromArguments({"/Users/me/Code"}, &item));
        CHECK(!DockItems::fromArguments({"notes.md", "--dock-item"}, &item));
        CHECK(!DockItems::fromArguments({"-dock-item", "terminal"}, &item));
        CHECK(item == "untouched");
        // The request, for each item.
        for (const DockItems::Item &it : DockItems::kItems) {
            item.clear();
            CHECK(DockItems::fromArguments({DockItems::kArgument, it.id}, &item));
            CHECK(item == it.id);
        }
        // The request with an id this copy lacks, no id, or more after it:
        // still never a path to open, and no item.
        item = "x";
        CHECK(DockItems::fromArguments({"--dock-item", "teleporter"}, &item) && item.empty());
        item = "x";
        CHECK(DockItems::fromArguments({"--dock-item"}, &item) && item.empty());
        item = "x";
        CHECK(DockItems::fromArguments({"--dock-item", "terminal", "/tmp"}, &item) && item.empty());
        CHECK(DockItems::fromArguments({"--dock-item", "terminal"}, nullptr));
    }

    // Both menus build their items from the list, so neither can gain or
    // lose one alone: the Mac's Dock menu (RecentFolders.mm) and the Dock
    // tile plug-in (mac/dockplugin) read DockItems::kItems, and neither
    // spells a title itself. Skipped where the Mac's sources are not.
    GROUP("dock:one-list");
    {
        auto read = [](const char *path) {
            std::ifstream f(path);
            std::stringstream ss;
            if (f) ss << f.rdbuf();
            return ss.str();
        };
        const std::string app = read("mac/src/RecentFolders.mm");
        const std::string plugin = read("mac/dockplugin/MutibleDockTile.mm");
        if (app.empty() || plugin.empty()) {
            std::printf("  (the Mac's sources not found here; dock:one-list skipped)\n");
        } else {
            CHECK(app.find("DockItems::kItems") != std::string::npos);
            CHECK(plugin.find("DockItems::kItems") != std::string::npos);
            for (const DockItems::Item &it : DockItems::kItems) {
                const std::string quoted = std::string("@\"") + it.title + "\"";
                CHECK(app.find(quoted) == std::string::npos);
                CHECK(plugin.find(quoted) == std::string::npos);
            }
        }
        // The user's reference names each item.
        const std::string ref = read("docs/REFERENCE.md");
        if (!ref.empty())
            for (const DockItems::Item &it : DockItems::kItems) CHECK(ref.find(it.title) != std::string::npos);
    }
}
