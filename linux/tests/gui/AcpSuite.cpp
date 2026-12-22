// The Antigravity Conversation pane (ConversationPane.h, ConversationAsk.h,
// ConversationSession.h, AcpProcess.h), as the Mac's acp suite
// (mac/tests/gui/AcpSuite.mm) checks it: a window of its own on a folder of
// its own, its agent a stand-in, tests/fake_acp.py --live, shared with the
// Mac, started as `corp-agent-live acp` under agent.harness = antigravity
// (never agy, never a name written into mutible). Covered: Ctrl+Alt+I
// opening the pane and starting the agent; a streamed reply and its tool
// row; Stop for the turn and Stop for the agent; not installed and not
// signed in; then permission requests: an edit's whole-file comparison
// allowed by Ctrl+Enter, a command denied by its button, a reason (Ctrl+Backspace
// deleting a word in it, Ctrl+Enter not allowing, Enter denying with it), the
// finished edit's read-only comparison, two at once with a stale press, Stop
// Turn while one waits, and the window's closing ending the agent's pid.
// Part two (as the Mac's AcpContext, AcpSessions, AcpForecast and AcpIdle):
// the selection's chip and its ×, a chip's link selecting its lines, Alt+K
// (the pane hidden too), "@" and "/" with their list's keys, a picture
// pasted and text beside one, files and a folder dropped (takePaths, what
// the drop calls), a picture too large; the pickers under the box,
// Shift+Tab's delayed send, a mode that does not ask standing out, the mode
// remembered for a new conversation, agy's settings.json followed for the
// advance warning; the pane waiting on the board and Ctrl+Alt+W going to
// it, leaving a running turn asked about, Open Past Conversation… in the
// palette, the Agents panel's Open in Conversation, the window brought back
// from its record with no agent until the box is used; the idle stop
// (never in a turn or with a draft); and the menu's "(needs
// agent.harness = antigravity)".
#include "Harness.h"
#include "AppSeam.h"

#include "AcpContext.h"
#include "AgentHarness.h"
#include "AgentsPanel.h"
#include "AttentionBoard.h"
#include "CompareDecision.h"
#include "ComparePanes.h"
#include "CompareView.h"
#include "ConversationAsk.h"
#include "ConversationContext.h"
#include "ConversationModes.h"
#include "ConversationPane.h"
#include "ConversationSession.h"
#include "DocumentView.h"
#include "Editor.h"
#include "Json.h"
#include "PalettePanel.h"
#include "TerminalAttention.h"
#include "WindowLayout.h"

#include <glib/gstdio.h>
#include <gtk/gtk.h>

#include <cerrno>
#include <climits>
#include <csignal>
#include <cstdlib>
#include <functional>
#include <string>
#include <vector>

