// EvidencePageSuite.cpp — the Evidence page of an agent session laid out as
// one document (`./build/mutible-guitest evidence_page`; the owner's report
// of 2026-11-30: its Commands sat in a sub-window of the page, which showed
// about one command at a time, and the final message and the last test run
// scrolled in boxes of their own). Over a scratch transcript of eight
// commands, a 40-line final message and a 1.2 MB output:
//   - the page has exactly one vertical scroller, the commands' text view,
//     and nothing else in it scrolls: the final message, the last test run
//     and every command are its paragraphs, each at its whole height, in
//     that order, at a wide and at a narrow window (snapshots of both);
//   - the wheel over the final message scrolls the page, and so does Page
//     Down with the keyboard on the page;
//   - Show all, clicked, reads the whole output (cut at 1 MB) into the page:
//     the page's scroll grows by the output's height, and no sub-window
//     appears; Show less, clicked, gives the height back;
//   - the place in the page stays while the transcript grows under it (the
//     page reads it again every two seconds): a command added below, and a
//     longer final message above;
//   - the title and the line under it shorten with "…" at a narrow window,
//     the page no wider than its slot;
//   - one CSS class (minicode-evidence) sets every text size of the page;
//   - the main thread's CPU time for opening the page and for showing the
//     1 MB output, each under a bound (noted either way), and its longest
//     stall while GTK lays the output out (a text view that is not its
//     scroller's own child lays it all out at once: 12 s, a 1.1 s stall).
#include "Harness.h"

#include "EvidencePage.h"
#include "AppSeam.h"
#include "Editor.h"

#include <glib.h>

#include <algorithm>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

