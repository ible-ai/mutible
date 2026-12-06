// TaskBoxesSuite.cpp — task_boxes: a click on a Markdown task box keeps the
// page where it was (`./build/mutible-guitest task_boxes`, linux/HANDOFF.md
// item 186; the owner's report: on a long TODO list, a click on a box
// brought the page back to its top).
//
//   - The full page (Ctrl+Shift+V) of a long list of tasks, scrolled to its
//     middle: a real click on a box there ticks the task in the source, and
//     the page shows the tick (the box checked, the task's text muted and
//     struck through) without moving: its scroll never more than 20 px from
//     where it was, on any frame drawn, and the clicked task's line where it
//     was. The keyboard stays in the page.
//   - Ctrl+Z in the page takes the tick back, the same way.
//   - The file ticked on disk, as a script or an agent would: the page shows
//     it, the same way.
//   - A <details> summary clicked further down, which renders the page
//     again: the page comes back to where it was (Editor::rerenderPreview).
//   - The page to the side (Ctrl+Alt+V), scrolled down: a click on a box
//     there ticks the task, and neither the pane nor the source moves.
#include "Harness.h"

#include "DocumentView.h"
#include "Editor.h"
#include "MarkdownSide.h"

#include <cmath>
#include <string>
#include <vector>

namespace {

Editor* ed() { return MCGuiApp().editor; }
std::string F(const std::string& name) { return MCGuiProjectFile(name); }
MarkdownSide* side() { return ed()->sidePane(); }

// About 650 lines: a heading, a paragraph and two tasks, eighty times, with a
// closed <details> block after part 55.
std::string longList() {
    std::string s = "# A long list\n\n";
    for (int i = 1; i <= 80; i++) {
        const std::string n = std::to_string(i);
        s += "## Part " + n + "\n\nSome words about part " + n + ".\n\n";
        s += "- [ ] task " + n + "a\n- [ ] task " + n + "b\n\n";
        if (i == 55)
            s += "<details>\n<summary>More about part 55</summary>\n\nHidden notes on part 55.\n\n"
                 "</details>\n\n";
    }
    return s;
}

bool has(const std::string& hay, const std::string& needle) {
    return hay.find(needle) != std::string::npos;
}

GtkWidget* pageView() { return ed()->textView(); }
GtkWidget* sideView() { return side() ? side()->textView() : nullptr; }
GtkAdjustment* vadjOf(GtkWidget* view) { return gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view)); }
double valueOf(GtkWidget* view) { return gtk_adjustment_get_value(vadjOf(view)); }

std::string viewText(GtkWidget* view) {
    GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(b, &s, &e);
    char* raw = gtk_text_buffer_get_text(b, &s, &e, FALSE);
    std::string t = raw ? raw : "";
    g_free(raw);
    return t;
}

void boxesUnder(GtkWidget* w, std::vector<GtkWidget*>& out) {
    if (!w || !gtk_widget_get_mapped(w)) return;
    if (GTK_IS_CHECK_BUTTON(w) && gtk_widget_has_css_class(w, "minicode-md-task")) {
        if (MCGuiOnScreen(w)) out.push_back(w);
        return;
    }
    for (GtkWidget* c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c))
        boxesUnder(c, out);
}

// The task box on screen nearest the middle of `view`'s height.
GtkWidget* middleBox(GtkWidget* view) {
    if (!view) return nullptr;
    std::vector<GtkWidget*> boxes;
    boxesUnder(view, boxes);
    GtkWidget* best = nullptr;
    double bestD = 1e9;
    const double mid = gtk_widget_get_height(view) / 2.0;
    for (GtkWidget* b : boxes) {
        graphene_rect_t r;
        if (!gtk_widget_compute_bounds(b, view, &r)) continue;
        const double d = std::fabs(r.origin.y + r.size.height / 2 - mid);
        if (d < bestD) bestD = d, best = b;
    }
    return best;
}

