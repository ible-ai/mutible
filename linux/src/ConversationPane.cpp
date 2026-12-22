// ConversationPane.cpp — see ConversationPane.h.
#include "ConversationPane.h"

#include "ConversationContext.h"
#include "ConversationModes.h"
#include "ConversationSession.h"
#include "Markdown.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace {

constexpr int kDrawEveryMs = 80;
constexpr int kGap = 8;     // between rows
constexpr int kIndent = 22;  // a tool's or a thought's detail, under its chevron

GtkWidget* label(const char* text, const char* css) {
    GtkWidget* l = gtk_label_new(text);
    gtk_label_set_xalign(GTK_LABEL(l), 0);
    if (css) gtk_widget_add_css_class(l, css);
    return l;
}

}  // namespace

// One row put into the buffer, from `at` on, with its tags and links.
struct ConversationPane::Builder {
    GtkTextBuffer* buffer;
    int at, pos;
    std::vector<Link> links;
    std::vector<std::shared_ptr<Markdown::Page>> pages;

    void add(const std::string& text, std::initializer_list<const char*> tags = {}) {
        if (text.empty()) return;
        GtkTextIter it;
        gtk_text_buffer_get_iter_at_offset(buffer, &it, pos);
        gtk_text_buffer_insert(buffer, &it, text.c_str(), (int)text.size());
        const int end = pos + (int)g_utf8_strlen(text.c_str(), (gssize)text.size());
        tag(pos, end, tags);
        pos = end;
    }
    void tag(int from, int to, std::initializer_list<const char*> tags) {
        if (from >= to) return;
        GtkTextIter a, b;
        gtk_text_buffer_get_iter_at_offset(buffer, &a, from);
        gtk_text_buffer_get_iter_at_offset(buffer, &b, to);
        for (const char* t : tags)
            if (t) gtk_text_buffer_apply_tag_by_name(buffer, t, &a, &b);
    }
    void link(int from, Link l) {
        l.start = from - at;
        l.end = pos - at;
        if (l.end > l.start) links.push_back(std::move(l));
    }
    // A newline at the end, unless there is one.
    void endLine(std::initializer_list<const char*> tags = {}) {
        if (pos > at) {
            GtkTextIter a, b;
            gtk_text_buffer_get_iter_at_offset(buffer, &a, pos - 1);
            b = a;
            gtk_text_iter_forward_char(&b);
            if (gtk_text_iter_get_char(&a) == '\n') return;
        }
        add("\n", tags);
    }
};

ConversationPane::ConversationPane(ConversationSession* session, Host host)
    : session_(session), host_(std::move(host)) {
    build();
}

ConversationPane::~ConversationPane() {
    *alive_ = false;
    if (drawTimer_) g_source_remove(drawTimer_);
    if (session_) session_->hasDraft = nullptr;
    if (askBar_ && gtk_widget_get_parent(askBar_)) gtk_box_remove(GTK_BOX(askSlot_), askBar_);
    g_object_unref(root_);
}

// ------------------------------------------------------------ the views

