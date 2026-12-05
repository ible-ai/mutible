// EditorUrls.cpp — see EditorUrls.h.
#include "EditorUrls.h"

#include "CodeView.h"
#include "Editor.h"
#include "TermLinks.h"

#include <algorithm>
#include <cmath>

// ---------------------------------------------------------------- life

EditorUrls::EditorUrls(Editor* editor) : editor_(editor), view_(editor->textView()) {
    // Ctrl+click, ahead of the text view's own gestures and claimed only on
    // a URL, so the view places no caret and starts no selection there and
    // every other press goes on as before.
    click_ = gtk_gesture_click_new();
    gtk_gesture_single_set_button(GTK_GESTURE_SINGLE(click_), GDK_BUTTON_PRIMARY);
    gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(click_), GTK_PHASE_CAPTURE);
    g_signal_connect(click_, "pressed", G_CALLBACK(onPressed), this);
    gtk_widget_add_controller(view_, GTK_EVENT_CONTROLLER(click_));
    // The moves come through Editor::onMotion (the swatches' hand shares the
    // pointer); leaving the view is this class's own.
    motion_ = gtk_event_controller_motion_new();
    g_signal_connect(motion_, "leave", G_CALLBACK(onLeave), this);
    gtk_widget_add_controller(view_, motion_);
    // Before the language server's tooltip, which is connected later
    // (LspSession is made after the editor): on a URL the hint is the
    // tooltip, and no hover is asked for the word under it.
    gtk_widget_set_has_tooltip(view_, TRUE);
    g_signal_connect(view_, "query-tooltip", G_CALLBACK(onQueryTooltip), this);
    // Another tab on show: what was underlined is another buffer's.
    g_signal_connect_swapped(view_, "notify::buffer", G_CALLBACK(+[](gpointer self) {
        static_cast<EditorUrls*>(self)->clearHover();
    }), this);
    // A scroll moves the text under a pointer that has not moved.
    if (GtkAdjustment* adj = gtk_scrollable_get_vadjustment(GTK_SCROLLABLE(view_))) {
        vadj_ = GTK_ADJUSTMENT(g_object_ref(adj));
        g_signal_connect_swapped(vadj_, "value-changed", G_CALLBACK(+[](gpointer self) {
            EditorUrls* u = static_cast<EditorUrls*>(self);
            if (u->ctrl_ || !u->hover_.url.empty()) u->updateHover();
        }), this);
    }
    // The window exists once the view is in one.
    g_signal_connect_swapped(view_, "realize", G_CALLBACK(+[](gpointer self) {
        static_cast<EditorUrls*>(self)->watchWindow();
    }), this);
    if (gtk_widget_get_realized(view_)) watchWindow();
    pass_ = editor->codeView()->addPass(CodeView::Layer::AboveText, 15,
                                        [this](GtkSnapshot* s, const GdkRectangle& v) { draw(s, v); });
}

// Runs while the window's widgets still exist (Editor's destructor).
EditorUrls::~EditorUrls() {
    alive_.reset();
    g_signal_handlers_disconnect_by_data(view_, this);
    g_signal_handlers_disconnect_by_data(click_, this);
    g_signal_handlers_disconnect_by_data(motion_, this);
    if (vadj_) {
        g_signal_handlers_disconnect_by_data(vadj_, this);
        g_object_unref(vadj_);
    }
    if (keysWindow_) {
        gtk_widget_remove_controller(keysWindow_, windowKeys_);
        g_object_remove_weak_pointer(G_OBJECT(keysWindow_), (gpointer*)&keysWindow_);
    }
    if (CodeView* cv = CodeView::of(view_)) cv->removePass(pass_);
}

// Pressing or letting go of Ctrl without moving the mouse shows or hides
// the underline too. Key events go to the focused widget, which may be the
// tree or the terminal, so this listens on the window, as the terminal's
// links do.
void EditorUrls::watchWindow() {
    GtkWidget* win = GTK_WIDGET(gtk_widget_get_root(view_));
    if (!win || win == keysWindow_) return;
    if (keysWindow_) {
        gtk_widget_remove_controller(keysWindow_, windowKeys_);
        g_object_remove_weak_pointer(G_OBJECT(keysWindow_), (gpointer*)&keysWindow_);
    }
    windowKeys_ = gtk_event_controller_key_new();
    gtk_event_controller_set_propagation_phase(windowKeys_, GTK_PHASE_CAPTURE);
    g_signal_connect(windowKeys_, "key-pressed", G_CALLBACK(onWindowKey), this);
    g_signal_connect(windowKeys_, "key-released", G_CALLBACK(onWindowKey), this);
    gtk_widget_add_controller(win, windowKeys_);
    keysWindow_ = win;
    g_object_add_weak_pointer(G_OBJECT(win), (gpointer*)&keysWindow_);
}

