# Roadmap

What is not built yet, roughly ordered by value. Nothing here is needed for
the current version to stand on its own. Last rewritten 2026-11-05; brought
up to date with 1.5.15 and the round-7 fixes on 2026-11-08.

## Not planned

- **A debugger.** Decided against (2026-11-05).
- **Windows.** Not planned unless that is decided; the core is portable C++,
  but there is no Windows front end of any kind.
- **Under consideration, not planned**: editing with others at once.
  Working on another machine's folder from the Mac is stage 8 of the
  shared sessions, below.

## Left to the owner

- **Claude Code's IDE link against a real session.** Built in 1.5.8 (View >
  Claude Code IDE Link) from the protocol as read in Claude Code's and the
  VS Code extension's code, and checked with a WebSocket client of its own
  (and node's, where node is installed); it has not yet been run against a real Claude Code session.
- **Notarization**, once the owner has a paid Apple Developer account;
  `scripts/sign-and-notarize.sh` is ready.
- **Branch protection on main**, with the six CI jobs required, so a branch
  is checked before it lands rather than after.

## Shared sessions (the session host)

SESSION-DESIGN.md's stages (in `.grades/`); `docs/notes/session-host.md`
says what each built and what is left.

| Stage | What | State |
|---|---|---|
| 1 | `Text` and `Document` in the core | Done |
| 2 | `UndoHistory`, on both ports | Done |
| 3 | The session's tabs, sessions and save planner as data | Done |
| 4 | The host in the app's process (4a GTK, 4b the Mac) | Done, behind `editor.session-host` (off by default) |
| 5 | Terminals in the host | Done |
| 6 | `mutible host`, attach, reattach, the host's own backups | Done on both; the default flips later |
| 6b, 8b | The browser's view, read-only and editable | Done (R3 to R7) |
| 7 | Workspace I/O in the host | Started: the tree's listings and file reads (2026-11-18), saving from a headless host's page with the host's dirty state (2026-11-21), the Mac's tabs saving through the host, so a page may save what a Mac window shows (2026-11-21), then GTK's the same way (2026-11-21), the host watching the disk (inotify, FSEvents): a page's tree and Source Control follow it, and a clean document no window has open follows its file, one with unsaved changes marked changed on disk with Reload, on the Mac's in-process host and GTK's too (2026-11-21), and Quick Open and Find in Folder on the page as host reads on workers of the host's own (2026-11-21), then the page's writes: New File, Save As held to the folder, and Replace in Folder with a box per line, open documents edited as one step through the host and other files rewritten on a worker, a file changed since the search left alone (2026-11-21). Next: the windows hearing the host's watching instead of their own, GTK's page with New File and Save As, the listings and the writes on a worker too |
| 8 | The Mac over SSH | Largely done (2026-11-21): `mutible ssh://host/path` opens a Mac window on `mutible host --stdio` run there through the user's own ssh (BatchMode, a clear sentence when ssh would ask something or mutible is missing or too old there), connecting off the main thread with a progress window and Cancel. Its files are read and saved through that host and its terminals run there in the remote's login shell, with the remote's own shell integration (zsh, bash 4.4 or later). The host outlives the connection: a drop keeps the text, the window reconnects by itself and takes up its documents (unsaved text, undo) and terminals (scrollback, running programs). The tree lists the remote folder and follows its disk, and its New File, New Folder, Rename, drags and Delete Permanently are the host's file operations; Quick Open, Find in Folder and Replace in Folder run on the host; an address an open window's folder holds opens in it; pictures, PDFs, media, SQLite, Quick Look and large tables show from copies read through the host. Not over SSH yet: the LaTeX and HTML previews, viewers that write back to a file, Finder drags, Reveal in Finder, the TODO list, ports for the browser pane, and open clean tabs following the remote disk. GTK's window over SSH: session-host.md and linux/HANDOFF.md |
| 9 | Git, language servers, formatters, agents and LaTeX into the host | Started (2026-11-22): git, then language servers. A Mac window over SSH runs its git on the host (FsRead "git", Welcome flag 256, `src/SessionGit`): Source Control's list and the diffs its rows open, stage, unstage and commit (hunks too), Discard (its copy kept as a git object there), the change bars, the tree's git colors and the branch, refreshed by the host's disk notices. Language servers since the second slice (2026-11-22): the host starts a window over SSH's servers there (LspStart, Welcome flag 512, `src/SessionLsp`), found on that machine from the window's settings, and relays their JSON-RPC (LspInput, LspOutput), so completion, hover, diagnostics, definitions and references (opened through the host), rename, code actions, inlay hints, semantic tokens and formatting through the server work as on the Mac; the folder's code consent is kept per host and checked on the host's disk, a missing server names the host with no install bar, the host's disk notices feed didChangeWatchedFiles, and a drop ends the servers there, which start again on reconnecting. The third slice (2026-11-22): fetch, pull, push, Sync and autofetch run on the host too (the same FsRead "git", its allow-list grown to what the panel's Sync runs), with that machine's credentials and never a prompt (a session of its own, no askpass, ssh in batch mode unless the user's GIT_SSH_COMMAND or core.sshCommand says otherwise), a missing credential said plainly with the line that says why; and formatters run outside a server: the host plans Format Document's formatter on its own disk and runs it there in the file's folder (FsRead "format", Welcome flag 1024, `src/SessionFormat`), held to the formatter table's programs, consent kept per host and folder, a missing formatter naming the host with no install commands, format on save included. The review pages (2026-11-28, the Mac catching up with GTK, which had them first): Review Changes, a commit's page, Side by Side and comparisons with HEAD, a revision or the index read the other machine's repository and work tree through the host (the core's `ChangeReview::readUncommitted` with its `readWork` hook); the page's Discard of a block or lines and its conflict choices are written by `git apply` there (Discard keeping the file as a git object first, no Undo Discard), and a clean tab of the file takes the new text; line history blames with the host's git (the core's `LineHistory::assemble`, now the Mac's too) and matches no Claude Code session there. Still refused over SSH, with a note: `mutible diff` and the agents' worktrees (Compare with Main, Apply to Main). GTK's window does servers, formatters, fetch, pull and push, the review pages and line history through the same requests. Next: agents and LaTeX |

## For daily work on the Mac

- **Another browser, driven** (browser.open-in, done 2026-12-20 in two
  halves; `docs/notes/browser.md`, "Pages in another browser" and "Driven
  by AppleScript"). Web addresses go to the app the setting names, and the
  Chromium family is driven by AppleScript: a tab per window reused, a
  local page reloaded there when its files change, a window optionally
  beside mutible's. Left: agents' `mutible page` reads of a page sent out
  (Chrome's `execute javascript`, which policy often turns off, so it
  would be a choice the user makes); Safari's and Arc's dictionaries
  (`WebDrive::chromiumFamily` names the family; Safari's `document` and
  `current tab` would be a second set of scripts); remembering the tabs
  across a restart of mutible. **Linux** (2026-12-21,
  `linux/PARITY.md` 3.11): browser.open-in opens through GIO (the
  default, a name, a desktop file's id or a path); its pane refuses only
  typed addresses and clicked links, and the AppleScript driving
  (`.drive`, `.place`) stays the Mac's.
- **Antigravity as the agent, the rest of the way** (2026-12-20: the
  owner's employer asks for Google's Antigravity CLI, `agy`, for agentic
  work). The first change made the harness a choice (`agent.harness`,
  core `AgentHarness.{h,cpp}`, `docs/notes/agents.md` "Agent harnesses")
  and has agy start tasks and Request a Change, answer the inline agent
  and take @-mentions. The waiting dots came second (`hooks`,
  `AntigravityHooks.{h,cpp}`), the Agents panel's sessions and Evidence
  pages third (`transcripts`, `AntigravitySessions.{h,cpp}` and
  `AgentTranscript::antigravity()`, read from two real agy 1.1.22
  sessions). Left: the plan usage (`planUsage`); what agy's hooks cannot
  say (a permission prompt, a reply that ends by asking) waits on agy: a
  permission event, or Stop carrying the reply (until then the
  transcript, now read, could give the reply); and the shapes no recorded
  session has shown yet (a command that ran, write_to_file, several calls
  in one step, a subagent), to check against a session that has them.
  The Antigravity Conversation pane (option A, `agy acp`, 1.6.1) is done on
  the Mac, 2026-12-21: replies, permission requests with the edit in a
  comparison, context, modes and models, past conversations, coming back
  after a restart, and the dots from the client. Left there: agy calling
  mutible's own tools (decided: not yet), New Agent Task and Request a
  Change in the pane (they stay in the terminal until the pane has been
  used for a while). The GTK port
  has the pane, the agent's process, the conversation and its permission
  requests since 2026-12-22 (`linux/PARITY.md` 3.12), and its part two
  since 2026-12-22 too: context (the selection chip, @, pasted pictures,
  slash commands, Alt+K), past conversations, Open in Conversation, the
  pane after a restart, modes and models, the idle stop
  (`Acp::idleVerdict`), the advance warning, and the dots. Done 2026-12-21: the agent stopped after
  agent.conversation-idle-minutes (30) with nothing to do and resumed on
  the next message, and the pane's own width, kept per window. Worth a look: the
  same protocol for the inline agent, which might give a read-only run
  that print mode does not.

- **One text storage per tab** (M). The window has one text view and swaps
  each tab's text into it, so a switch colors and lays out the file again.
  A long tab shown again far down already lays out only its place and fills
  in the lines above it in idle time, and large-file mode lays out only what
  is shown.
- **A line of millions of characters.** A keystroke in a 5,000,000-character
  line costs about 0.35 s, all of it TextKit typesetting the paragraph again;
  mutible's own work on it is a few characters. It would need a view that
  lays out only the visible part of a line.
- **The command registry's fixed keys.** The keys the editor and terminal
  handle themselves (the editor's Command arrows, the terminal's Command
  arrows and prompt keys, the tree's Space) are listed in keys.conf but
  cannot be changed yet.
- **Running notebook cells.** Notebooks are rendered read-only from their
  saved outputs; there is no kernel.
- **The data viewers**: sorting and filtering in the CSV table, and SQLite
  results past the first 1,000 rows.
- **Line mode in the terminal.** Kept as a fallback after the grid terminal
  became the default in 1.5.5; decide whether to drop it. Its log still
  ignores multi-line progress bars that redraw with cursor-up.

## Editor and language servers

- Highlighting: Swift's `#"..."#` and `\(...)`, string templates in Kotlin,
  Scala, Dart and C#, Groovy's slashy strings, a block comment across lines
  inside a JavaScript template field, and a regex at the start of a line
  that continues a division. The worst case of incremental highlighting
  (typing `/*` at the top of a huge file) could color the visible part
  first and the rest in idle time, as the GTK port already does.
- Broader, more correct highlighting would mean tree-sitter, the one place a
  dependency might be weighed.
- Terminal: other shells run without the shell integration's marks: fish
  everywhere, and bash in the Mac's own terminals (Linux's
  `linux/resources/mutible-bash-integration.bash` could go in the Mac's
  bundle too; a Mac window over SSH already runs it on the other machine).
- Settings: the terminal's ANSI palette as keys; the find bar and Find in
  Folder follow the theme but have no keys of their own, and the hints
  overlay still uses fixed colors.

## LaTeX

- Add a table row the way a list entry is added now (the column count and
  the `&` separators are already in reach of `LatexDoc`).
- Click the page to move the cursor to that line in the source view (the
  other way, Show Line in PDF, is built).
- Text a macro prints (`\newcommand{\company}{Initech}`) is refused when
  clicked, because it is not where it appears. Offering the macro's
  definition instead would make it editable, with a note that every use
  changes. Section, page and list numbers stay refused.
- Tables read back from the PDF column by column, so a click in a table
  leans on SyncTeX's line alone; the cell's `&` position in the row would pin
  it down.

## Math in Markdown

The Mac typesets a page's formulas with tectonic; Linux and Android show the
TeX.

- **Linux**: the same design. `src/MathTex` is shared and tested; the port
  needs the run (a `GSubprocess` on a worker, as its LaTeX preview runs
  tectonic), a cache like the Mac's, and poppler to draw the pages, tinted
  with cairo's IN operator, as child anchors or paintables on the baseline.
- **Android**: tectonic in Termux, as the LaTeX preview already runs it, with
  `PdfRenderer` drawing the pages tinted with a `PorterDuff` SRC_IN filter,
  as `ReplacementSpan`s on the baseline.
- Copying a typeset formula should copy its TeX, not an attachment.
- `\color` inside a formula is drawn in the text's color, since the page is
  tinted whole.

## Media

- Zoom and scroll for large images, and a checkerboard behind transparency,
  on the Mac. Linux zooms PDFs and the LaTeX preview but not images.

## Linux parity

The GTK port has the editor, tree, terminal (VTE), browser, Markdown and LaTeX
previews, language servers, source control and media. Almost everything the
Mac gained from 1.5.0 on is still missing. `linux/PARITY.md` is the plan, in
stages, and says what is done. Blur is not possible on GNOME: GTK 4 has no API
for it and Mutter offers no Wayland blur protocol; KDE Plasma has its own,
untried.

Real key presses and a person's eyes on the Linux-only pieces are listed in
`BUILD-LINUX.md` under "Not verified".

The agent harness and Antigravity (2026-12-21, `linux/PARITY.md` 3.10):
the GTK port's inline agent and its tasks follow agent.harness and
agent.command, with Antigravity's read-only rules; the Agents panel lists
agy's sessions with their Evidence, plan usage shows agy's figures, and a
bar offers agy's hook. Still to do there: New Agent Task, Request a
Change and @-mentions (Linux has none for Claude Code either), the hooks'
menu items and the Agents panel's hooks line, hiding the Claude Code IDE
Link item under Antigravity. The Antigravity Conversation pane is done
(3.12: the pane, the agent's process, the conversation, and answering
permission requests, on Ctrl+Alt+I, with Show Hover moved to
Ctrl+Alt+Shift+I; part two, December 2026: context,
modes and models, past conversations, the idle stop, and the dots).

## Android parity

The Kotlin app (`android/README.md`) has the file list, editor, Markdown
preview, images, PDFs, video and audio, source control, a browser, and a
terminal on Termux's bash, with language servers and the LaTeX preview in
Termux. Still to do:

- project search, comment toggling, PDFs past the first page, zoom for
  large images, and scrollback in the terminal (the shared screen keeps
  scrollback, which the port leaves off);
- the same Mac features as for Linux, where they make sense on a phone;
- F-Droid.

## Distribution

- A GitHub Action that runs `scripts/release.sh` on a tag.
- A CI job that builds the Debian package in an ubuntu:26.04 container, so
  a package that fails on Launchpad fails before the upload (ppa.sh now
  waits for Launchpad's result and fails loudly, but only after uploading).
