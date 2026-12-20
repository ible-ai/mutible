// AtMention.h — Edit > Insert @-Mention in Claude Code (Option+K and
// Option+Cmd+K, the Claude Code extension's keys; also in the editor's
// right-click menu): names the file and the line at the cursor, or the
// selected lines, in Claude Code's prompt, so a request such as "look at
// line 42 and ..." needs no path typed by hand. A Markdown or LaTeX preview
// names the file alone.
//
// Where it goes, the first that applies:
//   1. Claude Code in this window's terminals, the one typed into last
//      (TerminalView runsClaudeCode, lastTypedAt), joined to the window's
//      IDE link (agent.ide-link; its pid descends from that terminal's
//      shell): the link's at_mentioned, as the VS Code extension's Insert
//      At-Mentioned sends it, and Claude Code writes the mention itself.
//   2. That terminal, not joined: the mention typed into its prompt as a
//      paste (" @src/a.ts#L42 ", IdeLink::mentionText, relative to the
//      terminal's folder), which Claude Code reads as it reads a typed one.
//   3. No Claude Code in the terminals, but one joined through the link
//      (started in another terminal app): at_mentioned to the one that
//      joined last.
// In 1 and 2 the terminal is shown with the keyboard in it, to go on
// typing the request; in 3 the keyboard stays. With none of these, the
// mention is put on the clipboard and the status bar says so. Either way
// the status bar shows the mention.
//
// With Antigravity the harness (agent.harness, AgentHarness.h), which has
// no IDE link: 2 alone, into the terminal running `agy` typed into last
// (TerminalView runsAntigravity), as agy's prompt reads a mention
// (" @src/a.ts (line 42) ", IdeLink::mentionText(kind, ...)); else the
// clipboard.
#import <Cocoa/Cocoa.h>

@class EditorController;

void MCInsertAtMention(EditorController *controller);