namespace {

std::string gPath, gCwd;
const char* kSess = "sess-evidence";
int gWidth0 = 0, gHeight0 = 0;
double gCpu0 = 0, gUpperBefore = 0, gValueBefore = 0, gQuietUpper = -1, gQuietSince = 0;
double gLineH = 0;
int gMsgH = 0, gMonoH = 0;
std::string gTopBefore;
GtkCssProvider* gSizeCss = nullptr;

// The longest the main thread worked without coming back to its loop: the
// CPU time between two fires of a 5 ms timer, which runs before GTK's
// layout in idle slices does. A text view that is not its scroller's own
// child measures the whole buffer at once, a stall as long as the layout.
unsigned gTicker = 0;
double gTickCpu = 0, gMaxStall = 0;
int tickStall(void*) {
    const double now = MCGuiThreadCpuMs();
    if (gTickCpu > 0) gMaxStall = std::max(gMaxStall, now - gTickCpu);
    gTickCpu = now;
    return G_SOURCE_CONTINUE;
}
void watchStalls(bool on) {
    if (gTicker) g_source_remove(gTicker);
    gTicker = 0;
    gTickCpu = 0;
    if (on) {
        gMaxStall = 0;
        gTicker = g_timeout_add(5, tickStall, nullptr);
    }
}

std::string stamp(int ago) {
    time_t t = time(nullptr) - ago;
    struct tm tm;
    gmtime_r(&t, &tm);
    char buf[64];
    strftime(buf, sizeof buf, "%Y-%m-%dT%H:%M:%S.000Z", &tm);
    return buf;
}

std::string head(const char* type, int ago) {
    return std::string("{\"parentUuid\":null,\"isSidechain\":false,\"type\":\"") + type +
           "\",\"timestamp\":\"" + stamp(ago) + "\",\"cwd\":\"" + gCwd + "\",\"sessionId\":\"" +
           kSess + "\",\"version\":\"9.9.9\",\"gitBranch\":\"main\",";
}

// A Bash call and its result; `out` is JSON-escaped already ("\\n" between lines).
std::string bash(const std::string& id, const std::string& command, const std::string& desc,
                 const std::string& out, int ago) {
    return head("assistant", ago) + "\"message\":{\"id\":\"msg_" + id +
           "\",\"role\":\"assistant\",\"content\":[{\"type\":\"tool_use\",\"id\":\"" + id +
           "\",\"name\":\"Bash\",\"input\":{\"command\":\"" + command + "\",\"description\":\"" +
           desc + "\"}}]}}\n" + head("user", ago) +
           "\"message\":{\"role\":\"user\",\"content\":[{\"tool_use_id\":\"" + id +
           "\",\"type\":\"tool_result\",\"content\":\"" + out + "\",\"is_error\":false}]}}\n";
}

std::string lines(const std::string& what, int n) {
    std::string s;
    for (int i = 1; i <= n; i++) s += what + " " + std::to_string(i) + "\\n";
    return s;
}

// The final message: 40 paragraphs, each long enough to wrap when narrow.
std::string finalMessage() {
    std::string s;
    for (int i = 1; i <= 40; i++)
        s += (i > 1 ? "\\n" : "") + std::string("Paragraph ") + std::to_string(i) +
             " of what the agent said, long enough to wrap at a narrow window.";
    return s;
}

std::string transcript() {
    std::string big;   // about 1.2 MB, more than the page reads (1 MB)
    for (int i = 1; i <= 24000; i++) {
        char buf[64];
        std::snprintf(buf, sizeof buf, "build line %05d: compiling a unit of the project\\n", i);
        big += buf;
    }
    std::string t = head("user", 60) +
                    "\"message\":{\"role\":\"user\",\"content\":\"Fix the build and run the tests\"}}\n";
    t += bash("c0", "git status", "Look at the tree", lines("status line", 3), 59);
    t += bash("c1", "ls -la src", "List the sources", lines("source file", 30), 58);
    t += bash("c2", "cat build.log", "Print the build log", big, 57);
    t += bash("c3", "make", "Build it", lines("make line", 5), 56);
    t += bash("c4", "git diff --stat", "See what changed", lines("diff line", 4), 55);
    t += bash("c5", "wc -l src/*.cpp", "Count the lines", lines("count line", 6), 54);
    t += bash("c6", "grep -rn TODO src", "Find what is left", lines("todo line", 2), 53);
    t += bash("c7", "pytest -q", "Run the suite",
              lines("line of the output", 60) + "=== 3 failed, 41 passed in 1.20s ===", 52);
    t += head("assistant", 50) +
         "\"message\":{\"id\":\"msg_final\",\"role\":\"assistant\",\"content\":[{\"type\":\"text\","
         "\"text\":\"" + finalMessage() + "\"}]}}\n";
    return t;
}

EvidencePage* ev() { return dynamic_cast<EvidencePage*>(MCGuiApp().editor->currentPage()); }
bool haveEvidence() {
    GCHECK(ev() != nullptr);
    return ev() != nullptr;
}
GtkTextView* view() { return ev() ? GTK_TEXT_VIEW(ev()->commandsView()) : nullptr; }
GtkTextBuffer* buffer() { return view() ? gtk_text_view_get_buffer(view()) : nullptr; }
// The scroller the commands' view is in: the page's own, the only one.
GtkWidget* scroller() {
    return ev() ? gtk_widget_get_ancestor(ev()->commandsView(), GTK_TYPE_SCROLLED_WINDOW) : nullptr;
}
GtkAdjustment* vadj() {
    GtkWidget* s = scroller();
    return s ? gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(s)) : nullptr;
}
double upper() { return vadj() ? gtk_adjustment_get_upper(vadj()) : -1; }
double value() { return vadj() ? gtk_adjustment_get_value(vadj()) : -1; }

void collect(GtkWidget* w, std::vector<GtkWidget*>* scrollers, std::vector<GtkWidget*>* scrollables,
             std::vector<GtkWidget*>* labels) {
    if (GTK_IS_SCROLLED_WINDOW(w)) scrollers->push_back(w);
    if (GTK_IS_SCROLLABLE(w)) scrollables->push_back(w);
    if (GTK_IS_LABEL(w)) labels->push_back(w);
    for (GtkWidget* c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c))
        collect(c, scrollers, scrollables, labels);
}

GtkWidget* labelWithClass(const char* cls) {
    std::vector<GtkWidget*> s, sc, labels;
    if (ev()) collect(ev()->widget(), &s, &sc, &labels);
    for (GtkWidget* l : labels)
        if (gtk_widget_has_css_class(l, cls)) return l;
    return nullptr;
}

