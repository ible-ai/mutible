# The UI map

Area notes moved out of `CLAUDE.md` (see its "Area notes" list). The text
below is as it stood there; section names quoted in it ("see ...") are
found through that list.

## UI map (read this before UI work)

```
container (PanelHost, laid out by hand in layoutContainer)
├── blurView (NSVisualEffectView)                 window.blur
├── titlebarView + titleLabel                     with a custom title bar
├── NSSplitView (vertical)                        sidebar | right pane
│   ├── sidebarHost (MCSidebarHost)               the sidebar, for the window's life
│   │   ├── iconBar (MCSidebarIconBar)            top, 28 pt: the panels' icons
│   │   └── content: treeScroll → ClickOutline    file tree, MCTreeCell rows,
│   │       a Worktrees node first; or MCGitPanel (Shift+Cmd+G), the Agents
│   │       panel (Shift+Cmd+A) or MCProcessesPanel (Shift+Cmd+J), swapped
│   │       in by sidebarShowPanelView: (was the split's replaceSubview:)
│   └── rightArea (PanelHost, relayoutRightArea)
│       ├── changeBar (MCChangeBar)                Request a Change, top, over all
│       ├── tabStrip (MCTabStrip)                  top of the editor's side
│       ├── split: the other group's strip, MCEditorMirror and a vertical
│       │   DragBar beside the focused group, which holds all below
│       ├── installBar (MCInstallBar)              under the strip
│       ├── emptyLabel                             no file open
│       ├── editorScroll → CodeTextView            over MCSourceStorage, with
│       │   MCLineGutter (vertical ruler), the MCEditorFind bar at top
│       │   right, agent notes and the MCAgentBar over the text
│       ├── or in the editor's slot: LatexView, image, PDFView, AVPlayerView,
│       │   diffScroll, CompareView, Quick Look, CSV table, SqliteView,
│       │   an EditorPage (Evidence, a worktree's changes)
│       ├── JSON outline                           right of the text
│       ├── MCMarkdownSidePreview                  a Markdown page right of
│       │   its source (Ctrl+Cmd+V), a vertical DragBar between
│       ├── browser (BrowserView)                  right of the editor: its
│       │   MCTabStrip of pages, +, the toolbar, the pages (one per live tab,
│       │   the agent page)
│       ├── problemsPanel (MCProblemsPanel)        above the terminal
│       ├── terminalPanel (MCTerminalPanel)        bottom, full width: strip,
│       │   +, ◫, TerminalViews side by side, MCTerminalFindBar
│       ├── browserDivider (DragBar, vertical)
│       └── termDivider (DragBar)                  kept topmost
├── status bar                                    the branch (StatusBranchItem),
│                                                 Saved..., settings and keys
│                                                 errors, problem counts, server
│                                                 item, ↻ restart, hints key
├── hintsPanel                                    Shift+Cmd+H
└── MCPaletteOverlay                              while the palette is open
```

- Colors come from `Settings` (defaults are VS Code Dark Modern's). Each view has an
  `applySettings`, run at startup and on `MCSettingsDidChangeNotification`,
  that recolors what is on screen (editor re-highlights, Markdown re-renders
  keeping scroll, terminal text marked `MCTerminalDefaultForeground` follows).
  A new setting goes in `Settings.cpp` (a row of `keyTable()`, `MC_KEY(key,
  Word | CommandLine | Path, isColor, body)`, which says how far its value
  runs on the line and applies it; only a family matched by prefix, such as
  `lsp.*` or a surface's `.background`, is code in `apply()`), its default,
  the commented `defaultFileText` (`settings:key-table` fails on a row it
  lacks) and the view's `applySettings`. Per-language blocks are not done. Still inline hex (`Hex`, `THex`, `SHex`): accents #4EA1F7,
  muted #9D9D9D (Dark Modern's descriptionForeground; #9CA3AF, Tailwind's gray-400,
  until 2026-11-14, and still in linux/src and Android), dividers #333333,
  the hints overlay, terminal panel messages,
  the git panel, the developer amber #E8A33D, the test lane's pass
  #73C991 and failure #F14C4C (VS Code's testing.iconPassed and
  iconFailed), the ANSI
  palette in `TermColor::rgb()`; `linux/src/Palette.h` mirrors the defaults.
  The find bar and Find in Folder take a palette per theme
  (`FindWidget.mm`, `PaletteFor`), not keys of their own, and so do the
  language server's popups by the caret (`PopupStyle`, LspShared.h;
  `docs/notes/lsp.md`), read at each showing.
