# Opening from Finder, the Dock and the command line

Area notes moved out of `CLAUDE.md` (see its "Area notes" list). The text
below is as it stood there; section names quoted in it ("see ...") are
found through that list.

## Opening from Finder, the Dock and the command line (Mac)

- **Info.plist** `CFBundleDocumentTypes`, all Alternate with no
  `NSDocumentClass`: text and source UTIs, Markdown
  (`net.daringfireball.markdown`, also imported), the exact image, video and
  audio UTIs shown (not `public.image` or `public.movie`), PDF,
  `public.folder`, Office, iWork, OpenDocument and SQLite, and by extension
  TeX, Go, Rust, TOML, conf, ini, tsx and `.ts` (macOS types it as MPEG-2
  video). No `public.data` (VS Code has none either). Where nothing else claims
  a type (.conf, .bib) mutible is the double-click app anyway.
- Open With, double-click and Dock drops arrive as odoc events at
  `application:openURLs:`: folders first (a window on it, else a new one), then
  each file to the window with the innermost root holding it, else the window
  in front (a new window only with none open); paths compared resolved and
  respelled from the window's root; `showFile:` opens hidden dotfiles too.
  A file shown that way, or named on the command line, gets the keyboard
  (`focusActiveDocument`; a new window had left it in the tree), and any
  text put whole into the editor (`displaySourceEditable`) starts with the
  caret at 1:1, since NSTextView leaves it at the end of a replaced text
  (2026-11-16; a tab shown again gets its own place back after).
  `applicationShouldOpenUntitledFile:` returns NO.
- Launch Services delivers the open between will- and didFinishLaunching, so
  setup is in `applicationWillFinishLaunching:`, and didFinishLaunching opens
  no window of its own when one exists and argv is empty (a Finder launch has /
  as cwd); with none and argv empty it opens what `window.on-launch` says
  (`openWindowsForLaunch`: a new temporary workspace by default, the last
  run's windows with `restore`, the front one with `last`, windows with
  unsaved changes always; docs/notes/sessions.md, "Temporary
  workspaces"), else opens the cwd (`openWindowForLaunchIn:`),
  and when that is / (every Dock, Finder and `open` launch: launchd's) an
  empty window instead (2026-12-12, round 13's dry runs: a first launch
  opened a window on /, the tree listed the disk's top, its terminals and
  the inline agent's hand-off to Claude Code started in /, and the window
  watched the whole disk). The core's `toRestore` never brings back a
  window on / (the record such a launch left). A Dock click with no window
  at all opens an empty one (`applicationShouldHandleReopen:`); with a
  minimized one AppKit brings it back. A terminal whose folder is gone
  starts at home, not /. Still unexplained from the dry runs: the first
  window showed only after a second Dock click, and Cmd+O did nothing
  visible (a first launch that took a minute, in a VM; possibly the
  window opening behind while the app was not yet active). `main()` registers `NSTreatUnknownArgumentsAsOpen` NO, so argv goes
  through the argv code only.
- **The Dock icon's menu** (2026-11-14, RecentFolders.mm): the recent
  folders go to `NSDocumentController noteNewRecentDocumentURL:` as well as
  mutible's own list, so the Dock lists them with mutible closed too (a
  folder URL is taken because Info.plist claims public.folder; checked in
  the real bundle). A pick arrives as an odoc at `application:openURLs:`.
  `applicationDockMenu:` adds New Window (an empty window, docs/notes/sessions.md)
  and Open Folder…
  (`openFolderInNewWindow:`, mutible's folder picker over the window in
  front, then `openURLs:`; the window in front keeps its folder; see "The
  palette, symbols and Go Back"). The first launch seeds the Dock's list from
  the stored folders when it is empty; Clear Recently Opened clears both.
  How the Dock shows it needs the owner's eyes.
- The launcher (`scripts/mutible-launcher`, `Contents/Resources/mutible`):
  paths go to a running app with `open -b ai.ible.mutible`, else `open -a`
  its own bundle (VS Code's `code` rules); `-r` writes a request file to
  `$TMPDIR/Mutible-open/*.mutible-open` (read by `MCTakeOpenRequest` only
  from the app's own temporary folder), as do web addresses (mode "web")
  and `ssh://` addresses (mode "ssh", stage 8: each opens a window on that
  machine's `mutible host --stdio` through `openRemoteAddress:`;
  docs/notes/session-host.md, "The Mac over SSH"); `-n` runs the binary detached;
  on Linux an `ssh://` argument goes to `handleCommandLine`, which connects
  (`SessionLink::connectRemote`, off the main loop's blocking) and opens a window on it
  (docs/notes/session-host.md, "The GTK port over SSH");
  an `ssh://` address goes as a local path does (2026-11-21): a file
  that an open remote window's folder on the same machine and account
  holds (`Shared::sshMachineKey`) opens in the innermost such window,
  through its host, a missing one in an existing folder as a new untitled
  tab, and a window's own folder brings it to front; "holds" is the
  window's host's answer (FsRead "locate": the remote's `~` and real
  places, never the Mac's disk or the address's spelling); else a new
  window on the address's folder (a file's own folder), as before;
  "running" is `ps -axo comm=` ending in `/Mutible` (pgrep found nothing from
  Claude Code's shell); `MUTIBLE_LAUNCHER_DRYRUN=1` prints the command.
- **Never `lsregister` or `open` a build in the repo or a worktree**: Finder
  then offers that copy too. Check claims with a renamed copy registered
  outside /private/tmp (Launch Services ignores apps there), asked with
  `LSCopyApplicationURLsForURL`, then unregistered; send odoc events offscreen
  through `NSAppleEventManager dispatchRawAppleEvent:`.

- **The Dock icon's menu** (`MCDockMenu`, RecentFolders.mm): New Window,
  New Terminal Window, New Browser Window, New File Explorer Window,
  Agents Dashboard, Open Folder…, then the Dock's own recent folders
  (2026-12-23; AppDelegate's `newTerminalWindow:`, `newBrowserWindow:`,
  `newFileExplorerWindow:`, `showAgentsDashboard:`; the same four in the
  File menu and the registry, keyless). The windows of one pane are in
  docs/notes/sessions.md.

## Traps

None recorded under a "Trap" label; read the sections above.
