// FontSizesSuite.cpp — the panels' font sizes (`./build/mutible-guitest
// font_sizes`; settings.conf's workbench.font-size and tree., git.,
// search., agents., processes., problems., palette., hints., statusbar. and
// tabs.font-size, Settings::fontSize; ThemeCss.h's fontSizeRules, HANDOFF
// item 183). The owner's (2026-11-30): "the Agents panel uses a tiny font
// size compared to the other panels".
//
// Run at the owner's desktop: Ubuntu Sans 11 with GNOME's text scaling of
// 1.356, which reaches GTK as gtk-xft-dpi (130 dpi), both put back at the
// end. Every size is measured as drawn, from the widget's Pango context
// (what the CSS resolved to; HintsColumns' own points for the hints), never
// from the stylesheet's text:
//   - with nothing set, an Agents session row's label is the size of a tree
//     row's, and so are Source Control, Processes, Problems, Find in Folder,
//     the palette and the tab titles; the status bar is 0.92 of it; the
//     hints are the desktop's size at the editor's zoom;
//   - each key alone, written to the file while the app runs, changes its
//     own element to that many points and leaves the others as they were
//     (the side panels, the Problems list, the status bar and the tabs are
//     looked at for every key; the palette, Find in Folder and the hints for
//     their own and the shared phases below);
//   - workbench.font-size moves every element; an element's own key beats
//     it; `auto` on every key puts every element back;
//   - Source Control's drawn rows grow with git.font-size (a row's height);
//   - the Evidence page, which the Agents panel opens, follows
//     agents.font-size whole (EvidencePage::kCssClass, HANDOFF item 184):
//     with nothing set its text is the desktop's size and its title GTK's
//     title-3 of it, as before it had a key; in every phase above, its
//     title, a line of the final message and a command's line are laid out
//     at agents.font-size's points and no other key's but
//     workbench.font-size's (the runs' widths and heights from the text
//     view's own layout, the title's from its label's).
// Pictures (MC_GUI_SNAPSHOTS): fonts-tree, fonts-git, fonts-agents,
// fonts-processes, fonts-evidence, fonts-palette, fonts-search and
// fonts-hints, at the default sizes, for judging the proportions by eye;
// fonts-evidence-agents-20 at agents.font-size = 20.
#include "Harness.h"

#include "AgentsPanel.h"
#include "AppSeam.h"
#include "Editor.h"
#include "EvidencePage.h"
#include "FileTree.h"
#include "FontPx.h"
#include "GitPanel.h"
#include "HintsColumns.h"
#include "PalettePanel.h"
#include "ProblemsPanel.h"
#include "ProcessesPanel.h"
#include "Search.h"
#include "Settings.h"
#include "TabStrip.h"
#include "Zoom.h"

#include <glib/gstdio.h>

#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace {

const char* kBase = "lsp.enabled = false\n";
const char* kAgentRow = "Placeholder request for the main session.";

// The first kKeys are an element each, with a key of its own; the Evidence
// page's title and text, after them, are agents.font-size's too.
enum El { kTree, kGit, kAgents, kProcesses, kProblems, kStatus, kTabs, kPalette, kSearch, kHints,
          kEvTitle, kEvText, kEls };
const int kKeys = kEvTitle;
const char* kNames[kEls] = {"tree",      "git",     "agents",         "processes",
                            "problems",  "statusbar", "tabs",         "palette",
                            "search",    "hints",   "evidence title", "evidence text"};
const FontElement kElement[kEls] = {
    FontElement::Tree,     FontElement::Git,       FontElement::Agents,  FontElement::Processes,
    FontElement::Problems, FontElement::Statusbar, FontElement::Tabs,    FontElement::Palette,
    FontElement::Search,   FontElement::Hints,     FontElement::Agents,  FontElement::Agents};
bool popup(El e) { return e == kPalette || e == kSearch || e == kHints; }

std::string gOldSettings, gOldProjects, gOldTmp;
bool gHadProjects = false, gHadTmp = false, gOpenedProblems = false;
gchar* gOldFont = nullptr;
int gOldDpi = -1;
double gBase[kEls] = {};   // px with nothing set, measured in the first pass
int gGitRowBefore = 0;

// The Evidence page, over a transcript of its own: a request, one command,
// a one-line final message.
std::shared_ptr<EvidencePage> gEvidence;
std::string gEvPath;
const char* kEvMessage = "Every panel reads at one size now.";
const char* kEvCommand = "git status --short";

std::string F() { return MCGuiProjectFile("fonts.txt"); }
// A name far wider than the sidebar.
std::string Long() {
    return MCGuiProjectFile("a-name-much-longer-than-the-sidebar-is-wide-so-that-its-row-is-too.txt");
}
GtkAdjustment* treeSideways() {
    return gtk_scrolled_window_get_hadjustment(GTK_SCROLLED_WINDOW(MCGuiApp().tree->widget()));
}
std::string replaceAll(std::string s, const std::string& from, const std::string& to) {
    for (size_t at = 0; (at = s.find(from, at)) != std::string::npos; at += to.size())
        s.replace(at, from.size(), to);
    return s;
}

double dpi() {
    int x = -1;
    g_object_get(gtk_settings_get_default(), "gtk-xft-dpi", &x, nullptr);
    return x > 0 ? x / 1024.0 : 96;
}
double pointsPx(double pt) { return pt * dpi() / 72.0; }

// The first drawing area on screen under `root` (Source Control's rows).
GtkWidget* drawnRow(GtkWidget* root) {
    for (GtkWidget* c = gtk_widget_get_first_child(root); c; c = gtk_widget_get_next_sibling(c)) {
        if (GTK_IS_DRAWING_AREA(c) && MCGuiOnScreen(c)) return c;
        if (GtkWidget* d = drawnRow(c)) return d;
    }
    return nullptr;
}