std::string pageText() {
    if (!buffer()) return "";
    GtkTextIter a, b;
    gtk_text_buffer_get_bounds(buffer(), &a, &b);
    char* t = gtk_text_buffer_get_text(buffer(), &a, &b, FALSE);
    std::string s = t ? t : "";
    g_free(t);
    return s;
}

bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }

// The top of a mark's line in the view's buffer coordinates, or -1.
int markY(const char* name) {
    GtkTextMark* m = buffer() ? gtk_text_buffer_get_mark(buffer(), name) : nullptr;
    if (!m) return -1;
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_mark(buffer(), &it, m);
    int y = 0, h = 0;
    gtk_text_view_get_line_yrange(view(), &it, &y, &h);
    return y;
}
// The line of text at the top of the page's visible part.
std::string topLine() {
    if (!view()) return "";
    GdkRectangle r;
    gtk_text_view_get_visible_rect(view(), &r);
    GtkTextIter a;
    gtk_text_view_get_iter_at_location(view(), &a, 0, r.y + 2);
    gtk_text_iter_set_line_offset(&a, 0);
    GtkTextIter b = a;
    gtk_text_iter_forward_to_line_end(&b);
    char* t = gtk_text_buffer_get_text(buffer(), &a, &b, FALSE);
    std::string s = t ? t : "";
    g_free(t);
    return s;
}
// The view's point where `text` starts (first match from `from`), for a click.
bool pointOf(const std::string& text, double* x, double* y) {
    if (!buffer()) return false;
    GtkTextIter start, a, b;
    gtk_text_buffer_get_start_iter(buffer(), &start);
    if (!gtk_text_iter_forward_search(&start, text.c_str(), GTK_TEXT_SEARCH_TEXT_ONLY, &a, &b, nullptr))
        return false;
    GdkRectangle r;
    gtk_text_view_get_iter_location(view(), &a, &r);
    int wx = 0, wy = 0;
    gtk_text_view_buffer_to_window_coords(view(), GTK_TEXT_WINDOW_WIDGET, r.x + 4, r.y + r.height / 2,
                                          &wx, &wy);
    *x = wx;
    *y = wy;
    return true;
}
// The names of the tags on the character where `text` starts, by priority.
std::string tagsAt(const std::string& text) {
    if (!buffer()) return "?";
    GtkTextIter start, a, b;
    gtk_text_buffer_get_start_iter(buffer(), &start);
    if (!gtk_text_iter_forward_search(&start, text.c_str(), GTK_TEXT_SEARCH_TEXT_ONLY, &a, &b, nullptr))
        return "(not found)";
    GSList* tags = gtk_text_iter_get_tags(&a);
    std::string out;
    for (GSList* l = tags; l; l = l->next) {
        gchar* n = nullptr;
        g_object_get(l->data, "name", &n, nullptr);
        out += (out.empty() ? "" : " ") + std::string(n ? n : "?");
        g_free(n);
    }
    g_slist_free(tags);
    return out;
}

// The height of the screen line where `text` starts.
int lineHeightAt(const std::string& text) {
    if (!buffer()) return 0;
    GtkTextIter start, a, b;
    gtk_text_buffer_get_start_iter(buffer(), &start);
    if (!gtk_text_iter_forward_search(&start, text.c_str(), GTK_TEXT_SEARCH_TEXT_ONLY, &a, &b, nullptr))
        return 0;
    GdkRectangle r;
    gtk_text_view_get_iter_location(view(), &a, &r);
    return r.height;
}
void scrollToText(const std::string& text) {
    GtkTextIter start, a, b;
    gtk_text_buffer_get_start_iter(buffer(), &start);
    if (!GCHECK(gtk_text_iter_forward_search(&start, text.c_str(), GTK_TEXT_SEARCH_TEXT_ONLY, &a, &b,
                                            nullptr)))
        return;
    GtkTextMark* m = gtk_text_buffer_create_mark(buffer(), nullptr, &a, TRUE);
    gtk_text_view_scroll_to_mark(view(), m, 0, TRUE, 0, 0);
    gtk_text_buffer_delete_mark(buffer(), m);
}

