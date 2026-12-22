// ConversationPane.h — the Antigravity Conversation pane (the Mac's
// MCConversationPane and MCConversationTranscript, mac/src/ConversationPane.mm
// and ConversationTranscript.mm): a conversation with the agent beside the
// editor, in the browser's place (WindowLayout.h). It draws what the core
// decides (src/AcpPane.h, AcpRows.h):
//   - a header with the agent's name, the conversation's title, the context
//     meter, Start while the agent is not running, and a menu with New
//     Conversation, Open Past Conversation… and, while it runs, Stop <name>;
//   - a status line (not installed, not signed in, starting, waiting), in
//     the error color when it is a problem;
//   - the transcript: the user's prompts on a tinted ground, the agent's
//     messages as Markdown (the editor's preview tags; links only where
//     Acp::readLink gives something to open), thoughts as one line that
//     opens on a click, tool calls as a line (verb, file or command, an
//     edit's counts, its state) that opens their detail, or for a finished
//     edit opens the change in a comparison, and notices;
//   - the plan while its turn runs;
//   - what goes with the next message above the box, and the list of "@"
//     and "/" (ConversationContext.h); a file, a folder or a picture pasted
//     into the box or dropped anywhere on the pane goes with it too;
//   - the composer: Return sends, Shift+Return or Alt+Return adds a line,
//     Escape clears it, Shift+Tab goes to the next mode; Send is Stop while
//     a turn runs (the turn's, not the agent's). While a permission request
//     waits, its bar (ConversationAsk.h) is in the composer's place. The box
//     taking the keyboard wakes a conversation from before a restart, and
//     typing in it starts the idle clock again (ConversationSession.h);
//   - the mode and the other pickers under the box (ConversationModes.h).
// It is one GtkTextView for the transcript, rows replaced in place when
// their stamp changes, and is drawn at most every 80 ms.
#pragma once

#include <gtk/gtk.h>

#include <cstdint>
#include <functional>
#include <memory>
#include <set>
#include <string>
#include <vector>

#include "AcpPane.h"

class ConversationContext;
class ConversationModes;
class ConversationSession;
namespace Markdown {
struct Page;
}

class ConversationPane {
public:
    struct Host {
        // The editor's tag table, whose Markdown tags the messages use.
        GtkTextTagTable* tags = nullptr;
        // A link in the conversation (a file at its lines, or a web address).
        std::function<void(const Acp::LinkTarget& target)> openLink;
        // A finished edit's change of one file, in a comparison; `key` and
        // `index` name it, so the same one opens its tab again.
        std::function<void(const Acp::Diff& change, uint64_t key, size_t index)> openChange;
        // The menu's New Conversation and Open Past Conversation… (the
        // window asks first when something would be lost).
        std::function<void()> newConversation;
        std::function<void()> openPast;
        // What goes with a message: ConversationContext::Host's.
        std::function<Acp::Draft::Selection()> selection;
        std::function<Acp::FileText(const Acp::Attachment&)> textOf;
        std::function<std::string()> listsFolder;
        std::function<std::vector<std::string>()> recentFiles;
    };

    ConversationPane(ConversationSession* session, Host host);
    ~ConversationPane();
    ConversationPane(const ConversationPane&) = delete;
    ConversationPane& operator=(const ConversationPane&) = delete;

    GtkWidget* widget() const { return root_; }

    // The request's bar (ConversationAsk::bar), in the composer's place
    // while `asking`.
    void setAskBar(GtkWidget* bar);
    void setAsking(bool asking);
    bool asking() const { return asking_; }

    // The session changed: drawn soon (at most every 80 ms).
    void sessionChanged();
    // Drawn now.
    void redraw();
    // The keyboard to the composer (the request's bar while one waits).
    void focusComposer();
    bool hasKeyboard() const;
    // The theme's darkness, for the transcript's colors.
    void setDark(bool dark);
    // A message not sent: words in the box, or chips the user added.
    bool hasDraft() const;
    ConversationContext* context() const { return context_.get(); }
    ConversationModes* modes() const { return modes_.get(); }

