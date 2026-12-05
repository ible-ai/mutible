// TreeNewWindowSuite.cpp — `./build/mutible-guitest tree_new_window`: Open in
// New Window on a tree row's right click (2026-11-28, the Mac's tree suite
// part, mac/tests/gui/TreeSuite.mm; the core's TreeNewWindow::target). The
// menu's first item is on a subfolder's row and on a file's row below the
// top, not on the root's row (nothing selected) nor on a file at the top of
// the window's folder, since either would only be this window again. A
// folder's row opens a second window on that folder, the first unchanged;
// the same again opens no third; a file's row in a subfolder opens a window
// on its folder with the file shown, the current window's tab unchanged, and
// a second file of that folder goes to that window, again no other. The
// right click and the menu's item are real (XTest); the window that comes
// forward is the one that has the active toplevel.
#include "Harness.h"

#include "Editor.h"
#include "FileTree.h"

#include <filesystem>
#include <string>
#include <vector>

namespace {

std::string gRepo;
size_t gWindowsBefore = 0;
std::string gCurrentBefore;

std::string F(const std::string& rel) { return gRepo + "/" + rel; }

MCGuiAppWindow On(const std::string& folder) {
    MCGuiAppWindow found;
    for (const MCGuiAppWindow& w : MCGuiAppWindows())
        if (w.rootDir == folder) found = w;
    return found;
}
MCGuiAppWindow Win() { return On(gRepo); }
FileTree* Tree() { return Win().tree; }

GtkWidget* RowLabel(const std::string& path, GtkWidget* root = nullptr) {
    if (!root) root = Tree() ? Tree()->widget() : nullptr;
    if (!root) return nullptr;
    if (GTK_IS_LABEL(root) && gtk_widget_has_css_class(root, "minicode-tree-label")) {
        const char* p = static_cast<const char*>(g_object_get_data(G_OBJECT(root), "minicode-path"));
        return p && path == p && MCGuiOnScreen(root) ? root : nullptr;
    }
    for (GtkWidget* c = gtk_widget_get_first_child(root); c; c = gtk_widget_get_next_sibling(c))
        if (GtkWidget* hit = RowLabel(path, c)) return hit;
    return nullptr;
}

GtkWidget* OpenMenu() {
    GtkWidget* lv = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(Tree()->widget()));
    for (GtkWidget* c = lv ? gtk_widget_get_first_child(lv) : nullptr; c; c = gtk_widget_get_next_sibling(c))
        if (GTK_IS_POPOVER_MENU(c) && gtk_widget_get_mapped(c)) return c;
    return nullptr;
}

std::vector<std::string> MenuLabels(GtkWidget* menu) {
    std::vector<std::string> out;
    std::vector<GtkWidget*> todo = {menu};
    while (!todo.empty()) {
        GtkWidget* w = todo.front();
        todo.erase(todo.begin());
        if (!w || !gtk_widget_get_mapped(w)) continue;
        if (GTK_IS_LABEL(w) && *gtk_label_get_text(GTK_LABEL(w))) out.push_back(gtk_label_get_text(GTK_LABEL(w)));
        std::vector<GtkWidget*> kids;
        for (GtkWidget* c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c)) kids.push_back(c);
        todo.insert(todo.begin(), kids.begin(), kids.end());
    }
    return out;
}

GtkWidget* MenuButton(GtkWidget* menu, const std::string& label) {
    GtkWidget* l = menu ? MCGuiFindLabel(menu, label) : nullptr;
    for (GtkWidget* w = l; w && w != menu; w = gtk_widget_get_parent(w))
        if (std::string(G_OBJECT_TYPE_NAME(w)) == "GtkModelButton") return w;
    return l;
}

bool HasItem(const std::vector<std::string>& v, const std::string& s) {
    for (const std::string& x : v)
        if (x == s) return true;
    return false;
}

// A right click on `rel`'s row: whether the menu has the item (and its place:
// first, before New File…), then the menu closed.
void RightClick(const std::string& rel, bool wantItem) {
    MCGuiWait("the row on screen", 10, [rel] { return RowLabel(F(rel)) != nullptr; });
    MCGuiStep("a right click on " + rel, [rel] { MCGuiClick(RowLabel(F(rel)), -1, -1, 3); });
    MCGuiWait("its menu", 10, [] { return OpenMenu() != nullptr; });
    MCGuiStep(rel + (wantItem ? " offers Open in New Window, first" : " does not offer it"), [rel, wantItem] {
        GCHECK_EQ_STR(Tree()->selectedPath(), F(rel));
        const std::vector<std::string> items = MenuLabels(OpenMenu());
        GCHECK(!items.empty() && HasItem(items, "Rename…"));
        GCHECK(HasItem(items, "Open in New Window") == wantItem);
        if (wantItem) GCHECK_EQ_STR(items[0], "Open in New Window");
        MCGuiKey("escape");
    });
    MCGuiWait("closed", 10, [] { return OpenMenu() == nullptr; });
}

// The same row's menu, the item clicked.
void ClickItem(const std::string& rel) {
    MCGuiWait("the row on screen", 10, [rel] { return RowLabel(F(rel)) != nullptr; });
    MCGuiStep("a right click on " + rel, [rel] {
        MCGuiClick(RowLabel(F(rel)), -1, -1, 3);
    });
    MCGuiWait("its menu", 10, [] { return OpenMenu() != nullptr; });
    MCGuiStep("Open in New Window clicked", [] {
        GtkWidget* item = MenuButton(OpenMenu(), "Open in New Window");
        GCHECK(item != nullptr);
        if (item) MCGuiClick(item);
    });
}