void ConversationPane::build() {
    root_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    g_object_ref_sink(root_);
    gtk_widget_add_css_class(root_, "minicode-conversation");
    gtk_widget_set_size_request(root_, 220, -1);

    // The header: the agent's name, the title, the meter, Start or the menu.
    GtkWidget* header = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(header, "minicode-conversation-header");
    name_ = label("Antigravity", "minicode-conversation-name");
    title_ = label("", "minicode-conversation-title");
    gtk_label_set_ellipsize(GTK_LABEL(title_), PANGO_ELLIPSIZE_END);
    gtk_widget_set_hexpand(title_, TRUE);
    meter_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
    meterBar_ = gtk_level_bar_new_for_interval(0, 1);
    gtk_widget_set_size_request(meterBar_, 36, -1);
    gtk_widget_set_valign(meterBar_, GTK_ALIGN_CENTER);
    meterText_ = label("", "minicode-conversation-dim");
    gtk_box_append(GTK_BOX(meter_), meterBar_);
    gtk_box_append(GTK_BOX(meter_), meterText_);
    gtk_widget_set_visible(meter_, FALSE);
    start_ = gtk_button_new_with_label("Start");
    gtk_widget_add_css_class(start_, "minicode-conversation-small");
    g_signal_connect(start_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
        ConversationPane* self = static_cast<ConversationPane*>(p);
        self->session_->start();
        self->redraw();
    }), this);
    menu_ = gtk_menu_button_new();
    gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu_), "view-more-symbolic");
    gtk_widget_add_css_class(menu_, "flat");
    GtkWidget* popover = gtk_popover_new();
    GtkWidget* menuBox = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    auto menuItem = [&](const char* text, const char* tip, void (*act)(GtkButton*, gpointer)) {
        GtkWidget* b = gtk_button_new_with_label(text);
        gtk_widget_add_css_class(b, "flat");
        if (GtkWidget* l = gtk_button_get_child(GTK_BUTTON(b))) gtk_label_set_xalign(GTK_LABEL(l), 0);
        if (tip) gtk_widget_set_tooltip_text(b, tip);
        g_signal_connect(b, "clicked", G_CALLBACK(act), this);
        gtk_box_append(GTK_BOX(menuBox), b);
        return b;
    };
    newChat_ = menuItem("New Conversation", nullptr, +[](GtkButton* b, gpointer p) {
        ConversationPane* self = static_cast<ConversationPane*>(p);
        if (GtkWidget* pop = gtk_widget_get_ancestor(GTK_WIDGET(b), GTK_TYPE_POPOVER))
            gtk_popover_popdown(GTK_POPOVER(pop));
        if (self->host_.newConversation) self->host_.newConversation();
    });
    past_ = menuItem("Open Past Conversation…", nullptr, +[](GtkButton* b, gpointer p) {
        ConversationPane* self = static_cast<ConversationPane*>(p);
        if (GtkWidget* pop = gtk_widget_get_ancestor(GTK_WIDGET(b), GTK_TYPE_POPOVER))
            gtk_popover_popdown(GTK_POPOVER(pop));
        if (self->host_.openPast) self->host_.openPast();
    });
    stopSeparator_ = gtk_separator_new(GTK_ORIENTATION_HORIZONTAL);
    gtk_box_append(GTK_BOX(menuBox), stopSeparator_);
    stopAgent_ = gtk_button_new_with_label("Stop Antigravity");
    gtk_widget_add_css_class(stopAgent_, "flat");
    if (GtkWidget* l = gtk_button_get_child(GTK_BUTTON(stopAgent_))) gtk_label_set_xalign(GTK_LABEL(l), 0);
    gtk_widget_set_tooltip_text(stopAgent_,
                                "End its process. The conversation stays, and the next message starts it again.");
    g_signal_connect(stopAgent_, "clicked", G_CALLBACK(+[](GtkButton* b, gpointer p) {
        ConversationPane* self = static_cast<ConversationPane*>(p);
        if (GtkWidget* pop = gtk_widget_get_ancestor(GTK_WIDGET(b), GTK_TYPE_POPOVER))
            gtk_popover_popdown(GTK_POPOVER(pop));
        self->session_->stop();
        self->redraw();
    }), this);
    gtk_box_append(GTK_BOX(menuBox), stopAgent_);
    gtk_popover_set_child(GTK_POPOVER(popover), menuBox);
    gtk_menu_button_set_popover(GTK_MENU_BUTTON(menu_), popover);
    for (GtkWidget* w : {name_, title_, meter_, start_, menu_}) gtk_box_append(GTK_BOX(header), w);
    gtk_box_append(GTK_BOX(root_), header);
    gtk_box_append(GTK_BOX(root_), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    status_ = label("", "minicode-conversation-status");
    gtk_label_set_wrap(GTK_LABEL(status_), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(status_), PANGO_WRAP_WORD_CHAR);
    gtk_label_set_selectable(GTK_LABEL(status_), FALSE);
    gtk_widget_set_visible(status_, FALSE);
    gtk_box_append(GTK_BOX(root_), status_);

    // The transcript: one text view on the editor's tags.
    buffer_ = gtk_text_buffer_new(host_.tags);
    view_ = gtk_text_view_new_with_buffer(buffer_);
    g_object_unref(buffer_);   // the view holds it
    gtk_widget_add_css_class(view_, "minicode-conversation-transcript");
    gtk_text_view_set_editable(GTK_TEXT_VIEW(view_), FALSE);
    gtk_text_view_set_cursor_visible(GTK_TEXT_VIEW(view_), FALSE);
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(view_), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(view_), 10);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(view_), 10);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(view_), 8);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(view_), 10);
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buffer_, &end);
    gtk_text_buffer_create_mark(buffer_, "conv-end", &end, FALSE);
    Markdown::installTooltips(GTK_TEXT_VIEW(view_));
    scroll_ = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scroll_), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_widget_set_vexpand(scroll_, TRUE);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scroll_), view_);
    gtk_box_append(GTK_BOX(root_), scroll_);
    ensureTags();

    // A click on a link: released where it was pressed, nothing selected.
    GtkGesture* click = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click), GDK_BUTTON_PRIMARY);
    g_signal_connect(click, "released", G_CALLBACK(+[](GtkGestureClick*, int n, double x, double y, gpointer p) {
        ConversationPane* self = static_cast<ConversationPane*>(p);
        if (n != 1 || gtk_text_buffer_get_has_selection(self->buffer_)) return;
        int bx = 0;
        int by = 0;
        gtk_text_view_window_to_buffer_coords(GTK_TEXT_VIEW(self->view_), GTK_TEXT_WINDOW_WIDGET,
                                              (int)x, (int)y, &bx, &by);
        GtkTextIter it;
        if (!gtk_text_view_get_iter_at_location(GTK_TEXT_VIEW(self->view_), &it, bx, by)) return;
        if (const Link* l = self->linkAt(gtk_text_iter_get_offset(&it))) {
            const Link copy = *l;
            self->act(copy);
        }
    }), this);
    gtk_widget_add_controller(view_, GTK_EVENT_CONTROLLER(click));
    GtkEventController* motion = gtk_event_controller_motion_new();
    g_signal_connect(motion, "motion", G_CALLBACK(+[](GtkEventControllerMotion*, double x, double y, gpointer p) {
        ConversationPane* self = static_cast<ConversationPane*>(p);
        int bx = 0;
        int by = 0;
        gtk_text_view_window_to_buffer_coords(GTK_TEXT_VIEW(self->view_), GTK_TEXT_WINDOW_WIDGET,
                                              (int)x, (int)y, &bx, &by);
        GtkTextIter it;
        const bool over = gtk_text_view_get_iter_at_location(GTK_TEXT_VIEW(self->view_), &it, bx, by) &&
                          self->linkAt(gtk_text_iter_get_offset(&it));
        if (over == self->pointer_) return;
        self->pointer_ = over;
        gtk_widget_set_cursor_from_name(self->view_, over ? "pointer" : "text");
    }), this);
    gtk_widget_add_controller(view_, motion);

    plan_ = label("", "minicode-conversation-plan");
    gtk_label_set_wrap(GTK_LABEL(plan_), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(plan_), PANGO_WRAP_WORD_CHAR);
    gtk_widget_set_visible(plan_, FALSE);
    gtk_box_append(GTK_BOX(root_), plan_);
    gtk_box_append(GTK_BOX(root_), gtk_separator_new(GTK_ORIENTATION_HORIZONTAL));

    // The composer and Send, or the request's bar in their place.
    composerRow_ = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(composerRow_, "minicode-conversation-composer-row");
    composer_ = gtk_text_view_new();
    gtk_widget_add_css_class(composer_, "minicode-conversation-composer");
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(composer_), GTK_WRAP_WORD_CHAR);
    gtk_text_view_set_left_margin(GTK_TEXT_VIEW(composer_), 6);
    gtk_text_view_set_right_margin(GTK_TEXT_VIEW(composer_), 6);
    gtk_text_view_set_top_margin(GTK_TEXT_VIEW(composer_), 5);
    gtk_text_view_set_bottom_margin(GTK_TEXT_VIEW(composer_), 5);
    gtk_text_view_set_accepts_tab(GTK_TEXT_VIEW(composer_), FALSE);
    composerScroll_ = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(composerScroll_), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(composerScroll_), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(composerScroll_), 200);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(composerScroll_), composer_);
    placeholder_ = label("", "minicode-conversation-placeholder");
    gtk_label_set_ellipsize(GTK_LABEL(placeholder_), PANGO_ELLIPSIZE_END);
    gtk_widget_set_valign(placeholder_, GTK_ALIGN_START);
    gtk_widget_set_halign(placeholder_, GTK_ALIGN_FILL);
    gtk_widget_set_margin_start(placeholder_, 8);
    gtk_widget_set_margin_top(placeholder_, 5);
    gtk_widget_set_can_target(placeholder_, FALSE);
    GtkWidget* overlay = gtk_overlay_new();
    gtk_overlay_set_child(GTK_OVERLAY(overlay), composerScroll_);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), placeholder_);
    gtk_widget_set_hexpand(overlay, TRUE);
    gtk_widget_add_css_class(overlay, "minicode-conversation-box");
    send_ = gtk_button_new_with_label("Send");
    gtk_widget_set_valign(send_, GTK_ALIGN_END);
    g_signal_connect(send_, "clicked", G_CALLBACK(+[](GtkButton*, gpointer p) {
        static_cast<ConversationPane*>(p)->send();
    }), this);
    gtk_box_append(GTK_BOX(composerRow_), overlay);
    gtk_box_append(GTK_BOX(composerRow_), send_);
    // What goes with the next message: the list of @ and /, the chips.
    ConversationContext::Host ch;
    ch.selection = host_.selection;
    ch.textOf = host_.textOf;
    ch.listsFolder = host_.listsFolder;
    ch.recentFiles = host_.recentFiles;
    ch.openLink = host_.openLink;
    context_ = std::make_unique<ConversationContext>(session_, std::move(ch));
    context_->setComposer(composer_);
    gtk_box_append(GTK_BOX(root_), context_->listWidget());
    gtk_box_append(GTK_BOX(root_), context_->chipsWidget());
    gtk_box_append(GTK_BOX(root_), composerRow_);
    askSlot_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_widget_add_css_class(askSlot_, "minicode-conversation-ask-slot");
    gtk_widget_set_visible(askSlot_, FALSE);
    gtk_box_append(GTK_BOX(root_), askSlot_);
    // The mode and the other pickers, under the box.
    modes_ = std::make_unique<ConversationModes>();
    modes_->onPick = [this](const std::string& picker, const std::string& value) {
        session_->pick(picker, value);
        redraw();
        focusComposer();
    };
    gtk_widget_add_css_class(modes_->widget(), "minicode-conversation-modes-row");
    gtk_box_append(GTK_BOX(root_), modes_->widget());
    session_->hasDraft = [this] { return hasDraft(); };

    // Files, folders and pictures dropped anywhere on the pane, before a
    // view in it takes them as text (the box would).
    GtkDropTarget* drop = gtk_drop_target_new(G_TYPE_INVALID, GDK_ACTION_COPY);
    GType types[] = {GDK_TYPE_FILE_LIST, GDK_TYPE_TEXTURE};
    gtk_drop_target_set_gtypes(drop, types, G_N_ELEMENTS(types));
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(drop), GTK_PHASE_CAPTURE);
    g_signal_connect(drop, "drop", G_CALLBACK(+[](GtkDropTarget*, const GValue* v, double, double,
                                                  gpointer p) -> gboolean {
        ConversationPane* self = static_cast<ConversationPane*>(p);
        if (G_VALUE_HOLDS(v, GDK_TYPE_FILE_LIST)) {
            std::vector<std::string> paths;
            for (GSList* l = static_cast<GSList*>(g_value_get_boxed(v)); l; l = l->next)
                if (char* path = g_file_get_path(G_FILE(l->data))) {
                    paths.push_back(path);
                    g_free(path);
                }
            if (paths.empty()) return FALSE;
            self->context_->takePaths(paths);
            return TRUE;
        }
        if (G_VALUE_HOLDS(v, GDK_TYPE_TEXTURE)) {
            GBytes* png = gdk_texture_save_to_png_bytes(GDK_TEXTURE(g_value_get_object(v)));
            gsize len = 0;
            const char* d = static_cast<const char*>(g_bytes_get_data(png, &len));
            self->context_->takePicture(std::string(d ? d : "", d ? len : 0), "Dropped image");
            g_bytes_unref(png);
            return TRUE;
        }
        return FALSE;
    }), this);
    gtk_widget_add_controller(root_, GTK_EVENT_CONTROLLER(drop));
    // A paste of files, or of a picture without text, is the chips'.
    g_signal_connect(composer_, "paste-clipboard", G_CALLBACK(+[](GtkTextView* tv, gpointer p) {
        ConversationPane* self = static_cast<ConversationPane*>(p);
        if (self->context_->paste(gtk_widget_get_clipboard(GTK_WIDGET(tv))))
            g_signal_stop_emission_by_name(tv, "paste-clipboard");
    }), this);
    // The box taking the keyboard wakes a conversation from before a
    // restart; leaving it closes the list.
    GtkEventController* focus = gtk_event_controller_focus_new();
    g_signal_connect(focus, "enter", G_CALLBACK(+[](GtkEventControllerFocus*, gpointer p) {
        static_cast<ConversationPane*>(p)->session_->wake();
    }), this);
    g_signal_connect(focus, "leave", G_CALLBACK(+[](GtkEventControllerFocus*, gpointer p) {
        static_cast<ConversationPane*>(p)->context_->composerLeft();
    }), this);
    gtk_widget_add_controller(composer_, focus);
    // The list's keys and Shift+Tab, before the box's own.
    GtkEventController* first = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(first, GTK_PHASE_CAPTURE);
    g_signal_connect(first, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint,
                                                           GdkModifierType state, gpointer p) -> gboolean {
        ConversationPane* self = static_cast<ConversationPane*>(p);
        return self->composerKey(keyval, (GdkModifierType)(state & gtk_accelerator_get_default_mod_mask()));
    }), this);
    gtk_widget_add_controller(composer_, first);
    g_signal_connect(gtk_text_view_get_buffer(GTK_TEXT_VIEW(composer_)), "mark-set",
                     G_CALLBACK(+[](GtkTextBuffer* b, const GtkTextIter*, GtkTextMark* mark, gpointer p) {
                         if (mark == gtk_text_buffer_get_insert(b))
                             static_cast<ConversationPane*>(p)->context_->composerChanged(false);
                     }), this);

    g_signal_connect(gtk_text_view_get_buffer(GTK_TEXT_VIEW(composer_)), "changed",
                     G_CALLBACK(+[](GtkTextBuffer* b, gpointer p) {
                         ConversationPane* self = static_cast<ConversationPane*>(p);
                         gtk_widget_set_visible(self->placeholder_, gtk_text_buffer_get_char_count(b) == 0);
                         self->session_->noteUse();   // the idle clock starts again
                         self->context_->composerChanged(true);
                     }), this);
    // Return sends (while a turn runs it does nothing: Stop is the button);
    // Shift or Alt+Return adds a line; Escape clears.
    GtkEventController* keys = gtk_event_controller_key_new();
    g_signal_connect(keys, "key-pressed", G_CALLBACK(+[](GtkEventControllerKey*, guint keyval, guint,
                                                          GdkModifierType state, gpointer p) -> gboolean {
        ConversationPane* self = static_cast<ConversationPane*>(p);
        const GdkModifierType mods = (GdkModifierType)(state & gtk_accelerator_get_default_mod_mask());
        if (keyval == GDK_KEY_Return || keyval == GDK_KEY_KP_Enter || keyval == GDK_KEY_ISO_Enter) {
            if (mods & (GDK_SHIFT_MASK | GDK_ALT_MASK)) {
                gtk_text_buffer_insert_at_cursor(gtk_text_view_get_buffer(GTK_TEXT_VIEW(self->composer_)), "\n", 1);
                return TRUE;
            }
            if (mods) return FALSE;   // Ctrl+Enter and the like are commands'
            if (self->session_->model().canSubmit()) self->send();
            return TRUE;
        }
        if (keyval == GDK_KEY_Escape && !mods) {
            gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(self->composer_)), "", 0);
            return TRUE;
        }
        return FALSE;
    }), this);
    gtk_widget_add_controller(composer_, keys);
    drawHeader();
}