    // For the checks.
    GtkWidget* composer() const { return composer_; }
    GtkWidget* sendButton() const { return send_; }
    GtkWidget* startButton() const { return start_; }
    GtkWidget* stopAgentButton() const { return stopAgent_; }
    GtkWidget* newConversationButton() const { return newChat_; }
    GtkWidget* pastButton() const { return past_; }
    GtkWidget* menuButton() const { return menu_; }
    GtkWidget* statusLabel() const { return status_; }
    GtkWidget* titleLabel() const { return title_; }
    GtkWidget* planLabel() const { return plan_; }
    GtkWidget* meterLabel() const { return meterText_; }
    GtkWidget* transcript() const { return view_; }
    std::string transcriptText() const;
    size_t rowCount() const { return rows_.size(); }
    // Row `i`'s text, and the text of each of its links.
    std::string rowText(size_t i) const;
    std::vector<std::string> rowLinks(size_t i) const;
    // As a click on link `link` of row `row`; false when there is none.
    bool clickLink(size_t row, size_t link);
    int redraws() const { return redraws_; }

private:
    enum class Click { Open, Toggle, Change, Whole };
    struct Link {
        int start = 0, end = 0;   // in the row, characters
        Click click = Click::Open;
        uint64_t key = 0;
        size_t index = 0;
        Acp::LinkTarget target;
    };
    struct Shown {
        uint64_t key = 0, stamp = 0;
        bool first = false, open = false, whole = false;
        int length = 0;
        std::vector<Link> links;
        std::vector<std::shared_ptr<Markdown::Page>> pages;   // its Markdown, its widgets' hooks
    };
    // Builds one row into the buffer at a place.
    struct Builder;

    void build();
    void ensureTags();
    void update();
    void matchRows(const std::vector<Acp::PaneItem>& items);
    Shown put(const Acp::PaneItem& item, int at);
    void erase(int at, int length);
    void promptRow(Builder& b, const Acp::PaneRow& row);
    void noticeRow(Builder& b, const Acp::PaneRow& row);
    void thoughtHead(Builder& b, const Acp::PaneRow& row, uint64_t key, bool open);
    void toolRow(Builder& b, const Acp::PaneRow& row, uint64_t key, bool open, bool whole);
    void markdown(Builder& b, const std::string& text, bool dim);
    void act(const Link& link);
    bool atEnd() const;
    void scrollToEnd();
    const Link* linkAt(int offset, size_t* row = nullptr) const;
    void send();
    void drawHeader();
    bool composerKey(guint keyval, GdkModifierType mods);
    static gboolean onDrawTimer(gpointer self);

    ConversationSession* session_;
    Host host_;
    bool dark_ = true;
    bool asking_ = false;
    GtkWidget* root_ = nullptr;
    GtkWidget *name_ = nullptr, *title_ = nullptr, *meter_ = nullptr, *meterBar_ = nullptr,
              *meterText_ = nullptr, *start_ = nullptr, *menu_ = nullptr, *stopAgent_ = nullptr,
              *newChat_ = nullptr, *past_ = nullptr, *stopSeparator_ = nullptr;
    GtkWidget* status_ = nullptr;
    GtkWidget *scroll_ = nullptr, *view_ = nullptr;
    GtkTextBuffer* buffer_ = nullptr;
    GtkWidget* plan_ = nullptr;
    GtkWidget *composerRow_ = nullptr, *composerScroll_ = nullptr, *composer_ = nullptr,
              *placeholder_ = nullptr, *send_ = nullptr;
    GtkWidget* askSlot_ = nullptr;
    GtkWidget* askBar_ = nullptr;
    std::unique_ptr<ConversationContext> context_;
    std::unique_ptr<ConversationModes> modes_;

    std::vector<Shown> rows_;
    std::set<uint64_t> open_, whole_;
    bool drawn_ = false;
    uint64_t drawnVersion_ = 0;
    guint drawTimer_ = 0;
    gint64 lastDraw_ = 0;
    int redraws_ = 0;
    bool pointer_ = false;   // the pointer cursor is on, over a link
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};