// The item as the menu runs it, for a window that sits over the first one
// (the harness has no window manager, so the first window's rows are
// under the new windows and a real click would land on them).
void RunItem(const std::string& rel) {
    MCGuiStep("select " + rel, [rel] { Tree()->revealPath(F(rel)); });
    MCGuiWait("selected", 10, [rel] { return Tree()->selectedPath() == F(rel); });
    MCGuiStep("Open in New Window run on " + rel, [rel] {
        if (Tree()->onContextMenu) Tree()->onContextMenu();
        GCHECK(g_action_group_get_action_enabled(G_ACTION_GROUP(Win().window), "newwindowrow"));
        g_action_group_activate_action(G_ACTION_GROUP(Win().window), "newwindowrow", nullptr);
    });
}

}  // namespace

MC_GUI_SUITE(tree_new_window) {
    MCGuiStep("a folder: README.md, src/a.c, src/b.c, docs/guide/g.md, docs/top.md", [] {
        gRepo = MCGuiScratch() + "/newwindowrepo";
        MCGuiWriteFile(F("README.md"), "# top\n");
        MCGuiWriteFile(F("src/a.c"), "// a\n");
        MCGuiWriteFile(F("src/b.c"), "// b\n");
        MCGuiWriteFile(F("docs/top.md"), "top\n");
        MCGuiWriteFile(F("docs/guide/g.md"), "guide\n");
        const size_t before = MCGuiAppWindows().size();
        MCGuiOpenWindow(gRepo);
        gWindowsBefore = MCGuiAppWindows().size();   // with the window on the folder
        GCHECK(gWindowsBefore == before + 1);
        MCGuiSetKeyWindow(nullptr);
    });
    MCGuiWait("drawn, with its rows", 10, [] {
        return Win().window && gtk_widget_get_mapped(GTK_WIDGET(Win().window)) && RowLabel(F("README.md")) &&
               RowLabel(F("src")) && RowLabel(F("docs"));
    });
    MCGuiStep("src and docs open", [] {
        gCurrentBefore = Win().editor->currentPath();
        Tree()->revealPath(F("src/a.c"));
        Tree()->revealPath(F("docs/guide/g.md"));
    });
    MCGuiWait("their rows", 10, [] { return RowLabel(F("src/a.c")) && RowLabel(F("docs/guide/g.md")); });

    // ---- which rows have it
    RightClick("README.md", false);   // a file at the top of the window's folder
    RightClick("src", true);          // a folder
    RightClick("src/a.c", true);      // a file below the top
    // ---- a folder's row: a second window on it
    ClickItem("src");
    MCGuiWait("a second window, on src", 15, [] {
        return MCGuiAppWindows().size() == gWindowsBefore + 1 && On(F("src")).window != nullptr;
    });
    MCGuiStep("the first window unchanged", [] {
        GCHECK_EQ_STR(Win().rootDir, gRepo);
        GCHECK_EQ_STR(Win().editor->currentPath(), gCurrentBefore);
        GCHECK_EQ_STR(On(F("src")).tree->root(), F("src"));
    });
    RunItem("src");
    MCGuiPause(0.7);   // a negative check: no third window opens
    MCGuiStep("again: that window, no third", [] {
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore + 1);
        GCHECK(On(F("src")).window != nullptr);
    });

    // ---- a file's row below the top: a window on its folder with the file
    RunItem("docs/guide/g.md");
    MCGuiWait("a window on docs/guide with g.md shown", 15, [] {
        MCGuiAppWindow w = On(F("docs/guide"));
        return MCGuiAppWindows().size() == gWindowsBefore + 2 && w.editor && w.editor->currentPath() == F("docs/guide/g.md");
    });
    MCGuiStep("the first window's tab is what it was", [] {
        GCHECK_EQ_STR(Win().editor->currentPath(), gCurrentBefore);
        GCHECK(Win().editor->documentFor(F("docs/guide/g.md")) == nullptr);
    });
    // a file of src: the window on src takes it, no other opens
    RunItem("src/b.c");
    MCGuiWait("src's window shows b.c", 15, [] {
        MCGuiAppWindow w = On(F("src"));
        return w.editor && w.editor->currentPath() == F("src/b.c");
    });
    MCGuiStep("no other window opened; the first window did not open it", [] {
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore + 2);
        GCHECK_EQ_STR(Win().editor->currentPath(), gCurrentBefore);
        GCHECK(Win().editor->documentFor(F("src/b.c")) == nullptr);
    });

    MCGuiStep("no row selected: the action is not enabled (the root's row has none either)", [] {
        Tree()->clearSelection();
        if (Tree()->onContextMenu) Tree()->onContextMenu();
        GCHECK(!g_action_group_get_action_enabled(G_ACTION_GROUP(Win().window), "newwindowrow"));
    });

    MCGuiStep("the two windows close", [] {
        MCGuiSetKeyWindow(nullptr);
        gtk_window_close(On(F("src")).window);
        gtk_window_close(On(F("docs/guide")).window);
    });
    MCGuiWait("gone", 10, [] { return MCGuiAppWindows().size() == gWindowsBefore; });
    MCGuiStep("the first window closes, its files go", [] {
        gtk_window_close(Win().window);
        std::filesystem::remove_all(gRepo);
    });
    MCGuiWait("closed", 10, [] { return Win().window == nullptr; });
    MCGuiStep("the first window has the keyboard again", [] {
        MCGuiSetKeyWindow(nullptr);
        MCGuiFocusKeyWindow();
    });
}
