// ConversationAsk.cpp — see ConversationAsk.h.
#include "ConversationAsk.h"

#include "CompareDecision.h"
#include "ComparePanes.h"
#include "ConversationSession.h"

#include <sys/stat.h>

#include <thread>

namespace {

// Bigger than this a file is not compared (openDiff's limit, IdeLinkServer.cpp).
constexpr long long kMostBytes = 16ll << 20;

std::string baseName(const std::string& path) {
    const size_t slash = path.rfind('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

bool blank(const std::string& s) {
    for (char c : s)
        if (!g_ascii_isspace(c)) return false;
    return true;
}

GtkWidget* wrapLabel(const char* css) {
    GtkWidget* l = gtk_label_new("");
    gtk_label_set_wrap(GTK_LABEL(l), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(l), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_widget_set_halign(l, GTK_ALIGN_FILL);
    if (css) gtk_widget_add_css_class(l, css);
    gtk_widget_set_visible(l, FALSE);
    return l;
}

void setLabel(GtkWidget* l, const std::string& text) {
    gtk_label_set_text(GTK_LABEL(l), text.c_str());
    gtk_widget_set_visible(l, !text.empty());
}

}  // namespace

ConversationAsk::ConversationAsk(ConversationSession* session, Host host)
    : session_(session), host_(std::move(host)) {
    build();
}

ConversationAsk::~ConversationAsk() {
    close();
    *alive_ = false;
    if (bar_) g_object_unref(bar_);
}

// ------------------------------------------------------------ the bar

void ConversationAsk::build() {
    bar_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 6);
    g_object_ref_sink(bar_);
    gtk_widget_add_css_class(bar_, "minicode-conversation-ask");
    gtk_widget_set_focusable(bar_, TRUE);
    gtk_widget_set_visible(bar_, FALSE);
    headline_ = wrapLabel("minicode-conversation-ask-headline");
    more_ = wrapLabel("minicode-conversation-dim");
    detail_ = wrapLabel("minicode-conversation-dim");
    warning_ = wrapLabel("minicode-conversation-warn");
    note_ = wrapLabel("minicode-conversation-warn");
    rest_ = wrapLabel("minicode-conversation-warn");
    code_ = gtk_text_view_new();
    gtk_text_view_set_editable(GTK_TEXT_VIEW(code_), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(code_), FALSE);
    gtk_text_view_set_monospace(GTK_TEXT_VIEW(code_), TRUE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(code_), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(code_), 4);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(code_), 4);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(code_), 4);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(code_), 4);
    GtkTextBuffer* cb = gtk_text_view_get_buffer(GTK_TEXT_VIEW(code_));
    gtk_text_buffer_create_tag(cb, "removed", "foreground", "#F14C4C", nullptr);
    gtk_text_buffer_create_tag(cb, "added", "foreground", "#73C991", nullptr);
    codeScroll_ = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(codeScroll_), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(codeScroll_), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(codeScroll_), 220);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(codeScroll_), code_);
    gtk_widget_add_css_class(codeScroll_, "minicode-conversation-code");
    gtk_widget_set_visible(codeScroll_, FALSE);
    reason_ = gtk_entry_new();
    gtk_widget_add_css_class(reason_, "minicode-conversation-reason");
    buttons_ = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(buttons_), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(buttons_), FALSE);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(buttons_), 6);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(buttons_), 4);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(buttons_), 12);
    for (GtkWidget* w : {headline_, more_, detail_, codeScroll_, rest_, warning_, note_, reason_, buttons_})
        gtk_box_append(GTK_BOX(bar_), w);

    change_ = gtk_button_new_with_label("Show Change");
    gtk_widget_set_tooltip_text(change_, "Show the whole file before and after, in a tab beside the pane");
    g_signal_connect(change_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
        ConversationAsk* self = static_cast<ConversationAsk*>(p);
        if (!self->cmp_ || !self->host_.revealComparison || self->host_.revealComparison(self->cmp_.get()))
            return;
        // Its tab was closed: made again.
        self->closeComparison();
        self->readAgain();
    }), this);
    stop_ = gtk_button_new_with_label("Stop Turn");
    gtk_widget_set_tooltip_text(stop_, "Stop the turn; nothing that waits is allowed");
    g_signal_connect(stop_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
        ConversationAsk* self = static_cast<ConversationAsk*>(p);
        if (!self->closed_ && self->showing_) self->session_->cancel();
    }), this);
    // Kept while the request's own buttons come and go.
    g_object_ref_sink(change_);
    g_object_ref_sink(stop_);

    // Which press of a run a click on the bar was: the second click of a
    // double click answers nothing.
    GtkGesture* presses = gtk_gesture_click_new();
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(presses), GTK_PHASE_CAPTURE);
    g_signal_connect(presses, "pressed", G_CALLBACK(+[](GtkGestureClick*, int n, double, double, gpointer p) {
        static_cast<ConversationAsk*>(p)->barPresses_ = n;
    }), this);
    gtk_widget_add_controller(bar_, GTK_EVENT_CONTROLLER(presses));

    // The reason: Return denies with it (nothing without one); Escape
    // clears it, then gives the keyboard back to the bar.
    g_signal_connect(reason_, "activate", G_CALLBACK(+[](GtkEntry*, gpointer p) {
        ConversationAsk* self = static_cast<ConversationAsk*>(p);
        if (self->hasReason()) self->answerAllowing(false);
    }), this);
    g_signal_connect(reason_, "changed", G_CALLBACK(+[](GtkEditable*, gpointer p) {
        ConversationAsk* self = static_cast<ConversationAsk*>(p);
        self->setNote("");
        self->titleButtons();
        self->titleComparison();
    }), this);
    GtkEventController* reasonKeys = gtk_event_controller_key_new();
    g_signal_connect(reasonKeys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint,
                                                                GdkModifierType state, gpointer p) -> gboolean {
        ConversationAsk* self = static_cast<ConversationAsk*>(p);
        if (keyval != GDK_KEY_Escape || (state & gtk_accelerator_get_default_mod_mask())) return FALSE;
        if (*gtk_editable_get_text(GTK_EDITABLE(self->reason_))) gtk_editable_set_text(GTK_EDITABLE(self->reason_), "");
        else gtk_widget_grab_focus(self->bar_);
        return TRUE;
    }), this);
    gtk_widget_add_controller(reason_, reasonKeys);
    // Holding the keyboard itself the bar takes Tab, to the reason, and
    // nothing else (Escape is never an answer).
    GtkEventController* barKeys = gtk_event_controller_key_new();
    g_signal_connect(barKeys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey* c, guint keyval, guint,
                                                             GdkModifierType, gpointer p) -> gboolean {
        ConversationAsk* self = static_cast<ConversationAsk*>(p);
        (void)c;
        if (!gtk_widget_has_focus(self->bar_)) return FALSE;
        if (keyval == GDK_KEY_Tab || keyval == GDK_KEY_ISO_Left_Tab) {
            gtk_widget_grab_focus(self->reason_);
            return TRUE;
        }
        return keyval == GDK_KEY_Escape;
    }), this);
    gtk_widget_add_controller(bar_, barKeys);
    // A key held on a focused button presses it once: its repeats (a press
    // with no release between) are dropped, as the window drops the Allow
    // and Deny keys' (main.cpp). The reason's own keys repeat as typing does.
    GtkEventController* held = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(held, GTK_PHASE_CAPTURE);
    g_signal_connect(held, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey* c, guint keyval, guint,
                                                          GdkModifierType, gpointer p) -> gboolean {
        ConversationAsk* self = static_cast<ConversationAsk*>(p);
        GtkRoot* root = gtk_widget_get_root(self->bar_);
        GtkWidget* focus = root ? gtk_root_get_focus(root) : nullptr;
        if (focus && (focus == self->reason_ || gtk_widget_is_ancestor(focus, self->reason_))) return FALSE;
        // A release that never came (the keyboard left meanwhile) must not
        // leave the key dead: a press after a pause is a new one.
        const guint32 time = gtk_event_controller_get_current_event_time(GTK_EVENT_CONTROLLER(c));
        const bool repeat = self->heldKey_ == keyval && time - self->heldTime_ < 1000;
        self->heldKey_ = keyval;
        self->heldTime_ = time;
        return repeat;
    }), this);
    g_signal_connect(held, "key-released", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint,
                                                           GdkModifierType, gpointer p) {
        ConversationAsk* self = static_cast<ConversationAsk*>(p);
        if (self->heldKey_ == keyval) self->heldKey_ = 0;
    }), this);
    gtk_widget_add_controller(bar_, held);
}