- **The sidebar's icons** (2026-11-19, round 9: Source Control, Agents
  and Processes had no visible way in; `SidebarIcons.{h,mm}`,
  `EditorController+SidebarIcons.mm`, the `sidebar_icons` suite): the
  split view's first subview is always `sidebarHost`, which lays out by
  hand its row of icons (top) and the panel on show (`content`); code
  that took `splitView.subviews.firstObject` as the sidebar still gets its
  width. Each toggle (`toggleSourceControl:`, `toggleAgents:`,
  `toggleProcesses:`) shows its view through `sidebarShowPanelView:` and
  calls `sidebarIconsUpdate`, which marks the icon and sets the tips (keys
  from keys.conf) and badges: Source Control's from the tree's git status
  (`MCTreeGitColors changeCount`, the core's `Decorations::changeCount`;
  the tree's `onChange` calls it, so no git runs for it), Agents' dot from
  `MCTerminalAttention` over the window's terminals (its notification),
  Processes' from `Procs::countServers` over `viewForWindow:` at each
  monitor look (10 s), only while the row shows. The row paints the
  sidebar color once as a layer color, and hides when the host is under a
  point wide (Cmd+B; its buttons would draw past a 0-wide host, which does
  not clip) or with workbench.sidebar-icons = off. The icons refuse the
  keyboard; a click on the one on show is `focusTree:`. The File Tree's
  tip has no key: Cmd+0 focuses whatever panel shows. **GTK** (2026-11-20,
  `linux/HANDOFF.md` item 125): the core's `SidebarPanels.h` holds the
  names, toggles' ids, tips, badge text and what a click does for both;
  `linux/src/SidebarIcons.{h,cpp}` draws the row (symbolic icons from the
  theme, the first name it has), main.cpp's `makeSidebar` puts it over the
  panels' stack in `sidebarHost`, which the layout shows and hides as the
  sidebar, and the stack's `notify::visible-child` updates it.
- The window always uses `NSWindowStyleMaskFullSizeContentView`;
  `layoutContainer` keeps the split below the title bar with
  `contentLayoutRect`, empty before the window is shown, so `titlebarHeight`
  falls back to frame math (or the split is 0 px tall). With a custom title bar
  (any `titlebar.*` key, or a non-opaque window) `titleLabel` mirrors
  `window.title` via KVO.
- **Translucency**: paint a translucent color once, as a plain layer color.
  `PanelScrollView` draws no scroll or clip background and sizes a layer-backed
  backdrop in `tile`. Traps: a clip view's translucent `backgroundColor`
  renders opaque; NSScrollView never resizes extra subviews (an autoresizing
  backdrop stays 0x0); the backdrop stops where the gutter starts, which paints
  its own. Property checks passed every time; only pixels caught these.
- **Wrapped text keeps its vertical scroll bar** (2026-12-21): a text view
  that wraps has a scroll bar that does not autohide and no horizontal one
  (the editor, `applyWordWrap`; the split editor's other group,
  `setWraps:`; the agents' Evidence and session pages, all under
  non-contiguous layout, the editor in large-file mode). Trap: with scroll
  bars that take room (a mouse, no trackpad; CI's runners;
  `MC_GUI_SCROLLBARS=always`), an autohiding bar came and went with the
  text's height and gave the rows a new width, and under non-contiguous
  layout the new width's height is only what is laid out: the text fit,
  the bar went, the rows widened, the text grew past the pane, the bar came
  back. The other group spun in `drawRect:` for good (split_editor hung),
  and the Evidence page's text could not be scrolled to its commands.
  Overlay scroll bars take no room, so a trackpad never shows it; check
  scroll views with `MC_GUI_SCROLLBARS=always`.
- **Manual frames**, not Auto Layout. Flags: `sidebarCollapsed`,
  `editorHidden`, `terminalVisible`, `browserVisible`, plus NSSplitView's
  collapse of `rightArea`. Position the sidebar divider only after the window
  is on screen and laid out, or it collapses to zero. Cmd+B fought the
  delegate's 160 px minimum; `sidebarCollapsed` lets it drop to 0. Dragging the
  divider far right collapses the right pane (`canCollapseSubview:`, a 5 px
  grab area either side, minimum 150). `relayoutRightArea` re-raises the drag
  bars (the terminal's last) only when out of order, never during a drag,
  counting the agent bar last. Bars take the cursor from a tracking area
  (cursor rects lose to text views) and clear their hover light in
  `viewDidHide`.
- **Editor, browser and terminal**: the top splits into `editorRect` and
  `browserRect` (`browserFraction`, `kMinSideWidth` 150 a side), and every view
  in the editor's slot gets `editorRect`. A bar dragged within 16 points of an
  edge hides that side; the smallest top is the tab strip plus 40 points
  (`kMinTopSlotHeight`). Shift+Cmd+E or the terminal bar at the top sets
  `editorHidden`; `collapseRightAreaIfEmpty`; opening a file, Cmd+1 and the
  preview toggle call `revealEditor`. Cmd+1 focuses what the tab shows
  (`focusActiveDocument`), never a text view hidden behind a viewer. The GTK
  port lays its right side out the same way (November 2026,
  `linux/src/WindowLayout.cpp` over the core's `RightAreaLayout`, which
  follows these rules with a 4 px gap for each bar); a rule changed here
  changes there too.
- **The page never takes the keyboard by itself.** WebKit makes the web view
  first responder whenever the page focuses a field, even hidden. The window is
  an `MCKeyboardWindow`, whose `makeFirstResponder:` asks `MCWebView
  mc_refusesKeyboard` before the current responder resigns (refusing in
  `becomeFirstResponder` left the window first responder). Allowed: a mouse
  down in the page, Tab from the toolbar, a page loaded from the toolbar while
  the keyboard is there; never while hidden. `navigateToString:` clears the
  toolbar allowance. Tab in the address bar goes into the page through the
  field's delegate while the field editor still has the keyboard.
- **The window's title** (2026-11-18, `EditorController+WindowTitle.mm`
  over the core's `WindowTitle.h`, `window-title:*`, checked in
  `daily_work`): the file's path from the window's folder ("prep/a.json —
  mutible"), ~ for home outside it, an untitled tab's name, a diff's or a
  page's name as before, with "● " for unsaved changes and the viewer's
  detail (size, pages, tasks done) after. Since 2026-12-12 (round 13's W:
  eight windows on eight worktrees, all titled "shop dashboard") the
  folder's name follows whatever is shown ("prep/a.json — work — mutible",
  "shop dashboard — ws3 — mutible"; the core's `Input::nameFolder`, the
  Mac's only so far, `window-title:folder`), and the Window menu
  (`NSApp.windowsMenu`: Minimize Cmd+M, Zoom, Bring All to Front, then
  AppKit's row per window) lists them. It is last in the menu bar, so
  Minimize's Cmd+M breaks "Plain keys first" (main.mm) after Problems'
  Shift+Cmd+M; the keymap suite exempts it, as nothing synthesizes Cmd+M.
  On macOS 15 and later AppKit adds its tiling items there (Fill, Center,
  Return to Previous Size) on the Globe key with Control; the GUI
  checks that look for two items on one key read the menus through the
  harness's `MCGuiMenuKeys`, which leaves out items with the Function
  modifier (Fn+Ctrl+R is not Open Recent's Ctrl+R) and, in the Window
  menu, any item whose action is not a registry command's. While the terminal or the
  browser has the keyboard, its title (the active terminal's `title`, the
  page's `pageTitle`) instead; any other pane (the tree, the git panel,
  problems) keeps the document's. It is set by `updateTitle`, by KVO on
  the window's `firstResponder` (context `kWindowTitleFocusContext`,
  removed in dealloc), and by the terminal's and the browser's
  `onTitlesChanged` (their `reloadStrip`), which refresh only while one of
  them has the keyboard. `representedURL` is the file while its path is
  the title (the proxy icon, Cmd+click on the title), nil otherwise. Paths
  are compared with their folders standardized (/private/tmp is /tmp).
  The GTK window is to use the same function.
- **The first click into a window that is not key acts** (2026-12-12,
  round 13; the `first_click` suite), as VS Code's
  `window.clickThroughInactive` does by default: every view a click
  lands on in the editor's and the terminal's areas answers
  `acceptsFirstMouse:` YES (CodeTextView, MCLineGutter, TerminalView,
  its log, the grid, the strips, the drag bars). NSTextView's own answer
  is NO, so a click into another mutible window's text only brought the
  window forward, the caret stayed where it was, and the next keys went
  there. NSButton, NSTableView and NSOutlineView already answer YES; a
  plain NSView answers NO, so a new view that takes clicks says YES.
  NSWindow, not the view, makes a clicked view first responder before
  `mouseDown:` when it accepts it; the suite does that part by hand,
  since no mouse-down reaches a window never on screen.
- **A double-click on the empty title bar** (2026-12-22,
  `TitlebarDoubleClick.{h,mm}`, the `titlebar_double_click` suite) does
  what System Settings > Desktop & Dock > "Double-click a window's title
  bar to" says. The split starts below `contentLayoutRect`, so the bar is
  one strip: `titlebarView` with `titleLabel` over all but its first and
  last 80 points; the sidebar's icon row, the tab strip and the
  terminal's drag bar (editor hidden) are all under it and keep their own
  double-clicks. The editor's window is an `MCTitlebarWindow` (an
  `MCKeyboardWindow`), whose `sendEvent:` takes a left mouse-down with
  clickCount 2 whose hit view is the content's and lets a press drag the
  window (`mouseDownCanMoveWindow`, a control only when a plain label),
  only while `titlebarAppearsTransparent`, and runs the preference as
  AppKit reads it: `AppleActionOnDoubleClick` "Maximize" is
  `performZoom:`, "Minimize" `performMiniaturize:`, "None" nothing, "Fill"
  and any other word the Window menu's Fill (`_zoomFill:`, else Zoom);
  without the key, `AppleMiniaturizeOnDoubleClick`. AppKit registers
  "Maximize", so a Mac where `defaults read -g AppleActionOnDoubleClick`
  finds nothing zooms (macOS 27.2). Trap: AppKit declines to handle the
  double-click of a transparent title bar (`-[NSTitledFrame
  gestureRecognizer:shouldAttemptToRecognizeWithEvent:]` answers NO for
  its double-click recognizer unless the private
  `titlebarHandlesDoubleClickWhenTransparent` is set), and the content's
  views win the bar's hit test there, so with a custom title bar the
  double-click did nothing at all, on the label and on the bare bar
  alike; the system's own bar (no `titlebar.*` key, opaque window) never
  had the bug and is left to AppKit. A mouse-down sent to a window never
  on screen reaches no view, but the window's own `sendEvent:` runs, so
  the suite sends the press there; `performZoom:` does change an
  offscreen window's frame, Minimize and Fill are recorded, not run.
- Window tabbing is off (`setAllowsAutomaticWindowTabbing:NO`, or Cmd+W closes
  a merged group); `window.releasedWhenClosed = NO` (or ARC and the legacy
  release double-free it on close).

## Traps

Each trap's first sentence, in the order it appears above; the whole
text is in place in its section.

- UI map (read this before UI work): Traps: a clip view's translucent `backgroundColor` renders opaque;
- UI map (read this before UI work): the sidebar's icon row would draw past a 0-wide host, which does not clip, so the host hides it under a point wide.
- UI map (read this before UI work): with scroll bars that take room (a mouse, no trackpad; CI's runners; `MC_GUI_SCROLLBARS=always`), an autohiding bar came and went with the text's height and gave the rows a new width, and under non-contiguous layout the new width's height is only what is laid out: the text fit, the bar went, the rows widened, the text grew past the pane, the bar came back.
- UI map (read this before UI work): NSTextView refuses the first mouse, so a click into a window that is not key only brought it forward; CodeTextView says YES.
- UI map (read this before UI work): AppKit declines to handle the double-click of a transparent title bar (`-[NSTitledFrame gestureRecognizer:shouldAttemptToRecognizeWithEvent:]` answers NO for its double-click recognizer unless the private `titlebarHandlesDoubleClickWhenTransparent` is set), and the content's views win the bar's hit test there, so with a custom title bar the double-click did nothing at all, on the label and on the bare bar alike; `MCTitlebarWindow` does it.
