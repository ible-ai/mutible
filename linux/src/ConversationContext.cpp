// ConversationContext.cpp — see ConversationContext.h.
#include "ConversationContext.h"

#include "CommandPalette.h"
#include "ConversationSession.h"
#include "LspClient.h"   // Lsp::toUtf16, toUtf8

#include <gio/gio.h>
#include <sys/stat.h>

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <set>

namespace {

constexpr size_t kMostRows = 50;       // in the list
constexpr guint kLookAfterMs = 300;    // the copies, once typing pauses
constexpr size_t kMostFiles = 20000;   // Quick Open's

std::string escaped(const std::string& s) {
    char* e = g_markup_escape_text(s.c_str(), -1);
    std::string out = e ? e : "";
    g_free(e);
    return out;
}

// UTF-16 units to the buffer's characters (code points).
int charsOf(const std::u16string& text, size_t units) {
    int chars = 0;
    for (size_t i = 0; i < units && i < text.size(); i++) {
        const char16_t c = text[i];
        if (c >= 0xD800 && c < 0xDC00 && i + 1 < text.size()) i++;
        chars++;
    }
    return chars;
}

// A name with the units at `marks` in bold.
std::string markupOf(const std::u16string& name, const std::set<size_t>& marks) {
    std::string out;
    for (size_t i = 0; i < name.size(); i++) {
        size_t n = 1;
        if (name[i] >= 0xD800 && name[i] < 0xDC00 && i + 1 < name.size()) n = 2;
        const std::string piece = escaped(Lsp::toUtf8(name.substr(i, n)));
        out += marks.count(i) ? "<b>" + piece + "</b>" : piece;
        i += n - 1;
    }
    return out;
}

std::string baseName(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string dirName(const std::string& path) {
    const size_t slash = path.find_last_of('/');
    return slash == std::string::npos ? std::string() : path.substr(0, slash);
}

std::string lower(std::string s) {
    for (char& c : s) c = (char)g_ascii_tolower(c);
    return s;
}

// A picture as PNG bytes, by GdkTexture's loaders; "" when it cannot.
std::string pngOf(const std::string& bytes) {
    if (bytes.empty()) return "";
    GBytes* in = g_bytes_new(bytes.data(), bytes.size());
    GdkTexture* t = gdk_texture_new_from_bytes(in, nullptr);
    g_bytes_unref(in);
    if (!t) return "";
    GBytes* png = gdk_texture_save_to_png_bytes(t);
    g_object_unref(t);
    gsize len = 0;
    const char* data = static_cast<const char*>(g_bytes_get_data(png, &len));
    std::string out(data ? data : "", data ? len : 0);
    g_bytes_unref(png);
    return out;
}

bool readFile(const std::string& path, std::string* out) {
    gchar* text = nullptr;
    gsize len = 0;
    if (!g_file_get_contents(path.c_str(), &text, &len, nullptr)) return false;
    out->assign(text, len);
    g_free(text);
    return true;
}

}  // namespace

// A walk of the folder on a GLib worker thread; touches nothing but itself.
struct ConversationContext::Listing {
    std::string root;
    std::atomic<bool> cancel{false};
    std::vector<std::string> files;
};

ConversationContext::ConversationContext(ConversationSession* session, Host host)
    : session_(session), host_(std::move(host)) {
    build();
    std::weak_ptr<bool> alive = alive_;
    session_->setLook([this, alive](std::vector<Acp::Attachment>& chips) {
        if (alive.expired()) return;
        for (Acp::Attachment& a : chips) look(a);
    });
}

ConversationContext::~ConversationContext() {
    *alive_ = false;
    if (listing_) listing_->cancel = true;
    if (selectLater_) g_source_remove(selectLater_);
    if (lookLater_) g_source_remove(lookLater_);
    session_->setLook(nullptr);
    g_object_unref(chipsArea_);
    g_object_unref(listArea_);
}

void ConversationContext::build() {
    // The chips, wrapping, scrolled past a few lines; the line that says
    // what was not taken as it may be expected under them.
    chipsArea_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
    g_object_ref_sink(chipsArea_);
    gtk_widget_add_css_class(chipsArea_, "minicode-conversation-chips");
    chipsFlow_ = gtk_flow_box_new();
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(chipsFlow_), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(chipsFlow_), FALSE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(chipsFlow_), 40);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(chipsFlow_), 4);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(chipsFlow_), 4);
    gtk_widget_set_can_focus(chipsFlow_, FALSE);
    chipsScroll_ = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(chipsScroll_), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(chipsScroll_), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(chipsScroll_), 96);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(chipsScroll_), chipsFlow_);
    message_ = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(message_), 0);
    gtk_label_set_wrap(GTK_LABEL(message_), TRUE);
    gtk_label_set_wrap_mode(GTK_LABEL(message_), PANGO_WRAP_WORD_CHAR);
    gtk_widget_add_css_class(message_, "minicode-conversation-warn");
    gtk_widget_set_visible(message_, FALSE);
    gtk_box_append(GTK_BOX(chipsArea_), chipsScroll_);
    gtk_box_append(GTK_BOX(chipsArea_), message_);
    gtk_widget_set_visible(chipsArea_, FALSE);

    // The list: @'s files, /'s commands.
    listArea_ = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    g_object_ref_sink(listArea_);
    gtk_widget_add_css_class(listArea_, "minicode-conversation-list");
    list_ = gtk_list_box_new();
    gtk_list_box_set_selection_mode(GTK_LIST_BOX(list_), GTK_SELECTION_SINGLE);
    gtk_list_box_set_activate_on_single_click(GTK_LIST_BOX(list_), TRUE);
    gtk_widget_set_can_focus(list_, FALSE);
    g_signal_connect(list_, "row-activated", G_CALLBACK(+[](GtkListBox*, GtkListBoxRow* row, gpointer p) {
        static_cast<ConversationContext*>(p)->pick(gtk_list_box_row_get_index(row));
    }), this);
    listScroll_ = gtk_scrolled_window_new();
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(listScroll_), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_propagate_natural_height(GTK_SCROLLED_WINDOW(listScroll_), TRUE);
    gtk_scrolled_window_set_max_content_height(GTK_SCROLLED_WINDOW(listScroll_), 220);
    gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(listScroll_), list_);
    listMessage_ = gtk_label_new("");
    gtk_label_set_xalign(GTK_LABEL(listMessage_), 0);
    gtk_widget_add_css_class(listMessage_, "minicode-conversation-dim");
    gtk_widget_set_margin_start(listMessage_, 8);
    gtk_widget_set_margin_top(listMessage_, 4);
    gtk_widget_set_margin_bottom(listMessage_, 4);
    gtk_box_append(GTK_BOX(listArea_), listScroll_);
    gtk_box_append(GTK_BOX(listArea_), listMessage_);
    gtk_widget_set_visible(listArea_, FALSE);
}