// The page's line naming `task` ("task 37a" and its newline): where the name
// starts, or false when the page has none.
bool taskLine(GtkWidget* view, const std::string& task, GtkTextIter* at) {
    GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    GtkTextIter s, e;
    gtk_text_buffer_get_start_iter(b, &s);
    return gtk_text_iter_forward_search(&s, (task + "\n").c_str(), GTK_TEXT_SEARCH_TEXT_ONLY, at, &e,
                                        nullptr);
}

// The task named on the line of `view`'s buffer the box sits on ("task 37a").
std::string taskOf(GtkWidget* view, GtkWidget* box) {
    graphene_rect_t r;
    if (!gtk_widget_compute_bounds(box, view, &r)) return "";
    GtkTextView* tv = GTK_TEXT_VIEW(view);
    int bx = 0, by = 0;
    gtk_text_view_window_to_buffer_coords(tv, GTK_TEXT_WINDOW_WIDGET,
                                          (int)(r.origin.x + r.size.width / 2),
                                          (int)(r.origin.y + r.size.height / 2), &bx, &by);
    GtkTextIter it, end;
    gtk_text_view_get_iter_at_location(tv, &it, bx, by);
    gtk_text_iter_set_line_offset(&it, 0);
    end = it;
    if (!gtk_text_iter_ends_line(&end)) gtk_text_iter_forward_to_line_end(&end);
    char* raw = gtk_text_iter_get_text(&it, &end);
    std::string line = raw ? raw : "";
    g_free(raw);
    const size_t at = line.find("task ");
    return at == std::string::npos ? "" : line.substr(at);
}

// Where the line naming `task` is on screen: its top in the view's own
// coordinates, or a large negative number when the page has no such line.
int lineTopOnScreen(GtkWidget* view, const std::string& task) {
    GtkTextIter m;
    if (!view || !taskLine(view, task, &m)) return -100000;
    GtkTextView* tv = GTK_TEXT_VIEW(view);
    GdkRectangle at;
    gtk_text_view_get_iter_location(tv, &m, &at);
    int wx = 0, wy = 0;
    gtk_text_view_buffer_to_window_coords(tv, GTK_TEXT_WINDOW_WIDGET, at.x, at.y, &wx, &wy);
    return wy;
}

// How the page shows `task`: the box on its line checked or not, its text in
// the done style or not (the md_done tag on its first letter). False when
// the page has no box there, or the two disagree.
bool shownTicked(GtkWidget* view, const std::string& task, bool* ticked) {
    GtkTextIter m;
    if (!taskLine(view, task, &m)) return false;
    GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(view));
    GtkTextTag* done = gtk_text_tag_table_lookup(gtk_text_buffer_get_tag_table(b), "md_done");
    GtkTextIter it = m;
    gtk_text_iter_set_line_offset(&it, 0);
    GtkWidget* box = nullptr;
    for (; gtk_text_iter_compare(&it, &m) < 0; gtk_text_iter_forward_char(&it))
        if (GtkTextChildAnchor* a = gtk_text_iter_get_child_anchor(&it)) {
            guint n = 0;
            GtkWidget** ws = gtk_text_child_anchor_get_widgets(a, &n);
            if (n) box = ws[0];
            g_free(ws);
        }
    if (!box || !GTK_IS_CHECK_BUTTON(box)) return false;
    const bool checked = gtk_check_button_get_active(GTK_CHECK_BUTTON(box));
    const bool styled = done && gtk_text_iter_has_tag(&m, done);
    if (checked != styled) return false;
    *ticked = checked;
    return true;
}

bool onScreen(GtkWidget* view, int top) { return top >= 0 && top < gtk_widget_get_height(view); }

// What one view had before a click: its scroll, the task clicked and where
// its line was.
struct Before {
    double value = 0;
    std::string task;
    int top = 0;
};
Before gPage, gDetails, gSide;
double gSource = 0;   // the source's scroll before the pane's click