void ConversationPane::ensureTags() {
    GtkTextTagTable* table = gtk_text_buffer_get_tag_table(buffer_);
    auto tag = [&](const char* name) {
        GtkTextTag* t = gtk_text_tag_table_lookup(table, name);
        if (!t) t = gtk_text_buffer_create_tag(buffer_, name, nullptr);
        return t;
    };
    const char* muted = dark_ ? "#9CA3AF" : "#6B7280";
    const char* accent = dark_ ? "#4EA1F7" : "#0F62B5";
    const char* waiting = dark_ ? "#E8A33D" : "#8F5300";
    const char* added = dark_ ? "#73C991" : "#2E7D32";
    const char* removed = dark_ ? "#F27C7C" : "#B3261E";
    const char* problem = dark_ ? "#F14C4C" : "#C42B1C";
    const char* box = dark_ ? "#2B2B2B" : "#F0F0F0";
    GdkRGBA userBg;
    gdk_rgba_parse(&userBg, accent);
    userBg.alpha = dark_ ? 0.16f : 0.10f;
    g_object_set(tag("conv-user"), "paragraph-background-rgba", &userBg, "left-margin", 14,
                 "right-margin", 14, "pixels-above-lines", 2, "pixels-below-lines", 2, nullptr);
    g_object_set(tag("conv-gap"), "pixels-above-lines", kGap, nullptr);
    g_object_set(tag("conv-usergap"), "pixels-above-lines", kGap + 4, nullptr);
    g_object_set(tag("conv-muted"), "foreground", muted, nullptr);
    g_object_set(tag("conv-italic"), "style", PANGO_STYLE_ITALIC, nullptr);
    g_object_set(tag("conv-small"), "scale", 0.92, nullptr);
    g_object_set(tag("conv-link"), "foreground", accent, nullptr);
    g_object_set(tag("conv-verb"), "weight", 500, nullptr);
    g_object_set(tag("conv-strong"), "weight", 600, nullptr);
    g_object_set(tag("conv-mono"), "family", "monospace", "scale", 0.92, nullptr);
    g_object_set(tag("conv-indent"), "left-margin", 10 + kIndent, nullptr);
    g_object_set(tag("conv-hang"), "indent", -kIndent, "left-margin", 10 + kIndent, nullptr);
    g_object_set(tag("conv-box"), "paragraph-background", box, nullptr);
    g_object_set(tag("conv-above"), "pixels-above-lines", 3, nullptr);
    g_object_set(tag("conv-added"), "foreground", added, nullptr);
    g_object_set(tag("conv-removed"), "foreground", removed, nullptr);
    g_object_set(tag("conv-problem"), "foreground", problem, nullptr);
    g_object_set(tag("conv-waiting"), "foreground", waiting, nullptr);
    g_object_set(tag("conv-running"), "foreground", accent, nullptr);
}

