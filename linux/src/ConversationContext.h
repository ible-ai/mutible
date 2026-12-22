// ConversationContext.h — what goes with the next message in the
// Antigravity Conversation pane (the Mac's MCConversationContext,
// mac/src/ConversationContext.mm, with its chips and its list): the core's
// Acp::Draft (src/AcpContext.h) and the views that show it, above the box.
//
//   - The editor's selection is a chip of its own that follows it, goes
//     with it, and stays off once its × took it off (until another
//     selection); unsaved text goes as a copy of the lines, as the editor
//     has them when the message goes (Acp::look). The window hands the
//     selection and the files' texts in (Host).
//   - The user's own: "@" in the box lists the folder's files as Quick
//     Open does (CommandPalette::listFiles and rankFiles, on a GLib worker
//     thread) and a pick puts the name in the sentence and the file in a
//     chip; Alt+K in the editor (addFile); a file, a folder or a picture
//     pasted into the box or dropped on the pane (take*). A picture goes as
//     one while the agent takes pictures and it is within the Mac's limits
//     (Acp::kImageBytes, kImagesBytes), else the file goes as a file, and
//     the line under the chips says why.
//   - "/" at the start of the box lists the agent's commands, which go as
//     typed.
// The list's keys (Up, Down, Page Up, Page Down, Return and Tab to pick,
// Escape to close it for that word) are ConversationPane's, which asks
// takesKey first. A chip's words open its file at its lines.
#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "AcpContext.h"
#include "AcpPane.h"

class ConversationSession;

class ConversationContext {
public:
    struct Host {
        // The active editor's selection now (Acp::Draft::Selection's rules:
        // no path when nothing on show has one).
        std::function<Acp::Draft::Selection()> selection;
        // A chip's file as the editor has it (unsaved, in any window), or as
        // the disk has it.
        std::function<Acp::FileText(const Acp::Attachment&)> textOf;
        // The folder "@" lists; "" for none (no folder, or one over SSH).
        std::function<std::string()> listsFolder;
        // The window's files lately on show, absolute, most recent first.
        std::function<std::vector<std::string>()> recentFiles;
        // A chip's file at its lines.
        std::function<void(const Acp::LinkTarget&)> openLink;
        // The views changed size: the pane lays out again.
        std::function<void()> relayout;
    };

    ConversationContext(ConversationSession* session, Host host);
    ~ConversationContext();
    ConversationContext(const ConversationContext&) = delete;
    ConversationContext& operator=(const ConversationContext&) = delete;

    // The chips with the line under them, and the list, for the pane to put
    // above its box.
    GtkWidget* chipsWidget() const { return chipsArea_; }
    GtkWidget* listWidget() const { return listArea_; }
    // The box the list follows and picks into.
    void setComposer(GtkWidget* composer);

    // The selection and the files' texts again, now.
    void refresh();
    // The editor's selection or text changed: the selection's chip follows
    // at once, the copies once typing pauses.
    void editorChanged();
    // The session changed: its commands, its agent's capabilities.
    void sessionChanged();
    // A file, or its lines (1-based; 0 for the whole file), as the user's
    // own chip.
    void addFile(const std::string& path, int first, int last);
    // Files and folders pasted or dropped; and a picture's bytes (any type
    // GdkTexture reads), as one named `name` ("Pasted image").
    void takePaths(const std::vector<std::string>& paths);
    void takePicture(const std::string& bytes, const std::string& name);
    // Whether the clipboard holds what take would take (files; a picture
    // without text), and takes it, asynchronously. False: an ordinary paste.
    bool paste(GdkClipboard* clipboard);
    // Whether the user added chips (a draft: the agent is not stopped
    // while there is one).
    bool hasOwnChips() const {
        for (const Acp::Attachment& a : draft_.chips())
            if (!a.selection) return true;
        return false;
    }
    // The message goes: true when the session took it, the chips then
    // spent (the selection's stays).
    bool submit(const std::string& text);

    // The box's text changed (typed) or its caret moved.
    void composerChanged(bool typed);
    // The box lost the keyboard.
    void composerLeft() { closeList(); }
    // The list's keys: true when it took the key (the list is open).
    bool takesKey(guint keyval, GdkModifierType mods);
    bool listOpen() const { return open_; }

    // ---- for the checks
    std::vector<std::string> chipWords() const;      // "total.py:5-6 (unsaved)"
    std::vector<std::string> chipTips() const;
    std::vector<GtkWidget*> removeButtons() const;   // each chip's ×
    std::vector<GtkWidget*> chipButtons() const;     // each chip's words
    std::string message() const;
    std::vector<std::string> listRows() const;       // "lines.py   src"
    int listSelected() const;
    std::string listMessage() const;
    void pickRow(int row) { pick(row); }

private:
    struct Listing;
    void build();
    void show();
    void look(Acp::Attachment& a);
    void lookAtAll();
    void setMessage(const std::string& m);
    std::string agentName() const;
    void removeChip(uint64_t id);
    void openChip(uint64_t id);
    std::string addPicture(const std::string& bytes, const std::string& name, const std::string& path);
    std::string addPath(const std::string& path);
    void readFiles();
    void filesRead(std::vector<std::string> files);
    void fillList();
    void closeList();
    void dismiss();
    void pick(int row);
    void moveBy(int by);
    static gboolean onSelectLater(gpointer self);
    static gboolean onLookLater(gpointer self);

    ConversationSession* session_;
    Host host_;
    Acp::Draft draft_;
    GtkWidget* composer_ = nullptr;
    // The chips.
    GtkWidget *chipsArea_ = nullptr, *chipsScroll_ = nullptr, *chipsFlow_ = nullptr, *message_ = nullptr;
    std::vector<uint64_t> chipIds_;
    std::vector<std::string> words_, tips_;
    std::vector<GtkWidget*> removes_, opens_;
    guint selectLater_ = 0, lookLater_ = 0;
    // The list: @ and /.
    GtkWidget *listArea_ = nullptr, *listScroll_ = nullptr, *list_ = nullptr, *listMessage_ = nullptr;
    Acp::Typed typed_;
    bool open_ = false;
    bool dismissed_ = false;
    size_t dismissedAt_ = 0;
    // The folder's files, read once a list opens (null while being read).
    std::shared_ptr<std::vector<std::string>> files_;
    std::vector<std::u16string> fileKeys_;
    std::vector<std::u16string> recentKeys_;
    std::string filesRoot_;
    bool reading_ = false;
    std::shared_ptr<Listing> listing_;
    std::vector<std::string> values_;   // the rows: a path from the folder, a command's name
    std::vector<std::string> rowTexts_;
    size_t commandsShown_ = 0;
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
};