void ConversationContext::setComposer(GtkWidget* composer) { composer_ = composer; }

std::string ConversationContext::agentName() const {
    const std::string& name = session_->model().agent().name;
    return name.empty() ? "Antigravity" : name;
}

// ------------------------------------------------------------ the chips

void ConversationContext::show() {
    const Acp::Pane& m = session_->model();
    std::vector<uint64_t> ids;
    std::vector<std::string> words, tips;
    std::vector<Acp::Chip> chips;
    for (const Acp::Attachment& a : draft_.chips()) {
        chips.push_back(Acp::chipOf(a, m.folder(), agentName(), m.capabilities()));
        ids.push_back(chips.back().id);
        words.push_back(chips.back().spoken());
        tips.push_back(chips.back().tip);
    }
    const bool messaged = gtk_label_get_text(GTK_LABEL(message_))[0] != '\0';
    if (ids == chipIds_ && words == words_ && tips == tips_) {
        gtk_widget_set_visible(chipsArea_, !ids.empty() || messaged);
        return;
    }
    chipIds_ = ids;
    words_ = words;
    tips_ = tips;
    removes_.clear();
    opens_.clear();
    while (GtkWidget* c = gtk_widget_get_first_child(chipsFlow_)) gtk_flow_box_remove(GTK_FLOW_BOX(chipsFlow_), c);
    for (const Acp::Chip& c : chips) {
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 0);
        gtk_widget_add_css_class(box, "minicode-conversation-chip");
        if (c.problem) gtk_widget_add_css_class(box, "minicode-conversation-chip-problem");
        const char* icon = c.kind == Acp::Attachment::Kind::Image    ? "image-x-generic-symbolic"
                           : c.kind == Acp::Attachment::Kind::Folder ? "folder-symbolic"
                                                                     : "text-x-generic-symbolic";
        GtkWidget* words = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 4);
        gtk_box_append(GTK_BOX(words), gtk_image_new_from_icon_name(icon));
        std::string markup = escaped(c.label);
        if (!c.note.empty()) markup += " <span alpha=\"65%\">(" + escaped(c.note) + ")</span>";
        GtkWidget* text = gtk_label_new(nullptr);
        gtk_label_set_markup(GTK_LABEL(text), markup.c_str());
        gtk_label_set_ellipsize(GTK_LABEL(text), PANGO_ELLIPSIZE_MIDDLE);
        gtk_label_set_max_width_chars(GTK_LABEL(text), 36);
        gtk_box_append(GTK_BOX(words), text);
        GtkWidget* open = gtk_button_new();
        gtk_button_set_child(GTK_BUTTON(open), words);
        gtk_widget_add_css_class(open, "flat");
        gtk_widget_set_focusable(open, FALSE);
        gtk_widget_set_tooltip_text(open, c.tip.c_str());
        g_object_set_data_full(G_OBJECT(open), "conv-chip", new uint64_t(c.id),
                               [](gpointer p) { delete static_cast<uint64_t*>(p); });
        g_signal_connect(open, "clicked", G_CALLBACK(+[](GtkButton* b, gpointer p) {
            static_cast<ConversationContext*>(p)->openChip(
                *static_cast<uint64_t*>(g_object_get_data(G_OBJECT(b), "conv-chip")));
        }), this);
        GtkWidget* off = gtk_button_new_with_label("×");
        gtk_widget_add_css_class(off, "flat");
        gtk_widget_set_focusable(off, FALSE);
        gtk_widget_set_tooltip_text(off, "Remove");
        gtk_accessible_update_property(GTK_ACCESSIBLE(off), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                       ("Remove " + c.label).c_str(), -1);
        g_object_set_data_full(G_OBJECT(off), "conv-chip", new uint64_t(c.id),
                               [](gpointer p) { delete static_cast<uint64_t*>(p); });
        g_signal_connect(off, "clicked", G_CALLBACK(+[](GtkButton* b, gpointer p) {
            static_cast<ConversationContext*>(p)->removeChip(
                *static_cast<uint64_t*>(g_object_get_data(G_OBJECT(b), "conv-chip")));
        }), this);
        gtk_box_append(GTK_BOX(box), open);
        gtk_box_append(GTK_BOX(box), off);
        gtk_flow_box_append(GTK_FLOW_BOX(chipsFlow_), box);
        if (GtkWidget* child = gtk_widget_get_parent(box)) gtk_widget_set_focusable(child, FALSE);
        removes_.push_back(off);
        opens_.push_back(open);
    }
    gtk_widget_set_visible(chipsArea_, !ids.empty() || messaged);
    if (host_.relayout) host_.relayout();
}