void ConversationAsk::focus() {
    if (bar_ && gtk_widget_get_visible(bar_)) gtk_widget_grab_focus(bar_);
}

void ConversationAsk::setNote(const std::string& note) { setLabel(note_, note); }

bool ConversationAsk::hasReason() const {
    return reason_ && !blank(gtk_editable_get_text(GTK_EDITABLE(reason_)));
}

// A button's words with its key. A reason typed is for denying: Deny says
// so with Return beside it, and Allow keeps no key.
std::string ConversationAsk::titleOf(const Acp::AskButton& b) const {
    const bool reason = hasReason();
    std::string title = b.title, key;
    auto keyOf = [&](const char* id) { return host_.keyLabel ? host_.keyLabel(id) : std::string(); };
    if (b.primary && b.allows && !reason) key = keyOf("mutible.conversation.allow");
    if (b.primary && !b.allows) {
        key = reason ? "Enter" : keyOf("mutible.conversation.deny");
        if (reason) title += " with Reason";
    }
    return key.empty() ? title : title + "  " + key;
}

void ConversationAsk::titleButtons() {
    for (size_t i = 0; i < options_.size() && i < buttonsShown_.size(); i++) {
        const std::string t = titleOf(buttonsShown_[i]);
        gtk_button_set_label(GTK_BUTTON(options_[i]), t.c_str());
        gtk_widget_set_tooltip_text(options_[i], t.c_str());
    }
}

