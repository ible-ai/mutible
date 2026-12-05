// RemoteSshSuite.cpp — `./build/mutible-guitest remote_ssh`: a window over
// SSH (stage 8, docs/notes/session-host.md, "The GTK port over SSH"; the
// Mac's RemoteSshSuite.mm), with a stand-in for ssh. MUTIBLE_SSH names a
// script that records its arguments, skips ssh's options to the "--", takes
// the host, and runs the remote command as ssh's remote shell would, with
// this build's `mutible` as `mutible` and a variable of its own exported (so
// what the shell sees is the "remote" environment, not this one's). The
// folder it serves is a scratch folder of this machine's, but the window
// reads, writes and stamps nothing of it itself: every read and write goes
// through the host. No real ssh is ever run.
//   - `ssh://standin/<folder>/notes.txt` through the command line's path
//     (the launcher's): one window, on a remote link, its title
//     "notes.txt — standin:<folder> — mutible", the file's tab with its
//     text, clean, with no stamp; ssh run with BatchMode, no pty, `--`
//     before the host, and `mutible host --stdio '<file>'` as the remote
//     command;
//   - typing and Ctrl+S: the host writes the file (the tab clean, the text
//     on disk);
//   - a terminal: its shell is the host's child (`ps` of its parent says
//     mutible) in the host's environment (the stand-in's variable);
//   - the connection drops (the stand-in's process group killed): the
//     window says it is disconnected (its title, Reconnect), the text stays
//     and takes more typing, and a save says why it cannot be made;
//     Reconnect runs ssh again: the file is open on the new host with
//     everything typed, saved there with Ctrl+S, and the terminal has a new
//     shell there that runs a command;
//   - the tree, Quick Open and Find in Folder through the host (second
//     slice, the Mac's #322): the tree's top level is the host's listing
//     (folders first, the ignored log marked, every listing counted by the
//     window's workspace); the folder src opened; two files made on disk
//     appear through the host's notices; Enter on a row opens it through the
//     host; the tree's file operations go through the host (flag 64): New
//     Folder, Rename of an open file and of a folder holding one (the tabs'
//     paths follow, a save then writes the new name), a refused rename (the
//     host's sentence in the status bar, nothing changed), a drag onto a
//     folder, Delete after its question, New File; Ctrl+P lists the host's
//     files without the ignored log and opens src/util.c; Find in Folder
//     finds "2 matches in 2 files" with the log left out, a row opens
//     src/main.c, and Replace All goes through the host's replace (a host
//     without it refuses with a note; the closed file is rewritten, the clean
//     tab shows the new text unsaved, a tab with changes is left alone and
//     named, the question and the count in the local words); after
//     Reconnect a file made on disk appears from the new host;
//   - the connecting window (the Mac's #342): while ssh connects a small
//     window says "Connecting to standin…" (the stand-in sleeps while a flag
//     file exists), then "Starting mutible on standin…" once `host --stdio`
//     said it started on ssh's standard error, then "Opening <folder> on
//     standin…", and closes when the window opens; Cancel kills ssh's
//     process group (its pid is the stand-in's), leaving no window, no
//     alert and no process; Reconnect by the user shows none (the Mac's
//     way): the status bar says "Reconnecting to standin:..." with a Stop
//     button, Stop or Esc ends ssh and leaves the window disconnected with
//     Reconnect shown, and a third press connects; the tries by themselves
//     show no window either;
//   - language servers over SSH (stage 9, Welcome flag 512, the Mac's #358):
//     a window on a folder of its own there, whose lsp.fakelang (the
//     scripted server, build/fakelsp, .fk files) its host starts there (its
//     parent is not this app, and this app runs no server of its own): the
//     URIs it was sent are the remote's paths, with no parent process;
//     main.fk gets its diagnostics, completion through the host takes
//     "helper", Ctrl+S's didSave follows the host's write, Go to Definition
//     opens util.fk through the host, a file made there reaches the server's
//     watchers by the host's disk notice (no inotify of this machine's), a
//     Rust file's server (lsp.rust, standing in for rust-analyzer) starts
//     restricted and the bar asks, Allow is kept per host and folder
//     (ssh://standin/<folder>, never this machine's folder) and the host
//     starts it again with its defaults; closing the window ends both
//     servers there;
//   - the window closes, and the host it ran ends with it;
//   - a stand-in that fails as ssh does for a password, and one whose
//     remote has no mutible: an alert each, in the core's words, and no
//     window.
#include "Harness.h"

#include <glib/gstdio.h>
#include <signal.h>
#include <sys/stat.h>
#include <unistd.h>
#include <vte/vte.h>

#include <atomic>
#include <climits>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "ChangeReviewPage.h"
#include "ComparePanes.h"
#include "ConsentBar.h"
#include "FakeLsp.h"
#include "FolderConsent.h"
#include "FormatOffer.h"
#include "Formatting.h"
#include "Lsp.h"
#include "ConnectWindow.h"
#include "GitChecks.h"
#include "CodeView.h"
#include "GitGutter.h"
#include "Gutter.h"
#include "LineHistoryView.h"
#include "GitPanel.h"
#include "TreeGitColors.h"
#include "ControlPaths.h"
#include "DocumentView.h"
#include "Editor.h"
#include "Latex.h"
#include "LatexClick.h"
#include "PdfView.h"
#include "TabStrip.h"
#include "EnvLock.h"
#include "FileTree.h"
#include "PalettePanel.h"
#include "Markdown.h"
#include "MediaView.h"
#include "RemoteCopies.h"
#include "RemoteWorkspace.h"
#include "Search.h"
#include "SessionLink.h"
#include "Terminal.h"

namespace {

std::string gFolder, gFile, gSsh, gArgs, gPidFile, gBin, gBlock;
std::string gBig, gCopies;   // gCopies: the window's folder of copies
size_t gBigSize = 0;
double gBlockingMs = 0, gMaxGapMs = 0;
gint64 gLastTick = 0;
int gTicks = 0, gTabsBefore = 0;
guint gTickId = 0;
int gShell = 0, gLasting = 0;   // the terminal's shell, and the lasting host that holds it
uint64_t gDocId = 0;
std::string gSocketOfLasting, gLastingFolderPath;
int gHostPidB = 0;
bool gSawNote = false;
bool gHadHost = false;
std::string gHostMode;
std::string gErrors;   // what the command line said, as its caller reads it
size_t gWindowsBefore = 0;
int gHostA = 0, gHostB = 0;
int gTried = 0;
double gSent = 0;
size_t gNoticesBefore = 0;
std::string gSlow;                       // while this file exists the stand-in waits before it starts the host
std::shared_ptr<ConnectWindow> gCw;      // the connecting window a step looked at
unsigned gShownBefore = 0;
int gCancelledPid = 0;

std::string rp(const std::string& p) {
    char buf[PATH_MAX];
    return realpath(p.c_str(), buf) ? std::string(buf) : p;
}

std::string readFile(const std::string& path) {
    std::ifstream in(path);
    std::stringstream ss;
    ss << in.rdbuf();
    return ss.str();
}

int standInPid() { return std::atoi(readFile(gPidFile).c_str()); }

bool gone(int pid) { return pid > 0 && kill(pid, 0) != 0 && errno == ESRCH; }

MCGuiAppWindow remoteWindow() {
    MCGuiAppWindow found;
    for (const MCGuiAppWindow& w : MCGuiAppWindows())
        if (w.editor && w.editor->sessionLink() &&
            w.editor->sessionLink()->kind() == SessionLink::Link::Kind::Remote)
            found = w;
    return found;
}

// ---- the tree's rows, read from its model
GListModel* treeRows() {
    GtkWidget* w = gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(remoteWindow().tree->widget()));
    return GTK_IS_LIST_VIEW(w) ? G_LIST_MODEL(gtk_list_view_get_model(GTK_LIST_VIEW(w))) : nullptr;
}

struct TreeRow {
    std::string name;
    guint depth = 0;
    bool dir = false, ignored = false;
};

std::vector<TreeRow> allTreeRows() {
    std::vector<TreeRow> out;
    GListModel* m = treeRows();
    for (guint i = 0; m && i < g_list_model_get_n_items(m); i++) {
        GtkTreeListRow* r = GTK_TREE_LIST_ROW(g_list_model_get_item(m, i));
        GFileInfo* info = G_FILE_INFO(gtk_tree_list_row_get_item(r));
        TreeRow t;
        t.name = g_file_info_get_name(info);
        t.depth = gtk_tree_list_row_get_depth(r);
        t.dir = g_file_info_get_file_type(info) == G_FILE_TYPE_DIRECTORY;
        t.ignored = g_object_get_data(G_OBJECT(info), "mutible-ignored") != nullptr;
        out.push_back(t);
        g_object_unref(info);
        g_object_unref(r);
    }
    return out;
}

std::string topNames() {
    std::string out;
    for (const TreeRow& r : allTreeRows())
        if (r.depth == 0) out += (out.empty() ? "" : ",") + r.name + (r.dir ? "/" : "");
    return out;
}

bool hasRow(const std::string& name, guint depth) {
    for (const TreeRow& r : allTreeRows())
        if (r.name == name && r.depth == depth) return true;
    return false;
}

std::string statusText() { return gtk_label_get_text(GTK_LABEL(remoteWindow().statusLabel)); }

Document* tabOf(const std::string& path) {
    const MCGuiAppWindow w = remoteWindow();
    return w.editor ? w.editor->documentFor(path) : nullptr;
}

std::string textOf(Document* d) {
    if (!d) return "";
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(d->buffer(), &s, &e);
    char* t = gtk_text_buffer_get_text(d->buffer(), &s, &e, TRUE);
    std::string out = t ? t : "";
    g_free(t);
    return out;
}

std::string titleOf(const MCGuiAppWindow& w) {
    const char* t = w.window ? gtk_window_get_title(w.window) : nullptr;
    return t ? t : "";
}

// Every label's text under `w`, joined.
std::string allText(GtkWidget* w) {
    std::string out;
    if (GTK_IS_LABEL(w)) out += std::string(gtk_label_get_text(GTK_LABEL(w))) + "\n";
    for (GtkWidget* c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c))
        out += allText(c);
    return out;
}

// The text of an alert that is up (a toplevel that is no editor window), or "".
std::string alertText() {
    GtkWindow* top = MCGuiTopWindow();
    if (!top) return "";
    for (const MCGuiAppWindow& a : MCGuiAppWindows())
        if (top == a.window) return "";
    return allText(GTK_WIDGET(top));
}

void dismissAlert() {
    GtkWindow* top = MCGuiTopWindow();
    for (const MCGuiAppWindow& a : MCGuiAppWindows())
        if (top == a.window) return;
    if (top) gtk_window_close(top);
}

// The first widget of `type` under `w`.
GtkWidget* firstOfType(GtkWidget* w, GType type) {
    if (!w) return nullptr;
    if (G_TYPE_CHECK_INSTANCE_TYPE(w, type)) return w;
    for (GtkWidget* c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c))
        if (GtkWidget* hit = firstOfType(c, type)) return hit;
    return nullptr;
}

GtkWidget* nameEntry() { return firstOfType(remoteWindow().tree->namePopover(), GTK_TYPE_ENTRY); }

// The tree's name box (New File, New Folder, Rename) filled in and answered.
void typeName(const std::string& name) {
    MCGuiWait("the name box, with the keyboard", 10, [] {
        GtkWidget* e = nameEntry();
        return e && gtk_widget_is_visible(e) && gtk_widget_has_focus(firstOfType(e, GTK_TYPE_TEXT)) &&
               gtk_window_is_active(remoteWindow().window);
    });
    MCGuiStep("the name typed over what was there", [name] {
        MCGuiKey("ctrl+a");
        MCGuiType(name);
    });
    MCGuiWait("in the box", 10, [name] {
        GtkWidget* e = nameEntry();
        return e && std::string(gtk_editable_get_text(GTK_EDITABLE(e))) == name;
    });
    MCGuiStep("Enter", [] { MCGuiKey("enter"); });
}

// The row at `rel` (from the folder) revealed and selected, the tree with the keyboard.
// The title the strip draws for a document's tab.
std::string stripTitle(Document* d) {
    Editor* ed = remoteWindow().editor;
    const int i = d ? ed->indexOf(d) : -1;
    return i >= 0 && i < ed->strip()->count() ? ed->strip()->item(i).title : std::string("(no tab)");
}

// What a tab of a deleted file shows, as the Mac's (deleted): the tab stays,
// titled "... (deleted)"; a loaded text tab is unsaved too, a picture is not.
bool markedDeleted(Document* d, bool unsaved) {
    if (!d) return false;
    Editor* ed = remoteWindow().editor;
    const std::string t = stripTitle(d);
    return d->gone() && d->dirty() == unsaved && t.size() > 10 &&
           t.compare(t.size() - 10, 10, " (deleted)") == 0 && ed->strip()->item(ed->indexOf(d)).dirty == unsaved;
}

void selectRow(const std::string& rel) {
    MCGuiStep("the row " + rel + " selected", [rel] {
        remoteWindow().tree->revealPath(gFolder + rel);
        remoteWindow().tree->focus();
        MCGuiSetKeyWindow(nullptr);
    });
    MCGuiWait("selected", 10, [rel] { return remoteWindow().tree->selectedPath() == gFolder + rel; });
}

// The tree's Delete on a row, the question answered Delete Permanently.
void deletePermanently(const std::string& rel) {
    selectRow(rel);
    MCGuiStep("Delete " + rel, [] {
        g_action_group_activate_action(G_ACTION_GROUP(remoteWindow().window), "trash", nullptr);
    });
    MCGuiWait("the question", 10, [] { return alertText().find("permanently") != std::string::npos; });
    MCGuiStep("Delete Permanently", [] {
        MCGuiSetKeyWindow(MCGuiTopWindow());
        MCGuiClick(MCGuiFindButton(GTK_WIDGET(MCGuiTopWindow()), "Delete Permanently"));
    });
    MCGuiWait("the question closed", 10, [] { return alertText().empty(); });
}


// A PNG of w by h pixels at `path`.
void writePng(const std::string& path, int w, int h) {
    GdkPixbuf* pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, w, h);
    gdk_pixbuf_fill(pb, 0x336699ff);
    gdk_pixbuf_save(pb, path.c_str(), "png", nullptr, nullptr);
    g_object_unref(pb);
}

// A PDF of `pages` empty pages, its cross-reference table made as it goes.
std::string pdfOf(int pages) {
    std::string out = "%PDF-1.4\n";
    std::vector<size_t> at;
    auto object = [&](const std::string& body) {
        at.push_back(out.size());
        out += std::to_string(at.size()) + " 0 obj\n" + body + "\nendobj\n";
    };
    object("<< /Type /Catalog /Pages 2 0 R >>");
    std::string kids;
    for (int i = 0; i < pages; i++) kids += std::to_string(3 + i) + " 0 R ";
    object("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pages) + " >>");
    for (int i = 0; i < pages; i++) object("<< /Type /Page /Parent 2 0 R /MediaBox [0 0 200 100] >>");
    const size_t xref = out.size();
    out += "xref\n0 " + std::to_string(at.size() + 1) + "\n0000000000 65535 f \n";
    for (size_t o : at) {
        char line[32];
        snprintf(line, sizeof line, "%010zu 00000 n \n", o);
        out += line;
    }
    out += "trailer\n<< /Size " + std::to_string(at.size() + 1) + " /Root 1 0 R >>\nstartxref\n" +
           std::to_string(xref) + "\n%%EOF\n";
    return out;
}

bool modeIs(const std::string& path, mode_t mode) {
    struct stat st;
    return stat(path.c_str(), &st) == 0 && (st.st_mode & 0777) == mode;
}

void writeScript(const std::string& path, const std::string& body) {
    MCGuiWriteFile(path, body);
    chmod(path.c_str(), 0755);
}

// `command` typed into the terminal until `expect` shows on its screen,
// again every 3 s: a remote shell has no integration's marks to say its
// line editor is ready, and one starting may drop what came before it.
bool runUntil(const std::string& command, const std::string& expect) {
    Terminal* t = remoteWindow().terminal;
    if (!t || !t->vteWidget()) return false;
    if (t->recentText(40).find(expect) != std::string::npos) return true;
    const double now = (double)g_get_monotonic_time() / 1000.0;
    if (now - gSent > 3000) {
        gSent = now;
        const std::string line = command + "\n";
        vte_terminal_feed_child(VTE_TERMINAL(t->vteWidget()), line.c_str(), (gssize)line.size());
    }
    return false;
}

// A fresh word for an alert's steps.
void fails(const std::string& what, const std::string& body, const std::string& address,
           const std::string& expect) {
    MCGuiStep(what, [body, address] {
        gWindowsBefore = MCGuiAppWindows().size();
        const std::string script = rp(MCGuiScratch()) + "/ssh-fails";
        writeScript(script, body);
        EnvLock::envSet("MUTIBLE_SSH", script.c_str());
        gErrors.clear();
        MCGuiCommandLine({address}, gFolder, &gErrors);
    });
    MCGuiWait(what + ": an alert says why", 20, [expect] {
        return alertText().find(expect) != std::string::npos;
    });
    MCGuiStep(what + ": its words, and no window", [expect, address] {
        const std::string text = alertText();
        MCGuiNote("alert: %s", text.c_str());
        GCHECK(text.find("Could not open " + address) != std::string::npos);
        GCHECK(text.find(expect) != std::string::npos);
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore);
        GCHECK(gErrors.find(address) != std::string::npos);
        dismissAlert();
    });
    MCGuiWait(what + ": the alert gone", 10, [] { return alertText().empty(); });
}

// ---- git over SSH (stage 9; skipped without git): a window on a repository
// of its own there, whose Source Control, change bars, tree colors and
// branch come from git run by its host (Welcome flag 256). The stand-in's
// folder is this machine's, so git run here on the window's path would find
// the same repository and every check pass with the routing broken: the
// window's workspace counts the host's runs (gitRuns, gitNotices), and what
// git there says is read apart from the window (gitchecks::GitText).
std::string gGitFolder, gKeptObject, gGitOrigin, gGitOther, gLockedSsh, gLockedSeen;
std::vector<std::string> gRefusals;
gint64 gSyncAtUs = 0;
size_t gGitRunsBefore = 0, gGitNoticesBefore = 0, gGitDocsBefore = 0;
std::atomic<bool> gLostAnswered{false};
std::string gLostText;
GitResult gLostResult;

GitPanel* gitPanel() { return gitchecks::Panel(); }
RemoteWorkspace* gitWs() { return gitchecks::RepoWindow().remoteWs; }
int gitRow(const std::string& description) { return gitchecks::RowOf(description); }

ChangeReviewPage* reviewPage() {
    Editor* e = gitchecks::RepoWindow().editor;
    return e ? dynamic_cast<ChangeReviewPage*>(e->currentPage()) : nullptr;
}
Document* gCompared = nullptr;

// Open in New Window on a row, over SSH (the Mac's #388): a folder's row
// opens a new ssh:// window on that folder (a connect of its own), the same
// row again brings that window forward with no ssh run and no third window,
// a file's row in that folder goes to that window, never the window clicked
// in, and a file at the top of the window's folder has no item. The
// stand-in rewrites its arguments file on every run: its stamp says whether
// ssh ran.
MCGuiAppWindow remoteOn(const std::string& folder) {
    MCGuiAppWindow found;
    for (const MCGuiAppWindow& w : MCGuiAppWindows())
        if (w.editor && w.editor->sessionLink() && w.editor->sessionLink()->kind() == SessionLink::Link::Kind::Remote &&
            w.rootDir == folder)
            found = w;
    return found;
}

// The window's tree selects `path`, and the right click's hook has said
// whether the item is on.
bool newWindowEnabled(const std::string& path) {
    MCGuiAppWindow w = remoteOn(gFolder);
    if (w.tree->selectedPath() != path) return false;
    if (w.tree->onContextMenu) w.tree->onContextMenu();
    return g_action_group_get_action_enabled(G_ACTION_GROUP(w.window), "newwindowrow");
}
void newWindowRun() {
    g_action_group_activate_action(G_ACTION_GROUP(remoteOn(gFolder).window), "newwindowrow", nullptr);
}

long long sshStamp() {
    struct stat st;
    return stat(gArgs.c_str(), &st) == 0 ? (long long)st.st_mtim.tv_sec * 1000000000LL + st.st_mtim.tv_nsec : 0;
}
long long gStampBefore = 0;

void newWindowOverSsh() {
    MCGuiStep("Open in New Window over SSH: the rows selected one by one", [] {
        gWindowsBefore = MCGuiAppWindows().size();
        remoteOn(gFolder).tree->revealPath(gFolder + "/notes.txt");
    });
    MCGuiWait("notes.txt, a file at the top", 20, [] { return remoteOn(gFolder).tree->selectedPath() == gFile; });
    MCGuiStep("it has no item", [] { GCHECK(!newWindowEnabled(gFile)); });
    MCGuiStep("src/main.c", [] { remoteOn(gFolder).tree->revealPath(gFolder + "/src/main.c"); });
    MCGuiWait("selected", 20, [] { return remoteOn(gFolder).tree->selectedPath() == gFolder + "/src/main.c"; });
    MCGuiStep("a file below the top has it", [] {
        GCHECK(newWindowEnabled(gFolder + "/src/main.c"));
        remoteOn(gFolder).tree->revealPath(gFolder + "/src");
    });
    MCGuiWait("src selected", 20, [] { return remoteOn(gFolder).tree->selectedPath() == gFolder + "/src"; });
    MCGuiStep("a folder has it; the item runs: a new ssh:// window on src", [] {
        GCHECK(newWindowEnabled(gFolder + "/src"));
        gErrors.clear();
        gStampBefore = sshStamp();
        newWindowRun();
    });
    MCGuiWait("a window on src, over a link of its own", 30, [] {
        return MCGuiAppWindows().size() == gWindowsBefore + 1 && remoteOn(gFolder + "/src").window != nullptr;
    });
    MCGuiStep("ssh was run for it; the first window as it was; again", [] {
        GCHECK(sshStamp() != gStampBefore);
        GCHECK_EQ_STR(remoteOn(gFolder).rootDir, gFolder);
        GCHECK_EQ_STR(remoteOn(gFolder).editor->currentPath(), gFile);
        gStampBefore = sshStamp();
        GCHECK(newWindowEnabled(gFolder + "/src"));
        newWindowRun();
    });
    MCGuiPause(1.0);   // a negative check: no third window, no more ssh
    MCGuiStep("again: that window comes forward, no third, no ssh run", [] {
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore + 1);
        GCHECK(sshStamp() == gStampBefore);
        remoteOn(gFolder).tree->revealPath(gFolder + "/src/util.c");
    });
    MCGuiWait("util.c selected", 20, [] { return remoteOn(gFolder).tree->selectedPath() == gFolder + "/src/util.c"; });
    MCGuiStep("a file of src: that window shows it, the first one does not", [] {
        GCHECK(newWindowEnabled(gFolder + "/src/util.c"));
        newWindowRun();
    });
    MCGuiWait("src's window has util.c", 30, [] {
        MCGuiAppWindow w = remoteOn(gFolder + "/src");
        return w.editor && w.editor->currentPath() == gFolder + "/src/util.c";
    });
    MCGuiStep("no third window, no ssh run; the first window kept notes.txt", [] {
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore + 1);
        GCHECK(sshStamp() == gStampBefore);
        GCHECK_EQ_STR(remoteOn(gFolder).editor->currentPath(), gFile);
        GCHECK(gErrors.empty());
        MCGuiSetKeyWindow(nullptr);
        gtk_window_close(remoteOn(gFolder + "/src").window);
    });
    MCGuiWait("closed", 30, [] { return MCGuiAppWindows().size() == gWindowsBefore; });
    MCGuiStep("the first window's notes.txt once more", [] { remoteWindow().editor->openFile(gFile); });
    MCGuiWait("notes.txt shown", 10, [] { return remoteWindow().editor->currentPath() == gFile; });
}

