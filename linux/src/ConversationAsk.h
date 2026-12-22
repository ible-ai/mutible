// ConversationAsk.h — a permission request of the Antigravity Conversation
// pane's agent, shown and answered (the Mac's MCConversationAsk and
// MCConversationAskBar, mac/src/ConversationAsk.mm). The core decides the
// words and the buttons (src/AcpAsk.h); this shows them in a bar in the
// composer's place, opens an edit's whole-file comparison in a tab
// (CompareView's ask mode), and answers the request on show, in order, with
// its own number, so a press meant for one that was answered or withdrawn
// since does nothing.
//
// What keeps an answer the user's own:
//   - Presses count only 0.4 s after what is on show changed (`settleTime`):
//     a press already on its way (a double click, a held key) is not taken
//     for an answer to the next request.
//   - The second click of a double click answers nothing; a held key's
//     repeats are dropped by the window (main.cpp).
//   - Allow for an edit needs its comparison ready, and the file as it was
//     shown: changed since (on disk, or in a tab of any window), nothing is
//     answered and the bar says so; a file with unsaved changes is saved
//     first (Save and Allow), and when it is not saved nothing is allowed.
//   - With a reason typed, Return denies with it, and the Allow key does
//     nothing but say so.
// Escape never answers.
#pragma once

#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "AcpAsk.h"

class ConversationSession;
struct CompareAsk;
struct CompareSpec;

class ConversationAsk {
public:
    // What the window does for it (main.cpp).
    struct Host {
        // The text of `path` in a tab of any window that has unsaved
        // changes to it: true and the text, else false.
        std::function<bool(const std::string& path, std::string* text)> unsavedText;
        // Every window's tab of `path` with unsaved changes saved; false when
        // one was not.
        std::function<bool(const std::string& path)> save;
        // A tab for the comparison (CompareSpec::ask is set); its own tab
        // shown again when it has one.
        std::function<void(const CompareSpec& spec)> showComparison;
        std::function<bool(const CompareAsk* ask)> revealComparison;
        // Its tab closed, in either group, the keyboard to the pane if it
        // had it.
        std::function<void(const CompareAsk* ask)> closeComparison;
        // The bar shows or goes.
        std::function<void(bool shown)> barShown;
        // A key's words for a button, "Ctrl+Enter", by command id.
        std::function<std::string(const char* commandId)> keyLabel;
        std::function<void()> bell;
    };

    ConversationAsk(ConversationSession* session, Host host);
    ~ConversationAsk();
    ConversationAsk(const ConversationAsk&) = delete;
    ConversationAsk& operator=(const ConversationAsk&) = delete;

    GtkWidget* bar() const { return bar_; }

    // After every change to the session: a new request on show, or none.
    void sessionChanged();
    // A file may have been saved or changed: an edit on show is looked at
    // again.
    void filesMayHaveChanged();
    // The keys: Allow (with a reason typed only says so) and Deny.
    void allow();
    void deny();
    // The window is closing.
    void close();

    bool showing() const { return showing_ != 0; }
    bool ready() const;
    bool settled() const { return settled_; }
    bool hasReason() const;
    // The bar takes the keyboard (the pane's focus while it asks).
    void focus();
    // The comparison on show for this request, or null.
    const CompareAsk* comparison() const { return cmp_.get(); }

    double settleTime = 0.4;

    // For the checks.
    GtkWidget* reasonEntry() const { return reason_; }
    GtkWidget* headlineLabel() const { return headline_; }
    GtkWidget* noteLabel() const { return note_; }
    GtkWidget* codeView() const { return code_; }
    GtkWidget* stopButton() const { return stop_; }
    GtkWidget* changeButton() const { return change_; }
    const std::vector<GtkWidget*>& optionButtons() const { return options_; }
    void press(const std::string& optionId);
    std::string titleOf(const Acp::AskButton& b) const;

private:
    void build();
    void settle();
    void enable();
    void draw();
    void drawCode(const std::string& code, bool isEdit);
    void titleButtons();
    void titleComparison();
    void setNote(const std::string& note);
    void readAgain();
    void took(const Acp::EditPlan& plan, bool placed, const std::string& leftLabel,
              const std::string& rightLabel, const std::string& title);
    bool stillAsShown();
    bool shownIsNow();
    std::vector<std::string> unsavedFiles() const;
    std::string namesOf(const std::vector<std::string>& paths) const;
    void answerAllowing(bool allows);
    bool isEdit() const { return ask_.kind == Acp::Ask::Kind::Edit; }
    Acp::FileNow readFile(const std::string& path) const;
    void closeComparison();

    ConversationSession* session_;
    Host host_;
    Acp::Ask ask_;
    std::unique_ptr<Acp::EditPlan> plan_;
    std::vector<std::string> unsaved_;
    std::shared_ptr<CompareAsk> cmp_;
    std::string cmpPath_;
    uint64_t showing_ = 0;
    unsigned reads_ = 0, settles_ = 0;
    bool settled_ = false, closed_ = false;
    int barPresses_ = 0;   // the latest press on the bar: 2 for a double click's second
    guint heldKey_ = 0;    // a key pressed on the bar and not released yet
    guint32 heldTime_ = 0;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);

    GtkWidget* bar_ = nullptr;
    GtkWidget *headline_ = nullptr, *more_ = nullptr, *detail_ = nullptr, *warning_ = nullptr,
              *note_ = nullptr, *rest_ = nullptr;
    GtkWidget *codeScroll_ = nullptr, *code_ = nullptr;
    GtkWidget* reason_ = nullptr;
    GtkWidget* buttons_ = nullptr;
    GtkWidget *change_ = nullptr, *stop_ = nullptr;
    std::vector<GtkWidget*> options_;
    std::vector<Acp::AskButton> buttonsShown_;
    std::string codeText_;
    bool codeIsEdit_ = false;
    bool canAllow_ = false, canDeny_ = false;
};