void ConversationAsk::drawCode(const std::string& code, bool isEdit) {
    if (code == codeText_ && isEdit == codeIsEdit_) return;
    codeText_ = code;
    codeIsEdit_ = isEdit;
    GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(code_));
    gtk_text_buffer_set_text(b, code.c_str(), (int)code.size());
    if (isEdit) {
        const int lines = gtk_text_buffer_get_line_count(b);
        for (int i = 0; i < lines; i++) {
            GtkTextIter s, e;
            gtk_text_buffer_get_iter_at_line(b, &s, i);
            e = s;
            if (!gtk_text_iter_ends_line(&e)) gtk_text_iter_forward_to_line_end(&e);
            char* line = gtk_text_buffer_get_text(b, &s, &e, FALSE);
            if (g_str_has_prefix(line, "- ")) gtk_text_buffer_apply_tag_by_name(b, "removed", &s, &e);
            else if (g_str_has_prefix(line, "+ ")) gtk_text_buffer_apply_tag_by_name(b, "added", &s, &e);
            g_free(line);
        }
    }
    GtkAdjustment* v = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(codeScroll_));
    gtk_adjustment_set_value(v, 0);
    gtk_widget_set_visible(codeScroll_, !code.empty());
    int lines = 1;
    for (char c : code) lines += c == '\n';
    // Said under it, so what is below the box's end is not missed (the box
    // scrolls past 220 pixels).
    setLabel(rest_, lines > 12 ? "Scroll to see all " + std::to_string(lines) + " lines." : "");
}

