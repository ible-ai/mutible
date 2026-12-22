// AntigravityHooksOfferSuite.cpp — the offer of Antigravity's hook on Linux
// (`./build/mutible-guitest antigravity_hooks_offer`; the Mac's
// AntigravityHooksOffer in mac/src, over the core's AntigravityHooks):
//   - agent.harness = antigravity with agent.command naming a stand-in of
//     another name than agy: that program starting in a terminal puts the
//     bar up, with Turn On…, Not Now and ×;
//   - Turn On… asks first (Add the Hook, Cancel) and Cancel writes nothing;
//     Add the Hook writes mutible's one hook into agy's hooks file, says so,
//     and takes the bar away;
//   - with the harness back to auto, a program called agy is Antigravity
//     too, and × takes its bar away writing nothing.
// The hooks file is config/hooks.json under the scratch HOME's ~/.gemini
// (checked to be under the harness's scratch root before anything is
// written); the muted list is in the scratch XDG_STATE_HOME.
#include "Harness.h"

#include "AntigravityHooks.h"
#include "AntigravityHooksOffer.h"
#include "AppSeam.h"
#include "ConsentBar.h"
#include "Terminal.h"
#include "TerminalDock.h"
#include "WindowLayout.h"

#include <glib/gstdio.h>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace {

TerminalDock* dock() { return MCGuiApp().termDock; }

std::string gOldShell, gHooks, gHome, gSettingsWere;
bool gHadShell = false;
Terminal* gT = nullptr;
long long gPrompts = 0;
std::string gRan = "(not yet)";

bool atPrompt() {
    return gT && gT->shellPid() > 0 && gT->shellState().known && gT->shellState().atPrompt;
}

void run(const std::string& line) {
    gRan = "(not yet)";
    gPrompts = gT->shellState().prompts;
    gT->runLine(line, [](const std::string& why) { gRan = why; });
}

bool done() { return atPrompt() && gT->shellState().prompts > gPrompts; }

bool bar() { return dock() && dock()->notice() != nullptr; }

GtkWidget* button(GtkWidget* root, const char* text) { return MCGuiFindButton(root, text); }

bool barReady() {
    if (!bar()) return false;
    for (const char* text : {"Turn On…", "Not Now", "×"}) {
        GtkWidget* b = button(dock()->notice(), text);
        if (!b || !gtk_widget_get_mapped(b) || gtk_widget_get_width(b) <= 0) return false;
    }
    return true;
}

bool questionWith(const char* text) {
    GtkWindow* top = MCGuiTopWindow();
    if (!top || top == MCGuiApp().window) return false;
    GtkWidget* b = button(GTK_WIDGET(top), text);
    return b && gtk_widget_get_width(b) > 0;
}

void answer(const char* text) { MCGuiClick(button(GTK_WIDGET(MCGuiTopWindow()), text)); }

void script(const std::string& name) {
    MCGuiWriteFile(MCGuiProjectFile("agybin/" + name), "#!/bin/sh\nexec sleep 3\n");
    chmod(MCGuiProjectFile("agybin/" + name).c_str(), 0755);
}

}  // namespace

