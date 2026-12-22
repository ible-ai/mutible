// EvidencePage.cpp — see EvidencePage.h.
#include "EvidencePage.h"

#include <algorithm>

#include "AgentTranscript.h"
#include "AgentView.h"

namespace {
const size_t kExpandBytes = 1 << 20;   // a whole output, shown up to 1 MB

std::string outputKey(const AgentEvidence::Command& c) {
    return c.toolUseId + "@" + std::to_string(c.output.offset) + "+" +
           std::to_string(c.output.length);
}

GtkTextTag* tagNamed(GtkTextBuffer* b, const char* name, const char* prop = nullptr,
                     const char* value = nullptr) {
    GtkTextTagTable* t = gtk_text_buffer_get_tag_table(b);
    GtkTextTag* tag = gtk_text_tag_table_lookup(t, name);
    if (tag) return tag;
    tag = gtk_text_buffer_create_tag(b, name, nullptr);
    if (prop) g_object_set(tag, prop, value, nullptr);
    return tag;
}

// FNV-1a, over a part's text and tags.
void sumIn(uint64_t& h, const std::string& s) {
    for (unsigned char c : s) {
        h ^= c;
        h *= 1099511628211ull;
    }
    h ^= 0xff;
    h *= 1099511628211ull;
}

// The family of the desktop's interface font (the labels'), for the prose
// in a view whose own font is the fixed-width one.
std::string interfaceFamily() {
    std::string family = "sans-serif";
    gchar* name = nullptr;
    if (GtkSettings* st = gtk_settings_get_default()) g_object_get(st, "gtk-font-name", &name, nullptr);
    if (name) {
        PangoFontDescription* d = pango_font_description_from_string(name);
        if (const char* f = pango_font_description_get_family(d)) family = f;
        pango_font_description_free(d);
        g_free(name);
    }
    return family;
}

// Where the page's parts begin, by mark: the checks find them so.
const char* const kMarks[] = {"ev-claim", "ev-test", "ev-commands"};
}  // namespace

namespace {

// The page's least height is none of the window's: the title and the line
// under it at their height, the scroll in the rest, and in a pane shorter
// than the two lines the page cut off at the bottom. As a box, its least
// height was theirs, which agents.font-size grows (title-3 is 150% of it),
// so the page on show at 30 points made a 640 x 420 window 445 px tall
// (HANDOFF item 183's window checks).
void pageMeasure(GtkWidget* w, GtkOrientation o, int forSize, int* min, int* nat, int* minBase,
                 int* natBase) {
    *minBase = *natBase = -1;
    *min = *nat = 0;
    for (GtkWidget* c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c)) {
        if (!gtk_widget_should_layout(c)) continue;
        int cmin = 0, cnat = 0;
        gtk_widget_measure(c, o, o == GTK_ORIENTATION_VERTICAL ? forSize : -1, &cmin, &cnat,
                           nullptr, nullptr);
        if (o == GTK_ORIENTATION_HORIZONTAL) {
            *min = std::max(*min, cmin);
            *nat = std::max(*nat, cnat);
        } else {
            *nat += cnat;   // the least height stays none
        }
    }
}

void pageAllocate(GtkWidget* w, int width, int height, int) {
    int y = 0;
    GtkWidget* last = nullptr;
    for (GtkWidget* c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c))
        if (gtk_widget_should_layout(c)) last = c;
    for (GtkWidget* c = gtk_widget_get_first_child(w); c; c = gtk_widget_get_next_sibling(c)) {
        if (!gtk_widget_should_layout(c)) continue;
        int cmin = 0;
        gtk_widget_measure(c, GTK_ORIENTATION_VERTICAL, width, &cmin, nullptr, nullptr, nullptr);
        const int h = c == last ? std::max(cmin, height - y) : cmin;
        const GtkAllocation a = {0, y, width, h};
        gtk_widget_size_allocate(c, &a, -1);
        y += h;
    }
}

}  // namespace