gboolean EditorUrls::onWindowKey(GtkEventControllerKey* k, guint keyval, guint, GdkModifierType,
                                 gpointer selfp) {
    EditorUrls* self = static_cast<EditorUrls*>(selfp);
    if (keyval != GDK_KEY_Control_L && keyval != GDK_KEY_Control_R) return FALSE;
    // key-pressed and key-released share the handler; which one ran is in
    // the event itself (its state is from before the key).
    GdkEvent* ev = gtk_event_controller_get_current_event(GTK_EVENT_CONTROLLER(k));
    const bool down = ev && gdk_event_get_event_type(ev) == GDK_KEY_PRESS;
    if (down == self->ctrl_) return FALSE;
    self->ctrl_ = down;
    if (self->pointerIn_) self->updateHover();
    return FALSE;   // Ctrl still reaches whoever has the keyboard
}

// ---------------------------------------------------------------- finding

bool EditorUrls::at(Editor* editor, double x, double y, Hit* out) {
    if (!editor || !editor->isSource()) return false;
    GtkTextView* tv = GTK_TEXT_VIEW(editor->textView());
    int bx = 0, by = 0;
    gtk_text_view_window_to_buffer_coords(tv, GTK_TEXT_WINDOW_WIDGET, (int)x, (int)y, &bx, &by);
    if (bx < 0) return false;   // the gutter
    GtkTextIter it;
    // False past the end of a line or below the text; the newline is no
    // part of a URL either.
    if (!gtk_text_view_get_iter_at_location(tv, &it, bx, by) || gtk_text_iter_ends_line(&it))
        return false;

    // The piece of the line TermLinks::urlAt needs: more than kUrlReach
    // bytes either side of the pointer's character (as many characters is
    // at least as many bytes), or to the line's ends. A slice keeps every
    // character, a hidden long line's included, at its offset.
    const int reach = (int)TermLinks::kUrlReach + 1;
    const int line = gtk_text_iter_get_line(&it);
    GtkTextIter from = it, lineStart = it;
    gtk_text_iter_set_line_offset(&lineStart, 0);
    gtk_text_iter_backward_chars(&from, reach);
    if (gtk_text_iter_compare(&from, &lineStart) < 0) from = lineStart;
    GtkTextIter to = it;
    gtk_text_iter_forward_chars(&to, reach);
    if (gtk_text_iter_get_line(&to) != line) {   // the line ends within reach
        to = it;
        gtk_text_iter_forward_to_line_end(&to);
    }
    char* text = gtk_text_iter_get_slice(&from, &to);
    const int base = gtk_text_iter_get_offset(&from);
    const char* under = g_utf8_offset_to_pointer(text, gtk_text_iter_get_offset(&it) - base);
    // A piece cut just inside a "\r\n" ends in its '\r', which is no part
    // of a URL.
    std::string piece(text);
    while (!piece.empty() && (piece.back() == '\r' || piece.back() == '\n')) piece.pop_back();
    TermLinks::Link l;
    const bool found = TermLinks::urlAt(piece, (size_t)(under - text), l);
    if (found && out) {
        // Back from bytes of the piece to characters of the buffer.
        out->url = l.target;
        out->start = base + (int)g_utf8_pointer_to_offset(text, text + l.start);
        out->end = out->start + (int)g_utf8_strlen(text + l.start, (gssize)l.length);
    }
    g_free(text);
    return found;
}

bool EditorUrls::takesPress(Editor* editor, GdkModifierType state, double x, double y, Hit* out) {
    if (!(state & GDK_CONTROL_MASK) || (state & (GDK_ALT_MASK | GDK_SUPER_MASK))) return false;
    return at(editor, x, y, out);
}

// ---------------------------------------------------------------- the mouse

void EditorUrls::onPressed(GtkGestureClick* g, int n, double x, double y, gpointer selfp) {
    EditorUrls* self = static_cast<EditorUrls*>(selfp);
    const GdkModifierType state =
        gtk_event_controller_get_current_event_state(GTK_EVENT_CONTROLLER(g));
    Hit hit;
    if (!takesPress(self->editor_, state, x, y, &hit)) return;
    gtk_gesture_set_state(GTK_GESTURE(g), GTK_EVENT_SEQUENCE_CLAIMED);
    if (n != 1) return;   // a double click opens it once
    self->open(hit.url);
}

// Once the press is done with: showing the browser pane rearranges the
// window's panes, which is no business of an event still being handled.
void EditorUrls::open(const std::string& url) {
    clearHover();
    struct Job {
        std::weak_ptr<int> alive;
        EditorUrls* self;
        std::string url;
    };
    auto* job = new Job{alive_, this, url};
    g_idle_add_full(G_PRIORITY_DEFAULT_IDLE, [](gpointer d) -> gboolean {
        auto* j = static_cast<Job*>(d);
        if (j->alive.expired()) return G_SOURCE_REMOVE;
        // 0.0.0.0 and [::], which a server listening everywhere prints, as
        // localhost (the Mac's browser refuses them; the address is the
        // same one on both systems).
        const std::string address = TermLinks::browserAddress(j->url);
        j->self->lastOpened_ = address;
        j->self->editor_->openUrl(address);
        return G_SOURCE_REMOVE;
    }, job, [](gpointer d) { delete static_cast<Job*>(d); });
}

