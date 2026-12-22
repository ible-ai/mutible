# The browser pane

Area notes moved out of `CLAUDE.md` (see its "Area notes" list). The text
below is as it stood there; section names quoted in it ("see ...") are
found through that list.

## The browser pane: sessions, tabs, bookmarks, the address bar, find

(Moved from CLAUDE.md's "The inline agent, Request a Change and restarting (Mac)"; the UI map's
"The page never takes the keyboard by itself" is in `docs/notes/ui.md`.)

- **The browser comes back**: the session entry's `browser` key (its `page`
  is `BrowserView savedState`: every tab's address, title and
  `WKWebView.interactionState`, about 2.6 KB with history and scroll, macOS
  12+, 2 MB a tab and 4 MB in all by `BrowserTabs::keptRecords`, and
  `active`; the tab on show again as the old single-page `url`/`state`, which
  `restoreState:` still takes; visibility; fraction), restored in
  `restoreBrowserFromSession` for a new window, never on Open Folder, with
  only the tab on show loading (read after the files, so showWindow holds
  the session's saves until it has: `holdSessionSaves:`, 2026-12-21;
  before, the first file shown wrote the session without the pane, which
  then never came back beside a file; docs/notes/sessions.md); a second
  window on the folder takes it too, as it takes the files; `applicationWillTerminate` saves every
  window's session. Cookies persist in the default data store.