EvidencePage::EvidencePage(const std::string& transcript, const std::string& name,
                           const std::string& folder)
    : transcript_(transcript), name_(name), folder_(folder) {
    reader_ = std::make_unique<AgentEvidence::Reader>(transcript);
    root_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    g_object_ref_sink(root_);
    gtk_widget_add_css_class(root_, kCssClass);
    gtk_widget_set_layout_manager(root_, gtk_custom_layout_new(
        [](GtkWidget*) { return GTK_SIZE_REQUEST_HEIGHT_FOR_WIDTH; }, pageMeasure, pageAllocate));
    gtk_widget_set_overflow(root_, GTK_OVERFLOW_HIDDEN);
    // The title and the line under it (the session's folder, its counts)
    // stay above the scroll, and shorten with "…" rather than set the page's
    // least width: unshortened, a long folder made the page, and every page
    // sharing the editor's slot with it, wider than the window, their right
    // ends (Apply to Main…) out of reach.
    GtkWidget* header = gtk_box_new(GTK_ORIENTATION_VERTICAL, 4);
    gtk_widget_set_margin_start(header, 12);
    gtk_widget_set_margin_end(header, 12);
    gtk_widget_set_margin_top(header, 10);
    gtk_widget_set_margin_bottom(header, 6);
    title_ = gtk_label_new(name.c_str());
    gtk_widget_set_halign(title_, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(title_), PANGO_ELLIPSIZE_END);
    gtk_widget_add_css_class(title_, "title-3");
    info_ = gtk_label_new("");
    gtk_widget_set_halign(info_, GTK_ALIGN_START);
    gtk_label_set_ellipsize(GTK_LABEL(info_), PANGO_ELLIPSIZE_MIDDLE);
    gtk_widget_add_css_class(info_, "dim-label");
    gtk_box_append(GTK_BOX(header), title_);
    gtk_box_append(GTK_BOX(header), info_);
    gtk_box_append(GTK_BOX(root_), header);
    // The rest is one text view, the scrolled window's own child: GTK lays
    // it out a screen at a time, and the whole page scrolls as one.
    scroll_ = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll_), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll_, TRUE);
    gtk_widget_set_hexpand(scroll_, TRUE);
    commands_ = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(commands_), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(commands_), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(commands_), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(commands_), 12);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(commands_), 12);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(commands_), 4);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(commands_), 16);
    // Fixed width, as the commands always were, so the bulk of the page (an
    // output shown whole is up to 1 MB) needs no font tag; the prose above
    // the commands is in the interface font (ev-prose). WORD_CHAR wrapping
    // breaks a word longer than the pane (a path, a command) too, or its
    // width would become the page's least and cut the page off at the right.
    gtk_widget_add_css_class(commands_, "monospace");
    buffer_ = gtk_text_view_get_buffer(GTK_TEXT_VIEW(commands_));
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll_), commands_);
    gtk_box_append(GTK_BOX(root_), scroll_);
    // The tags, in priority order (a later one wins where two set the same
    // thing). None sets a size, so the page's font sets them all.
    tagNamed(buffer_, "ev-prose", "family", interfaceFamily().c_str());
    g_object_set(tagNamed(buffer_, "ev-heading"), "weight", 700, "pixels-above-lines", 14, "pixels-below-lines", 4, nullptr);
    g_object_set(tagNamed(buffer_, "ev-top"), "pixels-above-lines", 2, nullptr);
    g_object_set(tagNamed(buffer_, "ev-bold"), "weight", 700, nullptr);
    tagNamed(buffer_, "ev-muted", "foreground", "#9CA3AF");
    tagNamed(buffer_, "ev-red", "foreground", "#F14C4C");
    tagNamed(buffer_, "ev-green", "foreground", "#73C991");
    GtkTextTag* test = tagNamed(buffer_, "ev-test", "background", "#E2C08D");
    g_object_set(test, "foreground", "#1E1E1E", nullptr);
    g_object_set(tagNamed(buffer_, "ev-indent"), "left-margin", 40, nullptr);
    GtkTextIter start;
    gtk_text_buffer_get_start_iter(buffer_, &start);
    for (const char* m : kMarks) gtk_text_buffer_create_mark(buffer_, m, &start, TRUE);
    gtk_text_buffer_create_mark(buffer_, "ev-place", &start, TRUE);
    GtkGesture* click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), 1);
    g_signal_connect(click, "released", G_CALLBACK(onPressed), this);
    gtk_widget_add_controller(commands_, GTK_EVENT_CONTROLLER(click));
    render();
    timer_ = g_timeout_add_seconds(2, &EvidencePage::tick, this);
    update();
}