// The label under `root` whose text holds `text` (an Agents row's title,
// after its disclosure triangle), on screen unless `anywhere`.
GtkWidget* labelHolding(GtkWidget* root, const char* text, bool anywhere = false) {
    for (GtkWidget* c = gtk_widget_get_first_child(root); c; c = gtk_widget_get_next_sibling(c)) {
        if (GTK_IS_LABEL(c) && strstr(gtk_label_get_text(GTK_LABEL(c)), text) &&
            (anywhere || MCGuiOnScreen(c)))
            return c;
        if (GtkWidget* l = labelHolding(c, text, anywhere)) return l;
    }
    return nullptr;
}

// The Agents panel's session row scrolled into view, as a reader scrolls to
// it: the forecast above it shares its scroll and, at a large font, fills
// the panel (AgentsPanel.cpp).
void revealAgentRow() {
    const MCGuiAppWindow w = MCGuiApp();
    if (!w.agentsShown || !w.agents) return;
    GtkWidget* l = labelHolding(w.agents->widget(), kAgentRow, true);
    GtkWidget* port = l ? gtk_widget_get_ancestor(l, GTK_TYPE_VIEWPORT) : nullptr;
    if (port && !MCGuiOnScreen(l)) gtk_viewport_scroll_to(GTK_VIEWPORT(port), l, nullptr);
}

EvidencePage* evidence() {
    const MCGuiAppWindow w = MCGuiApp();
    auto* p = w.editor ? dynamic_cast<EvidencePage*>(w.editor->currentPage()) : nullptr;
    return p && p->loaded() && MCGuiOnScreen(p->widget()) ? p : nullptr;
}
GtkWidget* evidenceTitle() {
    EvidencePage* p = evidence();
    std::function<GtkWidget*(GtkWidget*)> find = [&](GtkWidget* root) -> GtkWidget* {
        for (GtkWidget* c = gtk_widget_get_first_child(root); c; c = gtk_widget_get_next_sibling(c)) {
            if (GTK_IS_LABEL(c) && gtk_widget_has_css_class(c, "title-3")) return c;
            if (GtkWidget* l = find(c)) return l;
        }
        return nullptr;
    };
    return p ? find(p->widget()) : nullptr;
}

// What GTK laid out of the Evidence page: the width of a run's first `n`
// characters and the height of its line, from the text view's own layout
// (zero while the run is not there or not on one line); the title's height
// from its label's layout.
struct Drawn {
    int msgW = 0, msgH = 0, cmdW = 0, cmdH = 0, titleH = 0;
    bool ok() const { return msgW > 0 && msgH > 0 && cmdW > 0 && cmdH > 0 && titleH > 0; }
};
Drawn gDrawn0;   // with nothing set
void drawnRun(const char* text, int n, int* w, int* h) {
    *w = *h = 0;
    EvidencePage* p = evidence();
    if (!p) return;
    GtkTextView* v = GTK_TEXT_VIEW(p->commandsView());
    GtkTextBuffer* b = gtk_text_view_get_buffer(v);
    GtkTextIter start, a, z;
    gtk_text_buffer_get_start_iter(b, &start);
    if (!gtk_text_iter_forward_search(&start, text, GTK_TEXT_SEARCH_TEXT_ONLY, &a, &z, nullptr)) return;
    z = a;
    gtk_text_iter_forward_chars(&z, n);
    GdkRectangle ra, rz;
    gtk_text_view_get_iter_location(v, &a, &ra);
    gtk_text_view_get_iter_location(v, &z, &rz);
    if (rz.y != ra.y) return;
    *w = rz.x - ra.x;
    *h = ra.height;
}
Drawn drawnEvidence() {
    Drawn d;
    drawnRun(kEvMessage, 17, &d.msgW, &d.msgH);   // "Every panel reads"
    drawnRun(kEvCommand, 10, &d.cmdW, &d.cmdH);   // "git status", in the fixed-width font
    if (GtkWidget* t = evidenceTitle()) {
        int tw = 0;
        pango_layout_get_pixel_size(gtk_label_get_layout(GTK_LABEL(t)), &tw, &d.titleH);
    }
    return d;
}

// An element's text size in px as drawn now, or -1 while it is not on show.
double measure(El e) {
    const MCGuiAppWindow w = MCGuiApp();
    switch (e) {
    case kTree: {
        if (w.gitShown || w.agentsShown || w.procsShown) return -1;
        GtkWidget* l = MCGuiTreeRow(F());
        return l ? fontPx(l) : -1;
    }
    case kGit:
        return w.gitShown && w.git && MCGuiOnScreen(w.git->widget()) ? fontPx(w.git->widget()) : -1;
    case kAgents: {
        if (!w.agentsShown || !w.agents) return -1;
        revealAgentRow();   // in a wait, the next look finds it on screen
        GtkWidget* l = labelHolding(w.agents->widget(), kAgentRow);
        return l ? fontPx(l) : -1;
    }
    case kProcesses:
        return w.procsShown && w.procs && MCGuiOnScreen(w.procs->widget())
                   ? fontPx(w.procs->widget()) : -1;
    case kProblems:
        return w.problems && gtk_widget_get_visible(w.problems->widget())
                   ? fontPx(w.problems->widget()) : -1;
    case kStatus: return w.statusLabel ? fontPx(w.statusLabel) : -1;
    case kTabs: {
        GtkWidget* t = w.editor && w.editor->strip() ? w.editor->strip()->titleWidget(0) : nullptr;
        return t ? fontPx(t) : -1;
    }
    case kPalette:
        return w.palette && w.palette->isOpen() ? fontPx(w.palette->box()) : -1;
    case kSearch:
        return w.search && w.search->window() && gtk_widget_get_mapped(w.search->window())
                   ? fontPx(w.search->window()) : -1;
    case kHints:
        return w.hintsPanel && gtk_widget_get_visible(w.hintsPanel) && w.hintsColumns &&
                       w.hintsColumns->points() > 0
                   ? pointsPx(w.hintsColumns->points()) : -1;
    case kEvTitle: {
        GtkWidget* t = evidenceTitle();
        return t ? fontPx(t) : -1;
    }
    // The text view's font, which every run of the page is laid out in: no
    // tag sets a size (the prose's tag sets only its family).
    case kEvText: return evidence() ? fontPx(evidence()->commandsView()) : -1;
    default: return -1;
    }
}