namespace {

struct State {
    std::string dir, folder, live, file, liveAgent, authAgent, args, python, fake;
    size_t windowsBefore = 0;
    size_t before = 0;      // answers before the request in hand
    int firstPid = 0, pid = 0;
    uint64_t old = 0;
    bool skipped = false;
};
State* gS = nullptr;

const char* kStart = "x = 1\ny = 2\nx = 3\n";

MCGuiAppWindow W() {
    for (const MCGuiAppWindow& a : MCGuiAppWindows())
        if (a.rootDir == gS->folder) return a;
    return MCGuiAppWindow();
}
ConversationSession* S() { return W().conversation; }
ConversationPane* P() { return W().conversationPane; }
ConversationAsk* A() { return W().conversationAsk; }
Acp::Pane::State St() { return S() ? S()->model().state() : Acp::Pane::State::Idle; }
std::string Shown() { return P() ? P()->transcriptText() : std::string(); }
std::string Text(GtkWidget* label) {
    const char* t = label ? gtk_label_get_text(GTK_LABEL(label)) : nullptr;
    return t ? t : "";
}
std::string ButtonText(GtkWidget* b) {
    const char* t = b ? gtk_button_get_label(GTK_BUTTON(b)) : nullptr;
    return t ? t : "";
}
bool Alive(int pid) { return pid > 0 && kill(pid, 0) == 0; }
bool Gone(int pid) { return pid > 0 && kill(pid, 0) != 0 && errno == ESRCH; }

std::string SettingsFor(const std::string& command) {
    return "lsp.enabled = false\nagent.harness = antigravity\nagent.command = " + command + "\n";
}

// The lines the stand-in got, one JSON object each.
std::vector<std::string> Got() {
    std::vector<std::string> out;
    const std::string log = MCGuiReadFile(gS->live + "/live.jsonl");
    size_t at = 0;
    while (at < log.size()) {
        size_t nl = log.find('\n', at);
        if (nl == std::string::npos) nl = log.size();
        if (nl > at) out.push_back(log.substr(at, nl - at));
        at = nl + 1;
    }
    return out;
}
// The answers to permission requests, in order: each a line with an outcome.
std::vector<std::string> Answers() {
    std::vector<std::string> out;
    for (const std::string& l : Got())
        if (l.find("\"outcome\"") != std::string::npos && l.find("\"method\"") == std::string::npos)
            out.push_back(l);
    return out;
}
bool Says(const std::string& line, const std::string& option) {
    return line.find("\"optionId\": \"" + option + "\"") != std::string::npos ||
           line.find("\"outcome\": \"" + option + "\"") != std::string::npos;
}
std::string LastPrompt() {
    std::string last;
    for (const std::string& l : Got())
        if (l.find("\"session/prompt\"") != std::string::npos) last = l;
    return last;
}

std::string Quote(const std::string& s) {
    std::string out;
    for (char c : s) {
        if (c == '"' || c == '\\') out += '\\';
        if (c == '\n') { out += "\\n"; continue; }
        out += c;
    }
    return "\"" + out + "\"";
}
std::string Edit(const std::string& path, const char* from, const std::string& to) {
    std::string diff = "{\"type\": \"diff\", \"path\": " + Quote(path) + ", \"newText\": " + Quote(to);
    if (from) diff += ", \"oldText\": " + Quote(from);
    diff += "}";
    const std::string base = path.substr(path.rfind('/') + 1);
    return std::string("{\"toolCall\": {\"name\": ") + (from ? "\"edit_file\"" : "\"write_file\"") +
           ", \"kind\": \"edit\", \"title\": " + Quote("File " + base) + ", \"content\": [" + diff + "]}}";
}
std::string Command(const std::string& line) {
    return "{\"toolCall\": {\"name\": \"run_command\", \"kind\": \"execute\", \"title\": " + Quote(line) +
           ", \"rawInput\": {\"CommandLine\": " + Quote(line) + "}}}";
}
// A turn that asks for these.
void Ask(const std::vector<std::string>& requests) {
    std::string json = "[";
    for (size_t i = 0; i < requests.size(); i++) json += (i ? ", " : "") + requests[i];
    MCGuiWriteFile(gS->live + "/ask.json", json + "]");
    gS->before = Answers().size();
    GCHECK(S()->submit("ask"));
}
Document* CompareTab() {
    if (!W().editor) return nullptr;
    for (Document* d : W().editor->documents())
        if (d->ask()) return d;
    return nullptr;
}
std::string Titles() {
    std::string out;
    for (GtkWidget* b : A()->optionButtons()) {
        if (!gtk_widget_get_visible(b)) continue;
        if (!out.empty()) out += " | ";
        out += ButtonText(b);
    }
    return out;
}
// A request on show, past its settling, its keys live.
void Shown(const std::string& what) {
    MCGuiWait(what, 20, [] { return A() && A()->showing() && A()->settled() && A()->ready(); });
}
// The turn that asked has ended, answered.
void Over(const std::string& what) {
    MCGuiWait(what, 20, [] {
        return S()->model().canSubmit() && Answers().size() > gS->before && !A()->showing();
    });
}
void Skip(const std::string& name, std::function<void()> step) {
    MCGuiStep(name, [step] {
        if (!gS->skipped) step();
    });
}

// Start, once the header has laid it out: shown again after the agent
// ended, it is 0x0 until the next frame.
void clickStart() {
    MCGuiWait("Start on show", 10, [] { return gS->skipped || MCGuiOnScreen(P()->startButton()); });
    Skip("Start", [] { MCGuiClick(P()->startButton()); });
}

void permissionSteps() {
    // ---- an edit: the whole file compared, and Ctrl+Enter in the pane
    Skip("an edit asked for while the composer has the keyboard", [] {
        MCGuiWriteFile(gS->file, kStart);
        P()->focusComposer();
        GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(P()->composer()));
        gtk_text_buffer_set_text(b, "a draft", -1);
        Ask({Edit(gS->file, "y = 2", "y = 5")});
    });
    Shown("the edit's bar");
    Skip("the bar in the composer's place, the whole file compared", [] {
        MCGuiNote("%s | %s", Text(A()->headlineLabel()).c_str(), Titles().c_str());
        GCHECK_EQ_STR(Text(A()->headlineLabel()), "Antigravity wants to edit a.py.");
        GCHECK_EQ_STR(Titles(), "Allow  Ctrl+Enter | Deny  Ctrl+Backspace");
        GCHECK(P()->asking() && !gtk_widget_get_mapped(P()->composer()));
        GCHECK(gtk_widget_get_visible(A()->changeButton()));
        Document* t = CompareTab();
        GCHECK(t && t == W().editor->active());
        if (t && t->compare()) {
            const CompareSpec& sp = t->compare()->spec;
            GCHECK_EQ_STR(sp.leftText, kStart);
            GCHECK_EQ_STR(sp.rightText, "x = 1\ny = 5\nx = 3\n");
            GCHECK_EQ_STR(sp.leftLabel, "a.py (on disk)");
        }
        CompareView* cv = W().editor->compareView();
        GCHECK(cv && cv->ask() == A()->comparison());
        if (cv) {
            GCHECK_EQ_STR(ButtonText(cv->acceptButton()), "Allow  Ctrl+Enter");
            GCHECK_EQ_STR(ButtonText(cv->rejectButton()), "Deny  Ctrl+Backspace");
        }
        A()->focus();
        // Esc never answers.
        MCGuiKey("escape");
    });
    Skip("Esc answered nothing; Ctrl+Enter allows", [] {
        GCHECK(A()->showing() && Answers().size() == gS->before);
        gS->old = S()->model().askId();
        A()->focus();
        MCGuiKey("ctrl+enter");
    });
    MCGuiWait("answered: the bar and the comparison go", 10, [] {
        return !A()->showing() && CompareTab() == nullptr;
    });
    Skip("the draft is back; a press that comes late does nothing", [] {
        GtkTextBuffer* b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(P()->composer()));
        GtkTextIter s, e;
        gtk_text_buffer_get_bounds(b, &s, &e);
        char* t = gtk_text_buffer_get_text(b, &s, &e, FALSE);
        GCHECK_EQ_STR(std::string(t ? t : ""), "a draft");
        g_free(t);
        gtk_text_buffer_set_text(b, "", -1);
        GCHECK(P()->hasKeyboard());
        A()->allow();
        GCHECK(!S()->answer(gS->old, "allow", ""));
    });
    Over("the edit is made");
    Skip("allowed once, by the agent's own option", [] {
        GCHECK(Answers().size() == gS->before + 1);
        GCHECK(Says(Answers().back(), "allow"));
        GCHECK_EQ_STR(MCGuiReadFile(gS->file), "x = 1\ny = 5\nx = 3\n");
    });
    // The finished edit's row opens its change, read only.
    MCGuiWait("the edit's row", 10, [] {
        P()->redraw();   // what the model has now, not the 80 ms coalesced draw
        for (size_t i = 0; i < P()->rowCount(); i++)
            if (P()->rowText(i).find("a.py") != std::string::npos && !P()->rowLinks(i).empty() &&
                P()->rowText(i).find("Edit") != std::string::npos)
                return true;
        return false;
    });
    Skip("its comparison, asking nothing", [] {
        size_t row = 0;
        for (size_t i = 0; i < P()->rowCount(); i++)
            if (P()->rowText(i).find("a.py") != std::string::npos && P()->rowText(i).find("Edit") != std::string::npos)
                row = i;
        MCGuiNote("row %zu: %s", row, P()->rowText(row).c_str());
        GCHECK(P()->clickLink(row, 0));
    });
    MCGuiWait("the change in a tab", 10, [] {
        Document* d = W().editor->active();
        return d && d->compare() && !d->ask();
    });
    Skip("before and after, by the agent's word", [] {
        Document* d = W().editor->active();
        GCHECK(d && d->compare());
        if (!d || !d->compare()) return;
        const CompareSpec& sp = d->compare()->spec;
        MCGuiNote("%s: %s | %s", sp.title.c_str(), sp.leftLabel.c_str(), sp.rightLabel.c_str());
        GCHECK_EQ_STR(sp.title, "a.py (edited by Antigravity)");
        GCHECK_EQ_STR(sp.rightLabel, "After: a.py");
        GCHECK(sp.rightText.find("y = 5") != std::string::npos);
        W().editor->closeTab(d);
        // ---- a command, with the keyboard in the editor
        MCGuiWriteFile(gS->file, kStart);
        W().editor->focusActiveDocument();
        Ask({Command("make clean")});
    });
    Shown("the command's bar");
    Skip("the whole command; the editor keeps the keyboard", [] {
        GCHECK_EQ_STR(Text(A()->headlineLabel()), "Antigravity wants to run a command.");
        GCHECK(!P()->hasKeyboard());
        GCHECK(CompareTab() == nullptr);
        MCGuiClick(A()->optionButtons()[1]);
    });
    Over("the denied turn ends");
    MCGuiPause(0.3);   // negative check: no prompt follows a plain denial
    Skip("denied with its button, nothing follows", [] {
        GCHECK(Answers().size() == gS->before + 1 && Says(Answers().back(), "deny"));
        GCHECK(LastPrompt().find("\"text\": \"ask\"") != std::string::npos);
        P()->focusComposer();
        Ask({Command("make clean")});
    });

    // ---- a denial with a reason, and the keys in its field
    Shown("another command");
    Skip("a reason typed", [] {
        GCHECK(A()->bar() && gtk_widget_has_focus(A()->bar()));
        gtk_widget_grab_focus(A()->reasonEntry());
        MCGuiType("xyz");
    });
    MCGuiWait("the reason in its field", 5, [] { return A()->hasReason(); });
    Skip("Deny says Enter; Ctrl+Backspace deletes the word", [] {
        GCHECK_EQ_STR(Titles(), "Allow | Deny with Reason  Enter");
        MCGuiKey("ctrl+backspace");
    });
    Skip("the field is empty, nothing answered", [] {
        GCHECK_EQ_STR(std::string(gtk_editable_get_text(GTK_EDITABLE(A()->reasonEntry()))), "");
        GCHECK(A()->showing() && Answers().size() == gS->before);
        MCGuiType("use make distclean");
    });
    Skip("Ctrl+Enter does not allow what is argued against", [] { MCGuiKey("ctrl+enter"); });
    Skip("a note says so", [] {
        GCHECK(A()->showing() && Answers().size() == gS->before);
        GCHECK(gtk_widget_get_visible(A()->noteLabel()));
        GCHECK_EQ_STR(Text(A()->noteLabel()),
                      "A reason is written: Enter denies with it. Clear it to allow with the key.");
        MCGuiKey("enter");
    });
    MCGuiWait("the reason is the next prompt", 20, [] {
        return LastPrompt().find("Denied: use make distclean") != std::string::npos && S()->model().canSubmit();
    });
    Skip("denied, then told why", [] {
        GCHECK(Answers().size() == gS->before + 1 && Says(Answers().back(), "deny"));
    });

    // ---- two at once: in order, and a stale press
    Skip("two requests at once", [] {
        GCHECK_EQ_STR(MCGuiReadFile(gS->file), kStart);
        std::string second = Command("make test");
        second.insert(second.size() - 1,
                      ", \"options\": [{\"optionId\": \"allow-once-7\", \"name\": \"Yes\", \"kind\": \"allow_once\"},"
                      " {\"optionId\": \"allow-all-7\", \"name\": \"Always allow make\", \"kind\": \"allow_always\"},"
                      " {\"optionId\": \"no-7\", \"name\": \"No\", \"kind\": \"reject_once\"}]");
        P()->focusComposer();
        Ask({Edit(gS->file, "y = 2", "y = 7"), second});
    });
    Shown("the first");
    MCGuiWait("one more waits", 10, [] { return S()->model().asksWaiting() == 2; });
    Skip("allowed; the next is shown, not yet answerable", [] {
        gS->old = S()->model().askId();
        A()->focus();
        MCGuiKey("ctrl+enter");
    });
    MCGuiWait("the second on show", 10, [] {
        return A()->showing() && S()->model().askId() != gS->old;
    });
    Skip("a second press does not reach it", [] {
        GCHECK_EQ_STR(Text(A()->headlineLabel()), "Antigravity wants to run a command.");
        GCHECK(!A()->settled());
        MCGuiKey("ctrl+enter");
        MCGuiKey("ctrl+backspace");
    });
    Skip("still waiting", [] {
        GCHECK(A()->showing());
        GCHECK(!S()->answer(gS->old, "allow", ""));
    });
    Shown("the second, settled");
    Skip("its own options, by their ids", [] {
        GCHECK(Answers().size() == gS->before + 1);
        GCHECK_EQ_STR(Titles(), "Allow  Ctrl+Enter | Always allow make | Deny  Ctrl+Backspace");
        MCGuiClick(A()->optionButtons()[1]);
    });
    Over("both answered");
    Skip("Stop while one waits", [] {
        GCHECK(Answers().size() == gS->before + 2 && Says(Answers().back(), "allow-all-7"));
        GCHECK_EQ_STR(MCGuiReadFile(gS->file), "x = 1\ny = 7\nx = 3\n");
        Ask({Edit(gS->file, "y = 7", "y = 9"), Command("ls")});
    });
    Shown("one to cancel");
    Skip("Stop Turn cancels both and closes the comparison", [] {
        GCHECK(CompareTab() != nullptr);
        gS->old = S()->model().askId();
        MCGuiClick(A()->stopButton());
    });
    MCGuiWait("the bar and the comparison go", 10, [] { return !A()->showing() && CompareTab() == nullptr; });
    Skip("late presses do nothing", [] {
        A()->allow();
        GCHECK(!S()->answer(gS->old, "allow", ""));
    });
    Over("the cancelled turn ends");
    Skip("both cancelled, nothing written", [] {
        const std::vector<std::string> got = Answers();
        GCHECK(got.size() == gS->before + 2);
        if (got.size() == gS->before + 2)
            GCHECK(Says(got[gS->before], "cancelled") && Says(got[gS->before + 1], "cancelled"));
        GCHECK_EQ_STR(MCGuiReadFile(gS->file), "x = 1\ny = 7\nx = 3\n");
        Ask({Edit(gS->file, "y = 7", "y = 9")});
    });

    // ---- the window closes while one waits
    Shown("one waiting as the window closes");
    Skip("closing the window", [] {
        gS->pid = S()->pid();
        GCHECK(Alive(gS->pid));
        GCHECK_EQ_STR(MCGuiReadFile(gS->live + "/pid"), std::to_string(gS->pid));
        gtk_window_close(W().window);
        MCGuiSetKeyWindow(nullptr);
    });
    MCGuiWait("the window is gone", 10, [] { return MCGuiAppWindows().size() == gS->windowsBefore; });
    MCGuiWait("its agent ends", 15, [] { return gS->skipped || Gone(gS->pid); });
    Skip("nothing was answered", [] {
        GCHECK(Answers().size() == gS->before);
        GCHECK_EQ_STR(MCGuiReadFile(gS->file), "x = 1\ny = 7\nx = 3\n");
    });
}