void gitOverSsh() {
    using namespace gitchecks;
    MCGuiStep("git over SSH: a repository there", [] {
        const std::string made = rp(MCGuiScratch()) + "/remote-git";
        g_mkdir_with_parents(made.c_str(), 0700);
        gGitFolder = rp(made);
        Repo() = gGitFolder;
        MCGuiWriteFile(gGitFolder + "/a.txt", "one\ntwo\nthree\n");
        MCGuiWriteFile(gGitFolder + "/b.txt", "bee\n");
    });
    Shell("git init, add, commit there", "set -e; cd '" + rp(MCGuiScratch()) + "/remote-git' && " + G() +
                                             " init -q -b main && " + G() + " add -A && " + G() +
                                             " commit -qm first");
    MCGuiStep("a.txt changed there; ssh://standin/<repo>/a.txt", [] {
        MCGuiWriteFile(gGitFolder + "/a.txt", "one\nTWO\nthree\n");
        gErrors.clear();
        gWindowsBefore = MCGuiAppWindows().size();
        MCGuiCommandLine({"ssh://standin" + gGitFolder + "/a.txt"}, gFolder, &gErrors);
    });
    MCGuiWait("its window, with a.txt", 30, [] {
        MCGuiAppWindow w = RepoWindow();
        return MCGuiAppWindows().size() == gWindowsBefore + 1 && w.editor && w.editor->currentPath() == gGitFolder + "/a.txt";
    });
    MCGuiStep("its host runs git for it; Ctrl+Shift+G", [] {
        MCGuiSetKeyWindow(nullptr);
        GCHECK(gErrors.empty());
        GCHECK(alertText().empty());
        GCHECK(gitPanel() != nullptr);
        if (!gitPanel()) return;
        GCHECK(gitPanel()->overSsh());
        GCHECK(RepoWindow().editor->sessionLink()->runsGit());
        MCGuiKey("ctrl+shift+g");
    });
    MCGuiWait("the panel shows", 10, [] { return gitPanel() && gitPanel()->active(); });
    MCGuiWait("it lists the change, from git run by the host", 20, [] {
        return Rows({"# Changes  1", "W M a.txt"}) && gitWs() && gitWs()->gitRuns > 0;
    });
    MCGuiStep("Review Changes is offered over SSH too", [] {
        GCHECK(gitPanel()->reviewButtonShown());
        GCHECK(!gitPanel()->errorLine().size() || gitPanel()->errorLine().find("newer mutible") == std::string::npos);
    });
    MCGuiWait("the branch in the panel, the tree's change count", 20, [] {
        return gitPanel()->branchText().find("main") != std::string::npos && RepoWindow().treeColors &&
               RepoWindow().treeColors->changeCount() == 1;
    });
    MCGuiWait("a change bar on a.txt, against the index there", 20, [] {
        GitGutter* bars = RepoWindow().changeBars;
        return bars && bars->barCount() == 1 && bars->barDescriptions()[0].rfind("modified ", 0) == 0;
    });
    // Line history over SSH: the box for a line is blame run by the host's
    // git (the run counter moves), and the changed line is not committed;
    // the sessions are this machine's transcripts and are not looked at.
    MCGuiWait("a.txt's rows are laid out", 15, [] {
        Gutter* g = RepoWindow().editor->codeView()->gutter();
        return g->rectOfLine(2).size.height > 0 && MCGuiOnScreen(g->widget());
    });
    MCGuiStep("resting on the first line's number", [] {
        gGitRunsBefore = gitWs()->gitRuns;
        GCHECK(RepoWindow().lineHistory != nullptr);
        Gutter* g = RepoWindow().editor->codeView()->gutter();
        const graphene_rect_t r = g->rectOfLine(0);
        g->pointerAt(g->numbersRight() - 4, r.origin.y + r.size.height / 2);
    });
    MCGuiWait("the box names the commit, and the host ran the blame", 20, [] {
        LineHistoryView* h = RepoWindow().lineHistory;
        return h && h->popupVisible() && h->popupText().find("\nfirst\n") != std::string::npos &&
               gitWs()->gitRuns > gGitRunsBefore;
    });
    MCGuiStep("the changed line is not committed", [] {
        Gutter* g = RepoWindow().editor->codeView()->gutter();
        const graphene_rect_t r = g->rectOfLine(1);
        g->pointerAt(g->numbersRight() - 4, r.origin.y + r.size.height / 2);
    });
    MCGuiWait("so the box says", 15, [] {
        LineHistoryView* h = RepoWindow().lineHistory;
        return h && h->popupLine() == 1 && h->popupText().rfind("Not committed\n", 0) == 0;
    });
    MCGuiStep("the pointer leaves the gutter", [] {
        RepoWindow().editor->codeView()->gutter()->pointerAt(-1, -1);
    });
    MCGuiWait("the box closes", 5, [] { return !RepoWindow().lineHistory->popupVisible(); });
    MCGuiStep("a row opens the review page, read from the host", [] {
        gGitRunsBefore = gitWs()->gitRuns;
        gitPanel()->reviewRow(gitRow("W M a.txt"), true);
    });
    MCGuiWait("the page lists a.txt with its change, from the host's git and work tree", 20, [] {
        ChangeReviewPage* p = reviewPage();
        return p && p->loaded() && p->pageText().find("TWO") != std::string::npos &&
               gitWs()->gitRuns > gGitRunsBefore;
    });
    MCGuiStep("stage a.txt", [] {
        gGitRunsBefore = gitWs()->gitRuns;
        gitPanel()->toggleStage(gitRow("W M a.txt"));
    });
    MCGuiWait("staged, by the host", 15, [] {
        return Rows({"# Staged changes  1", "S M a.txt"}) && gitWs()->gitRuns > gGitRunsBefore;
    });
    MCGuiStep("git there says a.txt is staged", [] {
        GCHECK_EQ_STR(GitText({"diff", "--cached", "--name-only"}), "a.txt\n");
        gitPanel()->setMessage("second, over ssh");
        gitPanel()->commit();
    });
    MCGuiWait("committed: nothing left to list", 20, [] {
        return Panel()->inRepository() && RowsNow().empty() && Panel()->message().empty();
    });
    MCGuiStep("git there has the commit, and nothing changed", [] {
        GCHECK_EQ_STR(GitText({"log", "-1", "--format=%s"}), "second, over ssh\n");
        GCHECK_EQ_STR(GitText({"status", "--porcelain"}), "");
    });
    MCGuiWait("the change bar gone, the tree's colors too", 20, [] {
        GitGutter* bars = RepoWindow().changeBars;
        return bars && bars->barCount() == 0 && RepoWindow().treeColors->changeCount() == 0;
    });
    MCGuiStep("b.txt changed there, and a new file", [] {
        gGitNoticesBefore = gitWs()->gitNotices;
        MCGuiWriteFile(gGitFolder + "/b.txt", "bee two\n");
        MCGuiWriteFile(gGitFolder + "/new.txt", "new\n");
    });
    MCGuiWait("listed by the host's notice, no refresh asked", 20, [] {
        return gitWs()->gitNotices > gGitNoticesBefore && Rows({"# Changes  2", "W M b.txt", "W U new.txt"});
    });
    MCGuiStep("discarding the new file is refused (no Trash there)", [] {
        gitPanel()->discardRow(gitRow("W U new.txt"));
        MCGuiNote("said: %s", gitPanel()->errorLine().c_str());
        GCHECK(gitPanel()->errorLine().find("not tracked by git") != std::string::npos);
        GCHECK(g_file_test((gGitFolder + "/new.txt").c_str(), G_FILE_TEST_EXISTS));
        GCHECK(!QuestionUp());
    });
    MCGuiStep("Discard Changes on b.txt asks", [] { gitPanel()->discardRow(gitRow("W M b.txt")); });
    MCGuiWait("the question", 10, QuestionUp);
    MCGuiStep("it names the file; Discard Changes", [] {
        GCHECK(QuestionText().find("Discard the changes to b.txt?") != std::string::npos);
        Answer("Discard Changes");
    });
    MCGuiWait("discarded there, its changed copy kept as a git object", 20, [] {
        return QuestionGone() && MCGuiReadFile(gGitFolder + "/b.txt") == "bee\n" &&
               gitPanel()->errorLine().find("git object") != std::string::npos;
    });
    MCGuiStep("the object named, and no Undo Discard", [] {
        MCGuiSetKeyWindow(nullptr);
        const std::string line = gitPanel()->errorLine();
        MCGuiNote("said: %s", line.c_str());
        const size_t at = line.find("git object ");
        GCHECK(at != std::string::npos);
        if (at != std::string::npos && at + 11 + 12 <= line.size()) gKeptObject = line.substr(at + 11, 12);
        GCHECK(gKeptObject.size() == 12);
        GCHECK(gitPanel()->undoDiscardTitle().empty());
        GCHECK_EQ_STR(GitText({"cat-file", "-p", gKeptObject.empty() ? "none" : gKeptObject}), "bee two\n");
    });
    // ---- fetch, pull and push over SSH (stage 9's third slice): the host
    // runs them there, with that machine's credentials and never a prompt.
    // The remote's origin is a bare repository on the stand-in's disk.
    MCGuiStep("an origin there: a bare repository beside it", [] {
        gGitOrigin = rp(MCGuiScratch()) + "/remote-git-origin.git";
        gGitOther = rp(MCGuiScratch()) + "/remote-git-other";
    });
    Shell("git init --bare there, and the remote's name", "set -e; " + G() + " init -q --bare -b main '" + rp(MCGuiScratch()) +
                                                              "/remote-git-origin.git' && cd '" + rp(MCGuiScratch()) +
                                                              "/remote-git' && " + G() + " remote add origin '" + rp(MCGuiScratch()) +
                                                              "/remote-git-origin.git'");
    MCGuiStep("Push publishes main to origin, through the host", [] {
        gGitRunsBefore = gitWs()->gitRuns;
        gitPanel()->push();
    });
    MCGuiWait("pushed", 60, [] { return gitPanel()->lastSync() == "push ok"; });
    MCGuiStep("the push ran on the host; origin has the commit, and main tracks it", [] {
        GCHECK(gitWs()->gitRuns > gGitRunsBefore);
        GCHECK_EQ_STR(GitText({"--git-dir", gGitOrigin, "log", "-1", "--format=%s", "main"}), "second, over ssh\n");
        GCHECK_EQ_STR(GitText({"rev-parse", "--abbrev-ref", "main@{upstream}"}), "origin/main\n");
    });
    Shell("someone else pushes a commit to origin",
          "set -e; " + G() + " clone -q '" + rp(MCGuiScratch()) + "/remote-git-origin.git' '" + rp(MCGuiScratch()) +
              "/remote-git-other' && cd '" + rp(MCGuiScratch()) + "/remote-git-other' && echo other > c.txt && " + G() +
              " add c.txt && " + G() + " commit -qm 'from elsewhere' && " + G() + " push -q");
    MCGuiStep("Fetch, through the host", [] {
        gGitRunsBefore = gitWs()->gitRuns;
        gitPanel()->fetch();
    });
    MCGuiWait("fetched", 60, [] { return gitPanel()->lastSync() == "fetch ok"; });
    MCGuiStep("origin/main has the other commit, main not yet; Pull", [] {
        GCHECK(gitWs()->gitRuns > gGitRunsBefore);
        GCHECK_EQ_STR(GitText({"log", "-1", "--format=%s", "origin/main"}), "from elsewhere\n");
        GCHECK_EQ_STR(GitText({"log", "-1", "--format=%s", "main"}), "second, over ssh\n");
        gitPanel()->pull();
    });
    MCGuiWait("pulled", 60, [] { return gitPanel()->lastSync() == "pull ok"; });
    MCGuiStep("the other commit is in the work tree there", [] {
        GCHECK_EQ_STR(GitText({"log", "-1", "--format=%s"}), "from elsewhere\n");
        GCHECK_EQ_STR(MCGuiReadFile(gGitFolder + "/c.txt"), "other\n");
    });
    // What the host refuses it says in its own words, whoever asks: a
    // forced push, a deletion and a URL (the panel never sends them).
    MCGuiStep("a forced push, a deletion and a URL go to the host", [] {
        gLostAnswered = false;
        std::shared_ptr<RemoteWorkspace> ws = gitWs()->shared_from_this();
        GitRunnerPtr runner = hostGitRunner(ws);
        const std::string dir = gGitFolder;
        std::thread([runner, ws, dir] {
            gRefusals.clear();
            for (const std::vector<std::string>& args :
                 {std::vector<std::string>{"push", "--force", "origin", "main"},
                  std::vector<std::string>{"push", "origin", "+main"},
                  std::vector<std::string>{"push", "origin", ":main"},
                  std::vector<std::string>{"fetch", "https://example.invalid/x.git"}})
                gRefusals.push_back((*runner)(dir, args, 20, nullptr).err);
            gLostAnswered = true;
        }).detach();
    });
    MCGuiWait("answered", 30, [] { return gLostAnswered.load(); });
    MCGuiStep("each in the host's sentence; origin unchanged", [] {
        GCHECK(gRefusals.size() == 4);
        if (gRefusals.size() != 4) return;
        for (const std::string& r : gRefusals) MCGuiNote("refused: %s", r.c_str());
        GCHECK(gRefusals[0].find("does not force, delete or mirror a push for a window") != std::string::npos);
        GCHECK(gRefusals[1].find("does not force or delete a ref for a window") != std::string::npos);
        GCHECK(gRefusals[2].find("does not force or delete a ref for a window") != std::string::npos);
        GCHECK(gRefusals[3].find("names one of the repository's remotes") != std::string::npos);
        GCHECK_EQ_STR(GitText({"--git-dir", gGitOrigin, "log", "-1", "--format=%s", "main"}), "from elsewhere\n");
    });
    // An origin that needs a key that machine cannot use: its ssh (the
    // repository's core.sshCommand, a script that answers as a server
    // refusing the key would) fails at once, and the panel says what to set
    // up there rather than hanging on a prompt.
    MCGuiStep("origin now needs credentials there", [] {
        gLockedSsh = rp(MCGuiScratch()) + "/locked-ssh";
        gLockedSeen = rp(MCGuiScratch()) + "/locked-ssh-seen.txt";
        MCGuiWriteFile(gLockedSsh, "#!/bin/sh\necho ran > '" + gLockedSeen + "'\n" +
                                       "echo 'git@locked.invalid: Permission denied (publickey).' >&2\nexit 255\n");
        chmod(gLockedSsh.c_str(), 0755);
    });
    Shell("origin's url and its ssh there", "set -e; cd '" + rp(MCGuiScratch()) + "/remote-git' && " + G() +
                                                " remote set-url origin git@locked.invalid:x.git && " + G() +
                                                " config core.sshCommand '" + rp(MCGuiScratch()) + "/locked-ssh'");
    MCGuiStep("Fetch, with no credentials there", [] {
        gSyncAtUs = g_get_monotonic_time();
        gitPanel()->fetch();
    });
    MCGuiWait("failed", 60, [] { return gitPanel()->lastSync() == "fetch failed"; });
    MCGuiStep("said plainly, with the line that says why, at once", [] {
        const std::string line = gitPanel()->errorLine();
        MCGuiNote("said: %s (after %.0f ms)", line.c_str(), (g_get_monotonic_time() - gSyncAtUs) / 1000.0);
        GCHECK(line.rfind("origin needs credentials set up on ", 0) == 0);
        GCHECK(line.find("never asks for a password") != std::string::npos);
        GCHECK(line.find("\ngit: git@locked.invalid: Permission denied (publickey).") != std::string::npos);
        GCHECK_EQ_STR(MCGuiReadFile(gLockedSeen), "ran\n");
        GCHECK(g_get_monotonic_time() - gSyncAtUs < 30 * 1000000);
    });
    // The review and commit pages and the comparisons are read from the host
    // (the stand-in's folder is this machine's too: the host's runs and
    // reads are told by gitRuns and by the files changing on disk).
    MCGuiStep("b.txt changed again there; Review Changes", [] {
        MCGuiWriteFile(gGitFolder + "/b.txt", "bee four\n");
    });
    MCGuiWait("listed", 20, [] { return Rows({"# Changes  2", "W M b.txt", "W U new.txt"}); });
    MCGuiStep("Review Changes", [] {
        gGitRunsBefore = gitWs()->gitRuns;
        gitPanel()->reviewChanges();
    });
    MCGuiWait("the page lists b.txt and the new file, with b.txt's change", 20, [] {
        ChangeReviewPage* p = reviewPage();
        return p && p->loaded() && !p->isCommit() && p->pageText().find("bee four") != std::string::npos &&
               gitWs()->gitRuns > gGitRunsBefore;
    });
    MCGuiStep("Stage on b.txt's block; the host stages it", [] {
        ChangeReviewPage* p = reviewPage();
        GCHECK(p && p->blockCount() > 0);
        if (!p || p->blockCount() == 0) return;
        // The first block in page order belongs to b.txt (new.txt follows).
        GCHECK(p->press("Stage", (size_t)p->rowOfBlock(0)));
    });
    MCGuiWait("git there has b.txt staged", 20, [] {
        return GitText({"diff", "--cached", "--name-only"}) == "b.txt\n";
    });
    MCGuiStep("Unstage it again, so the later checks start clean", [] {
        GitText({"reset", "-q"});
    });
    MCGuiStep("a graph row opens the commit's review page", [] {
        std::string hash = GitText({"rev-parse", "HEAD"});
        while (!hash.empty() && hash.back() == '\n') hash.pop_back();
        GCHECK(hash.size() == 40);
        gGitRunsBefore = gitWs()->gitRuns;
        gitPanel()->pressedGraphCommit(hash, false);
    });
    MCGuiWait("the commit's files, read there", 20, [] {
        ChangeReviewPage* p = reviewPage();
        return p && p->loaded() && p->isCommit() && p->headerTitle().find("from elsewhere") != std::string::npos &&
               p->fileCount() == 1 && p->pageText().find("c.txt") != std::string::npos &&
               gitWs()->gitRuns > gGitRunsBefore;
    });
    MCGuiStep("Compare with the first commit: its text from the host, the file's from the host too", [] {
        std::string first = GitText({"rev-list", "--max-parents=0", "HEAD"});
        while (!first.empty() && first.back() == '\n') first.pop_back();
        gGitDocsBefore = RepoWindow().editor->documents().size();
        TabSessions::PageTab pt;
        pt.kind = "compare";
        pt.title = "a.txt (first commit)";
        pt.fileName = "a.txt";
        pt.left = {gGitFolder + "/a.txt", first, "first"};
        pt.right = {gGitFolder + "/a.txt", "", "a.txt"};
        gCompared = nullptr;
        RepoWindow().editor->remakeComparison(pt, -1, true, [](Document* d) { gCompared = d; });
    });
    MCGuiWait("the comparison opens, with the old text and the file's", 20, [] {
        return gCompared && gCompared->compare() &&
               gCompared->compare()->spec.leftText == "one\ntwo\nthree\n" &&
               gCompared->compare()->spec.rightText == "one\nTWO\nthree\n";
    });
    MCGuiStep("an agent's proposed change (a decision) stays refused", [] {
        const size_t docs = RepoWindow().editor->documents().size();
        CompareSpec spec;
        spec.title = "a.txt (proposed)";
        spec.decisionPrompt = "Accept?";
        RepoWindow().editor->showComparison(spec);
        const std::string said = gtk_label_get_text(GTK_LABEL(RepoWindow().statusLabel));
        GCHECK(said.find("does not work in a window over SSH yet") != std::string::npos);
        GCHECK(RepoWindow().editor->documents().size() == docs);
    });
    // ---- Discard of a block and the conflict choices on the page, over SSH:
    // the host's git writes the work tree (git apply of one patch), the
    // changed copy is kept there as a git object, and a clean tab follows.
    MCGuiStep("d.txt, f.txt and e.txt written there", [] {
        std::string l;
        for (int i = 1; i <= 12; i++) l += "l" + std::to_string(i) + "\n";
        MCGuiWriteFile(gGitFolder + "/d.txt", l);
        MCGuiWriteFile(gGitFolder + "/f.txt", l);
        std::string e;
        for (int i = 1; i <= 9; i++) e += "p" + std::to_string(i) + "\n";
        MCGuiWriteFile(gGitFolder + "/e.txt", e);
    });
    Shell("commit them, a branch with its own e.txt, and main's own",
          "set -e; cd '" + rp(MCGuiScratch()) + "/remote-git' && " + G() + " add d.txt f.txt e.txt && " + G() +
              " commit -qm more && " + G() + " checkout -q -b theirs && sed -e 's/^p1$/T1/' -e 's/^p9$/T9/' e.txt >e.tmp && mv e.tmp e.txt && " +
              G() + " commit -qam theirs && " + G() + " checkout -q main && sed -e 's/^p1$/M1/' -e 's/^p9$/M9/' e.txt >e.tmp && mv e.tmp e.txt && " +
              G() + " commit -qam ours");
    MCGuiStep("d.txt and f.txt each changed in two places; d.txt open in a tab", [] {
        for (const char* f : {"/d.txt", "/f.txt"}) {
            std::string l;
            for (int i = 1; i <= 12; i++) l += (i == 2 || i == 11 ? "X" : "l") + std::to_string(i) + "\n";
            MCGuiWriteFile(gGitFolder + f, l);
        }
        RepoWindow().editor->openFile(gGitFolder + "/d.txt");
    });
    MCGuiWait("the tab holds d.txt as changed", 20, [] {
        Document* d = RepoWindow().editor->active();
        return d && d->path() == gGitFolder + "/d.txt" && !d->loading() && d->text().find("X11") != std::string::npos;
    });
    MCGuiStep("Review Changes", [] { gitPanel()->reviewChanges(); });
    MCGuiWait("the page lists d.txt and f.txt with two blocks each", 20, [] {
        ChangeReviewPage* p = reviewPage();
        return p && p->loaded() && !p->isCommit() && p->blockCount() == 5 && p->pageText().find("f.txt") != std::string::npos;
    });
    MCGuiStep("Discard on f.txt's first block (a file no tab holds)", [] {
        ChangeReviewPage* p = reviewPage();
        GCHECK(p && p->blockCount() == 5);
        if (!p || p->blockCount() < 5) return;
        // Blocks 0 and 1 are d.txt's, 2 and 3 f.txt's, 4 the new file's.
        GCHECK(p->press("Discard", (size_t)p->rowOfBlock(2)));
    });
    MCGuiWait("the question", 10, QuestionUp);
    MCGuiStep("it says the other machine has no Trash; Discard Change", [] {
        const std::string q = QuestionText();
        GCHECK(q.find("no Trash") != std::string::npos);
        Answer("Discard Change");
    });
    MCGuiWait("f.txt there lost only that block, the page says where the copy is", 20, [] {
        ChangeReviewPage* p = reviewPage();
        return QuestionGone() && MCGuiReadFile(gGitFolder + "/f.txt") == "l1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nX11\nl12\n" && p &&
               p->messageText().find("git object") != std::string::npos;
    });
    MCGuiStep("the object holds the file as it was", [] {
        MCGuiSetKeyWindow(nullptr);
        ChangeReviewPage* p = reviewPage();
        GCHECK(p != nullptr);
        if (!p) return;
        const std::string line = p->messageText();
        MCGuiNote("said: %s", line.c_str());
        GCHECK(line.find("over SSH yet") == std::string::npos);
        const size_t at = line.find("git object ");
        std::string object = at == std::string::npos ? "none" : line.substr(at + 11, 12);
        GCHECK_EQ_STR(GitText({"cat-file", "-p", object}), "l1\nX2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nX11\nl12\n");
    });
    MCGuiWait("the page reloaded with four blocks", 20, [] {
        ChangeReviewPage* p = reviewPage();
        return p && p->loaded() && p->blockCount() == 4;
    });
    MCGuiStep("Discard on d.txt's first block (its tab is clean)", [] {
        ChangeReviewPage* p = reviewPage();
        GCHECK(p && p->blockCount() == 4);
        if (!p || p->blockCount() < 4) return;
        GCHECK(p->press("Discard", (size_t)p->rowOfBlock(0)));
    });
    MCGuiWait("the question", 10, QuestionUp);
    MCGuiStep("Discard Change", [] { Answer("Discard Change"); });
    MCGuiWait("d.txt there lost only that block, and its clean tab follows, still clean", 20, [] {
        if (!QuestionGone() || MCGuiReadFile(gGitFolder + "/d.txt") != "l1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nX11\nl12\n") return false;
        for (Document* d : RepoWindow().editor->documents())
            if (d->path() == gGitFolder + "/d.txt")
                return d->text() == "l1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nX11\nl12\n" && !d->dirty();
        return false;
    });
    MCGuiStep("a save from that tab goes through: the host counts the file as the tab has it", [] {
        RepoWindow().editor->openFile(gGitFolder + "/d.txt");
        MCGuiKey("ctrl+home");
        MCGuiType("Z");
        MCGuiKey("ctrl+s");
    });
    MCGuiWait("saved there", 20, [] {
        return MCGuiReadFile(gGitFolder + "/d.txt") == "Zl1\nl2\nl3\nl4\nl5\nl6\nl7\nl8\nl9\nl10\nX11\nl12\n";
    });
    Shell("merge theirs (conflicts in e.txt)", "cd '" + rp(MCGuiScratch()) + "/remote-git' && " + G() + " merge theirs >/dev/null 2>&1; " + G() +
                                                   " ls-files -u | grep -q e.txt");
    MCGuiStep("Review Changes again", [] { gitPanel()->reviewChanges(); });
    MCGuiWait("the page lists e.txt with Keep choices", 30, [] {
        ChangeReviewPage* p = reviewPage();
        if (!p || !p->loaded() || p->pageText().find("e.txt") == std::string::npos) return false;
        for (size_t r = 0; r < p->rowCount(); r++)
            for (const std::string& b : p->buttonsOfRow(r))
                if (b == "Keep Incoming") return true;
        return false;
    });
    MCGuiStep("Keep Incoming on the first conflict", [] {
        ChangeReviewPage* p = reviewPage();
        GCHECK(p != nullptr);
        if (!p) return;
        for (size_t r = 0; r < p->rowCount(); r++)
            for (const std::string& b : p->buttonsOfRow(r))
                if (b == "Keep Incoming") {
                    GCHECK(p->press("Keep Incoming", r));
                    return;
                }
        GCHECK(false);
    });
    MCGuiWait("e.txt there has their side for the first block and still marks the second", 20, [] {
        const std::string e = MCGuiReadFile(gGitFolder + "/e.txt");
        ChangeReviewPage* p = reviewPage();
        return e.find("T1\n") == 0 && e.find("M1") == std::string::npos && e.find("<<<<<<<") != std::string::npos &&
               e.find("M9") != std::string::npos && p && p->messageText().find("left in e.txt") != std::string::npos;
    });
    MCGuiStep("no refusal said", [] {
        ChangeReviewPage* p = reviewPage();
        GCHECK(p && p->messageText().find("over SSH yet") == std::string::npos);
    });
    MCGuiStep("its window closes", [] {
        GCHECK(alertText().empty());
        MCGuiSetKeyWindow(nullptr);
        gtk_window_close(RepoWindow().window);
    });
    MCGuiWait("gone, the first window shows again", 30, [] {
        return MCGuiAppWindows().size() == gWindowsBefore && RepoWindow().window == nullptr &&
               remoteWindow().rootDir == gFolder;
    });
    // A window with no live host: the runner answers in the words of a lost
    // connection (a host without flag 256 says gitTooOldText the same way,
    // which no stand-in can be made to say), and sends nothing.
    MCGuiStep("a runner whose window has no host answers that the connection is lost", [] {
        gLostAnswered = false;
        auto ws = std::make_shared<RemoteWorkspace>("/nowhere");
        GitRunnerPtr runner = hostGitRunner(ws);
        std::thread([runner, ws] {
            GitResult r = (*runner)("/nowhere", {"status"}, 5, nullptr);
            GitResult remote = (*runner)("/nowhere", {"push"}, 5, nullptr);
            gLostResult = r;
            gLostText = remote.err;
            gLostAnswered = true;
        }).detach();
    });
    MCGuiWait("both answered", 20, [] { return gLostAnswered.load(); });
    MCGuiStep("the lost connection's words, and Push's", [] {
        GCHECK(gLostResult.status == -1);
        GCHECK(gLostResult.err.find("is lost") != std::string::npos);
        // Push goes to the host like the rest: with no host, the same words.
        GCHECK(gLostText.find("is lost") != std::string::npos);
    });
}