void ConversationPane::setDark(bool dark) {
    if (dark == dark_) return;
    dark_ = dark;
    ensureTags();
}

void ConversationPane::setAskBar(GtkWidget* bar) {
    askBar_ = bar;
    gtk_box_append(GTK_BOX(askSlot_), bar);
}

void ConversationPane::setAsking(bool asking) {
    if (asking_ == asking) return;
    asking_ = asking;
    // Asked before the views are hidden: hiding one takes the keyboard off it.
    GtkRoot* root = gtk_widget_get_root(root_);
    GtkWidget* focus = root ? gtk_root_get_focus(root) : nullptr;
    GtkWidget* from = asking ? composerRow_ : askSlot_;
    const bool moves = focus && (focus == from || gtk_widget_is_ancestor(focus, from));
    gtk_widget_set_visible(askSlot_, asking);
    gtk_widget_set_visible(composerRow_, !asking);
    redraw();
    if (moves) focusComposer();
}

void ConversationPane::focusComposer() {
    if (asking_ && askBar_) gtk_widget_grab_focus(askBar_);
    else gtk_widget_grab_focus(composer_);
}

bool ConversationPane::hasKeyboard() const {
    GtkRoot* root = gtk_widget_get_root(root_);
    GtkWidget* focus = root ? gtk_root_get_focus(root) : nullptr;
    return focus && gtk_widget_get_mapped(root_) && (focus == root_ || gtk_widget_is_ancestor(focus, root_));
}