// ---------------------------------------------------------------- part two
// What goes with a message, the modes, the conversations, the idle stop,
// and the dots, as the Mac's AcpContext, AcpSessions, AcpForecast and
// AcpIdle check them.

struct More {
    std::string total, lines, outside, shot, notes, agyHome, agySettings, modesFile;
    std::string contextId, modesId, oldId;
    size_t prompts = 0, setModes = 0, news = 0, loads = 0;
    int pid = 0;
    std::string record;
};
More* gM = nullptr;

std::string Join(const std::vector<std::string>& v) {
    std::string out;
    for (const std::string& s : v) out += (out.empty() ? "" : " | ") + s;
    return out;
}
std::string Chips() { return P() && P()->context() ? Join(P()->context()->chipWords()) : ""; }
ConversationContext* C() { return P() ? P()->context() : nullptr; }
ConversationModes* M() { return P() ? P()->modes() : nullptr; }
GtkTextBuffer* Box() { return gtk_text_view_get_buffer(GTK_TEXT_VIEW(P()->composer())); }
std::string Composer() {
    GtkTextIter s, e;
    gtk_text_buffer_get_bounds(Box(), &s, &e);
    char* t = gtk_text_buffer_get_text(Box(), &s, &e, FALSE);
    std::string out = t ? t : "";
    g_free(t);
    return out;
}
void SetComposer(const std::string& text) { gtk_text_buffer_set_text(Box(), text.c_str(), -1); }
size_t Count(const std::string& what) {
    size_t n = 0;
    for (const std::string& l : Got())
        if (l.find(what) != std::string::npos) n++;
    return n;
}
size_t Prompts() { return Count("\"session/prompt\""); }
void Act(const char* action) { g_action_group_activate_action(G_ACTION_GROUP(W().window), action, nullptr); }
bool Ready() { return S() && St() == Acp::Pane::State::Ready && S()->model().canSubmit(); }

// The box has the keyboard, holds `text`, and Enter sends it.
void Send(const std::string& text) {
    P()->focusComposer();
    SetComposer(text);
    gM->prompts = Prompts();
    MCGuiKey("enter");
}
void Answered(const std::string& what) {
    MCGuiWait(what, 20, [] {
        return gS->skipped || (Prompts() == gM->prompts + 1 && S()->model().canSubmit() && !S()->model().turnRunning());
    });
}
void WaitChips(const std::string& what, const std::string& want) {
    MCGuiWait(what, 10, [want] { return gS->skipped || Chips() == want; });
    Skip("chips: " + what, [want] {
        MCGuiNote("chips: %s", Chips().c_str());
        GCHECK_EQ_STR(Chips(), want);
    });
}
// Lines first to last (1-based) selected in the editor, whole.
void SelectLines(int first, int last) {
    GtkTextBuffer* b = W().editor->buffer();
    GtkTextIter a, z;
    gtk_text_buffer_get_iter_at_line(b, &a, first - 1);
    gtk_text_buffer_get_iter_at_line(b, &z, last);
    gtk_text_buffer_select_range(b, &a, &z);
}
void Caret(int offset) {
    GtkTextBuffer* b = W().editor->buffer();
    GtkTextIter a;
    gtk_text_buffer_get_iter_at_offset(b, &a, offset);
    gtk_text_buffer_place_cursor(b, &a);
}
std::string Selected() {
    GtkTextBuffer* b = W().editor->buffer();
    GtkTextIter a, z;
    gtk_text_buffer_get_selection_bounds(b, &a, &z);
    char* t = gtk_text_buffer_get_text(b, &a, &z, FALSE);
    std::string out = t ? t : "";
    g_free(t);
    return out;
}
void RemoveAllChips() {
    for (int i = 0; i < 20 && !C()->removeButtons().empty(); i++)
        g_signal_emit_by_name(C()->removeButtons()[0], "clicked");
}
// A 4x4 picture, as PNG.
GdkTexture* Texture() {
    static guchar px[4 * 4 * 4];
    for (size_t i = 0; i < sizeof px; i++) px[i] = (guchar)(i * 7);
    GBytes* b = g_bytes_new_static(px, sizeof px);
    GdkTexture* t = gdk_memory_texture_new(4, 4, GDK_MEMORY_R8G8B8A8, b, 16);
    g_bytes_unref(b);
    return t;
}
std::string Png() {
    GdkTexture* t = Texture();
    GBytes* png = gdk_texture_save_to_png_bytes(t);
    gsize n = 0;
    const char* d = static_cast<const char*>(g_bytes_get_data(png, &n));
    std::string out(d, n);
    g_bytes_unref(png);
    g_object_unref(t);
    return out;
}
// The question over the window, and its buttons.
bool QuestionWith(const char* text) {
    GtkWindow* top = MCGuiTopWindow();
    if (!top || top == W().window) return false;
    GtkWidget* b = MCGuiFindButton(GTK_WIDGET(top), text);
    return b && gtk_widget_get_width(b) > 0;
}
// The label View's menu gives an action.
std::string MenuLabel(const char* action) {
    std::string found;
    std::function<void(GMenuModel*)> walk = [&](GMenuModel* m) {
        for (int i = 0; m && i < g_menu_model_get_n_items(m) && found.empty(); i++) {
            char* a = nullptr;
            if (g_menu_model_get_item_attribute(m, i, G_MENU_ATTRIBUTE_ACTION, "s", &a)) {
                if (std::string(a) == action) {
                    char* l = nullptr;
                    if (g_menu_model_get_item_attribute(m, i, G_MENU_ATTRIBUTE_LABEL, "s", &l)) found = l;
                    g_free(l);
                }
                g_free(a);
            }
            GMenuLinkIter* links = g_menu_model_iterate_item_links(m, i);
            GMenuModel* child = nullptr;
            while (found.empty() && g_menu_link_iter_get_next(links, nullptr, &child)) {
                walk(child);
                g_object_unref(child);
            }
            g_object_unref(links);
        }
    };
    walk(gtk_application_get_menubar(MCGuiApplication()));
    return found;
}
std::string Real(const std::string& path) {
    char* r = realpath(path.c_str(), nullptr);
    std::string out = r ? r : path;
    free(r);
    return out;
}
// agy 1.6.1's own answer to session/new: its modes and options.
std::string RecordedSetup() {
    const std::string path = MCGuiBuildDir() + "/../../tests/fixtures/antigravity/acp/read-edit.jsonl";
    const std::string text = MCGuiReadFile(path);
    size_t at = 0;
    while (at < text.size()) {
        size_t nl = text.find('\n', at);
        if (nl == std::string::npos) nl = text.size();
        Json line;
        if (Json::parse(text.substr(at, nl - at), line)) {
            const Json& r = line["msg"]["result"];
            if (r.isObject() && r.has("modes")) {
                Json setup = Json::object();
                setup.set("modes", r["modes"]);
                setup.set("configOptions", r["configOptions"]);
                return setup.dump();
            }
        }
        at = nl + 1;
    }
    return "";
}