// From a click until its effect has settled: how far the view's scroll went
// from where it was, and on how many frames drawn the task's line was more
// than 20 px from its place.
struct Watch {
    GtkWidget* view = nullptr;
    const Before* before = nullptr;
    gulong moved = 0, painted = 0;
    GdkFrameClock* clock = nullptr;
    double farthest = 0;
    int frames = 0, framesOff = 0;
};
Watch gWatch;

void watchStop() {
    if (gWatch.moved) g_signal_handler_disconnect(vadjOf(gWatch.view), gWatch.moved);
    if (gWatch.painted) g_signal_handler_disconnect(gWatch.clock, gWatch.painted);
    gWatch.moved = gWatch.painted = 0;
}

void watchStart(GtkWidget* view, const Before* before) {
    watchStop();
    gWatch = Watch();
    gWatch.view = view;
    gWatch.before = before;
    gWatch.moved = g_signal_connect(vadjOf(view), "value-changed", G_CALLBACK(+[](GtkAdjustment* a, gpointer) {
        gWatch.farthest =
            std::max(gWatch.farthest, std::fabs(gtk_adjustment_get_value(a) - gWatch.before->value));
    }), nullptr);
    gWatch.clock = gtk_widget_get_frame_clock(view);
    if (gWatch.clock)
        gWatch.painted = g_signal_connect(gWatch.clock, "after-paint", G_CALLBACK(+[](GdkFrameClock*, gpointer) {
            gWatch.frames++;
            if (std::abs(lineTopOnScreen(gWatch.view, gWatch.before->task) - gWatch.before->top) > 20)
                gWatch.framesOff++;
        }), nullptr);
}

void record(Before& b, GtkWidget* view, const std::string& task) {
    b.value = valueOf(view);
    b.task = task;
    b.top = lineTopOnScreen(view, task);
}

// Queues: the view's scroll settles, then it and the task's line are where
// they were. `still`: the scroll never left its place on the way either, on
// no frame drawn.
void checkKept(const std::string& what, GtkWidget* (*view)(), const Before* before, bool still) {
    MCGuiWaitQuiet(what + ": the scroll settles", 1.0, 15, [view] { return (long)valueOf(view()); });
    MCGuiStep(what + ": the view where it was", [what, view, before, still] {
        watchStop();
        const double v = valueOf(view());
        const int top = lineTopOnScreen(view(), before->task);
        MCGuiNote("%s: scroll %.1f (was %.1f, at most %.1f away), \"%s\" at %d (was %d), "
                  "%d of %d frames drawn with it elsewhere",
                  what.c_str(), v, before->value, gWatch.farthest, before->task.c_str(), top,
                  before->top, gWatch.framesOff, gWatch.frames);
        GCHECK(std::fabs(v - before->value) <= 20);
        GCHECK(onScreen(view(), top));
        GCHECK(std::abs(top - before->top) <= 20);
        if (still) {
            GCHECK(gWatch.farthest <= 20);
            GCHECK(gWatch.framesOff == 0);
        }
    });
}

// Queues scrolling `view` to the middle of its page, once laid out.
void toMiddle(GtkWidget* (*view)()) {
    MCGuiWaitQuiet("the page laid out", 0.5, 15, [view] {
        return (long)gtk_adjustment_get_upper(vadjOf(view()));
    });
    MCGuiStep("scrolled to its middle", [view] {
        GtkAdjustment* v = vadjOf(view());
        gtk_adjustment_set_value(v, (gtk_adjustment_get_upper(v) - gtk_adjustment_get_page_size(v)) / 2);
    });
    MCGuiWaitQuiet("the scroll settles", 0.5, 10, [] {
        return (long)valueOf(pageView()) * 100000 + (sideView() ? (long)valueOf(sideView()) : 0);
    });
}

void key(const char* chord) {
    gtk_widget_grab_focus(pageView());
    MCGuiKey(chord);
}

}  // namespace

