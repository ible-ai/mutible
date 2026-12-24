// scratch_workspace_tests.inc — the `scratch:*` groups of run_tests.cpp:
// temporary workspaces (src/ScratchWorkspace.h): what a launch with nothing
// to open brings back under each window.on-launch, whether a save asks
// where to keep the workspace first, the place it may move to, paths
// following the move, and the leftovers a launch removes. Included there.
#include "DockItems.h"
#include "ScratchWorkspace.h"

#include <set>

static void testScratchWorkspace() {
    using namespace Scratch;
    using OL = Settings::OnLaunch;

    GROUP("scratch:names");
    {
        std::tm t{};
        t.tm_year = 2026 - 1900;
        t.tm_mon = 11;
        t.tm_mday = 23;
        t.tm_hour = 9;
        t.tm_min = 5;
        t.tm_sec = 7;
        CHECK(newFolderName(t, nullptr) == "2026-12-23-090507");
        std::set<std::string> taken = {"2026-12-23-090507", "2026-12-23-090507-2"};
        CHECK(newFolderName(t, [&](const std::string &n) { return taken.count(n) > 0; }) ==
              "2026-12-23-090507-3");
        // Newest first, the lock files and anything hidden left out.
        const std::vector<std::string> listed =
            listOrder({"2026-12-22-100000", ".2026-12-23-090507.lock", "2026-12-23-090507",
                       "2026-12-23-090507-2", ".DS_Store"});
        CHECK(listed.size() == 3);
        CHECK(listed.size() == 3 && listed[0] == "2026-12-23-090507-2" && listed[1] == "2026-12-23-090507" &&
              listed[2] == "2026-12-22-100000");
    }

    GROUP("scratch:paths");
    {
        const std::string root = "/Users/me/Library/Application Support/Mutible/Scratch";
        CHECK(isWorkspace(root + "/2026-12-23-090507", root));
        CHECK(isWorkspace(root + "/2026-12-23-090507/", root + "/"));
        CHECK(!isWorkspace(root, root));                          // the Scratch folder itself
        CHECK(!isWorkspace(root + "/2026-12-23-090507/src", root));   // a folder inside one
        CHECK(!isWorkspace(root + "/.2026-12-23-090507.lock", root));
        CHECK(!isWorkspace("/Users/me/Code/proj", root));
        CHECK(!isWorkspace(root + "x/a", root));                  // a sibling named alike
        CHECK(!isWorkspace("/a", "/"));
        CHECK(inside("/a/b/c", "/a/b") && inside("/a/b", "/a/b") && inside("/a/b/", "/a/b"));
        CHECK(!inside("/a/bc", "/a/b") && !inside("/a", "/a/b") && !inside("", "/a"));
        // Paths follow the move.
        CHECK(reroot(root + "/w/notes.md", root + "/w", "/Users/me/Code/proj") == "/Users/me/Code/proj/notes.md");
        CHECK(reroot(root + "/w/src/a.c", root + "/w/", "/Users/me/p/") == "/Users/me/p/src/a.c");
        CHECK(reroot(root + "/w", root + "/w", "/Users/me/p") == "/Users/me/p");
        CHECK(reroot(root + "/wx/a", root + "/w", "/Users/me/p").empty());
        CHECK(reroot("/elsewhere/a", root + "/w", "/Users/me/p").empty());
        // Empty is nothing but Finder's own file.
        CHECK(emptyListing({}));
        CHECK(emptyListing({".DS_Store"}));
        CHECK(!emptyListing({".DS_Store", "notes.md"}));
        CHECK(!emptyListing({".git"}));
    }

    GROUP("scratch:launch");
    {
        auto win = [](bool exists, bool scratch, bool unsaved) {
            LaunchWindow w;
            w.exists = exists;
            w.scratch = scratch;
            w.unsaved = unsaved;
            return w;
        };
        auto restored = [](const LaunchPlan &p) {
            std::string s;
            for (size_t i : p.restore) s += std::to_string(i);
            return s;
        };
        // Nothing stored: a new temporary workspace, or nothing (the empty
        // window, as before) under restore and last.
        CHECK(planLaunch(OL::Scratch, {}).newScratch && planLaunch(OL::Scratch, {}).restore.empty());
        CHECK(!planLaunch(OL::Restore, {}).newScratch && planLaunch(OL::Restore, {}).restore.empty());
        CHECK(!planLaunch(OL::Last, {}).newScratch && planLaunch(OL::Last, {}).restore.empty());
        const std::vector<LaunchWindow> clean = {win(true, false, false), win(true, false, false),
                                                 win(false, false, false), win(true, true, false)};
        // restore: every window whose folder is there, in the record's order.
        CHECK(restored(planLaunch(OL::Restore, clean)) == "013");
        CHECK(!planLaunch(OL::Restore, clean).newScratch);
        // last: the front one only.
        CHECK(restored(planLaunch(OL::Last, clean)) == "0");
        CHECK(!planLaunch(OL::Last, clean).newScratch);
        // scratch: none of them, a new temporary workspace instead.
        CHECK(restored(planLaunch(OL::Scratch, clean)).empty());
        CHECK(planLaunch(OL::Scratch, clean).newScratch);
        // The front window's folder gone: last takes the next one there.
        CHECK(restored(planLaunch(OL::Last, {win(false, false, false), win(true, false, false)})) == "1");
        // Unsaved work always comes back, under every value.
        const std::vector<LaunchWindow> work = {win(true, false, false), win(true, false, true),
                                                win(false, false, true)};
        CHECK(restored(planLaunch(OL::Scratch, work)) == "1");
        CHECK(planLaunch(OL::Scratch, work).newScratch);   // a project's unsaved files are no workspace
        CHECK(restored(planLaunch(OL::Last, work)) == "01");
        CHECK(restored(planLaunch(OL::Restore, work)) == "01");
        // A temporary workspace with unsaved changes comes back as the
        // launch's temporary workspace: no second one.
        const std::vector<LaunchWindow> draft = {win(true, true, true), win(true, false, false)};
        CHECK(restored(planLaunch(OL::Scratch, draft)) == "0");
        CHECK(!planLaunch(OL::Scratch, draft).newScratch);
        // A kept-looking temporary workspace with nothing unsaved is not
        // brought back under scratch (its folder stays, listed by File >
        // Open Temporary Workspace…), but is the front window under last.
        const std::vector<LaunchWindow> files = {win(true, true, false), win(true, false, false)};
        CHECK(restored(planLaunch(OL::Scratch, files)).empty() && planLaunch(OL::Scratch, files).newScratch);
        CHECK(restored(planLaunch(OL::Last, files)) == "0");
    }

    // A launch the Dock tile plug-in started for one of the Dock icon's
    // items (`--dock-item terminal`): that item's window and only the
    // windows with unsaved changes, under every value; no temporary
    // workspace. An id this copy does not know is a plain launch.
    GROUP("scratch:launch-dock-item");
    {
        auto win = [](bool exists, bool scratch, bool unsaved) {
            LaunchWindow w;
            w.exists = exists;
            w.scratch = scratch;
            w.unsaved = unsaved;
            return w;
        };
        auto restored = [](const LaunchPlan &p) {
            std::string s;
            for (size_t i : p.restore) s += std::to_string(i);
            return s;
        };
        const std::vector<LaunchWindow> stored = {win(true, false, false), win(true, false, true),
                                                  win(false, false, true), win(true, true, true),
                                                  win(true, true, false)};
        for (OL mode : {OL::Scratch, OL::Restore, OL::Last}) {
            const LaunchPlan p = planLaunch(mode, stored, "terminal");
            CHECK(p.dockItem == "terminal");
            CHECK(restored(p) == "13");   // unsaved and still there; a workspace's too
            CHECK(!p.newScratch);
            const LaunchPlan none = planLaunch(mode, {}, "agents");
            CHECK(none.dockItem == "agents" && none.restore.empty() && !none.newScratch);
        }
        // Every item is taken.
        for (const DockItems::Item &it : DockItems::kItems)
            CHECK(planLaunch(OL::Scratch, stored, it.id).dockItem == it.id);
        // Unknown or empty: the launch as window.on-launch says.
        for (OL mode : {OL::Scratch, OL::Restore, OL::Last}) {
            const LaunchPlan odd = planLaunch(mode, stored, "teleporter"), plain = planLaunch(mode, stored);
            CHECK(odd.dockItem.empty());
            CHECK(restored(odd) == restored(plain) && odd.newScratch == plain.newScratch);
        }
        CHECK(planLaunch(OL::Restore, stored, "").dockItem.empty());
        CHECK(restored(planLaunch(OL::Restore, stored, "")) == "0134");
    }

    GROUP("scratch:unsaved");
    {
        Backups::Entry own, older, other, held;
        own.window = "K1";
        own.root = "/p";
        older.root = "/q/";   // no window: from before keys, or the session's host
        other.window = "K2";
        other.root = "/p";
        held = own;
        held.ownerPid = 42;
        const Backups::IsLive none = [](const Backups::Entry &) { return false; };
        const Backups::IsLive byPid = [](const Backups::Entry &e) { return e.ownerPid == 42; };
        CHECK(hasUnsaved("K1", "/p", {own}, none));
        CHECK(!hasUnsaved("K3", "/p", {own, other}, none));   // another window's on the folder
        CHECK(hasUnsaved("K3", "/q", {older}, none));         // no window: by folder
        CHECK(hasUnsaved("", "/q", {older}, none));
        CHECK(!hasUnsaved("K1", "/p", {held}, byPid));        // a running process holds it
        CHECK(!hasUnsaved("K1", "/p", {}, none));
    }

    GROUP("scratch:save");
    {
        // A user's save of a file in the workspace keeps the workspace first;
        // auto-save waits; mutible's own saves write; nothing is asked in a
        // window that is no temporary workspace, nor for a file from
        // elsewhere shown in one.
        CHECK(saveStep(true, SaveBy::User, true) == SaveStep::KeepFirst);
        CHECK(saveStep(true, SaveBy::Auto, true) == SaveStep::Wait);
        CHECK(saveStep(true, SaveBy::App, true) == SaveStep::Write);
        CHECK(saveStep(true, SaveBy::User, false) == SaveStep::Write);
        CHECK(saveStep(true, SaveBy::Auto, false) == SaveStep::Write);
        CHECK(saveStep(false, SaveBy::User, true) == SaveStep::Write);
        CHECK(saveStep(false, SaveBy::Auto, true) == SaveStep::Write);
        // Then an untitled buffer, and Save As, go through the save panel
        // in the kept folder; a file there is written where it moved.
        CHECK(panelAfterKeep(true, false));
        CHECK(panelAfterKeep(false, true));
        CHECK(!panelAfterKeep(false, false));
    }

    GROUP("scratch:keep-place");
    {
        const std::string root = "/Users/me/Library/Application Support/Mutible/Scratch";
        const std::string ws = root + "/2026-12-23-090507";
        CHECK(keepRefusal(ws, "/Users/me/Code/notes", root, false).empty());
        CHECK(keepRefusal(ws, "/Users/me/Code/notes/", root, false).empty());
        CHECK(keepRefusal(ws, ws + "/sub", root, false).find("inside itself") != std::string::npos);
        CHECK(keepRefusal(ws, ws, root, true).find("inside itself") != std::string::npos);
        CHECK(keepRefusal(ws, root + "/kept", root, false).find("temporary") != std::string::npos);
        CHECK(keepRefusal(ws, "/Users/me/Code/notes", root, true).find("“notes” already exists") !=
              std::string::npos);
        CHECK(!keepRefusal(ws, "", root, false).empty());
        CHECK(!keepRefusal(ws, "/", root, false).empty());
    }

    GROUP("scratch:leftovers");
    {
        auto l = [](const char *name, bool empty, bool held, bool backups) {
            Leftover x;
            x.name = name;
            x.empty = empty;
            x.held = held;
            x.backups = backups;
            return x;
        };
        const std::vector<std::string> gone =
            toRemove({l("a", true, false, false),     // empty, nobody's: removed
                      l("b", false, false, false),    // files in it: kept
                      l("c", true, true, false),      // a window holds it
                      l("d", true, false, true),      // an untitled buffer's text in the backups
                      l(".a.lock", true, false, false)});
        CHECK(gone.size() == 1 && gone[0] == "a");
    }
}