void contextSteps() {
    // ---- a window on the folder again, its agent one that takes pictures
    // and has commands
    Skip("a window for what goes with a message", [] {
        gM->total = gS->folder + "/src/total.py";
        gM->lines = gS->folder + "/src/lines.py";
        gM->notes = gS->folder + "/docs/my notes.md";
        gM->outside = gS->dir + "/outside.txt";
        gM->shot = gS->dir + "/shot.png";
        std::string source;
        for (int i = 1; i <= 40; i++) source += "line_" + std::to_string(i) + " = " + std::to_string(i) + "\n";
        MCGuiWriteFile(gM->total, source);
        MCGuiWriteFile(gM->lines, "a\nb\nc\nd\n");
        MCGuiWriteFile(gM->notes, "# Notes\n");
        MCGuiWriteFile(gM->outside, "not of the folder\n");
        MCGuiWriteFile(gM->shot, Png());
        MCGuiWriteFile(gS->live + "/caps.json", "{\"embeddedContext\": true, \"image\": true}");
        MCGuiWriteFile(gS->live + "/commands.json",
                       "[{\"name\": \"plan\", \"description\": \"Plan before changing anything\"},"
                       " {\"name\": \"compact\", \"description\": \"Make the conversation shorter\"},"
                       " {\"name\": \"grill-me\", \"description\": \"Ask me questions about the plan\"}]");
        MCGuiOpenWindow(gS->folder);
    });
    MCGuiWait("a window on its folder", 10, [] { return gS->skipped || W().window != nullptr; });
    Skip("New Conversation there, a file on show", [] {
        MCGuiSetKeyWindow(W().window);
        // The pane comes back as the closed window left it, not started.
        MCGuiNote("pane back: %s, agent %d", P() ? "yes" : "no", S() ? S()->pid() : 0);
        GCHECK(!S() || S()->pid() == 0);
        W().editor->openFile(gM->total);
        Act("newconversation");
    });
    MCGuiWait("its agent is ready, its commands said", 30, [] {
        return gS->skipped || (Ready() && S()->model().commands().size() == 3);
    });

    // ---- the editor's selection
    Skip("nothing selected: no chip; then lines selected", [] {
        GCHECK(S()->model().rows().empty());
        Caret(3);
        GCHECK_EQ_STR(Chips(), "");
        SelectLines(5, 6);
    });
    WaitChips("the selection's chip", "total.py:5-6");
    Skip("it names its file, and follows", [] {
        const std::vector<std::string> tips = C()->chipTips();
        MCGuiNote("tip: %s", tips.empty() ? "" : tips[0].c_str());
        GCHECK(!tips.empty() && tips[0] == "src/total.py, lines 5-6");
        GtkTextBuffer* b = W().editor->buffer();
        GtkTextIter a, z;
        gtk_text_buffer_get_iter_at_line(b, &a, 7);
        gtk_text_buffer_get_iter_at_line_offset(b, &z, 7, 4);
        gtk_text_buffer_select_range(b, &a, &z);
    });
    WaitChips("another selection", "total.py:8");
    Skip("none", [] { Caret(0); });
    WaitChips("the chip goes with the selection", "");
    Skip("selected again", [] { SelectLines(5, 6); });
    WaitChips("it is back", "total.py:5-6");
    Skip("its × takes it off, and it stays off", [] {
        GCHECK(C()->removeButtons().size() == 1);
        g_signal_emit_by_name(C()->removeButtons()[0], "clicked");
        GCHECK_EQ_STR(Chips(), "");
        // The title the conversation gets, for the past list.
        MCGuiWriteFile(gS->live + "/play.json",
                       "[{\"update\": {\"sessionUpdate\": \"session_info_update\", \"title\": "
                       "\"What goes with a message\"}}, {\"say\": \"Seen.\"}]");
        Send("without it");
    });
    Answered("answered without it");
    Skip("what was taken off is not sent", [] {
        GCHECK_EQ_STR(Chips(), "");
        MCGuiNote("sent: %s", LastPrompt().c_str());
        GCHECK(LastPrompt().find("total.py") == std::string::npos);
        gM->contextId = S()->model().sessionId();
        SelectLines(10, 12);
    });
    WaitChips("another selection comes on again", "total.py:10-12");
    Skip("sent as a link to those lines", [] { Send("why these?"); });
    Answered("answered with the lines");
    Skip("the message shows it, and a click opens the file there", [] {
        MCGuiNote("sent: %s", LastPrompt().c_str());
        GCHECK(LastPrompt().find("total.py#L10-12") != std::string::npos);
        GCHECK_EQ_STR(Chips(), "total.py:10-12");   // the selection is still there
        P()->redraw();
        size_t row = P()->rowCount();
        for (size_t i = 0; i < P()->rowCount(); i++)
            if (P()->rowText(i).rfind("why these?", 0) == 0) row = i;
        GCHECK(row < P()->rowCount());
        if (row >= P()->rowCount()) return;
        MCGuiNote("row: %s", P()->rowText(row).c_str());
        GCHECK(P()->rowText(row).find("total.py:10-12") != std::string::npos);
        GCHECK(P()->rowLinks(row).size() == 1);
        W().editor->openFile(gM->lines);
        GCHECK(P()->clickLink(row, 0));
    });
    MCGuiWait("the file, those lines selected", 10, [] {
        return gS->skipped || (W().editor->active() && W().editor->active()->path() == gM->total &&
                               Selected() == "line_10 = 10\nline_11 = 11\nline_12 = 12\n");
    });

    // ---- Alt+K
    Skip("Alt+K in the editor: the lines as a chip, the keyboard in the box", [] {
        SelectLines(20, 21);
        W().editor->focusActiveDocument();
        MCGuiKey("alt+k");
    });
    MCGuiWait("the box has the keyboard", 10, [] { return gS->skipped || P()->hasKeyboard(); });
    WaitChips("Alt+K's chip", "total.py:20-21");
    Skip("Alt+K with nothing selected, the pane hidden: shown, the whole file", [] {
        RemoveAllChips();
        GCHECK_EQ_STR(Chips(), "");
        MCGuiKey("ctrl+alt+i");   // the box has the keyboard: it hides the pane
    });
    MCGuiWait("hidden", 5, [] { return gS->skipped || !W().layout->conversationShown(); });
    Skip("Alt+K from the editor", [] {
        Caret(0);
        W().editor->focusActiveDocument();
        MCGuiKey("alt+k");
    });
    MCGuiWait("shown, the keyboard in the box", 10, [] {
        return gS->skipped || (W().layout->conversationShown() && P()->hasKeyboard());
    });
    WaitChips("the file's chip", "total.py");
    Skip("taken off", [] {
        RemoveAllChips();
        GCHECK_EQ_STR(Chips(), "");
    });

    // ---- "@"
    Skip("@ in the box", [] {
        P()->focusComposer();
        SetComposer("");
        MCGuiType("compare @");
    });
    MCGuiWait("the folder's files", 10, [] { return gS->skipped || (C()->listOpen() && C()->listRows().size() >= 4); });
    Skip("it narrows as Quick Open does", [] {
        MCGuiNote("rows: %s", Join(C()->listRows()).c_str());
        MCGuiType("li");
    });
    MCGuiWait("lines.py first", 10, [] {
        return gS->skipped || (!C()->listRows().empty() && C()->listRows()[0] == "lines.py   src");
    });
    Skip("Esc", [] { MCGuiKey("escape"); });
    MCGuiWait("Esc closes the list", 5, [] { return gS->skipped || !C()->listOpen(); });
    Skip("the list alone", [] {
        GCHECK_EQ_STR(Composer(), "compare @li");
        GCHECK(P()->hasKeyboard());
        SetComposer("");
        MCGuiType("compare @lines");
    });
    MCGuiWait("another @ opens it", 10, [] {
        return gS->skipped || (C()->listOpen() && !C()->listRows().empty() && C()->listRows()[0] == "lines.py   src");
    });
    Skip("Return", [] {
        gM->prompts = Prompts();
        GCHECK(C()->listSelected() == 0);
        MCGuiKey("enter");
    });
    MCGuiWait("picked", 5, [] { return gS->skipped || (!C()->listOpen() && Chips() == "lines.py"); });
    Skip("Return picks, and sends nothing", [] {
        GCHECK_EQ_STR(Composer(), "compare lines.py ");
        GCHECK(Prompts() == gM->prompts);
        MCGuiType("with @zzzz");
    });
    MCGuiWait("nothing matches", 10, [] {
        return gS->skipped || (C()->listOpen() && C()->listMessage() == "No file of the folder matches");
    });
    Skip("Return with nothing to pick", [] { MCGuiKey("enter"); });
    MCGuiWait("the list closed", 5, [] { return gS->skipped || !C()->listOpen(); });
    Skip("it closed the list and sent nothing", [] {
        GCHECK(Prompts() == gM->prompts && !Composer().empty());
        RemoveAllChips();
        // ---- "/"
        SetComposer("");
        MCGuiType("/");
    });
    MCGuiWait("the agent's commands", 10, [] { return gS->skipped || (C()->listOpen() && C()->listRows().size() == 3); });
    Skip("listed with what they do", [] {
        MCGuiNote("rows: %s", Join(C()->listRows()).c_str());
        GCHECK_EQ_STR(C()->listRows()[0], "/plan   Plan before changing anything");
        MCGuiType("co");
    });
    MCGuiWait("narrowed to one", 5, [] { return gS->skipped || C()->listRows().size() == 1; });
    Skip("Tab", [] { MCGuiKey("tab"); });
    MCGuiWait("Tab picks", 5, [] { return gS->skipped || Composer() == "/compact "; });
    Skip("the command in the box, nothing sent", [] {
        GCHECK(!C()->listOpen() && Prompts() == gM->prompts);
        SetComposer("");
    });

    // ---- pictures and files, pasted and dropped
    Skip("a picture pasted", [] {
        GdkClipboard* cb = gtk_widget_get_clipboard(P()->composer());
        GdkTexture* t = Texture();
        gdk_clipboard_set_texture(cb, t);
        g_object_unref(t);
        g_signal_emit_by_name(P()->composer(), "paste-clipboard");
    });
    WaitChips("its chip", "Pasted image");
    Skip("text with a picture beside it is text", [] {
        GdkClipboard* cb = gtk_widget_get_clipboard(P()->composer());
        GdkTexture* t = Texture();
        GdkContentProvider* both[2] = {gdk_content_provider_new_typed(G_TYPE_STRING, "look"),
                                       gdk_content_provider_new_typed(GDK_TYPE_TEXTURE, t)};
        GdkContentProvider* p = gdk_content_provider_new_union(both, 2);
        gdk_clipboard_set_content(cb, p);
        g_object_unref(p);
        g_object_unref(t);
        g_signal_emit_by_name(P()->composer(), "paste-clipboard");
    });
    MCGuiWait("the text pasted", 10, [] { return gS->skipped || Composer() == "look"; });
    Skip("files dropped, and a folder", [] {
        GCHECK_EQ_STR(Chips(), "Pasted image");
        C()->takePaths({gM->outside, gM->shot});
        C()->takePaths({gS->folder + "/docs"});
        GCHECK_EQ_STR(Chips(), "Pasted image | outside.txt | shot.png | docs/");
        const std::vector<std::string> tips = C()->chipTips();
        GCHECK(tips.size() == 4 && tips[1].size() > 20 &&
               tips[1].compare(tips[1].size() - 11, 11, "outside.txt") == 0);   // its whole path
        GCHECK_EQ_STR(Composer(), "look");
        gM->prompts = Prompts();
        P()->focusComposer();
        MCGuiKey("enter");
    });
    Answered("answered with the pictures");
    Skip("what went: two pictures, a file, and the folder", [] {
        const std::string sent = LastPrompt();
        MCGuiNote("sent: %.300s", sent.c_str());
        size_t images = 0;
        for (size_t at = sent.find("\"type\": \"image\""); at != std::string::npos;
             at = sent.find("\"type\": \"image\"", at + 1))
            images++;
        GCHECK(images == 2);
        GCHECK(sent.find("image/png") != std::string::npos);
        GCHECK(sent.find("outside.txt") != std::string::npos);
        GCHECK(sent.find("\"name\": \"docs/\"") != std::string::npos);
        GCHECK_EQ_STR(Chips(), "");
        // Too large: said, and the file goes as a file.
        const std::string big = gS->folder + "/big.png";
        MCGuiWriteFile(big, Png() + std::string(Acp::kImageBytes, '\0'));
        C()->takePaths({big});
        g_remove(big.c_str());
        GCHECK_EQ_STR(Chips(), "big.png");
        GCHECK_EQ_STR(C()->message(),
                      "big.png is 10.1 MB; an image can be at most 10 MB. big.png is attached as a file.");
        RemoveAllChips();
        GCHECK(C()->message().empty());
    });
}

