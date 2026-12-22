// ConversationModes.cpp — see ConversationModes.h.
#include "ConversationModes.h"

namespace {

// "Mode: Default → Plan"; the model by its value alone.
std::string titleOf(const Acp::Picker& p) {
    std::string value = p.currentName;
    if (!p.wantedName.empty()) value += " → " + p.wantedName;
    return p.category == "model" ? value : p.name + ": " + value;
}

std::string tipOf(const Acp::Picker& p) {
    if (!p.isMode) return p.name;
    const Acp::Choice* on = p.choice(p.current);
    std::string s = p.name + ": " + p.currentName;
    if (on && !on->description.empty()) s += ". " + on->description;
    if (p.seenUnasked) s += "\nIt edited a file without asking you here, though it says it asks.";
    if (p.foreseen) s += "\n" + p.foreseenWhy + ".";
    if (!p.seenUnasked && !p.foreseen && p.standsOut)
        s += "\nIt may edit files or run commands without asking you.";
    s += "\nShift+Tab in the box goes to the next one.";
    return s;
}

std::string escaped(const std::string& s) {
    char* e = g_markup_escape_text(s.c_str(), -1);
    std::string out = e ? e : "";
    g_free(e);
    return out;
}

bool foreseenOne(const Acp::Picker& p, const std::string& id) {
    for (const std::string& f : p.foreseenUnasked)
        if (f == id) return true;
    return false;
}

}  // namespace

ConversationModes::ConversationModes() {
    root_ = gtk_flow_box_new();
    g_object_ref_sink(root_);
    gtk_widget_add_css_class(root_, "minicode-conversation-modes");
    gtk_flow_box_set_selection_mode(GTK_FLOW_BOX(root_), GTK_SELECTION_NONE);
    gtk_flow_box_set_homogeneous(GTK_FLOW_BOX(root_), FALSE);
    gtk_flow_box_set_max_children_per_line(GTK_FLOW_BOX(root_), 12);
    gtk_flow_box_set_column_spacing(GTK_FLOW_BOX(root_), 6);
    gtk_flow_box_set_row_spacing(GTK_FLOW_BOX(root_), 0);
    gtk_widget_set_can_focus(root_, FALSE);
    gtk_widget_set_visible(root_, FALSE);
}

ConversationModes::~ConversationModes() { g_object_unref(root_); }

void ConversationModes::show(const std::vector<Acp::Picker>& pickers) {
    pickers_ = pickers;
    while (buttons_.size() > pickers_.size()) {
        GtkWidget* b = buttons_.back();
        gtk_flow_box_remove(GTK_FLOW_BOX(root_), gtk_widget_get_parent(b));
        buttons_.pop_back();
        labels_.pop_back();
    }
    while (buttons_.size() < pickers_.size()) {
        GtkWidget* b = gtk_menu_button_new();
        gtk_widget_add_css_class(b, "flat");
        gtk_widget_add_css_class(b, "minicode-conversation-picker");
        GtkWidget* l = gtk_label_new("");
        gtk_label_set_ellipsize(GTK_LABEL(l), PANGO_ELLIPSIZE_END);
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_menu_button_set_child(GTK_MENU_BUTTON(b), l);
        GtkWidget* pop = gtk_popover_new();
        gtk_widget_add_css_class(pop, "minicode-conversation-picker-menu");
        GtkWidget* box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
        gtk_popover_set_child(GTK_POPOVER(pop), box);
        g_object_set_data(G_OBJECT(pop), "conv-picker", GSIZE_TO_POINTER(buttons_.size()));
        g_signal_connect(pop, "show", G_CALLBACK(onMenuShown), this);
        gtk_menu_button_set_popover(GTK_MENU_BUTTON(b), pop);
        gtk_flow_box_append(GTK_FLOW_BOX(root_), b);
        // The flow box's own child takes no keyboard: the box keeps it.
        if (GtkWidget* child = gtk_widget_get_parent(b)) gtk_widget_set_focusable(child, FALSE);
        buttons_.push_back(b);
        labels_.push_back(l);
    }
    for (size_t i = 0; i < pickers_.size(); i++) {
        const Acp::Picker& p = pickers_[i];
        const std::string text = (p.standsOut ? "⚠ " : "") + titleOf(p) + " ▾";
        if (text != gtk_label_get_text(GTK_LABEL(labels_[i]))) gtk_label_set_text(GTK_LABEL(labels_[i]), text.c_str());
        if (p.standsOut) gtk_widget_add_css_class(buttons_[i], "minicode-conversation-standout");
        else gtk_widget_remove_css_class(buttons_[i], "minicode-conversation-standout");
        gtk_widget_set_tooltip_text(buttons_[i], tipOf(p).c_str());
        gtk_accessible_update_property(GTK_ACCESSIBLE(buttons_[i]), GTK_ACCESSIBLE_PROPERTY_LABEL,
                                       titleOf(p).c_str(), -1);
    }
    gtk_widget_set_visible(root_, !pickers_.empty());
}