void ConversationContext::setMessage(const std::string& m) {
    if (m == gtk_label_get_text(GTK_LABEL(message_))) return;
    gtk_label_set_text(GTK_LABEL(message_), m.c_str());
    gtk_widget_set_visible(message_, !m.empty());
    gtk_widget_set_visible(chipsArea_, !chipIds_.empty() || !m.empty());
}

void ConversationContext::look(Acp::Attachment& a) {
    if (host_.textOf && a.kind == Acp::Attachment::Kind::File) Acp::look(a, host_.textOf(a));
}

void ConversationContext::lookAtAll() {
    for (Acp::Attachment& a : draft_.added()) look(a);
    Acp::Attachment& s = draft_.selected();
    if (s.path.empty()) return;
    s.basis.reset();   // the editor moves its selection's lines, not a comparison
    look(s);
}

void ConversationContext::refresh() {
    if (host_.selection) draft_.select(host_.selection());
    lookAtAll();
    show();
}

gboolean ConversationContext::onSelectLater(gpointer p) {
    auto* self = static_cast<ConversationContext*>(p);
    self->selectLater_ = 0;
    if (self->host_.selection && self->draft_.select(self->host_.selection())) {
        // A new selection's chip says its unsaved state at once.
        Acp::Attachment& s = self->draft_.selected();
        if (!s.path.empty()) {
            s.basis.reset();
            self->look(s);
        }
        self->show();
    }
    return G_SOURCE_REMOVE;
}