// What a value of `pt` points draws an element at: the hints at the
// editor's zoom, to the half point, as main.cpp lays them out; the
// Evidence page's title at title-3's share of its page's font, as measured
// with nothing set.
double wantPx(El e, double pt) {
    if (e == kHints) pt = std::round(pt * Zoom::previewScale() * 2) / 2;
    if (e == kEvTitle && gBase[kEvText] > 0) return pointsPx(pt) * gBase[kEvTitle] / gBase[kEvText];
    return pointsPx(pt);
}

// The places where the elements show: a side panel each, then the popups.
enum Station { AtTree, AtGit, AtAgents, AtProcesses, AtEvidence, AtPalette, AtSearch, AtHints };
const char* kStationNames[] = {"the tree",    "Source Control", "the Agents panel", "Processes",
                               "the Evidence page", "the palette", "Find in Folder", "the hints"};
std::vector<El> shownAt(Station s) {
    std::vector<El> out = {kProblems, kStatus, kTabs};
    switch (s) {
    case AtTree: out.push_back(kTree); break;
    case AtGit: out.push_back(kGit); break;
    case AtAgents: out.push_back(kAgents); break;
    case AtProcesses: out.push_back(kProcesses); break;
    case AtEvidence: out.push_back(kEvTitle), out.push_back(kEvText); break;
    case AtPalette: out = {kPalette}; break;
    case AtSearch: out = {kSearch}; break;
    case AtHints: out = {kHints}; break;
    }
    return out;
}

void toggleProcesses() {
    g_action_group_activate_action(G_ACTION_GROUP(MCGuiApp().window), "toggleprocesses", nullptr);
}

// Queues showing a station, as the keys do.
void goTo(Station s) {
    MCGuiStep(std::string("to ") + kStationNames[s], [s] {
        const MCGuiAppWindow w = MCGuiApp();
        switch (s) {
        case AtTree:
            if (w.agentsShown) MCGuiKey("ctrl+shift+a");
            else if (w.procsShown) toggleProcesses();
            else if (w.gitShown) MCGuiKey("ctrl+shift+g");
            break;
        case AtGit: if (!w.gitShown) MCGuiKey("ctrl+shift+g"); break;
        case AtAgents: if (!w.agentsShown) MCGuiKey("ctrl+shift+a"); break;
        case AtProcesses: if (!w.procsShown) toggleProcesses(); break;
        case AtEvidence:
            if (!gEvidence) gEvidence = std::make_shared<EvidencePage>(gEvPath, "One size for every panel");
            w.editor->showPage(gEvidence);
            break;
        case AtPalette: MCGuiKey("ctrl+shift+p"); break;
        case AtSearch: MCGuiKey("ctrl+shift+f"); break;
        case AtHints: MCGuiKey("ctrl+shift+h"); break;
        }
    });
    if (s == AtTree) {
        MCGuiWait("the tree on show", 10, [] {
            const MCGuiAppWindow w = MCGuiApp();
            return !w.agentsShown && !w.procsShown && !w.gitShown;
        });
        MCGuiBringTreeRow(F());
    }
}

// Queues closing a popup station, and going back to the file from the
// Evidence page.
void leave(Station s) {
    if (s == AtEvidence) {
        MCGuiStep("back to the file's tab", [] { MCGuiOpenFileKept(F()); });
        MCGuiWait("the file's tab on show", 10, [] {
            const MCGuiAppWindow w = MCGuiApp();
            return w.editor->currentPath() == F() && !w.editor->currentPage();
        });
        return;
    }
    if (s < AtPalette) return;
    MCGuiStep(std::string("close ") + kStationNames[s], [s] {
        const MCGuiAppWindow w = MCGuiApp();
        if (s == AtPalette && w.palette && w.palette->isOpen()) MCGuiKey("escape");
        if (s == AtSearch && w.search && w.search->window())
            gtk_widget_set_visible(w.search->window(), FALSE);
        if (s == AtHints && w.hintsPanel && gtk_widget_get_visible(w.hintsPanel))
            MCGuiKey("ctrl+shift+h");
    });
    MCGuiWait(std::string(kStationNames[s]) + " closed", 10, [s] {
        const MCGuiAppWindow w = MCGuiApp();
        if (s == AtPalette) return !w.palette || !w.palette->isOpen();
        if (s == AtSearch) return !w.search || !w.search->window() ||
                                  !gtk_widget_get_visible(w.search->window());
        return !w.hintsPanel || !gtk_widget_get_visible(w.hintsPanel);
    });
}

using Want = std::function<double(El)>;   // px, read when the check runs

bool matches(El e, const Want& want) {
    const double got = measure(e);
    return got > 0 && std::fabs(got - want(e)) < 0.35;
}