// ---- formatters over SSH (stage 9's third slice, Welcome flag 1024; the
// Mac's block of this suite): a window on a folder of its own there, whose
// format.shell names a scripted shfmt (one of the formatter table's
// programs) by its path. The stand-in's disk is this machine's, so what
// proves the host ran it is the variable the stand-in exports, which only
// the host's environment has, and where it ran.
std::string gFmtFolder, gFmtMark;

MCGuiAppWindow fmtWindow() {
    MCGuiAppWindow found;
    for (const MCGuiAppWindow& w : MCGuiAppWindows())
        if (w.editor && w.rootDir == gFmtFolder) found = w;
    return found;
}
std::string fmtText() {
    GtkTextBuffer* b = fmtWindow().editor->sourceBuffer();
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(b, &s, &e);
    char* raw = gtk_text_buffer_get_text(b, &s, &e, TRUE);
    std::string out = raw ? raw : "";
    g_free(raw);
    return out;
}
std::string fmtSettings(const std::string& more) {
    return "lsp.enabled = false\nformat.shell = " + rp(MCGuiScratch()) + "/fmt-bin/shfmt -i 2\n" + more;
}

void formatOverSsh() {
    MCGuiStep("formatters over SSH: a folder there, and a scripted formatter", [] {
        const std::string made = rp(MCGuiScratch()) + "/remote-fmt";
        g_mkdir_with_parents((made + "/scripts").c_str(), 0700);
        g_mkdir_with_parents((rp(MCGuiScratch()) + "/fmt-bin").c_str(), 0700);
        gFmtFolder = rp(made);
        MCGuiWriteFile(gFmtFolder + "/scripts/run.sh", "echo hello\n");
        const std::string fmt = rp(MCGuiScratch()) + "/fmt-bin/shfmt";
        gFmtMark = rp(MCGuiScratch()) + "/fmt-seen.txt";
        // It uppercases, and says where it ran, in whose environment, with what.
        MCGuiWriteFile(fmt, "#!/bin/sh\n{ pwd -P; echo \"standin=$SSH_STANDIN\"; printf '%s\\n' \"$@\"; } > '" +
                                gFmtMark + "'\ntr a-z A-Z\n");
        chmod(fmt.c_str(), 0755);
        MCGuiSetSettings(fmtSettings(""));
        gErrors.clear();
        gWindowsBefore = MCGuiAppWindows().size();
        // The folder's window first, then the file a folder down in it.
        MCGuiCommandLine({"ssh://standin" + gFmtFolder}, gFolder, &gErrors);
    });
    MCGuiWait("its window", 30, [] {
        return MCGuiAppWindows().size() == gWindowsBefore + 1 && fmtWindow().editor;
    });
    MCGuiStep("scripts/run.sh in it", [] {
        MCGuiCommandLine({"ssh://standin" + gFmtFolder + "/scripts/run.sh"}, gFolder, &gErrors);
    });
    MCGuiWait("run.sh shown, through its host", 30, [] {
        MCGuiAppWindow w = fmtWindow();
        return MCGuiAppWindows().size() == gWindowsBefore + 1 && w.editor &&
               w.editor->currentPath() == gFmtFolder + "/scripts/run.sh" && fmtText() == "echo hello\n";
    });
    MCGuiStep("its host formats (flag 1024); Format Document", [] {
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(fmtWindow().editor->textView());   // the typing below goes to the text
        GCHECK(gErrors.empty());
        GCHECK(alertText().empty());
        GCHECK(fmtWindow().format != nullptr);
        if (!fmtWindow().format) return;
        GCHECK(fmtWindow().editor->sessionLink()->runsFormatters());
        fmtWindow().format->formatDocument();
    });
    MCGuiWait("the document formatted, by the host", 20, [] {
        return !fmtWindow().format || fmtText() == "ECHO HELLO\n";
    });
    MCGuiStep("run there: in the file's folder, in the host's environment, as format.shell says", [] {
        const std::string seen = MCGuiReadFile(gFmtMark);
        MCGuiNote("the formatter saw: %s", seen.c_str());
        GCHECK_EQ_STR(seen, gFmtFolder + "/scripts\nstandin=yes\n-i\n2\n");
        // An edit of the tab's, unsaved: the file there is as it was.
        GCHECK_EQ_STR(MCGuiReadFile(gFmtFolder + "/scripts/run.sh"), "echo hello\n");
        // Format on save: Ctrl+S formats there, then the host saves.
        MCGuiSetSettings(fmtSettings("format.on-save = true\n"));
        MCGuiKey("ctrl+end");
        MCGuiType("echo bye\n");
        MCGuiKey("ctrl+s");
    });
    MCGuiWait("formatted on save, and saved there", 20, [] {
        return MCGuiReadFile(gFmtFolder + "/scripts/run.sh") == "ECHO HELLO\nECHO BYE\n";
    });
    MCGuiStep("a setting naming another program is refused there, nothing run", [] {
        GCHECK_EQ_STR(fmtText(), "ECHO HELLO\nECHO BYE\n");
        unlink(gFmtMark.c_str());
        MCGuiSetSettings("lsp.enabled = false\nformat.shell = tr a-z A-Z\n");
        MCGuiKey("ctrl+end");
        MCGuiType("echo more\n");
    });
    // The keys are X events GTK reads later: Format Document called in the
    // same step asked before them, and the refusal could come back with the
    // last Return still unread (FLAKY, "nothing ran, the text as typed").
    MCGuiWait("typed", 10, [] { return fmtText() == "ECHO HELLO\nECHO BYE\necho more\n"; });
    MCGuiStep("Format Document", [] { fmtWindow().format->formatDocument(); });
    MCGuiWait("the host's refusal, as a note", 20, [] {
        return !fmtWindow().format || fmtWindow().format->lastNote().find("does not run for a window") != std::string::npos;
    });
    MCGuiStep("nothing ran, the text as typed", [] {
        const std::string note = fmtWindow().format->lastNote();
        MCGuiNote("said: %s", note.c_str());
        GCHECK(note.rfind("format.shell runs tr, which the other machine does not run", 0) == 0);
        GCHECK(!g_file_test(gFmtMark.c_str(), G_FILE_TEST_EXISTS));
        GCHECK_EQ_STR(fmtText(), "ECHO HELLO\nECHO BYE\necho more\n");
        MCGuiSetSettings("lsp.enabled = false\n");
        MCGuiKey("ctrl+s");   // nothing formats: saved as typed
    });
    MCGuiWait("saved there, as typed", 20, [] {
        return MCGuiReadFile(gFmtFolder + "/scripts/run.sh") == "ECHO HELLO\nECHO BYE\necho more\n";
    });
    MCGuiStep("no format-on-save offer over SSH, and its window closes", [] {
        GCHECK(fmtWindow().formatOffer == nullptr || !MCGuiOnScreen(fmtWindow().formatOffer->widget()));
        MCGuiSetKeyWindow(nullptr);
        gtk_window_close(fmtWindow().window);
    });
    MCGuiWait("gone", 30, [] { return fmtWindow().window == nullptr; });
}

#ifdef MUTIBLE_ENABLE_PDF
// ---- the LaTeX preview over SSH (Welcome flag 8192, the typeset section of
// docs/notes/session-host.md): the host typesets a .tex file of its own with
// its tectonic, a stand-in script here (the real one is never run). The
// stand-in's disk is this machine's, so what it saw is what the host's disk
// held: the sibling's text, the folder's listing, its working folder.
std::string gTexFolder, gTexStub, gChapterText;
std::string gTexData, gTexArchive, gTexArchiveBytes, gTexOldXdg;
int gTexRunsBefore = 0;

MCGuiAppWindow texWindow() {
    MCGuiAppWindow found;
    for (const MCGuiAppWindow& w : MCGuiAppWindows())
        if (w.editor && w.rootDir == gTexFolder) found = w;
    return found;
}
LatexPreview* texPreview() { return texWindow().editor ? texWindow().editor->latex() : nullptr; }
int texRuns() { return (int)MCGuiReadFile(gTexStub + "/runs.txt").size(); }   // one byte a run
bool texShowing(int pages) {
    LatexPreview* l = texPreview();
    return l && !l->busy() && l->pdfView()->pageCount() == pages &&
           l->status().find("pages") != std::string::npos;
}
// The hidden siblings and the host's work folders now on disk.
std::vector<std::string> texSiblings() {
    std::vector<std::string> out;
    GDir* d = g_dir_open(gTexFolder.c_str(), 0, nullptr);
    while (d) {
        const char* n = g_dir_read_name(d);
        if (!n) break;
        const std::string name = n;
        if (name.find(".mutible.tex") != std::string::npos) out.push_back(name);
    }
    if (d) g_dir_close(d);
    return out;
}
std::vector<std::string> texWorkFolders() {
    std::vector<std::string> out;
    const std::string base = Shared::typesetBaseFolder();
    GDir* d = base.empty() ? nullptr : g_dir_open(base.c_str(), 0, nullptr);
    while (d) {
        const char* n = g_dir_read_name(d);
        if (!n) break;
        out.push_back(n);
    }
    if (d) g_dir_close(d);
    return out;
}
bool texPointOf(const std::string& word, double* x, double* y) {
    PopplerPage* pp = poppler_document_get_page(texPreview()->pdfView()->document(), 0);
    if (!pp) return false;
    const PageText text = pageTextOf(pp);
    g_object_unref(pp);
    for (const auto& w : text.words()) {
        if (text.slice(w.first, w.second) != word) continue;
        const PageBox& b = text.box(w.first + (w.second - w.first) / 2);
        *x = (b.x1 + b.x2) / 2;
        *y = (b.y1 + b.y2) / 2;
        return true;
    }
    return false;
}
std::string texBufferText() {
    GtkTextBuffer* b = texWindow().editor->buffer();
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(b, &s, &e);
    char* raw = gtk_text_buffer_get_text(b, &s, &e, TRUE);
    std::string out = raw ? raw : "";
    g_free(raw);
    return out;
}
std::string texFixture(const std::string& name) {
    return MCGuiReadFile(MCGuiBuildDir() + "/../../tests/latex/fixtures/" + name);
}

void latexOverSsh() {
    MCGuiStep("LaTeX over SSH: a folder there, a stand-in tectonic, its window on main.tex", [] {
        const std::string scratch = rp(MCGuiScratch());
        gTexFolder = scratch + "/remote-tex";
        gTexStub = scratch + "/tex-stub";
        g_mkdir_with_parents(gTexFolder.c_str(), 0700);
        g_mkdir_with_parents(gTexStub.c_str(), 0700);
        gTexFolder = rp(gTexFolder);
        gTexStub = rp(gTexStub);
        for (const char* n : {"main.tex", "chapter.tex", "appendix.tex"}) MCGuiWriteFile(gTexFolder + "/" + n, texFixture(n));
        gChapterText = texFixture("chapter.tex");
        MCGuiWriteFile(gTexStub + "/main.pdf", texFixture("main.pdf"));
        MCGuiWriteFile(gTexStub + "/main.synctex", texFixture("main.synctex"));
        MCGuiWriteFile(gTexStub + "/fail.out",
            "error: @SIB@:3: Undefined control sequence\n"
            "error: something bad happened inside XeTeX; its output follows:\n\n"
            "! Undefined control sequence.\nl.3 \\foo\n"
            "error: the XeTeX engine had an unrecoverable error\n");
        // What it saw of the host's disk is recorded, then it answers as the
        // fixtures say. A file "slow" makes it wait (a run to be stopped).
        MCGuiWriteFile(gTexStub + "/tectonic",
            "#!/bin/sh\n"
            "args=\"$*\"\n"
            "while [ $# -gt 1 ]; do case \"$1\" in --outdir) out=$2; shift;; esac; shift; done\n"
            "file=$1; case $file in /*) ;; *) file=$PWD/$file;; esac\n"
            "sib=$(basename \"$file\"); stem=${sib%.tex}\n"
            "d=$(dirname \"$0\")\n"
            "printf x >> \"$d/runs.txt\"; n=$(wc -c < \"$d/runs.txt\")\n"
            "cp \"$file\" \"$d/seen-$n.txt\"\n"
            "ls -a \"$(dirname \"$file\")\" > \"$d/ls-$n.txt\"\n"
            "pwd > \"$d/cwd-$n.txt\"\n"
            "echo \"$args\" > \"$d/args-$n.txt\"\n"
            "echo $$ > \"$d/pid.txt\"\n"
            "echo \"$out\" > \"$d/out-$n.txt\"\n"
            "[ -e \"$d/slow\" ] && sleep 30\n"
            "if grep -q FAILME \"$file\"; then sed \"s/@SIB@/$sib/g\" \"$d/fail.out\"; exit 1; fi\n"
            "cp \"$d/main.pdf\" \"$out/$stem.pdf\"\n"
            "sed -e \"s|@DIR@/.main.mutible.tex|$file|\" -e \"s|@DIR@|$(dirname \"$file\")|\" "
            "\"$d/main.synctex\" | gzip -c > \"$out/$stem.synctex.gz\"\n");
        chmod((gTexStub + "/tectonic").c_str(), 0755);
        MCGuiSetSettings("lsp.enabled = false\n");
        // A host of its own for this folder starts with this in its environment.
        EnvLock::envSet("MUTIBLE_TECTONIC", (gTexStub + "/tectonic").c_str(), TRUE);
        gErrors.clear();
        gWindowsBefore = MCGuiAppWindows().size();
        MCGuiCommandLine({"ssh://standin" + gTexFolder}, gFolder, &gErrors);
    });
    MCGuiWait("its window", 30, [] {
        return MCGuiAppWindows().size() == gWindowsBefore + 1 && texWindow().editor;
    });
    MCGuiStep("main.tex in it", [] {
        GCHECK(texWindow().editor->sessionLink()->hostTypesets());
        gHostB = standInPid();
        MCGuiCommandLine({"ssh://standin" + gTexFolder + "/main.tex"}, gFolder, &gErrors);
    });
    MCGuiWait("main.tex shown with its preview typeset by the host", 40, [] {
        return texWindow().editor && texWindow().editor->currentPath() == gTexFolder + "/main.tex" &&
               texShowing(2);
    });
    MCGuiStep("the host ran its tectonic on a sibling beside the file, in the file's folder, as the apps run it", [] {
        GCHECK(texWindow().editor->active()->showsPreview());
        GCHECK_EQ_STR(std::to_string(texRuns()), "1");
        GCHECK_EQ_STR(MCGuiReadFile(gTexStub + "/seen-1.txt"), texFixture("main.tex"));
        const std::string ls = MCGuiReadFile(gTexStub + "/ls-1.txt");
        MCGuiNote("the folder during the run: %s", ls.c_str());
        GCHECK(ls.find(".main.tex.") != std::string::npos && ls.find(".mutible.tex") != std::string::npos);
        GCHECK_EQ_STR(MCGuiReadFile(gTexStub + "/cwd-1.txt"), gTexFolder + "\n");
        const std::string args = MCGuiReadFile(gTexStub + "/args-1.txt");
        GCHECK(args.find("--untrusted --synctex --keep-logs --chatter minimal --color never --outdir ") == 0);
        // Not this machine's work folder: the host's, under its TMPDIR.
        GCHECK(MCGuiReadFile(gTexStub + "/out-1.txt").find("mutible-host-latex-") != std::string::npos);
        // Nothing stays on the host after the run.
        GCHECK(texSiblings().empty());
        for (const std::string& f : texWorkFolders()) {
            GDir* d = g_dir_open((Shared::typesetBaseFolder() + "/" + f).c_str(), 0, nullptr);
            GCHECK(!d || !g_dir_read_name(d));
            if (d) g_dir_close(d);
        }
        // Its SyncTeX names the host's sibling, which is this tab's text.
        GCHECK(texPreview()->readsFile(gTexFolder + "/main.tex"));
        GCHECK(texPreview()->readsFile(gTexFolder + "/chapter.tex"));
        GCHECK(!texPreview()->readsFile(gTexFolder + "/other.tex"));
        std::vector<std::string> in = texPreview()->inputFiles();
        GCHECK_EQ_STR(std::to_string(in.size()), "2");
        bool chapter = false, appendix = false;
        for (const std::string& f : in) {
            chapter |= f == gTexFolder + "/chapter.tex";
            appendix |= f == gTexFolder + "/appendix.tex";
        }
        GCHECK(chapter && appendix);
    });

    // ---- SyncTeX both ways
    MCGuiStep("forward search: main.tex line 3, then the chapter's line 5", [] {
        texPreview()->forwardSearch(gTexFolder + "/main.tex", 3);
    });
    MCGuiWait("line 3 lit", 20, [] { return texPreview()->forwardFoundLine() == 3 && !texPreview()->pdfView()->highlights().empty(); });
    MCGuiStep("page 1 near the top; no new run; now the chapter's line 5", [] {
        GCHECK_EQ_STR(std::to_string(texPreview()->pdfView()->highlights()[0].page), "0");
        GCHECK_EQ_STR(std::to_string(texRuns()), "1");
        texPreview()->forwardSearch(gTexFolder + "/chapter.tex", 5);
    });
    MCGuiWait("the chapter's line lit", 20, [] { return texPreview()->forwardFoundLine() == 5; });
    MCGuiStep("a double-click on the chapter's lemur edits the chapter, read through the host", [] {
        GCHECK(texWindow().editor->documentFor(gTexFolder + "/chapter.tex") == nullptr);
        double x = 0, y = 0;
        GCHECK(texPointOf("lemur", &x, &y));
        texPreview()->doubleClick(0, x, y);
        GCHECK(texPreview()->editing());
        const std::string span = texPreview()->editText();
        MCGuiNote("the span: %s; the box: %s", span.c_str(), texPreview()->editTitle().c_str());
        GCHECK(span.find("lemur in the snow") != std::string::npos);
        GCHECK(gChapterText.find(span) != std::string::npos);
        GCHECK_EQ_STR(texPreview()->editTitle(), "Editing text in chapter.tex");
        texPreview()->cancelEdit();
    });
    MCGuiStep("a click on the document's own walrus edits main.tex itself", [] {
        double x = 0, y = 0;
        GCHECK(texPointOf("walrus", &x, &y));
        texPreview()->doubleClick(0, x, y);
        GCHECK(texPreview()->editing());
        GCHECK_EQ_STR(texPreview()->editTitle(), "Editing text");
        texPreview()->cancelEdit();
    });

    // ---- typing typesets the new text
    MCGuiStep("typing in main.tex", [] {
        gtk_text_buffer_insert_at_cursor(texWindow().editor->buffer(), "% typed over ssh\n", -1);
    });
    MCGuiWait("the host typeset it again", 40, [] { return texRuns() >= 2 && texShowing(2); });
    MCGuiStep("the new text was on the host's disk beside the file, and is gone", [] {
        const std::string seen = MCGuiReadFile(gTexStub + "/seen-2.txt");
        GCHECK(seen.find("% typed over ssh") != std::string::npos);
        GCHECK_EQ_STR(seen, texBufferText());
        // The file itself is as it was: nothing was saved.
        GCHECK_EQ_STR(MCGuiReadFile(gTexFolder + "/main.tex"), texFixture("main.tex"));
        GCHECK(texSiblings().empty());
    });

    // ---- a run that fails: tectonic's log, the problem on its line
    MCGuiStep("a failing document", [] {
        MCGuiWriteFile(gTexStub + "/fail", "x");
        gtk_text_buffer_insert_at_cursor(texWindow().editor->buffer(), "\\foo FAILME\n", -1);
    });
    MCGuiWait("the preview shows the log, with the problem listed", 40, [] {
        LatexPreview* l = texPreview();
        return l && !l->busy() && l->showingLog() && !l->problems().empty();
    });
    MCGuiStep("the log and one error, in the document", [] {
        const std::string log = texPreview()->logText();
        MCGuiNote("log: %s", log.c_str());
        GCHECK(log.find("Undefined control sequence") != std::string::npos);
        GCHECK(texPreview()->problems()[0].line == 3);
        GCHECK(texSiblings().empty());
    });
    MCGuiStep("the text mended", [] {
        GtkTextBuffer* b = texWindow().editor->buffer();
        GtkTextIter s, e;
        gtk_text_buffer_get_iter_at_line(b, &s, 1);
        gtk_text_buffer_get_iter_at_line(b, &e, 2);
        gtk_text_buffer_delete(b, &s, &e);
        GtkTextIter a, z;
        gtk_text_buffer_get_bounds(b, &a, &z);
        char* all = gtk_text_buffer_get_text(b, &a, &z, TRUE);
        std::string t = all;
        g_free(all);
        const size_t at = t.find("\\foo FAILME\n");
        GtkTextIter x, y;
        gtk_text_buffer_get_iter_at_offset(b, &x, (int)at);
        gtk_text_buffer_get_iter_at_offset(b, &y, (int)(at + std::string("\\foo FAILME\n").size()));
        gtk_text_buffer_delete(b, &x, &y);
    });
    MCGuiWait("typeset again", 40, [] { return texShowing(2); });

    // ---- the preview closed while a run is going: the host stops it
    MCGuiStep("a slow run, then the preview is switched off", [] {
        MCGuiWriteFile(gTexStub + "/slow", "x");
        gtk_text_buffer_insert_at_cursor(texWindow().editor->buffer(), "% slow\n", -1);
    });
    MCGuiWait("the slow run is on the host, its sibling beside the file", 40, [] {
        LatexPreview* l = texPreview();
        return l && l->busy() && !texSiblings().empty() && MCGuiReadFile(gTexStub + "/pid.txt").size() > 1;
    });
    MCGuiStep("toggle the preview off", [] {
        gSent = 0;
        texWindow().editor->togglePreview();
    });
    MCGuiWait("the host stopped the run, and took the sibling away", 20, [] {
        return texSiblings().empty() && !texPreview()->busy() &&
               gone(std::atoi(MCGuiReadFile(gTexStub + "/pid.txt").c_str()));
    });
    MCGuiStep("the preview on again: it typesets the text as it is", [] {
        unlink((gTexStub + "/slow").c_str());
        const int before = texRuns();
        gSent = before;
        texWindow().editor->togglePreview();
    });
    MCGuiWait("shown again", 40, [] { return texRuns() > (int)gSent && texShowing(2); });

    // ---- the link lost: the words, and Reconnect typesets again
    MCGuiStep("the connection drops, ssh refused for a while", [] {
        GCHECK(!texWindow().editor->sessionLink()->lost());
        MCGuiWriteFile(gBlock, "x");
        gSent = texRuns();
        if (gHostB > 0) kill(-gHostB, SIGKILL);
    });
    MCGuiWait("the window is reconnecting", 20, [] {
        return texWindow().editor && texWindow().editor->sessionLink()->lost();
    });
    MCGuiStep("typing while away asks the host nothing, and says so", [] {
        gtk_text_buffer_insert_at_cursor(texWindow().editor->buffer(), "% while away\n", -1);
    });
    MCGuiWait("the preview says the connection is lost", 20, [] {
        LatexPreview* l = texPreview();
        return l && l->showingLog() && l->logText() == Shared::typesetLostText("standin");
    });
    MCGuiStep("ssh works again", [] {
        GCHECK_EQ_STR(std::to_string(texRuns()), std::to_string((int)gSent));
        unlink(gBlock.c_str());
    });
    MCGuiWait("connected again, the preview typeset on the host, with what was typed away", 60, [] {
        return texWindow().editor && !texWindow().editor->sessionLink()->lost() && texRuns() > (int)gSent &&
               texShowing(2);
    });
    MCGuiStep("the text typeset has the line typed while away", [] {
        const std::string seen = MCGuiReadFile(gTexStub + "/seen-" + std::to_string(texRuns()) + ".txt");
        GCHECK(seen.find("% while away") != std::string::npos);
        GCHECK(texSiblings().empty());
    });

    // ---- the tab closed while a run is going: no sibling, no folder
    MCGuiStep("a slow run again, then the tab closes", [] {
        MCGuiWriteFile(gTexStub + "/slow", "x");
        MCGuiWriteFile(gTexStub + "/pid.txt", "");
        gtk_text_buffer_insert_at_cursor(texWindow().editor->buffer(), "% closing\n", -1);
    });
    MCGuiWait("the run is on the host", 40, [] {
        return !texSiblings().empty() && MCGuiReadFile(gTexStub + "/pid.txt").size() > 1;
    });
    MCGuiStep("close the tab", [] {
        Editor* e = texWindow().editor;
        e->closeTab(e->active());
    });
    MCGuiWait("the host's tectonic is gone with its sibling and work folder", 30, [] {
        return texSiblings().empty() && gone(std::atoi(MCGuiReadFile(gTexStub + "/pid.txt").c_str())) &&
               texWorkFolders().empty();
    });
    MCGuiStep("the window closes; the host ends with it", [] {
        unlink((gTexStub + "/slow").c_str());
        MCGuiSetKeyWindow(nullptr);
        gtk_window_close(texWindow().window);
    });
    MCGuiWait("gone", 30, [] { return texWindow().window == nullptr; });

    // ---- no tectonic on the host: the words, naming the host, the offer to
    // download it there, the download (a stand-in archive, held to its own
    // hash) run by the host in this world's XDG data folder, then the typeset
    MCGuiStep("a host with no tectonic, an archive to download: its window on main.tex", [] {
        EnvLock::envUnset("MUTIBLE_TECTONIC");
        // A folder of its own: the host of the first still has its tectonic.
        const std::string none = rp(MCGuiScratch()) + "/remote-tex-none";
        g_mkdir_with_parents(none.c_str(), 0700);
        gTexFolder = rp(none);
        MCGuiWriteFile(gTexFolder + "/main.tex", texFixture("main.tex"));
        // The stand-in tectonic of the first window, packed as the release is
        // (a tar.gz holding `tectonic`); it records its runs where the first
        // did. The managed folder is the scratch world's, never the owner's.
        const std::string dataHome = rp(MCGuiScratch()) + "/tex-data";
        gTexData = dataHome;
        std::string script = MCGuiReadFile(gTexStub + "/tectonic");
        const std::string was = "d=$(dirname \"$0\")";
        const size_t at = script.find(was);
        GCHECK(at != std::string::npos);
        if (at != std::string::npos) script.replace(at, was.size(), "d='" + gTexStub + "'");
        const std::string pack = rp(MCGuiScratch()) + "/tex-pack";
        g_mkdir_with_parents(pack.c_str(), 0700);
        MCGuiWriteFile(pack + "/tectonic", script);
        chmod((pack + "/tectonic").c_str(), 0755);
        gTexArchive = rp(MCGuiScratch()) + "/tectonic-stand-in.tar.gz";
        const std::string cmd = "tar -czf '" + gTexArchive + "' -C '" + pack + "' tectonic";
        GCHECK(std::system(cmd.c_str()) == 0);
        const std::string bytes = MCGuiReadFile(gTexArchive);
        char* sum = g_compute_checksum_for_data(G_CHECKSUM_SHA256, reinterpret_cast<const guchar*>(bytes.data()),
                                                bytes.size());
        // The host's environment is this process's at its start.
        gTexOldXdg = g_getenv("XDG_DATA_HOME") ? g_getenv("XDG_DATA_HOME") : "";
        EnvLock::envSet("XDG_DATA_HOME", dataHome.c_str(), TRUE);
        EnvLock::envSet("MUTIBLE_TECTONIC_DOWNLOAD", ("file://" + gTexArchive).c_str(), TRUE);
        EnvLock::envSet("MUTIBLE_TECTONIC_DOWNLOAD_SHA256", sum, TRUE);
        g_free(sum);
        gTexRunsBefore = texRuns();
        // The first press finds no archive: the host's reason is shown.
        gTexArchiveBytes = bytes;
        std::remove(gTexArchive.c_str());
        gErrors.clear();
        gWindowsBefore = MCGuiAppWindows().size();
        MCGuiCommandLine({"ssh://standin" + gTexFolder + "/main.tex"}, gFolder, &gErrors);
    });
    MCGuiWait("the preview's words", 40, [] {
        LatexPreview* l = texPreview();
        return l && !l->busy() && l->showingLog() && !l->logText().empty();
    });
    MCGuiStep("it names the host and where it looked, and offers the download there", [] {
        const std::string text = texPreview()->logText();
        MCGuiNote("said: %s", text.c_str());
        // The host names itself (here, this machine), and where it looked.
        char me[256] = {0};
        gethostname(me, sizeof me - 1);
        GCHECK(text.find(std::string("tectonic is not installed on ") + me + ". Looked for it in ") != std::string::npos);
        GCHECK(text.find("PATH and the usual folders") != std::string::npos);
        GCHECK(text.find("download the official build (tectonic 0.17.0)") != std::string::npos);
        GCHECK(text.find("onto standin, into " + gTexData + "/mutible/bin") != std::string::npos);
        GCHECK_EQ_STR(texPreview()->status(), "tectonic was not found on standin");
        GCHECK_EQ_STR(texPreview()->buttonLabel(), "Download tectonic on standin…");
        GCHECK(texPreview()->buttonSensitive());
        GCHECK(texSiblings().empty());
        texPreview()->pressButton();   // the consent; the archive is not there
    });
    MCGuiWait("the host's reason", 40, [] {
        LatexPreview* l = texPreview();
        return l && !l->busy() && l->logText().find("Could not install tectonic on standin.") == 0;
    });
    MCGuiStep("the reason is the host's, the offer stays, nothing was installed", [] {
        const std::string text = texPreview()->logText();
        GCHECK(text.find("The download could not be read.") != std::string::npos);
        GCHECK_EQ_STR(texPreview()->buttonLabel(), "Download tectonic on standin…");
        GCHECK(texPreview()->buttonSensitive());
        GCHECK(!g_file_test((gTexData + "/mutible/bin/tectonic").c_str(), G_FILE_TEST_EXISTS));
        MCGuiWriteFile(gTexArchive, gTexArchiveBytes);   // the archive is there now
        texPreview()->pressButton();
        GCHECK(!texPreview()->buttonSensitive());   // while it runs: the page says so
        GCHECK(texPreview()->logText().find("Downloading tectonic on standin") == 0);
    });
    MCGuiWait("installed by the host, and the preview typeset with it", 60, [] {
        LatexPreview* l = texPreview();
        return l && !l->busy() && l->pdfView() && l->pdfView()->pageCount() == 2 && texRuns() > gTexRunsBefore;
    });
    MCGuiStep("tectonic is in the managed folder, runnable, with nothing else left; no sibling remains", [] {
        const std::string bin = gTexData + "/mutible/bin";
        struct stat st;
        GCHECK(stat((bin + "/tectonic").c_str(), &st) == 0 && (st.st_mode & 07777) == 0755);
        GDir* d = g_dir_open(bin.c_str(), 0, nullptr);
        std::vector<std::string> names;
        while (d) {
            const char* n = g_dir_read_name(d);
            if (!n) break;
            names.push_back(n);
        }
        if (d) g_dir_close(d);
        GCHECK(names.size() == 1 && names[0] == "tectonic");
        GCHECK(texSiblings().empty());
        MCGuiSetKeyWindow(nullptr);
        gtk_window_close(texWindow().window);
        EnvLock::envUnset("MUTIBLE_TECTONIC_DOWNLOAD");
        EnvLock::envUnset("MUTIBLE_TECTONIC_DOWNLOAD_SHA256");
        if (gTexOldXdg.empty()) EnvLock::envUnset("XDG_DATA_HOME");
        else EnvLock::envSet("XDG_DATA_HOME", gTexOldXdg.c_str(), TRUE);
    });
    MCGuiWait("gone", 30, [] { return texWindow().window == nullptr; });
}
#endif