MC_GUI_SUITE(task_boxes) {
    MCGuiStep("a long list of tasks, on its page", [] {
        ed()->closeAllTabs();
        MCGuiWriteFile(F("tasks/long.md"), longList());
        MCGuiOpenFileKept(F("tasks/long.md"));
    });
    MCGuiWait("the page", 10, [] {
        return ed()->active() && ed()->inPreview() && middleBox(pageView()) != nullptr;
    });
    toMiddle(pageView);
    MCGuiStep("the keyboard in the page (a click right of its short lines)", [] {
        MCGuiClick(pageView(), gtk_widget_get_width(pageView()) - 30, gtk_widget_get_height(pageView()) / 2.0);
    });
    MCGuiWait("a box in the middle of the view, the view with the keyboard", 10, [] {
        return middleBox(pageView()) && gtk_widget_has_focus(pageView());
    });

    // ---- a click on a box, and its Ctrl+Z
    MCGuiStep("a click on that box", [] {
        GtkWidget* box = middleBox(pageView());
        record(gPage, pageView(), taskOf(pageView(), box));
        MCGuiNote("before: scroll %.1f of %.1f, \"%s\" at %d", gPage.value,
                  gtk_adjustment_get_upper(vadjOf(pageView())), gPage.task.c_str(), gPage.top);
        GCHECK(has(gPage.task, "task "));
        GCHECK(gPage.value > 1000);
        watchStart(pageView(), &gPage);
        MCGuiClick(box);
    });
    MCGuiWait("ticks that task in the source", 10, [] {
        return has(ed()->text(), "- [x] " + gPage.task + "\n") && ed()->inPreview() && ed()->dirty();
    });
    checkKept("after the click", pageView, &gPage, true);
    MCGuiStep("the page shows it ticked, the keyboard still in the page", [] {
        bool ticked = false;
        GCHECK(shownTicked(pageView(), gPage.task, &ticked));
        GCHECK(ticked);
        GCHECK(gtk_widget_has_focus(pageView()));
        watchStart(pageView(), &gPage);
        MCGuiKey("ctrl+z");
    });
    MCGuiWait("Ctrl+Z takes the tick back, the file clean again", 10, [] {
        return ed()->text() == longList() && ed()->inPreview() && !ed()->dirty();
    });
    checkKept("after Ctrl+Z", pageView, &gPage, true);
    MCGuiStep("the page shows it clear", [] {
        bool ticked = true;
        GCHECK(shownTicked(pageView(), gPage.task, &ticked));
        GCHECK(!ticked);
    });

    // ---- ticked on disk, as an agent would
    MCGuiStep("the file ticked on disk", [] {
        watchStart(pageView(), &gPage);
        std::string t = longList();
        const size_t at = t.find("- [ ] " + gPage.task + "\n");
        GCHECK(at != std::string::npos);
        if (at != std::string::npos) t[at + 3] = 'x';
        MCGuiWriteFile(F("tasks/long.md"), t);
    });
    MCGuiWait("the tab follows the disk", 15, [] {
        return has(ed()->text(), "- [x] " + gPage.task + "\n") && ed()->inPreview();
    });
    checkKept("after the disk's tick", pageView, &gPage, true);
    MCGuiStep("the page shows it ticked", [] {
        bool ticked = false;
        GCHECK(shownTicked(pageView(), gPage.task, &ticked));
        GCHECK(ticked);
        GCHECK(!ed()->dirty());
    });

    // ---- a <details> block opened: the page rendered again
    MCGuiStep("the details' summary in the middle of the view", [] {
        GtkTextIter m;
        GCHECK(taskLine(pageView(), "task 55b", &m));
        GdkRectangle r;
        gtk_text_view_get_iter_location(GTK_TEXT_VIEW(pageView()), &m, &r);
        GtkAdjustment* v = vadjOf(pageView());
        gtk_adjustment_set_value(v, r.y - gtk_adjustment_get_page_size(v) / 2);
    });
    MCGuiWaitQuiet("the scroll settles", 0.5, 10, [] { return (long)valueOf(pageView()); });
    MCGuiStep("a click on the summary", [] {
        GCHECK(!has(viewText(pageView()), "Hidden notes on part 55"));
        GtkTextView* tv = GTK_TEXT_VIEW(pageView());
        GtkTextIter s, it, e;
        gtk_text_buffer_get_start_iter(gtk_text_view_get_buffer(tv), &s);
        const bool found = gtk_text_iter_forward_search(&s, "More about part 55", GTK_TEXT_SEARCH_TEXT_ONLY,
                                                        &it, &e, nullptr);
        GCHECK(found);
        if (!found) return;
        record(gDetails, pageView(), "task 55b");
        gtk_text_iter_forward_chars(&it, 2);
        GdkRectangle r;
        gtk_text_view_get_iter_location(tv, &it, &r);
        int wx = 0, wy = 0;
        gtk_text_view_buffer_to_window_coords(tv, GTK_TEXT_WINDOW_WIDGET, r.x, r.y, &wx, &wy);
        MCGuiNote("before: scroll %.1f, \"task 55b\" at %d, the summary at %d", gDetails.value,
                  gDetails.top, wy);
        GCHECK(gDetails.value > 1000 && onScreen(pageView(), wy));
        watchStart(pageView(), &gDetails);
        MCGuiClick(pageView(), wx + 2, wy + r.height / 2.0);
    });
    MCGuiWait("the block opens", 10, [] { return has(viewText(pageView()), "Hidden notes on part 55"); });
    checkKept("after opening the block", pageView, &gDetails, false);

    // ---- the page to the side
    MCGuiStep("the file as it was, in its source, with the page to the side", [] {
        MCGuiWriteFile(F("tasks/long.md"), longList());
        key("ctrl+shift+v");
    });
    MCGuiWait("the source", 15, [] {
        return ed()->active() && ed()->isSource() && ed()->text() == longList();
    });
    MCGuiStep("the pane", [] { key("ctrl+alt+v"); });
    MCGuiWait("its page", 20, [] {
        return ed()->showsSide() && side() && side()->idle() && side()->stats().renders > 0 &&
               middleBox(sideView()) != nullptr;
    });
    toMiddle(sideView);
    MCGuiStep("a click on a box in the pane", [] {
        GtkWidget* box = middleBox(sideView());
        GCHECK(box != nullptr);
        if (!box) return;
        record(gSide, sideView(), taskOf(sideView(), box));
        gSource = valueOf(pageView());
        MCGuiNote("pane before: scroll %.1f of %.1f, \"%s\" at %d; source at %.1f", gSide.value,
                  gtk_adjustment_get_upper(vadjOf(sideView())), gSide.task.c_str(), gSide.top, gSource);
        GCHECK(has(gSide.task, "task "));
        GCHECK(gSide.value > 1000);
        watchStart(sideView(), &gSide);
        MCGuiClick(box);
    });
    MCGuiWait("ticks that task in the source, and the pane shows it", 10, [] {
        bool ticked = false;
        return has(ed()->text(), "- [x] " + gSide.task + "\n") && side()->idle() &&
               shownTicked(sideView(), gSide.task, &ticked) && ticked;
    });
    checkKept("the pane after the click", sideView, &gSide, true);
    MCGuiStep("the source where it was", [] {
        MCGuiNote("source: %.1f (was %.1f)", valueOf(pageView()), gSource);
        GCHECK(std::fabs(valueOf(pageView()) - gSource) <= 20);
    });
    MCGuiStep("the pane closed, the tick taken back", [] {
        key("ctrl+alt+v");
        key("ctrl+z");
    });
    MCGuiWait("the source as it was", 10, [] {
        return !ed()->showsSide() && ed()->text() == longList() && !ed()->dirty();
    });
    MCGuiStep("closed", [] { ed()->closeAllTabs(); });
}