void ConversationAsk::draw() {
    const Acp::AskText text = Acp::askText(ask_, plan_.get(), unsaved_);
    setLabel(headline_, text.headline);
    setLabel(detail_, text.detail);
    setLabel(warning_, text.warning);
    const std::string hint = "Reason to deny (optional), sent to " + ask_.agent;
    gtk_entry_set_placeholder_text(GTK_ENTRY(reason_), hint.c_str());
    drawCode(text.code, isEdit());
    // The request's own buttons, then Show Change and Stop Turn; the
    // keyboard on one of them stays in the bar.
    GtkRoot* root = gtk_widget_get_root(bar_);
    GtkWidget* focus = root ? gtk_root_get_focus(root) : nullptr;
    const bool hadKeys = focus && gtk_widget_is_ancestor(focus, buttons_);
    while (GtkWidget* child = gtk_widget_get_first_child(buttons_)) gtk_flow_box_remove(GTK_FLOW_BOX(buttons_), child);
    options_.clear();
    buttonsShown_ = text.buttons;
    for (size_t i = 0; i < buttonsShown_.size(); i++) {
        const Acp::AskButton& b = buttonsShown_[i];
        GtkWidget* made = gtk_button_new_with_label(b.title.c_str());
        if (b.allows && b.primary) gtk_widget_add_css_class(made, "minicode-conversation-allow");
        g_object_set_data(G_OBJECT(made), "minicode-option", GSIZE_TO_POINTER(i));
        g_signal_connect(made, "clicked", G_CALLBACK(+[](GtkButton* button, gpointer p) {
            ConversationAsk* self = static_cast<ConversationAsk*>(p);
            const size_t i = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(button), "minicode-option"));
            const int presses = self->barPresses_;
            self->barPresses_ = 0;
            if (presses > 1 || i >= self->buttonsShown_.size()) return;   // a double click's second
            const Acp::AskButton& b = self->buttonsShown_[i];
            if (!(b.allows ? self->canAllow_ : self->canDeny_)) return;
            const std::string option = b.optionId;
            self->press(option);
        }), this);
        gtk_flow_box_append(GTK_FLOW_BOX(buttons_), made);
        options_.push_back(made);
    }
    gtk_widget_set_visible(change_, cmp_ != nullptr);
    gtk_flow_box_append(GTK_FLOW_BOX(buttons_), change_);
    gtk_flow_box_append(GTK_FLOW_BOX(buttons_), stop_);
    // The flow box's own children take no keyboard: the buttons do.
    for (GtkWidget* c = gtk_widget_get_first_child(buttons_); c; c = gtk_widget_get_next_sibling(c))
        gtk_widget_set_focusable(c, FALSE);
    titleButtons();
    enable();
    if (hadKeys) gtk_widget_grab_focus(bar_);
}

void ConversationAsk::enable() {
    canDeny_ = showing_ && settled_;
    canAllow_ = ready();
    for (size_t i = 0; i < options_.size() && i < buttonsShown_.size(); i++)
        gtk_widget_set_sensitive(options_[i], buttonsShown_[i].allows ? canAllow_ : canDeny_);
    if (cmp_) {
        cmp_->ready = canAllow_;
        cmp_->changed();
    }
}

bool ConversationAsk::ready() const { return showing_ && settled_ && (!isEdit() || plan_); }

// ------------------------------------------------------------ what is shown

void ConversationAsk::sessionChanged() {
    if (closed_) return;
    const Acp::Pane& m = session_->model();
    const uint64_t now = m.askId();
    if (now == showing_) {
        if (now) setLabel(more_, Acp::moreWaiting(m.asksWaiting() - 1));
        return;
    }
    // The one on show was answered, cancelled or replaced: it goes with its
    // comparison, and the next takes its place.
    closeComparison();
    plan_.reset();
    unsaved_.clear();
    reads_++;
    showing_ = now;
    setNote("");
    gtk_editable_set_text(GTK_EDITABLE(reason_), "");
    if (now) {
        m.ask(&ask_);
        setLabel(more_, Acp::moreWaiting(m.asksWaiting() - 1));
        settle();
        if (isEdit()) unsaved_ = unsavedFiles();
        draw();
        gtk_widget_set_visible(bar_, TRUE);
        if (host_.barShown) host_.barShown(true);
        if (isEdit()) readAgain();
    } else {
        ask_ = Acp::Ask();
        gtk_widget_set_visible(bar_, FALSE);
        if (host_.barShown) host_.barShown(false);
    }
}