// ---- language servers over SSH (stage 9, Welcome flag 512; the Mac's
// block of this suite): a window on a folder of its own there, whose servers
// its host starts there (SessionLsp.h): lsp.fakelang is the scripted server
// (build/fakelsp, .fk files), lsp.rust another that stands in for
// rust-analyzer. The stand-in's folder is this machine's, so a server
// started by this window would pass every check with the routing broken:
// what proves the host ran it is its parent (not this app), no server of
// this app's own (LspRunningServerCount), the URIs it was sent (the
// remote's paths, no parent process), and the answers kept per host and
// folder (FolderConsent's ssh:// key, never this machine's path).
std::string gLspFolder, gLspUtilUri, gLspOtherUri;
int gLspServer = 0, gRustServer = 0;
size_t gLspTabs = 0;

MCGuiAppWindow lspWindow() {
    MCGuiAppWindow found;
    for (const MCGuiAppWindow& w : MCGuiAppWindows())
        if (w.editor && w.rootDir == gLspFolder) found = w;
    return found;
}

LspSession* lspS() { return lspWindow().lsp; }

std::string lspConsentKey() { return "ssh://standin" + gLspFolder; }

int parentOf(int pid) {
    std::string stat = readFile("/proc/" + std::to_string(pid) + "/stat");
    const size_t close = stat.rfind(')');
    if (pid <= 0 || close == std::string::npos) return 0;
    int ppid = 0;
    return sscanf(stat.c_str() + close + 2, "%*c %d", &ppid) == 1 ? ppid : 0;
}

// What the client sent a scripted server, one JSON object a line, by method.
std::vector<Json> lspReceived(const std::string& name, const std::string& method) {
    std::vector<Json> out;
    const std::string text = readFile(MCGuiFakeLspDir() + "/" + name + ".log");
    size_t at = 0;
    while (at < text.size()) {
        size_t end = text.find('\n', at);
        if (end == std::string::npos) end = text.size();
        Json m;
        if (Json::parse(text.substr(at, end - at), m) && m["method"].asString() == method) out.push_back(m);
        at = end + 1;
    }
    return out;
}

std::string lspBufferText() {
    GtkTextBuffer* b = lspWindow().editor->sourceBuffer();
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(b, &s, &e);
    char* raw = gtk_text_buffer_get_text(b, &s, &e, TRUE);
    std::string out = raw ? raw : "";
    g_free(raw);
    return out;
}

// The caret `after` the first `word` of the file on show.
void lspCaretAfter(const std::string& word) {
    GtkTextBuffer* b = lspWindow().editor->sourceBuffer();
    const std::string text = lspBufferText();
    const size_t at = text.find(word);
    if (at == std::string::npos) return;
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_offset(b, &it, (int)g_utf8_strlen(text.c_str(), (gssize)(at + word.size())));
    gtk_text_buffer_place_cursor(b, &it);
}

bool lspBarAsks() {
    ConsentBar* bar = lspWindow().consentBar;
    return bar && bar->asking() == "rust" && MCGuiOnScreen(bar->allowButton());
}

void lspOverSsh() {
    MCGuiStep("language servers over SSH: a folder there, and scripted servers", [] {
        const std::string made = rp(MCGuiScratch()) + "/remote-lsp";
        g_mkdir_with_parents((made + "/src").c_str(), 0700);
        gLspFolder = rp(made);
        MCGuiWriteFile(gLspFolder + "/main.fk", "use util\nfn main() {\n    return hel;\n}\n");
        MCGuiWriteFile(gLspFolder + "/util.fk", "fn helper() {}\n");
        MCGuiWriteFile(gLspFolder + "/other.fk", "fn helper() {}\ncall helper\n");   // no tab ever holds it before the rename
        gLspOtherUri = "file://" + gLspFolder + "/other.fk";
        MCGuiWriteFile(gLspFolder + "/src/main.rs", "fn main() {}\n");
        gLspUtilUri = "file://" + gLspFolder + "/util.fk";
        const std::string script =
            "{\"name\": \"fakelsp\", \"rules\": ["
            // Its watchers, registered once the handshake is done.
            "{\"method\": \"initialized\", \"request\": [{\"method\": \"client/registerCapability\", \"params\": "
            "{\"registrations\": [{\"id\": \"w1\", \"method\": \"workspace/didChangeWatchedFiles\", "
            "\"registerOptions\": {\"watchers\": [{\"globPattern\": \"**/*.fk\"}]}}]}}]},"
            "{\"method\": \"textDocument/didOpen\", \"when\": {\"uriEndsWith\": \"main.fk\"}, \"notify\": ["
            "{\"method\": \"textDocument/publishDiagnostics\", \"params\": {\"uri\": \"${uri}\", "
            "\"version\": \"${version}\", \"diagnostics\": [{\"range\": {\"start\": {\"line\": 2, "
            "\"character\": 11}, \"end\": {\"line\": 2, \"character\": 14}}, \"severity\": 1, "
            "\"source\": \"fake\", \"message\": \"hel is not defined\"}]}}]},"
            "{\"method\": \"textDocument/completion\", \"result\": {\"isIncomplete\": false, \"items\": ["
            "{\"label\": \"helper\", \"kind\": 3}, {\"label\": \"other\", \"kind\": 3}]}},"
            "{\"method\": \"textDocument/definition\", \"result\": [{\"uri\": \"" + gLspUtilUri +
            "\", \"range\": {\"start\": {\"line\": 0, \"character\": 3}, \"end\": {\"line\": 0, "
            "\"character\": 9}}}]},"
            // A rename touching util.fk (a tab) and other.fk (none).
            "{\"method\": \"textDocument/rename\", \"result\": {\"changes\": {\"" + gLspUtilUri +
            "\": [{\"range\": {\"start\": {\"line\": 0, \"character\": 3}, \"end\": {\"line\": 0, "
            "\"character\": 9}}, \"newText\": \"assist\"}], \"" + gLspOtherUri +
            "\": [{\"range\": {\"start\": {\"line\": 1, \"character\": 5}, \"end\": {\"line\": 1, "
            "\"character\": 11}}, \"newText\": \"assist\"}]}}}]}";
        const std::string cmd = MCGuiFakeLsp("remote", script);
        // Asks for its settings once initialized, as rust-analyzer does.
        const std::string rust = MCGuiFakeLsp(
            "remote-rust", "{\"name\": \"rust-analyzer\", \"rules\": [{\"method\": \"initialized\", "
                           "\"request\": [{\"method\": \"workspace/configuration\", \"params\": "
                           "{\"items\": [{\"section\": \"rust-analyzer\"}]}}]}]}");
        MCGuiFakeLspClearLog("remote");
        MCGuiFakeLspClearLog("remote-rust");
        FolderConsent::forget(lspConsentKey());
        MCGuiSetSettings("lsp.enabled = true\nlsp.fakelang = " + cmd + "\nlsp.fakelang.extensions = fk\n" +
                         "lsp.rust = " + rust + "\n");
        gErrors.clear();
        gWindowsBefore = MCGuiAppWindows().size();
        MCGuiCommandLine({"ssh://standin" + gLspFolder + "/main.fk"}, gFolder, &gErrors);
    });
    MCGuiWait("its window, with main.fk", 30, [] {
        MCGuiAppWindow w = lspWindow();
        return MCGuiAppWindows().size() == gWindowsBefore + 1 && w.editor && w.editor->currentPath() == gLspFolder + "/main.fk";
    });
    MCGuiStep("its host runs servers (flag 512), and the session has the host", [] {
        MCGuiSetKeyWindow(nullptr);
        GCHECK(gErrors.empty());
        GCHECK(alertText().empty());
        GCHECK(lspS() != nullptr);
        if (!lspS()) return;
        GCHECK(lspWindow().editor->sessionLink()->kind() == SessionLink::Link::Kind::Remote);
        GCHECK(lspWindow().editor->sessionLink()->runsServers());
        GCHECK(lspS()->isRemote());
        GCHECK_EQ_STR(lspS()->consentRoot(), lspConsentKey());
    });
    MCGuiWait("the host's server has main.fk", 30, [] {
        return !lspS() || MCGuiFakeLspReceived("remote", "textDocument/didOpen", "main.fk") > 0;
    });
    MCGuiStep("it was sent the remote's paths and no parent process; the host is its parent", [] {
        if (!lspS()) return;
        GCHECK(lspS()->remoteStarted() >= 1);
        const std::vector<Json> inits = lspReceived("remote", "initialize");
        GCHECK(inits.size() == 1);
        if (!inits.empty()) {
            GCHECK_EQ_STR(inits[0]["params"]["rootUri"].asString(), "file://" + gLspFolder);
            GCHECK(inits[0]["params"]["processId"].isNull());
        }
        const std::vector<Json> opens = lspReceived("remote", "textDocument/didOpen");
        GCHECK(!opens.empty());
        if (!opens.empty()) {
            GCHECK_EQ_STR(opens[0]["params"]["textDocument"]["uri"].asString(), "file://" + gLspFolder + "/main.fk");
            GCHECK_EQ_STR(opens[0]["params"]["textDocument"]["languageId"].asString(), "fakelang");
        }
        gLspServer = lspS()->serverPid("fakelang");
        MCGuiNote("the server's pid there: %d, its parent %d, this app %d", gLspServer, parentOf(gLspServer), (int)getpid());
        GCHECK(gLspServer > 0 && !gone(gLspServer));
        GCHECK(parentOf(gLspServer) > 1 && parentOf(gLspServer) != getpid());
        GCHECK(LspRunningServerCount() == 0);   // none of this app's own
        GCHECK(lspS()->watchedFolders().empty());   // no inotify of this machine's for it
    });
    MCGuiWait("its diagnostics on main.fk", 20, [] {
        if (!lspS()) return true;
        for (const LspProblem& p : lspS()->problemRows())
            if (!p.heading && p.message.find("hel is not defined") != std::string::npos) return true;
        return false;
    });
    MCGuiStep("the editor has the keyboard; the caret after hel", [] {
        if (!lspS()) return;
        lspWindow().editor->focusActiveDocument();
        lspCaretAfter("hel");
    });
    MCGuiWait("it has", 10, [] { return !lspS() || gtk_widget_has_focus(lspWindow().editor->textView()); });
    MCGuiStep("completion", [] {
        if (lspS()) lspS()->triggerCompletion();
    });
    MCGuiWait("the server's list, through the host", 15, [] {
        if (!lspS()) return true;
        const std::vector<std::string> labels = lspS()->completionLabels();
        return lspS()->completionVisible() && std::find(labels.begin(), labels.end(), "helper") != labels.end();
    });
    MCGuiStep("Return takes helper; Ctrl+S saves through the host", [] {
        if (!lspS()) return;
        GCHECK(lspS()->listKey(GDK_KEY_Return, (GdkModifierType)0));
        GCHECK(lspBufferText().find("    return helper;\n") != std::string::npos);
        MCGuiKey("ctrl+s");
    });
    MCGuiWait("saved there, and the server told after the host wrote it", 20, [] {
        return !lspS() ||
               (readFile(gLspFolder + "/main.fk").find("return helper;") != std::string::npos &&
                MCGuiFakeLspReceived("remote", "textDocument/didSave", "main.fk") > 0);
    });
    MCGuiStep("Go to Definition on helper", [] {
        if (!lspS()) return;
        lspCaretAfter("return helper");
        lspS()->goToDefinition();
    });
    MCGuiWait("it opens util.fk through the host", 20, [] {
        return !lspS() || lspWindow().editor->currentPath() == gLspFolder + "/util.fk";
    });
    MCGuiWait("util.fk read through the host is in the buffer", 20, [] { return !lspS() || lspBufferText() == "fn helper() {}\n"; });
    MCGuiStep("util.fk's text; a file made there", [] {
        if (!lspS()) return;
        GCHECK_EQ_STR(lspBufferText(), "fn helper() {}\n");
        // The host's disk notice reaches the server's watchers
        // (workspace/didChangeWatchedFiles), not inotify here.
        MCGuiWriteFile(gLspFolder + "/fresh.fk", "fn fresh() {}\n");
    });
    MCGuiWait("the server hears of fresh.fk from the host's watching", 30, [] {
        if (!lspS()) return true;
        const std::string uri = "file://" + gLspFolder + "/fresh.fk";
        for (const Json& m : lspReceived("remote", "workspace/didChangeWatchedFiles"))
            for (const Json& c : m["params"]["changes"].elements())
                if (c["uri"].asString() == uri && c["type"].asInt() == 1) return lspS()->remoteFileBatches() > 0;
        return false;
    });
    MCGuiStep("no watch of this machine's disk was made", [] {
        if (lspS()) GCHECK(lspS()->watchedFolders().empty());
    });

    // ---- a rename whose edit reaches a file no tab holds: read through the
    // host, a tab made for it with the edit in (nothing saved, as the Mac),
    // and a save of it written by the host.
    MCGuiStep("F2 on helper in util.fk, assist typed", [] {
        if (!lspS()) return;
        GCHECK(lspWindow().editor->documentFor(gLspFolder + "/other.fk") == nullptr);
        lspWindow().editor->focusActiveDocument();
        lspCaretAfter("help");
        MCGuiKey("F2");
    });
    MCGuiWait("the rename box", 10, [] { return !lspS() || (lspS()->renameBoxVisible() && lspS()->renameEntry()); });
    MCGuiStep("typed", [] { MCGuiType("assist\n"); });
    MCGuiWait("renamed", 20, [] { return !lspS() || lspS()->lastNote().rfind("Renamed", 0) == 0; });
    MCGuiStep("two files, other.fk's tab made with the host's text edited; nothing written yet", [] {
        if (!lspS()) return;
        GCHECK_EQ_STR(lspS()->lastNote(), "Renamed 2 occurrences in 2 files");
        Document* o = lspWindow().editor->documentFor(gLspFolder + "/other.fk");
        GCHECK(o != nullptr);
        if (o) {
            GCHECK_EQ_STR(o->text(), "fn helper() {}\ncall assist\n");
            GCHECK(o->dirty());
        }
        GCHECK_EQ_STR(lspBufferText(), "fn assist() {}\n");
        GCHECK_EQ_STR(readFile(gLspFolder + "/other.fk"), "fn helper() {}\ncall helper\n");
        GCHECK_EQ_STR(readFile(gLspFolder + "/util.fk"), "fn helper() {}\n");
        GCHECK(alertText().empty());
        lspWindow().editor->focusActiveDocument();
        MCGuiKey("ctrl+s");   // util.fk
    });
    MCGuiWait("util.fk written by the host", 20, [] {
        return !lspS() || readFile(gLspFolder + "/util.fk") == "fn assist() {}\n";
    });
    MCGuiStep("other.fk on show, saved", [] {
        if (!lspS()) return;
        lspWindow().editor->openFile(gLspFolder + "/other.fk");
        lspWindow().editor->focusActiveDocument();
        MCGuiKey("ctrl+s");
    });
    MCGuiWait("other.fk written by the host", 20, [] {
        return !lspS() || readFile(gLspFolder + "/other.fk") == "fn helper() {}\ncall assist\n";
    });

    // ---- a remote path is the host's: a link that exists only here is not
    // followed for the document's URI.
    MCGuiStep("a link here at a remote file's path, opened there", [] {
        if (!lspS()) return;
        GCHECK(symlink((gLspFolder + "/util.fk").c_str(), (gLspFolder + "/lnk.fk").c_str()) == 0);
        lspWindow().editor->openFile(gLspFolder + "/lnk.fk");
    });
    MCGuiWait("the server is sent the window's path, not this machine's resolution of it", 20, [] {
        return !lspS() || MCGuiFakeLspReceived("remote", "textDocument/didOpen", "lnk.fk") > 0;
    });
    MCGuiStep("no didOpen under the link's target for it", [] {
        if (!lspS()) return;
        int under = 0;
        for (const Json& m : lspReceived("remote", "textDocument/didOpen"))
            if (m["params"]["textDocument"]["uri"].asString() == "file://" + gLspFolder + "/lnk.fk") under++;
        GCHECK(under == 1);
        unlink((gLspFolder + "/lnk.fk").c_str());
    });

    // ---- the folder's answer, per host and folder: rust-analyzer would run
    // the folder's own code, so it starts restricted and the bar asks.
    MCGuiStep("a Rust file there", [] {
        if (!lspS()) return;
        lspWindow().editor->openFile(gLspFolder + "/src/main.rs");
    });
    MCGuiWait("rust's server is started through the host, with its settings answered", 30, [] {
        if (!lspS()) return true;
        for (const Json& m : lspReceived("remote-rust", ""))
            if (m["method"].isNull() && m["result"].isArray()) return true;
        return false;
    });
    MCGuiWait("the bar asks about build scripts", 15, [] { return !lspS() || lspBarAsks(); });
    MCGuiStep("restricted, every way it reads them; no answer yet, here or there", [] {
        if (!lspS()) return;
        const std::vector<Json> inits = lspReceived("remote-rust", "initialize");
        GCHECK(inits.size() == 1);
        if (!inits.empty()) {
            const Json& o = inits.back()["params"]["initializationOptions"];
            MCGuiNote("initializationOptions: %s", o.dump().c_str());
            GCHECK(o["cargo"]["buildScripts"]["enable"].isBool() && !o["cargo"]["buildScripts"]["enable"].asBool());
            GCHECK(o["procMacro"]["enable"].isBool() && !o["procMacro"]["enable"].asBool());
        }
        GCHECK(FolderConsent::answer(lspConsentKey()).empty());
        GCHECK(FolderConsent::answer(gLspFolder).empty());
        GCHECK_EQ_STR(lspS()->folderCodeAwaitingConsent(), "rust");
        GCHECK(lspWindow().consentBar->text().find("build scripts") != std::string::npos);
        MCGuiFakeLspClearLog("remote-rust");
        MCGuiClick(lspWindow().consentBar->allowButton());   // a real click
    });
    MCGuiWait("Allow: the answer is the host's and folder's, and the server started again by the host", 30, [] {
        return !lspS() || (FolderConsent::answer(lspConsentKey()) == "allow" &&
                           lspReceived("remote-rust", "initialize").size() == 1);
    });
    MCGuiStep("with its own defaults, no question; this machine's folder has no answer", [] {
        if (!lspS()) return;
        GCHECK(lspReceived("remote-rust", "initialize").back()["params"]["initializationOptions"].isNull());
        GCHECK(FolderConsent::answer(gLspFolder).empty());
        GCHECK(lspS()->folderCodeAwaitingConsent().empty());
        GCHECK(lspWindow().consentBar->asking().empty());
        gRustServer = lspS()->serverPid("rust");
        GCHECK(gRustServer > 0 && parentOf(gRustServer) != getpid());
        GCHECK(LspRunningServerCount() == 0);
        FolderConsent::forget(lspConsentKey());   // the checks leave no answer behind
    });

    MCGuiStep("its window closes", [] {
        GCHECK(alertText().empty());
        MCGuiSetKeyWindow(nullptr);
        if (lspWindow().window) gtk_window_close(lspWindow().window);
    });
    MCGuiWait("gone, the first window shows again", 30, [] {
        return MCGuiAppWindows().size() == gWindowsBefore && lspWindow().window == nullptr &&
               remoteWindow().rootDir == gFolder;
    });
    MCGuiWait("its servers ended with it, there", 20, [] {
        return (gLspServer <= 0 || gone(gLspServer)) && (gRustServer <= 0 || gone(gRustServer));
    });
    MCGuiStep("language servers off again; nothing of the suite's left", [] {
        if (gLspServer > 0 && !gone(gLspServer)) kill(gLspServer, SIGKILL);   // the suite's own, by its recorded pid
        if (gRustServer > 0 && !gone(gRustServer)) kill(gRustServer, SIGKILL);
        MCGuiSetSettings("lsp.enabled = false\n");
    });
}

}  // namespace