- **Browser tabs** (2026-11-08, round 7 O4, `BrowserTabs.{h,cpp}`,
  `browsertabs:*`, `make guitest SUITES=browser_tabs`): an `MCTabStrip` above
  the toolbar; placing, stepping, closing and dragging are `EditorTabs`'.
  Only the tab on show and the one used before it keep a web view
  (`BrowserTabs::livePages`, `kLivePages` 2); the rest are suspended to
  address, title and `interactionState` and load on show, so their WebKit
  processes end (eight 40 MB pages: about 450 MB of WebKit, 110 MB with
  two live). A suspended page's WebKit process exits at background
  priority (4), so on a Mac whose CPUs are all taken it can wait half a
  minute and more for the CPU to do it (2026-12-12, load 95 to 175: all
  six runnable, none given a millisecond in 20 s; gone within 2.5 s once
  the load stopped): browser_tabs checks the web views are freed (the
  browser's part) and counts a process runnable without the CPU for 3 s
  as on its way out (`MCExitWatch`), never a wall-clock wait for the exit.
  Keys reach the pane through the responder chain (it is in the
  chain of whatever in it has the keyboard): `closeFocused:` (the agent page
  when it shows, else the tab; the last tab calls `onEmpty`, which hides the
  pane), `selectNextTab:`/`selectPreviousTab:`/`selectTabNumber:` (with one
  tab passed on to the window's controller). Cmd+T is
  `mutible.browser.newTab`, a page key whose selector only the pane
  answers, so in a PDF, the editor or after a scroll in a page the key goes
  on to Go to Symbol in Workspace (now `NotPage`); View > New Browser Tab
  is `openBrowserTab:` from anywhere. A Command- or middle-clicked link
  opens a suspended tab behind (`decidePolicyForNavigationAction:`); a
  target=_blank or window.open page comes up beside its opener in the web
  view WebKit's configuration makes (`WKUIDelegate`). Harness traps: a
  Command key in a focused web view goes to the page and comes back to the
  menus a moment later (wait for it); WebKit gives a script's click no
  modifiers, so the Command-click check hands the delegate an action
  subclass.
- **Bookmarks and the browser window** (2026-11-12, `WebBookmark`,
  `Bookmarks.{h,mm}`, `EditorController+Bookmarks.mm`, `bookmarks:*`, `make
  guitest SUITES=bookmarks`): a bookmark is a `.url` file (the Internet
  Shortcut, plain text, the owner's choice over `.webloc`, which is read
  too, binary ones through Foundation). Only http and https addresses
  ever open from one (`WebBookmark::isWebAddress`); a file with another
  opens as text. `openFileAtPath:from:` hands a bookmark to the window's
  own browser pane before anything else (a preview open keeps the
  keyboard, a kept one gives it to the page), a tab already at the
  address is shown again (`BrowserView openAddresses:`), and the tree's
  Open as Text skips that once (`gOpenBookmarkAsText`). The browser window
  is the window rooted at `browser.bookmarks` (~/Bookmarks): Finder's
  bookmarks and `mutible https://...` go there (the launcher writes a
  `web` request file, `MCTakeOpenRequest` reads it), made with the folder
  when missing, the page over the editor's side while no file is open.
  Save Page as Bookmark is Cmd+D, a page key whose selector only the pane
  answers (`saveBookmarkFromPage:`; so Cmd+D after a scroll in a page is
  still the editor's Add Next Occurrence), File > Save Page as Bookmark
  from anywhere; in the browser window it saves to the tree's selected
  folder. A page is saved once: Save finds a bookmark of the page first
  (`MCBookmarkFileFor`, a walk of the folder with each file's address
  cached by size and date; `WebBookmark::sameAddress`) and only says where
  it is. The toolbar's star (`bookmarkButton`, filled while
  `bookmarkPath`, looked up off the main thread on every toolbar update)
  saves, or moves the bookmark to the Trash (`toggleBrowserBookmark:`);
  the book beside it and the menu bar's Bookmarks menu are the folder as a
  menu (`MCAttachBookmarksMenu`, filled in `menuNeedsUpdate:`, which the
  palette now calls before reading a menu), a bookmark loading in the tab
  on show (`BrowserView showAddress:inNewTab:`, Command for a new tab).
  Finder keeps sending .url files to the default browser unless the
  user picks mutible in Get Info (Info.plist only offers it, Alternate).
- **Bookmarks per workspace** (2026-11-18, the owner's decisions;
  `WebBookmark::places`, `lookupOrder`, `entries`, `mergedEntries`,
  `moveDestination`, `bookmarks:workspace-*`; the Mac's
  `MCSaveBookmarksFolder`, `MCSharedBookmarksFolder`,
  `MCWorkspaceBookmarkFileFor`, `MCMoveBookmarkToWorkspace`,
  `MCAttachWorkspaceBookmarksMenu`): a window on a folder saves in
  `<folder>/.mutible/bookmarks/` (made on the first save, no .gitignore:
  committing them is the point; the status bar says
  ".mutible/bookmarks"). The workspace is the window's folder
  (`rootPath`) whatever the tree's focus. `browser.bookmarks`
  (~/Bookmarks) is the shared folder: the menu bar's Bookmarks menu (root
  asked of the key window's controller each time it opens) and the
  toolbar's book (root from `folderForAddresses`) list the workspace's
  rows, then a "Shared" submenu when the shared folder has any; each
  shared folder's submenu ends with "Move to This Workspace", a submenu of
  its bookmarks (`moveBookmarkToWorkspace:`, the BrowserView passing it on
  to the controller), which moves the file to the workspace's top level
  under a free name. "Already saved" and the star look in the workspace,
  then Shared ("Already bookmarked in Shared as ..."). The footer's Show
  Bookmarks Folder opens `.mutible/bookmarks` in Finder
  (`showWorkspaceBookmarksFolder:` on AppDelegate, made first) and Show
  Shared Bookmarks Folder is the old `showBookmarksFolder:` (the browser
  window). The browser window (its root equal to the shared folder,
  however spelled: `MCPlaces` resolves both), no window, and Finder's and
  `mutible https://` opens are unchanged: the shared folder alone, saving
  to the tree's folder, no Shared part. A root inside the shared folder is
  an ordinary workspace. The tree hides `.mutible` with the other dot
  names until Show Hidden Files; a save or move refreshes the tree but
  selects the file only when the tree shows it, never widening the focus
  (`revealPath:andOpen:NO` widens the tree's focus and, for a hidden
  path, selects the folder where the way ends).
  The session web page shows no bookmark list, so it has nothing to
  follow. **Linux** (2026-11-18, `linux/HANDOFF.md` item 112, the
  `bookmark_workspace` suite) does the same with the same core calls:
  `Bookmarks::places` (the root taken as the shared folder when
  `sameFolder` says so), `Bookmarks::menu(Places)` (the workspace's rows,
  "No bookmarks" when none, then a "Shared" submenu whose folder and
  each folder in it end with a "Move to This Workspace" submenu,
  `win.movebookmark`), `Bookmarks::fileFor(Places, url)` and
  `Bookmarks::moveToWorkspace` (GIO's move without overwrite, the next
  free name on a clash). GtkPopoverMenu names a submenu's page by its
  label and opens the first of two alike, so Shared > Reading > Move to
  This Workspace showed Shared's own list: a label met again in one menu
  gets zero-width spaces after it. The menu bar's Bookmarks menu is one GMenu for
  every window, so it is filled for GTK's active window and again when
  another comes to the front; the palette's rows are "Bookmarks > Name"
  and "Bookmarks > Shared > Name". It never had the Mac's Show Bookmarks
  Folder footer, and has none now. The tree already hid every dot name
  until Show Hidden Files (Ctrl+Shift+.), and a save selects nothing in
  it.
- **Pages follow their files** (2026-12-12, round 13 task 10, where both
  mutible walkers reloaded an agent's dashboard by hand; `PageReload.{h,cpp}`,
  `pagereload:*`, `BrowserReload.{h,mm}`, `make guitest
  SUITES=browser_reload`): every live user tab's page is described by the
  core from its address and its Resource Timing entries (read in the
  client world once it loads and again on each change, so a file fetched
  later counts). A file page follows its file, its file:// resources and
  a stylesheet, script, data file or picture directly beside it (WebKit
  may not list a file:// resource); a page on localhost, 127.0.0.1, [::1]
  or a .localhost name follows any file under the window's folder whose
  path ends with its address path or a same-origin resource's ("/" is
  "/index.html"), outside .git and node_modules, since which folder the
  server serves is not known. A page that loaded Vite's client,
  webpack-dev-server, livereload or browser-sync is left to its server.
  `MCBrowserReload` keeps one FSEvents stream (file events, 0.2 s) on the
  merged folders, made only while a live page has any, and restarted when
  they change (a commit, a finish, a tab let go). A reload is
  `reloadFromOrigin` with `toolbarNavigation` off (never takes the
  keyboard), the place read first and put back after the load with
  `MCHtmlPage`'s retry loop (WebKit's own restore was lost there). The
  agent page is not followed; `mutible browse` reloads it. Not the HTML
  file viewer's mechanism: that one follows the open tab's file through
  the editor's disk check, which knows nothing of the pane's pages. The
  localhost rule can reload on an unrelated file of the same name (two
  index.html files in the folder): a reload in place, so harmless. A
  page still loading is never reloaded: during a provisional navigation
  `URL` is already the new page's while the old document answers the
  resource read, and a reload then cancelled the navigation the user had
  asked for (a file written just as they opened another page).
- **The address bar** (2026-11-15, `PageCheck::typedAddress`,
  `page:typed-address`, the `browser_tabs` suite): one line
  (`usesSingleLineMode`, not wrapping, truncated in the middle while not
  edited; a field made with `init` wraps, and a long file:// address went
  onto a second line, cut off). `loadString:` asks the core: a file name or
  path (`index.html`, `docs/a.html`, `./x`, `~/x.html`, `/abs`, a
  `#fragment` kept) found from the window's folder (`folderForAddresses`,
  the controller's rootPath) loads with `loadFileURL:allowingReadAccessToURL:`
  scoped to that folder (the file's own folder when outside it), as does a
  typed file:// address; one plainly a file (a path form, a folder before
  a slash, an ending such as .html that is no domain's) and missing is
  said over the bar's right end (`addressNotice`, 5 s or until edited)
  and nothing loads; host:port goes to http; else a name with a dot to
  https and the rest to a search, as before.
- **A fresh pane opens empty** (2026-12-12, round 13): Toggle Browser
  (and Cmd+3, which calls it) makes the pane with an empty tab, the
  keyboard in its address bar, as New Browser Tab, a session's restore,
  a bookmark and an agent's page already did; it loaded DuckDuckGo
  before, and a walker waited for a search page to type over. There is
  no home page setting. Linux still loads DuckDuckGo
  (`MUTIBLE_BROWSER_HOME` in `linux/src/main.cpp`). Checked in
  `browser_tabs`' first steps.
- **Find in the page** (2026-11-09, `make guitest SUITES=browser_find`):
  the terminal's `MCTerminalFindBar` at the page's top right, Edit > Find's
  `performTextFinderAction:` answered by the pane in the responder chain
  (`performKeyEquivalent:` with the keyboard in the address bar, whose field
  editor answers the menu's Find items and refuses them). WebKit finds
  (`findString:withConfiguration:`) and selects; the count is a script in
  the client world over `innerText`, so it is the visible text's, and no
  "2 of 5" (WebKit does not say which match it is on).

## Pages in another browser (browser.open-in, Mac)

- **The setting** (2026-12-20, for a user whose employer requires a
  centrally managed Google Chrome for web browsing; `WebOpenIn.{h,cpp}`,
  `webopenin:*`, `BrowserOpenIn.{h,mm}`, `make guitest
  SUITES=browser_open_in`): `browser.open-in` is `mutible` (or unset) for
  the pane, `default` for the Mac's default browser, or an app by name,
  bundle id or path (`WebOpenIn::parse`). A name is looked for in
  ~/Applications, /Applications, /Applications/Utilities and the system's
  two, then by `knownBundleId` (chrome, safari, firefox, edge, brave, arc,
  chromium) through Launch Services; `MCBrowserOpenIn appURL` looks it up
  at each open, so installing the app needs no relaunch.
- **The rule** (`WebOpenIn::goesOutside`, one function for every port):
  only http and https go out. What the user opens from anywhere but the
  pane (`From::Outside`) goes, localhost included; the pane's own bar and
  links (`From::Pane`) and an agent's `browse` (`From::Agent`) send only
  pages that are not local (`PageCheck::isLocalAddress`), so file pages,
  local servers typed in the bar, and the agent page's checks stay in
  WebKit.
- **One dispatch**: every entry point asks `MCBrowserOpenIn
  sendOutside:from:note:` and gives the pane only what comes back; the
  header lists them (openWebAddressFromTerminal:, which terminal and
  Markdown links, the Processes panel and `open-url` share;
  showWebAddresses:focusPage: and openBookmarkFromMenu:, which every
  bookmark path reaches; AppDelegate's openWebAddressesInBrowserWindow:,
  which then makes no window; openSessionAddress: and Show Session in
  Browser; `browse`; and BrowserView's loadString:, bookmark menus,
  decidePolicyForNavigationAction: and createWebViewWithConfiguration:).
  EditorController's hook is `paneAddressesOf:from:` (+Bookmarks), whose
  notes go to the status bar; the pane's go over its address bar. Each
  caller passes its window and folder (`sendOutside:from:workspace:window:
  note:`) for the driven browser below; AppDelegate's has none.
- **The pane as a backstop**: while an app is named and found, no main
  frame navigation to a page that is not local is allowed in the pane. A
  link followed (LinkActivated) or a GET form goes to the app; anything
  else (a redirect, a script setting location, back and forward, a
  restored tab loading on show) is refused and said over the bar. A
  restored tab is never sent: it would open the browser at every launch.
  A missing app lets everything load, as before the setting.
- **What stays the pane's**: find in the page and the agent's `page`
  reads apply to the pages the pane still has (files, local servers typed
  there, the agent's local pages). A page sent out to a driven browser
  (below) reloads there; one sent to any other app does not. `browse`
  of a remote page answers `"page": "outside", "app": ...` at once (no
  `--wait` load) and the CLI says on stderr that `page` cannot read it;
  the app is opened without `activates`, so an agent never takes the
  user's keyboard. `open-url` answers `"page": "outside"` too.
- **BROWSER without the app**: `mutible-cli open-url` reads the settings
  file itself (`openInChoice`, `$MUTIBLE_SETTINGS` else
  ~/.config/mutible/settings.conf). While it names an app every address
  goes to the running mutible (not only local ones, as with the pane),
  which sends it out with the same fallback; with no mutible answering it
  runs `/usr/bin/open -a NAME` (`-b ID`; `WebOpenIn::openArguments`) and,
  should that fail, plain `open`. `MUTIBLE_OPEN_FALLBACK` gets the same
  arguments, so the suite's recorder sees `-a Fake Browser URL`.
- **Checks**: the harness swizzles `openURLs:withApplicationAtURL:
  configuration:completionHandler:` (`MCGuiOpenedInApps`: url, app,
  activates), so nothing launches. The suite's app is an empty
  `~/Applications/Fake Browser.app` folder in the scratch home, found by
  name; nothing it sends out loads, and the pane loads only files and
  127.0.0.1's discard port. Having no Info.plist, it has no bundle id, so
  it is never driven.
- **Driven by AppleScript** (2026-12-20, browser.open-in.drive and
  browser.open-in.place; core `WebDrive.{h,cpp}`, `webdrive:*`, and
  `PageReload::htmlResources`/`mayMatter`, `pagereload:html`; Mac
  `BrowserDriver.{h,mm}`; `make guitest SUITES=browser_driven`). With the
  app's bundle id in the Chromium family (`WebDrive::chromiumFamily`:
  Chrome and its channels, Chromium, Edge, Brave, Vivaldi; Arc's and
  Safari's dictionaries differ) or drive = on, `sendOutside:` hands a lone
  address to `MCBrowserDriver` instead of NSWorkspace (several, as Open All
  in Tabs sends, still open plainly, one tab each). The core writes every
  script (`openScript`, `locateScript`, `reloadScript`) and keeps the tabs
  (`WebDrive::Session`): one per folder and role (the user's; an agent's,
  loaded without `activate` and with the tab on show put back), by Chrome's
  tab id, which the sdef types as text, so ids are compared `as text`. A
  tab not found (closed) gets a new one in the front normal window, never
  an incognito one; a browser the script itself started has its lone blank
  new tab used. Placement (`beside`): the first page of a folder opens a
  window of its own at `WebDrive::beside` of mutible's window (the room to
  its right, else left, else over the right 45% where the pane would be),
  set once; the user's moves are never undone. `execute javascript` is
  never used (policy often turns it off), so what a local page loads is
  read from its HTML (an ephemeral NSURLSession GET of the page, local
  addresses only), and a page with Vite's client in it is left to Vite.
- **Reloading out there**: the driver's own FSEvents stream watches
  `Tabs::watchFolders` (the folder, for a local page; nothing for a remote
  one). A change that `PageReload::mayMatter` (a page or asset under the
  folder, not .git or node_modules) asks the tab where it is
  (`locateScript`, which, like `reloadScript`, returns "gone" without
  starting a browser that is not running): gone, it is forgotten; at
  another address, that page is described instead (the user browsed their
  local site in Chrome); then `reload` when `PageReload::reloads` says the
  change touches it. Chrome keeps the scroll on reload itself.
- **Fallback**: scripts run with NSAppleScript on a serial queue (the first
  waits while macOS shows the Automation prompt). -1743, -1744 and -10004
  (refused: declined, or a policy) and -2740, -2741 and -1708 (no
  dictionary) stop driving that app until browser.open-in or its drive
  changes (`Session::settingsChanged`); the address that failed, and every
  later one, opens through NSWorkspace, and the status bar says why once
  (`stoppedNote` covers a refusal met while reloading, which no window
  asked for). A timeout or any other error opens that one address plainly
  and keeps driving. Info.plist's `NSAppleEventsUsageDescription` names
  this use first. The Makefile signs without the hardened runtime; a
  notarized build would need `com.apple.security.automation.apple-events`
  (scripts/sign-and-notarize.sh says so).
- **Linux** (2026-12-21, `linux/src/BrowserOpenIn.{h,cpp}`,
  `linux/PARITY.md` 3.11): the same rule through GIO. A value ending
  `.desktop` is a desktop file (an id for `g_desktop_app_info_new`, a path
  for `_new_from_filename`); a name tries the known browsers' ids
  (`WebOpenIn::desktopIds`), then each installed app's name, then a
  program on the PATH (`WebOpenIn::programName`); a path that is no
  desktop file is a program run with the addresses. `default` is
  `g_app_info_launch_default_for_uri`, else `xdg-open`, and
  `Editor::launchUriHook` in the checks. The pane's `leaves` hook refuses
  the bar's address and, in decide-policy, user-initiated link clicks and
  GET forms only: WebKitGTK's navigation action cannot tell the main
  frame from a subframe, so other loads are not refused. Checked by the
  `browser_open_in` GUI suite. Not done there: `.drive` and `.place`.
- **Driven checks**: the harness swizzles NSAppleScript's
  `executeAndReturnError:` and `compileAndReturnError:` in every suite,
  recording each source (`MCGuiAppleScripts`) and answering from
  `MCGuiSetAppleScriptAnswer` (default: -1743), so no Apple Event leaves
  the process and no Automation prompt can show. browser_driven's app is
  `~/Applications/Fake Chromium.app` with an Info.plist of a bundle id of
  its own and drive = on, its answers a dozen lines that keep tabs as
  Chrome does. Never check by hand with `osascript` against the user's
  Chrome: it raises the prompt on their screen. Read the dictionary from
  the bundle (`Contents/Resources/scripting.sdef`; `sdef` needs Xcode).

## Traps

Each trap's first sentence, in the order it appears above; the whole
text is in place in its section.

- The browser pane: sessions, tabs, bookmarks, the address bar, find: A suspended page's WebKit process exits at background priority (4), so on a Mac whose CPUs are all taken it can wait half a minute and more for the CPU to do it (2026-12-12, load 95 to 175: all six runnable, none given a millisecond in 20 s; gone within 2.5 s once the load stopped): browser_tabs checks the web views are freed (the browser's part) and counts a process runnable without the CPU for 3 s as on its way out (`MCExitWatch`), never a wall-clock wait for the exit.
- The browser pane: sessions, tabs, bookmarks, the address bar, find: Harness traps: a Command key in a focused web view goes to the page and comes back to the menus a moment later (wait for it);
- Pages follow their files: never reload a page that is loading; its `URL` is already the next page's, and the reload cancels that navigation.
- Bookmarks per workspace: `revealPath:andOpen:NO` widens the tree's focus and, for a hidden `.mutible` path, selects the folder where the way ends; a saved bookmark is revealed only when the tree shows it, with `widen:NO`.
- Pages in another browser: a restored tab's remote page is refused in the pane, never sent to the app, or the browser would open at every launch.
- Driven by AppleScript: Chrome's tab and window ids are text in its dictionary (numbers in older ones); compare them `as text`.
- Driven by AppleScript: `repeat with w in windows` gives `w` as "window k", so a window's id is read before `set index of w to 1`, which renumbers them.
- Bookmarks per workspace (Linux): GtkPopoverMenu names a submenu's page by its label and opens the first of two alike, so Shared > Reading > Move to This Workspace showed Shared's own list: a label met again in one menu gets zero-width spaces after it.