gboolean ConversationContext::onLookLater(gpointer p) {
    auto* self = static_cast<ConversationContext*>(p);
    self->lookLater_ = 0;
    if (self->draft_.chips().empty()) return G_SOURCE_REMOVE;
    self->lookAtAll();
    self->show();
    return G_SOURCE_REMOVE;
}

void ConversationContext::editorChanged() {
    if (!selectLater_) selectLater_ = g_idle_add(onSelectLater, this);
    // Once typing pauses: it compares whole texts.
    if (lookLater_) g_source_remove(lookLater_);
    lookLater_ = g_timeout_add(kLookAfterMs, onLookLater, this);
}

void ConversationContext::sessionChanged() {
    show();
    // Commands said while "/" is being typed.
    const size_t commands = session_->model().commands().size();
    if (commands == commandsShown_) return;
    commandsShown_ = commands;
    if (!composer_) return;
    GtkRoot* root = gtk_widget_get_root(composer_);
    if (!root || gtk_root_get_focus(root) != composer_) return;
    GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(composer_));
    GtkTextIter a, z;
    gtk_text_buffer_get_bounds(b, &a, &z);
    if (gtk_text_iter_get_char(&a) == '/') composerChanged(true);
}

void ConversationContext::addFile(const std::string& path, int first, int last) {
    Acp::Attachment a;
    a.path = path;
    a.first = first;
    a.last = last;
    look(a);
    draft_.add(std::move(a));
    if (host_.selection) draft_.select(host_.selection());
    setMessage("");
    show();
}

void ConversationContext::removeChip(uint64_t id) {
    draft_.remove(id);
    setMessage("");
    show();
}

void ConversationContext::openChip(uint64_t id) {
    for (const Acp::Attachment& a : draft_.chips()) {
        if (a.id != id) continue;
        const Acp::Chip c = Acp::chipOf(a, session_->model().folder(), agentName(), nullptr);
        if (c.target.kind != Acp::LinkTarget::Kind::None && host_.openLink) host_.openLink(c.target);
        return;
    }
}

bool ConversationContext::submit(const std::string& text) {
    refresh();
    if (!session_->submit(text, draft_.chips())) return false;
    draft_.sent();
    setMessage("");
    closeList();
    show();
    return true;
}

// ------------------------------------------------------------ pastes and drops

// Why it was not taken as a picture, "" when it was.
std::string ConversationContext::addPicture(const std::string& bytes, const std::string& name,
                                            const std::string& path) {
    if (bytes.empty()) return name + " could not be read.";
    const std::string why =
        Acp::imageRefused(name, bytes.size(), draft_.imageBytes(), agentName(), session_->model().capabilities());
    if (!why.empty()) return why;
    Acp::Attachment a;
    a.kind = Acp::Attachment::Kind::Image;
    a.path = path;
    a.name = name;
    a.data = bytes;
    a.mimeType = Acp::imageType(a.data);
    if (a.mimeType.empty()) return name + " is not an image.";
    draft_.add(std::move(a));
    return "";
}