void modeSteps() {
    Skip("an agent that offers modes and options", [] {
        const std::string setup = RecordedSetup();
        GCHECK(!setup.empty());
        MCGuiWriteFile(gS->live + "/setup.json", setup);
        gM->modesFile = std::string(g_get_user_state_dir()) + "/mutible/conversation-modes.json";
        g_remove(gM->modesFile.c_str());
        Act("newconversation");
    });
    MCGuiWait("ready, its pickers under the box", 30, [] {
        return gS->skipped || (Ready() && S()->model().rows().empty() && M()->count() == 3);
    });
    Skip("the pickers, from what the agent offers", [] {
        MCGuiNote("pickers: %s | %s | %s", M()->title(0).c_str(), M()->title(1).c_str(), M()->title(2).c_str());
        GCHECK_EQ_STR(M()->title(0), "Mode: Default");
        GCHECK_EQ_STR(M()->title(1), "Gemini Helium");
        GCHECK_EQ_STR(M()->title(2), "Thinking Level: High");
        GCHECK(!M()->standsOut(0));
        GCHECK(gtk_widget_get_mapped(M()->widget()));
        const std::vector<std::string> rows = M()->menuRows(0);
        MCGuiNote("menu: %s", Join(rows).c_str());
        GCHECK(rows.size() == 4);
        if (rows.size() == 4) {
            GCHECK(rows[0].find("✓") != std::string::npos && rows[0].find("⚠") == std::string::npos);
            GCHECK(rows[1].find("⚠") != std::string::npos && rows[2].find("⚠") != std::string::npos);
            GCHECK(rows[3].find("⚠") == std::string::npos);
        }
        // Shift+Tab to Plan, past the two that do not ask.
        gM->setModes = Count("\"session/set_mode\"");
        P()->focusComposer();
        MCGuiKey("shift+tab");
    });
    MCGuiWait("the next mode, said before it is asked for", 5, [] {
        return gS->skipped || M()->title(0) == "Mode: Default → Accept edits";
    });
    Skip("it stands out; on to Plan", [] {
        GCHECK(M()->standsOut(0));
        MCGuiKey("shift+tab");
        MCGuiKey("shift+tab");
    });
    MCGuiWait("Plan is on", 10, [] { return gS->skipped || M()->title(0) == "Mode: Plan"; });
    Skip("only Plan was asked for, and remembered; Auto from its menu", [] {
        GCHECK(Count("\"session/set_mode\"") == gM->setModes + 1);
        GCHECK(!M()->standsOut(0) && P()->hasKeyboard());
        GCHECK(MCGuiReadFile(gM->modesFile).find("\"plan\"") != std::string::npos);
        M()->choose(0, 2);
    });
    MCGuiWait("Auto is on", 10, [] { return gS->skipped || M()->title(0) == "Mode: Auto"; });
    Skip("it stands out, and says why", [] {
        GCHECK(M()->standsOut(0));
        MCGuiNote("tip: %s", M()->tip(0).c_str());
        GCHECK(M()->tip(0).find("without asking you") != std::string::npos);
        GCHECK(MCGuiReadFile(gM->modesFile).find("\"auto\"") != std::string::npos);
        // A conversation with nothing said is not left for a new one.
        Send("what does a.py print?");
    });
    Answered("answered in Auto");
    Skip("New Conversation", [] {
        gM->news = Count("\"session/new\"");
        gM->oldId = S()->model().sessionId();
        Act("newconversation");
    });
    MCGuiWait("another conversation", 20, [] {
        return gS->skipped || (Ready() && S()->model().sessionId() != gM->oldId && M()->title(0) == "Mode: Auto");
    });
    Skip("its first message", [] { Send("stay a while"); });
    Answered("answered in a new conversation");
    Skip("it started in the mode last picked, before its first prompt", [] {
        const std::vector<std::string> got = Got();
        int lastNew = -1, mode = -1, prompt = -1;
        for (size_t i = 0; i < got.size(); i++) {
            if (got[i].find("\"session/new\"") != std::string::npos) lastNew = (int)i;
            if (got[i].find("\"session/set_mode\"") != std::string::npos) mode = (int)i;
            if (got[i].find("\"session/prompt\"") != std::string::npos) prompt = (int)i;
        }
        GCHECK(Count("\"session/new\"") == gM->news + 1);
        GCHECK(lastNew >= 0 && mode > lastNew && prompt > mode);
        if (mode >= 0) GCHECK(got[(size_t)mode].find("\"auto\"") != std::string::npos);
        GCHECK_EQ_STR(M()->title(0), "Mode: Auto");
        gM->modesId = S()->model().sessionId();
        // Back to Default, for the settings file's turn.
        M()->choose(0, 0);
    });
    MCGuiWait("Default again", 10, [] { return gS->skipped || M()->title(0) == "Mode: Default"; });

    // ---- the advance warning, from agy's settings.json, followed
    Skip("Default is not marked; then the settings file allows writing here", [] {
        GCHECK(!M()->standsOut(0));
        gM->agyHome = gS->dir + "/agyhome";
        gM->agySettings = gM->agyHome + "/antigravity-cli/settings.json";
        MCGuiSetSettings(SettingsFor(gS->liveAgent) + "agent.antigravity-home = " + gM->agyHome + "\n");
        MCGuiWriteFile(gM->agySettings,
                       "{\"permissions\": {\"allow\": [\"write_file(" + Real(gS->folder) + ")\"]}}");
    });
    MCGuiWait("marked once the settings allow writing here", 10, [] {
        return gS->skipped || (M()->standsOut(0) && M()->tip(0).find("allow writing here") != std::string::npos);
    });
    Skip("the reason names the rule; the rule taken out", [] {
        MCGuiNote("tip: %s", M()->tip(0).c_str());
        GCHECK(M()->tip(0).find("Antigravity's settings allow writing here without asking: write_file(" +
                                Real(gS->folder) + ").") != std::string::npos);
        MCGuiWriteFile(gM->agySettings, "{\"permissions\": {\"allow\": []}}");
    });
    MCGuiWait("unmarked when the file no longer allows it", 10, [] { return gS->skipped || !M()->standsOut(0); });
    Skip("allowing everything", [] {
        MCGuiWriteFile(gM->agySettings, "{\"permissions\": {\"allow\": [\"write_file(*)\"]}}");
    });
    MCGuiWait("marked again", 10, [] {
        return gS->skipped || (M()->standsOut(0) && M()->tip(0).find("write_file(*)") != std::string::npos);
    });
    Skip("the file deleted", [] { g_remove(gM->agySettings.c_str()); });
    MCGuiWait("unmarked again", 10, [] { return gS->skipped || !M()->standsOut(0); });
    Skip("the settings as they were", [] { MCGuiSetSettings(SettingsFor(gS->liveAgent)); });
}