EvidencePage::~EvidencePage() {
    *alive_ = false;
    closed_ = true;
    if (timer_) g_source_remove(timer_);
    if (worker_.joinable()) worker_.join();
    g_object_unref(root_);
}

int EvidencePage::tick(void* p) {
    static_cast<EvidencePage*>(p)->update();
    return G_SOURCE_CONTINUE;
}

void EvidencePage::update() {
    if (closed_) return;
    if (updating_) { again_ = true; return; }
    updating_ = true;
    if (worker_.joinable()) worker_.join();
    worker_ = std::thread([this] { work(); });
}

// On the worker: the commands, then each output's ends, published in two
// steps so the list shows at once and the outputs fill in. An output read
// before shows in the first step too, so a page read again (every two
// seconds while the session runs) never flashes back to "Reading the
// output…" and stays where it is.
void EvidencePage::work() {
    struct Pack { EvidencePage* page; std::shared_ptr<bool> alive; Shown s; };
    auto publish = [this](Shown s) {
        Pack* p = new Pack{this, alive_, std::move(s)};
        g_idle_add(
            [](gpointer d) -> gboolean {
                std::unique_ptr<Pack> pk(static_cast<Pack*>(d));
                if (*pk->alive) pk->page->show(std::move(pk->s));
                return G_SOURCE_REMOVE;
            },
            p);
    };
    std::unique_lock<std::mutex> lock(mutex_);
    const AgentTranscript::Fs fs = AgentTranscript::posixFs();
    const bool changed = reader_->update(fs) || !started_ || force_;
    force_ = false;
    started_ = true;
    const AgentEvidence::Evidence& ev = reader_->evidence();
    // Antigravity's lines name no folder: its session's, from the panel.
    const std::string evCwd = ev.cwd.empty() ? folder_ : ev.cwd;
    const bool agy = AgentTranscript::isAntigravityTranscript(transcript_);

    auto make = [&](bool withOutputs) {
        Shown sh;
        sh.final = ev.finalMessage + (ev.finalCut ? "…" : "");
        sh.cwd = evCwd;
        sh.lastTest = ev.lastTest;
        sh.outputs = withOutputs;
        size_t tests = 0;
        for (size_t i = 0; i < ev.commands.size(); i++) {
            const AgentEvidence::Command& c = ev.commands[i];
            Cmd m;
            m.desc = c.description;
            m.command = c.command;
            m.commandCut = c.commandCut;
            m.cwd = c.cwd.empty() ? evCwd : c.cwd;
            m.answered = c.answered;
            m.isError = c.isError;
            m.result = AgentView::resultWord(c);
            m.isTest = c.test != AgentEvidence::TestTool::None;
            if (m.isTest) tests++;
            m.testName = AgentEvidence::testToolName(c.test);
            m.summary = AgentView::summaryText(c.summary);
            m.summaryLine = c.summary.line;
            m.summaryFailed = c.summary.found && (c.summary.failed > 0 || c.summary.errors > 0);
            if (!c.answered) {
                m.loaded = true;
                sh.cmds.push_back(std::move(m));
                continue;
            }
            const std::string key = outputKey(c);
            auto it = outputs_.find(key);
            const bool wantFull = wantFull_.count(i) && wantFull_[i];
            if (withOutputs) {
                const bool live = c.inBackground;   // still being written: read it again
                if (it == outputs_.end() || live) {
                    Loaded lo;
                    if (it != outputs_.end()) lo = it->second;
                    if (!c.persistedPath.empty()) {
                        lo.out = AgentTranscript::readTextFile(fs, c.persistedPath, 20, 20);
                        lo.out.persistedPath = c.persistedPath;
                    } else if (!c.output.empty()) {
                        lo.out = AgentTranscript::readOutput(fs, transcript_, c.output, 20, 20);
                        if (!lo.out.persistedPath.empty()) {
                            std::string p = lo.out.persistedPath;
                            lo.out = AgentTranscript::readTextFile(fs, p, 20, 20);
                            lo.out.persistedPath = p;
                        }
                    }
                    it = outputs_.insert_or_assign(key, lo).first;
                }
                Loaded& lo = it->second;
                if (wantFull && !lo.haveFull) {
                    bool cut = false;
                    if (!lo.out.persistedPath.empty()) {
                        std::string data;
                        fs.read(lo.out.persistedPath, 0, kExpandBytes + 1, &data);
                        cut = data.size() > kExpandBytes;
                        if (cut) data.resize(kExpandBytes);
                        lo.full = data;
                    } else {
                        lo.full = AgentTranscript::readOutputText(fs, transcript_, c.output,
                                                                  kExpandBytes, &cut);
                    }
                    lo.full = AgentEvidence::stripAnsi(lo.full);
                    lo.haveFull = true;
                    lo.fullCut = cut;
                }
            }
            if (it != outputs_.end()) {
                const Loaded& lo = it->second;
                m.loaded = true;
                m.head = lo.out.head;
                m.tail = lo.out.tail;
                m.omitted = lo.out.omitted;
                m.whole = lo.out.whole;
                if (wantFull && lo.haveFull) {
                    m.full = lo.full;
                    m.haveFull = true;
                    m.fullCut = lo.fullCut;
                }
            }
            sh.cmds.push_back(std::move(m));
        }
        std::vector<std::string> parts;
        if (!evCwd.empty()) parts.push_back(evCwd);
        parts.push_back(std::to_string(ev.commands.size()) +
                        (ev.commands.size() == 1 ? " command, " : " commands, ") +
                        std::to_string(tests) + (tests == 1 ? " test run" : " test runs"));
        if (!ev.versions.empty()) {
            std::string v = agy ? "Antigravity " : "Claude Code ";
            for (size_t i = 0; i < ev.versions.size(); i++) v += (i ? ", " : "") + ev.versions[i];
            parts.push_back(v);
        }
        if (ev.badLines > 0)
            parts.push_back(std::to_string(ev.badLines) + " unreadable " +
                            (ev.badLines == 1 ? "line" : "lines") + " skipped");
        for (size_t i = 0; i < parts.size(); i++) sh.info += (i ? "  ·  " : "") + parts[i];
        return sh;
    };
    if (changed) {
        publish(make(false));
        publish(make(true));
    } else {
        Shown none;   // nothing to show; only ends the update
        none.outputs = true;
        none.lastTest = -2;
        publish(std::move(none));
    }
}