// Waits until the page's scroll has stopped growing and moving (GTK lays a
// text view out in idle slices, and a scroll to a place finishes once the
// lines above it are laid out): the same height and place for 0.6 s.
void waitLaidOut(const std::string& what, double timeout, std::function<void()> then = nullptr) {
    MCGuiStep("(" + what + ": watching the page's height)", [] { gQuietUpper = -1; });
    MCGuiWait(what, timeout, [] {
        const double u = upper() * 1e7 + value(), now = MCGuiNowMs();
        if (u != gQuietUpper) {
            gQuietUpper = u;
            gQuietSince = now;
            return false;
        }
        return now - gQuietSince >= 600;
    });
    if (then) MCGuiStep("(" + what + ")", then);
}

void resize(int w, int h) {
    MCGuiStep("the window " + std::to_string(w) + "x" + std::to_string(h),
              [w, h] { gtk_window_set_default_size(MCGuiApp().window, w, h); });
    MCGuiWait("it is that size", 10, [w, h] {
        return gtk_widget_get_width(GTK_WIDGET(MCGuiApp().window)) == w &&
               gtk_widget_get_height(GTK_WIDGET(MCGuiApp().window)) == h;
    });
}

// One scroller, the commands' view in it, every part a paragraph of the
// view at its whole height, in order: what the agent said, the last test
// run, the commands.
void checkOneDocument(const char* when) {
    if (!haveEvidence()) return;
    std::vector<GtkWidget*> scrollers, scrollables, labels;
    collect(ev()->widget(), &scrollers, &scrollables, &labels);
    MCGuiNote("%s: %zu scrollers, %zu scrollables, %zu labels", when, scrollers.size(),
              scrollables.size(), labels.size());
    GCHECK(scrollers.size() == 1);
    GCHECK(scrollables.size() == 1 && scrollables[0] == ev()->commandsView());
    GCHECK(gtk_widget_get_ancestor(ev()->widget(), GTK_TYPE_SCROLLED_WINDOW) == nullptr);
    GtkWidget* s = scroller();
    if (!GCHECK(s != nullptr)) return;
    GCHECK(gtk_scrolled_window_get_child(GTK_SCROLLED_WINDOW(s)) == ev()->commandsView());
    // The scroller takes the page's height but for the title and its line.
    const int pageH = gtk_widget_get_height(ev()->widget()), scrollH = gtk_widget_get_height(s);
    MCGuiNote("%s: page %d px tall, its scroller %d px", when, pageH, scrollH);
    GCHECK(scrollH >= pageH - 90);
    const std::string text = pageText();
    GCHECK(has(text, "Paragraph 1 of what") && has(text, "Paragraph 40 of what"));
    GCHECK(has(text, "3 failed, 41 passed") && has(text, "$ pytest -q"));
    GCHECK(has(text, "Look at the tree") && has(text, "Run the suite"));
    const int claim = markY("ev-claim"), test = markY("ev-test"), cmds = markY("ev-commands");
    MCGuiNote("%s: what the agent said at y=%d, the last test at %d, the commands at %d, "
              "the page %.0f px", when, claim, test, cmds, upper());
    GCHECK(claim >= 0 && claim < test && test < cmds);
    // Each paragraph of the message at least a line tall: the message is
    // whole, not cut to a box.
    const int h = lineHeightAt("Paragraph 1 of what"), mono = lineHeightAt("status line 1");
    gLineH = mono;
    MCGuiNote("%s: a line of the message %d px, of a command's output %d", when, h, mono);
    GCHECK(h > 0 && test - claim >= 40 * h);
    // The message as written, the headings bold (a part rewritten once took
    // the next part's heading tag: the whole message bold).
    GCHECK_EQ_STR(tagsAt("Paragraph 2 of what"), "ev-prose");
    GCHECK_EQ_STR(tagsAt("What the agent said"), "ev-prose ev-heading ev-top");
    GCHECK_EQ_STR(tagsAt("The last test run"), "ev-prose ev-heading");
    GCHECK_EQ_STR(tagsAt("Commands\n"), "ev-prose ev-heading");
    // An output in the view's own fixed-width font, no font of a tag's.
    GCHECK_EQ_STR(tagsAt("status line 2"), "ev-indent");
    GCHECK(gtk_widget_has_css_class(ev()->commandsView(), "monospace"));
    // The commands' part as tall as its lines: none hidden in a sub-window.
    size_t cmdLines = 0;
    for (char c : ev()->commandsText()) cmdLines += c == '\n';
    MCGuiNote("%s: %zu lines of commands under the heading, %.0f px of page below it", when, cmdLines,
              upper() - cmds);
    GCHECK(mono > 0 && upper() - cmds >= (double)cmdLines * mono * 0.9);
}

}  // namespace