void conversationSteps() {
    // ---- the dots: a request waiting is on the board, without a hook
    Skip("a request", [] {
        gM->prompts = Prompts();
        Ask({Command("make")});
    });
    Shown("the command's bar");
    Skip("on the board as waiting; Ctrl+Alt+W from the editor goes to it", [] {
        const int number = MCGuiConversationNumber(W().window);
        GCHECK(Attention::isPane(number));
        GCHECK_EQ_STR(TerminalAttention::markName(number), "waiting");
        GCHECK(TerminalAttention::waitingCount() >= 1);
        W().editor->focusActiveDocument();
        GCHECK(!P()->hasKeyboard());
        MCGuiKey("ctrl+alt+w");
    });
    MCGuiWait("the pane has the keyboard", 10, [] {
        return gS->skipped || (A()->showing() && P()->hasKeyboard());
    });
    Skip("the turn stopped", [] { S()->cancel(); });
    MCGuiWait("nothing waits", 15, [] {
        return gS->skipped || (Ready() && !A()->showing() &&
                               TerminalAttention::markName(MCGuiConversationNumber(W().window)) != std::string("waiting"));
    });

    // ---- leaving a turn that runs asks first
    Skip("a turn that works", [] { Send("hang on"); });
    MCGuiWait("it works", 15, [] { return gS->skipped || Shown().find("Working on it") != std::string::npos; });
    Skip("New Conversation while it works", [] { Act("newconversation"); });
    MCGuiWait("it asks", 10, [] { return gS->skipped || (QuestionWith("Leave") && QuestionWith("Cancel")); });
    Skip("Cancel", [] { MCGuiClick(MCGuiFindButton(GTK_WIDGET(MCGuiTopWindow()), "Cancel")); });
    MCGuiWait("the question is gone", 10, [] { return gS->skipped || MCGuiTopWindow() == W().window; });
    Skip("the turn goes on; asked again", [] {
        GCHECK(S()->model().turnRunning());
        GCHECK_EQ_STR(S()->model().sessionId(), gM->modesId);
        Act("newconversation");
    });
    MCGuiWait("it asks again", 10, [] { return gS->skipped || QuestionWith("Leave"); });
    Skip("Leave", [] { MCGuiClick(MCGuiFindButton(GTK_WIDGET(MCGuiTopWindow()), "Leave")); });
    MCGuiWait("a new conversation", 20, [] {
        return gS->skipped || (Ready() && S()->model().sessionId() != gM->modesId && S()->model().rows().empty());
    });

    // ---- Open Past Conversation…
    Skip("Open Past Conversation…", [] {
        GCHECK(Count("\"session/cancel\"") >= 1);
        Act("pastconversation");
    });
    MCGuiWait("the folder's conversations are listed", 15, [] {
        return gS->skipped || (W().palette->isPick() && !W().palette->labels().empty());
    });
    Skip("by title, with their age; typed and picked", [] {
        const std::vector<std::string> labels = W().palette->labels();
        MCGuiNote("listed: %s", Join(labels).c_str());
        bool has = false;
        for (const std::string& l : labels) has = has || l == "What goes with a message";
        GCHECK(has);
        gtk_editable_set_text(GTK_EDITABLE(W().palette->entry()), "What goes");
        gM->loads = Count("\"session/load\"");
    });
    MCGuiWait("narrowed to it", 5, [] {
        return gS->skipped || (W().palette->labels().size() == 1 && W().palette->labels()[0] == "What goes with a message");
    });
    Skip("Return opens it", [] { MCGuiKey("enter"); });
    MCGuiWait("the past conversation is on show", 20, [] {
        return gS->skipped || (Ready() && Shown().find("why these?") != std::string::npos);
    });
    Skip("its rows, its title, from session/load", [] {
        P()->redraw();
        GCHECK_EQ_STR(S()->model().sessionId(), gM->contextId);
        GCHECK_EQ_STR(Text(P()->titleLabel()), "What goes with a message");
        GCHECK(Count("\"session/load\"") == gM->loads + 1);
        GCHECK_EQ_STR(MCGuiConversationRecordId(W().window), gM->contextId);
        // ---- Open in Conversation, from the Agents panel
        Act("toggleagents");
    });
    MCGuiWait("the Agents panel", 10, [] { return gS->skipped || W().agents != nullptr; });
    Skip("its Antigravity sessions offer the pane; Claude Code's do not", [] {
        AgentsPanel* ag = W().agents;
        const std::string name = AgentHarness::info(AgentHarness::Kind::Antigravity).name;
        GCHECK(ag->canOpenInConversation && ag->conversationHas && ag->onOpenInConversation);
        if (!ag->canOpenInConversation || !ag->conversationHas || !ag->onOpenInConversation) return;
        GCHECK(ag->canOpenInConversation(name));
        GCHECK(!ag->canOpenInConversation(""));
        GCHECK(ag->conversationHas(gM->contextId));    // Show Conversation
        GCHECK(!ag->conversationHas(gM->modesId));
        ag->onOpenInConversation(gM->modesId, "", gS->folder);
    });
    MCGuiWait("that conversation is on show", 20, [] {
        return gS->skipped || (Ready() && S()->model().sessionId() == gM->modesId &&
                               Shown().find("stay a while") != std::string::npos);
    });
    Skip("the panel away; the agent stopped", [] {
        Act("toggleagents");
        S()->stop();
    });

    // ---- the window closed, and brought back from its record
    MCGuiWait("the agent stopped once more", 15, [] { return gS->skipped || !S()->processRunning(); });
    Skip("the window's record has its conversation; closed", [] {
        gM->record = MCGuiWindowRecord(W().window);
        MCGuiNote("record: %.400s", gM->record.c_str());
        GCHECK(gM->record.find(gM->modesId) != std::string::npos);
        gtk_window_close(W().window);
    });
    MCGuiWait("closed", 10, [] { return gS->skipped || W().window == nullptr; });
    Skip("opened again from its record", [] { MCGuiOpenWindowRestoring(gS->folder, gM->record); });
    MCGuiWait("the window, its pane on show", 10, [] {
        return gS->skipped || (W().window && P() && W().layout->conversationShown());
    });
    Skip("the pane as it was, its agent not started", [] {
        MCGuiSetKeyWindow(W().window);
        P()->redraw();
        MCGuiNote("status: %s", Text(P()->statusLabel()).c_str());
        GCHECK_EQ_STR(Text(P()->statusLabel()),
                      "Click in the box, or send a message, to open this conversation again.");
        GCHECK(!S()->processRunning() && S()->pid() == 0);
        GCHECK(!P()->hasKeyboard());
        gM->loads = Count("\"session/load\"");
    });
    // Time is the condition: nothing may start by itself.
    MCGuiPause(0.5);
    Skip("no agent until the box is used", [] {
        GCHECK(S()->pid() == 0 && Count("\"session/load\"") == gM->loads);
        P()->focusComposer();
    });
    MCGuiWait("the conversation is back", 30, [] {
        return gS->skipped || (Ready() && Shown().find("stay a while") != std::string::npos);
    });
    Skip("with session/load, the same session", [] {
        P()->redraw();
        GCHECK(Count("\"session/load\"") == gM->loads + 1);
        GCHECK_EQ_STR(S()->model().sessionId(), gM->modesId);
        GCHECK_EQ_STR(M()->title(0), "Mode: Default");   // a past one is in the mode the agent gives it
    });
}