// A dropped or pasted file: a picture goes as one when it can, else as a
// file. A sentence when it is not what the user may expect.
std::string ConversationContext::addPath(const std::string& path) {
    const std::string name = baseName(path);
    struct stat st {};
    const bool there = stat(path.c_str(), &st) == 0;
    Acp::Attachment a;
    a.path = path;
    if (there && S_ISDIR(st.st_mode)) {
        a.kind = Acp::Attachment::Kind::Folder;
        draft_.add(std::move(a));
        return "";
    }
    if (!there || !S_ISREG(st.st_mode)) return name + (there ? " is not a file." : " is not there.");
    // Told by its first bytes, and by its name for the kinds made PNG.
    std::string start;
    if (FILE* f = fopen(path.c_str(), "rb")) {
        char buf[16];
        const size_t n = fread(buf, 1, sizeof buf, f);
        fclose(f);
        start.assign(buf, n);
    }
    const bool sent = !Acp::imageType(start).empty();
    const size_t dot = name.find_last_of('.');
    const std::string ext = dot == std::string::npos ? "" : lower(name.substr(dot + 1));
    const bool made = !sent && (ext == "heic" || ext == "heif" || ext == "tif" || ext == "tiff" || ext == "bmp");
    std::string why;
    if (sent || made) {
        // Its size first: nothing larger is read.
        const std::string refused = Acp::imageRefused(name, sent ? (size_t)st.st_size : 0, draft_.imageBytes(),
                                                      agentName(), session_->model().capabilities());
        if (!refused.empty()) {
            why = refused;
        } else {
            std::string bytes;
            readFile(path, &bytes);
            why = addPicture(made ? pngOf(bytes) : bytes, name, path);
        }
        if (why.empty()) return "";
        why += " " + name + " is attached as a file.";
    }
    look(a);
    draft_.add(std::move(a));
    return why;
}

void ConversationContext::takePaths(const std::vector<std::string>& paths) {
    std::string said;
    for (const std::string& p : paths) {
        const std::string why = addPath(p);
        if (!why.empty()) said += (said.empty() ? "" : " ") + why;
    }
    show();
    setMessage(said);
    if (host_.relayout) host_.relayout();
}

void ConversationContext::takePicture(const std::string& bytes, const std::string& name) {
    const std::string why = addPicture(bytes, name, "");
    show();
    setMessage(why);
    if (host_.relayout) host_.relayout();
}

bool ConversationContext::paste(GdkClipboard* clipboard) {
    if (!clipboard) return false;
    GdkContentFormats* formats =
        gdk_content_formats_union_deserialize_gtypes(gdk_content_formats_ref(gdk_clipboard_get_formats(clipboard)));
    const bool files = gdk_content_formats_contain_gtype(formats, GDK_TYPE_FILE_LIST);
    const bool text = gdk_content_formats_contain_gtype(formats, G_TYPE_STRING);
    const bool picture = gdk_content_formats_contain_gtype(formats, GDK_TYPE_TEXTURE);
    gdk_content_formats_unref(formats);
    struct Back {
        std::weak_ptr<bool> alive;
        ConversationContext* self;
    };
    if (files) {
        gdk_clipboard_read_value_async(clipboard, GDK_TYPE_FILE_LIST, G_PRIORITY_DEFAULT, nullptr,
            +[](GObject* src, GAsyncResult* res, gpointer data) {
                std::unique_ptr<Back> back(static_cast<Back*>(data));
                const GValue* v = gdk_clipboard_read_value_finish(GDK_CLIPBOARD(src), res, nullptr);
                if (back->alive.expired() || !v) return;
                std::vector<std::string> paths;
                for (GSList* l = static_cast<GSList*>(g_value_get_boxed(v)); l; l = l->next)
                    if (char* p = g_file_get_path(G_FILE(l->data))) {
                        paths.push_back(p);
                        g_free(p);
                    }
                if (!paths.empty()) back->self->takePaths(paths);
            },
            new Back{alive_, this});
        return true;
    }
    // Text with a picture beside it is text.
    if (text || !picture) return false;
    gdk_clipboard_read_texture_async(clipboard, nullptr,
        +[](GObject* src, GAsyncResult* res, gpointer data) {
            std::unique_ptr<Back> back(static_cast<Back*>(data));
            GdkTexture* t = gdk_clipboard_read_texture_finish(GDK_CLIPBOARD(src), res, nullptr);
            if (back->alive.expired()) {
                if (t) g_object_unref(t);
                return;
            }
            std::string png;
            if (t) {
                GBytes* b = gdk_texture_save_to_png_bytes(t);
                gsize len = 0;
                const char* d = static_cast<const char*>(g_bytes_get_data(b, &len));
                png.assign(d ? d : "", d ? len : 0);
                g_bytes_unref(b);
                g_object_unref(t);
            }
            back->self->takePicture(png, "Pasted image");
        },
        new Back{alive_, this});
    return true;
}

// ------------------------------------------------------------ the list: @ and /