// Whether what GTK laid out of the Evidence page is what `want` asks: each
// run's width and line height, and the title's height, its size with
// nothing set scaled by the font wanted over that size; the same when the
// font is (it is laid out again in the same font), else within 5% for a
// width and 10% for a height, which hinting rounds per glyph and per line.
// The lines name each value when `report` has a phase.
bool drawnMatches(const Want& want, const std::string& report = "") {
    const Drawn d = drawnEvidence(), &d0 = gDrawn0;
    if (!d.ok() || !d0.ok() || gBase[kEvText] <= 0 || gBase[kEvTitle] <= 0) {
        if (!report.empty())
            MCGuiCheck(false, report + ": the Evidence page's runs laid out (" +
                                  std::to_string(d.msgW) + "," + std::to_string(d.cmdW) + "," +
                                  std::to_string(d.titleH) + ")", __FILE__, __LINE__);
        return false;
    }
    const double r = want(kEvText) / gBase[kEvText], rt = want(kEvTitle) / gBase[kEvTitle];
    bool all = true;
    auto one = [&](const char* what, int got, int base, double ratio, double slack) {
        const double w = base * ratio;
        const bool ok = std::fabs(ratio - 1) < 0.01 ? got == base
                                                    : std::fabs(got - w) <= std::max(1.0, w * slack);
        if (!report.empty()) {
            char line[240];
            std::snprintf(line, sizeof line,
                          "%s: the Evidence page's %s laid out at %d px, want %.1f (%d with nothing set)",
                          report.c_str(), what, got, w, base);
            MCGuiCheck(ok, line, __FILE__, __LINE__);
        }
        all = all && ok;
    };
    one("message run's width", d.msgW, d0.msgW, r, 0.05);
    one("message line's height", d.msgH, d0.msgH, r, 0.10);
    one("command run's width", d.cmdW, d0.cmdW, r, 0.05);
    one("command line's height", d.cmdH, d0.cmdH, r, 0.10);
    one("title's height", d.titleH, d0.titleH, rt, 0.10);
    return all;
}

// Queues a visit to every station (the popups when `popups`), waiting at
// each until what shows there is drawn at `want`, then checking it with the
// values printed.
void visitAll(const std::string& phase, const Want& want, bool popups) {
    for (int si = AtTree; si <= AtHints; si++) {
        const Station s = (Station)si;
        if (s >= AtPalette && !popups) break;
        goTo(s);
        MCGuiWait(phase + ": " + kStationNames[s] + " drawn as expected", 10, [s, want] {
            for (El e : shownAt(s))
                if (!matches(e, want)) return false;
            return s != AtEvidence || drawnMatches(want);
        });
        MCGuiStep(phase + ": " + kStationNames[s] + ", each size", [s, want, phase] {
            for (El e : shownAt(s)) {
                const double got = measure(e), w = want(e);
                char what[200];
                std::snprintf(what, sizeof what, "%s at %s: %s drawn at %.2f px, want %.2f",
                              phase.c_str(), kStationNames[s], kNames[e], got, w);
                MCGuiCheck(got > 0 && std::fabs(got - w) < 0.35, what, __FILE__, __LINE__);
            }
            if (s != AtEvidence) return;
            drawnMatches(want, phase);
            if (phase == "agents.font-size = 20")
                MCGuiSnapshot(GTK_WIDGET(MCGuiApp().window), "fonts-evidence-agents-20");
        });
        leave(s);
    }
}




// ---- the window's size (no font key changes it)

int gUsualW = 0, gUsualH = 0;   // the window as the suite found it
int gSearchW = 0, gSearchH = 0; // Find in Folder's window with nothing set
bool gSearchHadReplace = false, gSearchHadDetails = false;
int gWantW = 0, gWantH = 0;     // the size the phase holds it at
gint64 gFrameAt = 0;            // the window's frame count at the last change

GtkWidget* appWindow() { return GTK_WIDGET(MCGuiApp().window); }
gint64 frames() {
    GdkFrameClock* clock = gtk_widget_get_frame_clock(appWindow());
    return clock ? gdk_frame_clock_get_frame_counter(clock) : 0;
}
// What the window needs: its least width, and its least height at its width.
void windowMinimum(int* w, int* h) {
    gtk_widget_measure(appWindow(), GTK_ORIENTATION_HORIZONTAL, -1, w, nullptr, nullptr, nullptr);
    gtk_widget_measure(appWindow(), GTK_ORIENTATION_VERTICAL, gtk_widget_get_width(appWindow()), h,
                       nullptr, nullptr, nullptr);
}

// Queues the window `w` by `h` pixels (0: its usual size).
void resizeWindow(int w, int h) {
    MCGuiStep(w ? "the window " + std::to_string(w) + "x" + std::to_string(h)
                : std::string("the window back to its usual size"), [w, h] {
        gWantW = w ? w : gUsualW, gWantH = w ? h : gUsualH;
        gtk_window_set_default_size(MCGuiApp().window, gWantW, gWantH);
    });
    MCGuiWait("the window that size", 10, [] {
        return gtk_widget_get_width(appWindow()) == gWantW &&
               gtk_widget_get_height(appWindow()) == gWantH;
    });
}

// Queues a check that the window is still the size the phase set, and that
// nothing in it needs more, once a frame was laid out after the last change.
void checkWindow(const std::string& what) {
    // Three frames: the first lays the change out (a size GTK wants then
    // goes to the X server), the next ones come after its answer. A draw is
    // asked for at each look, so the frames come with nothing else to do.
    MCGuiWait(what + ": three frames since", 5, [] {
        gtk_widget_queue_draw(appWindow());
        return frames() >= gFrameAt + 3;
    });
    MCGuiStep(what + ": the window's size", [what] {
        int minW = 0, minH = 0;
        windowMinimum(&minW, &minH);
        const int w = gtk_widget_get_width(appWindow()), h = gtk_widget_get_height(appWindow());
        char line[300];
        std::snprintf(line, sizeof line, "%s: the window %dx%d, needing %dx%d, held at %dx%d",
                      what.c_str(), w, h, minW, minH, gWantW, gWantH);
        if (what.find("nothing set") != std::string::npos || what.find("workbench") != std::string::npos)
            MCGuiNote("%s", line);
        MCGuiCheck(w == gWantW && h == gWantH && minW <= gWantW && minH <= gWantH, line, __FILE__,
                   __LINE__);
    });
}

