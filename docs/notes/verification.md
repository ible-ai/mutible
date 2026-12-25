# Verification detail

Area notes moved out of `CLAUDE.md` (see its "Area notes" list). The text
below is as it stood there; section names quoted in it ("see ...") are
found through that list.

## Verification reality (important) (the rest)

(Moved from CLAUDE.md's "Verification reality (important)".)

- **What a suite leaves** (2026-11-14, both harnesses): the runner
  compares the world as each suite starts and ends (editor windows,
  sheets, terminals, settings.conf, keys.conf, the zooms, Show Hidden
  Files, the tree's columns, a key window left pinned, alert answers
  left unused; on GTK app windows, a window on top, terminal tabs, the
  two files, a pin) and prints `LEAK [suite]`, naming the suite that
  left it rather than the one that later fails (daily_work's pinned key
  window failed five git suites on CI). It fails that suite and puts
  back what it can (the pin, the answers). The two files are the
  harness's to put back between suites, and so are the terminals a suite
  opened and left (closed unasked, 2026-11-18, after control, which
  counts its terminals from none, failed in every soak round behind
  run_file, terminal_vt or daily_work): `LEFT [suite]`, a warning, so a
  suite needs no step to undo its settings or close its shells, and no
  suite may count on a terminal an earlier one left. A browser pane or agent page shown or hidden in any window is
  a LEFT line too (2026-11-17, after control's agent page narrowed
  markdown_side_sync's editor), until the suites that leave one close
  it; then it can be a LEAK. On GTK, Find in Folder's scope, files to
  include and exclude and options are a LEFT line too (2026-11-19), put
  back by `MCGuiResetFolderSearch`, which a suite that searched calls
  before it ends, and so is the project folder left a git repository
  (2026-11-19: agents' git init, worktree and branches), removed by
  `MCGuiRemoveProjectRepository` with the worktrees git lists inside it,
  which a suite that made it one calls before it ends. A browser pane
  left on show is a LEFT line on GTK too (2026-11-19, after browser_tabs
  left one and tab_strip's row was half as wide), hidden as View >
  Toggle Browser hides it, and so is an agent page left open
  (2026-11-20, after terminal_splits' `split --right browse` left one
  and browser_pages, which checks `page --text` with none, failed
  behind it), closed. The suites that left either (browser_tabs,
  browser_pages, browser_find, bookmark_save, bookmark_menu, bookmarks,
  terminal_splits) put them back as they end (`MCGuiHideBrowserPane`).
  On the Mac a tab left unsaved, or on a file no longer on disk, in any
  window is a LEFT line too (2026-11-21), closed unasked before the
  settings check, so a write its close makes is put back: the next
  suite's Close All asked about symbols' deleted renamed.txt
  (organize_on_save counts the alerts its close shows), and
  swatch_escape's settings tab, its last color pick's save (0.15 s
  later) still waiting, was saved over lsp_watch's settings at its
  first tab switch, turning language servers off. A suite that leaves a
  tab unsaved, or deletes a file a tab holds, closes the tab itself.
  A process of the run's world running on its own is a LEAK too
  (2026-12-22): one whose arguments name the scratch folder or whose
  environment carries the run's MC_GUI_SCRATCH, no longer under the run
  (started detached, or its parent gone), still there two seconds after
  the suite's end; it is ended (SIGTERM, then SIGKILL two seconds later).
  A lasting host over SSH is the one such process the app starts, so
  remote_ssh waits for its hosts to idle out before it ends
  (`MCGuiProcessesOnTheirOwn`). Once the run is over, however it ended (a
  failure, a signal the run took, or SIGTERM, SIGINT or SIGHUP to the
  first stage, which passes it on to the run), the first stage lists and
  ends whatever of the world still runs (`guitest: N process(es) of the
  run's world still running, ended`), said, not failed (the app's `_exit`
  leaves its servers' ends to it), and removes the world of a run a
  signal ended. Only SIGKILL to the first stage escapes it.
  `MC_GUI_LEAKS=note` prints and changes nothing; "_" suites
  are skipped. A failed check with `MC_GUI_SNAPSHOTS` set leaves a
  picture of the test window (the first ten); CI keeps them as an
  artifact, a folder per half.
- **What a suite needs, it sets up** (2026-11-19, GTK `preview_tabs`,
  which failed in all three rounds of that day's soak). Trap: in CI's
  order a suite runs after the same few suites every time, so it can
  pass for months on what they happen to leave and fail in every
  shuffled order. preview_tabs ran sixth in CI's order, with the
  project nearly empty, and found its tree rows by name among the rows
  on screen; after 28 to 74 other suites, the folders they had opened
  in the tree put p-a.txt far below the tree's last row, and its Find
  in Folder still had replace_in_folder's (or latin1_files') scope and
  files to include, so "needle" found nothing. A suite finds a tree row
  by its path, brought into view (`MCGuiBringTreeRow`, then
  `MCGuiTreeRow`), and sets every part of a shared panel it relies on
  (`MCGuiResetFolderSearch`, then its own scope) rather than counting on
  a new window's; the LEFT lines name only what the harness looks at.
  What a suite makes in the shared project it takes away: agents left
  the project a git repository, with a worktree under .claude, so in
  later suites every tree row was "Untracked (git)" with a tooltip and a
  Worktrees node sat at the tree's top; it now removes the repository,
  the worktree and its files, and waits until the tree has neither.
  Lists that only grow count too (2026-11-21, Mac `daily_work`): File >
  Open Recent keeps the 20 most recent folders, and the window the
  suites share was opened first, so a suite run 62nd found its folder
  gone from the list; a check of a window's folder there opens a window
  of its own.
- **A tooltip takes the next click** (2026-11-19, GTK, soak #127). Trap:
  GTK shows a widget's tooltip just below a resting pointer, as an X
  window of its own over the app's, and XTest's pointer jumps where a
  hand's would pass through the row first and put the tooltip away.
  preview_tabs' click on p-a left p-a's "Untracked (git)" up over p-b,
  and its click on p-b landed on the tooltip: the tree saw no press, and
  every later click on a row went the same way. `MCGuiOnScreen` cannot
  see it (it asks GTK what its own window draws there). The harness
  hides a tooltip of the app's that X has over the point before any
  click, press, drag or wheel goes there (`uncover` in Input.cpp), with
  a note ("a tooltip (...) over the point to click, hidden first");
  anything else over the point is left for the check to see.
- **An in-app drop leaves GDK's user time days ahead** (2026-11-20,
  GTK 4.22, soak #127). Trap: GTK 4.22's X11 drag sends its XdndDrop
  with no real time (GdkDrag's "drop-performed" signal carries no
  argument, and the X11 handler takes the time as one; GTK's main
  branch keeps the release's time), and the drop target, the app itself
  for a tree row dragged onto the editor or the terminal, takes the
  register's leftover as the user's latest time. GDK keeps only a later
  one, so in about half the drops it stays ahead of the X server's
  clock, and every `gtk_window_present` after it asks for the X focus
  with a time X ignores: the window is raised without the keyboard.
  After `tree_drags`, `preview_tabs`' slow double-click on a Find in
  Folder result left the keyboard in that window (the second press never
  reached the list) and `replace_in_folder`'s editor window stayed
  inactive, in about one run of four. `tree_drags` puts the time back
  as it ends (`MCGuiPutBackUserTime`, Input.cpp: a quarter of X's clock
  at a time, then the server's), and the harness says
  "left GDK's user time ahead of the X server's" as a LEFT line, and
  puts it back, after any suite that leaves it so.
- **A blinking caret draws the view every frame** (2026-11-20, GTK).
  Trap: GTK 4's caret fades in and out, so while a focused text view's
  caret blinks (the first ten seconds after a focus change or a key) the
  view is drawn every frame, and a wait for a draw count to stand still
  (`MCGuiWaitQuiet` on `notesDrawn`, `drawCount`) never sees it stand
  still. `large_file`'s "drawn" after the 300,000-character line timed
  out on every local run once `MCGuiSetKeyWindow(nullptr)` gave the
  window back the X focus (#278); before that the window was inactive
  and nothing blinked. The harness turns `gtk-cursor-blink` off for the
  whole run (Harness.cpp, `startWhenWindowIsUp`); `multicaret_perf`
  had turned it off for its own measure, which the blink cost 500 ms a
  key.
- **A long run on a loaded machine** (2026-11-19, GTK, soak #127, round
  2's order replayed beside three other agents' builds). Traps, each a
  wait that held only on a quiet machine:
  - GDK hands the window one X event a turn of the main loop, so a wait
    on the first effect of `MCGuiType("mine ")` (the tab dirty) can pass
    with "ne " still to come, and the next step's tab gets them
    (auto_save's other.txt read "one other.txt"). Wait for all of it.
  - A window's VTE has its 80 x 24 grid until GTK first lays the window
    out, and its shell can start before that (host_wrap read 80 x 24 as
    the view's grid). Wait for the grid its frame holds.
  - Work the main thread does itself (GTK laying out 470,000 lines) is
    bounded by its CPU time, not the clock: `MCGuiWaitCpu(what, cpu,
    wall)` fails after `cpu` seconds of the main thread's CPU, the clock's
    `wall` only ending a wait nothing moves. large_file's layout took 13
    to 44 s of CPU and 14 to 470 s of the clock. The editor's settling
    (`settleOnPlace`, `settleOnCaret`) has limits of the clock of its own
    (three minutes, a second without growth): with eight busy loops on
    one core it ended early and the place was lost, still open.
  - "The main thread idle" as its CPU standing still for half a second
    (`MCGuiWaitQuiet` over `MCGuiThreadCpuMs() / 20`) never comes while a
    text view with the keyboard blinks its caret: GTK 4 fades it, at 60
    frames a second, for 10 s after the last key (20 to 85 ms of CPU a
    second here), and a loaded machine makes each frame dearer
    (gutter_typing, after fifty suites). Wait for what the idle time was
    for (gutter_typing: the last line colored).
  - A tab a suite leaves open costs every later suite: word_wrap's
    300,001-line file took over a second of the main thread each time a
    later suite's settings were put back. Close what you open.
- **Two harnesses at once** (2026-11-17, CI's halves): each process makes
  its own world, so nothing a suite touches is shared. Mac: `/tmp/mcgui-*`
  by mkdtemp, home, TMPDIR (so control sockets; `MUTIBLE_CONTROL_DIR`
  is only set by suites, inside their scratch), the defaults suite and
  pasteboard named by pid, `CLAUDE_CONFIG_DIR`; the Python interpreter
  choice was the one app state in the standard defaults (the `guitest`
  domain, shared by every process of that name) and now goes through
  `MCAppDefaults()` like the rest. Ports: servers bind port 0 and keep
  the socket, or take one from `FreePort()` and hand it to `serve.py`;
  macOS gives TCP ephemeral ports out in turn
  (`net.inet.tcp.randomize_ports` 0), so a released port is not handed to
  the other process before the range wraps. Launch Services is never
  touched (openURL: swizzled, BROWSER's fallback a recorder); the recent
  folders the app notes go to the system's list for the `guitest`
  identity, which no check reads. GTK: Xvfb picks its own display
  (`-displayfd`), each run has its own dbus-run-session, scratch, XDG
  folders, TMPDIR and `GSETTINGS_BACKEND=memory`, and processes are
  found by walking this run's descendants or a token, never by name. A
  suite that fails only beside the other half is a sharing bug to fix
  here, never a retry.
- **Seeded orders and one retry** (2026-11-17, both harnesses,
  `tests/GuiRetry.h`): `MC_GUI_SHUFFLE=<seed>` plays the selected suites
  in an order drawn from the seed (splitmix64 and Fisher-Yates of our
  own, so libc++ and libstdc++ agree and a seed replays anywhere); the
  soak workflow prints a seed per round. `MC_GUI_RETRIES=<n>` (CI's 3):
  the run writes what failed to `MC_GUI_RESULTS` as it ends (per suite,
  with the first failure; failures in no suite counted apart), and the
  process that started it (the Mac's first stage, which now forks and
  waits instead of exec'ing the run; GTK's wrapper) runs each failed
  suite once more as a fresh run of the whole program, its world, and
  on GTK its display, new. A pass is a `FLAKY [suite]` line and a passing
  run. A suite that depends on what an earlier suite left passes its
  retry only if it sets that up itself: a suite must stand alone, which
  the seeded orders test too. `_x` children get an empty `MC_GUI_RESULTS`
  and `MC_GUI_SHUFFLE`, so they never write over their parent's record.
- **Environment variables in a suite** (2026-11-17): only `MCSetEnv(name,
  value or nil)`, never setenv or unsetenv, which raced with git and the
  other workers copying the environment for their children (the GTK
  harness corrupted its heap that way); `env:raw-access` in `make test`
  holds mac/tests/gui to it. See docs/notes/build.md, "The environment
  and starting programs".
- **A stand-in holds a stage until the suite has seen it, never for a
  time** (2026-11-19, agent_panel): a stage a stand-in program keeps up
  with `sleep` is a pause in disguise. On CI, at the start of the job,
  a GUI process's main thread was once kept away 7 to 9 s (the other
  half's first suite ran 8 s long at the same moment) while the stand-in
  agent's stream of a few seconds went by, so the waits never saw the
  1.2 s it held "Reading util.py…". The stand-in now waits at a gate
  for a file the suite writes once its wait has seen that stage
  (`GatedStream`, `Gate` in AgentPanelSuite.mm), and goes on by itself
  after 30 s so a failed suite is not held.
- **Harness traps**: key-monitor keys go through `[NSApp sendEvent:]` with the
  window's number (`MCGuiSendKeyToApp`); menu keys as CGEvent-made events
  through the window then the main menu (`MCGuiPerformMenuKey`, built from the
  key code; setting the unicode string made the menu refuse a matching key);
  tree keys through `[window sendEvent:]`; a shifted key matches the menu only
  as the NSEvent `eventWithCGEvent:` makes, never one rebuilt from characters;
  everything in one step is one undo group (wrap edits in `MCGuiUndoGroup`,
  close a group a step opens); give a suite its own window and close it
  (`MCGuiSetKeyWindow(nil)`); cd terminal suites into `MCGuiProject()`;
  `MCGuiPause` is timed from when it is reached; never browse non-file URLs.
  Language servers are off in the harness; a check that needs one points
  `MUTIBLE_LSP_LOG` at a scratch log and kills only the PIDs it started (the
  user's own mutible and other sessions run clangd too). Older traps: an arrow
  key event needs the function-key character (U+F701...) as `characters`, and
  an empty string makes `-[NSMenu performKeyEquivalent:]` throw; Shift+Cmd+H
  matches only with `charactersIgnoringModifiers` "h"; with `groupsByEvent`
  off, `saveCurrentFile:` outside a grouping throws once a sort registers undo;
  an offscreen window is never key, so a plain key through `keyDown:` does
  nothing (type with `insertText:`); an `NSEvent keyEventWithType:` posted
  through NSApp reaches the monitor but not an offscreen first responder;
  `NSApp.currentEvent` is not the event given to `performKeyEquivalent:`; a
  scroll restored right after `setAttributedString:` stops where layout ends
  unless a screen past it is laid out; an NSPopover never shows for a window
  not on screen; wait from a timer, not a main-queue block, or the app's
  dispatches never run; `[NSApp run]` calls `applicationWillFinishLaunching:`
  itself; NSZombieEnabled names a message sent to a freed object. Keep harness
  files in a scratchpad folder of your own name.
- **CI's macOS runner differs** (2026-11-06): its windows are at 1x, its
  scroll bars always take room (no trackpad), and a reverse DNS lookup of
  127.0.0.1 can stall. `MC_GUI_SCROLLBARS=always` gives the scroll bars here;
  compute pixel checks from `backingScaleFactor`, never from a picture's
  width; local servers in checks are `mac/tests/gui/serve.py` (http.server
  without the getfqdn it makes between bind and listen, which kept the port
  closed and the banner unprinted past the waits). An exception AppKit cannot
  recover from (one in `drawRect:`) prints `FATAL exception in [suite] (step:
  ...)` with its reason and stack before the crash. Use `MCMonoFont`, never
  `+[NSFont monospacedSystemFontOfSize:weight:]` directly: it returns nil now
  and then while other threads make fonts, and a nil in an attributes
  literal threw inside the git panel's row drawing.
- **Ad hoc**: a temporary `getenv("MUTIBLE_*TEST")` block run headless with a
  poll-and-kill loop (no `timeout` on macOS), removed by exact text. Read state
  by KVC; drag NSSplitView by posting drag and up events, then calling
  `mouseDown:`; `hitTest:` measures grab areas.
- **Pixels**: `/usr/sbin/screencapture -x -o -l<windowNumber>` from inside the
  app, read with `NSBitmapImageRep colorAtX:y:` (y from the top, Retina scale);
  `renderInContext:` on a layer gives exact colors where `cacheDisplayInRect:`
  shifts them. The only way to verify translucency. `CGWindowListCreateImage`
  is gone in the macOS 15 SDK.
- **GTK from the Mac: Docker.** `linux/dev/gtk-dev.sh` builds the image
  (ubuntu:26.04, CI packages, Xvfb, xcompmgr, xdotool, ImageMagick) and a
  container with the repo mounted; `linux/dev/README.md` has the workflow.
  Build into `/build` inside; `Xvfb :99` plus `xcompmgr`; launch with
  `GDK_BACKEND=x11 GTK_A11Y=none` under `dbus-run-session`, a scratch HOME, and
  `WEBKIT_DISABLE_SANDBOX_THIS_IS_DANGEROUS=1` (bubblewrap cannot start there),
  and `--foreground` when a terminal runs it (else the command returns once
  the window is up, `dbus-run-session` stops its bus, and the app quits:
  `linux/HANDOFF.md` item 23).
  Drive with `xdotool`, capture with `import -window root` (dotted debris is
  xcompmgr's). `pkill -x mutible`, never `pkill -f` with a path (it kills the
  `docker exec`). The image is about 1.8 GB on a tight disk. **Docker trap**:
  `open -g -a Docker` raised an administrator password prompt and the daemon
  never started; never start Docker unattended.
- **GTK on the ThinkPad** (Ubuntu 26.04, GNOME on Wayland; check
  `$WAYLAND_DISPLAY`): `meson test -C build`; `setsid gtk-launch
  ai.ible.Mutible &` then `pgrep -a mutible` (a real window: say so, leave
  none behind); `systemctl --user list-units --type=scope | grep mutible`
  (`app-gnome-ai.ible.Mutible-*.scope` proves the dock association,
  `app-mutible-ai.ible.Mutible-*.scope` a start from a terminal, a
  nested `vte-spawn-*.scope` the terminal); `journalctl --user --since "-15
  min"`. Real input: a private rootful Xwayland driven by XTest
  (`linux/HANDOFF.md`, "How to work on it"); prefer it to hooks, which passed
  three bugs the user then hit by hand.

## Traps

Each trap's first sentence, in the order it appears above; the whole
text is in place in its section.

- Verification reality (important) (the rest): **What a suite needs, it sets up**: in CI's order a suite runs after the same few suites every time, so it can pass for months on what they happen to leave and fail in every shuffled order.
- Verification reality (important) (the rest): **A tooltip takes the next click**: GTK's tooltip is an X window below a resting pointer, and XTest's pointer jumps onto it; the harness hides one over the point before pointer input goes there.
- Verification reality (important) (the rest): **An in-app drop leaves GDK's user time days ahead**: GTK 4.22's X11 drag sends its XdndDrop with no real time, and once GDK's user time is ahead of the X server's, a presented window gets no keyboard; the harness puts it back after a suite.
- Verification reality (important) (the rest): **A blinking caret draws the view every frame**: GTK 4's caret fades, so a focused text view is drawn every frame while it blinks and a wait for a draw count to stand still times out; the harness turns `gtk-cursor-blink` off for the whole run.
- Verification reality (important) (the rest): **A long run on a loaded machine**: GDK hands the window one X event a turn of the main loop, so wait for all of a typed string; VTE is 80 x 24 until the window's first layout; bound the main thread's own work by its CPU (`MCGuiWaitCpu`); a caret blinking keeps the main thread from ever standing still; close the tabs a suite opens.
- Verification reality (important) (the rest): **A stand-in holds a stage until the suite has seen it, never for a time**: a stage a stand-in program keeps up with `sleep` is a pause in disguise.
- Verification reality (important) (the rest): **Harness traps**: key-monitor keys go through `[NSApp sendEvent:]` with the window's number (`MCGuiSendKeyToApp`); menu keys as CGEvent-made events through the window then the main menu (`MCGuiPerformMenuKey`, built from the key code; setting the unicode string made the menu refuse a matching key); tree keys through `[window ...
- Verification reality (important) (the rest): Older traps: an arrow key event needs the function-key character (U+F701...) as `characters`, and an empty string makes `-[NSMenu performKeyEquivalent:]` throw;
- Verification reality (important) (the rest): **Docker trap**: `open -g -a Docker` raised an administrator password prompt and the daemon never started; never start Docker unattended.
- **A negative point in a GTK harness click or drag is not "the middle"** (2026-11-21): Input.cpp's `pointOnRoot` read any negative x or y as the widget's middle, so a drag whose target lay above or left of its row (a row low in a scrolled tree dragged to the editor) went straight across at the row's height and dropped on nothing; only exactly -1 means the middle now. It failed only after tree_stall and tree_focus, which left the tree scrolled so that plain.txt's row sat below the editor's middle (`linux/HANDOFF.md` 142).
- **A suite's first click or panel meets what the suite before it left** (2026-11-22, the soak of 2026-11-22, GTK): three flakes, one cause. The Carets' click count (`Carets::onPressed`) belongs to the editor's view, which outlives a suite: `bookmark_save` ends with a click on the same spot, and editor_words' first double-click, within the double-click time of it, came as a triple click (0>13 for 4>7; seed 1761923150 after it, always). A hidden Agents panel is kept and its model reads `MUTIBLE_CLAUDE_PROJECTS` once, when it was made, so `agents` after `plan_usage` (which opens and closes one) never saw its fixtures (`MCGuiDropAgents` drops it first). `session_browser` compared a set of the page's paths with the window's tabs, and several untitled tabs earlier suites left share the path "". Replay a soak round with `MC_GUI_IN_ORDER=1 MC_GUI_SUITES="<the suites of the round's log, in its order, up to the failing one>"`: it failed the same way every time.
- **A resting pointer, a closing popover and a page tab are state too** (2026-11-27, the soak of 2026-11-27, GTK): the real X pointer stays where the last step left it. A gutter under it shows Line History's box after half a second, and the box covers a button the next click is aimed at (git_conflicts' Keep Current opened the commit instead): move the pointer off the gutter and wait for `popupVisible()` to be false before such a click. A popover's menu choice takes effect before the popover is unmapped, and while it is mapped it takes the keyboard (preview_tabs' Ctrl+W after Keep Open went nowhere): wait for the menu to be unmapped before the next key. A suite that sizes the editor's text view (notes) must not start on a page tab left active by an earlier suite (idelink's Claude Code review page, whose text view has no height): `closeAllTabs()` first.
- **A key posted with CGEventPostToPid never arrives under launchd** (2026-12-11, the Mac's nightly run): posting events needs TCC's PostEvent right, which a process started from a terminal inherits from the terminal app and one launchd starts lacks, and without it the window server drops the event without an error. zoomfit's "the posted Cmd+B hides it" timed out on every launchd-started night from 2026-12-04 and passed on every run started by hand; a probe under `launchctl bootstrap gui/$UID` read `CGPreflightPostEventAccess()` 0 and got no event, the same probe from a terminal 1 and the event. ZoomFitSuite's `Post` checks the right once and, without it, puts the same CGEvent-made event on the app's queue with `[NSApp postEvent:]`, which reaches the same `nextEvent` and `sendEvent:`. Any other TCC-guarded call in a suite (Accessibility, screen capture) needs the same thought.
- **A made-up event must be the type its handler reads** (2026-12-20, editor_links on the Mac's nightly run): `[tv mouseExited:]` given a MouseMoved event threw `Invalid message sent to event` from `-[NSEvent trackingArea]`, which `-[NSTextView mouseExited:]` asks for; give it `enterExitEventWithType:NSEventTypeMouseExited` (a Gutter's `mouseExited:` asks nothing, which is why LineHistorySuite's passes). The throw was in the suite's "close" step, before `[c.window close]`, so its window stayed and was `MCGuiController()` for every suite after it: format_consent formatted in the wrong folder and found no `.venv` (27 failures), and ten more suites (idelink, new_window, palette, lsp_watch, terminal_paste, ...) failed with `editor-links` as their folder.
- **A large file may be scrolled in the step that shows it** (2026-12-21; until then a trap, from editor_links on 2026-12-20): the line numbers' width for the new text was set a turn after it was shown (Gutter's `updateThicknessLater`), so a scroll in the showing step was laid out at the narrower width and, with non-contiguous layout, the last line ended below the pane once the width changed. `displaySourceEditable` now settles the width first (`settleThickness`, editor.md's "Line numbers"), and editor_links scrolls to its large file's end in the showing step again. A check of a place made in the showing step should still wait for the gutter (`MCGuiWaitQuiet` on its `ruleThickness`) and draw the window (`displayIfNeeded`) before it reads where the line is, as large_file's jumps do: what is checked is then what a screen shows.
- **A value a suite makes outside its steps is made before the suite runs** (2026-12-19, the nightly run of PR #440): an `MC_GUI_SUITE` body only lists its steps, and the steps run later, so a path built in the body from a global the first step sets (`gBase`, set by `BuildWorld()` in agents' first step) is nil. The Evidence page's one-scroll steps opened the page for a nil transcript, `showEvidenceForTranscript:` returned at once, the file tab stayed active, and the wait and every check after it failed against a nil page (13 failures, `TextAtTop` "(null)"). Build such a value in a step, into a `__block` variable.
- **A wait's condition is timed with what it waits for** (2026-12-21, large_file's "three lines appended to a 22 MB log on show"): a check of the main thread's CPU from one step to a later one counts every poll of the waits between them. `[tv.string hasSuffix:]` that is false searches an `MCPieceString` backwards whole, 300 ms at 22 MB, so the check read 295 to 330 ms whenever the wait polled before the append arrived (every run alone, about half the full runs) and 3 to 5 ms when it did not, against a bound of 250 set on a guess. The app's work was 3 to 5 ms all along. Make a condition that polls a large text read only what it needs (the suite's `EndsWith`), and when a CPU figure splits into two modes, sample the step (`MC_GUI_SAMPLE`) before blaming the app or moving the bound.
- **The harness's TMPDIR is not `NSTemporaryDirectory()`** (2026-12-21, the acp suite's forecast steps): the harness sets TMPDIR to its scratch world's `t/`, and a child the app starts gets that, but Cocoa's `NSTemporaryDirectory()` asks confstr and answers the user's own `/var/folders/.../T` whatever TMPDIR says. A check about what a child sees as its temp folder (agy's temp grant) takes `getenv("TMPDIR")`; the first run made its folder in the user's real temp folder. The suites' own folders are beside `t/`, not under it, so they are outside such a grant.
- **A count made on a queue is not the result taken in** (2026-12-22, tree's "opened again, they show what changed while closed", FLAKY in CI run 50966664466): `MCTreeList` counts a listing (`MCTreeListingCount`, `MCTreeListedFolders`) as it starts on the tree's queue, and `applyTreeListings:` takes it in on a later turn of the main thread, so a wait for "deep listed" let the next step open the folder with its old children (guide.md shown, e.txt not). Delaying the main thread's half by 0.3 s fails the old wait every time. Wait for what the step reads (the folder's children in the tree's model), with the count as well when the check is that a listing happened.
- **A CPU window across a wait counts all the main thread did meanwhile** (2026-12-22, large_file's append check, FLAKY on all three runs of PR #462 at 47 to 116 ms against CI's 37.5, then 6 to 32 on the retries): from the write to the check the wait lasts 0.2 to 0.3 s, and the window takes in whatever the main thread does then, not only the append (the append's own call is 1 to 3.5 ms; under `taskpolicy -b` the window read up to 83 ms here, in one run-loop pass around the take-in). Narrowing it would not have saved the check: one pass over the 23 million characters costs 10 ms of CPU on this Mac, so no time bound that holds on CI separates an append from whole-text work. Count what differs instead: `MCPieceOriginalCharactersRead()` (PieceString.h) gives the characters of a large text the thread read, 4,700 for the append and 23 million for a pass or a reload, on any machine. Two lessons from the search: a `sample` started from a process under `taskpolicy -b` is throttled with it (17 samples in 2 s; `taskpolicy -B -p <pid>` lifts it), and AppKit's display and layout now run from a run-loop source (UpdateCycle), not a before-waiting observer, so an observer cannot split them out.
- **A detached process outlives every check that counts windows** (2026-12-22, 32 lasting hosts found running on the Mac, from release, nightly and agents' runs): remote_ssh's `ssh://` windows start `mutible host --folder ... --lasting` through `--stdio`, detached (its parent launchd), and it ends only after its idle time with nothing unsaved or running there. The LaTeX part's second window closed main.tex's tab (typed in, unsaved, `closeTab:prompt:NO`) and its window in the same step; the tab, still held by that turn's autorelease pool, closed its document on the host only when it was let go of (MCSessionDoc's dealloc), after the window had detached its link, so the DocClose never went and the host kept main.tex unsaved, never idle. Every run left one. `closeTab:prompt:` now closes the tab's document on the host itself, remote_ssh waits for its hosts to end, and the harness fails a suite that leaves a process of its world running on its own (above). To see why a host stays, run with `MC_GUI_KEEP=1` and read `<scratch>/t/Mutible/host-*.log`; `Host::busyReason` is the answer.
- **Every run is MC_GUI_CHILD; a second app is MC_GUI_SECOND_APP** (2026-12-24, four suites FLAKY on PRs #477 and #478): `main` re-runs the program in its scratch world with `MC_GUI_CHILD=1`, so every suite of every run sees it, not only a second app's. #475 skipped the end-of-suite check on it to keep pane_windows' child from ending its parent, and so turned the check off everywhere: no settings put back, no LEFT or LEAK lines, no terminals closed, no `endDetached`. host_reattach's `editor.session-host = headless` stayed on, so latex's \input tab went to a headless host (its undo named "Edit", not "Edit in Preview") and terminal_host's terminal to the project's headless host, not the process's (`h.fd` -1); window_restore's child app quit with a non-zero status, no FAIL in its output, at the end of a share 3 nothing had been cleaned after (not reproduced here with the old harness or under load; the note now prints the status). A second app is now marked `MC_GUI_SECOND_APP` by `MCGuiRunChildWith`, and only that skips the check. A run whose log has no LEFT line at all is the sign: some suite always leaves a terminal open. The same day's fourth flake was one of the suite's own: language counted Problems and workspace-search answers over the whole window, and the .c tab indent_settings saved and kept open got clangd once language turned servers on (3 errors, 2 answers); it now closes every tab first.
