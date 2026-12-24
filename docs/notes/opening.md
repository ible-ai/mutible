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
  docs/notes/sessions.md. The items, ids and titles, are
  `src/DockItems.h`'s one list; `MCDockItemAction` maps an id to its
  AppDelegate action.
- **The Dock tile plug-in** (2026-12-24, the owner's: "if mutible is not
  yet opened, I don't see the new window, new browser, etc. options";
  `mac/dockplugin/MutibleDockTile.mm`, `src/DockItems.h`,
  `mac/src/DockTile.h`, `dock:*`, `scratch:launch-dock-item`, the
  `pane_windows` suite). macOS asks only a running app for
  `applicationDockMenu:`; for an app that is not running the Dock shows
  its own items, the recent documents, and the menu of the app's Dock
  tile plug-in (AppKit's NSDockTile.h, NSDockTilePlugIn): a bundle in
  `Contents/PlugIns/MutibleDockTile.docktileplugin`, named by Info.plist's
  `NSDockTilePlugIn`, whose principal class (`MutibleDockTilePlugIn`,
  `NSPrincipalClass` in its own Info.plist) answers `-dockMenu` each time
  the menu opens; the Dock puts that menu in front of its own items. Its
  items are `DockItems::kItems`, so the two menus cannot differ (`dock:one-list`
  checks neither spells a title itself, `pane_windows` compares them).
  - The Dock runs third-party plug-ins in
    `com.apple.dock.external.extra.arm64.xpc` (Dock.app's XPCServices),
    whose entitlements (read with `codesign -d --entitlements -`) have no
    app sandbox and `com.apple.security.cs.disable-library-validation`, so
    a plug-in signed with the local certificate or ad hoc loads, and
    NSWorkspace passes it launch arguments (they are ignored only for a
    sandboxed caller, NSWorkspace.h).
  - A pick launches the app bundle the plug-in sits in, three folders up
    from its own bundle (never by bundle id: a build's plug-in launches
    that build), with `NSWorkspace openApplicationAtURL:configuration:`
    (macOS 10.15, below the app's 11), `arguments` `--dock-item <id>` and
    `allowsRunningApplicationSubstitution` NO. Launch arguments were
    chosen over an Apple event (`NSWorkspaceOpenConfiguration.appleEvent`,
    which also reaches a running app) because a custom event would need its
    handler installed before AppKit's first event and might raise the
    Automation consent prompt, and over a URL scheme because a `mutible:`
    scheme is a door any web page could knock on; arguments are what
    `open -a Mutible --args` uses and need neither.
  - The app reads them in `applicationDidFinishLaunching:` through
    `DockItems::fromArguments` (exactly `--dock-item <id>`; anything
    starting with `--dock-item` is never a path, and an id it lacks is a
    launch with nothing named). `openWindowsForLaunchWithDockItem:` asks
    `windowsForLaunchNewScratch:dockItem:`, whose `Scratch::planLaunch`
    brings back only the windows with unsaved changes, whatever
    window.on-launch says, and makes no temporary workspace; then the
    item's action opens its window in front (`openDockItem:`). Request a
    Change's restart record is not used by such a launch, and
    `reopenFoldersWithBackups` runs after it as after any launch.
  - Arguments reach only a new process. While mutible runs, the Dock
    shows the app's own menu, and the plug-in's `-dockMenu` returns nil
    for its own app running (`NSRunningApplication` matched by bundle URL),
    so the items never show twice. Should the app start while the
    plug-in's menu is open (another way), a pick posts the distributed
    notification `ai.ible.mutible.dock-item` (object: the app bundle's
    path; userInfo `item`), which AppDelegate (`dockItemNotified:`) takes
    only when the path is its own bundle's, then activates that app.
  - Recent folders are not repeated in the plug-in: the Dock lists
    NSDocumentController's recents (the folders RecentFolders.mm notes)
    for a closed app by itself, below the plug-in's menu, as it did before.
  - Build: the Makefile compiles it with the app's flags (`-bundle`,
    Cocoa only, no core objects: DockItems.h is header only) into
    `build/MutibleDockTile.docktileplugin` (where `pane_windows` loads it),
    stamps the app's version and minimum macOS into its Info.plist, copies
    it into the bundle, and signs it with the app's identity before the
    app (inside out); `codesign --verify --deep --strict` passes.
    `scripts/check-minos.sh` checks its minos and Info.plist, and CI's
    release check, `ci-local.sh` and `release.sh` check the zip holds it.

## Traps

- **The Dock loads the plug-in only at login or when the icon is added to
  the Dock** (NSDockTile.h). A first install, or the first upgrade to a
  mutible that has it, shows the items with mutible closed only after a
  log out and in, or `killall Dock`; upgrades after that replace the bundle
  the Dock already knows. Only the owner can check this on the real Dock:
  never `killall Dock`, `open` or `lsregister` a build from a session.
- **Two copies of mutible in the Dock may share one plug-in class.** Both
  plug-ins' principal class is `MutibleDockTilePlugIn`; if the Dock hosts
  both in one process, the first loaded wins and its bundle path is the
  one launched. Seen in no test; a build is rarely in the Dock beside the
  Homebrew copy.
- **The plug-in's menu must stay alive** while the Dock shows it
  (NSDockTile.h): it is kept in a strong property, or its picks are
  dropped.