void EvidencePage::show(Shown s) {
    if (s.lastTest != -2) {
        cmds_ = std::move(s.cmds);
        final_ = std::move(s.final);
        cwd_ = std::move(s.cwd);
        info2_ = std::move(s.info);
        lastTest_ = s.lastTest;
        loaded_ = true;
        outputsLoaded_ = s.outputs;   // the first of a pair shows the list without new outputs
        render();
    }
    if (s.outputs) {
        updating_ = false;
        if (again_) {
            again_ = false;
            update();
        }
    }
}

std::string EvidencePage::finalMessageText() const { return final_; }

std::string EvidencePage::commandsText() const {
    GtkTextIter a, b;
    gtk_text_buffer_get_iter_at_mark(buffer_, &a, gtk_text_buffer_get_mark(buffer_, "ev-commands"));
    gtk_text_buffer_get_end_iter(buffer_, &b);
    char* t = gtk_text_buffer_get_text(buffer_, &a, &b, FALSE);
    std::string s = t ? t : "";
    g_free(t);
    return s;
}

std::string EvidencePage::pageText() const {
    GtkTextIter a, b;
    gtk_text_buffer_get_bounds(buffer_, &a, &b);
    char* t = gtk_text_buffer_get_text(buffer_, &a, &b, FALSE);
    std::string s = t ? t : "";
    g_free(t);
    return s;
}