void ConversationContext::composerChanged(bool typed) {
    if (typed && gtk_label_get_text(GTK_LABEL(message_))[0]) setMessage("");
    if (!composer_) return;
    GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(composer_));
    Acp::Typed t;
    if (!gtk_text_buffer_get_has_selection(b)) {
        GtkTextIter a, z, caret;
        gtk_text_buffer_get_bounds(b, &a, &z);
        gtk_text_buffer_get_iter_at_mark(b, &caret, gtk_text_buffer_get_insert(b));
        char* all = gtk_text_buffer_get_text(b, &a, &z, FALSE);
        char* before = gtk_text_buffer_get_text(b, &a, &caret, FALSE);
        t = Acp::typedAt(Lsp::toUtf16(all ? all : ""), Lsp::toUtf16(before ? before : "").size());
        g_free(all);
        g_free(before);
    }
    using Kind = Acp::Typed::Kind;
    if (t.kind == Kind::None) {
        dismissed_ = false;
        closeList();
        return;
    }
    if (dismissed_ && dismissedAt_ == t.start) return;
    dismissed_ = false;
    // Opened by typing, never by the caret passing over a word.
    if (!open_ && !typed) return;
    // Nothing to list: "/" and "@" are only text.
    if (t.kind == Kind::Command && session_->model().commands().empty()) {
        closeList();
        return;
    }
    if (t.kind == Kind::File && !files_ && !reading_) {
        const std::string folder = host_.listsFolder ? host_.listsFolder() : "";
        if (folder.empty()) {
            closeList();
            return;
        }
        filesRoot_ = folder;
        recentKeys_.clear();
        const std::string prefix = folder.back() == '/' ? folder : folder + "/";
        if (host_.recentFiles)
            for (const std::string& f : host_.recentFiles())
                if (f.compare(0, prefix.size(), prefix) == 0) recentKeys_.push_back(Lsp::toUtf16(f.substr(prefix.size())));
        readFiles();
    }
    if (!typed && open_ && t.kind == typed_.kind && t.start == typed_.start && t.query == typed_.query) return;
    typed_ = t;
    open_ = true;
    fillList();
}

void ConversationContext::readFiles() {
    reading_ = true;
    if (listing_) listing_->cancel = true;
    listing_ = std::make_shared<Listing>();
    listing_->root = filesRoot_;
    struct Job {
        std::shared_ptr<Listing> listing;
        std::weak_ptr<bool> alive;
        ConversationContext* self;
    };
    GTask* task = g_task_new(nullptr, nullptr, +[](GObject*, GAsyncResult* res, gpointer) {
        Job* job = static_cast<Job*>(g_task_get_task_data(G_TASK(res)));
        if (job->alive.expired() || job->listing->cancel) return;
        if (job->self->listing_ != job->listing) return;
        job->self->filesRead(std::move(job->listing->files));
    }, nullptr);
    g_task_set_task_data(task, new Job{listing_, alive_, this}, [](gpointer p) { delete static_cast<Job*>(p); });
    g_task_run_in_thread(task, +[](GTask* t, gpointer, gpointer data, GCancellable*) {
        Job* job = static_cast<Job*>(data);
        job->listing->files =
            CommandPalette::listFiles(job->listing->root, kMostFiles, &job->listing->cancel, nullptr, true);
        g_task_return_boolean(t, TRUE);
    });
    g_object_unref(task);
}

void ConversationContext::filesRead(std::vector<std::string> files) {
    reading_ = false;
    listing_.reset();
    files_ = std::make_shared<std::vector<std::string>>(std::move(files));
    fileKeys_.clear();
    fileKeys_.reserve(files_->size());
    for (const std::string& f : *files_) fileKeys_.push_back(Lsp::toUtf16(f));
    if (open_ && typed_.kind == Acp::Typed::Kind::File) fillList();
}

void ConversationContext::closeList() {
    open_ = false;
    reading_ = false;
    if (listing_) listing_->cancel = true;
    listing_.reset();
    files_.reset();   // the folder is read again the next time
    fileKeys_.clear();
    values_.clear();
    rowTexts_.clear();
    if (!gtk_widget_get_visible(listArea_)) return;
    gtk_widget_set_visible(listArea_, false);
    if (host_.relayout) host_.relayout();
}