// Presses count from a moment after what is on show changed.
void ConversationAsk::settle() {
    settled_ = false;
    const unsigned mine = ++settles_;
    struct Wait {
        ConversationAsk* self;
        std::shared_ptr<bool> alive;
        unsigned mine;
    };
    g_timeout_add_full(G_PRIORITY_DEFAULT, (guint)(settleTime * 1000),
                       +[](gpointer p) -> gboolean {
                           Wait* w = static_cast<Wait*>(p);
                           if (!*w->alive || w->self->settles_ != w->mine) return G_SOURCE_REMOVE;
                           w->self->settled_ = true;
                           w->self->enable();
                           return G_SOURCE_REMOVE;
                       },
                       new Wait{this, alive_, mine}, +[](gpointer p) { delete static_cast<Wait*>(p); });
}

std::vector<std::string> ConversationAsk::unsavedFiles() const {
    std::vector<std::string> out;
    std::string text;
    for (const std::string& p : Acp::editedFiles(ask_))
        if (host_.unsavedText && host_.unsavedText(p, &text)) out.push_back(p);
    return out;
}

// The edit's file as the core places a change in it: a tab's unsaved text,
// or what is on disk.
Acp::FileNow ConversationAsk::readFile(const std::string& path) const {
    Acp::FileNow f;
    std::string unsaved;
    if (host_.unsavedText && host_.unsavedText(path, &unsaved)) {
        f.exists = true;
        f.unsaved = true;
        f.text = unsaved;
        return f;
    }
    struct stat st;
    f.exists = stat(path.c_str(), &st) == 0;
    if (!f.exists) return f;
    const std::string name = Acp::plainlyShown(baseName(path), true);
    if (!S_ISREG(st.st_mode)) {
        f.why = name + " is not a plain file";
        return f;
    }
    if (st.st_size > kMostBytes) {
        f.why = name + " is larger than 16 MB";
        return f;
    }
    gchar* data = nullptr;
    gsize len = 0;
    if (!g_file_get_contents(path.c_str(), &data, &len, nullptr) ||
        !g_utf8_validate(data, (gssize)len, nullptr)) {
        g_free(data);
        f.why = name + " cannot be read as text";
        return f;
    }
    f.text.assign(data, len);
    g_free(data);
    return f;
}