// Queues a settings write (kBase and `extra`), noting the frame count.
void writeSettings(const std::string& what, const std::string& extra) {
    MCGuiStep(what, [extra] {
        gFrameAt = frames();
        MCGuiSetSettings(std::string(kBase) + extra);
    });
}

// Queues the element `e` shown (its station; the Problems list on) or
// hidden (the tree on show; the Problems list off; the popup closed; the
// Evidence page a tab behind the file's).
void showElement(El e, bool shown) {
    if (e == kEvTitle) {
        MCGuiStep("(the frame count before the change)", [] { gFrameAt = frames(); });
        if (shown) goTo(AtEvidence);
        else leave(AtEvidence);
        return;
    }
    if (e == kProblems) {
        MCGuiStep(std::string("the Problems list ") + (shown ? "on" : "off"), [shown] {
            gFrameAt = frames();
            if (MCGuiApp().problems->shown() != shown) MCGuiApp().problems->toggle(false);
        });
        MCGuiWait("the Problems list as asked", 5, [shown] {
            return (bool)gtk_widget_get_visible(MCGuiApp().problems->widget()) == shown;
        });
        return;
    }
    const Station own = e == kGit ? AtGit : e == kAgents ? AtAgents : e == kProcesses ? AtProcesses
                      : e == kPalette ? AtPalette : e == kSearch ? AtSearch : e == kHints ? AtHints
                      : AtTree;
    // The tree is hidden under the Agents panel; every other element under
    // the tree.
    const Station at = shown ? own : e == kTree ? AtAgents : AtTree;
    MCGuiStep("(the frame count before the change)", [] { gFrameAt = frames(); });
    goTo(at);
}

// Queues closing whatever popup is open.
void closePopups() {
    for (Station s : {AtPalette, AtSearch, AtHints}) leave(s);
}

}  // namespace