void ConversationContext::fillList() {
    const bool first = !gtk_widget_get_visible(listArea_);
    const int was = listSelected();
    const std::string chosen = !first && was > 0 && (size_t)was < values_.size() ? values_[(size_t)was] : "";
    std::vector<std::string> markups;
    std::string message;
    values_.clear();
    rowTexts_.clear();
    if (typed_.kind == Acp::Typed::Kind::File) {
        if (files_) {
            for (const CommandPalette::Match& m : CommandPalette::rankFiles(fileKeys_, typed_.query, recentKeys_)) {
                const std::u16string& path = fileKeys_[m.index];
                const std::string full = (*files_)[m.index];
                const std::string name = baseName(full), dir = dirName(full);
                const size_t before = path.size() - Lsp::toUtf16(name).size();
                std::set<size_t> marks;
                for (size_t at : m.positions)
                    if (at >= before) marks.insert(at - before);
                std::string markup = markupOf(path.substr(before), marks);
                if (!dir.empty()) markup += "   <span size=\"smaller\" alpha=\"62%\">" + escaped(dir) + "</span>";
                markups.push_back(markup);
                rowTexts_.push_back(dir.empty() ? name : name + "   " + dir);
                values_.push_back(full);
                if (values_.size() == kMostRows) break;
            }
        }
        message = files_ ? "No file of the folder matches" : "Reading the folder…";
    } else {
        const std::vector<Acp::Command>& commands = session_->model().commands();
        std::vector<std::u16string> names;
        for (const Acp::Command& c : commands) names.push_back(Lsp::toUtf16(c.name));
        for (const CommandPalette::Match& m : CommandPalette::rankFiles(names, typed_.query, {})) {
            std::set<size_t> marks(m.positions.begin(), m.positions.end());
            const Acp::Command& c = commands[m.index];
            std::string markup = "/" + markupOf(names[m.index], marks);
            if (!c.description.empty())
                markup += "   <span size=\"smaller\" alpha=\"62%\">" + escaped(c.description) + "</span>";
            markups.push_back(markup);
            rowTexts_.push_back("/" + c.name + (c.description.empty() ? "" : "   " + c.description));
            values_.push_back(c.name);
        }
        message = agentName() + " has no such command";
    }
    // A row the user moved to stays selected when the list comes again.
    int select = 0;
    for (size_t i = 0; i < values_.size() && !chosen.empty(); ++i)
        if (values_[i] == chosen) select = (int)i;
    gtk_list_box_remove_all(GTK_LIST_BOX(list_));
    for (const std::string& markup : markups) {
        GtkWidget* l = gtk_label_new(nullptr);
        gtk_label_set_markup(GTK_LABEL(l), markup.c_str());
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
        gtk_widget_set_margin_start(l, 8);
        gtk_widget_set_margin_end(l, 8);
        gtk_widget_set_margin_top(l, 2);
        gtk_widget_set_margin_bottom(l, 2);
        gtk_list_box_append(GTK_LIST_BOX(list_), l);
        if (GtkWidget* row = gtk_widget_get_parent(l)) gtk_widget_set_focusable(row, FALSE);
    }
    gtk_widget_set_visible(listScroll_, !markups.empty());
    gtk_label_set_text(GTK_LABEL(listMessage_), message.c_str());
    gtk_widget_set_visible(listMessage_, markups.empty());
    if (!markups.empty()) gtk_list_box_select_row(GTK_LIST_BOX(list_), gtk_list_box_get_row_at_index(GTK_LIST_BOX(list_), select));
    gtk_widget_set_visible(listArea_, true);
    if (host_.relayout) host_.relayout();
}

void ConversationContext::moveBy(int by) {
    if (values_.empty()) return;
    int at = listSelected() + by;
    at = std::clamp(at, 0, (int)values_.size() - 1);
    GtkListBoxRow* row = gtk_list_box_get_row_at_index(GTK_LIST_BOX(list_), at);
    gtk_list_box_select_row(GTK_LIST_BOX(list_), row);
    // Kept on show in the scroller.
    graphene_point_t origin = GRAPHENE_POINT_INIT(0, 0), p;
    if (row && gtk_widget_compute_point(GTK_WIDGET(row), list_, &origin, &p)) {
        GtkAdjustment* v = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(listScroll_));
        const double h = gtk_widget_get_height(GTK_WIDGET(row));
        const double top = gtk_adjustment_get_value(v), page = gtk_adjustment_get_page_size(v);
        if (p.y < top) gtk_adjustment_set_value(v, p.y);
        else if (p.y + h > top + page) gtk_adjustment_set_value(v, p.y + h - page);
    }
}