MC_GUI_SUITE(evidence_page) {
    MCGuiStep("a transcript of eight commands, a long final message and a 1.2 MB output", [] {
        gCwd = MCGuiProject();
        const std::string dir = MCGuiScratch() + "/evidence-page";
        g_mkdir_with_parents(dir.c_str(), 0755);
        gPath = dir + "/" + kSess + ".jsonl";
        std::ofstream(gPath, std::ios::trunc) << transcript();
        gtk_window_get_default_size(MCGuiApp().window, &gWidth0, &gHeight0);
    });
    resize(1100, 760);
    MCGuiStep("the page opened in a tab", [] {
        gCpu0 = MCGuiThreadCpuMs();
        auto page = std::make_shared<EvidencePage>(gPath, "Fix the build and run the tests");
        MCGuiApp().editor->showPage(page);
    });
    MCGuiWait("it has read the transcript and the outputs' ends", 15, [] {
        return ev() && ev()->loaded() && ev()->outputsLoaded() && ev()->commandCount() == 8;
    });
    waitLaidOut("the page laid out", 20, [] {
        const double ms = MCGuiThreadCpuMs() - gCpu0;
        MCGuiNote("opening the page: %.0f ms of the main thread's CPU", ms);
        GCHECK_TIME(ms, 600, "opening the Evidence page");
    });
    MCGuiStep("one document: one scroller, every part at its whole height", [] {
        checkOneDocument("wide");
        MCGuiSnapshot(GTK_WIDGET(MCGuiApp().window), "evidence-wide");
    });
    MCGuiStep("scrolled to the end of the message", [] { scrollToText("Paragraph 36 of what"); });
    waitLaidOut("there", 10, [] {
        // The message's end, the last test run and the first commands, one
        // after the other.
        MCGuiSnapshot(GTK_WIDGET(MCGuiApp().window), "evidence-parts");
    });
    MCGuiStep("the wheel over the final message scrolls the page", [] {
        if (!haveEvidence()) return;
        gtk_adjustment_set_value(vadj(), 0);
        gValueBefore = value();
        double x = 0, y = 0;
        if (!GCHECK(pointOf("Paragraph 3 of what", &x, &y))) return;
        MCGuiScroll(ev()->commandsView(), 3, x + 40, y);
    });
    MCGuiWait("the page scrolled", 5, [] { return value() > gValueBefore + 20; });
    MCGuiStep("Page Down with the keyboard on the page scrolls it too", [] {
        if (!haveEvidence()) return;
        gtk_widget_grab_focus(ev()->focusWidget());
        gValueBefore = value();
        MCGuiKey("pagedown");
    });
    MCGuiWait("the page went down by about a page", 5, [] {
        return vadj() && value() > gValueBefore + gtk_adjustment_get_page_size(vadj()) / 2;
    });
    // ---- narrow
    resize(640, 760);
    waitLaidOut("the page laid out again at the narrow width", 20, [] {
        checkOneDocument("narrow");
        MCGuiSnapshot(GTK_WIDGET(MCGuiApp().window), "evidence-narrow");
        GtkWidget* title = labelWithClass("title-3");
        GtkWidget* info = labelWithClass("dim-label");
        if (!GCHECK(title && info)) return;
        // A long name and folder shorten rather than widen the page.
        GCHECK(pango_layout_is_ellipsized(gtk_label_get_layout(GTK_LABEL(info))) ||
               gtk_widget_get_width(info) < 600);
        GCHECK(gtk_widget_get_width(ev()->widget()) <= 640);
        GCHECK(gtk_widget_get_width(scroller()) <= 640);
    });
    resize(1100, 760);
    waitLaidOut("wide again", 20);
    // ---- Show all: the page grows, no sub-window
    MCGuiStep("Show all clicked on the 1.2 MB output", [] {
        if (!haveEvidence()) return;
        scrollToText("Show all");
    });
    waitLaidOut("there", 10);
    MCGuiWait("the link is on screen", 5, [] {
        double x = 0, y = 0;
        return pointOf("Show all", &x, &y) && y > 0 && y < gtk_widget_get_height(ev()->commandsView());
    });
    MCGuiStep("(clicked)", [] {
        double x = 0, y = 0;
        if (!GCHECK(pointOf("Show all", &x, &y))) return;
        gUpperBefore = upper();
        watchStalls(true);
        gCpu0 = MCGuiThreadCpuMs();
        MCGuiClick(ev()->commandsView(), x + 8, y);
    });
    MCGuiWait("the whole output is read", 15, [] { return ev() && ev()->isExpanded(2); });
    waitLaidOut("the page laid out with it", 60, [] {
        const double ms = MCGuiThreadCpuMs() - gCpu0;
        watchStalls(false);
        MCGuiNote("Show all on a 1 MB output: %.0f ms of the main thread's CPU, its longest "
                  "stall %.0f ms; the page %.0f px, was %.0f", ms, gMaxStall, upper(), gUpperBefore);
        GCHECK_TIME(ms, 4000, "showing a 1 MB output in the Evidence page");
        GCHECK_TIME(gMaxStall, 250, "the longest stall while a 1 MB output is laid out");
    });
    MCGuiStep("the page's own scroll grew by the output's height; still one scroller", [] {
        if (!haveEvidence()) return;
        const std::string c = ev()->commandsText();
        GCHECK(has(c, "build line 10000:") && has(c, "(cut at 1 MB)"));
        GCHECK(!has(c, "build line 23999:"));
        // About 20,000 lines of the output, each a line tall.
        GCHECK(upper() > gUpperBefore + 15000 * gLineH);
        checkOneDocument("expanded");
        scrollToText("build line 10000:");
    });
    waitLaidOut("scrolled into the output", 10, [] { GCHECK(has(topLine(), "build line 10000:")); });
    MCGuiStep("(a picture of it)", [] { MCGuiSnapshot(GTK_WIDGET(MCGuiApp().window), "evidence-expanded"); });
    MCGuiStep("Show less clicked", [] { scrollToText("Show less"); });
    waitLaidOut("there", 10);
    MCGuiWait("the link is on screen", 5, [] {
        double x = 0, y = 0;
        return pointOf("Show less", &x, &y) && y > 0 && y < gtk_widget_get_height(ev()->commandsView());
    });
    MCGuiStep("(clicked)", [] {
        double x = 0, y = 0;
        if (!GCHECK(pointOf("Show less", &x, &y))) return;
        MCGuiClick(ev()->commandsView(), x + 8, y);
    });
    MCGuiWait("the ends are back", 10, [] { return ev() && !ev()->isExpanded(2); });
    waitLaidOut("the page laid out without it", 20, [] {
        MCGuiNote("the page %.0f px, was %.0f before Show all", upper(), gUpperBefore);
        GCHECK(upper() < gUpperBefore + 40 * gLineH);
        GCHECK(!has(pageText(), "build line 10000:"));
    });
    // ---- the place kept while the transcript grows
    MCGuiStep("scrolled to the second command's output", [] { scrollToText("source file 10"); });
    waitLaidOut("there", 10, [] { GCHECK_EQ_STR(topLine(), "source file 10"); });
    MCGuiStep("a ninth command appended to the transcript", [] {
        gTopBefore = topLine();
        gValueBefore = value();
        std::ofstream(gPath, std::ios::app)
            << bash("c8", "git log --oneline -3", "Read the log", lines("log line", 3), 10);
    });
    MCGuiWait("the page has it", 15, [] {
        return ev() && ev()->commandCount() == 9 && ev()->outputsLoaded() &&
               has(ev()->commandsText(), "log line 3");
    });
    waitLaidOut("laid out", 20, [] {
        MCGuiNote("the top line \"%s\" at %.0f, was \"%s\" at %.0f", topLine().c_str(), value(),
                  gTopBefore.c_str(), gValueBefore);
        GCHECK_EQ_STR(topLine(), gTopBefore);
    });
    // The agent says more while the commands are read: the part above the
    // view is rewritten, a paragraph longer, and the view stays on its line.
    MCGuiStep("a longer final message appended to the transcript", [] {
        gTopBefore = topLine();
        gValueBefore = value();
        std::ofstream(gPath, std::ios::app)
            << head("assistant", 5) +
                   "\"message\":{\"id\":\"msg_final2\",\"role\":\"assistant\",\"content\":[{\"type\":"
                   "\"text\",\"text\":\"A newer last word.\\n" + finalMessage() + "\"}]}}\n";
    });
    MCGuiWait("the page has it", 15, [] {
        return ev() && ev()->outputsLoaded() && has(ev()->finalMessageText(), "A newer last word.") &&
               has(pageText(), "A newer last word.");
    });
    waitLaidOut("laid out", 20, [] {
        MCGuiNote("the top line \"%s\" at %.0f, was \"%s\" at %.0f", topLine().c_str(), value(),
                  gTopBefore.c_str(), gValueBefore);
        GCHECK_EQ_STR(topLine(), gTopBefore);
        GCHECK(value() > gValueBefore);   // a paragraph more above it
    });
    // ---- one CSS class sets the page's sizes
    MCGuiStep("a font size on .minicode-evidence makes all of the page's text larger", [] {
        if (!haveEvidence()) return;
        GtkWidget* title = labelWithClass("title-3");
        if (!GCHECK(title != nullptr)) return;
        int tw = 0, th = 0;
        pango_layout_get_pixel_size(gtk_label_get_layout(GTK_LABEL(title)), &tw, &th);
        gValueBefore = th;   // the title's height
        gMsgH = lineHeightAt("Paragraph 1 of what");
        gMonoH = lineHeightAt("status line 1");
        gSizeCss = gtk_css_provider_new();
        gtk_css_provider_load_from_string(gSizeCss, ".minicode-evidence { font-size: 24pt; }");
        gtk_style_context_add_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(gSizeCss),
                                                   GTK_STYLE_PROVIDER_PRIORITY_USER + 10);
    });
    waitLaidOut("laid out larger", 20, [] {
        GtkWidget* title = labelWithClass("title-3");
        if (!GCHECK(title != nullptr)) return;
        int tw = 0, th = 0;
        pango_layout_get_pixel_size(gtk_label_get_layout(GTK_LABEL(title)), &tw, &th);
        const int h = lineHeightAt("Paragraph 1 of what"), ch = lineHeightAt("status line 1");
        MCGuiNote("at 24pt: the title %d px tall (was %.0f), a line of the message %d (was %d), "
                  "of a command's output %d (was %d)", th, gValueBefore, h, gMsgH, ch, gMonoH);
        GCHECK(th > gValueBefore * 1.4);
        GCHECK(gMsgH > 0 && h > gMsgH * 1.4);
        GCHECK(gMonoH > 0 && ch > gMonoH * 1.4);
        MCGuiSnapshot(GTK_WIDGET(MCGuiApp().window), "evidence-24pt");
    });
    MCGuiStep("the size rule taken away", [] {
        if (!gSizeCss) return;
        gtk_style_context_remove_provider_for_display(gdk_display_get_default(), GTK_STYLE_PROVIDER(gSizeCss));
        g_clear_object(&gSizeCss);
    });
    MCGuiStep("the page's tab closed, the window as it was", [] {
        if (auto* d = MCGuiApp().editor->active())
            if (ev()) MCGuiApp().editor->closeTab(d);
        gtk_window_set_default_size(MCGuiApp().window, gWidth0 > 0 ? gWidth0 : 1100,
                                    gHeight0 > 0 ? gHeight0 : 720);
    });
    MCGuiWait("closed", 5, [] { return ev() == nullptr; });
}