void idleSteps() {
    // ---- the idle stop: never during a turn, a waiting request, or a draft
    Skip("a turn that works, the idle stop at 3 seconds", [] {
        MCGuiSetSettings(SettingsFor(gS->liveAgent) + "agent.conversation-idle-minutes = 0.05\n");
        Send("hang on");
        gM->pid = S()->pid();
    });
    MCGuiWait("it works", 15, [] { return gS->skipped || S()->model().turnRunning(); });
    MCGuiPause(4.5);   // a negative check: past the idle stop's time
    Skip("not stopped during a turn", [] {
        GCHECK(S()->processRunning() && S()->model().turnRunning());
        S()->cancel();
    });
    MCGuiWait("the turn ends", 15, [] { return gS->skipped || Ready(); });
    Skip("a draft in the box", [] { SetComposer("half a thought"); });
    MCGuiPause(4.5);   // a negative check: past the idle stop's time
    Skip("not stopped with a draft; the draft cleared", [] {
        GCHECK(S()->processRunning());
        SetComposer("");
    });
    MCGuiWait("stopped, idle", 15, [] {
        return gS->skipped || (!S()->processRunning() && St() == Acp::Pane::State::Resting);
    });
    Skip("said, and the conversation stays", [] {
        P()->redraw();
        MCGuiNote("status: %s", Text(P()->statusLabel()).c_str());
        GCHECK_EQ_STR(Text(P()->statusLabel()),
                      "Antigravity was stopped after 3 seconds with nothing to do, to save memory. Your next "
                      "message starts it again, and the conversation goes on.");
        GCHECK(Gone(gM->pid));
        GCHECK(Shown().find("stay a while") != std::string::npos);
        MCGuiSetSettings(SettingsFor(gS->liveAgent));
        Send("and again");
    });
    Answered("a new agent answers, in the same conversation");
    Skip("the same session", [] {
        GCHECK(S()->pid() != gM->pid);
        GCHECK_EQ_STR(S()->model().sessionId(), gM->modesId);
    });

    // ---- the menu says what the pane needs
    Skip("with Claude Code, the menu item says what it needs", [] {
        GCHECK_EQ_STR(MenuLabel("win.conversation"), "Antigravity Conversation");
        MCGuiSetSettings("lsp.enabled = false\nagent.harness = claude\n");
        GCHECK_EQ_STR(MenuLabel("win.conversation"), "Antigravity Conversation (needs agent.harness = antigravity)");
        GAction* act = g_action_map_lookup_action(G_ACTION_MAP(W().window), "insertmention");
        GCHECK(act && !g_action_get_enabled(act));
        MCGuiSetSettings(SettingsFor(gS->liveAgent));
        GCHECK_EQ_STR(MenuLabel("win.conversation"), "Antigravity Conversation");
        GCHECK(act && g_action_get_enabled(act));
    });
}