bool ConversationPane::hasDraft() const {
    GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(composer_));
    GtkTextIter a, z;
    gtk_text_buffer_get_bounds(b, &a, &z);
    char* raw = gtk_text_buffer_get_text(b, &a, &z, FALSE);
    bool words = false;
    for (const char* c = raw; c && *c && !words; c++)
        if (!g_ascii_isspace(*c)) words = true;
    g_free(raw);
    return words || context_->hasOwnChips();
}

// The box's keys before its own: the list's while it is open, and
// Shift+Tab for the next mode (with no mode to go to, the keyboard moves
// on as anywhere else).
bool ConversationPane::composerKey(guint keyval, GdkModifierType mods) {
    if (context_->takesKey(keyval, mods)) return true;
    if ((keyval == GDK_KEY_ISO_Left_Tab || keyval == GDK_KEY_Tab) && mods == GDK_SHIFT_MASK) {
        if (session_->cycleMode()) {
            redraw();
            return true;
        }
        bool modes = false;
        for (const Acp::Picker& p : session_->model().pickers()) modes = modes || p.isMode;
        if (!modes) return false;
        gtk_widget_error_bell(composer_);
        return true;
    }
    return false;
}

// ------------------------------------------------------------ drawing

void ConversationPane::sessionChanged() {
    if (drawTimer_) return;
    const gint64 since = (g_get_monotonic_time() - lastDraw_) / 1000;
    const guint wait = since >= kDrawEveryMs ? 0 : (guint)(kDrawEveryMs - since);
    drawTimer_ = g_timeout_add(wait, onDrawTimer, this);
}

gboolean ConversationPane::onDrawTimer(gpointer p) {
    ConversationPane* self = static_cast<ConversationPane*>(p);
    self->drawTimer_ = 0;
    self->redraw();
    return G_SOURCE_REMOVE;
}

void ConversationPane::drawHeader() {
    const Acp::Pane& m = session_->model();
    const std::string agent = m.agent().name.empty() ? "Antigravity" : m.agent().name;
    gtk_label_set_text(GTK_LABEL(name_), agent.c_str());
    const std::string title = m.title();
    gtk_label_set_text(GTK_LABEL(title_), title.c_str());
    gtk_widget_set_tooltip_text(title_, title.empty() ? nullptr : title.c_str());
    const bool running = session_->processRunning();
    // One button says Stop, the turn's: stopping the agent is in the menu.
    gtk_widget_set_visible(start_, !running);
    gtk_widget_set_tooltip_text(start_, ("Start " + agent).c_str());
    gtk_widget_set_visible(stopAgent_, running);
    gtk_widget_set_visible(stopSeparator_, running);
    gtk_button_set_label(GTK_BUTTON(stopAgent_), ("Stop " + agent).c_str());
    gtk_widget_set_tooltip_text(menu_, (agent + " menu").c_str());
    const bool turn = m.turnRunning() || !m.canSubmit();
    gtk_button_set_label(GTK_BUTTON(send_), turn ? "Stop" : "Send");
    gtk_widget_set_tooltip_text(send_, turn ? "Stop this turn; what it has done stays" : "Send (Enter)");
    gtk_label_set_text(GTK_LABEL(placeholder_),
                       ("Ask " + agent + ". Enter sends; Shift+Enter adds a line.").c_str());
    const std::string status = m.status();
    gtk_label_set_text(GTK_LABEL(status_), status.c_str());
    gtk_widget_set_visible(status_, !status.empty());
    if (m.statusIsProblem()) gtk_widget_add_css_class(status_, "minicode-conversation-problem");
    else gtk_widget_remove_css_class(status_, "minicode-conversation-problem");
    const Acp::ContextMeter meter = m.contextMeter();
    gtk_widget_set_visible(meter_, meter.shown);
    if (meter.shown) {
        gtk_level_bar_set_value(GTK_LEVEL_BAR(meterBar_), std::clamp(meter.fraction, 0.0, 1.0));
        gtk_label_set_text(GTK_LABEL(meterText_), meter.text.c_str());
        gtk_widget_set_tooltip_text(meter_, meter.tip.c_str());
    }
    // Too narrow for both, the title goes before the agent's name.
    gtk_widget_set_visible(name_, title.empty() || gtk_widget_get_width(root_) > 320);
    const Acp::PlanSummary plan = m.planSummary();
    gtk_widget_set_visible(plan_, plan.shown && !asking_);
    if (plan.shown) {
        std::string markup;
        char* h = g_markup_escape_text(plan.heading.c_str(), -1);
        markup += std::string("<b>") + h + "</b>";
        g_free(h);
        const std::vector<Acp::PlanEntry>& entries = m.plan();
        for (size_t i = 0; i < entries.size(); i++) {
            const Acp::PlanEntry& e = entries[i];
            const bool done = e.status == "completed";
            const bool now = (int)i == plan.current;
            char* t = g_markup_escape_text(e.content.c_str(), -1);
            markup += std::string("\n") + (done ? "✓ " : now ? "▸ " : "○ ");
            markup += done ? std::string("<span alpha=\"60%\">") + t + "</span>"
                           : now ? std::string("<b>") + t + "</b>" : std::string(t);
            g_free(t);
        }
        gtk_label_set_markup(GTK_LABEL(plan_), markup.c_str());
    }
}

