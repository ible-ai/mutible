// window_title_tests.inc — the `window-title:*` groups of run_tests.cpp:
// the window's title (src/WindowTitle.h), the file's path from the
// window's folder, ~ for home outside it, untitled buffers, and what the
// terminal and the browser show while they have the keyboard. Included
// there.
#include "WindowTitle.h"

static void testWindowTitle() {
    GROUP("window-title:path");
    {
        using WindowTitle::displayPath;
        const std::string folder = "/Users/me/work", home = "/Users/me";
        CHECK(displayPath("/Users/me/work/prep/snippets/a.json", folder, home) ==
              "prep/snippets/a.json");
        CHECK(displayPath("/Users/me/work/a.txt", folder, home) == "a.txt");
        CHECK(displayPath("/Users/me/work/a.txt", folder + "/", home) == "a.txt");
        // A folder whose name starts the same is not the folder.
        CHECK(displayPath("/Users/me/workshop/a.txt", folder, home) == "~/workshop/a.txt");
        CHECK(displayPath("/Users/me/notes/todo.md", folder, home) == "~/notes/todo.md");
        // Nor is a home whose name starts the same; the window on home
        // itself counts from it, not "~".
        CHECK(displayPath("/Users/meg/a.txt", folder, home) == "/Users/meg/a.txt");
        CHECK(displayPath("/Users/me/e.txt", home, home) == "e.txt");
        CHECK(displayPath("/Users/me", folder, home) == "~");
        CHECK(displayPath("/etc/hosts", folder, home) == "/etc/hosts");
        CHECK(displayPath("/Users/me/work", folder, home) == "work");
        // No folder, no home: the whole path.
        CHECK(displayPath("/Users/me/a.txt", "", "") == "/Users/me/a.txt");
        CHECK(displayPath("/Users/me/a.txt", "", home) == "~/a.txt");
        // "/" as the folder or home is no prefix to take off.
        CHECK(displayPath("/etc/hosts", "/", "/") == "/etc/hosts");
    }

    GROUP("window-title:document");
    {
        using namespace WindowTitle;
        Input in;
        in.folder = "/Users/me/work";
        in.home = "/Users/me";
        CHECK(title(in) == "work — mutible");   // no tab: the folder's name
        in.path = "/Users/me/work/prep/snippets/agentic-system-design.json";
        CHECK(title(in) == "prep/snippets/agentic-system-design.json — mutible");
        CHECK(subject(in) == "prep/snippets/agentic-system-design.json");
        in.dirty = true;
        CHECK(title(in) == "● prep/snippets/agentic-system-design.json — mutible");
        in.dirty = false;
        in.gone = true;
        CHECK(title(in) == "prep/snippets/agentic-system-design.json (deleted) — mutible");
        in.gone = false;
        in.detail = "  2 pages";
        CHECK(title(in) == "prep/snippets/agentic-system-design.json — mutible  2 pages");
        in.detail.clear();
        in.path = "/Users/me/notes/todo.md";
        CHECK(title(in) == "~/notes/todo.md — mutible");
        // Untitled: its name, never a path.
        in.path = "/Users/me/work/Untitled-2";
        in.untitled = true;
        CHECK(title(in) == "Untitled-2 — mutible");
        in.path.clear();
        CHECK(title(in) == "Untitled-1 — mutible");
        in.untitled = false;
        // A tab that is no file: its name as given.
        in.name = "a.txt (diff)";
        CHECK(title(in) == "a.txt (diff) — mutible");
        // Nothing at all.
        Input none;
        CHECK(title(none) == "mutible");
    }

    GROUP("window-title:focus");
    {
        using namespace WindowTitle;
        Input in;
        in.folder = "/Users/me/work";
        in.home = "/Users/me";
        in.path = "/Users/me/work/src/main.cpp";
        in.dirty = true;
        in.detail = "  3 of 4 done";
        in.focus = Focus::Terminal;
        in.pane = "vim notes.md";
        // The document's dot and detail stay with the document.
        CHECK(title(in) == "vim notes.md — mutible");
        in.pane.clear();
        CHECK(title(in) == "work — mutible");
        in.focus = Focus::Browser;
        in.pane = "Example Domain";
        CHECK(title(in) == "Example Domain — mutible");
        in.pane.clear();
        in.folder.clear();
        CHECK(title(in) == "mutible");
        in.focus = Focus::Document;
        CHECK(title(in) == "● ~/work/src/main.cpp — mutible  3 of 4 done");
    }

    GROUP("window-title:folder");
    {
        // The Mac's (nameFolder): the folder's name after what the window
        // shows, so a window per worktree can be told apart in the Window
        // menu while each shows the same page.
        using namespace WindowTitle;
        Input in;
        in.nameFolder = true;
        in.folder = "/Users/me/ws3";
        in.home = "/Users/me";
        CHECK(title(in) == "ws3 — mutible");   // no tab: the name once
        in.path = "/Users/me/ws3/src/money.ts";
        CHECK(title(in) == "src/money.ts — ws3 — mutible");
        in.dirty = true;
        in.detail = "  [Preview]";
        CHECK(title(in) == "● src/money.ts — ws3 — mutible  [Preview]");
        in.dirty = false;
        in.detail.clear();
        in.path = "/Users/me/notes/todo.md";
        CHECK(title(in) == "~/notes/todo.md — ws3 — mutible");
        // A file named as its folder is still a file.
        in.path = "/Users/me/ws3/ws3";
        CHECK(title(in) == "ws3 — ws3 — mutible");
        in.path.clear();
        in.untitled = true;
        CHECK(title(in) == "Untitled-1 — ws3 — mutible");
        in.untitled = false;
        in.focus = Focus::Browser;
        in.pane = "shop dashboard";
        CHECK(title(in) == "shop dashboard — ws3 — mutible");
        in.pane.clear();
        CHECK(title(in) == "ws3 — mutible");
        in.focus = Focus::Terminal;
        in.pane = "zsh";
        CHECK(title(in) == "zsh — ws3 — mutible");
        // No folder (a window that has none): what it shows alone.
        in.folder.clear();
        CHECK(title(in) == "zsh — mutible");
        in.pane.clear();
        CHECK(title(in) == "mutible");
        // Over SSH the host and path stand where the folder's name would.
        in.focus = Focus::Document;
        in.folder = "/home/eric/proj";
        in.remote = "pi:~/proj";
        in.path = "/home/eric/proj/src/main.c";
        CHECK(title(in) == "src/main.c — pi:~/proj — mutible");
    }

    GROUP("window-title:remote");
    {
        // A window over SSH (stage 8): its host and path after what it
        // shows, or alone where the folder's name would be.
        using namespace WindowTitle;
        Input in;
        in.folder = "/home/eric/proj";
        in.home = "/Users/me";
        in.remote = "pi:~/proj";
        CHECK(title(in) == "pi:~/proj — mutible");
        in.path = "/home/eric/proj/src/main.c";
        in.dirty = true;
        CHECK(title(in) == "● src/main.c — pi:~/proj — mutible");
        in.focus = Focus::Terminal;
        CHECK(title(in) == "pi:~/proj — mutible");
        in.pane = "htop";
        CHECK(title(in) == "htop — pi:~/proj — mutible");
    }
    GROUP("window-title:folder-label");
    {
        // A temporary workspace is named by what it is, never its made-up
        // folder name (ScratchWorkspace.h).
        using namespace WindowTitle;
        Input in;
        in.folder = "/Users/me/Library/Application Support/Mutible/Scratch/2026-12-23-140509";
        in.home = "/Users/me";
        in.nameFolder = true;
        in.folderLabel = "temporary workspace";
        CHECK(title(in) == "temporary workspace — mutible");
        in.path = in.folder + "/notes.md";
        CHECK(title(in) == "notes.md — temporary workspace — mutible");
        in.dirty = true;
        CHECK(title(in) == "● notes.md — temporary workspace — mutible");
        in.focus = Focus::Terminal;
        CHECK(title(in) == "temporary workspace — mutible");
        in.pane = "zsh";
        CHECK(title(in) == "zsh — temporary workspace — mutible");
        // No folder: no label either.
        Input none;
        none.folderLabel = "temporary workspace";
        CHECK(title(none) == "mutible");
    }
}