void ConversationContext::pick(int row) {
    if (!open_ || row < 0 || (size_t)row >= values_.size() || !composer_) return;
    const std::string value = values_[(size_t)row];
    const Acp::Typed t = typed_;
    std::string put;
    if (t.kind == Acp::Typed::Kind::File) {
        // The name stays in the sentence, so "compare @a with @b" reads.
        const std::string path = filesRoot_ + "/" + value;
        put = baseName(value) + " ";
        closeList();
        addFile(path, 0, 0);
    } else {
        put = "/" + value + " ";
        closeList();
    }
    GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(composer_));
    GtkTextIter a, z;
    gtk_text_buffer_get_bounds(b, &a, &z);
    char* all = gtk_text_buffer_get_text(b, &a, &z, FALSE);
    const std::u16string text = Lsp::toUtf16(all ? all : "");
    g_free(all);
    const size_t end = t.start + t.query.size() + 1;
    if (end <= text.size()) {
        GtkTextIter from, to;
        gtk_text_buffer_get_iter_at_offset(b, &from, charsOf(text, t.start));
        gtk_text_buffer_get_iter_at_offset(b, &to, charsOf(text, end));
        gtk_text_buffer_begin_user_action(b);
        gtk_text_buffer_delete(b, &from, &to);
        gtk_text_buffer_insert(b, &from, put.c_str(), (int)put.size());
        gtk_text_buffer_end_user_action(b);
        gtk_text_buffer_place_cursor(b, &from);
    }
    // What was put in is no word to list for.
    closeList();
    gtk_widget_grab_focus(composer_);
}

void ConversationContext::dismiss() {
    dismissed_ = true;
    dismissedAt_ = typed_.start;
    closeList();
}

bool ConversationContext::takesKey(guint keyval, GdkModifierType mods) {
    if (!open_ || (mods & (GDK_CONTROL_MASK | GDK_ALT_MASK | GDK_SUPER_MASK))) return false;
    switch (keyval) {
    case GDK_KEY_Up: case GDK_KEY_KP_Up: moveBy(-1); return true;
    case GDK_KEY_Down: case GDK_KEY_KP_Down: moveBy(1); return true;
    case GDK_KEY_Page_Up: case GDK_KEY_KP_Page_Up: moveBy(-8); return true;
    case GDK_KEY_Page_Down: case GDK_KEY_KP_Page_Down: moveBy(8); return true;
    case GDK_KEY_Return: case GDK_KEY_KP_Enter: case GDK_KEY_ISO_Enter: case GDK_KEY_Tab:
        if (mods & GDK_SHIFT_MASK) return false;
        if (listSelected() >= 0 && !values_.empty()) pick(listSelected());
        else if (typed_.kind != Acp::Typed::Kind::File || files_) dismiss();   // the next Return sends
        return true;
    case GDK_KEY_Escape: dismiss(); return true;
    default: return false;
    }
}

// ------------------------------------------------------------ for the checks

std::vector<std::string> ConversationContext::chipWords() const { return words_; }
std::vector<std::string> ConversationContext::chipTips() const { return tips_; }
std::vector<GtkWidget*> ConversationContext::removeButtons() const { return removes_; }
std::vector<GtkWidget*> ConversationContext::chipButtons() const { return opens_; }
std::string ConversationContext::message() const { return gtk_label_get_text(GTK_LABEL(message_)); }
std::vector<std::string> ConversationContext::listRows() const { return open_ ? rowTexts_ : std::vector<std::string>(); }
std::string ConversationContext::listMessage() const {
    return gtk_widget_get_visible(listMessage_) && open_ ? gtk_label_get_text(GTK_LABEL(listMessage_)) : "";
}

int ConversationContext::listSelected() const {
    GtkListBoxRow* row = gtk_list_box_get_selected_row(GTK_LIST_BOX(list_));
    return row ? gtk_list_box_row_get_index(row) : -1;
}