void ConversationPane::redraw() {
    lastDraw_ = g_get_monotonic_time();
    if (drawTimer_) {
        g_source_remove(drawTimer_);
        drawTimer_ = 0;
    }
    ++redraws_;
    drawHeader();
    modes_->show(session_->model().pickers());
    context_->sessionChanged();
    update();
}

bool ConversationPane::atEnd() const {
    GtkAdjustment* v = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll_));
    return gtk_adjustment_get_value(v) + gtk_adjustment_get_page_size(v) >= gtk_adjustment_get_upper(v) - 4;
}

void ConversationPane::scrollToEnd() {
    GtkTextIter end;
    gtk_text_buffer_get_end_iter(buffer_, &end);
    GtkTextMark* mark = gtk_text_buffer_get_mark(buffer_, "conv-end");
    gtk_text_buffer_move_mark(buffer_, mark, &end);
    gtk_text_view_scroll_mark_onscreen(GTK_TEXT_VIEW(view_), mark);
    // Once the new lines have their heights, again.
    std::weak_ptr<bool> alive = alive_;
    struct Again {
        ConversationPane* self;
        std::weak_ptr<bool> alive;
    };
    g_idle_add_full(G_PRIORITY_LOW,
                    +[](gpointer p) -> gboolean {
                        Again* a = static_cast<Again*>(p);
                        auto live = a->alive.lock();
                        if (!live || !*live) return G_SOURCE_REMOVE;
                        GtkAdjustment* v = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(a->self->scroll_));
                        gtk_adjustment_set_value(v, gtk_adjustment_get_upper(v) - gtk_adjustment_get_page_size(v));
                        return G_SOURCE_REMOVE;
                    },
                    new Again{this, alive}, +[](gpointer p) { delete static_cast<Again*>(p); });
}

void ConversationPane::update() {
    const Acp::Pane& m = session_->model();
    if (drawn_ && m.version() == drawnVersion_) return;
    const bool following = !drawn_ || atEnd();
    drawn_ = true;
    drawnVersion_ = m.version();
    matchRows(m.items());
    if (following) scrollToEnd();
}

void ConversationPane::erase(int at, int length) {
    if (length <= 0) return;
    GtkTextIter a, b;
    gtk_text_buffer_get_iter_at_offset(buffer_, &a, at);
    gtk_text_buffer_get_iter_at_offset(buffer_, &b, at + length);
    gtk_text_buffer_delete(buffer_, &a, &b);
}

// The rows made to be `items`: the same rows stay, the changed are put
// again, the gone are taken out.
void ConversationPane::matchRows(const std::vector<Acp::PaneItem>& items) {
    std::vector<Shown> now;
    now.reserve(items.size());
    int at = 0;
    size_t old = 0;
    for (const Acp::PaneItem& item : items) {
        size_t found = old;
        while (found < rows_.size() && rows_[found].key != item.key) ++found;
        if (found < rows_.size()) {
            int gone = 0;
            for (; old < found; ++old) gone += rows_[old].length;
            erase(at, gone);
            Shown& was = rows_[old++];
            if (was.stamp == item.stamp && was.first == (at == 0) &&
                was.open == (open_.count(item.key) > 0) && was.whole == (whole_.count(item.key) > 0)) {
                now.push_back(std::move(was));
            } else {
                erase(at, was.length);
                now.push_back(put(item, at));
            }
        } else {
            now.push_back(put(item, at));
        }
        at += now.back().length;
    }
    GtkTextIter a, b;
    gtk_text_buffer_get_iter_at_offset(buffer_, &a, at);
    gtk_text_buffer_get_end_iter(buffer_, &b);
    gtk_text_buffer_delete(buffer_, &a, &b);
    rows_ = std::move(now);
}

// Row `item` into the text at `at`.
ConversationPane::Shown ConversationPane::put(const Acp::PaneItem& item, int at) {
    const Acp::PaneRow row = session_->model().row(item);
    Shown now;
    now.key = item.key;
    now.stamp = item.stamp;
    now.first = at == 0;
    now.open = open_.count(item.key) > 0;
    now.whole = whole_.count(item.key) > 0;
    Builder b{buffer_, at, at, {}, {}};
    using Kind = Acp::PaneRow::Kind;
    switch (row.kind) {
    case Kind::User: promptRow(b, row); break;
    case Kind::Notice: noticeRow(b, row); break;
    case Kind::Tool: toolRow(b, row, item.key, now.open, now.whole); break;
    case Kind::Thought:
        thoughtHead(b, row, item.key, now.open);
        if (now.open) markdown(b, row.text, true);
        break;
    case Kind::Agent: markdown(b, row.text, false); break;
    }
    b.endLine();
    // The gap above the row, on its first line.
    if (!now.first && row.kind != Kind::User) b.tag(at, std::min(b.pos, at + 1), {"conv-gap"});
    now.length = b.pos - at;
    now.links = std::move(b.links);
    now.pages = std::move(b.pages);
    return now;
}

void ConversationPane::promptRow(Builder& b, const Acp::PaneRow& row) {
    const int start = b.pos;
    b.add(row.text, {row.pending ? "conv-muted" : nullptr});
    if (row.pending) b.add("  (" + row.pendingWhy + ")", {"conv-muted", "conv-italic", "conv-small"});
    // What went with it, on a line of its own under it: each opens its file.
    if (!row.chips.empty()) {
        b.add("\n");
        bool firstChip = true;
        for (const Acp::Chip& c : row.chips) {
            if (!firstChip) b.add("   ");
            firstChip = false;
            const int from = b.pos;
            const bool opens = c.target.kind != Acp::LinkTarget::Kind::None;
            b.add(c.label, {opens ? "conv-link" : "conv-muted", "conv-small"});
            if (!c.note.empty())
                b.add(" (" + c.note + ")", {c.problem ? "conv-waiting" : "conv-muted", "conv-small"});
            if (opens) {
                Link l;
                l.click = Click::Open;
                l.target = c.target;
                b.link(from, l);
            }
        }
    }
    b.add("\n");
    b.tag(start, b.pos, {"conv-user"});
    if (start > 0) b.tag(start, start + 1, {"conv-usergap"});
}