// The last test run's part, and lastTestText_ (its text, for the checks).
void EvidencePage::lastTestPart(Part& p) {
    std::string& s = lastTestText_;
    s.clear();
    // In the interface font, but for the command and the line it printed.
    auto add = [&](const std::string& text, std::vector<std::string> tags) {
        s += text;
        tags.insert(tags.begin(), "ev-prose");
        p.runs.push_back({text, std::move(tags)});
    };
    if (lastTest_ < 0 || lastTest_ >= (int)cmds_.size()) {
        add("No test command was run.", {"ev-muted"});
    } else {
        const Cmd& c = cmds_[(size_t)lastTest_];
        if (!c.summary.empty())
            add(c.summary + "\n", {"ev-bold", c.summaryFailed ? "ev-red" : "ev-green"});
        add(!c.answered ? "still running"
            : c.isError ? "the command reported an error"
                        : "the command reported no error",
            {});
        if (c.summary.empty() && c.answered) add("\nno test summary found in its output", {"ev-muted"});
        add("\n", {});
        if (!c.desc.empty()) add(c.desc + "\n", {});
        std::string cmd = c.command.size() > 300 ? c.command.substr(0, 300) + "…" : c.command;
        s += "$ " + cmd;
        p.runs.push_back({"$ " + cmd, {"ev-muted"}});
        if (!c.summaryLine.empty() && c.summaryLine != c.summary) {
            s += "\n" + c.summaryLine;
            p.runs.push_back({"\n" + c.summaryLine, {}});
        }
    }
    p.runs.push_back({"\n", {}});
}

// The page as parts: what the agent said, the last test run, the Commands
// heading, then a part for each command.
std::vector<EvidencePage::Part> EvidencePage::parts() {
    std::vector<Part> out;
    Part claim;
    claim.runs.push_back({"What the agent said\n", {"ev-prose", "ev-heading", "ev-top"}});
    if (final_.empty()) claim.runs.push_back({"(The session has no reply with text yet.)", {"ev-prose", "ev-muted"}});
    else claim.runs.push_back({final_, {"ev-prose"}});
    claim.runs.push_back({"\n", {"ev-prose"}});
    out.push_back(std::move(claim));
    Part test;
    test.runs.push_back({"The last test run\n", {"ev-prose", "ev-heading"}});
    lastTestPart(test);
    out.push_back(std::move(test));
    Part heading;
    heading.runs.push_back({"Commands\n", {"ev-prose", "ev-heading"}});
    if (!loaded_) heading.runs.push_back({"Reading the transcript…\n", {"ev-muted"}});
    else if (cmds_.empty()) heading.runs.push_back({"This session ran no shell commands.\n", {"ev-muted"}});
    out.push_back(std::move(heading));
    for (size_t i = 0; i < cmds_.size(); i++) {
        const Cmd& c = cmds_[i];
        const std::string n = std::to_string(i);
        Part p;
        auto add = [&](const std::string& text, std::vector<std::string> tags) {
            p.runs.push_back({text, std::move(tags)});
        };
        auto link = [&](const std::string& text, const std::string& name, bool indented) {
            GtkTextTag* t = tagNamed(buffer_, name.c_str(), "foreground", "#4EA1F7");
            g_object_set(t, "underline", PANGO_UNDERLINE_SINGLE, nullptr);
            std::vector<std::string> tags{name};
            if (indented) tags.push_back("ev-indent");
            add(text, std::move(tags));
        };
        add((i ? "\n" : "") + std::to_string(i + 1) + "  ", {"ev-muted"});
        if (c.desc.empty()) add("(no description)", {"ev-muted"});
        else add(c.desc, {"ev-bold"});
        if (c.isTest) {
            add("   ", {});
            add(" TEST " + c.testName + " ", {"ev-test", "ev-bold"});
        }
        add("   ", {});
        add(c.result, {!c.answered ? "ev-muted" : c.isError ? "ev-red" : "ev-green", "ev-bold"});
        add("   ", {});
        link("Open in Terminal", "ev:terminal:" + n, false);
        add("\n", {});
        add("$ " + c.command + (c.commandCut ? " …(cut)" : "") + "\n", {"ev-muted", "ev-indent"});
        if (c.isTest && c.answered)
            add((c.summary.empty() ? "no test summary found in its output" : c.summary) + "\n",
                {"ev-bold", "ev-indent",
                 c.summary.empty() ? "ev-muted" : c.summaryFailed ? "ev-red" : "ev-green"});
        if (!c.answered) {
            add("(no result yet)\n", {"ev-muted", "ev-indent"});
        } else if (!c.loaded) {
            add("Reading the output…\n", {"ev-muted", "ev-indent"});
        } else if (c.haveFull) {
            add(c.full, {"ev-indent"});
            if (c.full.empty() || c.full.back() != '\n') add("\n", {});
            if (c.fullCut) add("(cut at 1 MB)\n", {"ev-muted", "ev-indent"});
            link("Show less", "ev:less:" + n, true);
            add("\n", {});
        } else if (c.head.empty() && c.tail.empty()) {
            add("(no output)\n", {"ev-muted", "ev-indent"});
        } else {
            std::string head;
            for (const std::string& l : c.head) head += l + "\n";
            add(head, {"ev-indent"});
            if (!c.whole) {
                add("⋯ " + AgentView::moreLinesText(c.omitted) + "  ", {"ev-muted", "ev-indent"});
                link("Show all", "ev:expand:" + n, true);
                add("\n", {});
            }
            std::string tail;
            for (const std::string& l : c.tail) tail += l + "\n";
            add(tail, {"ev-indent"});
        }
        out.push_back(std::move(p));
    }
    return out;
}