MC_GUI_SUITE(font_sizes) {
    // A panel an earlier suite made and hid reads the Claude folders as they
    // were then (AgentsSuite.cpp's first steps): dropped, so the key makes
    // one over this suite's.
    MCGuiStep("no Agents panel left by an earlier suite", [] {
        if (MCGuiApp().agentsShown) MCGuiKey("ctrl+shift+a");
    });
    MCGuiWait("the panel is hidden", 5, [] { return !MCGuiApp().agentsShown; });
    // ---- The tree never scrolls sideways. GTK keeps a list scrolled
    // sideways anchored at its rows' far end: tree_drags' drag autoscroll
    // left the tree 9 px right of 557, and this suite's font change, rows
    // growing to 784 px, carried it to 236, every name out of view (the
    // FLAKY [font_sizes] of 2026-11-30, HANDOFF item 183). Here a name wider
    // than the sidebar, the tree nudged sideways as the drag did, then the
    // font changed below: the names stay in view, the long one shortened.
    MCGuiStep("a name wider than the sidebar", [] { MCGuiWriteFile(Long(), "long\n"); });
    MCGuiBringTreeRow(Long());
    MCGuiStep("the tree nudged 9 px sideways, as a drag's autoscroll did", [] {
        GtkAdjustment* h = treeSideways();
        gtk_adjustment_set_value(h, 9);
        GtkWidget* l = MCGuiTreeRow(Long());
        MCGuiNote("sideways: %.0f of %.0f, a page of %.0f; the long name %d px wide in %d",
                  gtk_adjustment_get_value(h), gtk_adjustment_get_upper(h),
                  gtk_adjustment_get_page_size(h), l ? gtk_widget_get_width(l) : -1,
                  gtk_widget_get_width(MCGuiApp().tree->widget()));
        GCHECK(gtk_adjustment_get_upper(h) <= gtk_adjustment_get_page_size(h));
        GCHECK(gtk_adjustment_get_value(h) == 0);
        GCHECK(l && pango_layout_is_ellipsized(gtk_label_get_layout(GTK_LABEL(l))));
    });
    MCGuiStep("a session, a file, the owner's desktop font and scaling", [] {
        MCGuiDropAgents();
        gOldSettings = MCGuiReadFile(g_getenv("MUTIBLE_SETTINGS"));
        std::string proj = MCGuiProject();
        char buf[4096];
        if (realpath(proj.c_str(), buf)) proj = buf;
        const std::string claude = MCGuiScratch() + "/claude-fonts";
        const std::string fixture = MCGuiBuildDir() + "/../../tests/fixtures/claude/projects/"
                                    "-Users-user-Code-public-minicode/"
                                    "1e1f578c-45c6-4cb5-92e5-84e11a306454.jsonl";
        std::string text = MCGuiReadFile(fixture);
        GCHECK(!text.empty());
        text = replaceAll(text, "/Users/user/Code/public/minicode", proj);
        text = replaceAll(text, "/private/tmp/claude-501", claude + "/tmp");
        MCGuiWriteFile(claude + "/projects/-fonts-proj/1e1f578c-45c6-4cb5-92e5-84e11a306454.jsonl",
                       text);
        g_mkdir_with_parents((claude + "/tmp").c_str(), 0755);
        if (const char* v = g_getenv("MUTIBLE_CLAUDE_PROJECTS")) gHadProjects = true, gOldProjects = v;
        if (const char* v = g_getenv("MUTIBLE_CLAUDE_TMP")) gHadTmp = true, gOldTmp = v;
        EnvLock::envSet("MUTIBLE_CLAUDE_PROJECTS", (claude + "/projects").c_str(), TRUE);
        EnvLock::envSet("MUTIBLE_CLAUDE_TMP", (claude + "/tmp").c_str(), TRUE);
        MCGuiWriteFile(F(), "the panels' font sizes\n");
        // The Evidence page's transcript: a request, a command and its
        // output, a final message of one line.
        auto head = [&](const char* type) {
            return std::string("{\"parentUuid\":null,\"isSidechain\":false,\"type\":\"") + type +
                   "\",\"timestamp\":\"2026-11-30T12:00:00.000Z\",\"cwd\":\"" + proj +
                   "\",\"sessionId\":\"sess-fonts\",\"version\":\"9.9.9\",\"gitBranch\":\"main\",";
        };
        gEvPath = MCGuiScratch() + "/evidence-fonts/sess-fonts.jsonl";
        g_mkdir_with_parents((MCGuiScratch() + "/evidence-fonts").c_str(), 0755);
        std::ofstream(gEvPath, std::ios::trunc)
            << head("user") + "\"message\":{\"role\":\"user\",\"content\":\"Make the panels one size\"}}\n"
            << head("assistant") + "\"message\":{\"id\":\"msg_c0\",\"role\":\"assistant\",\"content\":"
                   "[{\"type\":\"tool_use\",\"id\":\"c0\",\"name\":\"Bash\",\"input\":{\"command\":\"" +
                   std::string(kEvCommand) + "\",\"description\":\"Look at the tree\"}}]}}\n"
            << head("user") + "\"message\":{\"role\":\"user\",\"content\":[{\"tool_use_id\":\"c0\","
                   "\"type\":\"tool_result\",\"content\":\" M linux/src/ThemeCss.cpp\\n\",\"is_error\":false}]}}\n"
            << head("assistant") + "\"message\":{\"id\":\"msg_final\",\"role\":\"assistant\",\"content\":"
                   "[{\"type\":\"text\",\"text\":\"" + std::string(kEvMessage) + "\"}]}}\n";
        GtkSettings* gs = gtk_settings_get_default();
        g_object_get(gs, "gtk-font-name", &gOldFont, "gtk-xft-dpi", &gOldDpi, nullptr);
        g_object_set(gs, "gtk-font-name", "Ubuntu Sans 11", "gtk-xft-dpi",
                     (int)std::lround(96 * 1.3558282208588959 * 1024), nullptr);
        MCGuiSetSettings(kBase);   // the editor's and the terminal's sizes read the font again
        MCGuiOpenFileKept(F());
        gOpenedProblems = !gtk_widget_get_visible(MCGuiApp().problems->widget());
        if (gOpenedProblems) MCGuiApp().problems->toggle(false);
    });
    MCGuiWait("the file's tab and the Problems list", 10, [] {
        const MCGuiAppWindow w = MCGuiApp();
        return w.editor->currentPath() == F() && gtk_widget_get_visible(w.problems->widget());
    });
    MCGuiAsync("the project a git repository, so Source Control has rows", 30,
               [](MCGuiDone done) {
        MCGuiRunProcess({"git", "init", "-q"}, {},
                        [done](int, std::string, std::string) { done(); });
    });

    goTo(AtTree);   // fonts.txt's row on screen, at the new font
    MCGuiBringTreeRow(Long());
    MCGuiStep("after the font change, no sideways scroll and the names in view", [] {
        GtkAdjustment* h = treeSideways();
        MCGuiNote("sideways after the font change: %.0f of %.0f, a page of %.0f",
                  gtk_adjustment_get_value(h), gtk_adjustment_get_upper(h),
                  gtk_adjustment_get_page_size(h));
        GCHECK(gtk_adjustment_get_value(h) == 0);
        GtkWidget* l = MCGuiTreeRow(Long());
        GCHECK(l && pango_layout_is_ellipsized(gtk_label_get_layout(GTK_LABEL(l))));
    });

    // ---- Nothing set: every side panel at the tree's size.
    for (int si = AtTree; si <= AtHints; si++) {
        const Station s = (Station)si;
        goTo(s);
        MCGuiWait(std::string("the default sizes at ") + kStationNames[s], 15, [s] {
            for (El e : shownAt(s))
                if (measure(e) <= 0) return false;
            if (s == AtEvidence) return drawnEvidence().ok();
            // Source Control's rows, once git's status is in, as tall as
            // the font asks (a heading's 1.95 em, a file's 1.65).
            if (s != AtGit) return true;
            GtkWidget* row = drawnRow(MCGuiApp().git->widget());
            return row && gtk_widget_get_height(row) >= (int)std::lround(measure(kGit) * 1.65);
        });
        MCGuiStep(std::string("measured at ") + kStationNames[s], [s] {
            for (El e : shownAt(s)) {
                gBase[e] = measure(e);
                MCGuiNote("default: %s at %.2f px (%.2f pt at %.0f dpi)", kNames[e], gBase[e],
                          gBase[e] * 72 / dpi(), dpi());
            }
            static const char* pictures[] = {"fonts-tree",      "fonts-git",      "fonts-agents",
                                             "fonts-processes", "fonts-evidence", "fonts-palette",
                                             "fonts-search",    "fonts-hints"};
            const MCGuiAppWindow w = MCGuiApp();
            GtkWidget* shot = s == AtSearch ? w.search->window() : GTK_WIDGET(w.window);
            MCGuiSnapshot(shot, pictures[s]);
            if (s == AtGit)
                if (GtkWidget* row = drawnRow(w.git->widget()))
                    gGitRowBefore = gtk_widget_get_height(row);
            if (s == AtSearch) {
                gSearchW = gtk_widget_get_width(w.search->window());
                gSearchH = gtk_widget_get_height(w.search->window());
            }
            if (s == AtEvidence) {
                gDrawn0 = drawnEvidence();
                MCGuiNote("default: the Evidence page's message run %d px wide, its line %d tall; "
                          "the command run %d wide, its line %d; the title %d tall",
                          gDrawn0.msgW, gDrawn0.msgH, gDrawn0.cmdW, gDrawn0.cmdH, gDrawn0.titleH);
            }
        });
        leave(s);
    }
    MCGuiStep("an Agents row as large as a tree row, and the panels with them", [] {
        const double tree = gBase[kTree];
        GCHECK(tree > 0);
        for (El e : {kAgents, kGit, kProcesses, kProblems, kSearch, kPalette, kTabs}) {
            char what[160];
            std::snprintf(what, sizeof what, "%s at %.2f px, the tree at %.2f", kNames[e],
                          gBase[e], tree);
            MCGuiCheck(std::fabs(gBase[e] - tree) < 0.35, what, __FILE__, __LINE__);
        }
        char what[160];
        std::snprintf(what, sizeof what, "the status bar at %.2f px, 0.92 of the tree's %.2f",
                      gBase[kStatus], tree);
        MCGuiCheck(std::fabs(gBase[kStatus] - 0.92 * tree) < 0.35, what, __FILE__, __LINE__);
        std::snprintf(what, sizeof what, "the hints at %.2f px, the desktop's %.2f pt", gBase[kHints],
                      Zoom::desktopPoints());
        MCGuiCheck(std::fabs(gBase[kHints] - wantPx(kHints, Zoom::desktopPoints())) < 0.35, what,
                   __FILE__, __LINE__);
        GCHECK(gGitRowBefore >= 22);
    });
    // As before agents.font-size reached it: the page's root had no size,
    // so its text took the desktop's font and its title GTK's title-3 of
    // it; a plain label and a title-3 one in a window of their own say what
    // those are.
    MCGuiStep("the Evidence page at the sizes it had before its key", [] {
        GtkWidget* win = gtk_window_new();
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        GtkWidget* plain = gtk_label_new("Plain");
        GtkWidget* title = gtk_label_new("Title");
        gtk_widget_add_css_class(title, "title-3");
        gtk_box_append(GTK_BOX(box), plain);
        gtk_box_append(GTK_BOX(box), title);
        gtk_window_set_child(GTK_WINDOW(win), box);
        const double plainPx = fontPx(plain), titlePx = fontPx(title);
        gtk_window_destroy(GTK_WINDOW(win));
        char what[200];
        std::snprintf(what, sizeof what,
                      "the Evidence page's text at %.2f px, a plain label's %.2f, the tree's %.2f",
                      gBase[kEvText], plainPx, gBase[kTree]);
        MCGuiCheck(std::fabs(gBase[kEvText] - plainPx) < 0.35 &&
                       std::fabs(gBase[kEvText] - gBase[kTree]) < 0.35,
                   what, __FILE__, __LINE__);
        std::snprintf(what, sizeof what, "the Evidence page's title at %.2f px, a title-3 label's %.2f",
                      gBase[kEvTitle], titlePx);
        MCGuiCheck(titlePx > plainPx && std::fabs(gBase[kEvTitle] - titlePx) < 0.35, what, __FILE__,
                   __LINE__);
    });

    // ---- Each key alone moves its element and nothing else.
    for (int ei = 0; ei < kKeys; ei++) {
        const El e = (El)ei;
        const std::string key = Settings::fontSizeKey(kElement[e]);
        MCGuiStep(key + " = 20 written", [key] { MCGuiSetSettings(std::string(kBase) + key + " = 20\n"); });
        visitAll(key + " = 20", [e](El x) { return kElement[x] == kElement[e] ? wantPx(x, 20) : gBase[x]; },
                 popup(e));
    }

    // ---- Source Control's rows: their height follows git.font-size.
    MCGuiStep("git.font-size = 20, Source Control on show", [] {
        MCGuiSetSettings(std::string(kBase) + "git.font-size = 20\n");
    });
    goTo(AtGit);
    MCGuiWait("a row of Source Control as tall as 20 points needs", 10, [] {
        GtkWidget* row = MCGuiApp().git ? drawnRow(MCGuiApp().git->widget()) : nullptr;
        return row && gtk_widget_get_height(row) >= (int)std::lround(pointsPx(20) * 1.65);
    });
    MCGuiStep("the row's height", [] {
        GtkWidget* row = drawnRow(MCGuiApp().git->widget());
        const int h = row ? gtk_widget_get_height(row) : 0;
        MCGuiNote("Source Control's row: %d px at the default, %d px at 20 pt", gGitRowBefore, h);
        GCHECK(h > gGitRowBefore);
    });
    goTo(AtTree);

    // ---- workbench.font-size moves every element; an element's own key wins.
    MCGuiStep("workbench.font-size = 15", [] {
        MCGuiSetSettings(std::string(kBase) + "workbench.font-size = 15\n");
    });
    visitAll("workbench.font-size = 15", [](El x) { return wantPx(x, 15); }, true);
    MCGuiStep("workbench.font-size = 15, agents.font-size = 19, statusbar.font-size = 9", [] {
        MCGuiSetSettings(std::string(kBase) +
                         "workbench.font-size = 15\nagents.font-size = 19\nstatusbar.font-size = 9\n");
    });
    visitAll("own keys over workbench", [](El x) {
        return wantPx(x, kElement[x] == FontElement::Agents ? 19 : x == kStatus ? 9 : 15);
    }, true);

    // ---- auto on every key is nothing set.
    MCGuiStep("every key auto", [] {
        std::string text = std::string(kBase) + "workbench.font-size = auto\n";
        for (int i = 0; i < kKeys; i++) text += std::string(Settings::fontSizeKey(kElement[i])) + " = auto\n";
        MCGuiSetSettings(text);
    });
    visitAll("every key auto", [](El x) { return gBase[x]; }, true);

    // ---- No font key changes the window's size. Each key at 30 points,
    // written while its element is hidden and then shown, and while it is
    // shown and then hidden, at the window's usual size and at a small one:
    // the window keeps its size and needs no more than it. A hidden panel's
    // least height made the window grow (720 to 990 px at agents.font-size
    // = 20), and the status bar's least width with statusbar.font-size.
    MCGuiStep("the window's usual size", [] {
        gUsualW = gtk_widget_get_width(appWindow());
        gUsualH = gtk_widget_get_height(appWindow());
        MCGuiNote("the window %dx%d", gUsualW, gUsualH);
    });
    for (int small = 0; small <= 1; small++) {
        if (small) resizeWindow(640, 420);
        else MCGuiStep("held at its usual size", [] { gWantW = gUsualW, gWantH = gUsualH; });
        goTo(AtTree);
        checkWindow(small ? "640x420, nothing set" : "nothing set");
        for (int ei = -1; ei <= kKeys; ei++) {
            // -1: workbench.font-size, every element at once (hidden: the
            // tree on show; shown: the Agents panel). kKeys: agents.font-size
            // again, for the Evidence page (hidden: a tab behind the file's).
            const El e = ei < 0 ? kAgents : ei == kKeys ? kEvTitle : (El)ei;
            const std::string key = ei < 0 ? "workbench.font-size" : Settings::fontSizeKey(kElement[e]);
            const std::string at = (small ? std::string("640x420, ") : std::string()) + key + " = 30";
            const bool hides = e != kStatus && e != kTabs;
            const Want want = [e](El x) { return x == e ? wantPx(x, 30) : -1; };
            auto drawn = [e, want, at](const char* how) {
                if (e == kTree) MCGuiBringTreeRow(F());
                MCGuiWait(at + " " + how + ": " + kNames[e] + " drawn at 30 points", 10,
                          [e, want] { return matches(e, want); });
            };
            // Find in Folder with its replace row and the files to include
            // and exclude shown, its tallest (as earlier suites leave it).
            if (e == kSearch) {
                MCGuiStep("Find in Folder with every row", [] {
                    SearchPanel* sp = MCGuiApp().search;
                    gSearchHadReplace = sp->replaceShown();
                    gSearchHadDetails = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(sp->detailsButton()));
                    sp->showReplace();
                    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sp->detailsButton()), TRUE);
                });
                leave(AtSearch);
            }
            // Written while hidden, then shown.
            if (hides) {
                showElement(e, false);
                writeSettings(at + " written, " + kNames[e] + " hidden", key + " = 30\n");
                checkWindow(at + ", written while hidden");
                showElement(e, true);
                drawn("then shown");
                checkWindow(at + ", then shown");
                closePopups();
                writeSettings(at + " taken out", "");
            }
            // Written while shown, then hidden.
            showElement(e, true);
            writeSettings(at + " written, " + kNames[e] + " on show", key + " = 30\n");
            drawn("written while shown");
            if (e == kSearch)
                MCGuiStep(at + ": Find in Folder's window", [at] {
                    GtkWidget* sw = MCGuiApp().search->window();
                    MCGuiNote("%s: Find in Folder's window %dx%d", at.c_str(),
                              gtk_widget_get_width(sw), gtk_widget_get_height(sw));
                    GCHECK(gtk_widget_get_width(sw) == gSearchW && gtk_widget_get_height(sw) == gSearchH);
                });
            checkWindow(at + ", written while shown");
            if (hides) {
                closePopups();
                showElement(e, false);
                checkWindow(at + ", then hidden");
            }
            closePopups();
            writeSettings(at + " taken out", "");
            showElement(kProblems, true);
            if (e == kSearch)
                MCGuiStep("Find in Folder's rows as they were", [] {
                    SearchPanel* sp = MCGuiApp().search;
                    if (sp->replaceShown() != gSearchHadReplace)
                        g_signal_emit_by_name(sp->replaceToggle(), "clicked");
                    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(sp->detailsButton()), gSearchHadDetails);
                });
        }
        goTo(AtTree);
    }
    resizeWindow(0, 0);

    MCGuiStep("(cleanup) the settings, the desktop's font, the session, the repository", [] {
        if (gEvidence)
            if (Document* d = MCGuiApp().editor->showPage(gEvidence)) MCGuiApp().editor->closeTab(d);
        gEvidence.reset();
        MCGuiSetSettings(gOldSettings);
        GtkSettings* gs = gtk_settings_get_default();
        g_object_set(gs, "gtk-font-name", gOldFont, "gtk-xft-dpi", gOldDpi, nullptr);
        g_free(gOldFont);
        gOldFont = nullptr;
        MCGuiReloadSettings();   // the editor's and the terminal's sizes from the font again
        if (gOpenedProblems && gtk_widget_get_visible(MCGuiApp().problems->widget()))
            MCGuiApp().problems->toggle(false);
        if (MCGuiApp().agentsShown) MCGuiKey("ctrl+shift+a");
        if (gHadProjects) EnvLock::envSet("MUTIBLE_CLAUDE_PROJECTS", gOldProjects.c_str(), TRUE);
        else EnvLock::envUnset("MUTIBLE_CLAUDE_PROJECTS");
        if (gHadTmp) EnvLock::envSet("MUTIBLE_CLAUDE_TMP", gOldTmp.c_str(), TRUE);
        else EnvLock::envUnset("MUTIBLE_CLAUDE_TMP");
        MCGuiRemoveProjectRepository();
        MCGuiResetFolderSearch();
        g_remove(Long().c_str());
    });
    MCGuiWait("the Problems list as it was, the Agents panel hidden", 10, [] {
        return !MCGuiApp().agentsShown &&
               (!gOpenedProblems || !gtk_widget_get_visible(MCGuiApp().problems->widget()));
    });
    MCGuiStep("the hidden Agents panel dropped", [] { MCGuiDropAgents(); });
}