void EditorUrls::pointerMoved(double x, double y, GdkModifierType state, bool handAnyway) {
    pointerIn_ = true;
    x_ = x;
    y_ = y;
    handAnyway_ = handAnyway;
    ctrl_ = (state & GDK_CONTROL_MASK) != 0;
    // Looked up only while Ctrl is held: an ordinary move costs nothing.
    if (ctrl_ || !hover_.url.empty()) updateHover();
    else setHand(handAnyway_);
}

void EditorUrls::onLeave(GtkEventControllerMotion*, gpointer selfp) {
    EditorUrls* self = static_cast<EditorUrls*>(selfp);
    self->pointerIn_ = false;
    self->handAnyway_ = false;
    self->clearHover();
}

// The URL under the pointer while Ctrl is held, underlined, with the hand.
void EditorUrls::updateHover() {
    Hit hit;
    const bool found = ctrl_ && pointerIn_ && gtk_widget_get_mapped(view_) &&
                       at(editor_, x_, y_, &hit);
    GtkTextBuffer* buffer = found ? gtk_text_view_get_buffer(GTK_TEXT_VIEW(view_)) : nullptr;
    if (hit.url != hover_.url || hit.start != hover_.start || hit.end != hover_.end ||
        buffer != hoverBuffer_) {
        hover_ = hit;
        hoverBuffer_ = buffer;
        if (hover_.url.empty()) drawn_.clear();
        gtk_widget_queue_draw(view_);
    }
    setHand(handAnyway_ || found);
}

void EditorUrls::clearHover() {
    if (!hover_.url.empty()) {
        hover_ = Hit{};
        hoverBuffer_ = nullptr;
        drawn_.clear();
        gtk_widget_queue_draw(view_);
    }
    setHand(pointerIn_ && handAnyway_);
}

void EditorUrls::setHand(bool hand) {
    if (hand == hand_) return;
    hand_ = hand;
    // "text" is GtkTextView's own pointer over its text.
    gtk_widget_set_cursor_from_name(view_, hand ? "pointer" : "text");
}

// The rest's hint: GTK asks once the pointer has rested, and again as it
// moves while the tooltip shows.
gboolean EditorUrls::onQueryTooltip(GtkWidget*, int x, int y, gboolean keyboard, GtkTooltip* tip,
                                    gpointer selfp) {
    EditorUrls* self = static_cast<EditorUrls*>(selfp);
    if (keyboard || !at(self->editor_, x, y, nullptr)) {
        self->lastHint_.clear();
        return FALSE;   // the language server's tooltip, if it has one
    }
    self->lastHint_ = TermLinks::restHint(false, "");
    gtk_tooltip_set_text(tip, self->lastHint_.c_str());
    return TRUE;
}

// ---------------------------------------------------------------- drawing

// One pixel under each piece of the URL, a piece a display line (a wrapped
// URL has several), in the text's color, where a text underline would go.
void EditorUrls::draw(GtkSnapshot* s, const GdkRectangle&) {
    drawn_.clear();
    if (hover_.url.empty()) return;
    GtkTextView* tv = GTK_TEXT_VIEW(view_);
    GtkTextBuffer* buffer = gtk_text_view_get_buffer(tv);
    if (buffer != hoverBuffer_ || hover_.end > gtk_text_buffer_get_char_count(buffer)) return;
    GtkTextIter a, end;
    gtk_text_buffer_get_iter_at_offset(buffer, &a, hover_.start);
    gtk_text_buffer_get_iter_at_offset(buffer, &end, hover_.end);
    // An edit since the pointer last moved: the URL may be elsewhere now.
    char* now = gtk_text_iter_get_slice(&a, &end);
    const bool same = hover_.url == now;
    g_free(now);
    if (!same) return;
    GdkRGBA color;
    gtk_widget_get_color(view_, &color);
    for (int pieces = 0; pieces < 1000 && gtk_text_iter_compare(&a, &end) < 0; pieces++) {
        GtkTextIter next = a;
        const bool more = gtk_text_view_forward_display_line(tv, &next);
        GtkTextIter stop = end;
        if (more && gtk_text_iter_compare(&next, &a) > 0 && gtk_text_iter_compare(&next, &end) < 0)
            stop = next;
        GtkTextIter last = stop;
        gtk_text_iter_backward_char(&last);
        GdkRectangle first, lastBox;
        gtk_text_view_get_iter_location(tv, &a, &first);
        gtk_text_view_get_iter_location(tv, &last, &lastBox);
        const int x0 = first.x, x1 = lastBox.x + std::max(lastBox.width, 1);
        if (x1 > x0) {
            const GdkRectangle r{x0, first.y + first.height - 2, x1 - x0, 1};
            const graphene_rect_t g = GRAPHENE_RECT_INIT((float)r.x, (float)r.y, (float)r.width,
                                                         (float)r.height);
            gtk_snapshot_append_color(s, &color, &g);
            drawn_.push_back(r);
        }
        if (gtk_text_iter_equal(&stop, &end)) break;
        a = stop;
    }
}