MC_GUI_SUITE(remote_ssh) {
    MCGuiStep("a folder for the remote, and a stand-in for ssh", [] {
        const std::string scratch = rp(MCGuiScratch());
        gFolder = scratch + "/remote-proj";
        g_mkdir_with_parents(gFolder.c_str(), 0700);
        gFolder = rp(gFolder);   // as the host names it
        gFile = gFolder + "/notes.txt";
        MCGuiWriteFile(gFile, "first line\n");
        // What the tree, Quick Open and search show: an ignored log, two
        // sources that hold "needle" and the log too.
        g_mkdir_with_parents((gFolder + "/src").c_str(), 0700);
        MCGuiWriteFile(gFolder + "/.gitignore", "*.log\n");
        MCGuiWriteFile(gFolder + "/app.log", "needle in the log\n");
        MCGuiWriteFile(gFolder + "/src/main.c", "int main() { return 0; }  /* needle one */\n");
        MCGuiWriteFile(gFolder + "/src/util.c", "int util() { return 1; }  /* needle two */\n");
        gBin = scratch + "/ssh-bin";
        g_mkdir_with_parents(gBin.c_str(), 0700);
        const std::string app = MCGuiBuildDir() + "/mutible";
        GCHECK(g_file_test(app.c_str(), G_FILE_TEST_IS_EXECUTABLE));
        unlink((gBin + "/mutible").c_str());
        GCHECK(symlink(app.c_str(), (gBin + "/mutible").c_str()) == 0);
        gBlock = scratch + "/ssh-block";
        unlink(gBlock.c_str());
        // The lasting host ends soon after the window's work is done.
        EnvLock::envSet("MUTIBLE_HOST_IDLE_MINUTES", "0.15");
        gArgs = scratch + "/ssh-args.txt";
        gPidFile = scratch + "/ssh-pid.txt";
        gSlow = scratch + "/ssh-slow";
        unlink(gSlow.c_str());
        gSsh = scratch + "/ssh-stand-in";
        writeScript(gSsh,
                    "#!/bin/sh\n"
                    "# A stand-in for ssh (RemoteSshSuite.cpp): its arguments recorded,\n"
                    "# its options skipped to the --, then the host, then the remote\n"
                    "# command run as ssh's remote shell runs it.\n"
                    "[ -e '" + gBlock + "' ] && { echo 'standin: Connection refused' >&2; exit 255; }\n"
                    "printf '%s\\n' \"$@\" > '" + gArgs + "'\n"
                    "while [ $# -gt 0 ] && [ \"$1\" != -- ]; do shift; done\n"
                    "shift\n"
                    "shift\n"
                    "echo $$ > '" + gPidFile + "'\n"
                    "while [ -e '" + gSlow + "' ]; do sleep 0.1; done\n"
                    "SSH_STANDIN=yes\n"
                    "export SSH_STANDIN\n"
                    "PATH='" + gBin + "':$PATH\n"
                    "export PATH\n"
                    "exec /bin/sh -c \"$*\"\n");
        EnvLock::envSet("MUTIBLE_SSH", gSsh.c_str());
        gWindowsBefore = MCGuiAppWindows().size();
    });

    // ---- ssh failing as it does: an alert, no window
    fails("a password asked for", "#!/bin/sh\necho 'standin: Permission denied (publickey,password).' >&2\nexit 255\n",
          "ssh://standin/tmp/x", "needs a password or a key's passphrase");
    fails("mutible not on the remote", "#!/bin/sh\necho 'sh: 1: mutible: not found' >&2\nexit 127\n",
          "ssh://standin/tmp/x", "mutible is not installed on standin");
    fails("a mutible without --stdio", "#!/bin/sh\necho 'mutible: unknown option --stdio' >&2\nexit 2\n",
          "ssh://standin/tmp/x", "is too old for a window over SSH");
    // ---- the connecting window: a slow connect cancelled, then one let through
    MCGuiStep("the stand-in back, slow: a first connect, its window", [] {
        EnvLock::envSet("MUTIBLE_SSH", gSsh.c_str());
        gErrors.clear();
        gWindowsBefore = MCGuiAppWindows().size();
        gShownBefore = ConnectWindow::shownCount();
        MCGuiWriteFile(gSlow, "x");
        unlink(gPidFile.c_str());
        MCGuiCommandLine({"ssh://standin" + gFile}, gFolder, &gErrors);
    });
    MCGuiWait("the connecting window is up, and ssh started", 20, [] {
        return ConnectWindow::pending().size() == 1 && standInPid() > 0;
    });
    MCGuiStep("it says it is connecting, no editor window yet; Cancel", [] {
        GCHECK(ConnectWindow::pending().size() == 1);
        if (ConnectWindow::pending().empty()) return;
        gCw = ConnectWindow::pending()[0];
        GCHECK_EQ_STR(gCw->line(), "Connecting to standin\u2026");
        GCHECK_EQ_STR(gCw->title(), "standin:" + gFile + " \u2014 mutible");
        GCHECK(gCw->window() && gtk_window_get_title(GTK_WINDOW(gCw->window())) == gCw->title());
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore);
        gCancelledPid = standInPid();
        GCHECK(gCw->commandPid() == gCancelledPid && gCancelledPid > 0);
        GCHECK(!gone(gCancelledPid));
        gCw->cancel();
    });
    MCGuiWait("it closes, and ssh with its sleep is gone", 20, [] {
        return ConnectWindow::pending().empty() && gone(gCancelledPid) && kill(-gCancelledPid, 0) != 0;
    });
    MCGuiStep("no window, no alert, no link, nothing said; the lines it showed", [] {
        GCHECK(gCw->over());
        GCHECK(gCw->progress().passed(Shared::ConnectProgress::Stage::Cancelled));
        GCHECK(!gCw->progress().passed(Shared::ConnectProgress::Stage::Opening));
        GCHECK_EQ_STR(gCw->linesShown().size() == 2 ? gCw->linesShown()[1] : "", "Stopped connecting to standin.");
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore);
        GCHECK(alertText().empty());
        GCHECK(gErrors.empty());
        for (const std::shared_ptr<SessionLink::Link>& l : SessionLink::all()) GCHECK(l->kind() != SessionLink::Link::Kind::Remote);
        gCw.reset();
    });
    // A negative check: a cancelled try must never answer later; time is the condition.
    MCGuiPause(0.3);
    MCGuiStep("nothing opened or said after the cancel; the same address again, slow", [] {
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore);
        GCHECK(alertText().empty());
        GCHECK(gErrors.empty());
        GCHECK(ConnectWindow::pending().empty());
        unlink(gPidFile.c_str());
        MCGuiCommandLine({"ssh://standin" + gFile}, gFolder, &gErrors);
    });
    MCGuiWait("the connecting window again", 20, [] { return ConnectWindow::pending().size() == 1 && standInPid() > 0; });
    MCGuiStep("still connecting; ssh let through", [] {
        GCHECK(ConnectWindow::pending().size() == 1);
        if (ConnectWindow::pending().empty()) return;
        gCw = ConnectWindow::pending()[0];
        GCHECK_EQ_STR(gCw->line(), "Connecting to standin\u2026");
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore);
        unlink(gSlow.c_str());
    });

    // ---- the window
    MCGuiWait("a window on the remote host", 30, [] { return remoteWindow().editor != nullptr; });
    MCGuiWait("notes.txt read through the host", 20, [] {
        return textOf(tabOf(gFile)) == "first line\n" && remoteWindow().editor->currentPath() == gFile;
    });
    MCGuiStep("its title, its tab, how ssh was run; the connecting window said its stages and closed", [] {
        MCGuiSetKeyWindow(nullptr);
        GCHECK(ConnectWindow::pending().empty());
        if (gCw) {
            GCHECK(gCw->over());
            const std::vector<std::string>& lines = gCw->linesShown();
            GCHECK(lines.size() == 3);
            if (lines.size() == 3) {
                GCHECK_EQ_STR(lines[0], "Connecting to standin\u2026");
                GCHECK_EQ_STR(lines[1], "Starting mutible on standin\u2026");
                GCHECK_EQ_STR(lines[2], "Opening " + gFolder + " on standin\u2026");
            }
            GCHECK(gCw->progress().passed(Shared::ConnectProgress::Stage::Starting));
            gCw.reset();
        }
        const MCGuiAppWindow w = remoteWindow();
        GCHECK(gErrors.empty());
        if (!w.editor) return;
        gHostA = standInPid();
        GCHECK(gHostA > 0);
        GCHECK_EQ_STR(w.rootDir, gFolder);
        SessionLink::Link* l = w.editor->sessionLink();
        GCHECK_EQ_STR(l->label(), "standin:" + gFolder);
        GCHECK_EQ_STR(l->folder(), gFolder);
        GCHECK_EQ_STR(titleOf(w), "notes.txt — standin:" + gFolder + " — mutible");
        Document* d = tabOf(gFile);
        GCHECK(d != nullptr && d->remote() && !d->dirty());
        if (d) GCHECK(!d->diskStamp().exists);   // no stamp of this machine's file at that path
        const std::string args = readFile(gArgs);
        MCGuiNote("ssh's arguments:\n%s", args.c_str());
        GCHECK(args.find("\n-T\n") != std::string::npos || args.rfind("-T\n", 0) == 0);
        GCHECK(args.find("BatchMode=yes") != std::string::npos);
        GCHECK(args.find("\n--\nstandin\nmutible host --stdio '" + gFile + "'\n") != std::string::npos);
        gWindowsBefore = MCGuiAppWindows().size();
    });

    // ---- typing and Ctrl+S: the host writes the file
    MCGuiStep("typed at the end", [] {
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+end");
    });
    MCGuiStep("typing", [] { MCGuiType("typed over ssh\n"); });
    MCGuiWait("unsaved", 10, [] {
        Document* d = tabOf(gFile);
        return d && d->dirty() && textOf(d) == "first line\ntyped over ssh\n";
    });
    MCGuiStep("Ctrl+S", [] { MCGuiKey("ctrl+s"); });
    MCGuiWait("on disk, written by the host, the tab clean", 10, [] {
        Document* d = tabOf(gFile);
        return readFile(gFile) == "first line\ntyped over ssh\n" && d && !d->dirty();
    });
    MCGuiStep("still no stamp, and the title has no dot", [] {
        Document* d = tabOf(gFile);
        GCHECK(d && !d->diskStamp().exists);
        GCHECK_EQ_STR(titleOf(remoteWindow()), "notes.txt — standin:" + gFolder + " — mutible");
    });


    // ---- the tree, Quick Open and Find in Folder through the host
    MCGuiWait("the tree's top level comes from the host", 20, [] {
        return hasRow("notes.txt", 0) && hasRow("app.log", 0);
    });
    MCGuiStep("folders first, the ignored log marked, listed by the host and not by this machine", [] {
        const MCGuiAppWindow w = remoteWindow();
        MCGuiNote("top level: %s", topNames().c_str());
        GCHECK(w.tree && w.tree->remote());
        GCHECK(w.remoteWs != nullptr);
        GCHECK_EQ_STR(topNames(), "src/,app.log,notes.txt");   // .gitignore is a dotfile: filtered
        for (const TreeRow& r : allTreeRows())
            if (r.depth == 0) GCHECK(r.ignored == (r.name == "app.log"));
        GCHECK(w.remoteWs && w.remoteWs->listings >= 1);   // a listing is a read of the host's
    });
    MCGuiStep("src opened", [] { remoteWindow().tree->revealPath(gFolder + "/src/main.c"); });
    MCGuiWait("src's files, listed by the host", 20, [] { return hasRow("main.c", 1) && hasRow("util.c", 1); });
    MCGuiStep("two files made on disk", [] {
        gNoticesBefore = remoteWindow().remoteWs->notices;
        MCGuiWriteFile(gFolder + "/src/fresh.c", "int fresh;\n");
        MCGuiWriteFile(gFolder + "/zeta.txt", "z\n");
    });
    MCGuiWait("both appear through the host's notices", 30, [] {
        return hasRow("fresh.c", 1) && hasRow("zeta.txt", 0) && remoteWindow().remoteWs->notices > gNoticesBefore;
    });
    MCGuiStep("util.c selected, Enter", [] {
        remoteWindow().tree->selectIfListed(gFolder + "/src/util.c");
        remoteWindow().tree->focus();
        MCGuiSetKeyWindow(nullptr);
    });
    MCGuiWait("util.c selected", 10, [] { return remoteWindow().tree->selectedPath() == gFolder + "/src/util.c"; });
    MCGuiStep("Enter on the row", [] { MCGuiKey("enter"); });
    MCGuiWait("util.c read through the host", 20, [] {
        return textOf(tabOf(gFolder + "/src/util.c")) == "int util() { return 1; }  /* needle two */\n";
    });
    // ---- the tree's file operations through the host (Welcome flag 64):
    // New Folder, Rename, Move by a drag, Delete after its question, a
    // refusal, New File; each changes the disk (the stand-in's folder), the
    // tree's rows come from the host's notices, and the tabs follow.
    MCGuiStep("New Folder, from the tree's src folder", [] {
        remoteWindow().tree->selectIfListed(gFolder + "/src/util.c");
        remoteWindow().tree->focus();
        MCGuiSetKeyWindow(nullptr);
        g_action_group_activate_action(G_ACTION_GROUP(remoteWindow().window), "newfolder", nullptr);
    });
    typeName("madeby");
    MCGuiWait("made on the host's disk, its row there", 20, [] {
        return g_file_test((gFolder + "/src/madeby").c_str(), G_FILE_TEST_IS_DIR) && hasRow("madeby", 1);
    });
    MCGuiStep("no refusal note, the new folder selected", [] {
        GCHECK(statusText().find("does not work") == std::string::npos);
        GCHECK(remoteWindow().remoteWs->hostDoesFileOps());
    });
    MCGuiWait("the new folder selected", 10, [] { return remoteWindow().tree->selectedPath() == gFolder + "/src/madeby"; });

    MCGuiStep("ren.txt on disk and in a tab, its row selected", [] {
        MCGuiWriteFile(gFolder + "/src/ren.txt", "ren\n");
        MCGuiWriteFile(gFolder + "/src/pack/inner.txt", "inner\n");
        MCGuiWriteFile(gFolder + "/src/dup.txt", "dup\n");
        MCGuiWriteFile(gFolder + "/src/dup2.txt", "dup2\n");
    });
    MCGuiWait("their rows", 20, [] { return hasRow("ren.txt", 1) && hasRow("pack", 1) && hasRow("dup2.txt", 1); });
    MCGuiStep("ren.txt and pack/inner.txt opened", [] {
        remoteWindow().editor->openFile(gFolder + "/src/ren.txt");
        remoteWindow().editor->openFile(gFolder + "/src/pack/inner.txt");
    });
    MCGuiWait("both read through the host", 20, [] {
        return textOf(tabOf(gFolder + "/src/ren.txt")) == "ren\n" && textOf(tabOf(gFolder + "/src/pack/inner.txt")) == "inner\n";
    });
    selectRow("/src/ren.txt");
    MCGuiStep("Rename (F2's action)", [] {
        g_action_group_activate_action(G_ACTION_GROUP(remoteWindow().window), "rename", nullptr);
    });
    typeName("ren2.txt");
    MCGuiWait("renamed on disk, its row renamed, its tab follows", 20, [] {
        Document* d = tabOf(gFolder + "/src/ren2.txt");
        return !g_file_test((gFolder + "/src/ren.txt").c_str(), G_FILE_TEST_EXISTS) &&
               readFile(gFolder + "/src/ren2.txt") == "ren\n" && hasRow("ren2.txt", 1) && !hasRow("ren.txt", 1) &&
               d && d->path() == gFolder + "/src/ren2.txt" && tabOf(gFolder + "/src/ren.txt") == nullptr;
    });
    MCGuiStep("the tab's text kept, clean, still the host's document", [] {
        Document* d = tabOf(gFolder + "/src/ren2.txt");
        GCHECK(d != nullptr);
        if (!d) return;
        GCHECK_EQ_STR(textOf(d), "ren\n");
        GCHECK(!d->dirty());
        GCHECK(d->remote());
    });
    MCGuiStep("typed into the renamed tab, Ctrl+S: the host saves it at the new name", [] {
        remoteWindow().editor->openFile(gFolder + "/src/ren2.txt");
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+end");
        MCGuiType("more\n");
    });
    MCGuiWait("unsaved", 10, [] { Document* d = tabOf(gFolder + "/src/ren2.txt"); return d && d->dirty(); });
    MCGuiStep("Ctrl+S", [] { MCGuiKey("ctrl+s"); });
    MCGuiWait("saved at the new name, no old file back", 10, [] {
        Document* d = tabOf(gFolder + "/src/ren2.txt");
        return readFile(gFolder + "/src/ren2.txt") == "ren\nmore\n" && d && !d->dirty() &&
               !g_file_test((gFolder + "/src/ren.txt").c_str(), G_FILE_TEST_EXISTS);
    });

    selectRow("/src/pack");
    MCGuiStep("Rename the folder holding an open file", [] {
        g_action_group_activate_action(G_ACTION_GROUP(remoteWindow().window), "rename", nullptr);
    });
    typeName("pack2");
    MCGuiWait("the folder renamed on disk and in the tree, the tab's path follows", 20, [] {
        Document* d = tabOf(gFolder + "/src/pack2/inner.txt");
        return !g_file_test((gFolder + "/src/pack").c_str(), G_FILE_TEST_EXISTS) &&
               readFile(gFolder + "/src/pack2/inner.txt") == "inner\n" && hasRow("pack2", 1) && !hasRow("pack", 1) &&
               d && d->path() == gFolder + "/src/pack2/inner.txt" && tabOf(gFolder + "/src/pack/inner.txt") == nullptr;
    });

    // ---- a refusal: nothing changes, the host's sentence is in the status bar
    selectRow("/src/dup2.txt");
    MCGuiStep("Rename dup2.txt to the name dup.txt has", [] {
        g_action_group_activate_action(G_ACTION_GROUP(remoteWindow().window), "rename", nullptr);
    });
    typeName("dup.txt");
    MCGuiWait("the host's refusal in the status bar", 20, [] { return statusText().find("dup.txt") != std::string::npos &&
                                                                      statusText().find("exist") != std::string::npos; });
    MCGuiStep("nothing changed", [] {
        MCGuiNote("status: %s", statusText().c_str());
        GCHECK_EQ_STR(readFile(gFolder + "/src/dup.txt"), "dup\n");
        GCHECK_EQ_STR(readFile(gFolder + "/src/dup2.txt"), "dup2\n");
        GCHECK(hasRow("dup2.txt", 1) && hasRow("dup.txt", 1));
    });

    // ---- Move: ren2.txt dragged onto the folder madeby
    MCGuiStep("the row revealed", [] { remoteWindow().tree->revealPath(gFolder + "/src/ren2.txt"); });
    MCGuiWait("both rows on screen", 10, [] {
        GtkWidget* row = MCGuiTreeRow(remoteWindow().tree, gFolder + "/src/ren2.txt");
        GtkWidget* to = MCGuiTreeRow(remoteWindow().tree, gFolder + "/src/madeby");
        return row && to && MCGuiOnScreen(row) && MCGuiOnScreen(to);
    });
    MCGuiStep("the row dragged onto madeby", [] {
        GtkWidget* row = MCGuiTreeRow(remoteWindow().tree, gFolder + "/src/ren2.txt");
        GtkWidget* to = MCGuiTreeRow(remoteWindow().tree, gFolder + "/src/madeby");
        if (!row || !to) return;
        graphene_point_t mid = GRAPHENE_POINT_INIT((float)gtk_widget_get_width(to) / 2,
                                                   (float)gtk_widget_get_height(to) / 2);
        graphene_point_t at;
        if (!gtk_widget_compute_point(to, row, &mid, &at)) {
            GCHECK(!"the target's middle in the row's coordinates");
            return;
        }
        const double x0 = 12, y0 = gtk_widget_get_height(row) / 2.0;
        MCGuiDragThrough(row, {{x0, y0}, {x0 + 12, y0 + 2}, {(x0 + at.x) / 2, (y0 + at.y) / 2},
                               {at.x, at.y}, {at.x + 3, at.y + 2}, {at.x, at.y}});
    });
    MCGuiWait("moved on disk, the tab follows", 20, [] {
        Document* d = tabOf(gFolder + "/src/madeby/ren2.txt");
        return !g_file_test((gFolder + "/src/ren2.txt").c_str(), G_FILE_TEST_EXISTS) &&
               readFile(gFolder + "/src/madeby/ren2.txt") == "ren\nmore\n" &&
               d && d->path() == gFolder + "/src/madeby/ren2.txt" && tabOf(gFolder + "/src/ren2.txt") == nullptr;
    });
    MCGuiWait("its row under madeby", 20, [] { return hasRow("ren2.txt", 2); });
    // The drop came from the app's own drag: GDK's user time may be left
    // ahead of the server's (Input.cpp's trap), so put it back.
    MCGuiStep("GDK's user time put back", [] { MCGuiPutBackUserTime(); });
    // ---- Delete: the question, then the host deletes
    selectRow("/src/madeby/ren2.txt");
    MCGuiStep("Delete", [] {
        g_action_group_activate_action(G_ACTION_GROUP(remoteWindow().window), "trash", nullptr);
    });
    MCGuiWait("the question", 10, [] { return alertText().find("permanently") != std::string::npos; });
    MCGuiStep("its words; Cancel changes nothing", [] {
        const std::string t = alertText();
        MCGuiNote("question: %s", t.c_str());
        GCHECK(t.find("Delete “ren2.txt” permanently?") != std::string::npos);
        GCHECK(t.find("no Trash") != std::string::npos);
        MCGuiSetKeyWindow(MCGuiTopWindow());
        MCGuiClick(MCGuiFindButton(GTK_WIDGET(MCGuiTopWindow()), "Cancel"));
    });
    MCGuiWait("closed", 10, [] { return alertText().empty(); });
    MCGuiStep("still there", [] {
        GCHECK(g_file_test((gFolder + "/src/madeby/ren2.txt").c_str(), G_FILE_TEST_EXISTS));
        GCHECK(hasRow("ren2.txt", 2));
        g_action_group_activate_action(G_ACTION_GROUP(remoteWindow().window), "trash", nullptr);
    });
    MCGuiWait("the question again", 10, [] { return alertText().find("permanently") != std::string::npos; });
    MCGuiStep("Delete Permanently", [] {
        MCGuiSetKeyWindow(MCGuiTopWindow());
        MCGuiClick(MCGuiFindButton(GTK_WIDGET(MCGuiTopWindow()), "Delete Permanently"));
    });
    // The Mac's remoteDeletePath: the tab of what the host deleted stays,
    // clean ones too, marked deleted and unsaved.
    MCGuiWait("gone from the disk and the tree; its clean tab stays, deleted and unsaved", 20, [] {
        return !g_file_test((gFolder + "/src/madeby/ren2.txt").c_str(), G_FILE_TEST_EXISTS) && !hasRow("ren2.txt", 2) &&
               markedDeleted(tabOf(gFolder + "/src/madeby/ren2.txt"), true);
    });
    MCGuiStep("its text kept; Ctrl+S writes the file again, through the host", [] {
        Document* d = tabOf(gFolder + "/src/madeby/ren2.txt");
        GCHECK(d != nullptr);
        if (d) GCHECK_EQ_STR(textOf(d), "ren\nmore\n");
        remoteWindow().editor->openFile(gFolder + "/src/madeby/ren2.txt");
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+s");
    });
    MCGuiWait("written again on the host's disk, the mark gone", 20, [] {
        Document* d = tabOf(gFolder + "/src/madeby/ren2.txt");
        return readFile(gFolder + "/src/madeby/ren2.txt") == "ren\nmore\n" && d && !d->gone() && !d->dirty() &&
               stripTitle(d).find("(deleted)") == std::string::npos;
    });

    // ---- a file with unsaved changes, and a folder holding an open file
    MCGuiStep("dup.txt opened", [] {
        remoteWindow().editor->openFile(gFolder + "/src/dup.txt");
    });
    MCGuiWait("dup.txt read", 20, [] { return textOf(tabOf(gFolder + "/src/dup.txt")) == "dup\n"; });
    MCGuiStep("typed", [] {
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+end");
        MCGuiType("edited\n");
    });
    MCGuiWait("dup.txt unsaved", 10, [] { Document* d = tabOf(gFolder + "/src/dup.txt"); return d && d->dirty(); });
    deletePermanently("/src/dup.txt");
    MCGuiWait("dup.txt gone from the disk; its tab stays, deleted, unsaved", 20, [] {
        return !g_file_test((gFolder + "/src/dup.txt").c_str(), G_FILE_TEST_EXISTS) &&
               markedDeleted(tabOf(gFolder + "/src/dup.txt"), true);
    });
    MCGuiStep("the typed text is still there", [] { GCHECK_EQ_STR(textOf(tabOf(gFolder + "/src/dup.txt")), "dup\nedited\n"); });
    deletePermanently("/src/pack2");
    MCGuiWait("the folder gone; the tab of its file stays, deleted, unsaved", 20, [] {
        return !g_file_test((gFolder + "/src/pack2").c_str(), G_FILE_TEST_EXISTS) &&
               markedDeleted(tabOf(gFolder + "/src/pack2/inner.txt"), true);
    });
    MCGuiStep("a tab of another file is untouched", [] {
        Document* m = tabOf(gFolder + "/src/madeby/ren2.txt");
        GCHECK(m && !m->gone());
    });

    // ---- a file deleted on the host by something else (a remote terminal, git)
    MCGuiStep("two files made on the host's disk and opened", [] {
        g_file_set_contents((gFolder + "/src/outer_a.txt").c_str(), "outer a\n", -1, nullptr);
        g_file_set_contents((gFolder + "/src/outer_b.txt").c_str(), "outer b\n", -1, nullptr);
        remoteWindow().editor->openFile(gFolder + "/src/outer_a.txt");
        remoteWindow().editor->openFile(gFolder + "/src/outer_b.txt");
    });
    MCGuiWait("both read", 20, [] {
        return textOf(tabOf(gFolder + "/src/outer_a.txt")) == "outer a\n" &&
               textOf(tabOf(gFolder + "/src/outer_b.txt")) == "outer b\n";
    });
    MCGuiStep("typed in b", [] {
        remoteWindow().editor->openFile(gFolder + "/src/outer_b.txt");
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+end");
        MCGuiType("typed\n");
    });
    MCGuiWait("b unsaved, a clean", 10, [] {
        Document* a = tabOf(gFolder + "/src/outer_a.txt");
        Document* b = tabOf(gFolder + "/src/outer_b.txt");
        return a && b && !a->dirty() && b->dirty();
    });
    MCGuiStep("both unlinked on the disk, not through the tree", [] {
        GCHECK(unlink((gFolder + "/src/outer_a.txt").c_str()) == 0);
        GCHECK(unlink((gFolder + "/src/outer_b.txt").c_str()) == 0);
    });
    MCGuiWait("both tabs marked deleted and unsaved", 20, [] {
        return markedDeleted(tabOf(gFolder + "/src/outer_a.txt"), true) &&
               markedDeleted(tabOf(gFolder + "/src/outer_b.txt"), true);
    });
    MCGuiStep("their text is kept; both written again on the disk with new text", [] {
        GCHECK_EQ_STR(textOf(tabOf(gFolder + "/src/outer_a.txt")), "outer a\n");
        GCHECK_EQ_STR(textOf(tabOf(gFolder + "/src/outer_b.txt")), "outer b\ntyped\n");
        g_file_set_contents((gFolder + "/src/outer_a.txt").c_str(), "a again\n", -1, nullptr);
        g_file_set_contents((gFolder + "/src/outer_b.txt").c_str(), "b again\n", -1, nullptr);
    });
    MCGuiWait("the clean tab follows the new text, its mark gone", 20, [] {
        Document* a = tabOf(gFolder + "/src/outer_a.txt");
        return a && !a->gone() && !a->dirty() && textOf(a) == "a again\n" &&
               stripTitle(a).find("(deleted)") == std::string::npos;
    });
    MCGuiStep("the typed tab: mark gone, text kept, still unsaved", [] {
        Document* b = tabOf(gFolder + "/src/outer_b.txt");
        GCHECK(b && !b->gone() && b->dirty());
        if (b) {
            GCHECK_EQ_STR(textOf(b), "outer b\ntyped\n");
            GCHECK(stripTitle(b).find("(deleted)") == std::string::npos);
        }
    });

    // ---- a file changed in place on the host (git checkout, a build, sed -i)
    const auto inplace = [](const char* n) { return gFolder + "/src/" + n; };
    const auto questionUp = [] {
        GtkWindow* top = MCGuiTopWindow();
        return top && top != MCGuiApp().window && MCGuiFindButton(GTK_WIDGET(top), "Keep Mine") != nullptr;
    };
    MCGuiStep("three files made and opened; typed in two", [=] {
        g_file_set_contents(inplace("ch_c.txt").c_str(), "outer c\n", -1, nullptr);
        g_file_set_contents(inplace("ch_d.txt").c_str(), "outer d\n", -1, nullptr);
        g_file_set_contents(inplace("ch_e.txt").c_str(), "outer e\n", -1, nullptr);
        remoteWindow().editor->openFile(inplace("ch_c.txt"));
        remoteWindow().editor->openFile(inplace("ch_d.txt"));
        remoteWindow().editor->openFile(inplace("ch_e.txt"));
    });
    MCGuiWait("all read", 20, [=] {
        return textOf(tabOf(inplace("ch_c.txt"))) == "outer c\n" && textOf(tabOf(inplace("ch_d.txt"))) == "outer d\n" &&
               textOf(tabOf(inplace("ch_e.txt"))) == "outer e\n";
    });
    for (const char* n : {"ch_d.txt", "ch_e.txt"}) {
        MCGuiStep(std::string("typed in ") + n, [=] {
            remoteWindow().editor->openFile(inplace(n));
            MCGuiSetKeyWindow(nullptr);
            gtk_widget_grab_focus(remoteWindow().editor->textView());
            MCGuiKey("ctrl+end");
            MCGuiType("typed\n");
        });
        MCGuiWait(std::string(n) + " unsaved", 10, [=] {
            Document* d = tabOf(inplace(n));
            return d && d->dirty();
        });
    }
    MCGuiStep("all three rewritten on the host's disk, in place", [=] {
        g_file_set_contents(inplace("ch_c.txt").c_str(), "c changed in place\n", -1, nullptr);
        g_file_set_contents(inplace("ch_d.txt").c_str(), "d changed in place\n", -1, nullptr);
        g_file_set_contents(inplace("ch_e.txt").c_str(), "e changed in place\n", -1, nullptr);
    });
    MCGuiWait("the clean tab follows, still clean; the typed ones ask for the tab on show (e)", 20, [=] {
        Document* c = tabOf(inplace("ch_c.txt"));
        return c && !c->dirty() && !c->gone() && textOf(c) == "c changed in place\n" && questionUp();
    });
    MCGuiStep("e: Keep Mine", [=] {
        MCGuiClick(MCGuiFindButton(GTK_WIDGET(MCGuiTopWindow()), "Keep Mine"));
    });
    MCGuiWait("the question gone, e's text kept and unsaved", 10, [=] {
        Document* e = tabOf(inplace("ch_e.txt"));
        return !questionUp() && e && e->dirty() && textOf(e) == "outer e\ntyped\n";
    });
    MCGuiStep("d on show: it asks as well", [=] { remoteWindow().editor->openFile(inplace("ch_d.txt")); });
    MCGuiWait("asked", 20, [=] { return questionUp(); });
    MCGuiStep("d: Reload", [=] {
        MCGuiClick(MCGuiFindButton(GTK_WIDGET(MCGuiTopWindow()), "Reload"));
    });
    MCGuiWait("d is the host's text, clean", 20, [=] {
        Document* d = tabOf(inplace("ch_d.txt"));
        return !questionUp() && d && !d->dirty() && textOf(d) == "d changed in place\n";
    });
    MCGuiStep("e: saved from the window", [=] {
        remoteWindow().editor->openFile(inplace("ch_e.txt"));
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+s");
    });
    MCGuiWait("written by the host, the tab clean", 20, [=] {
        Document* e = tabOf(inplace("ch_e.txt"));
        return e && !e->dirty() && readFile(inplace("ch_e.txt")) == "outer e\ntyped\n";
    });
    MCGuiPause(1.5);   // a negative check: the save's own write must bring no question and no reload
    MCGuiStep("no question; e's text and file as saved", [=] {
        GCHECK(!questionUp());
        Document* e = tabOf(inplace("ch_e.txt"));
        GCHECK(e && !e->dirty());
        if (e) GCHECK_EQ_STR(textOf(e), "outer e\ntyped\n");
        remoteWindow().editor->openFile(inplace("ch_c.txt"));
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+z");
    });
    MCGuiWait("c: one undo step takes the host's change back", 10, [=] {
        Document* c = tabOf(inplace("ch_c.txt"));
        return c && textOf(c) == "outer c\n";
    });

    // ---- New File
    selectRow("/src/madeby");
    MCGuiStep("New File in madeby", [] {
        g_action_group_activate_action(G_ACTION_GROUP(remoteWindow().window), "newfile", nullptr);
    });
    typeName("made.txt");
    MCGuiWait("made by the host, its row there, opened", 20, [] {
        Document* d = tabOf(gFolder + "/src/madeby/made.txt");
        return g_file_test((gFolder + "/src/madeby/made.txt").c_str(), G_FILE_TEST_IS_REGULAR) &&
               hasRow("made.txt", 2) && d && remoteWindow().editor->currentPath() == gFolder + "/src/madeby/made.txt";
    });
    MCGuiStep("the new file's tab is the host's: empty, clean; the statuses carry no refusal", [] {
        Document* d = tabOf(gFolder + "/src/madeby/made.txt");
        GCHECK(d != nullptr);
        if (d) GCHECK_EQ_STR(textOf(d), "");
        GCHECK_EQ_STR(readFile(gFolder + "/src/madeby/made.txt"), "");
        // Put the rest of the checks back as they were.
        remoteWindow().tree->selectIfListed(gFolder + "/src/util.c");
    });

    MCGuiStep("Quick Open", [] {
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+p");
    });
    MCGuiWait("it lists the host's files, the ignored log left out", 20, [] {
        PalettePanel* pal = remoteWindow().palette;
        if (!pal || !pal->isOpen()) return false;
        bool util = false;
        for (const std::string& l : pal->labels()) util = util || l.find("util.c") != std::string::npos;
        return util;
    });
    MCGuiStep("no log among them; src/util.c typed, Enter", [] {
        PalettePanel* pal = remoteWindow().palette;
        for (const std::string& l : pal->labels()) {
            MCGuiNote("quick open: %s", l.c_str());
            GCHECK(l.find("app.log") == std::string::npos);
        }
        GCHECK(remoteWindow().remoteWs->fileLists >= 1);
        MCGuiType("src/main");
    });
    MCGuiWait("ranked", 10, [] {
        const std::vector<std::string> l = remoteWindow().palette->labels();
        return !l.empty() && l[0].find("main.c") != std::string::npos;
    });
    MCGuiStep("Enter", [] { MCGuiKey("enter"); });
    MCGuiWait("src/main.c opened through the host", 20, [] {
        return textOf(tabOf(gFolder + "/src/main.c")) == "int main() { return 0; }  /* needle one */\n" &&
               remoteWindow().editor->currentPath() == gFolder + "/src/main.c";
    });

    MCGuiStep("Find in Folder, \"needle\"", [] {
        MCGuiSetKeyWindow(nullptr);
        MCGuiKey("ctrl+shift+f");
    });
    MCGuiWait("the panel", 10, [] { return remoteWindow().search != nullptr; });
    // The panel is a window of its own: its entry is on screen (mapped and
    // laid out) a frame or so after the panel exists, and a click before
    // that has nothing to point at.
    MCGuiWait("the panel's entry on screen", 10, [] {
        SearchPanel* p = remoteWindow().search;
        return p && MCGuiOnScreen(p->queryEntry());
    });
    MCGuiStep("typed", [] {
        SearchPanel* p = remoteWindow().search;
        MCGuiSetKeyWindow(GTK_WINDOW(p->window()));
        MCGuiClick(p->queryEntry());
        MCGuiKey("ctrl+a");
        MCGuiType("needle");
    });
    MCGuiWait("two matches in two files, from the host", 30, [] {
        SearchPanel* p = remoteWindow().search;
        return p && !p->searching() && p->matches().size() == 2 && p->statusText() == "2 matches in 2 files";
    });
    MCGuiStep("the ignored log left out; a row opens its file", [] {
        SearchPanel* p = remoteWindow().search;
        MCGuiNote("status: %s", p->statusText().c_str());
        for (const FolderSearchMatch& m : p->matches()) GCHECK(m.relativePath.find("app.log") == std::string::npos);
        GCHECK(remoteWindow().remoteWs->searches >= 1);
        GCHECK_EQ_STR(p->matches()[0].relativePath, "src/main.c");
        GCHECK_EQ_STR(p->matches()[0].path, gFolder + "/src/main.c");
        // Away from main.c first, so the open is seen.
        remoteWindow().editor->openFile(gFile);
        MCGuiKey("down");
        MCGuiKey("enter");
    });
    MCGuiWait("src/main.c shown", 20, [] { return remoteWindow().editor->currentPath() == gFolder + "/src/main.c"; });
    // ---- Replace All through the host (its "replace", as the browser page uses
    // it): a host that does not take it refuses with a note; otherwise the
    // closed file is rewritten on the host's disk, the clean tab shows the
    // new text (the host's edit, unsaved), and the tab with unsaved changes is
    // left alone and named.
    MCGuiStep("a host without the replace refuses, with its note", [] {
        SearchPanel* p = remoteWindow().search;
        p->setHostReplace(nullptr);
        p->showReplace();
        MCGuiSetKeyWindow(GTK_WINDOW(p->window()));
        MCGuiKey("ctrl+alt+enter");   // Replace All
    });
    MCGuiWait("its note", 10, [] {
        return remoteWindow().search->statusText().find("Replace in Folder does not work in a window over SSH here") == 0;
    });
    MCGuiStep("the files untouched; the replace back; util.c closed, fresh.c open with a change of its own", [] {
        GCHECK_EQ_STR(readFile(gFolder + "/src/main.c"), "int main() { return 0; }  /* needle one */\n");
        GCHECK_EQ_STR(readFile(gFolder + "/src/util.c"), "int util() { return 1; }  /* needle two */\n");
        remoteWindow().search->setHostReplace([ws = remoteWindow().remoteWs](Json request, SearchPanel::HostBatch batch) {
            return ws->replace(std::move(request), std::move(batch));
        }, [ws = remoteWindow().remoteWs] { return ws->hostReplacesOne(); });
        if (Document* u = tabOf(gFolder + "/src/util.c")) remoteWindow().editor->closeTab(u);
        MCGuiWriteFile(gFolder + "/src/fresh.c", "needle held\n");
        MCGuiSetKeyWindow(nullptr);
        remoteWindow().editor->openFile(gFolder + "/src/fresh.c");
    });
    MCGuiWait("fresh.c read through the host", 20, [] {
        return textOf(tabOf(gFolder + "/src/fresh.c")) == "needle held\n" &&
               remoteWindow().editor->currentPath() == gFolder + "/src/fresh.c";
    });
    MCGuiStep("typed into fresh.c", [] {
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+home");
        MCGuiType("edited ");
    });
    MCGuiWait("fresh.c unsaved", 10, [] {
        Document* d = tabOf(gFolder + "/src/fresh.c");
        return d && d->dirty() && textOf(d) == "edited needle held\n";
    });
    MCGuiStep("searched again: three files", [] {
        SearchPanel* p = remoteWindow().search;
        MCGuiSetKeyWindow(GTK_WINDOW(p->window()));
        MCGuiClick(p->queryEntry());
        MCGuiKey("ctrl+a");
        MCGuiType("needle");
    });
    MCGuiWait("three matches in three files", 30, [] {
        SearchPanel* p = remoteWindow().search;
        return p && !p->searching() && p->matches().size() == 3 && p->statusText() == "3 matches in 3 files";
    });
    MCGuiStep("\"pin\" for the replacement; Replace All", [] {
        SearchPanel* p = remoteWindow().search;
        MCGuiClick(p->replaceEntry());
        MCGuiKey("ctrl+a");
        MCGuiType("pin");
        MCGuiKey("ctrl+alt+enter");
    });
    MCGuiWait("it asks first: fresh.c, held by its tab, is out of the count", 10, [] {
        return alertText().find("Replace 2 matches in 2 files?") != std::string::npos;
    });
    MCGuiWait("its Replace button on screen", 10, [] {
        GtkWindow* top = MCGuiTopWindow();
        GtkWidget* b = top ? MCGuiFindButton(GTK_WIDGET(top), "Replace") : nullptr;
        return b && MCGuiOnScreen(b);
    });
    MCGuiStep("the question's words, as the local one's; Replace", [] {
        const std::string t = alertText();
        MCGuiNote("question: %s", t.c_str());
        GCHECK(t.find("Each becomes “pin”. Files open in a tab are changed there, unsaved, and can be "
                      "undone there; the others are written to disk. Left alone, since their tabs have unsaved "
                      "changes: fresh.c.") != std::string::npos);
        MCGuiSetKeyWindow(MCGuiTopWindow());
    });
    // The question's buttons are laid out a frame after its text shows.
    MCGuiClickWhenReady("the question's Replace button", [] {
        return MCGuiFindButton(GTK_WIDGET(MCGuiTopWindow()), "Replace");
    });
    MCGuiWait("replaced on the host", 30, [] {
        SearchPanel* p = remoteWindow().search;
        return !p->replacing() && readFile(gFolder + "/src/util.c") == "int util() { return 1; }  /* pin two */\n" &&
               textOf(tabOf(gFolder + "/src/main.c")) == "int main() { return 0; }  /* pin one */\n";
    });
    MCGuiWait("the count said, with the held file named", 30, [] {
        SearchPanel* p = remoteWindow().search;
        return !p->searching() && p->statusText().rfind("Replaced 2 matches in 2 files (1 open in tabs, unsaved). "
                                                        "Left alone, with unsaved changes: fresh.c. Now ", 0) == 0;
    });
    MCGuiStep("main.c: the tab changed, unsaved, the disk as it was; fresh.c left to its window", [] {
        MCGuiNote("status: %s", remoteWindow().search->statusText().c_str());
        Document* m = tabOf(gFolder + "/src/main.c");
        GCHECK(m && m->dirty());
        GCHECK_EQ_STR(readFile(gFolder + "/src/main.c"), "int main() { return 0; }  /* needle one */\n");
        Document* f = tabOf(gFolder + "/src/fresh.c");
        GCHECK_EQ_STR(textOf(f), "edited needle held\n");
        GCHECK(f && f->dirty());
        GCHECK_EQ_STR(readFile(gFolder + "/src/fresh.c"), "needle held\n");
        // As it was for what follows: both tabs saved, then the files as they were.
        MCGuiSetKeyWindow(nullptr);
        remoteWindow().editor->openFile(gFolder + "/src/main.c");
    });
    MCGuiWait("main.c shown", 10, [] { return remoteWindow().editor->currentPath() == gFolder + "/src/main.c"; });
    MCGuiStep("main.c saved", [] {
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+s");
    });
    MCGuiWait("main.c on disk as the host wrote it", 10, [] {
        Document* m = tabOf(gFolder + "/src/main.c");
        return m && !m->dirty() && readFile(gFolder + "/src/main.c") == "int main() { return 0; }  /* pin one */\n";
    });
    MCGuiStep("fresh.c saved", [] { remoteWindow().editor->openFile(gFolder + "/src/fresh.c"); });
    MCGuiWait("fresh.c shown", 10, [] { return remoteWindow().editor->currentPath() == gFolder + "/src/fresh.c"; });
    MCGuiStep("fresh.c Ctrl+S", [] {
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+s");
    });
    MCGuiWait("fresh.c saved", 10, [] {
        Document* f = tabOf(gFolder + "/src/fresh.c");
        return f && !f->dirty() && readFile(gFolder + "/src/fresh.c") == "edited needle held\n";
    });
    MCGuiStep("the files as they were; the search closed", [] {
        if (Document* f = tabOf(gFolder + "/src/fresh.c")) remoteWindow().editor->closeTab(f);
        MCGuiWriteFile(gFolder + "/src/main.c", "int main() { return 0; }  /* needle one */\n");
        MCGuiWriteFile(gFolder + "/src/util.c", "int util() { return 1; }  /* needle two */\n");
        MCGuiWriteFile(gFolder + "/src/fresh.c", "int fresh;\n");
        gtk_widget_set_visible(remoteWindow().search->window(), FALSE);
        MCGuiSetKeyWindow(nullptr);
        remoteWindow().editor->openFile(gFile);   // notes.txt for what follows
    });
    MCGuiWait("notes.txt shown again", 10, [] { return remoteWindow().editor->currentPath() == gFile; });

    // ---- Preserve Case and Replace This Match through the host (Welcome flag
    // 2048): a closed file whose line holds three matches in three cases. One
    // match of the row changes alone, in the case of what it replaces; Replace
    // All then does the rest of the line, each in its own case. A host without
    // the flag refuses both, with a note.
    MCGuiStep("case.c, closed, three matches on one line; Find in Folder", [] {
        MCGuiWriteFile(gFolder + "/src/case.c", "Zorp zorp ZORP\n");
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+shift+f");
    });
    MCGuiWait("the panel's entry on screen", 10, [] {
        SearchPanel* p = remoteWindow().search;
        return p && MCGuiOnScreen(p->queryEntry());
    });
    MCGuiStep("the replace row", [] { remoteWindow().search->showReplace(); });
    MCGuiWait("its entry on screen", 10, [] { return MCGuiOnScreen(remoteWindow().search->replaceEntry()); });
    MCGuiStep("searched for zorp, replaced by quux", [] {
        SearchPanel* p = remoteWindow().search;
        MCGuiSetKeyWindow(GTK_WINDOW(p->window()));
        MCGuiClick(p->queryEntry());
        MCGuiKey("ctrl+a");
        MCGuiType("zorp");
        MCGuiClick(p->replaceEntry());
        MCGuiKey("ctrl+a");
        MCGuiType("quux");
    });
    MCGuiWait("one row, from the host", 30, [] {
        SearchPanel* p = remoteWindow().search;
        return !p->searching() && p->matches().size() == 1 && p->matches()[0].count == 3;
    });
    MCGuiStep("Preserve Case on; a host that lacks the flag refuses Replace This Match and Preserve Case", [] {
        SearchPanel* p = remoteWindow().search;
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(p->preserveButton()), TRUE);
        p->setHostReplace([ws = remoteWindow().remoteWs](Json request, SearchPanel::HostBatch batch) {
            return ws->replace(std::move(request), std::move(batch));
        });   // no flag
        p->replaceMatchAt(0);
        GCHECK(p->statusText().find("Replacing one match does not work in a window over SSH yet") == 0);
        GCHECK_EQ_STR(readFile(gFolder + "/src/case.c"), "Zorp zorp ZORP\n");
        p->replaceAll();
        GCHECK(p->statusText().find("Preserve Case does not work in Replace in Folder over SSH yet") == 0);
        GCHECK_EQ_STR(readFile(gFolder + "/src/case.c"), "Zorp zorp ZORP\n");
        p->setHostReplace([ws = remoteWindow().remoteWs](Json request, SearchPanel::HostBatch batch) {
            return ws->replace(std::move(request), std::move(batch));
        }, [ws = remoteWindow().remoteWs] { return ws->hostReplacesOne(); });
        p->replaceMatchAt(0);
    });
    MCGuiWait("only the row's first match changed, in its case", 30, [] {
        SearchPanel* p = remoteWindow().search;
        return !p->replacing() && !p->searching() && readFile(gFolder + "/src/case.c") == "Quux zorp ZORP\n";
    });
    MCGuiWait("the results again: the line still holds three matches... two", 30, [] {
        SearchPanel* p = remoteWindow().search;
        return !p->searching() && p->matches().size() == 1 && p->matches()[0].count == 2;
    });
    MCGuiStep("Replace All, Preserve Case on", [] {
        SearchPanel* p = remoteWindow().search;
        MCGuiSetKeyWindow(GTK_WINDOW(p->window()));
        MCGuiKey("ctrl+alt+enter");
    });
    MCGuiWait("it asks first", 10, [] { return alertText().find("Replace 2 matches in 1 file?") != std::string::npos; });
    MCGuiWait("its Replace button on screen", 10, [] {
        GtkWindow* top = MCGuiTopWindow();
        GtkWidget* b = top ? MCGuiFindButton(GTK_WIDGET(top), "Replace") : nullptr;
        return b && MCGuiOnScreen(b);
    });
    MCGuiStep("Replace", [] { MCGuiSetKeyWindow(MCGuiTopWindow()); });
    MCGuiClickWhenReady("the question's Replace button", [] {
        return MCGuiFindButton(GTK_WIDGET(MCGuiTopWindow()), "Replace");
    });
    MCGuiWait("the rest of the line replaced, each in its case", 30, [] {
        SearchPanel* p = remoteWindow().search;
        return !p->replacing() && !p->searching() && readFile(gFolder + "/src/case.c") == "Quux quux QUUX\n";
    });
    MCGuiStep("case.c gone; Preserve Case off; the search closed", [] {
        SearchPanel* p = remoteWindow().search;
        unlink((gFolder + "/src/case.c").c_str());
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(p->preserveButton()), FALSE);
        gtk_widget_set_visible(p->window(), FALSE);
        MCGuiSetKeyWindow(nullptr);
    });

    // ---- addresses an open window's folder holds (slice 3, the Mac's #327).
    // As a local file goes to the window whose folder holds it, an ssh://
    // address on the same machine opens in the window over SSH whose folder
    // holds it, through that window's host: no second window, no ssh run, the
    // path as the host resolved it (a link, "..").
    MCGuiStep("ssh://standin/<folder>/src/util.c opens in the open window, through its host", [] {
        Document* open = tabOf(gFolder + "/src/util.c");
        if (open) remoteWindow().editor->closeTab(open);
        GCHECK(tabOf(gFolder + "/src/util.c") == nullptr);
        gWindowsBefore = MCGuiAppWindows().size();
        gErrors.clear();
        MCGuiCommandLine({"ssh://standin" + gFolder + "/src/util.c"}, gFolder, &gErrors);
        GCHECK(gErrors.empty());
        GCHECK(alertText().empty());
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore);
        GCHECK(standInPid() == gHostA);   // no ssh run for it
    });
    MCGuiWait("util.c a tab of that window, read through the host", 20, [] {
        return remoteWindow().editor->currentPath() == gFolder + "/src/util.c" &&
               textOf(tabOf(gFolder + "/src/util.c")) == "int util() { return 1; }  /* needle two */\n";
    });
    MCGuiStep("the same file through a link to the folder, and by \"..\": the same window and tab", [] {
        const std::string alias = rp(MCGuiScratch()) + "/remote-alias";
        unlink(alias.c_str());
        GCHECK(symlink(gFolder.c_str(), alias.c_str()) == 0);
        remoteWindow().editor->openFile(gFile);
        gErrors.clear();
        MCGuiCommandLine({"ssh://standin" + alias + "/src/main.c"}, gFolder, &gErrors);
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore);
        GCHECK(standInPid() == gHostA);
        GCHECK(tabOf(alias + "/src/main.c") == nullptr);
    });
    MCGuiWait("main.c shown, spelled under the window's folder as the host resolved it", 20, [] {
        return remoteWindow().editor->currentPath() == gFolder + "/src/main.c";
    });
    MCGuiStep("and by ..", [] {
        remoteWindow().editor->openFile(gFile);
        MCGuiCommandLine({"ssh://standin" + gFolder + "/src/../src/main.c"}, gFolder, &gErrors);
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore);
        GCHECK(gErrors.empty());
    });
    MCGuiWait("main.c shown again", 20, [] {
        return remoteWindow().editor->currentPath() == gFolder + "/src/main.c";
    });
    MCGuiStep("the folder's address, and the link's: no other window opens", [] {
        remoteWindow().editor->openFile(gFile);
        const std::string alias = rp(MCGuiScratch()) + "/remote-alias";
        MCGuiCommandLine({"ssh://standin" + gFolder}, gFolder, &gErrors);
        MCGuiCommandLine({"ssh://standin" + alias + "/"}, gFolder, &gErrors);
        GCHECK(gErrors.empty());
        GCHECK(alertText().empty());
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore);
        GCHECK(standInPid() == gHostA);
        GCHECK_EQ_STR(remoteWindow().editor->currentPath(), gFile);   // brought forward, nothing else opened
    });
    MCGuiStep("ssh://standin/<folder>/src/fresh.txt, not there yet: an empty untitled tab of that window", [] {
        gErrors.clear();
        MCGuiCommandLine({"ssh://standin" + gFolder + "/src/fresh.txt"}, gFolder, &gErrors);
        GCHECK(gErrors.empty());
        GCHECK(alertText().empty());
        GCHECK(MCGuiAppWindows().size() == gWindowsBefore);
        GCHECK(standInPid() == gHostA);
        Document* d = tabOf(gFolder + "/src/fresh.txt");
        GCHECK(d != nullptr);
        if (d) MCGuiNote("fresh.txt dirty %d", (int)d->dirty());
        GCHECK_EQ_STR(textOf(d), "");
        GCHECK(access((gFolder + "/src/fresh.txt").c_str(), F_OK) != 0);
        GCHECK_EQ_STR(remoteWindow().editor->currentPath(), gFolder + "/src/fresh.txt");
        gtk_widget_grab_focus(remoteWindow().editor->textView());
    });
    MCGuiStep("typed, Ctrl+S", [] {
        MCGuiType("fresh\n");
        MCGuiKey("ctrl+s");
    });
    MCGuiWait("made by the host's save", 10, [] {
        Document* d = tabOf(gFolder + "/src/fresh.txt");
        return readFile(gFolder + "/src/fresh.txt") == "fresh\n" && d && !d->dirty();
    });
    // What no open window holds: another machine's address (the stand-in
    // serves the same disk, so only the machine differs), and a file outside
    // the folder. Each opens a window of its own, closed after with its host.
    MCGuiStep("ssh://other/<folder>/src/util.c: another machine, a window of its own", [] {
        gErrors.clear();
        MCGuiCommandLine({"ssh://other" + gFolder + "/src/util.c"}, gFolder, &gErrors);
    });
    MCGuiWait("that window, on src, with util.c", 30, [] {
        return MCGuiAppWindows().size() == gWindowsBefore + 1 && remoteWindow().rootDir == gFolder + "/src" &&
               remoteWindow().editor->currentPath() == gFolder + "/src/util.c";
    });
    MCGuiStep("its label names the other machine; it is closed", [] {
        GCHECK(gErrors.empty());
        GCHECK_EQ_STR(remoteWindow().editor->sessionLink()->label(), "other:" + gFolder + "/src");
        gHostB = standInPid();
        GCHECK(gHostB > 0 && gHostB != gHostA);
        MCGuiSetKeyWindow(nullptr);
        gtk_window_close(remoteWindow().window);
    });
    MCGuiWait("that window gone, its host with it", 30, [] {
        return MCGuiAppWindows().size() == gWindowsBefore && remoteWindow().rootDir == gFolder && gone(gHostB);
    });
    MCGuiStep("ssh://standin/<outside>/elsewhere.txt: outside the folder, a window of its own", [] {
        const std::string outside = rp(MCGuiScratch()) + "/remote-outside";
        g_mkdir_with_parents(outside.c_str(), 0700);
        MCGuiWriteFile(outside + "/elsewhere.txt", "elsewhere\n");
        gErrors.clear();
        MCGuiCommandLine({"ssh://standin" + rp(outside) + "/elsewhere.txt"}, gFolder, &gErrors);
    });
    MCGuiWait("that window, on its folder, with the file", 30, [] {
        return MCGuiAppWindows().size() == gWindowsBefore + 1 &&
               remoteWindow().rootDir == rp(rp(MCGuiScratch()) + "/remote-outside") &&
               remoteWindow().editor->currentPath() == rp(MCGuiScratch()) + "/remote-outside/elsewhere.txt";
    });
    MCGuiStep("it is closed", [] {
        GCHECK(gErrors.empty());
        gHostB = standInPid();
        GCHECK(gHostB > 0 && gHostB != gHostA);
        MCGuiSetKeyWindow(nullptr);
        gtk_window_close(remoteWindow().window);
    });
    MCGuiWait("gone, its host with it; the first window shows again", 30, [] {
        return MCGuiAppWindows().size() == gWindowsBefore && remoteWindow().rootDir == gFolder && gone(gHostB);
    });
    MCGuiStep("the first window's notes.txt once more", [] {
        gHostB = 0;
        remoteWindow().editor->openFile(gFile);
    });
    MCGuiWait("notes.txt shown", 10, [] { return remoteWindow().editor->currentPath() == gFile; });

    newWindowOverSsh();
    if (!gitchecks::GitPath().empty()) gitOverSsh();
    else MCGuiStep("no git here: the git over SSH checks are skipped", [] { MCGuiNote("no git"); });
    formatOverSsh();
