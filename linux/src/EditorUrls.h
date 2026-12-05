// EditorUrls.h — web addresses in the editor's text, linked the way the
// terminal's are (Terminal.cpp; HANDOFF.md item 185). Ctrl+click on a URL
// opens it in the browser pane, through the editor's link handler
// (main.cpp's openLink, the terminal's and a preview's way), the keyboard
// staying where it was; Ctrl held with the pointer over one underlines it
// and turns the pointer into a hand; the pointer resting on one shows
// "Ctrl+click to open" (TermLinks::restHint) as the view's tooltip.
//
// A URL is what TermLinks::urlAt finds in the line under the pointer or the
// click, never across the buffer, and only a piece of that line around the
// pointer is read, so a line of megabytes in large-file mode costs what a
// short one does. Any file's source shows them: plain text, code, Markdown
// source, settings.conf (not a Markdown page, which has links of its own).
// A plain click still only places the caret, so a URL stays text to edit,
// and Ctrl+click anywhere else is still go to definition: LspSession's
// Ctrl+click asks takesPress first and leaves a URL alone. The press is
// claimed in the capture phase, so the text view never sees it (no caret,
// no selection) and Carets, which take no Ctrl+click, nothing either.
//
// The Mac's counterpart, ⌘-click in CodeTextView, is in ROADMAP.md.
#pragma once

#include <gtk/gtk.h>

#include <memory>
#include <string>
#include <vector>

class Editor;

class EditorUrls {
public:
    explicit EditorUrls(Editor* editor);
    ~EditorUrls();
    EditorUrls(const EditorUrls&) = delete;
    EditorUrls& operator=(const EditorUrls&) = delete;

    // A URL in the text: its address as written, and its characters in the
    // buffer the view shows.
    struct Hit {
        std::string url;
        int start = 0, end = 0;   // character offsets, end past the last
    };
    // The URL under the point (x, y) of the text view, in the widget's
    // coordinates, while the view shows a file's source.
    static bool at(Editor* editor, double x, double y, Hit* out);
    // Whether a primary press with `state` at (x, y) is Ctrl+click on a URL
    // (Ctrl, with or without Shift, not Alt or Super), which this class
    // takes.
    static bool takesPress(Editor* editor, GdkModifierType state, double x, double y,
                           Hit* out = nullptr);

    // Editor::onMotion's: the pointer at (x, y) with `state`'s modifiers;
    // `handAnyway` when the editor wants the hand there for its own sake (a
    // color swatch, a preview's link). The pointer's shape is set here.
    void pointerMoved(double x, double y, GdkModifierType state, bool handAnyway);

    // For the checks: the URL underlined now ("" for none), the underlines
    // the last snapshot drew (buffer coordinates), the hint the view's
    // tooltip last showed for a URL ("" once it was asked off one), and the
    // last address a click opened.
    const std::string& underlined() const { return hover_.url; }
    const std::vector<GdkRectangle>& drawnUnderlines() const { return drawn_; }
    const std::string& lastHint() const { return lastHint_; }
    const std::string& lastOpened() const { return lastOpened_; }
    bool handShown() const { return hand_; }

private:
    void updateHover();
    void setHand(bool hand);
    void clearHover();
    void draw(GtkSnapshot* s, const GdkRectangle& visible);
    void watchWindow();
    void open(const std::string& url);

    static void onPressed(GtkGestureClick* g, int n, double x, double y, gpointer self);
    static void onLeave(GtkEventControllerMotion*, gpointer self);
    static gboolean onQueryTooltip(GtkWidget*, int x, int y, gboolean keyboard, GtkTooltip* tip,
                                   gpointer self);
    static gboolean onWindowKey(GtkEventControllerKey* k, guint keyval, guint, GdkModifierType,
                                gpointer self);

    Editor* editor_;
    GtkWidget* view_;
    GtkGesture* click_ = nullptr;
    GtkEventController* motion_ = nullptr;
    GtkAdjustment* vadj_ = nullptr;
    int pass_ = -1;
    // The window's Ctrl, pressed or let go without the mouse moving.
    GtkWidget* keysWindow_ = nullptr;
    GtkEventController* windowKeys_ = nullptr;

    double x_ = 0, y_ = 0;
    bool pointerIn_ = false;
    bool ctrl_ = false;
    bool handAnyway_ = false;
    bool hand_ = false;
    Hit hover_;
    GtkTextBuffer* hoverBuffer_ = nullptr;   // compared only, never dereferenced
    std::vector<GdkRectangle> drawn_;
    std::string lastHint_;
    std::string lastOpened_;
    std::shared_ptr<int> alive_ = std::make_shared<int>(0);
};