void EvidencePage::render() {
    gtk_label_set_text(GTK_LABEL(info_), info2_.c_str());
    gtk_widget_set_tooltip_text(info_, info2_.c_str());   // whole, when shortened
    write(parts());
}

void EvidencePage::insertRuns(int at, const std::vector<Run>& runs) {
    for (const Run& r : runs) {
        if (r.text.empty()) continue;
        GtkTextIter it;
        gtk_text_buffer_get_iter_at_offset(buffer_, &it, at);
        gtk_text_buffer_insert(buffer_, &it, r.text.c_str(), (int)r.text.size());
        const int end = gtk_text_iter_get_offset(&it);
        GtkTextIter a, b;
        gtk_text_buffer_get_iter_at_offset(buffer_, &a, at);
        gtk_text_buffer_get_iter_at_offset(buffer_, &b, end);
        // Text put in before a part takes the tags that begin there (the
        // next part's heading made a rewritten message bold): none but its own.
        gtk_text_buffer_remove_all_tags(buffer_, &a, &b);
        for (const std::string& t : r.tags) {
            gtk_text_buffer_get_iter_at_offset(buffer_, &a, at);
            gtk_text_buffer_get_iter_at_offset(buffer_, &b, end);
            gtk_text_buffer_apply_tag_by_name(buffer_, t.c_str(), &a, &b);
        }
        at = end;
    }
}

// Puts `parts` in the buffer, rewriting only the parts that changed (the
// last first, so the offsets before each stay right). Text rewritten above
// the view leaves it where it was (the text view keeps its top paragraph in
// place); when the part at the top of the view is itself rewritten (its
// output arrived, Show all, Show less), the view goes back to the same
// place in it, or to its start when that place is gone.
void EvidencePage::write(std::vector<Part> parts) {
    for (Part& p : parts) {
        p.sum = 14695981039346656037ull;
        p.chars = 0;
        for (const Run& r : p.runs) {
            sumIn(p.sum, r.text);
            for (const std::string& t : r.tags) sumIn(p.sum, t);
            sumIn(p.sum, "\x01");
            p.chars += (int)g_utf8_strlen(r.text.c_str(), (gssize)r.text.size());
        }
    }
    std::vector<int> start(shown_.size() + 1, 0);
    for (size_t i = 0; i < shown_.size(); i++) start[i + 1] = start[i] + shown_[i].chars;
    // The view's top, as a part and a place in it.
    int topPart = -1, topOffset = 0;
    if (gtk_widget_get_mapped(commands_)) {
        GdkRectangle r;
        gtk_text_view_get_visible_rect(GTK_TEXT_VIEW(commands_), &r);
        GtkTextIter it;
        gtk_text_view_get_iter_at_location(GTK_TEXT_VIEW(commands_), &it, 0, r.y);
        const int top = gtk_text_iter_get_offset(&it);
        for (size_t i = 0; i < shown_.size(); i++)
            if (top >= start[i] && top < start[i + 1]) {
                topPart = (int)i;
                topOffset = top - start[i];
            }
    }
    bool topRewritten = false;
    const size_t common = std::min(parts.size(), shown_.size());
    GtkTextIter a, b;
    if (shown_.size() > common) {   // parts gone from the end
        gtk_text_buffer_get_iter_at_offset(buffer_, &a, start[common]);
        gtk_text_buffer_get_end_iter(buffer_, &b);
        gtk_text_buffer_delete(buffer_, &a, &b);
        if (topPart >= (int)common) topRewritten = true;
    }
    for (size_t i = common; i < parts.size(); i++) {   // new parts at the end
        gtk_text_buffer_get_end_iter(buffer_, &b);
        insertRuns(gtk_text_iter_get_offset(&b), parts[i].runs);
    }
    for (size_t i = common; i-- > 0;) {
        if (parts[i].sum == shown_[i].sum && parts[i].chars == shown_[i].chars) continue;
        gtk_text_buffer_get_iter_at_offset(buffer_, &a, start[i]);
        gtk_text_buffer_get_iter_at_offset(buffer_, &b, start[i + 1]);
        gtk_text_buffer_delete(buffer_, &a, &b);
        insertRuns(start[i], parts[i].runs);
        if ((int)i == topPart) topRewritten = true;
    }
    shown_ = std::move(parts);
    for (Part& p : shown_) std::vector<Run>().swap(p.runs);   // the buffer has the text
    std::vector<int> now(shown_.size() + 1, 0);
    for (size_t i = 0; i < shown_.size(); i++) now[i + 1] = now[i] + shown_[i].chars;
    for (size_t i = 0; i < 3 && i < shown_.size(); i++) {
        gtk_text_buffer_get_iter_at_offset(buffer_, &a, now[i]);
        gtk_text_buffer_move_mark_by_name(buffer_, kMarks[i], &a);
    }
    if (topRewritten) {
        int at = 0;
        if (topPart < (int)shown_.size())
            at = now[(size_t)topPart] + (topOffset < shown_[(size_t)topPart].chars ? topOffset : 0);
        else
            at = now.back();
        gtk_text_buffer_get_iter_at_offset(buffer_, &a, at);
        GtkTextMark* place = gtk_text_buffer_get_mark(buffer_, "ev-place");
        gtk_text_buffer_move_mark(buffer_, place, &a);
        gtk_text_view_scroll_to_mark(GTK_TEXT_VIEW(commands_), place, 0, TRUE, 0, 0);
    }
}

