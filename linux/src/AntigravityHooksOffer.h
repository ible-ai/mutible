// AntigravityHooksOffer.h — the Mac's AntigravityHooksOffer.{h,mm} (mac/src),
// as far as the GTK port has a home for it: the bar. The waiting dots
// (TerminalAttention.h) for Antigravity's CLI (`agy`, or the program
// agent.command names) need a hook of its own in agy's hooks file that runs
// `mutible notify --from-antigravity-hook` (AntigravityHooks.h); this is
// where the app offers it, as ClaudeHooksOffer.h offers Claude Code's:
//   - a bar over the terminals the first time Antigravity starts in one
//     (Terminal::onAntigravityStarted), once per launch, unless the hook is
//     in already or Not Now was pressed once (kept as the install bar's
//     Don't Show Again, ConsentBar::installMuted, under the key
//     "antigravity-hooks").
// Turn On… shows exactly what goes into agy's hooks file, config/hooks.json
// in agent.antigravity-home (~/.gemini/config/hooks.json by default), and
// writes only on a second yes, through the core's AntigravityHooks::install
// (a backup of the file first, every hook of the user's kept), then says
// where it wrote. The question says what agy cannot report: it has no event
// while it waits at its own prompt to run a tool. This is the one place the
// GTK app writes under Antigravity's folder, and only after those two
// presses. The Mac's menu items (Install and Remove Antigravity Hooks…) and
// the Agents panel's line have no GTK home yet (linux/PARITY.md), as Claude
// Code's have none.
#pragma once

#include <gtk/gtk.h>

#include <functional>
#include <string>

namespace AntigravityHooksOffer {

// The key in the install bar's muted list.
extern const char* const kKey;

// agy's hooks file: config/hooks.json in agent.antigravity-home
// (AgentModel::antigravityHome), ~/.gemini/config/hooks.json by default.
std::string hooksPath();
// The command the hook runs: `mutible notify --from-antigravity-hook` when
// `mutible` is on the PATH, else this program by its full path.
std::string command();
// mutible's hook is in the file (or the user turned it off there).
bool installed();

// The question (what would be added, as JSON; Add the Hook, Cancel), then
// the write, then where it went (or why the file was left alone). `done`
// gets true when the hook is in afterwards (written now or already there).
void ask(GtkWindow* parent, std::function<void(bool installed)> done);

// The bar, when it is to be offered now (not muted, not installed, not
// offered yet this launch); nullptr otherwise. `gone` is called when the bar
// should be taken out (Turn On… finished with the hook in, Not Now, ×);
// `shown` says one is up in this window already.
GtkWidget* takeBar(GtkWindow* parent, bool shown, std::function<void()> gone);

// For checks: the offer may be made again this launch.
void forgetOffer();

}  // namespace AntigravityHooksOffer