// Reads the edit's file, places the change in it, off the main loop, then
// shows it if the request is still the one on show.
void ConversationAsk::readAgain() {
    const unsigned mine = ++reads_;
    const Acp::Ask ask = ask_;
    // Read here: the tabs are the main loop's.
    std::string unsavedText;
    const bool unsaved = !ask.path.empty() && host_.unsavedText && host_.unsavedText(ask.path, &unsavedText);
    Acp::FileNow file;
    bool readOnThread = false;
    if (unsaved) {
        file.exists = file.unsaved = true;
        file.text = std::move(unsavedText);
    } else {
        readOnThread = !ask.path.empty();
    }
    struct Job {
        ConversationAsk* self;
        std::shared_ptr<bool> alive;
        unsigned mine;
        Acp::Ask ask;
        Acp::FileNow file;
        bool unsaved;
        Acp::EditPlan plan;
        std::string left, right, title;
    };
    Job* job = new Job{this, alive_, mine, ask, std::move(file), unsaved, {}, {}, {}, {}};
    std::thread([job, readOnThread]() {
        if (readOnThread) {
            // As readFile, without the tabs (there were none unsaved).
            Acp::FileNow f;
            struct stat st;
            const std::string& path = job->ask.path;
            f.exists = stat(path.c_str(), &st) == 0;
            const std::string name = Acp::plainlyShown(baseName(path), true);
            if (f.exists && !S_ISREG(st.st_mode)) {
                f.why = name + " is not a plain file";
            } else if (f.exists && st.st_size > kMostBytes) {
                f.why = name + " is larger than 16 MB";
            } else if (f.exists) {
                gchar* data = nullptr;
                gsize len = 0;
                if (g_file_get_contents(path.c_str(), &data, &len, nullptr) &&
                    g_utf8_validate(data, (gssize)len, nullptr))
                    f.text.assign(data, len);
                else
                    f.why = name + " cannot be read as text";
                g_free(data);
            }
            job->file = std::move(f);
        }
        job->plan = Acp::placeEdit(job->ask, job->file);
        if (job->plan.placed) {
            const std::string shown = Acp::shownPath(job->ask.path, job->ask.folder);
            const std::string name = Acp::plainlyShown(baseName(job->ask.path), true);
            job->left = shown + (job->unsaved        ? " (with your unsaved changes)"
                                 : job->plan.exists ? " (on disk)"
                                                    : " (a new file)");
            job->right = shown + " (" + job->ask.agent + "'s change)";
            job->title = name + " (" + job->ask.agent + ")";
        }
        g_idle_add(+[](gpointer p) -> gboolean {
            std::unique_ptr<Job> j(static_cast<Job*>(p));
            ConversationAsk* s = j->self;
            if (!*j->alive || s->closed_ || s->reads_ != j->mine || s->showing_ != j->ask.id)
                return G_SOURCE_REMOVE;
            s->took(j->plan, j->plan.placed, j->left, j->right, j->title);
            return G_SOURCE_REMOVE;
        }, job);
    }).detach();
}

void ConversationAsk::took(const Acp::EditPlan& plan, bool placed, const std::string& leftLabel,
                           const std::string& rightLabel, const std::string& title) {
    const bool first = plan_ == nullptr;
    const std::vector<std::string> unsaved = unsavedFiles();
    if (!first && plan == *plan_ && unsaved == unsaved_ && (cmp_ != nullptr) == placed) return;   // as shown
    plan_ = std::make_unique<Acp::EditPlan>(plan);
    unsaved_ = unsaved;
    // A new comparison in a new tab: the old one goes (the Mac puts the new
    // one in the old one's tab, scrolled where it was).
    closeComparison();
    if (placed) {
        cmp_ = std::make_shared<CompareAsk>();
        cmpPath_ = ask_.path;
        titleComparison();
        const uint64_t mine = showing_;
        std::weak_ptr<bool> alive = alive_;
        cmp_->onAsk = [this, mine, alive](bool allowed) {
            auto a = alive.lock();
            if (!a || !*a || showing_ != mine) return;
            answerAllowing(allowed);
        };
    }
    if (!first) settle();
    draw();
    if (cmp_ && host_.showComparison) {
        CompareSpec spec;
        spec.title = title;
        spec.leftLabel = leftLabel;
        spec.rightLabel = rightLabel;
        spec.leftText = plan.before;
        spec.rightText = plan.after;
        spec.path = ask_.path;
        spec.ask = cmp_;
        host_.showComparison(spec);
    }
}

// The words on the comparison: the request, and its two buttons.
void ConversationAsk::titleComparison() {
    if (!cmp_) return;
    const Acp::AskText text = Acp::askText(ask_, plan_.get(), unsaved_);
    const Acp::AskButton *yes = text.primary(true), *no = text.primary(false);
    cmp_->allowTitle = yes ? titleOf(*yes) : "";
    cmp_->denyTitle = no ? titleOf(*no) : "";
    cmp_->prompt = text.headline + (text.warning.empty() ? "" : " " + text.warning);
    cmp_->ready = ready();
    cmp_->changed();
}