MC_GUI_SUITE(antigravity_hooks_offer) {
    MCGuiStep("a bash in a tab of its own; the harness Antigravity, its program corp-agent", [] {
        const char* old = g_getenv("SHELL");
        gHadShell = old != nullptr;
        gOldShell = old ? old : "";
        gHome = g_get_home_dir();
        GCHECK(gHome.find(MCGuiScratch()) == 0);   // never the user's own
        gHooks = AntigravityHooksOffer::hooksPath();
        MCGuiNote("agy's hooks file: %s", gHooks.c_str());
        GCHECK(gHooks.find(MCGuiScratch()) == 0);
        GCHECK_EQ_STR(gHooks, gHome + "/.gemini/config/hooks.json");
        unlink(gHooks.c_str());
        ConsentBar::setInstallMuted(AntigravityHooksOffer::kKey, false);
        AntigravityHooksOffer::forgetOffer();
        GCHECK(!AntigravityHooksOffer::installed());
        script("corp-agent");
        script("agy");
        const char* file = g_getenv("MUTIBLE_SETTINGS");
        gSettingsWere = file ? MCGuiReadFile(file) : std::string();
        if (gSettingsWere.empty()) gSettingsWere = "lsp.enabled = false\n";
        MCGuiSetSettings(gSettingsWere + "\nagent.harness = antigravity\nagent.command = " +
                         MCGuiProjectFile("agybin/corp-agent") + " --model fast\n");
        MCGuiWriteFile(gHome + "/.bashrc", "\n");
        EnvLock::envSet("SHELL", "/bin/bash", TRUE);
        if (!MCGuiApp().layout->terminalShown()) MCGuiApp().layout->toggleTerminal();
        gT = dock()->newTerminal();
        GCHECK(gT != nullptr && !bar());
    });
    MCGuiWait("its shell marks its first prompt", 30, [] { return atPrompt(); });
    MCGuiStep("corp-agent runs", [] { run(MCGuiProjectFile("agybin/corp-agent") + " --model fast"); });
    MCGuiWait("the bar is over the terminals", 10, [] { return barReady(); });
    MCGuiStep("nothing is written yet", [] { GCHECK(!MCGuiFileExists(gHooks)); });
    MCGuiClickWhenReady("the bar's Turn On…", [] { return bar() ? button(dock()->notice(), "Turn On…") : nullptr; });
    MCGuiWait("it asks first", 10, [] { return questionWith("Add the Hook") && questionWith("Cancel"); });
    MCGuiStep("Cancel writes nothing and keeps the bar", [] { answer("Cancel"); });
    MCGuiWait("the question is gone", 10, [] { return MCGuiTopWindow() == MCGuiApp().window; });
    MCGuiStep("no file, and Turn On… again", [] {
        GCHECK(!MCGuiFileExists(gHooks));
        GCHECK(bar());
    });
    MCGuiClickWhenReady("the bar's Turn On…, again", [] { return bar() ? button(dock()->notice(), "Turn On…") : nullptr; });
    MCGuiWait("it asks again", 10, [] { return questionWith("Add the Hook"); });
    MCGuiStep("Add the Hook", [] { answer("Add the Hook"); });
    MCGuiWait("it says where it wrote", 10, [] { return questionWith("OK"); });
    MCGuiStep("mutible's hook is in the scratch hooks file", [] {
        const std::string text = MCGuiReadFile(gHooks);
        MCGuiNote("hooks.json: %s", text.c_str());
        GCHECK(text.find(AntigravityHooks::kHookName) != std::string::npos);
        GCHECK(text.find("--from-antigravity-hook") != std::string::npos);
        GCHECK(AntigravityHooksOffer::installed());
        answer("OK");
    });
    MCGuiWait("the bar is gone", 10, [] { return !bar() && MCGuiTopWindow() == MCGuiApp().window; });
    MCGuiWait("corp-agent is done", 10, [] { return done(); });

    MCGuiStep("the harness auto, no hook: a program called agy", [] {
        unlink(gHooks.c_str());
        AntigravityHooksOffer::forgetOffer();
        MCGuiSetSettings(gSettingsWere);
        run(MCGuiProjectFile("agybin/agy"));
    });
    MCGuiWait("the bar", 10, [] { return barReady(); });
    MCGuiClickWhenReady("the bar's ×", [] { return bar() ? button(dock()->notice(), "×") : nullptr; });
    MCGuiWait("gone", 10, [] { return !bar(); });
    MCGuiStep("nothing was written", [] { GCHECK(!MCGuiFileExists(gHooks)); });
    MCGuiWait("agy is done", 10, [] { return done(); });

    MCGuiStep("the tab closes and the settings are put back", [] {
        ConsentBar::setInstallMuted(AntigravityHooksOffer::kKey, false);
        AntigravityHooksOffer::forgetOffer();
        unlink(gHooks.c_str());
        const int at = dock()->indexOf(gT);
        if (at >= 0) dock()->close(at, false);
        GCHECK(dock()->count() >= 1);
        if (gHadShell) EnvLock::envSet("SHELL", gOldShell.c_str(), TRUE);
        else EnvLock::envUnset("SHELL");
        g_remove((gHome + "/.bashrc").c_str());
        MCGuiFocusKeyWindow();
    });
}
