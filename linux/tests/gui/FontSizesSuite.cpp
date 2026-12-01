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
//   - Source Control's drawn rows grow with git.font-size (a row's height).
// Pictures (MC_GUI_SNAPSHOTS): fonts-tree, fonts-git, fonts-agents,
// fonts-processes, fonts-palette, fonts-search and fonts-hints, at the
// default sizes, for judging the proportions by eye.
#include "Harness.h"

#include "AgentsPanel.h"
#include "AppSeam.h"
#include "Editor.h"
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

#include <cmath>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <vector>

namespace {

const char* kBase = "lsp.enabled = false\n";
const char* kAgentRow = "Placeholder request for the main session.";

enum El { kTree, kGit, kAgents, kProcesses, kProblems, kStatus, kTabs, kPalette, kSearch, kHints, kEls };
const char* kNames[kEls] = {"tree", "git", "agents", "processes", "problems",
                            "statusbar", "tabs", "palette", "search", "hints"};
const FontElement kElement[kEls] = {
    FontElement::Tree,     FontElement::Git,       FontElement::Agents,  FontElement::Processes,
    FontElement::Problems, FontElement::Statusbar, FontElement::Tabs,    FontElement::Palette,
    FontElement::Search,   FontElement::Hints};
bool popup(El e) { return e == kPalette || e == kSearch || e == kHints; }

std::string gOldSettings, gOldProjects, gOldTmp;
bool gHadProjects = false, gHadTmp = false, gOpenedProblems = false;
gchar* gOldFont = nullptr;
int gOldDpi = -1;
double gBase[kEls] = {};   // px with nothing set, measured in the first pass
int gGitRowBefore = 0;

std::string F() { return MCGuiProjectFile("fonts.txt"); }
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

// The label on screen under `root` whose text holds `text` (an Agents row's
// title, after its disclosure triangle).
GtkWidget* labelHolding(GtkWidget* root, const char* text) {
    for (GtkWidget* c = gtk_widget_get_first_child(root); c; c = gtk_widget_get_next_sibling(c)) {
        if (GTK_IS_LABEL(c) && strstr(gtk_label_get_text(GTK_LABEL(c)), text) && MCGuiOnScreen(c))
            return c;
        if (GtkWidget* l = labelHolding(c, text)) return l;
    }
    return nullptr;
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
    default: return -1;
    }
}

// What a value of `pt` points draws an element at: the hints at the
// editor's zoom, to the half point, as main.cpp lays them out.
double wantPx(El e, double pt) {
    if (e == kHints) pt = std::round(pt * Zoom::previewScale() * 2) / 2;
    return pointsPx(pt);
}

// The places where the elements show: a side panel each, then the popups.
enum Station { AtTree, AtGit, AtAgents, AtProcesses, AtPalette, AtSearch, AtHints };
const char* kStationNames[] = {"the tree", "Source Control", "the Agents panel", "Processes",
                               "the palette", "Find in Folder", "the hints"};
std::vector<El> shownAt(Station s) {
    std::vector<El> out = {kProblems, kStatus, kTabs};
    switch (s) {
    case AtTree: out.push_back(kTree); break;
    case AtGit: out.push_back(kGit); break;
    case AtAgents: out.push_back(kAgents); break;
    case AtProcesses: out.push_back(kProcesses); break;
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

// Queues closing a popup station.
void leave(Station s) {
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
            return true;
        });
        MCGuiStep(phase + ": " + kStationNames[s] + ", each size", [s, want, phase] {
            for (El e : shownAt(s)) {
                const double got = measure(e), w = want(e);
                char what[200];
                std::snprintf(what, sizeof what, "%s at %s: %s drawn at %.2f px, want %.2f",
                              phase.c_str(), kStationNames[s], kNames[e], got, w);
                MCGuiCheck(got > 0 && std::fabs(got - w) < 0.35, what, __FILE__, __LINE__);
            }
        });
        leave(s);
    }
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

    // ---- Nothing set: every side panel at the tree's size.
    for (int si = AtTree; si <= AtHints; si++) {
        const Station s = (Station)si;
        goTo(s);
        MCGuiWait(std::string("the default sizes at ") + kStationNames[s], 15, [s] {
            for (El e : shownAt(s))
                if (measure(e) <= 0) return false;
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
            static const char* pictures[] = {"fonts-tree",    "fonts-git",    "fonts-agents",
                                             "fonts-processes", "fonts-palette", "fonts-search",
                                             "fonts-hints"};
            const MCGuiAppWindow w = MCGuiApp();
            GtkWidget* shot = s == AtSearch ? w.search->window() : GTK_WIDGET(w.window);
            MCGuiSnapshot(shot, pictures[s]);
            if (s == AtGit)
                if (GtkWidget* row = drawnRow(w.git->widget()))
                    gGitRowBefore = gtk_widget_get_height(row);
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

    // ---- Each key alone moves its element and nothing else.
    for (int ei = 0; ei < kEls; ei++) {
        const El e = (El)ei;
        const std::string key = Settings::fontSizeKey(kElement[e]);
        MCGuiStep(key + " = 20 written", [key] { MCGuiSetSettings(std::string(kBase) + key + " = 20\n"); });
        visitAll(key + " = 20", [e](El x) { return x == e ? wantPx(x, 20) : gBase[x]; }, popup(e));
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
        return wantPx(x, x == kAgents ? 19 : x == kStatus ? 9 : 15);
    }, true);

    // ---- auto on every key is nothing set.
    MCGuiStep("every key auto", [] {
        std::string text = std::string(kBase) + "workbench.font-size = auto\n";
        for (FontElement fe : kElement) text += std::string(Settings::fontSizeKey(fe)) + " = auto\n";
        MCGuiSetSettings(text);
    });
    visitAll("every key auto", [](El x) { return gBase[x]; }, true);

    MCGuiStep("(cleanup) the settings, the desktop's font, the session, the repository", [] {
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
    });
    MCGuiWait("the Problems list as it was, the Agents panel hidden", 10, [] {
        return !MCGuiApp().agentsShown &&
               (!gOpenedProblems || !gtk_widget_get_visible(MCGuiApp().problems->widget()));
    });
    MCGuiStep("the hidden Agents panel dropped", [] { MCGuiDropAgents(); });
}