void ConversationAsk::closeComparison() {
    if (!cmp_) return;
    std::shared_ptr<CompareAsk> old = std::move(cmp_);
    cmp_.reset();
    old->onAsk = nullptr;
    if (host_.closeComparison) host_.closeComparison(old.get());
}

void ConversationAsk::filesMayHaveChanged() {
    if (closed_ || !showing_ || !isEdit() || !plan_) return;
    readAgain();
}

// ------------------------------------------------------------ presses

void ConversationAsk::allow() {
    if (!showing_) return;
    if (hasReason()) {
        // The Allow key in the reason must not allow what the user is
        // writing against.
        setNote("A reason is written: Return denies with it. Clear it to allow with the key.");
        if (host_.bell) host_.bell();
        return;
    }
    answerAllowing(true);
}

void ConversationAsk::deny() { answerAllowing(false); }

void ConversationAsk::answerAllowing(bool allows) {
    if (!showing_) return;
    const Acp::AskText text = Acp::askText(ask_, plan_.get(), unsaved_);
    const Acp::AskButton* b = text.primary(allows);
    if (b) press(b->optionId);
    else if (host_.bell) host_.bell();   // the agent offered no such option: its other buttons
}

void ConversationAsk::press(const std::string& optionId) {
    if (closed_ || !showing_ || !settled_) return;
    bool found = false, allows = false;
    for (const Acp::AskButton& b : Acp::askText(ask_, plan_.get(), unsaved_).buttons)
        if (b.optionId == optionId) {
            found = true;
            allows = b.allows;
        }
    if (!found) return;
    const uint64_t mine = showing_;
    const std::string option = optionId;
    std::shared_ptr<bool> alive = alive_;
    if (allows) {
        if (!ready()) return;
        if (isEdit() && !stillAsShown()) return;
        // Saving may have run the main loop, and the request gone.
        if (!*alive || closed_ || showing_ != mine) return;
    }
    const std::string reason = allows ? "" : gtk_editable_get_text(GTK_EDITABLE(reason_));
    session_->answer(mine, option, blank(reason) ? "" : reason);
}

std::string ConversationAsk::namesOf(const std::vector<std::string>& paths) const {
    std::string out;
    for (const std::string& p : paths) out += (out.empty() ? "" : ", ") + baseName(p);
    return out;
}

// An edit about to be allowed: its unsaved files are saved (the button said
// so), and the change is placed in what is then on disk. False, with a note
// and the change as it is now, when that is not what was on show.
bool ConversationAsk::stillAsShown() {
    const uint64_t mine = showing_;
    const std::vector<std::string> files = Acp::editedFiles(ask_);
    const std::vector<std::string> unsaved = unsavedFiles();
    const std::string changed = namesOf(files) + " changed since this was shown, so nothing was answered. Look again.";
    if (unsaved != unsaved_ || !shownIsNow()) {
        setNote(changed);
        readAgain();
        return false;
    }
    if (unsaved.empty()) return true;
    std::shared_ptr<bool> alive = alive_;
    for (const std::string& p : unsaved) {
        const bool saved = host_.save && host_.save(p);
        if (!*alive || closed_ || showing_ != mine) return false;
        if (saved) continue;
        setNote(namesOf({p}) + " was not saved, so nothing was allowed.");
        readAgain();
        return false;
    }
    if (unsavedFiles().empty() && shownIsNow()) return true;
    setNote(changed);
    readAgain();
    return false;
}

bool ConversationAsk::shownIsNow() {
    if (!plan_) return false;
    if (ask_.path.empty()) return true;   // several files: the changes alone are shown
    return Acp::placeEdit(ask_, readFile(ask_.path)) == *plan_;
}

void ConversationAsk::close() {
    if (closed_) return;
    closed_ = true;
    showing_ = 0;
    reads_++;
    settles_++;
    closeComparison();
    if (bar_) gtk_widget_set_visible(bar_, FALSE);
    if (change_) g_object_unref(change_);
    if (stop_) g_object_unref(stop_);
    change_ = stop_ = nullptr;
}
