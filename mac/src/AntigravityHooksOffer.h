// AntigravityHooksOffer.h — Objective-C++. The waiting dots for
// Antigravity's CLI (`agy`, or the program agent.command names), offered
// as Claude Code's are (ClaudeHooksOffer.h): its hooks run `mutible notify
// --from-antigravity-hook` (AntigravityHooks.h; hooks from 1.6.37 and
// earlier run --from-agy-hook, still taken), which marks the terminal a
// session runs in.
//   - a bar over the terminals the first time Antigravity starts in one
//     (MCTerminalAntigravityDidStartNotification), once per launch, unless
//     the hook is in already or Not Now was pressed once;
//   - mutible > Install Antigravity Hooks… and Remove Antigravity Hooks…,
//     and the Agents panel's header line while agent.harness is Antigravity.
// Each shows exactly what goes into (or comes out of) agy's hooks file,
// config/hooks.json in agent.antigravity-home (~/.gemini/config/hooks.json
// by default), and writes only on a second yes, through the
// core (a backup first, every hook of the user's kept), then says where it
// wrote. The question says what agy cannot report: it has no event while it
// waits at its own prompt to run a tool, so that wait shows no dot (its
// ask_permission tool, agy 1.6's way of asking for more, does show one).
// This is the one place mutible writes under Antigravity's folder
// (~/.gemini), and only after those two presses.
#import <Cocoa/Cocoa.h>

@class TerminalView;

// agy's hooks file for every workspace: config/hooks.json in
// agent.antigravity-home (Settings::antigravityHome of HOME), so
// ~/.gemini/config/hooks.json by default.
NSString *MCAntigravityHooksPath(void);
// The command the hook runs: `mutible notify --from-antigravity-hook` when `mutible`
// is found (MCFindProgram), else the bundle's launcher by its full path.
NSString *MCAntigravityHooksCommand(void);
// mutible's hook is in the file (or the user turned it off there).
BOOL MCAntigravityHooksInstalled(void);
// What would be added, as JSON; nil when nothing would.
NSString *MCAntigravityHooksPreview(void);

// Install Antigravity Hooks…: the question with what would be added (Add
// the Hook, Cancel), the write, then where it went (or why the file was
// left alone). Sheets on `window` when given. `done` gets YES when the hook
// is in afterwards.
void MCInstallAntigravityHooks(NSWindow *window, void (^done)(BOOL installed));
// Remove Antigravity Hooks…: the question (Remove the Hook, Cancel), a
// backup, the write (or the file removed when only mutible's hook was in
// it), then what happened. `done` gets YES when the hook is still in.
void MCRemoveAntigravityHooks(NSWindow *window, void (^done)(BOOL installed));

// The bar over `terminal`'s panel, if it is to be offered now. Returns
// whether it showed. The notification calls it; tests may too.
BOOL MCOfferAntigravityHooksForTerminal(TerminalView *terminal);
// The bar's key in the install bar's muted list ("antigravity-hooks").
extern NSString *const MCAntigravityHooksOfferKey;