std::string ConversationModes::title(size_t i) const { return i < pickers_.size() ? titleOf(pickers_[i]) : ""; }

std::string ConversationModes::tip(size_t i) const { return i < pickers_.size() ? tipOf(pickers_[i]) : ""; }

std::vector<std::string> ConversationModes::menuRows(size_t i) const {
    std::vector<std::string> out;
    if (i >= pickers_.size()) return out;
    const Acp::Picker& p = pickers_[i];
    for (const Acp::Choice& c : p.choices) {
        std::string row = c.name;
        if (c.id == p.current) row += " ✓";
        if (p.isMode && !p.asks(c)) row += " ⚠";
        out.push_back(row);
    }
    return out;
}

std::string ConversationModes::menuTip(size_t i, size_t row) const {
    if (i >= pickers_.size() || row >= pickers_[i].choices.size()) return "";
    const Acp::Picker& p = pickers_[i];
    const Acp::Choice& c = p.choices[row];
    return p.isMode && !p.asks(c) && foreseenOne(p, c.id) ? p.foreseenWhy + "." : "";
}

void ConversationModes::choose(size_t i, size_t row) {
    if (i >= pickers_.size() || row >= pickers_[i].choices.size()) return;
    const std::string picker = pickers_[i].id, value = pickers_[i].choices[row].id;
    if (i < buttons_.size()) gtk_menu_button_popdown(GTK_MENU_BUTTON(buttons_[i]));
    if (onPick) onPick(picker, value);
}

// The agent's choices, each with what it says of it underneath, made as the
// menu opens, so they are the ones offered now.
void ConversationModes::onMenuShown(GtkWidget* popover, gpointer selfp) {
    auto* self = static_cast<ConversationModes*>(selfp);
    const size_t i = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(popover), "conv-picker"));
    self->fillMenu(i, gtk_popover_get_child(GTK_POPOVER(popover)));
}

void ConversationModes::fillMenu(size_t i, GtkWidget* box) {
    while (GtkWidget* c = gtk_widget_get_first_child(box)) gtk_box_remove(GTK_BOX(box), c);
    if (i >= pickers_.size()) return;
    const Acp::Picker& p = pickers_[i];
    for (size_t row = 0; row < p.choices.size(); row++) {
        const Acp::Choice& c = p.choices[row];
        const bool unasked = p.isMode && !p.asks(c);
        std::string markup = std::string(c.id == p.current ? "✓ " : "    ") + escaped(c.name);
        if (unasked) markup += "  <span foreground=\"#E8A33D\">⚠</span>";
        if (!c.description.empty())
            markup += "\n    <span size=\"smaller\" alpha=\"65%\">" + escaped(c.description) + "</span>";
        GtkWidget* l = gtk_label_new(nullptr);
        gtk_label_set_markup(GTK_LABEL(l), markup.c_str());
        gtk_label_set_xalign(GTK_LABEL(l), 0);
        gtk_label_set_wrap(GTK_LABEL(l), TRUE);
        gtk_label_set_max_width_chars(GTK_LABEL(l), 48);
        GtkWidget* b = gtk_button_new();
        gtk_widget_add_css_class(b, "flat");
        gtk_button_set_child(GTK_BUTTON(b), l);
        const std::string why = menuTip(i, row);
        if (!why.empty()) gtk_widget_set_tooltip_text(b, why.c_str());
        else if (unasked) gtk_widget_set_tooltip_text(b, "Does not always ask");
        g_object_set_data(G_OBJECT(b), "conv-row", GSIZE_TO_POINTER(row));
        g_object_set_data(G_OBJECT(b), "conv-picker", GSIZE_TO_POINTER(i));
        g_signal_connect(b, "clicked", G_CALLBACK(+[](GtkButton* button, gpointer selfp) {
            auto* self = static_cast<ConversationModes*>(selfp);
            const size_t picker = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(button), "conv-picker"));
            const size_t r = GPOINTER_TO_SIZE(g_object_get_data(G_OBJECT(button), "conv-row"));
            self->choose(picker, r);
        }), this);
        gtk_box_append(GTK_BOX(box), b);
    }
}