void EvidencePage::expand(size_t index) {
    if (index >= cmds_.size()) return;
    {
        std::lock_guard<std::mutex> g(mutex_);
        wantFull_[index] = true;
        force_ = true;
    }
    update();
}

void EvidencePage::collapse(size_t index) {
    if (index >= cmds_.size()) return;
    {
        std::lock_guard<std::mutex> g(mutex_);
        wantFull_[index] = false;
    }
    cmds_[index].haveFull = false;
    cmds_[index].full.clear();
    render();
}

void EvidencePage::openInTerminal(size_t index) {
    if (index >= cmds_.size() || !onOpenInTerminal) return;
    const Cmd& c = cmds_[index];
    onOpenInTerminal(c.command, c.cwd.empty() ? cwd_ : c.cwd);
}

bool EvidencePage::linkAt(double x, double y, std::string* name) const {
    int bx = 0, by = 0;
    gtk_text_view_window_to_buffer_coords(GTK_TEXT_VIEW(commands_), GTK_TEXT_WINDOW_WIDGET,
                                          (int)x, (int)y, &bx, &by);
    GtkTextIter it;
    if (!gtk_text_view_get_iter_at_location(GTK_TEXT_VIEW(commands_), &it, bx, by)) return false;
    GSList* tags = gtk_text_iter_get_tags(&it);
    bool found = false;
    for (GSList* l = tags; l; l = l->next) {
        gchar* n = nullptr;
        g_object_get(l->data, "name", &n, nullptr);
        if (n && g_str_has_prefix(n, "ev:")) {
            if (name) *name = n;
            found = true;
        }
        g_free(n);
    }
    g_slist_free(tags);
    return found;
}

void EvidencePage::onPressed(GtkGestureClick*, int, double x, double y, gpointer p) {
    EvidencePage* self = static_cast<EvidencePage*>(p);
    GtkTextIter a, b;
    if (gtk_text_buffer_get_selection_bounds(self->buffer_, &a, &b)) return;   // a selection drag
    std::string name;
    if (!self->linkAt(x, y, &name)) return;
    const size_t last = name.rfind(':');
    const size_t i = (size_t)std::atol(name.c_str() + last + 1);
    if (name.compare(0, 10, "ev:expand:") == 0) self->expand(i);
    else if (name.compare(0, 8, "ev:less:") == 0) self->collapse(i);
    else if (name.compare(0, 12, "ev:terminal:") == 0) self->openInTerminal(i);
}