void suite() {
    static State state;
    state = State();
    gS = &state;
    gS->dir = MCGuiScratch() + "/acp";
    gS->folder = gS->dir + "/project";
    gS->live = gS->dir + "/live";
    gS->file = gS->folder + "/a.py";
    gS->liveAgent = gS->dir + "/corp-agent-live";
    gS->authAgent = gS->dir + "/corp-agent-auth";
    gS->args = gS->dir + "/args.txt";
    gS->fake = MCGuiBuildDir() + "/../../tests/fake_acp.py";

    MCGuiStep("a stand-in agent of another name than agy", [] {
        gchar* py = g_find_program_in_path("python3");
        gS->python = py ? py : "";
        g_free(py);
        if (gS->python.empty() || !MCGuiFileExists(gS->fake)) {
            MCGuiNote("python3 or %s is missing: the stand-in agent's checks are skipped", gS->fake.c_str());
            gS->skipped = true;
            return;
        }
        g_mkdir_with_parents(gS->live.c_str(), 0755);
        MCGuiWriteFile(gS->file, "print(1)\n");
        for (const std::string& a : {gS->liveAgent, gS->authAgent}) {
            MCGuiWriteFile(a, "#!/bin/sh\nprintf '%s\\n' \"$@\" > '" + gS->args + "'\n"
                              "[ \"$1\" = acp ] || { echo 'not acp' >&2; exit 64; }\n"
                              "exec '" + gS->python + "' '" + gS->fake + "' --live '" + gS->live + "'" +
                              (a == gS->authAgent ? " --auth-fails" : "") + "\n");
            g_chmod(a.c_str(), 0755);
        }
        // With Claude Code the pane's command is off.
        MCGuiSetSettings("lsp.enabled = false\nagent.harness = claude\n");
        GAction* act = g_action_map_lookup_action(G_ACTION_MAP(MCGuiApp().window), "conversation");
        GCHECK(act && !g_action_get_enabled(act));
        MCGuiSetSettings(SettingsFor(gS->liveAgent));
        GCHECK(act && g_action_get_enabled(act));
        gS->windowsBefore = MCGuiAppWindows().size();
        MCGuiOpenWindow(gS->folder);
    });
    MCGuiWait("a window on its folder", 10, [] { return gS->skipped || W().window != nullptr; });
    Skip("Ctrl+Alt+I opens the pane and starts the agent", [] {
        MCGuiSetKeyWindow(W().window);
        GCHECK(W().conversation == nullptr && W().conversationPane == nullptr);
        W().editor->focusActiveDocument();
        MCGuiKey("ctrl+alt+i");
    });
    MCGuiWait("the pane, the keyboard in its composer", 10, [] {
        return gS->skipped || (P() && W().layout->conversationShown() && P()->hasKeyboard());
    });
    Skip("beside the editor, the configured program started", [] {
        GCHECK(gtk_widget_get_mapped(P()->widget()));
        GCHECK(!W().layout->browserShown());
        GCHECK(S()->pid() > 0);
        MCGuiNote("line: %s", S()->launchLine().c_str());
        GCHECK(S()->launchLine().find("agy") == std::string::npos);
        const std::string tail = "corp-agent-live acp";
        GCHECK(S()->launchLine().size() >= tail.size() &&
               S()->launchLine().compare(S()->launchLine().size() - tail.size(), tail.size(), tail) == 0);
    });
    MCGuiWait("the stand-in's session is ready", 30, [] {
        return gS->skipped || St() == Acp::Pane::State::Ready || !S()->processRunning();
    });
    Skip("a prompt, sent with Enter", [] {
        GCHECK(St() == Acp::Pane::State::Ready);
        MCGuiNote("status: %s", Text(P()->statusLabel()).c_str());
        gS->firstPid = S()->pid();
        GCHECK_EQ_STR(MCGuiReadFile(gS->live + "/pid"), std::to_string(gS->firstPid));
        GCHECK_EQ_STR(MCGuiReadFile(gS->args), "acp\n");   // agent.conversation-sandbox is off
        MCGuiType("stream please");
        MCGuiKey("enter");
    });
    MCGuiWait("the reply's first chunk shows", 15, [] {
        return gS->skipped || Shown().find("Hello") != std::string::npos;
    });
    Skip("streamed: the first chunk alone, and Send is Stop", [] {
        MCGuiNote("so far: %s", Shown().c_str());
        GCHECK(Shown().find("stream please") != std::string::npos);
        GCHECK(Shown().find("from the stand-in") == std::string::npos);
        GCHECK(S()->model().turnRunning());
        GCHECK_EQ_STR(ButtonText(P()->sendButton()), "Stop");
        GCHECK_EQ_STR(Text(P()->titleLabel()), "Stand-in conversation");
        MCGuiWriteFile(gS->live + "/go", "");
    });
    MCGuiWait("the rest of the reply", 15, [] {
        return gS->skipped || (Shown().find("Hello from the stand-in.") != std::string::npos &&
                               ButtonText(P()->sendButton()) == "Send");
    });
    Skip("the reply whole, and the tool call's row", [] {
        MCGuiNote("shown: %s", Shown().c_str());
        bool row = false;
        for (size_t i = 0; i < P()->rowCount(); i++)
            if (P()->rowText(i).find("Read") != std::string::npos &&
                P()->rowText(i).find("a.py") != std::string::npos)
                row = true;
        GCHECK(row);
        GCHECK(!gtk_widget_get_visible(P()->statusLabel()));
        MCGuiType("hang on");
        MCGuiKey("enter");
    });
    MCGuiWait("a turn that waits", 15, [] { return gS->skipped || Shown().find("Working on it") != std::string::npos; });
    Skip("Stop cancels the turn", [] {
        GCHECK_EQ_STR(ButtonText(P()->sendButton()), "Stop");
        MCGuiClick(P()->sendButton());
    });
    MCGuiWait("the turn ends, stopped", 15, [] {
        return gS->skipped || (Shown().find("Stopped.") != std::string::npos && !S()->model().turnRunning());
    });
    Skip("what was said stays; the agent got session/cancel; Stop the agent", [] {
        GCHECK(Shown().find("Working on it") != std::string::npos);
        GCHECK(Alive(gS->firstPid));
        bool cancel = false;
        for (const std::string& l : Got()) cancel = cancel || l.find("\"session/cancel\"") != std::string::npos;
        GCHECK(cancel);
        // One button says Stop, the turn's; the agent is stopped in the
        // header's menu.
        GCHECK(!gtk_widget_get_visible(P()->startButton()) && gtk_widget_get_visible(P()->menuButton()));
        GCHECK_EQ_STR(ButtonText(P()->stopAgentButton()), "Stop Antigravity");
        g_signal_emit_by_name(P()->stopAgentButton(), "clicked");
    });
    MCGuiWait("the agent stops", 15, [] {
        return gS->skipped || (!S()->processRunning() && gtk_widget_get_visible(P()->startButton()));
    });
    Skip("stopped, said plainly; the conversation stays", [] {
        GCHECK(St() == Acp::Pane::State::Stopped);
        GCHECK_EQ_STR(Text(P()->statusLabel()), "Antigravity stopped. Send a message to start it again.");
        GCHECK(Gone(gS->firstPid));
        GCHECK(Shown().find("Hello from the stand-in.") != std::string::npos);
        // The key with the keyboard in the pane hides it.
        P()->focusComposer();
        MCGuiKey("ctrl+alt+i");
    });
    MCGuiWait("hidden", 5, [] { return gS->skipped || !W().layout->conversationShown(); });
    Skip("again, it shows", [] { MCGuiKey("ctrl+alt+i"); });
    MCGuiWait("shown, the keyboard in its composer", 5, [] {
        return gS->skipped || (W().layout->conversationShown() && P()->hasKeyboard());
    });
    Skip("a message starts it again", [] {
        MCGuiType("again");
        MCGuiKey("enter");
    });
    MCGuiWait("a new agent answers", 30, [] { return gS->skipped || Shown().find("Done.") != std::string::npos; });
    Skip("below what was said; stopped", [] {
        GCHECK(S()->pid() != gS->firstPid);
        GCHECK(Shown().rfind("again") > Shown().find("Hello from"));
        S()->stop();
    });
    // The header is drawn at most every 80 ms: Start shows once it has been.
    MCGuiWait("stopped again, Start on show", 15, [] {
        return gS->skipped || (!S()->processRunning() && MCGuiOnScreen(P()->startButton()));
    });
    Skip("start a program that is not there", [] {
        MCGuiSetSettings(SettingsFor(gS->dir + "/no-such/corp-agent"));
        MCGuiClick(P()->startButton());
    });
    MCGuiWait("it fails to start", 15, [] {
        return gS->skipped || (St() == Acp::Pane::State::NotInstalled &&
                               Text(P()->statusLabel()).rfind("corp-agent", 0) == 0);
    });
    Skip("the not-installed message names the program and where to get it", [] {
        MCGuiNote("status: %s", Text(P()->statusLabel()).c_str());
        GCHECK_EQ_STR(Text(P()->statusLabel()),
                      "corp-agent is not installed, or not on your login shell's PATH. Get it from "
                      "antigravity.google, or name it in agent.command.");
        GCHECK(gtk_widget_get_visible(P()->statusLabel()));
        MCGuiSetSettings(SettingsFor(gS->authAgent) + "agent.conversation-sandbox = on\n");
    });
    clickStart();
    MCGuiWait("the session is refused for want of a login", 30, [] {
        return gS->skipped || (St() == Acp::Pane::State::NotSignedIn && !S()->processRunning() &&
                               Text(P()->statusLabel()).find("signed in") != std::string::npos);
    });
    Skip("the not-signed-in message; the sandbox's word was passed", [] {
        MCGuiNote("status: %s", Text(P()->statusLabel()).c_str());
        GCHECK_EQ_STR(Text(P()->statusLabel()),
                      "Antigravity is not signed in. Run corp-agent-auth once in a terminal to sign "
                      "in, then send your message again.");
        GCHECK_EQ_STR(MCGuiReadFile(gS->args), "acp\n--sandbox\n");
        MCGuiSetSettings(SettingsFor(gS->liveAgent));
    });
    clickStart();
    MCGuiWait("a good agent again", 30, [] { return gS->skipped || St() == Acp::Pane::State::Ready; });
    Skip("a file for its requests", [] {
        W().editor->openFile(gS->file);
    });

    permissionSteps();

    static More more;
    more = More();
    gM = &more;
    contextSteps();
    modeSteps();
    conversationSteps();
    idleSteps();

    MCGuiStep("cleared away", [] {
        if (W().window) gtk_window_close(W().window);
        MCGuiSetSettings("lsp.enabled = false\n");
    });
    MCGuiWait("only the windows it found", 10, [] { return MCGuiAppWindows().size() <= gS->windowsBefore || gS->windowsBefore == 0; });
}

}  // namespace

MC_GUI_SUITE(acp) { suite(); }