#ifdef MUTIBLE_ENABLE_PDF
    latexOverSsh();
#endif
    lspOverSsh();

    // ---- opening a file does not block the window (third slice): the tab
    // shows "Opening..." at once, the pieces are asked on the main loop, the
    // worker decodes them, and a tick on the main loop never waits long.
    MCGuiStep("a big file on the host; what the old, blocking read cost the main thread", [] {
        gBig = gFolder + "/big.txt";
        std::string chunk;
        for (int i = 0; i < 100000; i++) chunk += "line " + std::to_string(i) + " of the big remote file, with some words\n";
        std::string all;
        for (int i = 0; i < 2; i++) all += chunk;   // about 10 MB
        std::ofstream(gBig, std::ios::binary) << all;
        gBigSize = all.size();
        SessionLink::Link* l = remoteWindow().editor->sessionLink();
        const gint64 t0 = g_get_monotonic_time();
        const SessionLink::Link::RemoteText r = l->readText(gBig);   // what loadInto did before
        gBlockingMs = (g_get_monotonic_time() - t0) / 1000.0;
        GCHECK(r.ok && r.text.size() == gBigSize);
        MCGuiNote("the old blocking read of %zu bytes held the main thread %.1f ms", gBigSize, gBlockingMs);
    });
    MCGuiStep("opened: the tab is there at once, loading, and the call returned quickly", [] {
        gLastTick = g_get_monotonic_time();
        gMaxGapMs = 0;
        gTicks = 0;
        gTickId = g_timeout_add(2, +[](gpointer) -> gboolean {
            const gint64 now = g_get_monotonic_time();
            gMaxGapMs = std::max(gMaxGapMs, (now - gLastTick) / 1000.0);
            gLastTick = now;
            gTicks++;
            return G_SOURCE_CONTINUE;
        }, nullptr);
        const gint64 t0 = g_get_monotonic_time();
        remoteWindow().editor->openFile(gBig);
        const double ms = (g_get_monotonic_time() - t0) / 1000.0;
        MCGuiNote("openFile returned after %.1f ms", ms);
        GCHECK(ms < 100);
        Document* d = tabOf(gBig);
        GCHECK(d != nullptr && d->loading());
        if (d) GCHECK(!d->canSave());   // nothing to type into or save while it is read
        GCHECK_EQ_STR(remoteWindow().editor->currentPath(), gBig);
        if (d) GCHECK(textOf(d).empty());   // the text is not there yet
    });
    MCGuiWait("the text is in", 60, [] {
        Document* d = tabOf(gBig);
        return d && !d->loading() && d->kind() == Document::Kind::Text &&
               (size_t)gtk_text_buffer_get_char_count(d->buffer()) == gBigSize;
    });
    MCGuiStep("the main loop kept running through the read; the text is the file's", [] {
        g_source_remove(gTickId);
        MCGuiNote("main loop: %d ticks, the longest gap %.1f ms (the blocking read: %.1f ms)", gTicks, gMaxGapMs,
                  gBlockingMs);
        GCHECK(gTicks > 20);
        GCHECK(gMaxGapMs < gBlockingMs);
        GCHECK(gMaxGapMs < 400);
        Document* d = tabOf(gBig);
        GCHECK(d && !d->dirty() && d->remote());
        if (d) {
            GCHECK(d->canSave());
            GCHECK(!d->diskStamp().exists);
            GCHECK_EQ_STR(textOf(d).substr(0, 40), "line 0 of the big remote file, with some");
        }
    });
    MCGuiStep("a tab closed while its file is read", [] {
        Editor* e = remoteWindow().editor;
        const int tabs = e->tabCount();
        gTabsBefore = tabs;
        e->closeTab(tabOf(gBig));
        GCHECK(tabOf(gBig) == nullptr);
        GCHECK(e->tabCount() == tabs - 1);
        e->openFile(gBig);
        Document* d = tabOf(gBig);
        GCHECK(d && d->loading());
        e->closeTab(d);   // the read is still going: its answer is ignored
        GCHECK(tabOf(gBig) == nullptr);
        GCHECK(e->tabCount() == tabs - 1);
    });
    MCGuiPause(0.5);   // time is the condition: the abandoned read's answers must arrive and be ignored
    MCGuiStep("the window still works after the abandoned read; a file that cannot be read says so", [] {
        Editor* e = remoteWindow().editor;
        GCHECK(e->tabCount() == gTabsBefore - 1);
        e->openFile(gFile);
        GCHECK(tabOf(gFile) != nullptr);
        std::ofstream(gFolder + "/binary.dat", std::ios::binary) << std::string("\x00\x01\x02\xff\xfe", 5);
        e->openFile(gFolder + "/binary.dat");
    });
    MCGuiWait("a message in the tab, as before", 20, [] {
        Document* d = tabOf(gFolder + "/binary.dat");
        return d && !d->loading() && d->kind() == Document::Kind::Message;
    });
    MCGuiStep("the message's words; the big file and the binary one closed", [] {
        Editor* e = remoteWindow().editor;
        Document* d = tabOf(gFolder + "/binary.dat");
        GCHECK(d && textOf(d).find("Could not open") != std::string::npos);
        if (d) e->closeTab(d);
        e->openFile(gFile);
    });
    MCGuiWait("notes.txt shown again after the big file", 10, [] { return remoteWindow().editor->currentPath() == gFile; });

    // ---- viewers over SSH: copies read through the host (the Mac's #348)
    MCGuiStep("a picture in a folder, a PDF, a CSV, a JSON, a page with pictures, a database, a sound, a huge file", [] {
        g_mkdir_with_parents((gFolder + "/pics").c_str(), 0755);
        writePng(gFolder + "/pics/pic.png", 37, 23);
        std::ofstream(gFolder + "/doc.pdf", std::ios::binary) << pdfOf(3);
        std::ofstream(gFolder + "/table.csv") << "name,qty\napple,3\npear,5\n";
        std::ofstream(gFolder + "/data.json") << "{\"a\": [1, 2, 3], \"b\": {\"c\": true}}\n";
        writePng(gFolder + "/pics/shown.png", 20, 10);
        writePng(rp(gFolder) + "-outside.png", 8, 8);
        std::ofstream(gFolder + "/page.md") << "# A page\n\n![inside](pics/shown.png)\n\n![outside](" << rp(gFolder)
                                           << "-outside.png)\n\n![away](../nothing.png)\n";
        std::ofstream(gFolder + "/x.db", std::ios::binary) << std::string("SQLite format 3\0", 16) << std::string(4080, '\0');
        std::ofstream(gFolder + "/a.mp3", std::ios::binary) << std::string(2048, 'x');
        if (FILE* f = fopen((gFolder + "/huge.dat").c_str(), "wb")) {
            fclose(f);
            GCHECK(truncate((gFolder + "/huge.dat").c_str(), (off_t)65 * 1024 * 1024 + 10) == 0);
        }
        remoteWindow().editor->openFile(gFolder + "/pics/pic.png");
        GCHECK(tabOf(gFolder + "/pics/pic.png") != nullptr);
    });
    MCGuiWait("the picture shown from a copy: 37 by 23, the tab on the remote path", 30, [] {
        const MCGuiAppWindow w = remoteWindow();
        Document* d = tabOf(gFolder + "/pics/pic.png");
        return d && !d->loading() && d->kind() == Document::Kind::Media && w.editor->media() &&
               w.editor->media()->kind() == MediaView::Kind::Image && w.editor->media()->imageWidth() == 37;
    });
    MCGuiStep("the copy: 0600 in a 0700 folder of the window's; the tab, title and no stamp stay remote", [] {
        const MCGuiAppWindow w = remoteWindow();
        Document* d = tabOf(gFolder + "/pics/pic.png");
        RemoteCopies* c = w.editor->remoteCopies();
        GCHECK(c != nullptr);
        if (!c || !d) return;
        gCopies = c->folder();
        GCHECK(!gCopies.empty());
        GCHECK(gCopies.rfind(RemoteCopies::root() + "/w", 0) == 0);
        GCHECK(modeIs(RemoteCopies::root(), 0700));
        GCHECK(modeIs(gCopies, 0700));
        GCHECK(w.editor->media()->imageHeight() == 23);
        GCHECK(d->showsCopy());
        GCHECK(d->viewerPath().rfind(gCopies + "/", 0) == 0);
        GCHECK(d->viewerPath() != d->path());
        GCHECK(g_str_has_suffix(d->viewerPath().c_str(), "/pic.png"));
        GCHECK(modeIs(d->viewerPath(), 0600));
        GCHECK(modeIs(gCopies + "/pics", 0700));
        GCHECK_EQ_STR(d->path(), gFolder + "/pics/pic.png");
        GCHECK(!d->diskStamp().exists);
        GCHECK(titleOf(w).find("pic.png") != std::string::npos);
        GCHECK(alertText().empty());
        GCHECK(c->refreshes == 0);
    });
    MCGuiStep("the picture rewritten on the host at 50 by 40", [] {
        writePng(gFolder + "/pics/pic.png", 50, 40);
    });
    MCGuiWait("shown again from the host's notice", 30, [] {
        const MCGuiAppWindow w = remoteWindow();
        return w.editor->remoteCopies() && w.editor->remoteCopies()->refreshes >= 1 && w.editor->media() &&
               w.editor->media()->imageWidth() == 50 && w.editor->media()->imageHeight() == 40;
    });
    // A picture of a deleted file stays, marked, and is not unsaved.
    MCGuiStep("a second picture opened", [] {
        writePng(gFolder + "/pics/del.png", 12, 9);
        remoteWindow().editor->openFile(gFolder + "/pics/del.png");
    });
    MCGuiWait("it is shown", 30, [] {
        Document* d = tabOf(gFolder + "/pics/del.png");
        return d && !d->loading() && d->kind() == Document::Kind::Media && remoteWindow().editor->media() &&
               remoteWindow().editor->media()->imageWidth() == 12;
    });
    deletePermanently("/pics/del.png");
    MCGuiWait("deleted on the host; its tab stays, marked, not unsaved", 20, [] {
        return !g_file_test((gFolder + "/pics/del.png").c_str(), G_FILE_TEST_EXISTS) &&
               markedDeleted(tabOf(gFolder + "/pics/del.png"), false);
    });
    MCGuiStep("the PDF opened", [] { remoteWindow().editor->openFile(gFolder + "/doc.pdf"); });
    MCGuiWait("three pages from a copy", 30, [] {
        const MCGuiAppWindow w = remoteWindow();
        Document* d = tabOf(gFolder + "/doc.pdf");
        return d && !d->loading() && d->kind() == Document::Kind::Media && w.editor->media() &&
               w.editor->media()->kind() == MediaView::Kind::Pdf && w.editor->media()->pageCount() == 3;
    });
    MCGuiStep("the CSV opened", [] { remoteWindow().editor->openFile(gFolder + "/table.csv"); });
    MCGuiWait("its table", 30, [] {
        Document* d = tabOf(gFolder + "/table.csv");
        return d && !d->loading() && d->kind() == Document::Kind::Text && remoteWindow().editor->showsTable();
    });
    MCGuiStep("the JSON opened", [] { remoteWindow().editor->openFile(gFolder + "/data.json"); });
    MCGuiWait("its outline", 30, [] {
        Document* d = tabOf(gFolder + "/data.json");
        return d && !d->loading() && d->kind() == Document::Kind::Text && remoteWindow().editor->showsOutline();
    });
    MCGuiStep("the Markdown page opened", [] { remoteWindow().editor->openFile(gFolder + "/page.md"); });
    MCGuiWait("its picture inside the folder shown, from a copy, once it was fetched", 30, [] {
        Document* d = tabOf(gFolder + "/page.md");
        if (!d || d->loading() || !d->showsPreview() || !remoteWindow().editor->inPreview()) return false;
        for (const Markdown::Embed& e : d->pageInfo().embeds)
            if (e.widget && e.width == 20 && e.height == 10) return true;
        return false;
    });
    MCGuiStep("only that picture: the one outside the folder and the one by .. stay their alt text", [] {
        Document* d = tabOf(gFolder + "/page.md");
        int pictures = 0;
        if (d)
            for (const Markdown::Embed& e : d->pageInfo().embeds)
                if (e.widget) pictures++;
        GCHECK(pictures == 1);
        RemoteCopies* c = remoteWindow().editor->remoteCopies();
        GCHECK(c && c->hasCopyOf(gFolder + "/pics/shown.png"));
        if (c) GCHECK(c->localPathOf(gFolder + "/pics/shown.png").rfind(gCopies + "/", 0) == 0);
        GCHECK(c && !c->hasCopyOf(rp(gFolder) + "-outside.png"));
    });
    MCGuiStep("the database, the sound and the huge file opened", [] {
        remoteWindow().editor->openFile(gFolder + "/x.db");
        remoteWindow().editor->openFile(gFolder + "/a.mp3");
        remoteWindow().editor->openFile(gFolder + "/huge.dat");
    });
    MCGuiWait("the three read", 60, [] {
        for (const char* n : {"/x.db", "/a.mp3", "/huge.dat"}) {
            Document* d = tabOf(gFolder + n);
            if (!d || d->loading()) return false;
        }
        return true;
    });
    MCGuiStep("the database in its viewer from a copy, the sound opened without an alert, the huge file's note and no copy", [] {
        Document* db = tabOf(gFolder + "/x.db");
        GCHECK(db && db->kind() == Document::Kind::Database && db->showsCopy());
        Document* snd = tabOf(gFolder + "/a.mp3");
        GCHECK(snd && (snd->kind() == Document::Kind::Media || snd->kind() == Document::Kind::Message));
        Document* big = tabOf(gFolder + "/huge.dat");
        GCHECK(big && big->kind() == Document::Kind::Message);
        if (big) {
            GCHECK(textOf(big).find("too large to open over SSH") != std::string::npos);
            GCHECK(!big->showsCopy());
        }
        RemoteCopies* c = remoteWindow().editor->remoteCopies();
        GCHECK(c && !c->hasCopyOf(gFolder + "/huge.dat"));
        GCHECK(alertText().empty());
    });
    MCGuiStep("the viewers' tabs closed", [] {
        Editor* e = remoteWindow().editor;
        for (const char* n : {"/pics/pic.png", "/doc.pdf", "/table.csv", "/data.json", "/page.md", "/x.db", "/a.mp3", "/huge.dat"})
            if (Document* d = tabOf(gFolder + n)) e->closeTab(d);
        e->openFile(gFile);
    });
    MCGuiWait("notes.txt shown again after the viewers", 10, [] { return remoteWindow().editor->currentPath() == gFile; });

    // ---- a terminal in the host's shell
    MCGuiStep("a terminal", [] {
        Terminal* t = remoteWindow().terminal;
        GCHECK(t != nullptr);
        if (t) t->focus();
        gSent = 0;
    });
    // The parent's name as ps gives it: the host itself; the variable is the
    // stand-in's, not this process's.
    MCGuiWait("the terminal runs in the host's shell and environment", 40, [] {
        return runUntil("echo \"remote-$SSH_STANDIN-$((6*7))\" \"parent-$(basename \"$(ps -o comm= -p $PPID)\")\"",
                        "remote-yes-42 parent-mutible");
    });

    // ---- the remote shell's own integration, set up by its host: the marks
    // are believed like a local shell's. The login shell here is bash (zsh,
    // where installed, would be the same through the same code); the stand-in
    // runs this machine's binary, so the host finds the scripts beside it.
    MCGuiWait("the remote shell's prompt is marked", 30, [] {
        Terminal* t = remoteWindow().terminal;
        return t && t->shellState().known && t->shellState().atPrompt && !t->shellState().busy;
    });
    MCGuiStep("marked: a prompt counted, no status yet needed; sleep 2 typed", [] {
        Terminal* t = remoteWindow().terminal;
        GCHECK(t && t->shellState().prompts >= 1 && t->shellState().started == t->shellState().done);
        if (!t) return;
        const std::string line = "sleep 2\n";
        vte_terminal_feed_child(VTE_TERMINAL(t->vteWidget()), line.c_str(), (gssize)line.size());
    });
    MCGuiWait("busy with the command's text", 10, [] {
        Terminal* t = remoteWindow().terminal;
        return t && t->shellState().busy && t->shellState().command == "sleep 2" && t->busy();
    });
    MCGuiWait("idle again at the prompt, status 0", 15, [] {
        Terminal* t = remoteWindow().terminal;
        return t && t->shellState().atPrompt && !t->shellState().busy && t->shellState().status == 0 &&
               t->shellState().command.empty();
    });
    MCGuiStep("false typed", [] {
        Terminal* t = remoteWindow().terminal;
        GCHECK(t != nullptr);
        if (!t) return;
        const std::string line = "false\n";
        vte_terminal_feed_child(VTE_TERMINAL(t->vteWidget()), line.c_str(), (gssize)line.size());
    });
    MCGuiWait("the exit status 1 is seen", 10, [] {
        Terminal* t = remoteWindow().terminal;
        return t && t->shellState().atPrompt && t->shellState().status == 1;
    });

    // ---- the lasting host: which process holds the shell
    MCGuiStep("the shell's ids", [] { gSent = 0; });
    MCGuiWait("the shell's pid and its parent's, the lasting host", 40, [] {
        Terminal* t = remoteWindow().terminal;
        if (!t) return false;
        if (!runUntil("MARK=kept; echo \"ids-$$-$PPID-end\"", "-end")) {
            // The echoed line holds the variables unexpanded; wait for digits.
        }
        const std::string screen = t->recentText(40);
        const std::size_t at = screen.rfind("ids-");
        if (at == std::string::npos) return false;
        int shell = 0, parent = 0;
        char tail[8] = {0};
        if (std::sscanf(screen.c_str() + at, "ids-%d-%d-%7s", &shell, &parent, tail) < 3) return false;
        gShell = shell;
        gLasting = parent;
        return shell > 0 && parent > 0;
    });
    MCGuiStep("the shell's parent is a detached host of its own, not the connection's relay", [] {
        MCGuiNote("shell %d, lasting host %d, relay %d", gShell, gLasting, gHostA);
        GCHECK(gLasting > 0 && gLasting != gHostA && !gone(gLasting));
        // Its socket is in the lasting folder (this world's temporary folder).
        const std::string name = Shared::hostSocketName(gFolder);
        gSocketOfLasting = SessionLink::lastingSocketFolder() + "/" + name;
        GCHECK(g_file_test(gSocketOfLasting.c_str(), G_FILE_TEST_EXISTS));
        GCHECK(gSocketOfLasting.rfind("/tmp/mcgui-", 0) == 0);
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+end");
        MCGuiType("before the drop\n");
    });
    MCGuiWait("typed, unsaved", 10, [] {
        Document* d = tabOf(gFile);
        return d && d->dirty() && textOf(d) == "first line\ntyped over ssh\nbefore the drop\n";
    });

    // ---- the connection drops; the stand-in then refuses, so the window is
    // seen trying
    MCGuiStep("the connection drops, and ssh is refused for a while", [] {
        GCHECK(!remoteWindow().editor->sessionLink()->lost());
        gDocId = tabOf(gFile)->id();
        MCGuiWriteFile(gBlock, "x");
        gShownBefore = ConnectWindow::shownCount();
        // The stand-in leads its own process group (the spawn's session): the
        // relay goes with it, but not the lasting host (a session of its own).
        if (gHostA > 0) kill(-gHostA, SIGKILL);
    });
    MCGuiWait("the window says it is reconnecting, with no Reconnect button", 20, [] {
        const MCGuiAppWindow w = remoteWindow();
        if (!w.editor || !w.editor->sessionLink()->lost() || !w.autoReconnect) return false;
        GtkWidget* b = MCGuiFindButton(w.statusBar, "Reconnect");
        if (statusText().find("Reconnecting; your text is kept here meanwhile") != std::string::npos) gSawNote = true;
        return titleOf(w).find("(reconnecting)") != std::string::npos && (!b || !gtk_widget_get_visible(b));
    });
    MCGuiStep("the lasting host and its shell run on; the text takes typing", [] {
        GCHECK(!gone(gLasting) && !gone(gShell));
        GCHECK(gSawNote);   // the status bar said so
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+end");
        MCGuiType("while away\n");
    });
    MCGuiWait("typed while away", 10, [] {
        Document* d = tabOf(gFile);
        return d && d->dirty() && textOf(d) == "first line\ntyped over ssh\nbefore the drop\nwhile away\n";
    });
    MCGuiWait("two tries made and refused, still reconnecting", 30, [] {
        const MCGuiAppWindow w = remoteWindow();
        return w.reconnectAttempt && *w.reconnectAttempt >= 2 && w.autoReconnect &&
               titleOf(w).find("(reconnecting)") != std::string::npos;
    });
    MCGuiStep("ssh works again", [] { unlink(gBlock.c_str()); });
    MCGuiWait("connected by itself, to the same host", 40, [] {
        Document* d = tabOf(gFile);
        const MCGuiAppWindow w = remoteWindow();
        return w.editor && !w.editor->sessionLink()->lost() && d && d->hostSavesFile() && !w.autoReconnect &&
               titleOf(w).find("(reconnecting)") == std::string::npos &&
               titleOf(w).find("(disconnected)") == std::string::npos;
    });
    MCGuiStep("the document is the host's own: its id, its text with what was typed away", [] {
        gHostB = standInPid();
        GCHECK(gHostB > 0 && gHostB != gHostA);
        GCHECK(gone(gHostA));
        GCHECK(ConnectWindow::shownCount() == gShownBefore);   // the tries by themselves showed no window
        GCHECK(!gone(gLasting));   // the same host
        Document* d = tabOf(gFile);
        GCHECK(d && d->dirty());
        GCHECK(d && d->id() == gDocId);   // taken up again, not opened anew
        GCHECK_EQ_STR(textOf(d), "first line\ntyped over ssh\nbefore the drop\nwhile away\n");
        GCHECK_EQ_STR(remoteWindow().editor->sessionLink()->checkDocuments({{d->id(), textOf(d)}}), "");
        GCHECK(statusText().find("your files, undo and terminals are as they were") != std::string::npos);
        gSent = 0;
    });
    MCGuiWait("the terminal is the same shell (its variable, pid and parent)", 40, [] {
        return runUntil("echo \"same-$MARK-$$-$PPID-done\"",
                        "same-kept-" + std::to_string(gShell) + "-" + std::to_string(gLasting) + "-done");
    });
    // The marks stay believed: the attaching terminal found its nonce and
    // shell by the link's key and the terminal's id (remoteMarks).
    MCGuiWait("after the reconnect the prompt is still marked", 20, [] {
        Terminal* t = remoteWindow().terminal;
        return t && t->shellState().known && t->shellState().atPrompt && !t->shellState().busy;
    });
    MCGuiStep("(exit 3) typed at the re-attached terminal", [] {
        Terminal* t = remoteWindow().terminal;
        GCHECK(t != nullptr);
        if (!t) return;
        const std::string line = "(exit 3)\n";
        vte_terminal_feed_child(VTE_TERMINAL(t->vteWidget()), line.c_str(), (gssize)line.size());
    });
    MCGuiWait("the exit status 3 is seen after the reconnect", 15, [] {
        Terminal* t = remoteWindow().terminal;
        return t && t->shellState().atPrompt && !t->shellState().busy && t->shellState().status == 3;
    });
    MCGuiStep("Ctrl+S saves it through the new connection", [] {
        MCGuiSetKeyWindow(nullptr);
        gtk_widget_grab_focus(remoteWindow().editor->textView());
        MCGuiKey("ctrl+s");
    });
    MCGuiWait("saved by the host", 10, [] {
        Document* d = tabOf(gFile);
        return readFile(gFile) == "first line\ntyped over ssh\nbefore the drop\nwhile away\n" && d && !d->dirty();
    });

    // ---- a host that never comes back: the tries run out, Reconnect shows
    MCGuiStep("the connection drops again, ssh refused for good", [] {
        MCGuiWriteFile(gBlock, "x");
        if (gHostB > 0) kill(-gHostB, SIGKILL);
    });
    MCGuiWait("trying again", 20, [] {
        const MCGuiAppWindow w = remoteWindow();
        return w.editor && w.editor->sessionLink()->lost() && w.autoReconnect;
    });
    MCGuiStep("the schedule is the core's; the last try's turn comes", [] {
        GCHECK(Shared::reconnectDelayMs(0) == 500 && Shared::reconnectDelayMs(1) == 1000);
        GCHECK(Shared::reconnectDelayMs(6) == 30000 && Shared::reconnectDelayMs(Shared::kReconnectAttempts - 1) == 30000);
        GCHECK(Shared::reconnectDelayMs(Shared::kReconnectAttempts) == -1);
        // The tries so far set to all but the last: the next one is a real
        // try, refused, and then none is left.
        const MCGuiAppWindow w = remoteWindow();
        if (w.reconnectAttempt) *w.reconnectAttempt = Shared::kReconnectAttempts - 1;
    });
    MCGuiWait("the tries run out: disconnected, Reconnect shows, its words", 60, [] {
        const MCGuiAppWindow w = remoteWindow();
        GtkWidget* b = w.editor ? MCGuiFindButton(w.statusBar, "Reconnect") : nullptr;
        return w.editor && !w.autoReconnect && b && gtk_widget_get_visible(b) &&
               titleOf(w).find("(disconnected)") != std::string::npos &&
               statusText().find("Could not reconnect to standin:") == 0;
    });
    MCGuiStep("ssh works but slowly; Reconnect, by the user", [] {
        MCGuiNote("status: %s", statusText().c_str());
        GCHECK(!gone(gLasting));   // the host kept waiting
        GCHECK(ConnectWindow::shownCount() == gShownBefore);   // all the tries by themselves: none
        unlink(gBlock.c_str());
        MCGuiWriteFile(gSlow, "x");
        unlink(gPidFile.c_str());
        MCGuiSetKeyWindow(nullptr);
        MCGuiClick(MCGuiFindButton(remoteWindow().statusBar, "Reconnect"));
    });
    MCGuiWait("Reconnect says so in the status bar, with Stop; no connecting window", 20, [] {
        GtkWidget* stop = MCGuiFindButton(remoteWindow().statusBar, "Stop");
        return standInPid() > 0 && stop && gtk_widget_get_visible(stop) &&
               statusText().find("Reconnecting to standin:") == 0;
    });
    MCGuiStep("no window was shown for it; ssh is running; Stop", [] {
        GCHECK(ConnectWindow::shownCount() == gShownBefore);
        GCHECK(ConnectWindow::pending().empty());
        GtkWidget* r = MCGuiFindButton(remoteWindow().statusBar, "Reconnect");
        GCHECK(!r || !gtk_widget_get_visible(r));
        gCancelledPid = standInPid();
        GCHECK(gCancelledPid > 0 && !gone(gCancelledPid));
        MCGuiSetKeyWindow(nullptr);
        MCGuiClick(MCGuiFindButton(remoteWindow().statusBar, "Stop"));
    });
    MCGuiWait("ssh gone, the window still disconnected with Reconnect shown, Stop hidden", 20, [] {
        const MCGuiAppWindow w = remoteWindow();
        GtkWidget* b = w.editor ? MCGuiFindButton(w.statusBar, "Reconnect") : nullptr;
        GtkWidget* stop = w.editor ? MCGuiFindButton(w.statusBar, "Stop") : nullptr;
        return gone(gCancelledPid) && kill(-gCancelledPid, 0) != 0 && b && gtk_widget_get_visible(b) &&
               (!stop || !gtk_widget_get_visible(stop)) && statusText().find("Stopped connecting to standin:") == 0;
    });
    MCGuiStep("still lost and disconnected, nothing opened or said; Reconnect again", [] {
        GCHECK(remoteWindow().editor->sessionLink()->lost());
        GCHECK(titleOf(remoteWindow()).find("(disconnected)") != std::string::npos);
        GCHECK(alertText().empty());
        GCHECK(ConnectWindow::shownCount() == gShownBefore);
        unlink(gPidFile.c_str());
        MCGuiSetKeyWindow(nullptr);
        MCGuiClick(MCGuiFindButton(remoteWindow().statusBar, "Reconnect"));
    });
    MCGuiWait("trying again, with Stop", 20, [] {
        GtkWidget* stop = MCGuiFindButton(remoteWindow().statusBar, "Stop");
        return standInPid() > 0 && stop && gtk_widget_get_visible(stop);
    });
    MCGuiStep("Esc in the window", [] {
        gCancelledPid = standInPid();
        GCHECK(gCancelledPid > 0 && !gone(gCancelledPid));
        MCGuiSetKeyWindow(nullptr);
        MCGuiKey("escape");
    });
    MCGuiWait("Esc stopped it too: ssh gone, Reconnect shown", 20, [] {
        const MCGuiAppWindow w = remoteWindow();
        GtkWidget* b = w.editor ? MCGuiFindButton(w.statusBar, "Reconnect") : nullptr;
        return gone(gCancelledPid) && kill(-gCancelledPid, 0) != 0 && b && gtk_widget_get_visible(b) &&
               statusText().find("Stopped connecting to standin:") == 0;
    });
    MCGuiStep("Reconnect a third time, slow no more", [] {
        GCHECK(remoteWindow().editor->sessionLink()->lost());
        GCHECK(ConnectWindow::shownCount() == gShownBefore);
        unlink(gSlow.c_str());
        unlink(gPidFile.c_str());
        MCGuiSetKeyWindow(nullptr);
        MCGuiClick(MCGuiFindButton(remoteWindow().statusBar, "Reconnect"));
    });
    MCGuiWait("connected again, to the same host", 30, [] {
        Document* d = tabOf(gFile);
        const MCGuiAppWindow w = remoteWindow();
        return w.editor && !w.editor->sessionLink()->lost() && d && d->hostSavesFile() &&
               titleOf(w).find("(disconnected)") == std::string::npos;
    });
    MCGuiStep("a file made on disk after Reconnect; no connecting window for any of the three", [] {
        GCHECK(ConnectWindow::shownCount() == gShownBefore);
        gHostB = standInPid();
        GCHECK(gHostB > 0 && !gone(gLasting));
        GCHECK(tabOf(gFile) && tabOf(gFile)->id() == gDocId && !tabOf(gFile)->dirty());
        gNoticesBefore = remoteWindow().remoteWs->notices;
        MCGuiWriteFile(gFolder + "/after-reconnect.txt", "x\n");
    });
    MCGuiWait("it appears in the tree, from the new connection", 30, [] {
        return hasRow("after-reconnect.txt", 0) && remoteWindow().remoteWs->notices > gNoticesBefore;
    });
    MCGuiStep("the terminal, still the same shell", [] {
        Terminal* t = remoteWindow().terminal;
        GCHECK(t != nullptr);
        if (t) t->focus();
        gSent = 0;
    });
    MCGuiWait("it runs a command on the host, with its variable", 40, [] {
        return runUntil("echo \"again-$MARK-$((7*8))\"", "again-kept-56");
    });

    // ---- the window closes: its shell and file close on the lasting host, which then ends
    MCGuiStep("the window closes", [] {
        GCHECK(alertText().empty());
        // The deleted files' tabs are unsaved (the Mac's marks): closing the
        // window would ask about them; let them go, unasked.
        remoteWindow().editor->closeAllTabs();
        MCGuiSetKeyWindow(nullptr);
        gtk_window_close(remoteWindow().window);
    });
    MCGuiWait("gone", 15, [] { return remoteWindow().editor == nullptr && MCGuiAppWindows().size() < gWindowsBefore; });
    MCGuiWait("the connection's relay ends with it", 20, [] { return gone(gHostB); });
    MCGuiWait("its shell ended on the host, and the host, with nothing left, ended after its idle time", 90, [] {
        return gone(gShell) && gone(gLasting);
    });
    MCGuiStep("nothing left", [] {
        GCHECK(!gCopies.empty() && !g_file_test(gCopies.c_str(), G_FILE_TEST_EXISTS));   // the window's folder of copies went with it
        if (gHostB > 0 && !gone(gHostB)) kill(-gHostB, SIGKILL);   // the suite's own, by its recorded pid
        if (gLasting > 0 && !gone(gLasting)) kill(gLasting, SIGTERM);
        if (gShell > 0 && !gone(gShell)) kill(gShell, SIGKILL);
        unlink(gSocketOfLasting.c_str());
        unlink(gBlock.c_str());
        EnvLock::envUnset("MUTIBLE_HOST_IDLE_MINUTES");
        EnvLock::envUnset("MUTIBLE_SSH");
        MCGuiSetKeyWindow(nullptr);   // the X focus back on a window that is open
    });

    // ---- (b) the GTK window's own host shares a lasting host that is running for the folder
    MCGuiStep("a lasting host started for another folder, as `mutible host --stdio` starts one", [] {
        const std::string dir = rp(MCGuiScratch()) + "/lasting-shared";
        g_mkdir_with_parents(dir.c_str(), 0700);
        gLastingFolderPath = rp(dir);
        MCGuiWriteFile(gLastingFolderPath + "/shared.txt", "shared\n");
        EnvLock::envSet("MUTIBLE_HOST_IDLE_MINUTES", "0.15");
        std::string why;
        gHostPidB = Shared::startDetached({MCGuiBuildDir() + "/mutible", "host", "--folder", gLastingFolderPath,
                                           "--lasting"},
                                          rp(MCGuiScratch()) + "/lasting-shared.log", &why);
        GCHECK(gHostPidB > 0);
        GCHECK(why.empty());
    });
    MCGuiWait("its socket is in the lasting folder", 20, [] {
        const std::vector<std::string> dirs =
            Shared::withLastingFolder(ControlChannel::socketFolders(), SessionLink::lastingSocketFolder());
        gSocketOfLasting = Shared::findHostSocket(gLastingFolderPath, dirs);
        return !gSocketOfLasting.empty();
    });
    MCGuiStep("MUTIBLE_HOST unset (the default: a host in the app), a window on that folder", [] {
        GCHECK(gSocketOfLasting.rfind(SessionLink::lastingSocketFolder() + "/host-", 0) == 0);
        gHadHost = getenv("MUTIBLE_HOST") != nullptr;
        gHostMode = gHadHost ? getenv("MUTIBLE_HOST") : "";
        EnvLock::envUnset("MUTIBLE_HOST");
        gWindowsBefore = MCGuiAppWindows().size();
        MCGuiOpenWindow(gLastingFolderPath);
        MCGuiSetKeyWindow(nullptr);
    });
    MCGuiStep("it attached to that host over its socket, and made none of its own", [] {
        SessionLink::Link* l = MCGuiApp().editor ? MCGuiApp().editor->sessionLink() : nullptr;
        GCHECK(l != nullptr);
        if (!l) return;
        MCGuiNote("link kind %d, socket %s", (int)l->kind(), l->socketPath().c_str());
        GCHECK(l->kind() == SessionLink::Link::Kind::Socket);
        GCHECK_EQ_STR(l->socketPath(), gSocketOfLasting);
        GCHECK(l->startedHost() == 0);   // it started nothing
        GCHECK(l->client().idBase() >= Shared::kIdRange && !l->lost());
        GCHECK(!gone(gHostPidB));
        gtk_window_close(MCGuiApp().window);
    });
    MCGuiWait("the window gone", 10, [] { return MCGuiAppWindows().size() == gWindowsBefore; });
    MCGuiStep("a folder with no lasting host keeps the default: a host in the app", [] {
        const std::string dir = rp(MCGuiScratch()) + "/no-lasting";
        g_mkdir_with_parents(dir.c_str(), 0700);
        MCGuiOpenWindow(rp(dir));
        MCGuiSetKeyWindow(nullptr);
        SessionLink::Link* l = MCGuiApp().editor ? MCGuiApp().editor->sessionLink() : nullptr;
        GCHECK(l && l->kind() == SessionLink::Link::Kind::InProcess);
        gtk_window_close(MCGuiApp().window);
    });
    MCGuiWait("that window gone", 10, [] { return MCGuiAppWindows().size() == gWindowsBefore; });
    MCGuiStep("the lasting host of this check ended by its pid, its socket removed", [] {
        if (gHadHost) EnvLock::envSet("MUTIBLE_HOST", gHostMode.c_str());
        else EnvLock::envUnset("MUTIBLE_HOST");
        if (gHostPidB > 0 && !gone(gHostPidB)) kill(gHostPidB, SIGTERM);
    });
    MCGuiWait("it ended", 30, [] { return gone(gHostPidB); });
    MCGuiStep("nothing of it left", [] {
        unlink(gSocketOfLasting.c_str());
        EnvLock::envUnset("MUTIBLE_HOST_IDLE_MINUTES");
        MCGuiSetKeyWindow(nullptr);
        MCGuiFocusKeyWindow();
    });
}