void ConversationPane::noticeRow(Builder& b, const Acp::PaneRow& row) {
    b.add(row.text + "\n", {row.problem ? "conv-problem" : "conv-muted", "conv-italic"});
}

void ConversationPane::thoughtHead(Builder& b, const Acp::PaneRow& row, uint64_t key, bool open) {
    std::string line = Acp::thoughtLine(row.text, row.live);
    if (open && !row.live) line = "Thought";
    const int from = b.pos;
    b.add(std::string(open ? "▾ " : "▸ ") + line, {"conv-muted", "conv-small"});
    Link l;
    l.click = Click::Toggle;
    l.key = key;
    b.link(from, l);
    b.add("\n", {"conv-small"});
}

void ConversationPane::toolRow(Builder& b, const Acp::PaneRow& row, uint64_t key, bool open, bool whole) {
    if (!row.tool) {
        b.add(row.text + "\n");
        return;
    }
    const std::string& folder = session_->model().folder();
    const Acp::ToolRow t = Acp::toolRow(*row.tool, folder, row.toolState);
    const int start = b.pos;
    b.add(t.opensChange ? "  " : open ? "▾ " : "▸ ", {"conv-muted"});
    b.add(t.verb + " ", {"conv-muted", "conv-verb"});
    b.add(t.subject, {t.command ? "conv-mono" : nullptr});
    if (!t.lines.empty()) b.add(", " + t.lines, {"conv-muted"});
    if (t.changes.size() == 1) {
        b.add("  +" + std::to_string(t.changes[0].added), {"conv-added"});
        b.add(" −" + std::to_string(t.changes[0].removed), {"conv-removed"});
    }
    const char* state = t.problem                               ? "conv-problem"
                        : t.state == Acp::ToolState::Waiting    ? "conv-waiting"
                        : t.state == Acp::ToolState::Running    ? "conv-running"
                                                                : "conv-muted";
    b.add("  " + t.word, {state, t.state == Acp::ToolState::Waiting ? "conv-strong" : nullptr});
    Link head;
    head.click = t.opensChange ? Click::Change : Click::Toggle;
    head.key = key;
    head.index = 0;
    b.link(start, head);
    b.add("\n");
    b.tag(start, b.pos, {"conv-hang"});
    if (!open || t.opensChange) return;
    // What an opened call shows, under its line.
    using Style = Acp::ToolBlock::Style;
    for (const Acp::ToolBlock& blk : Acp::toolDetail(*row.tool, folder, row.toolState, whole)) {
        const int from = b.pos;
        switch (blk.style) {
        case Style::Command:
            b.add("$ " + blk.text, {"conv-mono", "conv-box", "conv-indent"});
            break;
        case Style::Arguments:
            b.add(blk.text, {"conv-mono", "conv-box", "conv-indent"});
            break;
        case Style::Error:
            b.add(blk.text, {"conv-mono", "conv-box", "conv-indent", "conv-problem"});
            break;
        case Style::Output:
            b.add(blk.text, {"conv-mono", "conv-box", "conv-indent"});
            break;
        case Style::Change: {
            b.add(blk.text, {"conv-mono", "conv-box", "conv-indent"});
            // Its "- " and "+ " lines in the diff's colors.
            int lineStart = from;
            GtkTextIter it;
            gtk_text_buffer_get_iter_at_offset(buffer_, &it, from);
            while (gtk_text_iter_get_offset(&it) < b.pos) {
                const gunichar c = gtk_text_iter_get_char(&it);
                GtkTextIter end = it;
                if (!gtk_text_iter_ends_line(&end)) gtk_text_iter_forward_to_line_end(&end);
                const int lineEnd = std::min(gtk_text_iter_get_offset(&end), b.pos);
                if (c == '+' || c == '-') b.tag(lineStart, lineEnd, {c == '+' ? "conv-added" : "conv-removed"});
                if (!gtk_text_iter_forward_line(&it)) break;
                lineStart = gtk_text_iter_get_offset(&it);
            }
            break;
        }
        case Style::Note:
            b.add(blk.text, {"conv-muted", "conv-italic", "conv-small", "conv-indent", "conv-above"});
            break;
        case Style::File: {
            b.add(blk.text, {"conv-link", "conv-small", "conv-indent", "conv-above"});
            Link l;
            l.click = Click::Open;
            l.key = key;
            l.target.kind = Acp::LinkTarget::Kind::File;
            l.target.path = blk.path;
            l.target.line = blk.line;
            l.target.endLine = blk.endLine;
            b.link(from, l);
            break;
        }
        case Style::Edited: {
            b.add(blk.text, {"conv-link", "conv-small", "conv-indent", "conv-above"});
            Link l;
            l.click = Click::Change;
            l.key = key;
            l.index = blk.index;
            b.link(from, l);
            if (blk.index < t.changes.size()) {
                b.add("  +" + std::to_string(t.changes[blk.index].added), {"conv-added", "conv-small"});
                b.add(" −" + std::to_string(t.changes[blk.index].removed), {"conv-removed", "conv-small"});
            }
            break;
        }
        case Style::More:
        case Style::Less: {
            b.add(blk.style == Style::More ? blk.text + "  Show all" : blk.text,
                  {"conv-link", "conv-small", "conv-indent", "conv-box"});
            Link l;
            l.click = Click::Whole;
            l.key = key;
            b.link(from, l);
            break;
        }
        }
        b.add("\n");
    }
}

