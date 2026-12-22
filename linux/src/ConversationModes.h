// ConversationModes.h — the pickers under the Antigravity Conversation
// pane's box (the Mac's MCConversationModesView, mac/src/ConversationModes.mm):
// the mode first, then whatever else the agent lets a session set (its model,
// its thinking level), each a button that opens the agent's choices with
// what it says of each. They are made from what the agent offers
// (Acp::pickersOf, src/AcpModes.h), never from names written here.
//
// The mode on show is the agent's, never the one asked for: a pick reads
// "Mode: Default → Plan" until the agent has answered. A mode that does not
// always ask first (Acp::Picker::standsOut: one not known to ask, one seen
// editing a file unasked, one the agent's own settings say will) stands out:
// a ⚠ before it, the warning color, and a tooltip that says why; its row in
// the menu has the ⚠ too. Shift+Tab in the box goes to the next mode
// (ConversationPane.h).
//
// The buttons wrap onto another line when the pane is narrow.
#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <string>
#include <vector>

#include "AcpModes.h"

class ConversationModes {
public:
    ConversationModes();
    ~ConversationModes();
    ConversationModes(const ConversationModes&) = delete;
    ConversationModes& operator=(const ConversationModes&) = delete;

    GtkWidget* widget() const { return root_; }
    // What the agent offers now; none hides the row.
    void show(const std::vector<Acp::Picker>& pickers);
    // A choice from a picker's menu: the picker's id and the value's.
    std::function<void(const std::string& picker, const std::string& value)> onPick;

    // ---- for the checks
    size_t count() const { return pickers_.size(); }
    GtkWidget* button(size_t i) const { return i < buttons_.size() ? buttons_[i] : nullptr; }
    // "Mode: Default", "Gemini Helium", "Thinking Level: High", as shown
    // without the ⚠ and the arrow.
    std::string title(size_t i) const;
    std::string tip(size_t i) const;
    bool standsOut(size_t i) const { return i < pickers_.size() && pickers_[i].standsOut; }
    // The menu's rows, each "name", with " ✓" for the one on and " ⚠" for a
    // mode that does not always ask.
    std::vector<std::string> menuRows(size_t i) const;
    // A row's own tooltip ("" for none): why a foreseen mode is marked.
    std::string menuTip(size_t i, size_t row) const;
    // As a click on row `row` of picker `i`'s menu.
    void choose(size_t i, size_t row);

private:
    void fillMenu(size_t i, GtkWidget* box);
    static void onMenuShown(GtkWidget* popover, gpointer self);

    GtkWidget* root_ = nullptr;
    std::vector<GtkWidget*> buttons_;   // GtkMenuButton, each with its label child
    std::vector<GtkWidget*> labels_;
    std::vector<Acp::Picker> pickers_;
};
