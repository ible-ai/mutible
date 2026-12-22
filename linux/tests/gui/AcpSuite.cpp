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
#include "Harness.h"
#include "AppSeam.h"

#include "CompareDecision.h"
#include "ComparePanes.h"
#include "CompareView.h"
#include "ConversationAsk.h"
#include "ConversationPane.h"
#include "ConversationSession.h"
#include "DocumentView.h"
#include "Editor.h"
#include "WindowLayout.h"

#include <glib/gstdio.h>
#include <gtk/gtk.h>

#include <cerrno>
#include <csignal>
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

    MCGuiStep("cleared away", [] {
        if (W().window) gtk_window_close(W().window);
        MCGuiSetSettings("lsp.enabled = false\n");
    });
    MCGuiWait("only the windows it found", 10, [] { return MCGuiAppWindows().size() <= gS->windowsBefore || gS->windowsBefore == 0; });
}

}  // namespace

MC_GUI_SUITE(acp) { suite(); }