// An agent's message, or an open thought (`dim`), as Markdown; every link
// the renderer made is read again, and is ours or gone.
void ConversationPane::markdown(Builder& b, const std::string& text, bool dim) {
    const std::string& folder = session_->model().folder();
    const std::vector<MdRun> runs = Acp::messageRuns(text, folder);
    if (runs.empty()) return;
    auto hooks = std::make_shared<Markdown::Hooks>();
    hooks->folder = folder;
    std::weak_ptr<bool> alive = alive_;
    hooks->link = [this, alive, folder](const std::string& url) {
        auto a = alive.lock();
        if (!a || !*a) return;
        const Acp::LinkTarget t = Acp::readLink(url, folder);
        if (t.kind != Acp::LinkTarget::Kind::None && host_.openLink) host_.openLink(t);
    };
    const int from = b.pos;
    auto page = std::make_shared<Markdown::Page>(
        Markdown::renderRuns(GTK_TEXT_VIEW(view_), buffer_, runs, 0, runs.size(), from, hooks));
    b.pos = from + page->length;
    for (const Markdown::Span& sp : page->spans) {
        if (sp.url.empty()) continue;
        const Acp::LinkTarget t = Acp::readLink(sp.url, folder);
        if (t.kind == Acp::LinkTarget::Kind::None) {
            GtkTextIter x, y;
            gtk_text_buffer_get_iter_at_offset(buffer_, &x, sp.start);
            gtk_text_buffer_get_iter_at_offset(buffer_, &y, sp.end);
            gtk_text_buffer_remove_tag_by_name(buffer_, "md_link", &x, &y);
            continue;
        }
        Link l;
        l.click = Click::Open;
        l.target = t;
        l.start = sp.start - b.at;
        l.end = sp.end - b.at;
        b.links.push_back(l);
    }
    const int width = gtk_widget_get_width(view_);
    Markdown::fit(*page, width > 0 ? width - 24 : 400);
    b.endLine();
    if (dim) b.tag(from, b.pos, {"conv-muted", "conv-indent", "conv-small"});
    b.pages.push_back(page);
}

// ------------------------------------------------------------ clicks

const ConversationPane::Link* ConversationPane::linkAt(int offset, size_t* rowOut) const {
    int at = 0;
    for (size_t i = 0; i < rows_.size(); i++) {
        const Shown& r = rows_[i];
        if (offset < at + r.length) {
            for (const Link& l : r.links)
                if (offset >= at + l.start && offset < at + l.end) {
                    if (rowOut) *rowOut = i;
                    return &l;
                }
            return nullptr;
        }
        at += r.length;
    }
    return nullptr;
}

void ConversationPane::act(const Link& link) {
    switch (link.click) {
    case Click::Open:
        if (host_.openLink) host_.openLink(link.target);
        return;
    case Click::Toggle:
        if (!open_.erase(link.key)) open_.insert(link.key);
        break;
    case Click::Whole:
        if (!whole_.erase(link.key)) whole_.insert(link.key);
        break;
    case Click::Change: {
        const Acp::ToolCall* tool = session_->model().toolOf(link.key);
        const Acp::Diff* d = tool ? Acp::changeOf(*tool, link.index) : nullptr;
        if (d && host_.openChange) host_.openChange(*d, link.key, link.index);
        return;
    }
    }
    // Opened or closed: drawn again in place, the view where it was.
    drawn_ = false;
    GtkAdjustment* v = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scroll_));
    const double was = gtk_adjustment_get_value(v);
    const Acp::Pane& m = session_->model();
    drawnVersion_ = m.version();
    drawn_ = true;
    matchRows(m.items());
    gtk_adjustment_set_value(v, was);
}

// ------------------------------------------------------------ sending

void ConversationPane::send() {
    if (asking_) return;
    const Acp::Pane& m = session_->model();
    if (m.turnRunning() || !m.canSubmit()) {
        session_->cancel();
        redraw();
        return;
    }
    GtkTextBuffer* cb = gtk_text_view_get_buffer(GTK_TEXT_VIEW(composer_));
    GtkTextIter a, z;
    gtk_text_buffer_get_bounds(cb, &a, &z);
    char* raw = gtk_text_buffer_get_text(cb, &a, &z, FALSE);
    const std::string text = raw ? raw : "";
    g_free(raw);
    bool blank = true;
    for (char c : text)
        if (!g_ascii_isspace(c)) blank = false;
    if (blank) return;
    if (context_->submit(text)) {
        gtk_text_buffer_set_text(cb, "", 0);
        redraw();
        scrollToEnd();   // to what was sent, wherever the reader was
        return;
    }
    redraw();
}

// ------------------------------------------------------------ for the checks

std::string ConversationPane::transcriptText() const {
    GtkTextIter a, z;
    gtk_text_buffer_get_bounds(buffer_, &a, &z);
    char* t = gtk_text_buffer_get_text(buffer_, &a, &z, FALSE);
    std::string out = t ? t : "";
    g_free(t);
    return out;
}

std::string ConversationPane::rowText(size_t i) const {
    if (i >= rows_.size()) return "";
    int at = 0;
    for (size_t k = 0; k < i; k++) at += rows_[k].length;
    GtkTextIter a, z;
    gtk_text_buffer_get_iter_at_offset(buffer_, &a, at);
    gtk_text_buffer_get_iter_at_offset(buffer_, &z, at + rows_[i].length);
    char* t = gtk_text_buffer_get_text(buffer_, &a, &z, FALSE);
    std::string out = t ? t : "";
    g_free(t);
    return out;
}

std::vector<std::string> ConversationPane::rowLinks(size_t i) const {
    std::vector<std::string> out;
    if (i >= rows_.size()) return out;
    int at = 0;
    for (size_t k = 0; k < i; k++) at += rows_[k].length;
    for (const Link& l : rows_[i].links) {
        GtkTextIter a, z;
        gtk_text_buffer_get_iter_at_offset(buffer_, &a, at + l.start);
        gtk_text_buffer_get_iter_at_offset(buffer_, &z, at + l.end);
        char* t = gtk_text_buffer_get_text(buffer_, &a, &z, FALSE);
        out.push_back(t ? t : "");
        g_free(t);
    }
    return out;
}

bool ConversationPane::clickLink(size_t row, size_t link) {
    if (row >= rows_.size() || link >= rows_[row].links.size()) return false;
    const Link copy = rows_[row].links[link];
    act(copy);
    return true;
}
