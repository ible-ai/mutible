# The session's host on the Mac (editor.session-host)

SESSION-DESIGN.md (in `.grades/`) is the design; its "Stage 4a as built"
and "Stage 4b as built" say what was built. GTK's side is
`linux/HANDOFF.md` item 87. This file is the Mac's.

## What it is

With `editor.session-host = on` (off by default for one release), or
`MUTIBLE_SESSION_HOST=on` in the environment (the GUI checks' second
pass), every tab whose text is set after the setting is on gets a document
on the session's host: the core's `Shared::SessionHost` on a thread of its
own in the app's process, one `Shared::Client` in UTF-16 units for the
whole process (`mac/src/SessionLink.{h,mm}`). The host owns that
document's text, version and undo history; the tab's text is its mirror. A tab opened
before the setting changed keeps the way it was opened until it closes.

- `MCTab session` (an `MCSessionDoc`) is made by `MCTab setSourceText:`
  the first time the tab's text is set with the setting on, and closed
  with the tab: by `closeTab:prompt:` when the tab goes (2026-12-22), and
  by `dealloc` too. Only dealloc, until then: a tab still held when its
  window over SSH closed in the same turn sent its DocClose on a link
  already let go of, and the lasting host there kept the document unsaved
  and never idled out (remote_ssh's LaTeX window, one host left a run;
  verification.md's traps).
- **The storage's edits.** `MCSourceStorage willReplaceCharacters` is
  called before each character replacement, while the store still holds
  the old text. `EditorController+Session.mm` installs it once
  (`installSessionHooks`): while `_liveHighlight` is on (the storage holds
  the active tab's source), the edit goes to the active tab's document as
  an operation (`storageWillReplace:with:view:`), widened to whole code
  points so a surrogate pair is never split, and the tab is made to follow
  the storage at once (`followStorage:`), so its `currentText` is never a
  copy from before the edit.
- **Edits outside the history.** A storage edit made outside a change of
  the text view's (no `shouldChangeText...` before it: the storage edited
  directly, which NSUndoManager kept no step for) goes as the host's edit
  outside the history (`Client::recordOutside`, `doc.edit` with flag 1):
  the turn's step closes first, the host applies it in no step and moves
  its history past it (`UndoHistory::foreign`), so the step before is
  undone where it moved to, and a step whose text it touched goes with
  everything older. `CodeTextView sessionChanging` says whether a change
  of the view's is going on (set by `shouldChangeTextInRange(s):`, cleared
  in `didChangeText`). The tab's undo manager's `removeAllActions`
  forgets the host's history too (`doc.forget`), the text kept.
- **Putting a tab away** (`stashActiveTab`): while the storage held its
  source it was the mirror, so its text goes into the tab without telling
  the host (`MCTab takeTextFromStorage:`). The tab's own copy can be older:
  a storage replaced whole outside the text view leaves the tab the text
  from before (`willReplaceAllCharacters`), and sending that difference
  again applied it twice on the host (CI, 2026-11-17: the host 4 units
  short of the tab in multiedit).
- **Texts set whole** (a CSV table's edit, a preview's, a background tab
  following the disk, a pending sort): `MCTab setSourceText:` sends the
  one range in which the old and new texts differ.
- **Read afresh** (`forgetHistoryOf:`, a reload by choice, a first read):
  the host's copy is reset to the tab's text, its history gone, and any
  text set whole in the same run-loop turn resets it again rather than
  being an edit.
- **Steps.** The edits of one run-loop turn are one step, as
  NSUndoManager's grouping by event made them: it opens at the first edit
  and closes on the main queue's next turn. Its name is the first given:
  `replaceRanges:withStrings:actionName:`'s name (`beginNamed:view:`, before
  the storage edits), or a later `setActionName:` on the tab's undo manager
  (`MCTabUndoManager`); with none, "Typing" when the edit came from
  `insertText:` or a delete or insert command (`CodeTextView
  sessionTyping`), which joins the step before while the caret stays put,
  else "Edit". `breakUndoCoalescing` and a selection set by anything but an
  edit (`noteSelection:`) start the next typing step anew. Typing at
  several carets comes named "Typing" through `replaceRanges:`, which
  then opens a coalescing step (`typingAtSeveralCarets:`) and leaves the
  host's coalescing unbroken, and the host's selections are every caret
  (`CodeTextView sessionSelectedRanges`), so the run joins by the core's
  rule (one replacement touching each caret; `undo:typing-several-carets`).
- **The language server sync** (`Lsp+Sync.mm`, `hostText`): the document
  on show is watched through the client (`Client::watch`, a copy of the
  host's text kept from the host's own edits), settled before each flush,
  and read for `didChange` and `didOpen`; the storage's edits still feed
  the `ChangeTracker`. A host text of another length than the storage's
  (an edit of the host's waiting to go in) is sent whole. The watch is let
  go when the document leaves the view and at shutdown.
- **Saving** is the host's write since stage 7's second write (below,
  "The Mac's tabs save through the host"): on a host that saves for apps
  the window asks its questions and `MCSessionDoc saveOnHostEncoding:bom:`
  has the host write the file; the window follows the host's writes for a
  page and its count of the tab as unsaved. On a host that does not (one
  lost, or from before), the window writes the file and tells the host
  (`MCSessionDoc saved`), as before. The disk checks, backups and
  auto-save's timing stay the Mac's.

## Undo is the host's

- `MCTabUndoManager` (EditorTab.mm), every tab's undo manager, is the
  host's front while the tab has a document: `undo`, `redo`,
  `undoNestedGroup`, `canUndo`, `canRedo`, the action names and menu
  titles ask the host, `isUndoing`/`isRedoing` say when its answer is going
  in, and `setActionName:` names the host's step. So everything that
  undoes through the tab's manager (the menu, the CSV table, the workspace
  edit applier's put-back, the GUI checks) undoes on the host. A group
  begun with event grouping off (the GUI checks' group around a simulated
  key) is a host step of its own, as it is an undo action of its own.
- NSTextView, `replaceRanges:` and completion's `MCAcceptUndo` still
  register on the tab's NSUndoManager stacks, which are never undone while
  the host owns the history (memory only, as before). **Trap (CI,
  2026-11-17):** turning NSTextView's `allowsUndo` off and answering its
  `undoManager` anyway made it register twice in every `replaceRanges:`
  (which turns `allowsUndo` off around `shouldChangeTextInRanges:`): it
  decides by the manager `undoManager` returns, not by the flag. Leave
  both alone. The host's own edit goes in with the tab's undo registration
  off.
- `undo:`/`redo:` on `CodeTextView` (answered only while the view shows a
  document on the host: `respondsToSelector:`) go to the host directly,
  with the menu item titled by the host's step. Edits are host steps named
  by `replaceRanges:`'s action name ("Completion" for an accepted item).
- An undo closes the turn's step first, then the host takes its last step
  back and the edit comes back before `undo:inView:` returns (in one
  process a round trip through the host's queue), with the selection the
  step started with: every selected piece of it (10,000 after typing over
  Select All Occurrences), else its first caret, as `replaceRanges:`'s own
  undo selected them. A step of several pieces (typing at two carets) is
  undone as one multi-range edit (`host:undo-multi-range`). A refused undo (the text it would change is not what
  it left) beeps and is logged; the host forgets the history.
- **A completion's late import** (`pendingAccept:resolved:`): the host
  cannot add to a closed step, so when nothing was typed since the accept,
  the word's "Completion" step is taken back on the host and the import
  and the word go in as one new step (the import is all before the word);
  an undo or redo on the host since the accept (`MCSessionDoc undoCount`)
  means the word was taken back, and the import is left out, as
  `MCAcceptUndo undone` said before.
- Known differences from NSUndoManager: a paste or cut is an "Edit" step
  (NSTextView named them); `registerReloadUndoForTab:`'s whole-text step
  is the host's ordinary step of the difference.
- **Follow-up: composing text.** Text an input method is composing
  (marked text) is in the storage, so it reaches the host as it is
  typed, and the commit replaces it there. The design sends only
  committed text; doing so means keeping the marked range out of every
  operation's offsets (the host's edits moved past it, the mirror's
  shifted by it) until the commit, which is a change of its own. It
  matters once a second screen shows the document.

## The host's edits

They come back through `MCSessionDoc hostEdited:` (the client's listener):
an undo's or redo's and, with a second screen, anyone else's. Into the storage through `replaceRanges:withStrings:
actionName:` as one multi-range edit when the operations are replacements
apart in the text (`Ot::asReplacements`), else one operation at a time,
with `applying` set so nothing is recorded; into a tab not in the storage
as its `sourceText`, then `tabTextChangedByHost:` (dirty, title, backups).

**Re-entrancy.** The client's waits (`settle`, `undo`, `undoInfo`, a first
`watch`) dispatch every message that arrived, wherever they are called:
the language server flushes before each request, and completion asks from
inside `NSTextStorageDidProcessEditing`. An edit of the host's that
arrives while the storage is editing (`editedMask` set, inside
`processEditing` and its notifications) is never put in there: it waits
(`deferredEdits`) for the next run-loop turn, and an edit of the mirror
made meanwhile is moved past it before it is recorded (`Ot::transform`),
and it past that edit. The normal dispatch is a main-queue block at the
top of a turn, never inside a text system callback.

## Checks

- `make test`: `host:*`, `ot:*` (the core), `host:undo-multi-range` (a
  two-caret step undone and redone whole), `host:outside-history` (edits
  outside the history move the steps, or drop the ones they touch;
  `doc.forget`), `host:watch-timeout` (a watch
  the host does not answer in time keeps no watcher, and its late answer
  is dropped), `settings:*` for the key.
- CI's macOS job runs the editing suites a second time with the setting on
  (`MUTIBLE_SESSION_HOST=on`, `MUTIBLE_HOST=loopback`,
  `MUTIBLE_HOST_DELAY_US=200`), a step of its own after the halves ("GUI
  checks with the session's host"): keystroke, multiedit, editor_keys,
  auto_close, save, backups, lsp_sync, snippets, format, git_conflicts and
  test_gutter.
- `make guitest`: at every suite's end the harness settles with the host
  and fails the suite (`FAIL [suite] the session's host and the window it
  renders differ`) unless every tab with a document has the host's text,
  nothing of the host's waits to go in, and the host reported nothing
  wrong (`CheckSessionMirrors`, `MCSessionCheckTabs`). With the setting off
  no tab has a document and the check does nothing.
- `MUTIBLE_HOST=loopback` puts every message through the protocol's
  encoding and back; `MUTIBLE_HOST_DELAY_US` delays each one on the host's
  thread. Errors the host reports go to the log (`os_log`, subsystem
  ai.ible.mutible, category session).

## Traps

- **bash's readline writes the pty's size back** (`term:size` on CI,
  2026-11-21): each time it takes the terminal (every prompt, and after a
  SIGWINCH) it reads the size and sets it again (`set_winsize` in
  `rltty.c`), so a resize between the read and the write is undone. The
  pty was left at the old size while the host's screen, every renderer
  and `TermShell` said the new one, and `fit()` saw nothing to do at the
  next resize (it compares with the screen). A typed command followed at
  once by a size change (a typist going, a quick second resize) lost it
  under load; zsh does not do this, macOS's `/bin/sh` is bash 3.2. For 5 s
  after it resizes, `Host::look` (on output, and every 200 ms) checks the
  pty against the size it set and puts it back (`Pty::keepSize`, a new
  SIGWINCH); after that a program's own `stty cols` stands. A check of the
  pty's size waits for it to agree with the host's screen (`SizeRig::sized`).
- **Cookies are not kept apart by port** (the browser view, 2026-11-18):
  a cookie for 127.0.0.1 goes to every port of it, so a view's credential
  is named for its port and scoped to its own path (`/v/ID/`); scoped to
  `/` it would reach any dev server the page frames in its browser pane.
  And `SameSite=Strict` is not sent on a navigation from another site, so
  the browser's id (only a name) is Lax, or a link clicked in a chat page
  would make the browser look new and forget that it was remembered.
- **`history.replaceState` runs first in the page's script**, before the
  socket opens; the page's own requests use `viewBase` (`{{BASE}}`), never a
  path relative to the address, which changes under them.
- **A page's socket is taken whatever its credential's state** and told
  `waiting`, `denied` or `expired`: refused at the upgrade, a page cannot
  tell why and reconnects every 2 s for ever. Only a socket with no
  credential cookie at all is refused (403).
- **A tree listing runs on the host's thread**, between typing messages;
  hence `kMaxListed`. Stage 7's bigger reads go on the host's workers
  (`ReadWorkers`, "Quick Open and Find in Folder in the page", below:
  "files" and "search"); the listings, a file's read and the host's save
  (synchronous, an F_FULLFSYNC each) are still on its thread for now.
- **A search is several FsData for one request** (the last with "done"):
  the client keeps them apart from the one-answer reads
  (`requestStream`, `takeStream`; `replies_` holds one answer a request,
  and a second would overwrite the first). Only a renderer that asked
  with `requestStream` gets them, and only from a host whose Welcome has
  flag 8, so no renderer from before them ever sees two answers. A
  "cancel" has no answer: the client sends it with a request number it
  never waits on, and drops what still comes for the cancelled request,
  forgetting it at its last answer (always sent, saying "cancelled").
- **Replace in Folder is an FsRead op, and FsRead passes
  `refusedFromViewer`** (a reader may read): `Host::onReplace` refuses a
  renderer that only reads itself. Any new op that writes must do the
  same, and be offered by a Welcome flag (16 here), or an older host takes
  it for a read it does not know (harmless) or, for DocSave's "saveAs",
  for a plain save of the old file (not harmless).
- **A page's untitled document is a view seat's only** (DocOpen flag 2):
  nothing keeps it but the host, which drops it once no renderer has a
  seat and it is still empty (`dropEmptyPageDocs`); with text it is an
  untitled buffer the host keeps and backs up until it is saved.
- **The host follows no document an app's window has open**
  (`shownByApp`, stage 7's watching): the window follows its own tab and
  sends its reload as an edit, then DocSaved; the host following it too
  would apply the reload twice (the window's edit moved past the host's,
  inserting the new text again). A page's Reload is refused the same
  way.
- **FSEvents names folders as the system spells them** (/private/tmp for
  /tmp): each change is spelled again under the root as it was given, and
  a document whose path is spelled otherwise than the watched root is
  matched by its folder's real place (`Doc::realDir`). Its journal also
  trails a little: a folder made just before a stream starts can still
  come as a change after it (`diskwatch:system` lets it pass first).
- **g++ cannot read CoreServices' headers** (blocks in MDItem.h, xpc's
  attributes), so the Mac's FSEvents watcher is built only with clang;
  under `make test CXX=g++-16` on the Mac `Watcher::make()` is null and
  the `diskwatch:system`, `headless` and `page` groups say they were
  skipped. The core links `-framework CoreServices` on the Mac
  (`CORELIBS`: the tests and `mutible-cli`).
- **inotify watches one folder at a time**: a folder made must be walked
  as it comes (IN_CREATE with IN_ISDIR) or a file in it is never seen, and
  a folder moved keeps its watches under the old name (IN_MOVE_SELF drops
  them). A walk of a large folder takes a while, so it runs on the
  watcher's thread, never the host's; `Watcher::settled()` says when the
  last `watch()` was applied (`SessionHost::diskWatchSettled`, for checks).
- **A watch is a read, not a new kind**: FsRead's "watch" to an older
  host is answered "unknown op"; FsChanged and DocDisk go only to Hello
  flag 32, DocReload only to a host whose Welcome has flag 4 (the trap
  below).
- **A message kind a peer does not know drops the connection**, both ways
  (`takeLines` takes a line that does not decode for one that is not a
  message): a new host sending DocDirty to an app from before it, or a
  renderer sending DocSave to an older host, would cut the link mid
  session. New host-to-renderer kinds go only to renderers whose Hello
  asked (DocDirty: flag 8), and new renderer-to-host kinds only to a host
  whose Welcome offers them (DocSave: flag 1, `Client::hostSaves`).
- **The host's saved text is not proof of the disk.** DocOpen's text
  counts saved with no stamp, and an app's DocSaved resets the stamp to
  none, so the host never assumes the file holds its saved text: with no
  stamp of its own write, `saveDocument` reads the file and compares
  before writing (and takes the encoding from it, since the host's
  `Model::Document` defaults to UTF-8 for a file an app read as
  Windows-1252).
- **Dirty is a whole-text compare when the lengths match**, so the host
  compares for DocDirty only while some renderer hears it (`tellDirty`):
  an app typing over a selection in a 25 MB file would otherwise compare
  25 MB a keystroke on the host's thread with nobody listening. Since the
  Mac's tabs save through the host its clients always hear (they need the
  writes, DocDirty flag 2), so the host compares for every edit of a
  document the Mac shows; the Mac's own `noteEdited` makes the same
  compare on the main thread, so this is a second thread's copy of a cost
  the editor already pays, not a new one on the keystroke's path.
- **Never DocSaved after the host's own write.** An app's DocSaved resets
  the host's stamp to none, so the host's next save would read the file
  to compare it; the Mac's host path takes the stamp from DocSaveDone and
  sends nothing more (`writeTextThroughHost:`). DocSaved stays for the
  window's own write (a host that does not save for apps) and for the
  times the window's saved text moves without a save (below).
- **The host writes its own text, not the one handed to the writer.**
  `writeText:toTab:interactive:` is given a text; through the host, the
  tab's text must be that text first. A tab behind with a keep-sorted
  sort (`saveTab:`) takes the sorted text as one edit (`setSourceText:`,
  so the sort is a host step, not a `pendingSort` waiting for the tab to
  show); the storage is never set behind the view's back, and a tab on
  show always writes what it holds (`hostWritesText:ofTab:`).
- **A wait dispatches others' edits into the mirror.** The save's
  `settle()` can put a page's typing into the storage while it waits, so
  the callers' old `sourceText = text` after a save would send that edit
  back undone (`saveCurrentFile:`, `writeTabForAutoSave:` now set it only
  when it is still the tab's text), and the text the file holds is the
  tab's only when the host wrote the version the mirror is at
  (`MCHostSave inStep`), else it is read from the file.
- **The host's count of the tab is taken only when the mirror is the
  host's** (nothing of the tab's document unconfirmed, `unconfirmed(doc)`,
  none of the host's edits deferred: `mirrorInStep`), at the top of the
  next turn, the latest of
  those heard before it, and not when the tab's text changed meanwhile
  (`textGeneration`): a reload's edit and then its DocSaved would
  otherwise flash the dot. Never for an untitled buffer, a deleted file,
  a held tab not shown yet, or a tab not read: their unsaved state is more
  than their text against the file.
- **The host acknowledges an edit before the DocDirty it caused**
  (`handle` runs `onEdit`, which sends DocEdited, then `tellDirty`), and
  DocSaved needs no ack, so the edit's ack lets a DocSaved queued behind
  it out while the edit's "unsaved" is still to be taken: `mirrorInStep`
  held (nothing unconfirmed), the "unsaved" reached the tab a turn later,
  and the DocSaved's "saved" only a round trip after that. Every clean
  tab's reload flashed its dot, and the save suite's reload step failed
  `!c.dirty` when it looked in between (CI's session-host pass on #296,
  2026-11-21; GTK's port of the dot met the same, #297). The core's
  `Client::saved` and `savedAs` now fence the dirty listener: a Ping goes
  behind the DocSaved, DocDirty heard before its Pong is held, and the
  latest held is told at the Pong (`dirtyFenced`, `host:dirty-fence`
  forces the order). No protocol change, and any app that calls
  `saved()` gets it; never tell the listener a DocDirty that a DocSaved
  of the renderer's own is still behind. The GUI check: `save`'s reload
  step counts `MCDirtyFromHostMarks` (every time the host's count marked
  a tab unsaved) after waiting on `savePending`. The same CI picture
  showed a second dot, stuck on a tab reloaded two steps before
  (enc.txt): its late "saved" came while another tab's typing was in
  flight, and `mirrorInStep` then counted every document's unconfirmed
  messages, so the notice was dropped and, the host telling only flips,
  never came again. A notice about one document is judged by that
  document's messages alone (`Client::unconfirmed(doc)`).
- **Where the window's saved text is not the mirror, the host is told.** A
  clean tab following the disk (`takeDiskRead:intoCleanTab:`) sends its
  reload as an edit, which the host would count unsaved against the old
  text: DocSaved follows it. Keep Mine on focus (`checkExternalChange`)
  and a held tab's first read (`loadActiveTab`) count the buffer against
  the file's text now: DocSaved flag 1 with that text (`savedAs:`), sent
  only to a host whose Welcome has flag 2, since an older host would take
  it for "the buffer was written".
- **The host acknowledges an edit before the DocDirty it causes**
  (`Host::handle` broadcasts, then `tellDirty`), so on GTK a reload's
  edit followed by its DocSaved reaches the document as "unsaved" with
  nothing unconfirmed (the ack in, the DocSaved out), before the
  DocSaved's "saved": taken at the next turn, it would flash the dot.
  The client fences it (#299: `Client::saved` and `savedAs` send a Ping
  behind the DocSaved and hold the document's DocDirty until its Pong,
  passing on only the latest), and `Document::hostDirty` judges a count
  by that document's own unconfirmed messages (`Client::unconfirmed(doc)`),
  never every tab's; GTK's own stopgap (`toldSavedAt_`) is gone. GTK's
  own compare runs on every edit, so the host's count matters only where
  the two disagree, and those tells are what keep them agreeing.
- **The window's edited mark is every tab's** (`documentEdited` is
  `hasUnsavedChanges`): a check that one tab became clean reads that
  tab's `dirty` and its strip item's dot, never the window's mark, which
  stays set while any other tab is unsaved (host_reattach's first CI run
  of stage 7 waited 15 s on it with two other tabs unsaved).
- **GtkStack moves the keyboard to a tab's first pane** when it shows
  another tab with the keyboard in the one going ("Terminal splits in the
  record"): `TerminalDock::activate` hands it to the tab's active pane.
- **Every accepted connection is a descriptor of the app's**, on the Mac
  at the default limit of 256: the server once took idle loopback
  connections without limit or deadline, and any local process could
  hold them until the app's opens, saves and backups failed with EMFILE
  (round 10's defect 10). Keep the cap and the request deadline
  ("Connections" above) on anything new the server accepts.
- **Confine with `confinedPath`, never by spelling.** A path from a page
  is held inside the folder by its `realpath` (symlinks followed) and
  must not hold "..", ".", empty names or a leading '/'; the Mac's `open`
  trusts that check.
- **A typeset is kept by the document's real path, not served by it**
  (R3's third slice): the app may publish a typeset for any file, one
  outside the folder too, so `/typeset/` checks the request's path with
  `openLocalFile` before it looks the PDF up; never serve an entry
  because the key matched. `/typeset-page/` makes the same checks, and
  its pictures are kept by that real path too.
- **The browser keeps no place in a PDF it frames.** Its viewer offers
  the page no scroll position, and a new address loads from the top, so
  the reader's place needs pictures in a scroller of the page's own
  (`/typeset-page/`). Draw them with CoreGraphics, not PDFKit: they are
  drawn on the server's threads.
- **A preview made in code typesets at once.** `LatexView`'s init runs
  `compileNow` before its caller can set `onTypeset`, so the first
  "working" is never heard: whoever makes one says its state afterwards
  (`typesetOf:view:`), and `typesetting` counts the typing debounce, or a
  page told "failed" would wait for a typeset already due.
- **The review's reading follows links** (R3's fourth slice):
  `readUncommitted` reads the work tree with `readFileStable`, so an
  untracked link to a file outside the folder had its target's text in
  the diff. Every read the page gets goes through `confineReview`, which
  makes such a file a link's note; never send a `Read` that skipped it.
- **Nothing may wake a closed pipe.** `GitReads`' thread outlives the
  server; `~Server` resets `git_` before the wake pipe closes, and the
  wake is cleared under the reads' lock.

- **Never edit the storage from the hook.** `willReplaceCharacters` runs
  inside the storage's edit: it records and sends a message, nothing else
  (no layout, no other edit, no wait).
- **`_liveHighlight` decides** whether a storage edit is the active tab's
  source. It is off whenever the storage holds something else (a preview,
  a message), as CLAUDE.md's rule already says; an edit made with it off
  while the storage holds source would go unrecorded, and the mirror
  check fails the suite that made it.
- **A whole fill is never an edit.** `displaySourceEditable` and the
  large-file emptying in `makeEditorReadOnly` turn `_liveHighlight` off
  first; showing a tab again puts its own text in, which the host already
  has.
- **UTF-8 cannot carry a lone surrogate.** Opening and resetting a
  document send UTF-8 (`doc.open`, `doc.reset`); a text holding one (none
  read from a file: such a file goes to Quick Look) becomes U+FFFD in the
  host's copy, and the mirror check would say so.
- **The host keeps one UTF-16 copy of a document** (2026-11-21), about
  2.2 times the file's size for ASCII: Model::Document's saved text is a
  `Frozen` (Text.h), the text's own chunk strings as they were when read
  or written, which edits replace and never change, so saved and current
  share every chunk not edited since, and dirty() skips those (exact
  otherwise, unit by unit). DocOpen and DocReset decode their UTF-8
  straight into chunks (`Text::fromUtf8`), with no whole UTF-16
  temporary, and the message's UTF-8 is let go of at once. A reset goes
  into the log, as two more copies (the text in both units), only when
  another renderer has the document open, its sender watches it, or the
  sender sent no seq; the sender's base becomes the reset's version, its
  next edit going only after the acknowledgement. The client keeps no copy
  of a reset's text in its message in flight. `host:memory` counts it
  (AllocCount.h, the test binary's operator new, not under the
  sanitizers, whose runtimes have their own; MC_HOST_MEMORY_MB): for a
  24 MB file of 80-byte lines the host went from 99.6 MB (Mac's DocOpen)
  and 195.6 MB (GTK's empty DocOpen then DocReset, two copies in the log
  until the next edit) to 52.9 MB, with 76.8 MB at most while opening
  (was 172 and 412); 240 MB: from 996 and 1,956 MB to 529 MB. What the
  language server's sync keeps (the client's watched copy, a Text, and
  the server client's own) is on top: large-file mode has no server.
  `Document::savedText()` copies the whole saved text; ask `savedIs`,
  `savedSize` and `differsFromSaved` instead where that will do.
  `Text::kChunk` is 1,020 units so a chunk's string is 2,048 bytes in
  libc++ (macOS's allocator rounds 2,050 up to 2,560).
- **`Client::dispatch()` takes only what was queued when it was called.**
  A listener that acknowledges terminal output as it takes it (the
  `term:*` rig, `SessionWeb`'s server thread) lets the host send more at
  once; when dispatch() ran until the queue was empty, it never returned
  while `yes` printed no slower than it was taken, and the caller's
  deadline was never read (core tests under TSan hung in `term:credit`,
  2026-11-18; a probe saw one call run 20 s). What arrives meanwhile gets
  its wake, so a renderer that dispatches from its wake loses nothing; a
  caller that wants what its own processing set off (a synchronous test
  net) calls it again, or `settle()`. `waitFor` reads its deadline after
  every message, and `SessionHost::inspect` waits at most its timeout, so
  a hang on the host's thread fails a check instead of hanging it
  (`term:dispatch`).
- **A scrolled window gives a scrollable child its own size**, whatever
  the child asks for (GTK's): VTE held at a larger pty never grew (step
  2), and growing it by negative margins drew a Gtk-WARNING on every pan
  (step 3). A child laid out larger or smaller than the view sits in a
  scrollable box of its own that passes the adjustments through
  (`linux/src/TerminalFrame.{h,cpp}`, "VTE pans").

## Terminals on the host (stage 5, the Mac)

With the setting on, a grid terminal opened from then on (`TerminalView
onSessionHost`, decided in `initWithDirectory:` for its life) has its
shell on the process's host: `Shared::Pty` on the host's thread, the
host's headless screen and events, and any other renderer of the host
(the browser's view, a scripted client) able to attach, see its screen
from a replay and type into it. Line mode keeps its MCPty: its log reads
the tty's echo flag and modes directly, and it is a fallback for a
release. With the setting off nothing changes, MCPty included.

- **Opening.** `startShell` builds the environment as before (the
  integration's ZDOTDIR and nonce, `BROWSER`, `MUTIBLE_TERMINAL_ID`,
  `MUTIBLE_PID`, the venv and IDE link variables) and sends it as a
  `TermSpec` (`/bin/zsh -zsh -i`, the grid's size, the scrollback, the
  nonce) under a new terminal id per shell (a restart is a new id, so an
  old shell's late `TermExited` never ends the new one). It then
  `settle`s, so the shell's pid (`TermOpened`) and the host's first look
  at the tty are there before anything asks whether a shell runs:
  `runCommand:` starts one only when `shellPid` is 0. The shell is the
  app's child, as MCPty's was, so the Processes panel's tracking,
  `KERN_PROC_TTY` for background jobs, `proc_name` for the close
  question and the exec-into-another-shell poll all work as before.
- **Output.** `MCHostTermListener` (one per view, for its life; anything
  for a terminal id the view has let go is ignored) appends the host's
  bytes to the backlog, which `drainBacklog` parses in slices as before
  and acknowledges (`ackTerminal`) as each slice is parsed, so the host
  stops reading a program past 1 MB the screen has not taken, as MCPty's
  reader did. The view's own `TerminalStream` and `TerminalScreen` read
  the same bytes, so marks, the integration's events, the typing queue,
  titles, links and find are the code they were; the host's `TermMarks`
  and `TermShell`'s marks are not used.
- **Input.** `sendBytes` is `terminalInput`: keys, pastes, `typeLine:`,
  the private ZLE keys, and the screen's own replies (DA, DSR, OSC
  colors), which the host's screen never answers. What one run-loop turn
  sends goes as one write (4 KB or more at once), as MCPty's queue wrote
  it back to back. **Trap (CI, 2026-11-17):** sent as two messages,
  terminal_paste's Ctrl+D then Ctrl+C reached the shell apart: the D
  ended cat, and the C came during zsh's precmd and cut its prompt mark
  off, so the terminal stayed "running cat". The screen's own replies
  (`takeReplies`) go apart from the keys (`sendReplies:`: the turn's keys
  flushed first, then `terminalInput(t, replies, true)`), marked as
  answers, so they never take the size (below).
- **Size** (2026-11-18, stage 6's rule followed): `updateWindowSize` says
  the view's size to the host (`resizeTerminal`, no pixel size:
  `TermResize` has none) and does not resize the screen. The screen
  takes the pty's size from `TermShell`'s `cols` and `rows`
  (`hostShell:`), at the place in the output where the host's screen
  reflowed: each new size is queued with the backlog's length then
  (`_ptySizes`), and `drainBacklog` parses up to it, resizes
  (`takePtySizes`), and goes on. So a program another screen sized is
  never reflowed to fit the window, and when the window types (keys,
  pastes, `runCommand:`, all `TermInput` without flag 1) the host gives
  it its own size before the keys are written. `placeGrid` lays the grid
  out at the screen's size: a smaller pty at the top left with the rest
  empty (the grid's frame is the view's bounds), a larger one in a frame
  larger than the view, clipped by it (`clipsToBounds`, which is off by
  default since macOS 14) and moved after each slice of output so the
  cursor's cell stays in sight, as tmux pans; scrolled back, it stays
  put. Off the host, and with no shell, the screen is the view's size
  as before.
- **The tty.** What read the master reads the host's `TermShell` (the
  host looks after every read, 30 ms later, and every 200 ms):
  `ptyForeground` (`tcgetpgrp`: `busy`, `canTypeNow`'s shell-owns-it,
  `foregroundJob`, background jobs, the close question, Claude Code's
  binary), `ptyRaw` (ICANON off: `canTypeNow`), `ptyHidesInput` (ECHO off
  with ICANON on: secure keyboard entry) and `ptySignalsOff` (ISIG off:
  the screen's `setRawTty`, zsh's widths at the prompt). `TermShell`
  gained `signalsOff` for that last one, and the host's own screen now
  uses it too (it used ICANON, so ZLE's prompt counted clusters there).
  Each `TermShell` that arrives runs the hidden-input check and the
  typing queue, since the raw tty `canTypeNow` waits for can come after
  the B mark's bytes.
- **Closing.** `stopShell` is `closeTerminal`: the host closes the
  master, sends SIGHUP, and reaps, SIGKILL 2 s on. The shell's exit is
  `TermExited` after its last output (`shellExited`, as before); a shell
  that could not start says why on the screen.
- **What other screens see.** Every renderer of the host sees every
  terminal on it (the state's `terminals`); the browser's view of one
  window (`SessionBrowser`) shows only that window's, which the window
  reports with its tabs (below, "One window's terminals"). Notes a renderer
  writes on its own screen ("Process exited", the shell's end) are only on
  that screen. Terminal size follows the renderer that last typed
  (stage 6's **Size**, and **Size** above): the browser's view says the
  size of the page that typed there last (`tsize`, below), so a page that
  only looks never shrinks the window's terminal.

Checks: `make guitest SUITES=terminal_host` (the setting turned on by the
suite: the shell is the host's; a command typed on the Mac is on the
host's screen and on a second renderer's, attached through
`MCSessionConnectViewer` with its replay; a command that renderer types
runs in the Mac's terminal and the marks see it end; the size follows
whoever typed: the second renderer's smaller size kept but not taken
until it types `stty size`, then the pty, the host and the Mac's grid at
its size and the grid's frame the view's, the Mac's `runCommand:` taking
its own size back, the second's answer (flag 1) moving nothing, a larger
size drawn in a larger frame clipped with the cursor's cell inside the
view; the terminal goes on after it leaves). `terminal_pty` checks the host's teardown with
`MCSessionInspectTerminal` (its master, write buffer and reaping) when
the host owns the pty. CI's pass with the host runs terminal_pty,
terminal_marks, terminal_paste, terminal_exec, terminal_keys, run_file,
attention and terminal_host. `make test`'s `term:host` checks the modes
the host reports (`echoOff`, `raw`, `signalsOff`).

## The headless host (stage 6, core and CLI)

`mutible host --folder DIR` runs the session's host for one folder with no
window, and `mutible attach --folder DIR --dump` is the first renderer that
reaches it over a socket. Both are in `mutible-cli` (the Mac's
`Contents/MacOS/mutible-cli`, and the GTK binary, which hands the control
channel's subcommands to the same `mutibleCliMain`), built from the core
alone: `src/SessionServer.{h,cpp}` over `SessionHost`. GTK attaches with
`editor.session-host = headless` (below, "GTK attaches"), and the Mac too
(below, "The Mac reattaches").

- **The socket.** `host-<FNV-1a of the resolved folder, 16 hex>.sock` in the
  first of `ControlChannel::socketFolders()` (ControlPaths.h, now shared by
  the CLI: `$MUTIBLE_CONTROL_DIR`, else `$XDG_RUNTIME_DIR/mutible` or
  `/tmp/mutible-<uid>` on Linux, `$TMPDIR/Mutible` and the user's own
  temporary folder on the Mac). The folder is made 0700 and used only when
  it is a real folder of the user's that nobody else can enter; the socket
  is 0600; the server refuses a peer of another uid (`getpeereid`,
  `SO_PEERCRED`), and the renderer refuses a host of another uid. The app's
  sweep of `<pid>.sock` files never touches `host-*` names
  (`pidFromSocketName` gives 0). `attach` checks that the host's state names
  the folder it asked for.
- **One host per folder.** A `host-<hash>.lock` beside the socket is
  `flock`ed for the host's life; a second host fails to take it and exits 0
  naming the first's socket. Holding the lock, any socket already there is a
  dead host's and is removed before `bind`. The lock file is never removed:
  unlinking it would let a host starting at that moment lock a fresh file
  while another still holds the old inode.
- **The wire.** One message a line, `encode()`/`decode()` of
  SessionProtocol (terminal bytes base64), the same as `MUTIBLE_HOST=loopback`.
  The server's own thread polls the listening socket, a wake pipe and every
  connection, non-blocking; the host's Sink (on the host's thread) only
  appends to a connection's buffer under a lock and wakes it. A connection
  whose buffer passes 512 MB, or that sends a line that is not a message,
  is dropped. `HostLink` is the renderer's side: blocking writes under a
  lock, a reader thread delivering to `Client::deliver`; `close()` shuts the
  socket down, joins the reader, then closes. No SIGPIPE either way
  (`MSG_NOSIGNAL`, `SO_NOSIGPIPE`).
- **Attaching** is what the protocol already had: Hello, `StateQuery`
  (the folder, windows, documents, and now terminals: id, size, pid, the
  shell's state, how many renderers show it), `DocOpen` with an empty text
  for each document wanted (the host answers with its text, which the
  client hands the listener as one insertion), `TermAttach` for each
  terminal (a `replay()`, then live output). **Terminals have several
  renderers now**: the one that opened it and every one that attached
  since all get its output, shell state and marks; the pty is read while
  every one of them has credit; `TermClose` from any ends it and tells the
  others (`TermExited`); a renderer that goes is dropped from each, and a
  terminal nobody shows keeps running, its output going only into the
  host's screen. Detaching (the connection closing) is `Host::disconnect`:
  documents, windows and terminals stay.
- **Size** (tmux's `window-size latest`, 2026-11-18). A renderer's
  `TermResize` is its view's size, kept as that renderer's
  (`Term::Viewer`). The pty and the host's screen take the size of the
  renderer showing the terminal that typed into it last and has said a
  size; before that, the opener's (its `TermSpec`) while it shows it;
  else the first renderer that attached with a size; with none, the pty
  keeps its own. The size moves before the typed bytes are written, and a
  renderer going hands it on by the same rule. Typing is `TermInput`
  without flag 1: flag 1 (`terminalInput(t, bytes, true)`) marks an
  emulator's answer to a program's query (DA, DSR, OSC colors), which
  every renderer's emulator sends and which would otherwise hand the size
  to whichever answered last. `TermShell` carries the pty's `cols` and
  `rows`, so every renderer hears a change where the host's screen
  reflowed in the stream. A renderer draws its emulator at that size,
  never reflowing a program's screen to its view: a larger pty clipped
  around the cursor (tmux pans), a smaller one at the top left with the
  rest empty. It keeps sending its view's size, so its next key gives the
  pty that size with no other message. With one renderer nothing changed. A
  size a program wrote back (bash's readline, Traps) is put back for 5 s
  after the host resized.
- **Lifetime** (the owner's answer): `run()` returns once there has been no
  connection for `idleMs` (10 minutes; `--idle-minutes`, fractions allowed,
  for checks) and `Host::busyReason()` is empty: no document dirty, no
  terminal whose integration marks a command running, and none whose
  foreground process group is not the shell's. While something is unsaved
  or running it lives on, looking every second (a quarter of the idle time
  when shorter), and ends at the first look after that clears. The count
  starts at launch and again whenever the last renderer goes. Ending
  destroys the `SessionHost`, which hangs every shell up (SIGKILL for one
  that stays), removes the socket and keeps the lock file.
- **Signals.** `mutible host` blocks SIGINT, SIGTERM and SIGHUP before any
  thread starts and takes them on a thread of its own with `sigwait`, which
  stops the server as the lifetime would; the shells get a clean mask
  (HostPty.cpp resets it after the fork). It runs in the foreground; detach
  it with `&` or `nohup`.
- **`attach --dump`** (`Shared::dumpSession`): `== host DIR`, then for each
  document `== document ID PATH (version N, saved|unsaved)` and its text,
  then for each terminal `== terminal ID (COLSxROWS, shell PID[, running
  CMD][, in CWD])` and its screen as a fresh `TerminalScreen` draws the
  host's replay (trailing blanks dropped). It attaches to the terminals to
  get the replay, then closes the link, which detaches.

### Checks

`make test`'s `hostserver:*` groups (`tests/session_server_tests.inc`): a
host on a scratch socket in the test process, renderers as `Client` plus
`HostLink`. One per folder (a second start is Running, a stale socket is
replaced, an open socket folder refused); two renderers typing at once
converge with the host, one detaches, the other edits on, it attaches again
to the same text and undoes the other's step; a terminal's output while
nobody is attached reaches the host's screen and the next renderer's
replay, two renderers hear the same output, and closing it ends the shell;
the lifetime with a 150 ms timer (no renderer, an unsaved document kept and
then saved, a running command by the marks, a foreground `sleep` in `sh -i`);
the command line's parsing. Real sockets and shells, under TSan in CI.
`term:size` (`tests/session_terminal_tests.inc`) holds the size rule to the
pty's own winsize and `stty size`: up to four renderers on one terminal,
the opener's size until another types, a resize from one that is not the
typist kept but not taken, an answer that is not typing, the typist going
(to the latest typist left, then the first attached), one alone, and a
stale size written back to the pty (as readline does) put back.

### Ids (done, 2026-11-18)

Each connection's Welcome carries an id base in `v`, a multiple of
`kIdRange` (2^32, SessionProtocol.h), and the renderer takes the ids of
everything it opens on the host from it: `Client::newId()` gives base + 1,
base + 2, ..., one counter for documents, terminals and windows. Bases are
slots 1 to 2^21 - 1, so every id is under 2^53 and the browser page's JSON
numbers (and Json's doubles) carry it exactly; Json writes every integer
under 2^53 as its digits. The host gives each slot once, passing over any
in whose range it holds an id all the same, then (after two million
connections) the first slot no live renderer has and in whose range no
document, terminal (dying ones included) or window is held
(`Host::chooseIdBase`). Ids below 2^32 are in no base's range.

- **What the host holds keeps its id.** A renderer attaching opens a held
  document or terminal under the id `StateQuery` names; only new things
  take new ids. A renderer that connects again gets a new base.
- **Settle after `connect()`**: the base comes in the answer to its Hello.
  Both apps do (`SessionLink` on GTK and the Mac); `newId()` before the
  Welcome was taken settles first, and gives 0, never an id, when no host
  answered (or none had a slot left, or 2^32 ids were used).
- GTK's documents (`Document`), terminals and windows take `newId()`; the
  window's host id is mapped from its `Model::Session` id in
  `SessionLink.cpp`. The Mac's `MCSessionDoc`, host terminals and the
  session browser's window do too.
- Nothing persisted holds a host id: sessions keep tabs by path, backups
  have their own UUIDs, and the save planner's ids last one run.
- Checks: `host:id-bases` (three renderers through the encoding, slots
  coming round, the largest base), `host:new-id-before-welcome`,
  `hostserver:id-bases` (documents and shells of two renderers over the
  socket) and `sessionweb:big-ids` (the page's JSON).

### For the GTK and Mac attach steps

- Tabs are still reported, not decided (4a's note): a second renderer reads
  `windows` from the state but cannot change them through the host until
  `Model::Window`'s callbacks are data.
- Size: done in the host (stage 6's **Size**), and followed by the Mac's
  grid ("Terminals on the host", **Size**) and the page (`tsize`, and the
  view following `TermShell`; 2026-11-18). GTK's VTE sends its answers
  as answers and follows the pty's size since step 2 ("GTK reattaches",
  below): clipped when larger, panned to the cursor since step 3, and at
  the pty's own grid when smaller, so plain output wraps where the pty
  wraps (2026-11-18, "VTE pans").
- The disk's questions are the app's while one of its windows has the
  document open; the host writes the file, for a browser's page (stage
  7's first write, "Saving through the host", below) and for the Mac's
  and GTK's windows (its second and third writes), and follows the disk
  for what no window has ("The host watches the disk", below). Backups are
  the app's while one of its windows has the document open, and the
  headless host's once none has (step 3, below).

### GTK attaches (stage 6, step 1)

The GTK app reaches its hosts through `linux/src/SessionLink.{h,cpp}`
(linux/HANDOFF.md item 99): one `SessionLink::Link` per folder its windows
show (resolved; `forFolder`), shared by every window on the folder, each
with its own `Client` in code points and its own ids (`newId` from that
client's base, so ids of two hosts never meet in one client).

- **Who holds a link.** The window (`App::link`, made in `newWindow`
  before the editor, and anew in `openFolder` after the old tabs closed:
  `Editor::setSessionLink` tells the old link the window closed and the new
  one its tabs). The editor opens each new `Document` on its link, and the
  document keeps it for its life (`Document::sessionLink`); each
  `Terminal` gets its window's link when made and keeps it, so a terminal
  started before Open Folder stays on the old folder's host. The language
  server sync follows a document's host text through that document's link
  (`watched` maps each id to its link). The harness's mirror check groups
  documents by link (`checkDocuments`) and checks the window's tabs on the
  window's (`checkWindow`). A link goes when the last holder lets it go:
  an in-process host's thread ends, a headless one is detached from.
- **Where the host is**, read when a link is made, so a GUI suite switches
  between windows with `EnvLock::envSet`. `MUTIBLE_HOST` wins: `socket`,
  `inprocess`, `loopback`. Unset, `editor.session-host = headless`
  (`Settings::sessionHostMode`, a third value; `sessionHost()` stays true
  for it, so the Mac takes it as `on`) means socket; `off` and `on` both
  mean in-process on Linux. **The default stays in-process until step 2**
  (reattaching, and closing a window detaching), or every folder a user
  opened would leave a host with nothing to reattach to it; the default
  flips on both apps together later.
- **Socket.** `findHostSocket(resolveFolder(root), socketFolders())` and
  `HostLink::open`; a socket nothing listens on, or none, gets a host
  started as this program (`/proc/self/exe host --folder DIR`, with
  `--idle-minutes` from `MUTIBLE_HOST_IDLE_MINUTES`): forked twice with
  `setsid` between, so init (or the nearest subreaper) is its parent and
  reaps it; stdin `/dev/null`, stdout and stderr
  `$XDG_STATE_HOME/mutible/host-<hash>.log`, nothing else of the app's
  open files (`close_range`), signals at their defaults, the environment
  copied under `EnvLock::EnvRead` before the fork. The window waits up to
  5 s for the socket (the main thread, 20 ms polls; a host starts in a few
  milliseconds), connects, settles and checks `idBase()`. A host that
  answers and refuses (another user's), a host that does not come, or no
  Welcome: the in-process host for that folder, and one stderr line saying
  why. The GUI harness's binary takes the subcommands too (Harness.cpp's
  `main`, before anything of the checks), since the host it starts is
  `mutible-guitest host`.
- **Delivery** is as before: the link's reader thread (or the in-process
  host's) calls `Client::deliver`, whose wake queues one main-loop dispatch
  of the link; the idle source holds the link weakly (`Link::Wake`), so no
  other thread ever holds the link itself.
- **The host going** (killed, its socket closed): `HostLink`'s `closed`
  calls `Client::hostLost` (new in the core, additive; `HostLink::connect`
  does it too), after which the client sends nothing, every wait (settle,
  undo, `undoInfo`, the queries, a first `newId`) returns at once, and
  `undoInfo` says nothing can be undone (`hostserver:host-gone`). The link
  says so once on stderr and to its listeners: the window's status bar
  (`flashStatus`) and each terminal on it, which writes a line, drops its
  shell (it ended with the host's pty) and starts none again. Documents
  stay open and editable and save as before (saving is the app's); undo
  and redo do nothing in them. Step 2 reconnects (below).
- **Quitting** calls `SessionLink::detachAll` (the shutdown handler):
  every headless host is detached from and runs on until its lifetime
  ends. Closing a window detaches since step 2 (below).
- **Checks.** The harness sets `MUTIBLE_HOST=inprocess` for every suite
  (Wrapper.cpp, kept when a run asks for loopback), and its socket folder
  is the scratch world's (`XDG_RUNTIME_DIR` under `/tmp/mcgui-*`). The
  `host_link` suite: a window on a scratch folder under
  `MUTIBLE_HOST=socket` starts a host (its socket in the scratch folder,
  not the app's child), typing reaches it (`mutible attach --dump`, the
  real binary, prints the text unsaved), undo is the host's, a terminal's
  shell is the host's child and its output is in the dump, a second window
  shares the link, closing both leaves the host running and a new window
  finds it, the host killed by its pid is reported in the status bar and
  the terminal with nothing waiting; then `editor.session-host = headless`
  with `MUTIBLE_HOST` unset starts one, and `on` keeps it in the app. Each
  host it starts it ends by its pid (SIGKILL, or SIGTERM to see it stop);
  the wrapper's subreaper reaps them and would end any left.

### GTK reattaches (stage 6, step 2)

Closing a window detaches from its folder's host instead of ending what
it shows, and a window opening on the folder takes what a closed one
left (linux/HANDOFF.md item 101). Both host modes: a headless host keeps
it after the app quits; an in-process one while the app runs.

- **The protocol, additive.** Three renderer-to-host kinds, new rather
  than flags on DocClose and TermClose, so a host from before them answers
  "the host takes no ..." instead of closing what the renderer meant to
  keep: `DocPath` (doc, name: the file's path now; `Client::setPath`),
  `DocDetach` (doc: the renderer's seat goes, the document stays with its
  text and history even with no seat left, as when a connection goes;
  `Client::detach` sends the document's queued edits first and forgets the
  entry once the DocDetach is out) and `TermDetach` (term: the renderer
  stops being a viewer, so its credit holds nothing back; the shell runs
  on; `Client::detachTerminal`). The state's windows gain `connected`
  (whether the renderer that reported the record is still connected) and
  `seen` (the host's order of its last WindowTabs). `Client::clientId()`
  and `showsTerminal()` are new accessors, and
  `Shared::termLooksLikeAnswer` says whether bytes read as an emulator's
  answers (below). Checks: `host:detach`, `host:window-records`,
  `host:term-answers`.
- **Paths.** A GTK document tells the host its path when its text is set
  from a file (`resetHistory`) and on Save As or a rename (`setPath`);
  `tellHostPath` sends only a change.
- **Closing** (main.cpp `detachWindow`, from `onWindowRemoved`): the
  window's terminals are reported in its record (`"terms"`, as the Mac's
  window has them; `Link::windowTerminals`) and detached
  (`Terminal::detachFromHost`); the editor sends its record once more
  (`Link::windowDetached`, so its `seen` is the latest; a window with no
  tabs and no terminals sends WindowClose instead) and detaches every
  document (`Editor::detachFromHost`) but those the close question's
  Don't Save named, which close on the host with their tabs; then each
  link settles (what was typed goes before a headless link can be let
  go of). An explicit close of a tab or terminal still closes it on the
  host.
- **The question.** Kept, since an app's window still saves its own files
  (the host saves only what no app's window has open: "Saving through the
  host", below). On
  a headless host it has a fourth answer, Keep Unsaved: the unsaved files
  stay unsaved on the host for the folder's next window (and keep the
  host alive by its lifetime rule). In process the answers stay Save,
  Don't Save and Cancel, since the host ends with the app; unsaved files
  are never kept there, only saved or clean ones and terminals. Don't Save
  closes the files on the host; Cancel keeps the window.
- **Busy terminals.** No question at a window's close: the window close
  never asked on GTK, and closing now detaches, so a running command goes
  on (the core's lifetime rule keeps a headless host alive while one
  runs). Quitting with an in-process host ends the shells as before; the
  Mac's own close question is unchanged.
- **Opening** (`Link::takeForWindow`, from `newWindow` as the editor is
  made, and from Open Folder): a record is free when no window of this
  app has it and its renderer is gone or is this app's. The window takes
  the free record with the highest `seen` (the latest a closed window
  left) and reports its tabs under that record's id from then on; it gets
  the documents and terminals that record names and the host holds, then
  every held document (with a path) and terminal that no record names.
  What a record of an open window (here or another renderer's) names is
  that window's and left alone. **Two windows on one folder** each leave
  a record; the next window takes the latest, the one after it the other.
- **Documents** come back before the session restores the rest
  (`attachHeldDocuments`, then `Persistence::restoreSession`, which passes
  over a path open already: the host's live text keeps the file's tab,
  and a backup of it a process that went left is removed only when it
  holds that text, else it opens beside it as "a (unsaved copy).txt",
  since 2026-11-19, `linux/HANDOFF.md` item 124). `Editor::attachTab`
  makes the
  `Document` under the held id (`DocOpen` with an empty text: the host's
  text comes back as one insertion, which records nothing), and
  `Document::attachHeld` reads the file, whose text counts as saved, so
  the tab is unsaved when the two differ. The undo history is the host's.
  After the session, the record's tab on show is put on show.
- **Terminals** go to the dock as the record's layout has them (below,
  "Terminal splits in the record"; a tab each for a record without one):
  `makeTerminal` gives each its held id (`Terminal::attachHeld`,
  the pid and the host's TermShell at once, so busy() and the title work
  before it is shown), and when VTE is made it attaches (`attachShell`:
  TermAttach, the replay fed to VTE, then live output; the shell is zsh
  or bash by `/proc/<pid>/comm`, and the integration's word is the host's,
  since its nonce never reaches this renderer).
- **In process**, a link holding anything a closed window left is kept
  while the app runs (`SessionLink::keepWhileHolding`; `detachAll` lets
  them go at quit). The GUI harness ends what no open window shows
  between suites (`SessionLink::endDetached`, in `checkWhatSuiteLeft`),
  as it puts the two files back, so one suite's detached terminals never
  come back in the next suite's window.
- **The host gone, then back.** `forFolder` passes a lost link over, so
  the next window on the folder, or the status bar's Reconnect (shown
  while the host is gone), finds or starts the host again; every window on
  the old link moves to the new one (`rehostWindows`): each document opens
  on it anew under a new id with its buffer's text (`Document::rehost`:
  nothing typed is lost; its undo went with the old host; the file's text
  is the host's saved text and the difference an edit outside the
  history, `hostSavedFromDisk`, so the host counts it unsaved and its
  lifetime keeps it, as a backup restored now is too), and each
  terminal there starts a new shell (`Terminal::rehost`).
- **VTE as a renderer among several.** What VTE commits with no key
  pressed (`userInput_`) and that reads as answers
  (`termLooksLikeAnswer`: CSI ending in c, n, R, t, x or y, an OSC, a
  DCS, each whole) goes as an answer (`terminalInput(..., true)`), so it
  never takes the pty's size. TermShell's cols and rows are followed
  (`followPtySize`): while another renderer's size is in force, VTE has
  exactly the pty's columns and rows, laid out by its frame
  (`TerminalFrame`, "VTE pans" below), clipped where it is larger than
  the view and at the top left, the rest of the view the terminal's
  background, where it is smaller; plain lines wrap at the pty's width.
  The view's own size, from the frame, is still sent as this renderer's
  (`viewCells`), and is from the frame whenever VTE's cell is known, held
  or not: **trap**, VTE's grid is still the held one until VTE is laid
  out again after it is let go, and a size tick sent it then as the
  view's own, so the window's typing took the pty to 104x10 and back to
  40x6 (`host_wrap` caught it). The part on show follows the cursor since step 3
  (below). A size this view sent itself, or a VTE not mapped, is never
  followed (`sentSizes_`, those still on their way: once the latest
  comes back, the host having fitted in order, those before it go).
  **Trap:** measuring a VTE that is not on screen (its cell size, from
  every TermShell) left a second window's hidden terminal showing nothing
  it was typed (`processes`, its second window); `followPtySize` returns
  before it measures (`measureCells`), and the frame never measures a
  cell: it is told sizes in pixels, and a new cell while held comes with
  `char-size-changed`.
- **Checks**: `make guitest`'s `host_reattach` (linux/tests/gui/
  HostReattachSuite.cpp; its header says what it checks), with
  `_host_reattach_child`, a second app process, for quit and relaunch.

### The host's own backups, untitled buffers, one path twice, panning (stage 6, step 3)

The host-side items left before the default can flip (2026-11-18).

- **Backups of what no window shows** (`Host::keepBackups`,
  SessionHost.h's "Backups"; `HostOptions::backupDir`). `mutible host`
  keeps them in the apps' own store and format (`Backups::defaultDir`:
  `$MUTIBLE_BACKUP_DIR`, else `~/.local/share/mutible/Backups`, the Mac's
  `~/Library/Application Support/Mutible/Backups`), owned by the host's
  pid and start (`Backups::processStart`, each system's form, so the
  apps' `isLive` reads them), so no app takes one while the host lives.
  A document needs one when it is unsaved (dirty, or with no path and
  some text) and no app's window has it open: an app is a renderer whose
  Hello says it keeps backups (flag 4, `Client::setKeepsBackups`; GTK
  sets it on every link, the Mac on the process's client and every folder
  link's; a browser's view, a guest or `mutible attach` does not). Written at once when the last app seat goes (DocDetach, a
  connection lost), then after edits from other renderers as the apps
  time theirs (`SavePlan::Planner` on the host's thread, its due time
  folded into `tick()`'s wait: a second after typing stops, at most five
  after the first change not yet written); removed when the document is
  saved, closed, or opened again by an app (whose own backup takes over:
  GTK writes its own at once after reattaching, `backUpHeldDocuments`,
  the Mac in `finishSessionAttach`).
  What a stop by signal leaves unwritten is written as the host's thread
  ends (`writeBackupsNow`). The entry's base is the file as the host finds
  it when writing: its stamp when it reads as the host's saved text, a
  stamp that cannot match when it holds something else (a restore then
  asks Keep Mine or Reload), never there when it is missing and nothing
  was saved. Writes are synchronous on the host's thread (an fsync each;
  only for documents no window shows). After a crash, a kill or a reboot
  the folder's next window restores them as its own (`planForRoot`), and
  a launch opens a window for the folder (`foldersToReopen`).
- **An untitled buffer** (a held document with no path, which only
  another renderer makes): unsaved whatever its history says while it
  holds text (`busyReason` keeps the host for it), and backed up under a
  name in the folder that no file and no other buffer has
  (`Backups::untitledPath`: Untitled-1, -2, ...); nothing is written
  there. A window reattaching takes it (`Shared::reattachFrom`, below)
  and shows it as the tab of that name, a file not on disk yet, unsaved
  (`Editor::attachTab(id, name, false)`); the host keeps it pathless until
  Ctrl+S writes the file, which tells the host the path
  (`Document::tellHostPath` from `Editor::saveDocument`). A pathless
  document with no text and nothing unsaved (a renderer's document before
  it had a file) is never taken. GTK's `hostSavedFromDisk` now counts a
  buffer whose file is not on disk as all unsaved (saved text ""), so a
  restored backup of such a file keeps the host alive and backed up.
- **What a window takes** moved to the core (`Shared::reattachFrom`,
  SessionClient.h; GTK's `Link::free` and the Mac's `MCSession::Link::free`
  call it): the latest free record and what it names, then what no record
  names, oldest id first. **Never two documents of one path** in one
  window: the record's own first, then those no record names; the others
  stay on the host for the folder's next window, so two windows on one
  file, both closed unsaved, come back as the latest one's text in the
  next window and the other's in the window after it. `all` (the checks'
  `endDetached`) takes everything free.
- **VTE pans** (`Terminal::panToCursor`, on `cursor-moved` only while
  clipped, and when the clipping starts): the first row and column on
  show (`panRow`, `panCol`) move only as far as keeps the cursor's cell
  in the frame. **Step 2's clipping had never grown VTE**: the
  scrolled window gives a scrollable child its own size whatever it asks
  for, so VTE stayed at the view's grid (104x10 against a 300x120 pty in
  `host_pan`). Step 3 grew it by negative margins, which drew a
  Gtk-WARNING ("adjusted size ... must not decrease below min") on every
  pan; since 2026-11-18 VTE sits in a frame instead
  (`linux/src/TerminalFrame.{h,cpp}`, a GtkWidget implementing
  GtkScrollable): the frame is the scrolled window's child and passes
  its adjustments and scroll policies through to VTE, so the scroll bar,
  the wheel and the scrollback are VTE's as before; it measures as VTE
  does (VTE's natural size is its default 80x24 grid whatever it is laid
  out at, so a held grid asks the view for nothing and a pane beside it
  never moves), lays VTE out at its own size, or at the
  size and offset `Terminal::placeGrid` holds it at (the pty's cells and
  VTE's padding, moved up and left by the pan), clips it (overflow
  hidden), and paints the terminal's background (`applyColors`) to the
  right of and below VTE, never under it (a translucent color would
  double). A press in that empty part gives VTE the keyboard. The
  cursor's row counts from the top of the program's screen (VTE's last
  rows). Released (`releasePtySize`), VTE has the frame's size at (0, 0)
  again. **A smaller pty** gets the same hold with no pan: VTE has the
  pty's columns and rows, so a line longer than the pty with no cursor
  positioning wraps where the pty wraps (VTE rewraps what it has when
  held, so output that came before the TermShell wraps there too).
- **Checks**: `make test`'s `hostbackup:helpers`, `hostbackup:detach-
  unsaved`, `hostbackup:untitled`, `hostbackup:restore` (over the socket,
  stopped as a signal stops it), `reattach:two-of-one-path`,
  `reattach:untitled` (tests/session_backups_tests.inc); `make guitest`'s
  `host_backups` (the host's backup at Keep Unsaved, reattached while it
  lives, an untitled buffer a client left, the host SIGKILLed and a new
  window restoring both, two windows on one file), `host_pan` (with no
  Gtk-WARNING or Gtk-CRITICAL while it pans: `MCGuiLogWatchStart`, the
  harness's GLib log writer) and `host_wrap` (a smaller pty: VTE's grid
  is the pty's, the line wraps at its width, the empty part is VTE's
  background by pixels, the wheel, a drag's selection and a click's
  focus still VTE's, and the window typing takes the pty back in one
  step).

### Terminal splits in the record (stage 6, 2026-11-18)

A window's record keeps how its dock's terminals sit, so the folder's
next window puts split panes back as splits (linux/HANDOFF.md item 106).
`src/TermDockRecord.{h,cpp}` (core, `Shared::TermDock`) writes and reads
it for both apps; both do (the Mac's half below, "The Mac's terminal
splits").

- **The field.** `"termLayout"` in the record's tabs (the WindowTabs
  json), beside `"terms"`, which stays the flat list it was (an app
  before the layout reads `terms` alone; the browser's view still reads
  only `terms`):

      "terms": [11, 12, 13, 14],
      "termLayout": {
        "tabs": [
          {"columns": [[11], [12, 13]],
           "columnShares": [0.6, 0.4],
           "rowShares": [[1], [0.25, 0.75]],
           "activeColumn": 1, "activeRow": 0},
          {"columns": [[14]], "columnShares": [1], "rowShares": [[1]],
           "activeColumn": 0, "activeRow": 0}
        ],
        "activeTab": 1
      }

  One entry per dock tab, in the strip's order. `columns` holds host
  terminal ids, columns left to right, each top to bottom: the shape of
  `TerminalLayout::Layout`, which both docks use (GTK's `TerminalGroup`,
  the Mac's `MCTerminalPanel`), one level deep, so a split's direction is
  where its pane is (Split Terminal makes a column, Split Terminal Down
  stacks a pane in its column). `columnShares` are the columns' shares of
  the width, `rowShares[c]` the panes' shares of column c's height (the
  layout's fractions, written to four places), `activeColumn` and
  `activeRow` the tab's pane with the keyboard, `activeTab` the tab on
  show. The keys are the window list's for a terminal tab
  (TabSessions.cpp's `encodeTerminalTab`) with ids where that has panes.
  A pane not on the window's host (a terminal from before Open Folder) or
  with no shell yet is left out of `terms` and of the layout alike
  (`termLayoutJson` drops id 0, its share to its neighbour); a dock with
  none writes no `termLayout`.
- **Reading** (`termDockFrom(Reattach::tabs, ids of Reattach::terms)`,
  after `reattachFrom`): only the terminals the window took, each once.
  A pane naming one that is gone (its shell ended while no window showed
  it: the host ends the terminal and its state no longer lists it) or
  that another window shows drops out, its share given to its neighbour
  as closing it would (`TerminalLayout::removePane`), the others keeping
  their places; the active pane, if it went, is the one the keyboard
  would move to (above, else below; a column gone, the column before,
  else after); a tab left with none goes, the tab on show moving as
  closing it would. Shares that do not read or do not match their panes
  are equal ones. Taken terminals the layout does not place (a record
  with no `termLayout`, terminals no record names) follow as a tab each
  in `terms` order, and with no layout the first tab is on show.
  `TermDock::order()` is the order a dock makes them back: tab by tab,
  column by column, top to bottom.
- **GTK writes it** in `reportTerminals` (main.cpp), from each
  `TerminalGroup`'s columns, layout and active pane, on every dock change
  (`onChanged`: a split, a pane closed, a tab added, closed, moved or
  selected, a pane given the keyboard) and when a boundary moves (a bar
  dragged, the keyboard's resize: `TerminalGroup::onSharesChanged`, told
  by the dock 300 ms after the last move, `TerminalDock::onSharesChanged`),
  and once more as the window detaches. `Link::windowTerminals` keeps it
  beside `terms`; a record that changes only past the fourth place of a
  share is not sent again.
- **GTK rebuilds it** (`takeHeldTerminals`, `buildHeldTerminals`): the
  held terminals queued in `order()`, so `makeTerminal` gives each pane
  its held id as the dock makes it; the dock's first tab (made with the
  window) is the layout's first; `TerminalDock::restoreTab` makes the
  rest of each tab's panes (`TerminalGroup::append`: a new column or the
  foot of the last, with no size rule, since the record's panes fit
  where they were) and sets the shares (`setShares`) and the active
  pane; then the record's tab on show is shown with its active pane as
  the window's terminal (`focusPane(t, false)`: the keyboard stays where
  it was). Open Folder adds the new folder's tabs after the dock's own.
  **Trap:** with the keyboard in the dock, GtkStack showing another tab
  gives it to that tab's first pane (`gtk_widget_child_focus`), whose
  focus-in took the tab's active place, so every tab switch (a click on
  the strip, Next Terminal) lost the pane the record named and put the
  first one in it (`host_splits` saw the restored pane replaced as soon as
  the dock was shown and a tab picked). `TerminalDock::activate` now
  ignores focus-ins while it switches and gives the keyboard, when the
  dock had it, to the tab's active pane.
- **The Mac's terminal splits** (2026-11-18; with `editor.session-host`
  on or headless, the default unchanged):
  - **Writing.** `MCSessionWindow`'s record sets `termLayout` from its
    `termDock` block (`MCTerminalPanel sessionDock:`: each tab's columns as
    `sessionTerminal` ids, 0 for one not on a host, its layout and active
    pane, the tab on show) through `Shared::termLayoutJson`, beside `terms`
    (the panel's terminals tab by tab, so the same order). The record still
    goes with the half second's report, and at once on a dock change: the
    panel's `onChanged` (a tab added, closed, moved or shown, a split, a
    pane closed or given the keyboard, a keyboard resize, a bar's drag
    ended) calls `sessionDockChanged`, which asks `reportSoon` (one report
    on the main queue's next turn). **A drag is written once**: while a
    bar is dragged its tab's shares in `sessionDock:` are the ones from
    before the drag, so a report mid-drag sends nothing new, and the
    drag's end (`DragBar onDragEnd`, on mouse up) sends the new ones. The
    detach sends it once more, as before.
  - **Reading.** `takeHeld` makes `heldDock`
    (`Shared::termDockFrom(Held::tabs, the held terminals' ids)`) and puts
    the held terminals in its `order()`, so `nextTermPlace` gives each pane
    the panel makes its terminal. `finishSessionAttach` shows the dock (its
    first terminal takes the first) and calls `restoreHostDock:fresh:`,
    which makes the rest of each tab's panes column by column, top to
    bottom, sets the shares and each tab's active pane, and shows the
    record's tab on show; the keyboard stays where it was. A panel that
    was there already (Open Folder) keeps its own tabs first.
  - **A window brought back at launch** that takes held terminals builds
    its dock from the record, not from the window list
    (`restoreWindowLayout` asks `sessionHoldsTerminals` and keeps only the
    dock's height): the host's terminals are the ones running, and the
    record says where they sat. Names given with Rename Terminal are in
    neither record's layout yet.
- **Checks**: `make test`'s `termdock:*` (tests/term_dock_record_tests.inc:
  the exact shape, a record without the layout, terminals gone from the
  middle, top or a whole column with the neighbours and active pane
  following, whole tabs, records that do not read, through
  `reattachFrom`), and `make guitest`'s `host_splits` (HostSplitsSuite.cpp:
  over a headless host, split right then down with boundaries moved and a
  second tab, a plain detach, back the same; a shell killed while
  detached, its pane left out; the record rewritten without the layout,
  a tab each). On the Mac, `make guitest SUITES=host_reattach`'s splits
  part (HostReattachSuite.mm's header): with the process's host, a tab
  split right then down in the new column with both bars dragged (the
  host's record keeps the old shares mid-drag and takes the new ones at
  mouse up), the top right pane active and a second tab on show, back the
  same after close and reopen (ids, columns, shares within 0.01 and laid
  out so, active pane and tab); then the record rewritten in GTK's shape
  from JSON text, with another arrangement and a pane naming a terminal
  that is not there, back as that arrangement with the pane gone, its
  share given to its neighbour and the active pane moved to the one below.

**Left before the default flips:** the browser's view lists a closed
window's record among the windows.

### The Mac reattaches (stage 6, step 2)

The Mac's half of the above, with GTK's behavior and words (Keep Unsaved,
Reconnect, the status bar's sentences). `mac/src/SessionLink.{h,mm}` now
has links (`MCSession::Link`), `mac/src/SessionWindow.{h,mm}` a window's
place on its link, and `EditorController+Session.mm` the window's hooks.

- **Links.** The process's link (`processLink()`) wraps the one in-process
  host and client there always were: `editor.session-host = on`, and the
  fallback. With `headless` (or `MUTIBLE_HOST=socket`; any other
  `MUTIBLE_HOST` keeps the process's), `forFolder` gives one link per
  resolved folder: the folder's `mutible host`, found by its socket or
  started as `mutible-cli host --folder DIR` from beside the executable
  (the bundle's Contents/MacOS, build/ for the checks) with `posix_spawn`
  (`POSIX_SPAWN_SETSID`, `CLOEXEC_DEFAULT`, signals at their defaults,
  stdout and stderr to `~/Library/Logs/Mutible/host-<hash>.log`,
  `--idle-minutes` from `MUTIBLE_HOST_IDLE_MINUTES`), reaped by a thread
  of its own when it ends while the app runs. The window waits up to 5 s
  for its socket, connects (`HostLink::connect`), settles and checks
  `idBase()`; anything failing logs why (os_log, category session) and
  the window takes the process's link. A link's wake dispatches on the
  main queue through a weak pointer. Each `MCSessionDoc` and host
  `TerminalView` keeps the link it was opened on (`MCSessionLinkRef`):
  a tab's is its window's (`MCTabOwner sessionLinkForTab:`), else the
  live folder link holding its path (`linkForPath`), else the process's;
  a terminal's comes from its panel (`MCTerminalPanel sessionPlace`).
  `MCSessionCheckTabs` checks each tab against its own link's host.
- **The record.** `MCSessionWindow` (an associated object of the
  controller, so no new ivars) holds the window's link, its id there
  (`Link::newWindow`) and its record, the shape `MCSessionBrowser` used
  to report, now sent every half second while the setting is on
  (`Link::windowTabs` sends only a change), whether or not a page
  serves it. The page's server takes the window's id and link from it
  (a folder link's page attaches over the host's socket, `hostSocket`)
  and no longer closes the record when it stops.
- **Opening** (`attachSessionHeld`, before `restoreWindowLayout`, and
  `finishSessionAttach` after `finishRestoringWindow`; Open Folder calls
  `sessionFolderChanged` and the same two around its `restoreSession`).
  `Link::takeForWindow` is GTK's `free()`, plus one rule for the
  process's link, which serves every folder: only records whose `root` is
  the window's folder, and only unnamed held documents under it (unnamed
  terminals only on a folder's host). Each held document becomes a tab
  (`MCTab attachHeld:link:`: `DocOpen` with an empty text, the host's text
  taken as one insertion while `initWithTab:held:link:` settles, set as
  the tab's text without telling the host); unsaved when the file on disk
  differs. The tab keeps `heldFromHost` until first shown:
  `loadActiveTab` then reads the file as the saved text without
  forgetting the history or resetting the host. `restoreSession` passes
  over a path open already and removes that path's backup. Held
  terminals wait in the window (`nextTermPlace`): a window brought back
  with terminal tabs gives them to those, and the rest open as tabs in
  the dock, which is shown. A `TerminalView` given a held terminal
  (`attachHeldShell`) makes a fresh screen at the host's size, attaches
  (the replay, then output; replay bytes are never acknowledged), and
  says its own size. Its marks count only with the nonce this process gave
  the shell (`HostNonces`, by the link's `key()` and the terminal's id:
  every host hands out the same ids); its prompt state starts from the host's
  `TermShell`. A shell from before a relaunch has no nonce here and runs
  without the integration's marks (the foreground decides, as after
  `exec bash`).
- **Closing** (`detachFromSessionHost`, first in `windowWillClose:`, and
  for every window in `applicationWillTerminate:`): the record goes once
  more, marked `"detached": true` (`Link::windowDetached`; `WindowClose`
  instead when it names nothing), each terminal `detachFromSessionHost`s
  (`TermDetach`; its pid forgotten, so closing the view hangs nothing up),
  each document `detach`es (`DocDetach`) but those the question's Don't
  Save named, which close; then every link involved settles.
- **The question** (`confirmCloseAllTabsClosing:`, from
  `windowShouldClose:` and quitting): on a headless host that is there it
  is Save (Save All), Keep Unsaved, Don't Save, Cancel (1000 to 1003),
  with GTK's detail line. Otherwise the three answers as before; either
  way the tabs still unsaved after a Don't Save close on the host.
- **Paths.** `MCTab setCurrentPath:` tells its document (`pathChanged`:
  `DocPath` when it differs from what the host has).
- **The host gone.** The window's lost listener flashes GTK's sentence
  and adds a Reconnect button to the status bar (left of ↻); each host
  terminal on the link writes a line and starts no shell. Reconnect
  (`reconnectSessionHost:`), or a new window on the folder, makes a new
  link, and every window still on the lost one moves (`moveToSessionLink:`):
  its record anew, each document `rehostOn:saved:` (a new id, the buffer's
  text, the file's text as the host's saved text and the difference an
  edit outside the history, so the host counts it unsaved), each terminal
  `rehostOn:` (a new shell). A host that cannot be had again: the
  process's link takes them, so nothing typed is lost either way.
- **The page** (`Web::windowOpen`, in `lookAtState`): a record whose
  renderer is gone (`connected` false) or that a closing window left
  (`"detached"`, which GTK's `windowDetached` now sets too) is no window
  on the page; its documents stay in the page's list as the host's, and a
  window taking the record over shows again (`sessionweb:closed-windows`).
- **Checks.** `make guitest SUITES=host_reattach` (HostReattachSuite.mm;
  its header says what it checks): with `on`, a closed window's saved
  file and running shell back in the folder's next window under the same
  ids, the replay, another command; with `headless`, a host the window
  started, Keep Unsaved, `attach --dump` showing the file unsaved and the
  shell, the next window's tab back with the typed text and unsaved, the
  same shell; the host killed, Reconnect shown, typing on, Reconnect
  starting a new host with everything typed unsaved there and a new
  shell; Don't Save. The harness ends what closed windows left between
  suites (`MCSession::endDetached`).
- **Quitting** (hot exit, 2026-11-18, `docs/notes/sessions.md`): with
  `files.hot-exit = on-exit` quitting asks nothing, on a headless host
  too: each document detaches as Keep Unsaved leaves it (nothing is
  dropped, `sessionDropOnClose:nil`), and the Mac's backups are written
  besides, as a restart's always were; the next window takes the host's
  documents and removes the backups of their paths. With `off` quitting
  asks Keep Unsaved as before.

### The Mac's half of step 3

GTK's step 3 ("The host's own backups, untitled buffers, one path twice,
panning", above), on the Mac. All of it applies with
`editor.session-host` on or headless; the default (off) is unchanged.

- **Hello flag 4.** The process's client (`Start`) and each folder link's
  (`startSocket`) call `setKeepsBackups(true)`; `MCSessionConnectViewer`'s
  clients (the browser's view) do not.
- **The backup folder.** A host the Mac starts gets `MUTIBLE_BACKUP_DIR`
  set to `[MCBackupStore shared].directory` (`MCSessionHostEnvironment`):
  the CLI finds the store by `$HOME`, and the app's is by
  `NSHomeDirectory` (`CFFIXED_USER_HOME` in the checks), or
  `$MUTIBLE_BACKUP_DIR` already. Under `MUTIBLE_DEMO` and `MUTIBLE_BENCH`
  (no store) the environment is passed as it is.
- **What a window takes** is `Shared::reattachFrom`'s (`Link::free`). The
  process's link serves every folder, so before the core chooses, a record
  whose `root` is another folder is added to the open windows' ids (left
  alone, with what it names), and of the documents only those a record
  names or under the folder stay, and of the terminals only those a record
  names. `takeForWindow` closes the window's own id on the host when it
  takes a record (WindowClose, whether or not it was ever reported).
- **An untitled buffer** (a held document with no path) becomes the tab of
  `Backups::untitledPath` in the folder as the host names it (the link's,
  resolved: `/private/tmp` where the window's root says `/tmp`, so the tab
  is the file the host's backup names; no file, no tab and no other held
  document of that name), marked `MCTab untitled`: unsaved, not
  "(deleted)", no disk stamp, never auto-saved. The Mac has no untitled
  tabs of its own (New File asks for a name and makes the file), so it is
  a file's tab whose file is not on disk yet. Its `MCSessionDoc` has the
  host's path "" (`HostPathOf`), so a rename tells the host nothing; Cmd+S
  writes the file, clears `untitled` and sends `DocPath` before
  `DocSaved` (`saveTab:` in EditorController+Tabs.mm).
- **Its own backups at once** (`finishSessionAttach`, after the session
  restored the rest): `writeBackups` when any held document became a tab,
  since the host let go of its own as the tab opened it.
- **A file not on disk is wholly unsaved** (`MCSessionDoc hostSaved:`,
  GTK's `hostSavedFromDisk`: the host's copy reset to the saved text, the
  difference an edit outside the history). `rehostOn:saved:` takes ""
  for an untitled tab, a gone one, or a file that is not there
  (`hostSavedTextOf:`); a backup restored when its tab is first shown
  (`loadActiveTab`, `sessionRestoredBackupOf:saved:`) counts against the
  file's text, "" when gone, where it had been the host's saved text; a
  held document the host has saved whose file is gone from disk is reset
  that way as it attaches (its undo history goes), so a headless host
  keeps it, and backs it up, if this window leaves it again.
- **Checks:** `host_reattach`'s step 3 part (HostReattachSuite.mm's
  header): the host started with `MUTIBLE_BACKUP_DIR` out of the app's
  environment backs up into the app's store under its pid at Keep
  Unsaved, the window's backup gone; a saved file deleted on disk, an
  untitled buffer and a second document of the unsaved file (a script
  over the socket) left on the host; the next window has one tab of the
  file (the record's document, the other still held), the deleted file
  unsaved and gone (and unsaved in `attach --dump`), Untitled-1 unsaved
  and not on disk with the host keeping no path, its own backups written
  as it opened and the host's gone; Cmd+S writes Untitled-1 and the dump
  then shows its path, saved.
- **Trap:** `stringByResolvingSymlinksInPath` drops `/private` from
  `/private/tmp/...`, so the Mac's backup root (`sessionKey`) for a folder
  under /tmp is not the host's (`resolveFolder`, realpath): a host's
  backup of a folder under /tmp is not found by the window's restore.
  Real folders under the home are the same either way; the checks use a
  realpath'd folder.

## The browser's view (stage 6b)

`mutible host --folder DIR --web PORT`, or `mutible attach --folder DIR
--web PORT` for a host already running, serves a read-only view of the
session to a browser: `src/SessionWeb.{h,cpp}` (the server, the request
rules, the views as data) and `src/SessionWebPage.cpp` (the one page, its
CSS and script, no third-party code). The user's side is REFERENCE.md's
"Remote sessions (early)".

- **Access.** A socket on 127.0.0.1 (never `INADDR_ANY`). Every address is
  under the view's own path, `/v/ID/` (`Access::base`, 16 hex digits made
  at start): the page at `/v/ID/`, the socket at `/v/ID/ws`, files at
  `/v/ID/file/PATH`. A link (`http://127.0.0.1:PORT/v/ID/?t=TOKEN`, a token
  of 48 hex digits from /dev/urandom) is good for one exchange, and the
  page, the socket, files and reloads carry a credential in a cookie
  instead (below, "Links, credentials and the Mac's question").
  `Web::answer` refuses, in this order: anything but GET (405), a Host that
  is not 127.0.0.1, localhost or [::1] with any port (403; two Host or two
  Origin headers make the request bad), an Origin that is not the page's
  own (`sameOrigin`: http:// and the Host the request came under, so a page
  on another port or under the other loopback name is refused too) and a
  socket upgrade with no Origin at all (403; since 8b, when pages can
  edit), a path outside `/v/ID/` (404), then for the page a link's token
  (exchanged) or the credential, for files the credential (allowed), for
  the socket any credential cookie (an unknown one is taken and told
  `expired`), else 403. The page has `Referrer-Policy: no-referrer` and
  fetches nothing else. The page's Content-Security-Policy allows one
  script by a nonce made per response (`{{NONCE}}` in the page; `{{BASE}}`
  is the view's path), inline styles, data: pictures, and WebSockets to
  127.0.0.1 and localhost.
- **A renderer that only reads.** The server attaches to the host's Unix
  socket as a `Client` with `setReadOnly(true)` (Hello flag 1) while at
  least one browser is connected, and detaches when the last goes, so a
  host nobody looks at still ends when its lifetime says. The host refuses
  every message from such a renderer that would change the session
  (`Host::refusedFromViewer`: edits, resets, undo, saves, tabs, every
  terminal message but attach and ack), answering an Error; the edit with
  no operations that reports how far it has read is let through. Its
  `DocOpen` (`Client::view`) is a view seat: never a new document (a
  missing one answers `DocGone`), never keeping one open (a view closing
  leaves the document, even one a detached renderer left; the last
  renderer that edits closing it ends it, and the views hear `DocGone`).
- **Views as data.** `Web::DocView` keeps the host's text from its edits
  with an `IncrementalHighlighter<char16_t>`; each operation becomes a
  splice of the line list (the lines the highlighter re-lexed, and how many
  old lines they replace), each line `[text, [[start, length, style]...]]`
  in UTF-16 units, which is what JavaScript strings count. A Markdown file
  (md, markdown, mdown, mkd, mkdn) is `MarkdownHtml::page`, sent whole at
  most four times a second, and drawn in a sandboxed frame with no scripts;
  a file over 8 M units or 200,000 lines is only named. `Web::TermView`
  feeds a `TerminalScreen` of its own from the host's replay and output
  (acknowledged at once, so the view never holds a shell back) and sends
  its rows as styled runs: the whole terminal (`term`), then `termd` with
  the lines that went into the scrollback and the rows `takeDirty` marked
  (all rows once anything scrolled), at most every 30 ms. A replay starts
  the screen over. **Size** (2026-11-18): `TermShell`'s `cols` and `rows`
  reflow the view's screen where they come in the output
  (`TermView::follow`, as the host's screen did there), and the pages get
  the terminal whole (`term`) at the new size; the state is not looked
  at for it. A view made at a size the state guessed has its replay made
  again at the size the `TermShell` after it says. The state's `cols` and
  `rows` only size a view's first screen.
- **Colors** (stage 8b's first part): `Web::paletteJson(Settings)` gives
  the page every color the editor resolves (the theme, then the file's
  own): the syntax styles, each surface's background and text by its
  settings name, the gutter, line numbers, ruler columns and color,
  bracket colors, the Markdown preview's five colors and code background
  and `markdown.max-width`, `editor.word-wrap`, and `editor.font-size`,
  `terminal.font-size` and `tabs.font-size` (points as CSS pixels). The
  server reads the settings file (`Options::settingsPath`, else
  `$MUTIBLE_SETTINGS`, else `~/.config/mutible/settings.conf`) at start
  and looks at its stamp (mtime, size, inode) every second;
  `Server::reloadSettings()` (any thread) looks at once, which the Mac
  calls on `MCSettingsDidChangeNotification` with AppSettings' own path.
  A palette that changed goes to every page as `palette`, and the page
  sets its CSS variables, one rule per syntax style in its `#theme`
  style element, and the Markdown frame's colors (a `<style>` put before
  the page's `</head>`, so the frame keeps no script) again, in place.
- **The page** says only `show {doc, term}`, when what it looks at
  changes; anything else is dropped. It follows the session's tab on show
  until a tab is clicked, keeps 5,000 scrollback lines, sticks to the
  bottom unless scrolled up, and reconnects every 2 s after a drop.
- **Connections** (2026-11-19, round 10's defect 10): at most
  `Options::maxConnections` (64) at once, one past it closed as it is
  accepted (accepted, so the listening socket does not stay ready); a
  connection that has not sent a whole request, or not taken its answer,
  within `Options::requestDeadlineMs` (5 s) of its accept is closed. A
  page's socket once upgraded (waiting for the app's answer too) and a
  file being sent are not held to the deadline. `Server::connections()`
  counts them (`sessionweb:connections`).
- **Threads.** One thread of the server's: poll(2) over the listening
  socket, the browsers and a pipe the client's `setWake` writes; the
  client's messages are dispatched there, so the views are touched by
  that thread alone. `host --web` runs it beside `HostServer::run` and
  stops it when the host ends; `attach --web` ends when the host's socket
  goes (looked at every second with no browser) or its link closes.

### Checks

`make test`'s `sessionweb:*` groups (`tests/session_web_tests.inc`):
`request` and `refusals` (the rules above as pure functions, the CSP and
nonce, the accept key); `viewer-reads-only` (a `Host` refusing a viewer's
every changing message, view seats, `DocGone`); `doc-lines` (random edits
spliced as the page splices them equal a fresh highlight, line for line,
spans included; Markdown sanitized; large files named); `term-rows` (rows,
scrollback and a clear against the screen); `server` (a host and the view
in the test process, a scripted WebSocket client: refusals over the wire,
hello and state, the document and terminal whole and then live against the
host's text and screen, a second browser, Markdown, a closed and a missing
document, and the view detaching when the browsers go). `make guitest
SUITES=session_web` loads the page in a WKWebView that is in no window
against a host in the guitest process: lines and colored spans, typing and
terminal output followed, a wrong token refused.

### Links, credentials and the Mac's question (2026-11-18)

The owner's three (approved 2026-11-18): the token leaves the address bar
and the history, a page left idle expires, and the Mac asks before a new
browser connects. The logic is the core's `src/SessionWebAccess.{h,cpp}`
(`Web::Access`, every method safe from any thread, the clock passed in);
`Web::answer` and the server use it.

- **Links are single use.** `Access::newLink` makes a token good until it
  is exchanged once (we picked single use over "until exchanged", which is
  the same rule: a token that was never exchanged works, one that was is
  refused with "this link was used already", the last 64 spent ones
  remembered for that message). At most 8 unspent links live; the oldest
  goes. They do not expire: the headless host prints its first one at
  start and may be opened hours later. `Server::url()`/`token()` give the
  newest unspent link, made when none is; `Server::newLink()` a fresh one
  (the Mac's Show and Copy each call it). `Options::nextLink` (the CLI)
  hears a fresh address after each exchange, and `mutible host --web`
  prints it ("that address has been used; the next browser opens:").
- **The exchange** is the page's load: `GET /v/ID/?t=TOKEN` spends the
  token and answers the page with `Set-Cookie: mutible-view-PORT=CRED;
  Path=/v/ID/; HttpOnly; SameSite=Strict` (no Max-Age: gone when the
  browser quits). Cookies are not kept apart by port, so the name carries
  the port and the path is the view's own: a dev server on another
  127.0.0.1 port that the page frames in its browser pane never gets it.
  The page's script runs `history.replaceState(null, "", "/v/ID/")`
  before anything else, so the address bar and the history entry lose
  the token; a reload is `GET /v/ID/` with the cookie. A request with a
  live credential and a spent or wrong token gets the page through the
  credential (the same browser opening its link again). A live token is
  exchanged even when a credential came too, so a new link replaces a
  refused credential.
- **The browser's id** (`mutible-browser`, 32 hex digits, `Path=/v/;
  HttpOnly; SameSite=Lax; Max-Age` 400 days) is set at a browser's first
  exchange, shared by every view on the machine so a remembered browser
  is known again on another port (the Mac's port changes with each
  server). Lax, so a link followed from another site (a chat page) still
  sends it; it is only a name, worth nothing without a link's token. A
  value that is not 32 lowercase hex digits is replaced.
- **Idle expiry.** A credential ends after `Access::idle` with nothing
  from its browser: an HTTP request carrying it (`touch` in `answer`) or
  any message on its socket (`handleMessage` touches before anything
  else; what the server sends does not count). The page sends `alive` at
  most once a minute while it is visible and someone used it (keys,
  pointer, wheel, touch), so a person reading and scrolling keeps it, and
  a forgotten tab does not. The idle time is `Options::idleMinutes`
  (fractions allowed; < 0, the default, takes
  `editor.session-web-idle-minutes` from the settings file the palette
  comes from, read at each change of the file; 60 by default, 0 for
  ever). `lookAtAccess`, every turn of the server's loop (the poll's
  timeout at most a quarter of the idle time), sweeps (`expire`) at most
  every second (a quarter of the idle time when shorter) and tells each
  page of a credential gone `expired {text}` (kExpiredText, "This view has
  expired; open a new link from mutible.") and closes it. A reload with
  that cookie is refused with the sentence alone as its body.
- **The Mac's question.** With `Options::ask` set (the Mac), an exchange
  from a browser `Options::remembered` does not know makes a Pending
  credential and a question (`Access::Question`: id, the browser's id,
  `browserSummary` of its User-Agent, the peer address and port). The
  page loads; its socket gets `waiting {text}` instead of hello (it is not
  counted in `browsers()`, attaches nothing, and every message from it is
  dropped). `lookAtAccess` hands the oldest unanswered question to
  `Options::ask` (once: `asked_`), and the next only once that one is
  answered (`Server::answer`, any thread) or its credential expired.
  Allow welcomes the waiting socket (hello and state); Deny sends `denied
  {text}` and closes, and a reload of a denied credential is the page,
  told `denied` at once, never asked again. **Rate limit**: at most
  `kMaxWaiting` (3) questions unanswered and `kMaxQuestions` (10) put in
  `kQuestionWindow` (10 minutes); past either the exchange answers 429
  and the link is kept for later. Since every question costs a fresh link
  that only the person at the Mac makes, no page can make the Mac ask in a
  loop. Without `Options::ask` (`mutible host --web`, GTK until it
  follows through the Linux session) the link alone admits: Allowed at
  once.
- **The Mac's side** (`MCSessionBrowser`): `o.ask` looks up on the
  server's thread where the connection comes from (`MCSessionBrowserPeer`:
  libproc over the user's processes for the TCP socket from the peer's
  port to the server's; when that is `sshd`'s, the far end of its
  established connection, "ADDRESS, through an SSH tunnel"; else "this
  Mac"), then on the main queue begins a sheet on the window: "Allow
  BROWSER to open this window's session?", Allow (Return), Deny (Escape),
  Always Allow. The answer goes to the server that asked (a generation
  per server started). Always Allow stores `{id, browser, address, since}`
  under `MCSessionBrowsersRemembered` in the app's defaults, which
  `o.remembered` reads (any thread). View > Remembered Browsers…
  (`mutible.rememberedSessionBrowsers`, AppDelegate's
  `showRememberedBrowsers:`, `MCSessionBrowsersShowRemembered`) lists them
  in an alert with Done and Forget All. `MCSessionBrowserAskDelay` holds a
  sheet back for checks. A window not active also bounces the Dock icon
  once (`requestUserAttention:` informational).
- **The page**: `#gate`, a plain sentence over the whole page, for
  `waiting`, `denied` and `expired` (the last two end it: no reconnecting,
  the viewer and the browser frame emptied). File addresses are
  `/v/ID/file/PATH` with nothing secret in them (`fileTarget(base, rel)`).

#### Checks

`sessionweb:access`: cookies read and set, `browserSummary` over ten
agents; a link exchanged once then Spent, a wrong and an empty one, the
live link made afresh, the eight-link cap, browser ids kept or replaced
(four malformed); idle expiry to the millisecond, a touch that comes too
late, `expire`, 0 for ever; the question for a browser not remembered,
one waiting its turn, a remembered one never asked, Allow and Deny, three
waiting then Busy with the link kept, ten in ten minutes then Busy, one
more after the window, a question whose page went quiet no longer
answerable. `sessionweb:access-server` over the wire: a headless view
(no one asked, a 1.8 s idle time): the exchange's two cookies, the next
link said once, the spent link refused without the cookie and served
with it, a reload with nothing set and the page's own path in it, a file
through the cookie, `alive` keeping the page past its idle time, then
`expired` and the socket closed, a reload's sentence, files refused, the
socket told `expired`, a fresh link opening it again; then the Mac's
kind: the page `waiting` with nothing of the session and no file, a
second browser waiting its turn unasked, Allow (hello, and the list sent
while waiting dropped), the next question put, Deny (`denied`, closed,
its reload told at once and not asked again), a remembered browser
straight in. `sessionweb:refusals` and `sessionweb:files` check the rules
above as pure functions (the Set-Cookie lines, the old `/?t=` and
`/file/TOKEN/` forms gone, no file without the cookie). GUI:
`session_web` (the address after the page loads is `/v/ID/` with no
token, nothing behind it in the history; a reload through the cookie; the
same link in a second WKWebView refused as used; a 0.05-minute idle
written to the settings file, then the page's "This view has expired"
and its socket closed; the reload's sentence) and `session_browser` (the
link Show opened and the one Copy made differ, both under `/v/ID/`; the
plain request's Set-Cookie, the link refused the second time; the
window's sheet for that browser, its words and window; a scripted
browser Always Allowed and remembered; the WebKit page "Waiting for
approval in mutible" while the sheet is held, its address without the
token, then Allow; a picture's address with no secret; both windows'
scripted browsers, remembered, let in with no sheet; an unknown browser
Denied, seeing nothing; Remembered Browsers… listing it and Forget All).
The sheet's wording and the expired page need the owner's eyes.

### The Mac's own host in a browser (View > Show Session in Browser…)

`mac/src/SessionBrowser.{h,mm}` and `EditorController+SessionBrowser.mm`
serve the window's tabs from the process's in-process host, with no
`mutible host`. Two View items, no keys (`mutible.showSessionInBrowser`,
`mutible.copySessionBrowserLink`): Show opens the address through
`NSWorkspace openURL:` (`MCSessionBrowserOpener` in checks), Copy puts it
on the general pasteboard. With `editor.session-host` off both run an
NSAlert offering Turn On (`AppSettings writeValue:`), and do nothing on
Cancel.

- **One server per window**, an `MCSessionBrowser` kept as an associated
  object on the controller, made at the first choice and reused; it stops
  on the window's `NSWindowWillCloseNotification` (and in dealloc), so
  EditorController gained no hook.
- **Read-only or editable.** Show asks first (Editable, Read-Only,
  Cancel, the last answer first; `MCSessionBrowserEditable` in the app's
  defaults, editable until one is given); Copy uses the remembered
  answer. `MCSessionBrowser editable` set otherwise than the running
  server stops it, and the next start serves anew at a new address.
- **The in-process host.** `Web::Options::connect` replaces the Unix
  socket: `MCSessionConnectViewer` (SessionLink.mm) connects the view's
  client (a reader's or a guest's) as another renderer of `gHost`, and the host's Sink
  routes by `ClientId` (`gViewers`, under a lock, so the function it
  returns stops deliveries before the client goes). The state's folder is
  not checked then (one host serves every window), and `run()` does not
  look for a socket file.
- **One window's tabs.** The window's record (`MCSessionWindow`, since
  stage 6 sent while the setting is on, a server running or not; "The Mac
  reattaches") is what the page shows: the window sends `Client::windowTabs`
  (`windowJson`'s shape, by hand: groups of tabs with a document on the
  host, each group's tab on show) every half second when it changed, and
  closing, leaves it marked detached. `Web::Options::window` keeps the state the
  browsers get to that window and its documents, and a `show` of any other
  document answers `gone`. The window's id is the client's (`newId()`,
  below).
- **One window's terminals** (R5, 2026-11-18). Terminals opened while
  the setting is on are the host's (above, "Terminals on the host"), and
  the host does not know which window holds one. The window says, as it
  says its tabs: `reportTabs` adds `"terms"` (each panel terminal's
  `sessionTerminal`, from `controlTerminals`) to its `WindowTabs` json,
  and `lookNow()`s the server after a change, so the page follows an
  opened or closed terminal within the half-second report. With
  `Options::window` the server (not the page's script) keeps
  `allowedTerms` from that array at each look: the state's `terms` lists
  only those, `show` of another id shows nothing and attaches to nothing,
  `tkey`, `ttext` and `tpaste` for one are dropped, and a terminal the
  window stops reporting is taken off every page and its `TermView`
  dropped. A page's `tsize` for another window's terminal is dropped too,
  as is a read-only page's. A window that reports no `terms` has none on
  its page; a headless host's view (`window` 0) sees every terminal, as
  before. `Options::termNote` (in the hello) puts "Terminals opened while
  the session host is on appear here" in a muted line while the state
  has none.
- A tab opened before the setting was on has no document on the host and
  is left out of the page until it is opened again.

Checks: `sessionweb:in-process` (an in-process `SessionHost` with a routing
Sink, two windows' tabs, the view filtered to one, typing followed, the
host let go when the browser leaves); `sessionweb:window-terminals` (two
windows' terminals on one host: window 5's editable view lists only its
own, a show, keys, text, paste and resize for window 6's id reach nothing
and attach nothing, its own is shown and typed into, a view with no
window lists both, an opened terminal appears once reported and a closed
one leaves, one no longer reported is let go); `make guitest
SUITES=session_browser` (the alert's Cancel and Turn On, the address
caught rather than opened, Copy, plain requests with and without the
token and with another Host, a WebSocket that gets the window's document
and an edit typed in the window, two windows each with a terminal and a
page listing only its own, the other's id refused and its own typed into,
a closed terminal leaving its page, the port closed once the window is).

### Editing in the browser (stage 8b)

`Web::Options::editable` (the Mac's choice at Show; `mutible host --web
PORT --edit` or `attach ... --edit`): the page edits the document on show,
undoes through the host's history, asks for a save, and types into the
terminal on show. Read-only stays the default for the command line.

- **A guest, not an editor.** The server's client says Hello flag 2
  (`Client::setGuest`): its document seats are views, as a reader's
  (never a new document, never keeping one open, `DocGone` when the last
  editor closes it), and `Host::refusedFromViewer` lets it send only
  `DocEdit` in the history (no flag 1), `DocUndo` and `TermInput` beyond
  what a reader may (`sessionweb:guest`). A read-only view is still Hello
  flag 1 and its server refuses every page message but `show`
  (`refused` or `note`), before the host would.
- **The server sequences its pages**, as the host sequences renderers.
  `DocView` counts its own versions, one per change of its text whoever
  made it (`commit`), keeps a log of 20,000 (`since`), and queues each
  version as a `Change` that `flush` sends in order: the splices (or `all`
  lines when a splice will not do), `ops` to every page but the maker, and
  to the maker its `seq`, its `fix` and a `sel`. A page's `edit {base,
  seq, ops}` is moved past `since(base)` (`Ot::transform`, the server's
  winning ties: everything since is someone else's, as the page has one
  edit in flight), applied to the view, recorded on the server's client
  as one step (`openStep` with the page's name and coalescing,
  `breakCoalescing` when the page says `fresh`, selections mapped through
  what crossed), and committed. The client then does what any renderer's
  does: one edit in flight to the host, the host's edits moved past its
  own, handed back through `hostEdited`, which commits them as version
  `by` 0. A base older than the log, or ops that do not fit, are
  `refused` and the page gets the document again.
- **Commands.** Return, Tab (a caret, or a selection in one line),
  Shift+Tab, a selection over several lines, and Backspace carry `cmd` and
  `at` (the selection they acted on). The server maps `at` through what
  crossed and makes what `AutoIndent::newline`, `tab`, `backtab` or
  `backspace` say on its own text instead of the page's guess (Return:
  the line's indentation; Shift+Tab and block Tab: nothing), and sends the
  maker `fix`, the smallest replacement from its guess to that
  (`fixBetween`), plus AutoIndent's selection. The page takes `fix` as a
  change made just after its own edit: what is waiting moves past it with
  the caret after inserted text (`afterInsert`), so typing that followed
  Return lands after the indentation.
- **Undo** (`undo {redo}`) goes once the page has nothing unconfirmed;
  the server calls `requestUndo`, and the host's edit comes back as any
  other, with the step's selection for the page that asked
  (`Session::undoFor`). An outcome other than done is a `note`.
- **Save** (`save`) goes once the page is in step; the server settles its
  client (the host has every edit, and has passed it on) and calls
  `Options::save` on its own thread. The Mac's dispatches to the main
  queue, dispatches the app's client (so the tab has every edit), and
  saves the tab as `saveCurrentFile:` with a sender does for the tab on
  show (format and organize on save, the disk questions) or `saveTab:`
  for one behind. Without `Options::save` (a headless host) the host
  writes the file itself (below, "Saving through the host"). The tabs'
  dirty dots are the host's dirty flags in the state, polled every half
  second, and looked at again at once when one flips (DocDirty).
- **Terminal keys** (`tkey {key, mods}`, `ttext {text, mods}`, `tpaste
  {text}`) are encoded on the server by the view's own screen, which saw
  the same modes as the host's (`TerminalScreen::encodeKey` with
  `appCursorKeys`, `appKeypad` and `keyboardFlags`; `encodeChar`;
  `encodePaste` with `bracketedPaste`), and go to the host as
  `TermInput`. Mods are xterm's (Shift 1, Alt 2, Control 4); on a Mac the
  page leaves Option out, as it composes characters there.
- **Terminal size** (`tsize {term, cols, rows}`, 2026-11-18): an
  editable page measures the cells its terminal pane holds (a hundred
  zeros in the terminal's font, in a box of no size so the pane gains no
  scrolling; less the pane's padding) and says them on each whole
  `term`, a window resize and a `ResizeObserver` change, when they
  differ from what it last said. The server is one renderer for every
  page, so it keeps each page's size (`Conn::termCols`) and per terminal
  the page that typed last (`Session::typist`), and sends the host
  `TermResize` (`sizeTerminal`, only when it differs from what it last
  sent) with the typing page's size before its keys, or when that page
  resizes while it is still the last to have typed. A page that only
  looks is never the size. The host lets a guest's `TermResize` through
  `refusedFromViewer` (a reader's is still refused): the pty takes it
  only while the guest is the one that typed last (Host::sizer). The
  page draws the pty's size from `term` (its rows at `cols` ch, the pane
  scrolling sideways when wider).
- **The page's editor** (SessionWebPage.cpp, no third-party code): each
  line `{t, s, b}` (text, spans, its break: the server sends break 0 for
  the last line, 2 for "\r\n", 3 "\r", 4 U+2029, nothing for "\n").
  `shadow` is the server's lines at `version`, `flight` the edit sent,
  `queue` those waiting (typing that waited is joined into one while it is
  one step), and the lines on show are the shadow with them made
  (`applyOp`, which keeps the objects, so the elements, of lines it did
  not change, and the colors outside a change until the server's come).
  `render` keeps the elements whose line object is the same at both ends.
  Its transform is src/Ot.cpp line for line in UTF-16, the halving
  recursion included. The caret and selection are drawn over the lines
  from Range rectangles (only lines in view); a hidden textarea at the
  caret takes keys, input methods (only `compositionend`'s text is
  typed), and the clipboard (it holds the selected text, so Copy is
  enabled in every browser); a click is `caretRangeFromPoint` (or
  `caretPositionFromPoint`). Keys: the arrows (Option on a Mac, Control
  elsewhere, by words; Command on a Mac to the line's or file's ends),
  Home (to the first non-blank, then column 0) and End, Page Up and Down
  by the scroller's height, Backspace and Delete (a surrogate pair or a
  line break whole), Return, Tab, Shift+Tab, Escape, Command or Control
  A, Z, Shift Z (Control Y), S; Copy, Cut and Paste are the browser's
  events. A Markdown document shows its page, with Edit Source to edit it
  (an editable page opens on the source). A document with typing not yet
  confirmed is kept on show until it is.

#### Checks

`sessionweb:guest` (the host's rules for a guest, its `TermResize`
let through); `sessionweb:term-size` (a phone's page and a desktop's on
one view of a host terminal, the state looked at once: neither page's
size taken until it types, then the pty at the typing page's size before
its keys, `stty size` saying so, and both pages sent the terminal whole
at it; the other page's resize kept, the typist's taken; the editor's
renderer typing takes the opener's size back; its answer, flag 1, takes
nothing); `sessionweb:edit` (a
scripted page that keeps lines and pending edits as the script does,
against a host over its socket with the editor's renderer typing at the
same time: 120 rounds of both, ending on one text in the page, the host
and the renderer; Return after `def g():` making four spaces with the
next typing after them; undo and redo; a save reaching `Options::save`;
keys and Control C reaching the shell; a read-only view of the same host
refusing an edit, undo, save and keys; the socket refused for another
origin, a localhost page under a 127.0.0.1 Host, and no Origin);
`sessionweb:refusals` (`sameOrigin`); `sessionweb:doc-lines` (breaks and
versions). GUI: `session_web` types into the headless host's shell and
file through key events dispatched in the page; `session_browser` loads
the Mac's page in a windowless WKWebView, types into the window's file
with key events (Command Down, a line, Return), types in the window and
sees the page follow and its dirty dot, checks Return's indentation,
Command Z and Command S, and ends with page, window, host and disk on one
text. The page's line splitting and transform were also fuzzed under node
by hand against plain string edits and TP1 (not committed: CI has no
JavaScript runner).

### The tree in the browser (stage 7's first read)

The page has a file tree in a left sidebar (the owner's ask, 2026-11-18,
R6): `src/SessionFiles.{h,cpp}` reads the folder for the host, and the
protocol gained two kinds, `FsRead {req, window, json}` and `FsData {req,
json}` ("fs.read", "fs.data"), shaped as stage 7's general read: the
request's `op` names the read, so stage 7 adds reads (a file's bytes for
viewers, Quick Open's list) as new ops, not new messages.

- **Where a read is confined.** `Host::readRoot`: a headless host's own
  folder (`setFolder`), else the `root` of the window the request names,
  as that window's renderer reported it (`WindowTabs`; the Mac's
  `MCSessionBrowser reportTabs` sends the window's folder). With neither,
  the answer is `{"error": "no folder to read in"}`. `confinedPath`
  refuses an absolute path, an empty, "." or ".." name, a NUL, and a path
  whose `realpath` is outside the folder's `realpath`; what it gives back
  is spelled under the root (as the tabs spell paths), not the real path.
- **The listing** is the apps' trees' rule, not a new one: dotfiles only
  with `hidden` (the Mac passes `gShowHidden` at the server's start, as
  `Options::showHidden`), folders first in `TreeSort::order`, and what
  `FolderSearch::Ignore::Rules` (atTop, then `enter` down the path, a
  folder they ignore making all below it ignored) ignores is marked
  `ignored` and drawn in `tree.git-ignored`'s color (`paletteJson`'s
  `treeIgnored`), as the apps color it rather than leave it out. A symlink
  is marked `link`; one whose target is outside is `outside`, listed
  dimmed, never listed into or opened. Files carry `FileIcon::kindOf`'s
  name. At most `kMaxListed` (10,000) entries, the rest counted as `more`.
- **Viewers may read.** `refusedFromViewer` lets `FsRead` through (it
  changes nothing). `Client::requestRead` sends at once (never behind an
  edit in flight); the answer is `readAnswer(req)` after a dispatch, or
  `read()` waits.
- **The web server**: the page's `list {path}` becomes an `FsRead` for
  `Options::window`, answered to that page as `tree {path, root, entries,
  more | error}` (`takeReads`, beside `takeOutcomes`, after each
  dispatch; at most 256 reads outstanding). `open {path, keep}` is held
  inside `Options::folder` by `confinedPath` and must name a regular file;
  then `Options::open(abs, keep)` (the Mac: `openSessionPath:keep:` on the
  main queue, `revealPath:open:YES from:TreeClick|TreeCommandClick
  widen:NO`, so the window gets the tab its own tree's click would give,
  the row selected in its tree), answered `opening {path, abs, ok, why}`.
  A headless host has no `open`: the answer says it cannot open files yet.
  **Read-only pages list but do not open** (R7, reversing R6's decision):
  opening a tab changes the Mac's window, which a reader must leave as it
  is, so `open` is after the editable gate in `handleMessage` and a reader
  reads the file for a tab of its own instead (`readfile`, below, "The
  page's own tabs").
- **The page** keeps the open folders (`T.open`), each folder's last
  listing and errors, lists a folder each time it is opened (so it is
  current when opened), lists every open folder again on ↻, on `hello`
  (every reconnect) and when the page becomes visible again, and says
  which folders it has open (`watch`) whenever that changes: on a host
  that watches the disk their listings come again by themselves when
  they change ("The host watches the disk", below). On a page with
  `canOpen` (editable, with `Options::open`) a click on a file
  sends `open` (the second click of a double-click, or Command/Control,
  keeps the tab) and, once `opening` says ok, waits for a document with
  that `abs` in the state, then shows it (`takePending`); a file the page
  shows itself (R3, below) shows at once instead, and another viewer kind
  (database, archive, bookmark, a video format the browser lacks) says
  "NAME opens in the mutible window." in `#treenote`, and a text file with no
  document after 4 s says it opened in the window. The document on show's
  row is marked `current`. At 700 px and under the sidebar is hidden and
  the header's ☰ shows it over the page (a tap beside it closes it);
  wider, ☰ hides and shows it.

#### Checks

`host:fs-list` (the listing's order, dotfiles, ignore marks, links in and
out, kinds, one level at a time, an ignored folder's contents, twelve
refused paths, `confinedPath` directly, an unknown op, a window's folder
in an app's own host and none without one, a read-only renderer reading,
the messages through encode and decode, the cap); `sessionweb:tree` (over
the wire: no listing over plain HTTP, no socket without the token or from
another origin, the folder listed with marks, a subfolder, four escapes
refused, a read-only page's opens reaching `Options::open` with `keep`,
a folder and two escapes not opened, a headless server saying it cannot
open). GUI: `session_browser` reads the page's tree in WKWebView, clicks
a folder open and a file in it, sees the window open that file in its tab
and the page show it, and a picture's line. Checked by hand in headless
Chromium over CDP at 1100 and 390 px wide (not committed).

### Files for the page's viewers (R3, first slice)

The owner's ask (2026-11-17, trying 1.5.34): a PNG, PDF, video and the
like clicked in the page showed nothing. Now the host serves the bytes and
the browser shows them with its own viewers.

- **The host's read.** `FsRead`'s second op, `{"op": "read", "path",
  "offset", "length", "hidden"}`, answered `{"op", "path", "size",
  "offset", "length"}` with the bytes in `FsData.bytes` (base64 on the
  wire, as terminal bytes are; `Client::readAnswer(req, &json, &bytes)`,
  `forgetRead` for an answer nobody will take). Confined as the listing
  is (`confinedPath`), plus: no name starting with '.' anywhere in the
  path unless `hidden` (the tree's rule), only a regular file (`fstat`
  after opening with `O_NONBLOCK`, so a FIFO neither blocks the host's
  thread nor is read), opened at its `realpath` with `O_NOFOLLOW` (what
  was checked is what is read), at most `kMaxReadBytes` (4 MB) a read, on
  the host's thread. `length` 0 gives the size alone.
- **HTTP, not the socket.** `<img>`, `<video>` and the PDF viewer need an
  address, and video needs Range. `/v/ID/file/PATH` (it was
  `/file/TOKEN/PATH` until the credential's cookie, 2026-11-18; above,
  "Links, credentials and the Mac's question"): the browser sends the
  cookie with each, so an HTML page's relative pictures and style sheets
  are served too (`answer()` gives
  `Answer::File` with the path decoded by `pathDecode`: '+' kept, a NUL
  refused; the Host and Origin checks come first, as for the page). The
  server needs a page's socket open (the session is attached only then):
  without one, 503. `beginFile` reads the size (a read of 0 bytes), then
  `fileHead` answers 200, 206 (`byteRange`: one range, a suffix range,
  clipped; several ranges, another unit or a malformed header get the
  whole file, as HTTP allows) or 416, and `pumpFile` reads 2 MB pieces
  (`kFilePiece`) only while the connection holds under one piece unsent,
  so a 2 GB video costs 4 MB at most; at most 32 files at once. The
  connection ends after the file (Connection: close); a file that shrank
  mid-send cuts the connection, which the browser sees as too few bytes.
  `detach` (the last page gone) ends every file being sent; a dead
  connection's read in flight is `forgetRead`.
- **Only kinds `fileType` names** (by extension): image (png, jpg, jpeg,
  gif, webp, bmp, ico, avif, svg), pdf, audio (mp3, m4a, aac, wav, ogg,
  oga, opus, flac), video (mp4, m4v, mov, webm, ogv), html (html, htm,
  xhtml), and css with no view (an HTML page's own style sheets; fonts
  are left out: a font load is CORS and the sandboxed frame's origin is
  null). Anything else is 404: text opens as a tab, and nothing else is
  served at all. Caps on the whole file: 64 MB for pictures, HTML and
  CSS, 512 MB for PDF (413 past them), none for audio and video.
- **Script runs nowhere.** Every file response has its Content-Type and
  `X-Content-Type-Options: nosniff` (a .png holding HTML is never HTML),
  no-store, no referrer, and, except a PDF, `Content-Security-Policy:
  sandbox; script-src 'none'; object-src 'none'; base-uri 'none';
  form-action 'none'`: an SVG or HTML file opened even by its address in
  a tab of its own has an opaque origin and runs no script. The page
  frames HTML with `sandbox=""` too (no allow-scripts, no same-origin),
  matching the Mac's html.scripts default of ask by never running them;
  a later slice could offer Run Scripts. A PDF has no sandbox because
  Chrome's viewer refuses to run in a sandboxed frame or document; it
  runs in the viewer's own origin.
- **The page's CSP** gained `img-src data: 'self'` and `media-src 'self'`;
  `frame-src 'self'` was there. The rest is as before.
- **Tables over the socket.** `file {path}` (read-only pages too: it
  changes nothing) reads the first `kMaxTableBytes` (one read, 4 MB) and
  answers `table {path, columns, rows, truncated, size | error}` from
  `tableJson` (the core's `Csv`, tab for .tsv else `detectDelimiter`; a
  cut file's last row dropped; at most 200,000 cells, a cell cut at 2,000
  bytes on a character). At most 16 tables outstanding.
- **The tree's entries** carry `view` (`fileType`'s) when the page shows
  that file itself; `takeReads` adds it, so the rule is the core's.
- **The page.** A file with a `view` opens in a tab of the page's own
  (R7's `L.tabs`, the entry `{path, abs, view, viewer: true}`), on any
  page; an editable page also sends `open`, so the window opens it as
  before, and ignores its `opening` answer (`T.pending.shown`) so the page
  stays on its own tab even when the window's tab is a document (a CSV).
  `showViewer` hides `#code`, `#md` and `#note` and fills `#fileview` in
  `#docsec`: an `<img>` (on a checkerboard), `<audio>`/`<video controls
  preload=metadata>`, an `<iframe>` for a PDF, a sandboxed one for HTML,
  or the table (row numbers, the first row bold and sticky, as the Mac's
  CsvTable shows it; the `table` answer kept on the tab, so showing it
  again asks nothing). `#fileopen` in the doc bar is "Open in a new tab"
  (not for a table). A window tab, a text tab of the page's own, closing
  the viewer's tab, or a note hides it (`hideViewer` empties `#fileview`,
  so media stops). The tree marks the viewer's row through `L.on`.
  `mcSessionView.file()` says what shows, for the GUI check. A kind the
  browser cannot show (database, archive, bookmark) says it opens in the
  window, as before.
- **Not done in this slice**: SQLite and notebooks (the second slice,
  below), the LaTeX preview (the third), and git and review pages (the fourth); the window's viewer tabs (a picture's tab) are
  still not reported to the page (the Mac reports only tabs with a
  document on the host), so the page shows a picture only from its tree,
  and does not follow the window to one.

#### Checks

`sessionweb:files`: `fileType` over 30 names, `fileTarget`'s encoding,
`byteRange` over 15 headers, the heads (200, 206 with Content-Range, 416,
nosniff, the sandbox CSP on six kinds and not on PDF), `answer()` for
/file/ (token in the path, missing, wrong, in the query instead, a NUL,
another Host or Origin, POST), `tableJson` (quotes, TSV, a cut start, the
cell and size caps); the host's read directly (a piece, the size alone,
the 4 MB cap, the end, past it, a link inside, a dotfile with hidden, and
13 refusals: escapes, a link out, a dotfile, a folder, a FIFO, a missing
file, an empty name); FsData's bytes through encode and decode; then over
the wire with a headless host: 503 before a page, a PNG's bytes and
head, four refusals of access, nine escapes and kinds refused with
nothing of the outside file sent, text not served, SVG and HTML
sandboxed, PDF not, a 5 MB video whole (three pieces) and in four
ranges with a 416, the tree's views, a CSV's rows over the socket and
two refusals, and 503 again once the page has gone; the page's CSP.
GUI: `session_browser` clicks a PNG in the editable page's tree (the
page shows it in a tab of its own at the view's /file/ address, decoded
at its real width, and the window opens it) and a CSV (the page's table
has the core's rows, and the window opens it); then a PNG in the
read-only page's tree (its own tab, the window opening nothing, its ×
going back to the window's tab). Checked by hand in headless Chrome over CDP
against `mutible host --web` (not committed): a PNG at its width, an SVG
whose script did not run, an HTML page with its relative style sheet and
picture and its script not run, Chrome's PDF viewer in the frame, the
table, a WAV's duration read and a page fetch of a range answered 206.
The look in Safari, video seeking, and a phone need the owner's eyes.

### Notebooks, databases and Markdown in the page (R3, second slice)

What the core can render without the Mac: a notebook, a SQLite database,
and (already there) a Markdown file's page.

- **Read here, not through the host.** `notebook {path}` and `db {path,
  table, offset}` (any page: neither changes anything) are answered by
  `Web::notebookJson` and `Web::databaseJson` (`src/SessionWebViewers.cpp`),
  which read from `Options::folder` as `readfile` does: SQLite needs a
  path, not bytes, and a notebook may be past the host read's 4 MB.
  Both go through `openLocalFile`, the checks `localFileJson` made, now
  shared: `confinedPath`, no dotfile name unless the tree shows them,
  `O_NONBLOCK` and `fstat` as a regular file (a FIFO refused, never
  blocked on). `fileType` names `notebook` (.ipynb) and `database`
  (.sqlite, .sqlite3, .db, .db3) with no mime, so `/file/` serves neither
  as bytes (404) and the tree's entries carry the `view`.
- **A notebook** (at most `kMaxNotebookBytes`, 32 MB) is
  `Notebook::parse`, `toMarkdown` and `MarkdownHtml::page`, the window's
  own preview's Markdown: every text escaped, pictures data: images (SVG
  base64'd, so it is an `<img>` and runs nothing), links only relative,
  #, http, https and mailto, made valid UTF-8 (`SqliteRead::validUtf8`)
  because a WebSocket text frame that is not ends the connection.
  `MarkdownHtml` now writes a fence's label (the rest of its info string)
  as `<div class="code-label">` above the block, so Jupyter's "In [3]" and
  "Out [3]" show as in the window (Export as HTML gains it too; the
  corpus golden has the one CSS line). The page puts it in an `<iframe
  sandbox="" srcdoc>` with the palette's Markdown CSS (`withPalette`, as
  the Markdown frame; redrawn on `palette`): no scripts, an opaque origin,
  and the parent's CSP inherited (data: pictures only, nothing fetched).
- **A database** (`src/SqliteRead.{h,cpp}`, the core's one use of the
  system libsqlite3, now linked by the tests and `mutible-cli`; Linux
  already linked it): the header's 16 magic bytes checked first (a text
  file named .db is not opened), then `sqlite3_open_v2` at the file's
  `realpath` with `SQLITE_OPEN_READONLY | SQLITE_OPEN_URI`
  (`SQLITE_OPEN_NOFOLLOW` where defined) and `file:...?mode=ro`; a WAL
  database with no `-shm` or no `-wal` beside it (its writers closed)
  opens with `&immutable=1` at once, since a read-only connection makes
  them where the folder lets it (SQLite 3.22 on; the Mac's viewer tries
  `mode=ro` first and falls back on failure), `PRAGMA query_only`, the defensive flag,
  `TRUSTED_SCHEMA` off, no extensions, `SQLITE_LIMIT_ATTACHED` 0,
  `SQLITE_LIMIT_LENGTH` 16 MB (one row cannot take the memory), a 250 ms
  busy timeout, and an authorizer allowing only READ, SELECT, FUNCTION and
  RECURSIVE. The only statements are the schema's list and `SELECT * FROM
  "name" LIMIT ? OFFSET ?` for a name the schema listed (quoted, compared
  exactly; nothing of the page's becomes SQL). A progress handler stops
  each call at 2 s (`kTimeLimit`): a recursive view, a huge OFFSET. The
  connection is opened per request and closed at once, so no lock is held
  between reads; a writer waits at most one statement. A page is
  `kDbPageRows` (100) rows or about 4 MB of text; a text cell cut at 2,000
  bytes comes as {text, bytes}, a blob as {blob: size}, NULL as null.
- **The page**: `drawNotebook` and `drawDb` in `#fileview`, a viewer tab
  of the page's own like a picture (no "Open in a new tab": there is no
  address). The database bar has a `<select>` of tables and views
  (option values and text set as properties), "Rows 1–100, more after",
  Previous, Next and a Read-only label; the rows a `<table>` with a
  sticky header of the column names. Every name and cell goes in by
  `textContent`, so markup in a table or column name is text.
- **Markdown** was already the page (`MarkdownHtml::page` in the sandboxed
  `#md` frame) with `#modebtn` flipping to the lines; its label is now
  Show Source on a page that cannot edit (Edit Source stays for one that
  can), Show Page going back.
- **Not here**: the LaTeX preview (the third slice, below) and git and
  review pages (the fourth); no query box (the Mac's viewer has one).

#### Checks

`sessionweb:viewers`: `fileType` for the new kinds, `SqliteRead`'s pieces
(the header, WAL, `quoteName`, `uriFor`, `validUtf8` over good, cut,
surrogate and overlong bytes), a Latin-1 CSV's cell made valid; a
notebook rendered (heading, emphasis, In and Out labels, the picture);
a hostile notebook (script in Markdown, code, stream, error and HTML
outputs, a picture's data leaving its attribute, an SVG with onload and
script, javascript: and an iframe) with no `<script`, `<iframe`,
`onerror="`, `onload` or `javascript:` left and the page valid UTF-8;
nine notebook refusals (links and paths out, a dotfile, a folder,
missing, another kind) with nothing of the outside file sent, and 32 MB
refused; a database with hostile table and column names (`<script>`,
quotes) as text, NULL, blobs, a cut cell, bytes not UTF-8, reals; paging
over 250 rows; four names not in the schema refused (an injection
among them); a recursive view stopped at a 200 ms deadline in bounded
CPU; the byte cap; the file's bytes, mtime and the folder's names
unchanged; a writer mid-transaction not blocked (it commits after the
read); a WAL database closed (opened immutable, no -wal or -shm made) and
live; nine database refusals; then over the wire with a headless host.
GUI: `session_browser`, on the read-only page, clicks a hostile notebook
(the sandboxed frame's html has no `<script` and `window.pwned` stays
undefined), a hostile database (its names and cells as text), picks
another table, presses Next, and checks the file's bytes unchanged; and
a Markdown file's Show Source and Show Page. Checked by hand in headless
Chrome over CDP against `mutible host --web` (not committed): both
notebooks drawn, the hostile one running nothing; the database's tables,
cells, paging, and a recursive view stopped after 2 s; Show Source; the
database bar at 390 px; the file's hash unchanged. The look in Safari and
on a phone needs the owner's eyes.

### The LaTeX preview in the page (R3, third slice)

The owner's ask (R3): the LaTeX preview did not show in the browser view.
Now a LaTeX document on the page shows the PDF the window's own preview
typeset, and the new one each time the window typesets again; the page
never starts a typeset of its own when the window's PDF is current.

- **Text first.** A `.tex`, `.ltx` or `.latex` file (`typesetSource`, the
  Mac's list) stays text: a document's `doc` and a page's own `filetext`
  carry `latex: true` (`DocView::snapshot`), the tree gives it no `view`,
  and `/file/` does not serve it. The page opens it on its pages
  (`D.mode` "page", on an editable page too, as the window opens it in
  its preview), and `#modebtn` flips to the lines (Show Source, or Edit
  Source on an editable page) and back, as for Markdown.
- **The app typesets, the server keeps.** `Web::Typesets`
  (`src/SessionWebTypeset.cpp`) keeps, by the document's real path, the
  state (working, ready, failed), the last PDF that worked (kept while
  another runs and through a failure), the failure's text (64 KB, valid
  UTF-8), a version for every change and a `pdfVersion` for every new
  PDF; ready with the same bytes changes nothing. At most 64 entries, the
  one changed longest ago going first; a PDF over 512 MB is a failure.
  `Server::typesetWorking`, `typesetReady` and `typesetFailed` (any
  thread) change it and wake the server, whose loop (`sendTypesets`)
  sends each page showing that document a new `latex` message.
- **A page asks.** `latex {path}` (any page: the app typesets from a copy
  and changes nothing of the user's) takes a path from the folder or a
  document's path under it (`relativeInFolder`: as spelled, else both
  resolved), refuses anything `openLocalFile` refuses (outside the
  folder, a link out, a dotfile unless the tree shows them, not a regular
  file) or that is not LaTeX, with `state: "refused"` and the app never
  asked; else it remembers the document on the connection, calls
  `Options::typeset(abs)` and answers with `typesetJson`: `state` (ready,
  working, failed, none, refused), `url` (`typesetTarget` plus `?v=` the
  `pdfVersion`, so a new PDF is a new address the frame loads), `text`
  (the log, or what to do). With no `Options::typeset` (a headless host)
  a document with nothing published is "none", and its text says the
  window's own page shows the pages.
- **`/v/ID/typeset/PATH`.** The credential's cookie as for `/file/`
  (`Answer::typeset`), then `beginTypeset`: LaTeX only, a page's socket
  open (503 before), `openLocalFile` again (so a typeset kept for a file
  outside the folder is never served through a link), a PDF kept (404
  before), then the PDF's head (no sandbox CSP: Chrome's viewer will not
  run in one; nosniff, no-store), 206 and 416 by `byteRange`, and the
  bytes from memory 2 MB at a time as the connection takes them
  (`FileSend::mem`, counted among the 32 files at once).
- **The pages as pictures (keeping the reader's place).** The owner's
  ask: a new typeset reloaded the frame and threw the reader back to
  page 1, and the browser's viewer gives the page no way to read or set
  its place (pdf.js is a third-party dependency). So, when the app gives
  a renderer (`Options::typesetPageSizes` and `typesetPageRender`, both
  or neither), `Server::typesetReady` reads each new PDF's page sizes in
  points (on the caller's thread, once a PDF: the same bytes keep the
  sizes they had; at most `kMaxTypesetPages`, every size positive) and
  `Typesets` keeps them with it (`Entry::pages`); `typesetJson` then adds
  `pages` ([[w, h], ...], to a hundredth of a point) and `pageUrl`
  (`typesetPageTarget` plus `?v=` the `pdfVersion`). No renderer (a
  headless host, the Linux port), or pages that could not be read: no
  `pages`, and the page frames the PDF exactly as before.
- **`/v/ID/typeset-page/PATH?v=VERSION&p=N&w=WIDTH`.** `answer()` takes
  it as /typeset/ (the credential's cookie only, `Answer::typesetPage`),
  then `beginTypesetPage` checks as `beginTypeset` does, in its order: a
  renderer (404 without), LaTeX only, a page's socket open (503), the 32
  files, then the query (`typesetPageAsk`: v, p from 1 and w, digits
  alone, else 400; w clamped to [64, 4096]), `openLocalFile` again, a PDF
  kept, `v` its `pdfVersion` (404 for any other: an old picture is never
  served), sizes kept, `p` in range (404). The width drawn is
  `typesetPageWidth`: never more than `kMaxPagePixels` (24 million) in
  all, so a tall page is drawn narrower. The PNG (image/png, nosniff, the
  sandbox CSP, no-store) goes from memory like the PDF; a drawing that
  failed is a 500, too many waiting a 503.
- **`PageRenders`** (`SessionWebTypeset.cpp`) draws on threads of its own,
  at most `kThreads` (2) at once, started as work comes and joined by
  `~PageRenders` (reset first in `~Server`, so no drawing wakes a closed
  pipe). A page asked for twice while it is drawn is drawn once; the
  connection waits with `FileSend::drawing` (not held to the request
  deadline, as a file being sent is not) and `pumpFile` sends it once the
  wake comes. Pictures are kept by (document, version, page, width): only
  each document's newest version's (asking for a newer version drops the
  older ones, and an older one is refused), within 64 MB, the one used
  longest ago going first; a failure is kept as one, so it is not drawn
  again; at most `kMaxWaiting` (64) wait.
- **The Mac's renderer** (`mac/src/TypesetPages.{h,mm}`): CoreGraphics
  and ImageIO only (`CGPDFDocument`, a bitmap context, `CGImageDestination`
  to PNG), never PDFKit or AppKit, so it runs on the server's threads.
  Sizes are the crop box turned by the page's rotation; a page is drawn
  on white at the width asked, scaled up from the page's own drawing
  transform (`CGPDFPageGetDrawingTransform` never scales up). Each thread
  keeps the last document it parsed (`thread_local`, compared byte for
  byte), so a typeset's pages parse the PDF once a thread.
- **The Mac.** `LatexView` announces each typeset (`onTypeset(path, pdf,
  error)`: both nil as it starts; tectonic missing or the copy not
  written are failures too) and keeps what a page asks about
  (`typesetting`, which counts the typing debounce, `typesetPdf`,
  `typesetFailure`). `makeLatexPreview` calls `wireSessionTypesetOf:`
  (the SessionBrowser category), which forwards each to the window's
  `MCSessionBrowser` (`typesetOf:pdf:error:`, nothing while no server
  runs). The server's `Options::typeset` runs `typesetForSessionPage:` on
  the main thread: a tab of the window on that file (paths compared
  resolved) with a preview gives what the preview has
  (`typesetOf:view:`: its last PDF, then working or its failure), and
  never typesets again; otherwise the `MCSessionBrowser` keeps a preview
  of its own (`typesetInBackground:source:`, a `LatexView` in no window,
  at most four, stopped with the server) typeset from the tab's text, or
  the disk's for a file the window has not open, and again only when that
  text changed (`setPath:source:`). Its hidden sibling and output folder
  are the preview's usual ones (latex.md), gone when it ends.
- **The page.** `showMode` shows `#tex` (`#texnote`, the `#texframe`
  iframe, `#texlog`) for a LaTeX document on its pages and asks
  `latex` each time (the path as it knows it: a tab of its own by its
  path from the folder, a document by the session's path), again after a
  reconnect; `onLatex` sets the frame's address when it changed (ready,
  or working with the last PDF: "Typesetting again…"), shows the log for
  a failure ("The document did not typeset. tectonic said:"), and the
  text for none or refused. Leaving the pages (another tab, Show Source,
  a viewer, a note) empties the frame. `mcSessionView.typeset()` says
  what shows, for the GUI check.
- **The page's pictures.** With `pages`, `#texpages` (a scroller of the
  page's own, in place of the frame) holds one lazy `<img>` a page, laid
  out before any is drawn by its `aspect-ratio` (the page's points), so
  nothing shifts as pictures arrive; `w` is the column's width (at most
  1100 CSS pixels) times `devicePixelRatio`, rounded up to a step of 256
  (256 to 4096), so a small resize asks for nothing new and the server's
  pictures are found again. The place (`texPlace`) is the page whose span
  (its top, the first's from 0, to the next page's top) holds the
  scroller's top, and how far into that span. On a new `pageUrl`
  `drawPages` takes the place, sets each picture's ratio and address in
  place (extra pages removed, new ones added; the browser keeps the old
  picture until the new one loads), and goes back to it (`texGo`); a
  place past the new last page goes to the last page's top. A failure
  hides the scroller and keeps the place for the next that works;
  another document, Show Source, or leaving the pages forgets it. A
  resize keeps the place and draws again at the new step.
  `mcSessionView.texScroll(page, frac)` scrolls there for the GUI check.
- **Not done**: no click to the source, no edit box, no forward search,
  no text selection or find in the pictures, and no Warnings list on the
  page; without a renderer (a headless host, Linux) the frame still
  reloads from the top; a page's typing (an editable page) reaches the PDF
  when the window's preview typesets it, as the window's own typing does,
  so beside the source it waits for a save; an `\input` file typesets
  alone (as the window's preview of it would), not as its main document.
  Linux's port does not publish its previews yet (it has no session
  browser).

#### Checks

`sessionweb:typeset`: `typesetSource` over ten names, `typesetTarget`'s
encoding, `relativeInFolder` (relative, under the folder, through a link
either way, outside, a sibling folder's prefix); `Typesets` (working
once, ready, the same bytes again nothing new, working keeping the PDF,
ready again with the same address, a new PDF a new one, the same file by
a link's spelling, failure keeping the PDF, the failure's cap and
UTF-8, an empty failure, a null PDF, the 64-entry cap); `typesetJson` in
each state; `latex` on a document and a page's own file and not on
others; `answer()` for /typeset/ (decoded, the credential, a NUL, a near
miss, POST); then over the wire with a headless host and a stand-in app
that records what it was asked: 503 before a page, a published PDF
ready at once and the app asked with the file's path, its bytes, a
range and a 416, working with the last address, a 5 MB PDF at a new
address in pieces and a suffix range, the same bytes again sending
nothing, a failure's log, a document's absolute path taken as the same
file, one with nothing yet "working" and 404 until it is published,
nine refusals (outside, a link out, "..", a dotfile, not LaTeX, an
absolute path elsewhere, missing, a folder) with nothing of the outside
file sent and the app never asked, seven refused addresses (404) though
a typeset is kept for the outside file, no cookie 403, `/file/` not
serving the .tex, the file unchanged, and 503 once the page has gone.
GUI: `session_browser`, on the read-only page with a stand-in tectonic:
the window opens a document in its preview, the page follows it and
shows the pages at its /typeset/ address, a fetch from the page gets the
window's PDF byte for byte, Show Source shows the text; an agent's
rewrite read by the window (`checkTabsOnDisk`) typesets again and the
page's frame moves to a new address holding the new PDF; a document the
window has not open, clicked in the page's tree, shows in a tab of the
page's own typeset by the server's own preview, the window opening
nothing, the file unchanged and no sibling left. Checked by hand in
headless Chrome over CDP against a host with a scripted app (not
committed): the click, "Typesetting…", the frame in Chrome's PDF viewer,
a fetch of 200 application/pdf, the second PDF at ?v=2, Show Source and
Show Page. The look in Safari, the viewer's place after a re-typeset,
and a phone need the owner's eyes.

`sessionweb:typeset-pages` (the pictures): `typesetPageTarget`;
`typesetPageAsk` (good, both clamps, eleven bad queries); `typesetPageWidth`
(the clamps, a tall page narrower within the pixel cap); sizes kept with
new bytes only; `typesetJson` with and without sizes (to a hundredth,
kept while working); `PageRenders` (six pages, each drawn once, at most
two at once, the wake, the byte cap keeping the newest, a kept picture
drawn no more, a failure kept, a newer version dropping the older and
refusing it, Busy past 64 waiting, destroyed while drawing); `answer()`
for /typeset-page/ (decoded, the credential, a NUL, a near miss); then over
the wire with a headless host, a stand-in renderer, and a second server
with none: 503 before a page, `pages` and `pageUrl`, a picture at the
width asked and clamped both ways, drawn once for two asks, 404 for a
page past the end, 400 for p=0, no w and no v, 404 for another version
and v=0, 403 without the cookie, five refused paths (not LaTeX, a link
out, "..", an absolute path, missing) with a typeset kept for the outside
file and nothing of it sent, a shorter typeset's new sizes and address
with the old address 404 and its third page 404, a drawing that failed
500, a PDF whose pages could not be read sent with no `pages`, the
server with no renderer sending no `pages` and 404 for a picture, the
PDF's own address unchanged, and 503 once the page has gone. GUI:
`session_browser` now sees the window's six-page typeset as six pictures
(no frame), fetches the first (200, image/png, a PNG's signature),
scrolls halfway into the third page, and after the agent's rewrite (six
taller pages) checks the pictures' new address, the page still halfway
into its third page and the scroller's offset moved to keep it; the
server's own preview's one-page typeset shows as one picture. The
pictures' sharpness on a Retina screen and in Safari, and a phone, need
the owner's eyes.

### Source Control and the review in the page (R3, fourth slice)

The owner's ask (R3): git and review pages did not show in the browser
view. Now the page's sidebar has Source Control beside Files, listing the
folder's uncommitted changes as the window's panel does, and a file clicked
shows the review page of those changes (the window's Uncommitted Changes
page) in a tab of the page's own, inline or side by side. Read only, on
every page, editable or not.

- **The core reads; the server runs it.** `src/SessionWebGit.{h,cpp}`:
  `GitReads` runs the core's `ChangeReview::readUncommitted` (the GTK
  review page's reading: one status, ls-files, ls-tree, cat-file --batch,
  then the disk) on a detached thread of its own, one read at a time, an
  ask while one runs being one more read; a read that shows the same
  (`ChangeReview::fingerprint` with the top level, branch line and error)
  is no new `version`. Its destructor never waits: the thread holds the
  state by `shared_ptr`, and the wake is cleared under the lock, so
  `~Server` resets `git_` first, before the wake pipe closes.
  `Read::branchText` is new (the panel's branch line).
- **git with fixed arguments.** The page never names a command, an
  argument or a path to git: `git {watch}` asks for a read, `review
  {opened, side, file}` picks from the last read by file key (a key no
  file has is `gone`), the gap ids only a set the layout looks up
  (`openedFrom`, at most `kMaxOpenedGaps` 4096; `sideFrom`). The Mac's
  `Options::git` runs `MCGitRunSync`/`MCGitRunSyncWithInput` (the git it
  found, never /usr/bin/git's shim, its environment and time limits); a
  headless host's is the core's `runGit`: `posix_spawnp("git", "-C",
  dir, ...)`, no shell, its own process group, SIGPIPE default, stdin from
  an unlinked scratch file (no pipe to fill), GIT_OPTIONAL_LOCKS=0 (a
  status never rewrites the index), GIT_TERMINAL_PROMPT=0, GIT_EDITOR=true,
  GIT_DIR, GIT_WORK_TREE and GIT_INDEX_FILE dropped, SIGTERM at 30 s and
  SIGKILL 2 s later, 256 MB of output at most.
- **Held to the folder** (`confineReview`): a file outside the folder (a
  folder below the repository's top level) is dropped, a dotfile too
  unless the tree shows them (the page's read rule), and a work tree file
  that `lstat` says is a link, or whose `realpath` is outside the folder,
  is made a symbolic link's note with no text (`readUncommitted` reads the
  work tree with `readFileStable`, which follows links: an untracked link
  to a file outside would have shown it). A folder git places outside its
  own top level shows the "not in a repository" error.
- **What the page gets.** `git` (`gitStatusJson`): version, top, branch,
  initial, files ({key, section, letter, path, orig, header, added,
  removed}), count, error. `review` (`reviewJson`): one
  `ChangeReview::layout` of every file (three lines of context, gaps
  closed unless opened), each file's rows as arrays (`c`, `r`, `a`, `x`
  for a conflict line with its part, `g` a gap with its id and count, `n`
  a note), syntax and changed words as [start, length, style] in UTF-16
  units; a file asked side by side is laid out from its `SideBySide` rows
  with the same folding and gap ids (`s` rows, kind c, m, r, a, the words
  on both sides). Past `kReviewRowBudget` (20,000) rows a file comes as
  its header with `more` and the page asks for it alone (`reviewfile`). A
  row is cut at `kReviewRowChars` (2,000 units) with an ellipsis. The
  window's "Side by Side or Open shows it" note for a large file reads as
  the window's review showing it.
- **Updates.** A page that sent `git` watches until `git {watch: false}`
  (the page sends it when neither Source Control nor the review tab is on
  show). `Server::gitChanged()` (any thread) marks the read stale; the
  loop asks for one at most a second after the last (`takeGit`), only
  while a page watches, and sends `git` to each watching page whose last
  version differs, or that asked. The Mac calls it from the window's
  FSEvents callback (`sessionFolderChangedOnDisk`, the SessionBrowser
  category's hook in EditorController+Tree.mm), which sees writes under
  the folder and .git inside it: an agent's edit, git in a terminal, the
  window's own panel. **A limit**: a folder below the repository's top
  level sees no .git events, so a commit made elsewhere shows at the next
  change under the folder (as the tree's git colors). A host that watches
  the disk (`mutible host`, and the Mac's own since stage 7's watching:
  "The host watches the disk", below) says so with FsChanged's `git`,
  which calls `gitChanged` too; the page still reads again on ↻, `hello`
  (a reconnect) and `visibilitychange`, for a host that does not.
- **The page.** `#sidemodes` (Files, Source Control) swaps `#tree` for
  `#git` (`#gitsum` the branch and count, `#gitlist` the rows: name,
  folder, letter in the tree's git colors, `paletteJson`'s new `git`);
  ↻ reads the mode on show. A row's click opens the review tab (`L.tabs`
  entry path `/changes`, which no relative path is, label Changes,
  `view: "review"`) at that file (`G.goto`), drawn in `#fileview.review`
  by `textContent` only, each file a sticky header with Side by Side (or
  Inline, or Show Changes), a gap row's click opening it (`reviewfile`).
  A new `version` asks for the review again with the page's opened gaps
  and side-by-side files, and keeps the place by the file at the top.
  Syntax colors reuse the theme's rules (`#review .sN`); tints are the
  Mac's review's (removed #F14C4C at .16, added #73C991 at .16, words .38
  and .36). `mcSessionView.git()` and `review()` say what shows.
- **Not done here** (the window's commit and worktree pages and the
  pictures came next, below): no graph, no Open of a file from the
  review, no F7. Nothing stages, discards, commits or applies, by design.

#### Checks

`sessionweb:git` (a real git in a scratch repository): `runGit` (output,
a failure's status, stdin, not a repository); `readUncommitted` held to
the folder: the staged file first, a change, a new and a deleted file, a
dotfile left out (in with hidden), an untracked link to a secret outside
shown as a link with no text, a subfolder showing only its file, an error
outside a repository; `gitStatusJson`'s sections and letters; `reviewJson`:
removed and added rows with numbers, changed words, syntax spans, a gap,
the gap opened, side by side with the changed pair's words on both sides
and the same gap id, a 5,000-character line cut, a link's note, a
deleted file's removed row, the row budget's `more`; `openedFrom` and
`sideFrom` capped; `GitReads` (a version only for something new, the
wake, none once destroyed mid-read); then over the wire with a headless
host: a review before any read pending, the list, the review with a file
side by side, one file, a key no file has, nonsense answered as the whole
review, `gitChanged` reaching a watching page with a new version, nothing
once it stops watching, no byte of the secret, and the status and the
index file byte for byte as they were. GUI: `session_browser`, on the
read-only page: the folder made a repository with a staged change, a
change and a new file; Source Control lists them staged first; a click
opens the review at that file with the removed and added lines, changed
words, syntax colors and only Side by Side buttons, the window opening
nothing; Side by Side pairs the changed lines; the gap opened shows every
line; an agent's edit on disk reaches the review with no press, side by
side and the gap kept; HEAD and the staged list as they were. The look in
Safari, a long review's scrolling, and a phone need the owner's eyes.

### The window's commit and worktree pages, and pictures (R3, last slice)

What #262 left: the window's open commit pages and worktree pages
(Compare with Main) on the page, and the review's pictures (#217's image
diffs). Both read only, on every page.

- **The window says which.** `WindowTabs` gains `reviews`
  (`Web::reviewsReportJson`: [{kind "commit", hash | kind "worktree",
  path, title, onShow}], at most 32, a page that does not hold up left
  out). The Mac's `sessionBrowserReviews` (the SessionBrowser category)
  lists the `MCChangeReviewPage`s with a `commit` or a `worktree` in both
  groups' strips, the tab on show marked; `MCSessionWindow reviews` puts
  them in the record, so they ride the half-second report. The window's
  Uncommitted Changes page is left out (the page has its own).
- **The server checks it again** (`lookAtState`, `reviewPagesFrom`: the
  report is a renderer's): a known kind; a commit by 4 to 64 hex digits
  only (`commitName`; never `HEAD~1`, never `--output=...`); a worktree by
  an absolute path of valid UTF-8 with no control character; titles cut
  at 300 bytes; each id once. The page gets `reviews` [{id, kind, title,
  onShow}] in the window's state (`reviewsViewJson`), ids
  `commit:HASH` and `worktree:PATH`, and `Session::reviews` keeps what
  each id stands for. Another window's pages are never listed (the
  window filter comes first).
- **A page picks by id, git reads by the host's own state.** `review
  {page}` (any page) names an id; one the state does not list is answered
  `error` ("no longer open in the mutible window") and nothing runs. The
  first ask makes the page's `GitReads` over `readReviewPage`, on a
  thread of its own as the uncommitted read: a commit is the core's new
  `ChangeReview::readCommit` (the Mac's `ReadCommit` ported: `show -s`,
  `diff-tree -r -z -M` against the first parent or `--root`, one
  `cat-file --batch`; `review-read:commit`) in the session's folder's own
  repository, whatever root the window's page had, then `confineReview`
  to the folder; a worktree only when `worktree list --porcelain` run in
  the folder names it (realpath compared; not the main checkout, not a
  bare one), compared with `AgentView::mainRef` of that list (the main
  checkout's branch, never a name the report gives), read by the core's
  `readWorktree` and held by `confineReview` to the worktree's own folder.
  `readWorktree` now marks each file read from the disk `workRead`, so
  an untracked link in the worktree (to a secret elsewhere) is shown as a
  link with no text. Pending first, then `reviewread {page, version}`
  for each new version the page has not had, and the page asks again
  (`review {page}` answers from the last read at once). A worktree page
  shown is read again on `gitChanged` (the window's FSEvents see a
  worktree under the folder; one elsewhere is read again on ↻ and on
  coming back to the page), at most once a second with the uncommitted
  read; a commit page never (a commit does not change) except on ↻
  (`reread`). `watch: false` (leaving the tab) stops it; a page the
  window closes is let go (its read dropped, the conn's `reviewPage`
  cleared) at the next state.
- **The header** (`ReviewRead`'s title, detail and body): a commit's
  subject, its byline (`commitByline`) and the counts, the rest of its
  message; a worktree's "x compared with main", "against main at the
  branch point (1a2b3c4)", its branch and the counts. `review` carries
  them with `page`.
- **Pictures** (every review, the uncommitted one too): the page's reads
  give `ImageReading` `pageImages()`, whose `pictureSize` reads PNG, GIF,
  JPEG, WebP, BMP and ICO sizes from their headers (no decoding; a TIFF
  or HEIC file, which Chrome cannot show, stays the binary note), so
  `showAsImages` makes the file a picture under the window's caps (64
  megapixels, 4 MB a side). `reviewFileJson` gives such a file `images`
  [{side, label (the window's `imageLabel`), width, height, bytes, url}]
  and no image rows; without a URL maker the old note stays. The bytes
  are the read's (`Extra::oldImage`, `newImage`), served at
  `/v/ID/picture/PAGE/VERSION/FILE/SIDE` (`pictureTarget`; PAGE 0 the
  uncommitted review, else the number the server gave the page's reads):
  numbers only, so the address names no path or key. `answer()` takes it
  as `/file/` (the credential's cookie, Host and Origin), then
  `beginPicture`: a page's socket open (503 before), counted among the
  32 files at once, the read named by PAGE, only while VERSION is its
  latest (404 once the changes moved on: the page asks for the new
  review anyway), only a file shown as pictures and a side it shows, the
  kind `fileType` serves as an image (its mime, nosniff, no-store, the
  sandbox CSP, its 64 MB cap), Range as for a file, from memory
  (`FileSend::mem` aliasing the read, which stays alive while it is
  sent). `confineReview` now also drops a linked file's pictures (their
  bytes came through the link). `printOf` hashes the pictures' bytes, so
  a picture that changed alone is a new version.
- **The page.** The window's pages are tabs in the strip after its
  documents (class `review`, no ×: only the window closes them), titled
  as the window titles them; a click shows the review in `#fileview` as
  the Changes tab does (`L.tabs`' entry made from the state,
  `windowReviewTab`, path `/review/` + id). Per review state (`RV`, by id,
  "" the uncommitted one): its answer, opened gaps, side-by-side files.
  A page review has `#review .rtop` (title, a Read-only mark, detail, the
  body in pre-wrap) and no section headings (its files are Plain). A
  file's pictures are `.rimgs`: a column each, its label above an `<img>`
  at the pixel size (`width`/`height` attributes for its room before it
  loads), never taller than 320, on the checkerboard; an image that fails
  says so in its label. A page the window closes leaves the strip, and
  if it was on show the page goes back to the window's tab
  (`dropGoneReviews`). A reconnect asks for the review on show once the
  state lists it again. `mcSessionView.review()` gains `page`, `title`,
  `detail`, `body`, and each file's `images` (with `naturalWidth`).
- **Not done**: the page does not follow the window to a review page it
  shows (the tab on show is marked `onshow`, nothing more); no Open of a
  file and no F7 from these pages; GTK reports no review pages (it has no
  session browser); the Mac's own pages still read with ChangeReviewPage.mm's
  `ReadCommit` and `ReadWorktree`, beside the core's twins.

#### Checks

`review-read:commit`: `readCommit` over a scratch repository (the header,
the parent, three Plain files with the commit's text and not the work
tree's, an added file, a picture's two versions and bytes, a root commit,
a name that is no commit, no repository). `sessionweb:pictures`:
`pictureSize` over PNG (cut, zero, too wide), GIF, JPEG (and scan data
first), WebP VP8X, BMP top-down, ICO's largest entry, text, empty, TIFF;
`pictureTarget` and `pictureParts` over 12 bad parts; `answer()` refusing
/picture/ without the cookie. `sessionweb:review-pages`: the report and
its check (a hostile report: an option, `HEAD~1`, short and long names, a
relative path, a newline, an unknown kind, non-objects, a 400-byte title,
a duplicate; the 32 cap; the view leaves out the hash); against a real
git with an agent's worktree outside the folder: a commit's header,
detail, files held to the folder (no dotfile unless hidden, a subfolder's
one file), its picture's images JSON with the window's label and the
addresses, the note without them, names that are no commit (an option
among them, which writes nothing); the worktree's title and detail, its
change, its new picture, the dotfile left out, the untracked link to a
secret shown as a link with no bytes, not the main checkout, not a folder
that is no worktree; `GitReads` over a page with a picture that changed
alone giving a new version; then over the wire with an in-process host
whose window reports both pages and two that do not hold up, and another
window one of its own: the state's ids and titles only, pending then
`reviewread` then the review with its header, the pictures' bytes over
HTTP (type, nosniff, sandbox), refused without the cookie, under another
version, at five made-up addresses and for a text file; one file by key;
two pages the window does not have; the worktree page with the link and
its new picture; `gitChanged` bringing a new version; the window closing
the commit page (the state, the ask and its picture all refused); no
SECRET or TOKEN in anything sent; HEAD, the status and the worktree's
index unchanged. GUI: `session_browser`, on the read-only page: two
commits with a picture made bigger, and an agent's worktree (outside the
folder) with a change and a new picture; the window opens the commit's
page and the worktree's; the page's strip lists both (not as its own);
a click shows the commit's page with its title, its change, and the
picture's Before and After decoded at 2 and 4 pixels wide from /picture/
addresses, labeled as the window labels them, only Side by Side, the
window opening nothing; the worktree's tab shows "compared with", the
agent's change and the new picture decoded, no Apply to Main; the window
closing the commit's page takes its tab off the page, the worktree's
staying on show; closing the worktree's page puts the page back on the
window's tab. The look in Safari and Chrome (the header, the pictures'
row, a tall picture capped at 320), a phone, and a big worktree page
need the owner's eyes.

### The window's browser tabs in the page (R4)

The owner's ask (2026-11-18): the page lists the window's browser pane, the
web pages beside the editor, as a "Browser" group in the tab strip, and
frames the one picked.

- **The report.** No new message: the window's `WindowTabs` json gains
  `browser` {tabs: [{url, title}], active} (`Web::browserReportJson`:
  empty and over-8 KB addresses left out, the tab on show counted among the
  rest, titles cut at 300 bytes on a character, at most 100). The Mac's
  `MCSessionBrowser reportTabs` adds it when `browserTabs` gives one
  (EditorController+SessionBrowser's `sessionBrowserTabs`: the pane's
  `tabAddresses`, `tabPageTitles` and `selectedTab`; nil while the window
  has no pane), so it rides the half-second report and the host keeps it
  in `windows_` with the rest. A headless host has no window and GTK
  reports none: no `browser`, no group.
- **Only that window's.** `lookAtState` already drops other windows
  (`Options::window`); it replaces each kept window's `browser` with
  `browserViewJson`, which checks the renderer's report again and marks
  each tab `web` (`webAddress`: only these are framed) and `loopback`.
- **Opening an address** (`browse {url}`, answered `browsing {url, ok,
  why}`): only from an editable page (a read-only one gets a note, before
  anything else) and only when `Options::browse` is set (the hello's
  `canBrowse`; the page shows its field only then). `webAddress` takes
  http and https with a host, no user name or password before it (a
  `http://good@evil` trick), no space or control character, at most 8 KB;
  javascript:, file:, data:, about:, blob:, view-source: and the rest are
  refused in the core, never left to the Mac. The Mac's `browse` runs
  `openSessionAddress:` on the main queue: `agentBrowserPane` (made and
  shown, no home page), then `openAddresses:` (a tab at the address shown
  again, else a new tab), the keyboard kept where it was.
- **The page.** The pane is `#websec`, beside `#docsec` (R7: it was a
  "Browser" group in the editor's strip, shown in the editor's place, the
  owner's bug a), with its tabs in `#webtabs`: the title and address, an
  "Open in a new tab" link
  (`rel="noopener noreferrer"`), always shown with the frame because a page
  cannot tell a site that refused framing (X-Frame-Options, CSP
  frame-ancestors) from a blank one, a muted line for a loopback address,
  and the frame. The pane follows the window's tab on show until one is
  picked (`W.follow`); hidden, its frame is set to about:blank so the
  framed page stops. An address the page asked for is shown once the
  window's state lists it (`takeWebPending`, trailing slashes ignored, 15 s).
  Typed addresses with no scheme get http:// for localhost, 127.x and [::1],
  else https://.
- **The CSP** gained `frame-src 'self' http: https:` (was `'self'`): every
  other directive is as before (default-src 'none', the script nonce,
  connect-src to 'self' and ws:// loopback, frame-ancestors 'none',
  base-uri and form-action 'none'). The frame is sandboxed without
  allow-top-navigation (a framed page cannot take this page away), with
  `referrerpolicy="no-referrer"` (the page's address holds the token, and
  the page's own Referrer-Policy is no-referrer too). The page itself
  cannot be framed back (X-Frame-Options DENY, frame-ancestors 'none'), so
  framing this server's own address shows nothing of the session.

#### Checks

`sessionweb:browser` (webAddress over 6 good and 23 refused addresses,
loopbackAddress, the report's cuts and active index, through the
protocol's encoding unchanged, browserViewJson on a hostile report; then
an in-process host with two windows: only window 5's tab in the page's
state, a change reaching it, http and https opened and four other
addresses refused before `Options::browse`, a read-only page refused with
a note and no `canBrowse`, a server with no pane saying so; the CSP's
directives). GUI: `session_browser` types javascript: into the page's
field (refused, nothing opened), then an address on this Mac, which opens
in the window's browser pane, and the page lists it under Browser and
frames it with its link and loopback line. The look (the strip's group,
the frame, the narrow layout) needs the owner's eyes.

### The page's panes, its own tabs, closing, and terminals that end (R7)

The owner's four bugs on 1.6.1's read-only page (2026-11-18): the browser
pane drawn in the editor's place rather than as a panel, no way to close
a tab opened from the tree, no way to close the browser, and a terminal
closed on the Mac staying on the page.

- **Panes as the window has them.** The window's `WindowTabs` json gains
  `panes` {browser, terminal, browserShare} (`Web::panesReportJson`;
  `MCSessionBrowser panes`, from `sessionBrowserPanes`: `browserVisible`
  with a pane, `terminalVisible` with a panel, `browserFraction`;
  Maximize Pane is not followed). `lookAtState` passes it on checked again
  (`panesViewJson`: booleans, the share held to 0.1..0.9). The page lays
  out `#top` (`#docsec`, then `#websec` at `--webshare` of the width; a
  column at 700 px and under) above `#termsec`. Each pane shows while the
  window shows it and has something in it (a host that sends no `panes`,
  a headless one: shown); the page's own choice (`P[name].mine`, the ×
  in the pane's row and the Browser and Terminal buttons in the header)
  wins until the window shows or hides that pane again. **Hiding is the
  page's own, read-only and editable alike** (the owner left the editable
  case to us): a page is another screen with its own room, a phone's
  especially, and hiding the Mac's pane from it would change the window
  under the person at the Mac; the page asks nothing of the window for
  it. An address an editable page opens shows the pane on the page.
- **Terminals that end leave at once** (bug d). The bug the owner met was
  Toggle Terminal: the panel hid but its shells ran, the window kept
  reporting them, and the page kept its pane; now `panes.terminal` hides
  it. Terminals that really go were already dropped through the window's
  `terms`; besides that, the view's `Session` now overrides `termExited`
  (the host tells every attached renderer when a shell is reaped) and
  looks at the state at once, and `lookAtState` lets go of every
  `TermView` and page `term` not in the state it sends, for a headless
  view (`window` 0) too, which kept dead views before.
- **The page's own tabs** (bug b). `readfile {path}` (any page) is
  answered `filetext` by `Web::localFileJson(folder, rel, showHidden)`:
  `confinedPath`, no dotfile name unless the tree shows them, opened
  `O_NONBLOCK` and `fstat`ed as a regular file of at most 8 MB, refused
  with a NUL in its first 8 KB, then made into a `DocView`'s snapshot (the
  same lines, spans, Markdown page and indent a `doc` has). It is read
  from the disk by the server, not through the host: the file need not be
  open anywhere, and the server runs where the folder is (in the app, or
  `host`/`attach --web` on that machine). The page keeps them in `L.tabs`,
  drawn after the window's tabs in italics with a ×; showing one sends
  `show {doc: 0}` and fills `D` with id -1 (not editable), and closing it
  goes back to the window's tab on show. A file the window has open is
  shown from its tab instead (live). Readers and pages with no `canOpen`
  (a headless host's) use this; viewer kinds get a note.
- **Closing the window's tabs** (editable pages). `close {doc}` is answered
  `closing {doc, ok, why}`; refused for a reader, a document not this
  window's, and a dirty one (the host's flag in the state: the Mac would
  ask on its own screen, so the page says to save or close it there);
  else `Options::close` (the Mac's `closeSessionDocument:`: the tab's
  `dirty` checked again, then `closeTabEverywhere:prompt:YES`, both
  groups, so the page's tab, which stands for the document, goes). The
  hello's `canOpen` and `canClose` say which a page has; a reader's
  `Options::open` is no longer set on the Mac.

#### Checks

`sessionweb:tree` (a reader's `open` refused and nothing opened, its
`readfile` of a C file and a Markdown file as lines with spans and the
page, eight refused reads: a folder, two ways out, a dotfile, a binary
file, a missing one, an absolute path; an editable page's opens reaching
`Options::open`; a headless page reading); `sessionweb:close-and-panes`
(the panes report and its check, through the protocol; an in-process
host: window 5's panes in the state, a hidden terminal panel reaching the
page, closing a clean tab, refusing a dirty one, another window's, an
unknown and a malformed id, a reader refused, `canClose`);
`sessionweb:terminal-ends` (a headless view with a minute's poll: a
terminal its renderer closes and one whose shell exits leave the page
within seconds, and the closed one shows nothing when asked for by id).
GUI: `session_browser` sees the browser pane beside the editor, the
page's × hide it there only, the window hiding and showing its pane
followed, an editable page's × close a window tab, Toggle Terminal hide
and show the page's terminal pane, and the closed terminal's pane go;
then a read-only page whose tree click opens a tab of its own (the
window's tabs unchanged, no × on them) that its × closes. The look of the
panes and the ×s needs the owner's eyes.

### Saving through the host (stage 7's first write)

Stage 7 is the workspace's I/O in the host. Its first write: an editable
page on a headless `mutible host` saves the document on show, and the
host, not an app, writes the file and keeps its unsaved state against the
disk. Before this the page said to save from a window, which a headless
host does not have.

- **The protocol** (additive, SessionProtocol.h): `DocSave {doc, req,
  window, flag 1: overwrite}` (renderer to host) and `DocSaveDone {doc,
  req, outcome, v, json}` (the answer: Done with the version written, or
  Refused with `saveDoneJson`'s `{path, ok, reason, why, note, encoding,
  created}`); `DocDirty {doc, flag 1: dirty, v}` to each renderer whose
  Hello had flag 8 (`Client::hearDirty`), whenever a document's dirty flag
  flips, whoever flipped it (an edit, an undo, a reset, a host save, an
  app's DocSaved). The host's Welcome now carries flag 1 ("this host
  saves", `Client::hostSaves`), and `Client::requestSave` sends nothing
  (returns 0) to a host without it. DocSave goes through the client's
  outbox, so it reaches the host after every edit the renderer sent before
  it; the answer is `saveAnswer(req)` after a dispatch.
- **The rules** are the core's `Shared::saveDocument` (SessionFiles.h),
  the Mac's save as `docs/notes/sessions.md` gives it: `FolderSearch::
  writeFileAtomically` (a link stays a link, hard links and other owners
  in place, fsync'd), the file's own encoding and mark (UTF-16, a UTF-8
  mark, Windows-1252, Utf8Raw round-trip byte for byte), the text's own
  line endings, and a Windows-1252 file whose text now holds a character
  it lacks written as UTF-8 with a note ("Saved x as UTF-8: Windows-1252
  cannot store “→”", the Mac's words). **The disk check**: unchanged when
  the file's stamp is the one the host wrote it with (`Model::Document`'s
  stamp, set by `markSaved(written)` after a host save); with no stamp
  (the host never wrote it: an app read it, or an app's DocSaved, which
  resets the stamp), the file is read (`readFileStable`, 512 MB at most)
  and decoded, and is unchanged when its text is the host's saved text,
  which also gives the encoding. Otherwise `changed` (or `gone`, when the
  file went and the document had text from it) is refused with a
  sentence, and only `overwrite` writes: in the encoding the host last
  wrote the file in when it has a stamp (as the Mac's Keep Mine writes
  the tab's), else the file's own as it is now. A path the document
  never had a file at (no stamp, saved text "") is made.
- **Who may save what.** A guest's save (the page's server) is held to the
  session's folder (`readRoot(window)`: a headless host's own): the
  file's folder by its real place, and the file's own real place when it
  is there, so a link out is refused (`outside`) and a link to nothing too
  (`notfile`). And while an app's window that saves by itself has the
  document open (a seat of a renderer whose Hello had flag 4 and not 16,
  `shownByAppSavingItself`: neither app's now, since the Mac's and
  GTK's tabs save through the host, stage 7's second and third writes;
  an app from before them), the guest's save is refused (`app`, "x is open
  in a mutible window: save it there"): two writers would each keep a
  stamp the other's write moves, and the app has its own questions. A
  renderer that is neither guest nor reader (an app) is not held to the
  folder. A reader's DocSave is refused
  by `refusedFromViewer`, as every change is.
- **After a save** the host's document takes the encoding written and the
  stamp (`markSaved`), so its next save needs no read; the backups' rule
  runs (`backupsChanged`: a saved document needs none) and `tellDirty`.
  The write is synchronous on the host's thread, as the host's backups
  are (an F_FULLFSYNC each); a larger file would want a worker, with
  stage 7's bigger reads.
- **The web server** (`Server::onSave`): with `Options::save` (the Mac)
  nothing changed, but the document must be the window's (`allowed`).
  Without it, `requestSave(doc, Options::window, overwrite)`, kept in
  `Session::saveAsks` and answered to the asking page in `takeOutcomes`
  as `saved {doc, ok, version, path, reason, why, note, encoding}`. The
  hello's `canSave` is `editable && (Options::save || hostSaves())`. The
  server's client hears DocDirty (`hearDirty`), which makes the loop look
  at the state at once (`Session::dirtyCame`), so every page's dot
  follows within a turn rather than the half-second poll.
- **The page**: a Save button in the doc bar (`#savebtn`, on an editable
  page with `canSave` for a document it edits; marked with a dot while
  the host counts it unsaved, `drawSave` from `drawTabs` and
  `drawSelection`), ⌘S (Ctrl+S elsewhere) in the editor as before and
  now anywhere on the page but the terminal and fields (a document
  keydown, so the browser's Save Page As never opens). The save waits
  for the page's edits to be confirmed (`afterSync`), as before, and
  sends `overwrite`. `saved`: ok shows "Saved x" (or the encoding note) as
  a toast; `changed` or `gone` asks with `confirm()` ("…\n\nSave
  anyway?") and saves again with overwrite; anything else is the toast of
  `why`.
- **The Mac** (since stage 7's second write, below): its page still
  saves through the window (`Options::save`, the disk questions on its
  screen), and its tabs' saves are now the host's writes. GTK's too
  since stage 7's third write (below), so a page may save a file a GTK
  window shows.

#### Checks

`host:save-rules` (tests/session_save_tests.inc, `saveDocument` over real
files): UTF-8 with CRLF kept and the written stamp the file's;
Windows-1252 written back in it, then a character it lacks written as
UTF-8 with the Mac's note; UTF-16 LE with its mark unedited byte for
byte, UTF-8's mark kept, a UTF-8 file with a stray byte kept edited and
not; changed on disk refused with the file as it was, then overwritten,
in the encoding the host last wrote (Windows-1252 over an agent's UTF-8);
deleted refused with nothing made, then made with overwrite; a new file
made; the host's stamp trusted, then a writer since refused; held to a
folder: a subfolder and a link inside written (still a link), five ways
out refused with the outside file unchanged, a link to nothing and a
folder refused; no path, a lone surrogate; the answer's JSON. `host:save`
(a host over the encoding: an editor, a guest and a reader that hear
DocDirty, an app): typing tells the hearers once, the guest's save
writes CRLF and the version and tells them clean, a second save by the
stamp, an agent's write refused with the sentence and then overwritten,
an app's window holding it refused with its sentence, the app's own
write and DocSaved clean and the host's next save comparing the file and
writing, a document outside the folder refused to the guest and written
by the editor, no file yet, a reader refused by the host with nothing
written, a host from before saving (no Welcome flag) never sent DocSave,
the messages through the encoding. `sessionweb:save` (a headless host
over its socket, the page a scripted WebSocket, the state polled once a
minute): `canSave`, the page's typing marking it dirty at once, `saved`
ok with Windows-1252 and CRLF on disk and the dot gone, an agent's write
refused as `changed` with nothing written and then `overwrite`, at least
five states (each flip sent at once), a read-only page's `canSave` false
and its save a note. Not run: the page's Save button, its dot and the
`confirm()` in a real browser (no GUI suite drives a headless host's
page saving; `session_web` loads a headless page but does not save), so
the look and the question need the owner's eyes.

### The Mac's tabs save through the host (stage 7's second write)

With editor.session-host on (or headless), a Mac tab's save is the host's
write, so the host is the file's one writer and a page may save a file a
Mac window shows. With the setting off nothing changes: no tab has a
document, and `writeText:toTab:interactive:` writes as before.

- **The protocol** (additive, SessionProtocol.h). The host's Welcome adds
  flag 2 ("saves for apps", `Client::hostSavesForApps`); the Mac saves
  through a host only with it. The app's Hello adds flag 16 (with 4,
  `Client::setSavesThroughHost`): its windows save through the host. An
  app's DocSave carries `json {encoding: encodingName}`, the encoding the
  tab writes (`SaveAsk::keepEncoding`: kept whatever the file holds, and
  with overwrite the file is not read at all, since the window asked its
  questions). DocSaveDone's json adds `encodingName` and `stamp`
  (`stampJson`: exact, the device and inode as decimal strings). After
  any host write, every other renderer that hears DocDirty gets it with
  flag 2, the version written and `{path, encodingName, stamp}`, whether
  or not the state flipped (`tellWritten`; the asker gets only the flip,
  having DocSaveDone); `Client::hearWrites` hears them. DocSaved gains
  flag 1 with `text16`: the file holds that text, not the host's (Keep
  Mine), `Document::markSavedAs`.
- **The rule for a guest's save** is now "refused while an app that saves
  by itself has it open" (`shownByAppSavingItself`: a seat of a renderer
  with flag 4 and not 16, an app from before stage 7); the Mac's windows
  no longer hold a page off, nor GTK's since its tabs save through the
  host (stage 7's third write, below).
- **The write** (`EditorController+Session.mm`, `writeTextThroughHost:`):
  everything before it is the window's as it was: Save As's name,
  `mayWriteTab:` (Keep Mine, Reload, Cancel; gone asks), Save All's
  questions first, format and organize on save and the formatter's
  consent, keep-sorted. Then an untitled buffer's path goes first
  (`pathChanged`, put back if the write fails), and
  `saveOnHostEncoding:bom:` closes the turn's step, sends DocSave
  (overwrite, the tab's encoding) behind every edit, and waits for the
  answer (`settle`, 10 s). Refused or unanswered: the alert "“x” could
  not be saved." with the host's sentence (the status bar for
  auto-save). Written: the tab takes the encoding written (a
  Windows-1252 file holding what it cannot store is UTF-8 now, and the
  host's note, the Mac's words, goes to the status bar), the stamp from
  the answer, and `tab:tookSaveOf:stamp:dirty:` (shared with the window's
  own write: savedText, gone, dirty, Keep Open for a preview tab, didSave,
  the LaTeX previews, the title). A lost host, or one without flag 2: the
  window's own write, as before.
- **A page's save** (or any write the host makes for another renderer):
  DocDirty flag 2 reaches `MCSessionDoc hostWrote:json:` (the clients'
  `hearWrites`, routed by client and id through `DocRegistry`), which
  takes the tab's text as the text written when the mirror is at the
  version written, and hands `MCSessionWrite` to the window next turn
  (`tab:writtenByHost:`): the file's stamp must still be the one written
  (else it is a change outside, for the disk checks), the encoding taken,
  the text written (or the file's, read, when the tab was not in step),
  and `tab:tookSaveOf:` with the host's stamp, so the next Cmd+S does
  not ask about a change made outside.
- **Dirty from the host** (`tab:dirtyFromHost:`, from `hostDirty:`): when
  the host's count flips while the mirror is the host's, the window's
  dot is the host's, as the page's is. The traps above say when it is
  not taken, where the window tells the host its saved text, and why a
  DocDirty heard behind the window's own DocSaved waits for the host to
  take it (the client's fence, 2026-11-21).
- **Hot exit, backups, auto-save.** Quitting writes backups, not files,
  so it is unchanged (a headless host keeps the documents as Keep Unsaved
  leaves them). A save leaves the tab clean, so `updateTitle`'s
  `scheduleBackups` drops its backup as before, and the host's own
  backups follow DocSave (`backupsChanged`). Auto-save writes through the
  host with no question (`writeTabForAutoSave:` checks the disk by hand
  first, as before), failures in the status bar; its timer may now wait
  for the host's answer, a round trip in one process.

#### Checks

`host:save-for-apps` (an app with flag 16 and a guest over the
encoding): the app's save of a UTF-16 file an agent rewrote as UTF-8,
with overwrite and its encoding, written UTF-16 with its mark, the answer's
`encodingName` and stamp the file's; the guest told of the write (flag
2, the version, the path, the stamp), the app only of the flip; the
guest's save while the app has the file open written in the encoding last
written, and the app told with the version it is at; a save with nothing
changed told to the others and not the asker; a GTK-like app (no flag 16)
holding it refusing the guest again, until it detaches; Windows-1252 with
an arrow written as UTF-8 with the Mac's note, unedited Windows-1252 kept
so though the host never read it, a deleted file made again; DocSaved
flag 1 counting the document unsaved against another text and clean
against its own; the stamp's JSON exact through the wire (a device and
inode past 2^53), a DocSave's encoding through the wire; a host with only
flag 1 sent no encoding and no `savedAs`. `host:dirty-fence` (queued
messages taken in the order CI met): a reload's edit and `saved()` never
tell "unsaved", the "saved" told once the host took the DocSaved, typing
told at once after, a `savedAs` that flips nothing telling nothing, two
saves out held until the last, another document's edit in flight
leaving this one in step (`unconfirmed(doc)`), no Ping from a renderer
that does not hear. `host:save` and the
`sessionweb:*` groups unchanged. GUI: `host_reattach`'s stage 7 part on a
headless host (its header): a page's guest over the socket saves a file
the window shows with typing in it, the window's tab and its strip dot clean and
in step with the file's stamp, the host counting it saved; the window
types and saves with no question and the guest hears the host's write
with the file's stamp; a UTF-16 file saved from the window byte for byte
with its mark; an agent's write then Keep Mine written over by the host.
CI's pass with the host (`MUTIBLE_SESSION_HOST=on`, loopback) runs
`save`, `backups`, `format` and the editing suites with every save going
through the host, which is what checks the encodings, links, hard links,
changed and deleted files, and auto-save through it. Not run here (no
GUI on this machine for the builder): every GUI check above; the dot's
look and timing on screen need the owner's eyes.

### GTK's tabs save through the host (stage 7's third write)

The Mac's second write on GTK (linux/HANDOFF.md item 132). GTK always has
a host (in process by default, headless with `MUTIBLE_HOST=socket` or
`editor.session-host = headless`), so every GTK save of a tab with a host
document is the host's write: the host is the file's one writer, and a
page may save a file a GTK window shows.

- **The link** (`linux/src/SessionLink.cpp`, `makeClient`): every client
  says flag 16 in its Hello (`setSavesThroughHost`, with 4), and hears
  DocDirty and the host's writes (`hearDirty`, `hearWrites`), handed to the
  document by its id (`Link::listen`, `DocNotices`; each document enrols
  when made and on `rehost`, and unenrols when it goes).
- **The write** (`Document::save`, `saveThroughHost`): everything before
  it is the window's as it was (keep-sorted on the tab on show, organize
  and format on save, the LaTeX inputs) and GTK's own two refusals stay
  the window's (a link to nothing, a file not writable), since the host,
  for an app, writes through both. Then, when `hostSavesFile()` (open on
  a host whose Welcome has flag 2, not lost, not detached), the turn's
  step closes (`closeOutside`), an untitled buffer the host held is given
  its path (`tellHostPath`, put back with `setPath` when the write
  fails), `requestSave` with overwrite and the tab's encoding
  (`FolderSearch::encodingName`) goes behind every edit, and `settle(10
  s)` waits: the client's own wait, which takes the host's messages and
  never turns the main loop, so nothing of the window's reenters. Refused
  or unanswered: `save` is false with the host's sentence, so Ctrl+S's
  dialog ("Could not save “x”") and auto-save's status line say it as
  they said GTK's own errors. A host lost meanwhile: the window writes it
  itself, as before stage 7. Written: the encoding from `encodingName`,
  the host's note (the words GTK's own save used) for the status bar, the
  text the file holds (the buffer's when the host wrote the version the
  buffer is at with nothing unconfirmed, else the file's, read), and
  `rememberDisk` with the answer's stamp; then `Editor::saveDocument`'s
  tail as before (`tookSave`: a preview tab kept, the LaTeX previews and
  the language server told, the strip and the title), and the backups'
  planner drops the clean tab's backup as after its own write.
- **A page's save** (`hostWrote`, then `takeHostWrite` at the top of the
  next turn, the latest heard): the text written when the buffer was the
  host's at that version, the path (renamed since: nothing), the file's
  stamp still the one written (else a change outside, for the disk
  checks), the encoding, the text (or the file's, read), `rememberDisk`
  with the host's stamp, and `DocumentHost::documentWrittenByHost`
  (`tookSave`). The file watch's check then finds the file's text the
  saved text: no change, no question, and the next Ctrl+S asks nothing.
- **Dirty from the host** (`hostDirty`, then `takeHostDirty`): heard
  only with nothing unconfirmed, taken only if `edits_` has not moved
  since, never for an untitled buffer (`hostPath_` not the path), a file
  never read or gone, or one loading or not read yet. GTK's own compare
  runs on every edit, so this only matters where the two disagree, which
  the window keeps from happening by telling the host wherever its saved
  text moves without a host write (`tellHostSaved`): its own write (a
  host without flag 2, or one lost), a clean tab following the disk and
  Reload (`applyDiskText`: DocSaved), a change on disk asked about
  (`checkExternalChange`: DocSaved flag 1 with the file's text), a held
  tab read (`attachHeld`: the same).
- **Auto-save** writes through the host with no question
  (`Persistence::autoSaveNow` checks the disk first, as before); quitting
  writes backups, not files, as before.

#### Checks

`host_reattach`'s stage 7 part, on a fresh headless host (its header):
a page's guest over the socket saves a file the window shows with typing
in it, the window's tab and its strip dot clean and in step with the
file's stamp, the host counting it saved; the window types and saves
(Ctrl+S) with no question and the guest hears the host's write with the
file's stamp; a UTF-16 file saved from the window byte for byte with its
mark; an agent's write, then Keep Mine and Ctrl+S, the window's text
written over it; a directory where the file was, which the host refuses
("is not a regular file on disk"), the save dialog showing that sentence
and the tab still unsaved; the host killed, then Ctrl+S written by the
window itself. Not checked: an untitled buffer's Save As refused (its
path put back), which needs the file chooser.
Since every GTK save of a tab goes through the host, in process by default,
the whole GTK run exercises it too (save, backups, format, latin1_files's
note, auto_save). `MUTIBLE_HOST=socket` for the backups suite fails as it
did before this (its SIGKILLed children leave their documents on the
headless host); CI runs no such pass.

### The host watches the disk (stage 7)

Before this, a headless host's page read its tree and Source Control again
only on ↻, on coming back to the page or on a reconnect, and a document on
a headless host never followed its file. Now the host watches the disk:
`src/DiskWatch.{h,cpp}` is the core's one platform interface for the
system's notices, and `SessionHost.h`'s "The disk" says what the host does
with them.

- **Who watches.** `SessionHost::watchDisk(true)`, before any renderer
  (the Welcome says it, flag 4): `mutible host` (`HostOptions::watchDisk`,
  set by `runHost`; the checks choose, default off) and the Mac's own
  in-process host (`SessionLink.mm`'s `Start`, for a window's page), and
  GTK's in-process host (`SessionLink.cpp`'s `startInProcess`, for the
  page View > Session Browser serves; checked in `session_browser`). A
  window with no page served starts no walk: roots come only from a
  renderer's watch or a headless host's folder. A GTK window on a
  headless host has the headless host's watching, as any renderer does.
- **What it watches** (`Host::watchRoots`, handed to the watcher whenever
  `watchGeneration` moves): the headless host's folder and every window
  folder a renderer named in a watch (`readRoot(window)`, so the Mac's
  page watches its window's folder), each with the folders open in some
  tree (`FsRead {"op": "watch", "paths", "hidden"}`, a renderer's list
  replacing its last, at most 4,096, each `cleanRelative`) and every held
  document's folder (so a file opened from build output follows too).
- **The filter** (`DiskWatch::Filter`, pure): not .git's insides but
  .git, .git/refs and .git/refs/heads (an index or HEAD written through
  its lock, a branch moved); not what the ignore files ignore
  (`Ignore::Rules`, entered folder by folder, each folder's files read
  once) nor a node_modules, unless open in a tree (then `OpenOnly`: its
  listing follows, Source Control does not, and what is below it only
  when open too).
- **The systems** (`DiskWatch::Watcher`): inotify watches one folder at a
  time, so the Linux watcher walks the filter's folders on a thread of its
  own (at most `kMaxFolders`, 16,384, as GTK's LspWatcher), adds a watch
  for each folder made (IN_CREATE with IN_ISDIR, reported `below`), drops
  those that go or move, reads the filter again when a .gitignore or
  .ignore changes, and turns IN_Q_OVERFLOW into each root `below`; it asks
  for IN_CLOSE_WRITE, not IN_MODIFY, so a large write is one event. When
  the open folders change it walks only the folders newly open and drops
  only those no longer taken. FSEvents watches a whole tree: one stream a
  root on a serial queue of the watcher's (`FSEventStreamSetDispatchQueue`,
  latency 0.05 s, NoDefer), folder events only, MustScanSubDirs and
  dropped events as `below`, and the host drops what the filter does not
  take. Both hand changes over through a pipe the host's poll(2) waits on
  (`Queued`: 65,536 waiting at most, then each root `below`). Elsewhere
  (g++ on the Mac, Traps) `make()` is null and nothing comes.
- **Bursts** (`DiskWatch::Coalescer`): a batch is due 0.15 s after its
  last change or 1 s after its first, whichever is first; each folder
  once, none under one changed `below`; past 4,096 folders, each root
  `below`. The host's loop folds the batch's wait into its poll timeout.
- **The trees** (`Host::diskChanged`): every renderer that hears the disk
  (Hello flag 32, `Client::hearDisk`) gets FsChanged {window, json: {root,
  listings, git}} with the "list" answer again of each folder it has open
  that changed (read once a batch per root and dotfile rule; at most 256
  a batch), so a folder that went comes as its error and the page closes
  it. The web server keeps each page's open folders (`Conn::watched`,
  from the page's `watch`, which the page sends with every open, close,
  ↻, `hello` and return to the page), tells the host their union
  (`updateWatch`, again when a page goes), and sends each listing as
  `tree` to the pages that have that folder open (`takeDisk`).
- **Source Control**: `git` is true when a counted change was in a folder
  not ignored; the server calls `gitChanged()`, whose read waits out its
  second as before. A folder below the repository's top level sees no
  .git events, as the Mac's window's stream does not.
- **Documents** (`lookAtDisk`, `SessionFiles.h`'s `diskAction` and
  `readDiskText`): a document with a path whose folder changed, and that
  no app's window has open, is looked at: its stamp first (the host's own
  write or read, or the stamp the last look saw, reads nothing), then the
  file (64 MB at most). The file still holds the saved text: its stamp
  taken (`Document::confirmSaved`), gone no longer. Changed and the
  document clean: followed, the one range that differs as the host's own
  step, "Reload from Disk" (by 0, sent to every seat as any edit is,
  undoable), counted saved with the stamp read. Changed under unsaved
  changes, or no longer text: marked changed on disk (`Doc::disk` 1),
  never written over; its save is refused "changed" until a person says to
  overwrite, as before. Deleted: gone (2), unsaved, its text kept; back
  with the saved text, in step; back with other text and nothing typed,
  followed. Renderers that hear the disk get DocDisk {doc, flag 0, 1 or 2}
  when that moves, and the state's documents say `"disk": "changed"` or
  `"gone"`. A host save, an app's DocSaved and a reset put it back to 0.
- **Reload** (DocReload {doc, req}, answered DocReloadDone {outcome, v,
  json {path, ok, reason, why}}; a guest may send it, and only to a host
  whose Welcome has flag 4, `Client::requestReload`): the file's text in
  place of the document's, the same step, undoable (the Mac's Reload by
  choice forgets the history; here a page's mistake is one Undo away).
  Refused for a document an app's window has open ("reload it there"),
  with no file, gone, or not text.
- **The page**: `#disknote` in the doc bar says "Changed on disk" or
  "Deleted on disk" (its title says what a save does), the tab is in
  italics, and an editable page on a host that reloads (`canReload` in the
  hello) shows Reload beside Save for a changed document, sent once the
  page's edits are confirmed (`afterSync`); `reloaded` says why when it
  was refused.
- **On the Mac's own host the windows keep their own watching**: the
  window's FSEvents stream still refreshes its tree, its git colors and
  the page's `gitChanged` (`sessionFolderChangedOnDisk`), and its clean
  tabs follow the disk themselves (`followCleanTabInBackground:`), telling
  the host with DocSaved; the Mac's client does not hear the disk (no
  Hello flag 32), and the host follows no document a window has open. The
  host's stream serves only the page's tree and Source Control. **What
  could move later**: the window's tree refresh (`TreeRefresh::plan`'s
  batches), its git colors' trigger, the page's `gitChanged` hook and a
  clean tab's following could all hear the host's notices instead (one
  stream for both, the filter shared), once the window is a renderer that
  hears the disk; GTK's tree and LspWatcher monitors likewise.

#### Checks

`make test`'s `diskwatch:*` (tests/session_disk_tests.inc): `paths`
(`under`, `relativeTo`, `cleanRelative` over seven bad paths); `coalesce`
(the quiet time and the most, a trailing slash, below folding what is
under it, the cap folding into each root); `filter` (a scratch folder with
.gitignore files at two levels: .git's insides, ignored folders, a
node_modules at two depths, a subfolder's own file, the same opened in a
tree, malformed open folders); `reload-rules` (`diskAction`'s table, and
`readDiskText` over UTF-16, a missing file, a folder, bytes); `host` (a
Host over the encoding with a guest that hears the disk, a reader, an
older page that does not, an editor: the watch's answer and
`watchRoots`, bad paths left out, a file made in an open folder listed to
the trees that have it and to no other, an ignored open folder listed
with no git, .git's insides and node_modules nothing, .git itself git
only, a `below` listing every open folder, a folder gone listed as its
error; a clean document following as "Reload from Disk", and no edit when
nothing changed; unsaved changes marked, DocDisk to those that hear, the
state's `disk`, a save refused; the guest's Reload, Undo taking it back;
deleted, Reload refused, back in step; gone and back with other text
followed; an app's window holding it, the host leaving it, Reload refused
with its sentence, followed once the app lets go; a document's ignored
folder watched but listed to no tree; a renderer going moving the
generation; a host that does not watch; the four kinds through the
encoding); `system` (the real watcher: a node_modules write counting for
nothing, a file's folder, a folder made after the watch began and a file
in it, node_modules once open, no roots); `headless` (`mutible host`'s
HostServer with watching, over its socket: a file made reaching the
renderer as its folder's listing with git, a document following its
file, marked under typing, Reload, deleted); `page` (a page of that host:
its tree following a file made with nobody asking, the page's watch list
replaced, a document changed under the page's typing marked in the state,
Reload with the file's text in the page and the mark gone). Not run here:
the page's look (the note, Reload, the italic tab) needs the owner's eyes,
and no GUI suite checks the Mac's own host watching for its page.

### Quick Open and Find in Folder in the page (stage 7's heavier reads)

Before this the page could only browse its tree. Now <kbd>⌘P</kbd> (Go to
File in the header) is Quick Open and <kbd>⇧⌘F</kbd> (the sidebar's
Search) is Find in Folder, on every page, a reader's too: both only read.
The host runs them on workers of its own (`src/SessionSearch.{h,cpp}`),
the first of stage 7's reads off its thread.

- **The protocol** (additive, no new kind): FsRead ops "files" (Quick
  Open's list), "search" (Find in Folder) and "cancel" (stops one; no
  answer of its own), offered by the host's Welcome flag 8
  (`Client::hostSearches`). A search is answered by several FsData for
  one req, rows in batches, the last with "done" and the counts; "files"
  by one. An older host answers "no read" to these ops (FsRead is not
  new, so nothing drops), but `Client::requestStream` sends nothing to a
  host without flag 8, and the page's hello says `canSearch` false, so
  the page shows neither.
- **The workers** (`ReadWorkers`, owned by `Host`, made at the first such
  read): a thread a read, at most `kMaxReadJobs` (8) on a host (one more
  is answered at once, "too many searches"), answers queued under a lock
  and a pipe written once per batch of them, which `SessionHost::loop`
  polls (`Host::readsFd`) and drains at its top (`Host::takeReads`, which
  sends FsData to renderers still connected). A renderer that goes has
  its reads cancelled (`disconnect`); `~Host` cancels every read and
  joins each thread. A guard thread per read (`Guard` in the .cpp)
  raises the walk's stop flag when the renderer cancels or the time is
  up, and sends a batch that has waited `kBatchMs` (100 ms) though no new
  row came; a batch goes at once past `kBatchRows` (500). The checks pump
  a threadless `Host` with `waitReads`, and slow a search down with
  `ReadWorkers::eachFile` (FolderSearch's `onFileRead`).
- **Files** ("files", `hidden`): `CommandPalette::listFiles`, Quick Open's
  own walk (Find in Folder's skips, the ignore files, breadth first, at
  most `kMaxListedFiles`, 20,000), with two new arguments the Mac leaves
  off: `dotfiles` false unless the tree shows them, and `confine`, which
  neither lists nor enters a symlink whose real place is outside the
  folder (the Mac's Quick Open follows one, as before). 15 s at most.
- **Search** ("search", query and the three toggles, `include`,
  `exclude`, `hidden`): `FolderSearch::search` with the Mac's options
  (`kMaxSearchRows` 20,000, `contextLines` 1, repeats dropped) and two
  new ones, `skipDotfiles` and `confine` (a link out is neither read nor
  entered: `insideRoot`, the real path under the root's), and
  `onRows`, called on the merging thread with each file's rows as they
  are taken (repeated context dropped between them), which is what lets
  the rows go before the search ends. Each row is `searchRowJson`: path,
  line, column (code points), the display text, `hl` the matches in that
  text in UTF-16 units (TextFind::findAllInLine over the display text, as
  the Mac's row draws them), before, after, count. The last answer says
  filesSearched, filesMatched, totalMatches, rowCount, truncated (the row
  cap), tooSlow (the regex fallback's 2 s on a line, as the app),
  timedOut (`kSearchSeconds`, 30 s, the host's own limit: it serves
  others), cancelled, error (a regex that does not compile), skipped.
- **The server** (`SessionWeb.cpp`): `files {seq, query, recent, fresh}`
  ranks the host's listing, kept on the session (`Session::files`, with
  UTF-16 copies), by `quickOpenJson` (`CommandPalette::rankFiles`, the
  app's palette matching, `recent` first among equals, 100 rows with
  `pos`, `kind`, `view`); with no listing, or `fresh` (the palette
  opening) a second after the last, it asks the host for one and answers
  the pages waiting when it comes. Ranking is on the server's thread:
  `rankFiles` now passes over a path that does not hold the query's
  letters in order before any alignment, so a typed name costs a few ms
  over 20,000 paths (`search:files` bounds it, and the worst case, a
  query every path holds). `search {seq, ...}` cancels that page's last
  search (`cancelSearch`) and starts the new one (`requestStream`); its
  answers go to the page as `found {seq, rows, done, ...}`
  (`takeStreams`, after each dispatch); a query too short to search
  answers `short` at once. A page that goes has its search cancelled; the
  session detaching drops them all (the host cancels the renderer's reads
  as it goes). `CommandPalette::symbolRows` moved to
  `CommandPaletteSymbols.cpp` so `mutible-cli` links `CommandPalette.cpp`
  without the language servers' names.
- **The page**: Quick Open is `#qo`, a field over the page with its list
  (the name, then the folder, matched letters bold), asking at each input
  (`QO.seq`, older answers dropped), the arrows, Return, a click, Escape
  and a click outside closing it; the pick goes through `openFile` with
  the row's `kind` and `view`, so a picture opens in the page's viewer
  and a text file as the tree's click (the window's tab on an editable
  page, a tab of the page's own on a reader's), kept. Find in Folder is
  the sidebar's third mode (`setSideMode("search")`, `#search`): the field
  with Aa, ab and .* inside, searched a quarter second after the last key
  or at once on Return or a toggle; `found` rows are appended as they
  come, a sticky file header with its count per file, each row its
  context lines muted and its hit line with `<mark>`s; the summary counts
  as they come and says why it stopped. A row's click is `openAt(path,
  line, col)`: `openFile(..., {kind: "text"})`, then, once that file is
  on show (`takeGoLine` from `onDoc`, `showLocal` and `takePending`, or
  at once when it already is), its line in code mode, the caret at the
  match's column, the line marked `.hit` and scrolled a third down. ↻
  searches again; a reconnect asks again for both. The document keydown
  takes <kbd>⌘P</kbd> and <kbd>⇧⌘F</kbd> (Control elsewhere, but not in the
  terminal off a Mac, where they are the shell's). `mcSessionView`
  gained `quickOpen()`, `search()`, `hitLine()` and `caretLine()`.
- **Not in this slice**: Replace (Replace in Folder stays the app's; the
  page has no replace field), files to include and exclude on the page
  (the protocol takes them), the window going to the line too (an
  editable page's click opens the window's tab as the tree's does; the
  line is the page's). GTK's in-process host is a `SessionHost` too, so
  its page has both, but no GTK check drives them there.

#### Checks

`search:files` (Quick Open's list over a scratch folder: an ignored log,
a build folder, node_modules, dotfiles with and without `hidden`, a link
inside followed once, a folder link and a file link out of the folder
left out; the Mac's own list still following the link out;
`quickOpenJson`'s ranking, positions, kinds, views, recent first and
`more`; 20,000 paths ranked within a bound for a typed name and for the
worst case); `search:rows` (the rows, the context with repeats dropped,
`hl` in UTF-16 past an é and an emoji, the column, the counts, nothing
outside or ignored, dotfiles with `hidden`, case, whole word, a regex and
its marks, a regex that does not compile, a query too short, include, an
unknown op); `search:batches` (300 rows from twelve slowed files in more
than one batch, in the walk's order); `search:caps` (20,050 matching
lines cut at 20,000, truncated; a slowed search stopped by its time
limit, timedOut and not cancelled, its rows kept); `search:cancel` (a
cancel mid-walk: one last answer, cancelled, fewer files searched);
`search:host` (a Host over the encoding: Welcome flag 8, a guest's list
and a reader's search through `requestStream` and `takeStream`, a
cancelled search dropped by the client and forgotten at its last
answer, a renderer that goes having its read stopped, eight at once and
the ninth refused, no folder for the window named, a client of a host
without flag 8 sending nothing, FsData through the encoding);
`sessionweb:search` (a headless host and a read-only page over the wire:
`canSearch`, the listing ranked, a query's one row, a search's rows with
context and marks, a new search replacing the last, a short query, a
cancel, nothing outside or ignored). GUI: `session_browser`, on the
editable page, <kbd>⌘P</kbd> lists the window's folder as the host listed
it, "clc" leaves calc.py with its letters marked, Return opens it in the
window and the page shows it; on the read-only page, <kbd>⇧⌘F</kbd> shows
Search, "return" lists two files grouped with their counts, the second's
row its context line and hit line with the match marked, and a click
opens it in a tab of the page's own at that line (the caret and the
mark on it), the window opening nothing. Not run here (no GUI on this
machine for the builder): the GUI checks above; the look of Quick Open
and the search results, real keys in Safari and Chrome, and a phone need
the owner's eyes.

### New File, Save As and Replace in Folder from the page (stage 7's page-side writes)

Before this a page could save a document under its own name only; an
untitled tab's save opened the window's save panel on the Mac's screen,
and Replace in Folder was the app's. Now an editable page makes files,
names them, and replaces across the folder. A reader sees none of it.

- **The protocol** (additive, gated by the host's Welcome flag 16,
  `Client::hostWritesForPages`; a client sends none of these to a host
  without it): DocOpen flag 2 from a guest makes an untitled document
  (`Client::openUntitled`: no path, no text, the guest's seat a view as its
  others); DocSave's json `{"saveAs": rel, "hidden"}` from a guest names
  the file anew (`Client::requestSaveAs`, answered as a save, DocSaveDone);
  FsRead's op "replace" (`Client::requestReplace`, sent behind the
  renderer's edits through the outbox, its one answer a stream's) replaces
  on the rows a search showed (SessionSearch.h has its shape). An older
  host would have taken the saveAs json for a plain save, which is why
  the flag gates it rather than the host ignoring what it does not know.
- **The path** (`SessionFiles.h`'s `newFilePath`, pure but for stat and
  realpath, both the host's and the server's): `rel` from the folder, its
  names as a read's (no absolute path, ".", "..", empty name, NUL, a name
  over 255), no dotfile unless `hidden`, the folder it goes in there
  already, a folder, and inside the session's by its real place (a page
  makes no folders), and what is at the path a regular file inside the
  folder by its real place (`exists`), else refused: a link out
  (`outside`), a link to nothing, a folder, a FIFO (`notfile`).
- **The host's Save As** (`Host::onSaveAs`, a guest only; a DocSave whose
  saveAs names the document's own file is a plain save): refused for a
  document an app's window has open ("use Save As there": the window
  names its own files), for a path another document has
  (`docAtPath`, by spelling or real place: never two documents of one
  path), and for a file there already unless flag 1 (`exists`, "x
  already exists: saving would replace it."). Then `saveDocument` with
  the new path, the folder as root, the document's own encoding kept and
  overwrite (the questions are asked), and on success the document's path
  is the new one (`watchGen_` moves, `realDir` cleared), counted saved
  with the stamp written, its disk state in step, every hearer told the
  write (`tellWritten` with the new path). The old file is left as it was.
- **New documents** (`Host::onOpen`, guest and flag 2): `Doc::fromPage`;
  `dropEmptyPageDocs` lets one go when no renderer has a seat on it and it
  is still empty and pathless (a view's close, a renderer's disconnect),
  so a page's New File it never typed into leaves nothing. With text it is
  an untitled buffer as any other: `busyReason` keeps the host for it and
  the host's backups keep it (`Backups::untitledPath`).
- **Replace** (`Host::onReplace`): refused for a renderer that only reads
  (FsRead itself passes `refusedFromViewer`, so the op checks), for no
  folder, for a query too short, and up front when the workers are full
  (so nothing is half done). On the host's thread, each file a document
  holds (`docAtPath`) and that is clean is checked and replaced by
  `replaceRows` on the document's text and goes in as one step of the
  host's ("Replace in Folder", `hostStep`, shared with Reload from Disk),
  every seat told, the document left unsaved (as the Mac's Replace in
  Folder edits a clean tab and leaves the saving to the person); one with
  unsaved changes is skipped (`unsaved`), as the Mac leaves a dirty tab.
  The other files go to a worker (`runReplace`): confined again, read
  with `readFileStable` (64 MB at most, `kMaxReplaceBytes`), decoded with
  `decodeFileText` (UTF-8, UTF-16 with its mark, Windows-1252, stray
  bytes), checked and replaced by `replaceRows`, refused when the
  encoding cannot store the result (`canEncode`: never written as UTF-8
  behind the person's back, unlike a save) or when the file's stamp moved
  while it was read, and written with `writeFileAtomically` in its own
  encoding and mark. The answer counts what was replaced, written and
  edited, and names each file left alone with its sentence.
- **Changed since the search** (`replaceRows`): every row's line must
  still read as the row showed it (`displayText`), and the text must hold
  as many matches as the rows counted (a match added on a line no row
  shows is a change too), else the file is left alone whole
  (`changed`). A row the page took out ("on" false) keeps every match on
  its line (`replaceInText`'s skip lines). The page cannot take out one
  match of several on a line: a row is a line, as Dismiss is in the
  app's Find in Folder (#210).
- **The server** (`SessionWeb.cpp`): the hello's `canNew` (an app's
  `Options::newFile`, or a headless view with no `save`, no window and a
  host that writes for pages), `canSaveAs` (an app's `Options::saveAs`, or
  no `save` and such a host; GTK's page has both (HANDOFF 139),
  `SessionBrowser::Host::newFile` and `saveAs`, see "The GTK app" below), `canReplace` (editable, such a host, and one that searches).
  `newfile` calls `Options::newFile` (the Mac: `openUntitledSessionTab`,
  the window's untitled tab, Untitled-1, -2, ... as a restored buffer is
  named, which the page then follows as the window's tab on show) or has
  the host make one (`openUntitled`, a `DocView` made for it at once) and
  tells the page `newfile {doc}` to show it. `saveas {doc, path,
  overwrite}`: for an app, `newFilePath` against `Options::folder`,
  another document of the state at that path, and `exists` are answered
  at once, then `Options::saveAs(doc, abs, ask)` after a settle, and the
  app answers `Server::savedAs(ask, ok, why)` from any thread (queued
  under `saveAsMu_`, taken at the loop's top); else `requestSaveAs`,
  answered in `takeOutcomes`. Both reach the page as `savedas {doc, ok,
  path, reason, why}`. `replace {seq, query, toggles, replacement, files}`
  is checked (rows as `replaceRowsFrom` takes them, at most
  `kMaxReplaceRows` in all) and sent; its answer comes as `replaced` with
  the page's seq (`takeReplaces`). A `DocView` whose state path changed
  (Save As) is colored again by its new name and sends every line as a
  version of no text change (`DocView::setPath`), so a page with typing in
  flight keeps it.
- **The Mac** (`EditorController+SessionBrowser.mm`, `MCSessionBrowser
  newFile` and `saveAs`): Save As from the page moves the tab to the new
  path (`currentPath`, which sends DocPath) and writes through the host
  with no question (`writeText:toTab:interactive:failure:`, the failure
  going back to the page rather than an alert); a failure puts the old
  path back. A tab already on that file is refused ("close it there
  first"). Then the language servers, the colors (by the new extension),
  the strip, the session and the title follow, as for a file moved. The
  answer goes through `answerSaveAs:`, which drops it for a server
  stopped meanwhile. Unlike the Mac's own Save As (a new tab on the new
  file, the old tab closed) the tab and its document stay, so every page
  keeps showing it.
- **The GTK app** (`linux/src/SessionBrowser.cpp`, `main.cpp`'s
  `newSessionFile` and `saveSessionDocumentAs`): the same two options,
  each hopped from the server's thread to the main loop (`later`), and
  `Server::savedAs` called there. New File is `Editor::addUntitled`, an
  untitled tab named by `Backups::untitledPath` with a new document on the
  host and no path, put on show. Save As is `Editor::saveDocumentAs`:
  `Document::setPath(path, false)` names the tab without telling the host,
  then the window's own `saveDocument` writes it, through the host when the
  window's host is in process (`saveThroughHost`, which gives the host the
  path first and puts it back if the write fails), and the document's path
  on the host follows (DocPath). A failure puts the old name back. A tab
  already on that file is refused as on the Mac.
- **The page**: New File in the header (`#newbtn`) and <kbd>⌘N</kbd>
  where the browser gives it to the page (most keep it); Save As… in the
  doc bar (`#saveasbtn`) and <kbd>⇧⌘S</kbd>; Save on a document the state
  lists with no path opens Save As instead. The dialog (`#sa`) starts on
  the document's path from the folder (an untitled tab's name, from the
  window's tab), the name without its extension selected; under the field
  the typed folder's entries that start as the typed name does, from the
  tree's own listings (`T.kids`, a folder the page has none of listed once
  as the dialog asks), arrows and Tab or a click to complete; Return or
  Save sends `saveas` once the page's edits are confirmed (`afterSync`);
  `exists` asks with `confirm()` ("…\n\nSave anyway?", #293's words) and
  sends again with overwrite; any other refusal is the dialog's note. Find
  in Folder on an editable page with `canReplace` has a replace field and
  Replace All under the query (`#rbox`); each row's hit line and each
  file's header have a box (`.rpick`), a row taken out dimmed; while the
  field holds text each match is struck through with its replacement after
  it (`ins`, the text as typed, or for a regex the browser's own replace of
  the match, JavaScript's engine as TextFind's). Replace All is enabled
  only for a search that ended whole (not cut short, timed out, too slow,
  cancelled, or an error) with a row left in; it asks with `confirm()`
  naming the matches and files and what replaces them, and sends once the
  page's edits are confirmed. Return in the replace field searches again
  (#210: never a write on Return). `replaced` is a toast of the counts and
  each file's sentence, then the search runs again. `mcSessionView.writes()`
  says what the GUI checks read.

#### Checks

`host:new-path` (`newFilePath` over a scratch folder: a name, a
subfolder, a file there, a link inside; fifteen refusals each for its
reason, a NUL, a long name, a dotfile with `hidden`, no folder);
`search:replace-rows` (all rows, one taken out, all taken out, three
changes since the search, a regex with a group, CRLF kept, rows from a
page checked and capped, `replaceHidesPath`); `host:save-as` (a Host over
the encoding with an editor, a guest that hears DocDirty and a reader: a
guest's Save As written into a subfolder, the path the state's, clean, the
old file as it was, the next save by the stamp; `exists` then overwrite;
`name`, `nofolder`, `dotfile`, a dotfile with `hidden`, its own file a
save; another document at the path `open`; an app holding it `app`; New
File's document, a plain save `nofile`, typing, Save As naming it; an
empty one dropped when the guest goes and one with text kept; a reader's
DocOpen flag 2 a view of nothing, its Save As refused; the two through the
encoding); `host:replace` (an app with a clean and a dirty document, a
guest, a reader: rows from a real search, a file changed after it, a row
taken out, a crafted dotfile row; the open document edited as one step
named Replace in Folder and its mirror with it, the file on disk as it
was; a closed file written but for the row out; UTF-16 written back with
its mark, Windows-1252 kept; dirty, changed and dotfile named; Undo on the
host; a replacement Windows-1252 cannot store left alone; a reader and a
short query refused); `sessionweb:writes` (a headless host's editable and
read-only pages over the wire: the three flags; New File's document shown,
typed into, saved as hello.txt, the state's path following; `exists`, then
overwrite; `../` refused; a search, then a replace with a row out written;
the read-only page with none of them and its replace refused);
`sessionweb:writes-app` (an in-process host and an app's page with
`Options::saveAs` and `newFile`: `exists` answered before the window hears,
the window handed the path and its refusal reaching the page, a second
and an unknown answer dropped, `../` never reaching the window; a page
without them having neither). GUI: `session_browser` on the editable page:
New File makes the window's untitled tab, which the page shows and types
into; <kbd>⇧⌘S</kbd> opens on its name, the folder's files complete
`pkg/`, a file there already asks and Cancel writes nothing, made.py is
written through the host and the window's tab is that file, the page's tab
named so; Find in Folder for "made" with a file the window has not open,
the previews and boxes, Return in the replace field searching again and
writing nothing, Replace All with a row out (asked first) editing the
window's tab as one step and writing the other file, Undo in the window
taking it back. Not run here (no GUI on this machine for the builder):
the GUI checks above; the dialog's and the boxes' look, real keys in
Safari and Chrome (which keep <kbd>⌘N</kbd>), and a phone need the
owner's eyes.

### The Mac over SSH (stage 8)

`mutible ssh://thinkpad/~/proj` opens a Mac window whose files,
terminals, saving (and, later, git, search and language servers) live on
the remote machine, which runs a headless mutible host; the Mac only
draws and drives. Since stage 7 a window's documents and terminals go
through its host, so this is mostly a transport.

#### The design

- **Starting the remote host.** The Mac runs the user's own ssh, so
  ~/.ssh/config (aliases, ProxyJump, ControlMaster), keys and the agent
  all apply: `ssh -T -o BatchMode=yes -o ConnectTimeout=20 -o
  ServerAliveInterval=15 -o ServerAliveCountMax=3 -e none [-p PORT] [-l
  USER] -- HOST 'mutible host --stdio <path>'` (`Shared::sshCommand`; the
  path single-quoted for the remote shell, which ssh hands the command
  to, and `~` expanded by the remote mutible, not the shell). No pty, and
  BatchMode, because nobody sees the pty ssh would ask on: a password, a
  key's passphrase or an unknown host key fails at once instead of
  hanging, and the window's alert says to run `ssh HOST` once in a
  terminal (and `ssh-add` for a passphrase), then open the address again
  (`Shared::explainSshFailure`, from ssh's exit status and its stderr).
  `$MUTIBLE_SSH` names another program (the GUI check's stand-in).
- **What the remote needs.** mutible installed (the PPA's `mutible`, whose
  binary hands `host` to the same `mutibleCliMain`; or a build; a Mac's
  launcher does the same) and on the PATH a non-interactive ssh command
  gets (~/.profile is not read for it). The handshake is the version
  check: the host's Welcome must offer flags 1, 2 (it saves for apps) and
  32 (it runs its own shell, TermSpec's hostShell, new here) and name its
  folder. ssh's 127 or "command not found" says mutible is not installed
  there; "unknown option --stdio" (or "unknown command host"), or a
  Welcome without those flags, says it is too old there.
- **What runs where.** The remote: the documents' text and undo (the
  host), every save (the host's write, stage 7), terminals (the remote
  user's login shell in the remote's environment), and, as stage 9 moves
  them into the host, git, language servers, formatters and Claude Code.
  The Mac: drawing, keys, its own settings and theme (colors, fonts, the
  terminal's palette), the undo menu's asking, and its backups of what it
  shows.
- **A dropped connection.** The window keeps every tab's text and stays
  editable; since the fourth slice ("A host that outlives the
  connection", below) the remote host outlives the drop and the window
  connects again by itself, "(reconnecting)" in its title, taking up its
  documents (text, unsaved state, undo) and terminals (scrollback, running
  programs) under their ids. When the tries give up, the title says
  "(disconnected)", the status bar says why and shows Reconnect. A host
  that ended meanwhile (a reboot there) is met as before: each document
  opened on the new host from the window's text, the file's text as the
  host's saved text, so unsaved text is never lost (undo starts again),
  and each terminal a new shell. A save while disconnected says to
  reconnect; the window never writes the Mac's file at that path.
- **Left out of this stage.** Port forwarding for the browser pane (a
  dev server on the remote's localhost), dragging a file from Finder to
  the remote, the Mac's Quick Look (and its image, PDF and media viewers)
  on remote files (since the seventh slice, "Viewers over SSH", they show
  copies read through the host; Space's Quick Look panel in the tree
  still passes over a host's rows).

#### As built (2026-11-21)

- **`mutible host --stdio PATH`** (`HostServer::startStdio`, `runHostStdio`
  in tools/mutible-cli.cpp): at first the headless host serving one
  renderer on its stdin and stdout, no socket and no lock (another host of
  the folder may run beside it), ending as soon as its input closes
  (`run()` returns true when the one connection goes). Since the fourth
  slice it relays to the folder's lasting host instead, and serves the
  window itself this way only when no lasting host can be had. PATH is a folder, or a file whose
  folder it serves; the Welcome then names the file (`json {"file"}`,
  `Client::welcomeJson`), so the window shows it. The CLI moves fd 1 off
  the protocol's pipe (stdout becomes stderr, stdin /dev/null) before any
  thread starts, so nothing a library or child prints can corrupt the
  stream; the protocol goes on the dups. It passes its own environment as
  the shells' (`HostOptions::shellEnv`). No backups of its own: the one
  renderer is the window, which keeps them. It watches the disk (since the
  second slice, below). PATH may also name a file not there yet in a folder
  that is (`Shared::stdioTarget`): the Welcome says `"new": true`.
- **The host's own shell** (TermSpec's `hostShell`, Welcome flag 32): the
  host runs its login shell (`SHELL` in its environment, else the
  password database, else /bin/sh) as a login shell, in its environment
  with the renderer's few variables laid over it (`ownShellSpec`,
  HostPty.h). The Mac's remote terminals send only TERM, COLORTERM and
  TERM_PROGRAM, and no ZDOTDIR: the Mac's integration is a file of the
  Mac's. TerminalView's `_remote` also keeps local pid lookups away
  (`proc_name`, background jobs, the Claude check, the exec-into-another-
  shell watch, and `shellPid` for the Processes panel), since a remote pid
  names some other process here.
- **The remote's own integration** (2026-11-21; TermSpec's `integration`,
  Welcome flag 128, `src/HostIntegration.{h,cpp}`): the remote's mutible
  has the same scripts where it is installed, so its host sets them up
  itself. `mutible host` finds them by the Linux port's rule
  (`shippedFile`: the program's path with its links resolved, then the
  file beside it, `../Resources/` in the Mac's bundle, or
  `../share/mutible/` from the Linux package) and passes them as
  `HostOptions::zshIntegration` and `bashIntegration`; a host with either
  says flag 128. To such a host the Mac's remote terminal sends its nonce
  and `integration: ["zsh", "bash"]`; an older host gets neither and the
  shell runs unmarked as before. The host, after `ownShellSpec`, lays the
  integration over the login shell when its name is one the renderer
  asked for and the host has that script (`integrateShell`, pure): zsh
  keeps `-zsh` with ZDOTDIR at the host's folder (the script's copy and
  `zshenvStub(true)`), the user's ZDOTDIR handed back through
  MUTIBLE_USER_ZDOTDIR, and MUTIBLE_NONCE; bash becomes `bash --rcfile
  <copy>` with MUTIBLE_BASH_LOGIN=1, which makes the bash script read
  /etc/profile and the first of ~/.bash_profile, ~/.bash_login and
  ~/.profile in place of ~/.bashrc (a login bash never reads --rcfile);
  only a bash 4.4 or later (the marks need PS0), asked once per program
  (`bashVersion`, `bash -c`, 3 s at most), since an older one, the Mac's
  /bin/bash 3.2, would load the script and never mark while the renderer
  waited for marks. Any other shell runs as before. The copies are made once, at the first
  terminal that wants one, in `Mutible-host-<pid>-<start>` (0700, owner
  checked) under TMPDIR or /tmp, made again if the system cleared them,
  removed with the host, and those of hosts gone are removed by the next.
  TermOpened's `name` says which shell got it ("" none); the client calls
  `termIntegrated` before `termOpened`, and the Mac's `hostIntegrated:`
  then believes the marks (`_integrated`) and keeps the nonce in
  `HostNonces` under the remote link's key and the terminal's id (#337's
  key), and a bash in `HostBashShells` by the same key, so a window
  taking the terminal up after a drop still believes them and types to
  it as to a bash. **A remote bash on the Mac** (`_bashShell`): its
  marks have no 133;B, so `canTypeNow` takes its existing path (0.3 s
  after the prompt mark, the tty raw); `typeLine:` sends the same push
  key (the bash script binds ESC [9999~ to a stack), and the line comes
  back with the script's pop (`ShellIntegration::kBashPopKey`, ESC
  [9998~) once a later prompt is there and readline reads
  (`giveLineBack`, from `flushPendingInput` and its 0.1 s retry, as the
  GTK port's `giveLineBack`); since those bytes are zsh's line-start key,
  Cmd+Left, Cmd+Right, Cmd+Delete and Cmd+K send readline's own keys
  (Ctrl+A, Ctrl+E, Ctrl+U; the screen cleared to the cursor's line) to a
  bash. TermOpened comes before any output, so no mark is missed. The
  nonce stays the renderer's: the host's own TermShell reads the same
  marks with it.
- **The transport** (`HostLink::spawn`, SessionServer.h): a command
  started with `posix_spawn` in a session of its own (no other descriptor
  of the app's, signals at their defaults), spoken to over its stdin and
  stdout, its stderr kept (8 KB) and its exit status reaped by the reader
  before the client hears the host is gone. Writes never raise SIGPIPE
  (F_SETNOSIGPIPE on the Mac). `close()` closes the command's input (the
  remote host ends, then ssh), then hangs up and kills its group if it
  stays.
- **The address** (`Shared::parseSshUrl`): ssh://[user@]host[:port][/path],
  `/~` and `/~/x` the remote home's, no path the home, %XX decoded; a host
  or user starting with '-' (an option to ssh), a host with what no host
  name holds, a bad port or a line break in the path is refused. The
  launcher sends `ssh://` arguments as a request file of mode "ssh" (as
  "web"); `application:openURLs:` takes those and ssh:// URLs and calls
  `openRemoteAddress:` (main.mm), which first asks the open windows'
  hosts whether one holds the address ("Addresses an open window holds",
  below).
- **The Mac's link** (`MCSession::forRemote` at first, `connectRemote`
  since the fifth slice, Link::Kind::Remote): one per machine and path as
  addressed, its client attached through the same `attachClient` as a
  folder's socket link; at first waiting at most 30 s for the Welcome on
  the main thread, since the fifth slice not waiting ("Connecting off the
  main thread", below). `key()` (the machine's ssh:// and the
  folder) is what Reconnect moves windows by, so a remote folder spelled
  as a local one is never confused with it.
- **The window** is an ordinary EditorController on the remote folder's
  path, put on the link before `showWindow` (`useRemoteSessionLink:`, an
  MCSessionWindow `initWithLink:folder:`), so the stage 6 window code is
  shared, not forked. Every tab of it has a document on the remote host
  whatever editor.session-host says (MCTabOwner's `tabNeedsSession:`).
  Its files are read through the host (`Link::readText`: FsRead "read" in
  4 MB pieces, 64 MB at most, decoded as `MCReadDiskText` decodes; since
  "Opening a file over SSH: one round trip", below, `Client::readFile`) in
  `loadActiveTab`, and saved by it (stage 7's `writeTextThroughHost:`).
  Nothing of its folder is looked for on the Mac: no stamps
  (`recordStamp:ofTab:` keeps none, so `checkExternalChange` and the
  questions before a save pass it by), no FSEvents stream, no restored
  session, no local language server, no viewer that reads the disk (since
  the seventh slice they read copies the host's reads made), the
  auto-save loop's disk check skipped, the large-file question skipped,
  and the window's own write refused (`writeText:toTab:`). Its title is "file — host:path — mutible"
  (WindowTitle's `remote`, with " (reconnecting)" while it tries again and
  " (disconnected)" once it gave up). Closing it closes its terminals and
  documents on the remote host (`closeOnRemoteHost`, since the fourth
  slice; before, it detached and the host ended with the connection) and
  lets the link go (`Link::detach`), which ends the relay there.

#### Checks

- `make test`: `hostserver:stdio` (a host on two pipes: its Welcome's
  flags, folder and file; a document typed into and saved by the host; a
  hostShell terminal with the host's environment under the renderer's and
  the host as its parent; the input closing ends the host and its shell),
  `hostserver:integration-shell` (`integrateShell` for zsh and bash, and
  each case that leaves the spec alone), `hostserver:integration-files`
  (`shippedFile`'s three places and a link, the host's copies, their
  folder's mode, a gone host's folder removed, copies made again, the
  folder gone with the host), `hostserver:integration` (a host on two
  pipes with `resources/`'s zsh script: flag 128, TermOpened naming zsh,
  the user's ZDOTDIR and .zshrc read, the nonce out of the environment, a
  command busy and then status 1 by the renderer's own stream; bash's
  alone asked for, or nothing, sets nothing up),
  `hostserver:integration-bash` (a real login bash 4.4 or later:
  TermOpened naming bash, ~/.bash_profile read and not ~/.bashrc, the
  nonce and MUTIBLE_BASH_LOGIN gone, busy then status 1, a half-typed line
  pushed, a command run, the line popped back and run; the Mac's
  /bin/bash 3.2 gets none), `bash:integration`'s
  login branch (Linux CI, bash 4.4 or later),
  `hostserver:spawn` (a command's pipes as a link, its exit status and
  stderr; one that outlives its input hung up by close; a program not
  there), `hostserver:ssh-url`, `hostserver:ssh-command` (the argv, the
  quoting, each failure's sentence), `hostserver:own-shell`,
  `hostserver:command-line` (`--stdio`), `window-title:remote`.
- `make guitest SUITES=remote_ssh` (RemoteSshSuite.mm, its header): the
  real path through `application:openURLs:` with a stand-in for ssh that
  runs this checkout's mutible-cli as `mutible`: the window, its title,
  ssh's arguments, the file's tab, a save written by the host, a terminal
  whose parent is the host and whose environment is the stand-in's, the
  connection killed (disconnected, the text kept and typed into),
  Reconnect (a new host with everything typed, saved there, a new shell),
  and the host ending with the window. Not run here (the builder had no
  screen to use): CI runs it.
- `remote_ssh`'s remote integration (2026-11-21; the stand-in exports
  SHELL=/bin/zsh, and the lasting host finds build/'s copy of the zsh
  script beside mutible-cli): the window's client sees flag 128; the
  remote terminal reaches a marked prompt (`integrated`), its nonce the
  view's and kept under the remote link's key; `$ZDOTDIR` is the
  harness's, MUTIBLE_NONCE out of the environment; `sleep 5` is busy
  with its command named, `false` typed meanwhile waits for the prompt,
  then sleep ends with 0 and false with 1; a local terminal on the
  app's own host (the setting turned on for it) has a nonce of its own
  under its own key (the in-process link's key is "": it has no folder;
  #350's first CI run failed on a check that wanted it non-empty), neither found under the other's key with the
  other's id; after the drop and reconnect the marks are still believed
  and `sleep 600` counts as busy. Then a window on another folder whose
  lasting host starts with a bash login shell (the stand-in's shell file
  names Homebrew's bash 4.4 or later, skipped without one; build/ has the
  bash script's copy): `integratedBash`, its nonce under its key,
  MUTIBLE_NONCE and MUTIBLE_BASH_LOGIN gone, `sleep 5` busy, `false`
  queued then status 1, a half-typed line set aside while
  `runCommand:` runs a command and back at the next prompt, Return
  running it, `sh run.sh` run with status 0, and its host ending with the
  window. Not run here: CI runs it.

#### The window's tree, Quick Open and Find in Folder over SSH (2026-11-21, second slice)

The owner on 1.6.15: `mutible ssh://thinkpad/~/minicode` opened a window
whose tree was empty, since the first slice switched off everything that
read the Mac's disk. Now the tree, Quick Open and Find in Folder are the
remote folder's, all through the host's reads, and nothing of them looks
at the Mac's disk at that path.

- **The tree's source** (`MCTreeSource` in FileTree.h): a `FileItem` has a
  `source`, nil for this Mac's disk (`MCTreeList` as before), which its
  children take from it (`adoptListing:`); `loadChildren` and `refresh`
  ask it. A remote window's root has an `MCRemoteWorkspace`
  (RemoteWorkspace.{h,mm}), whose `treeListFolder:hidden:` is FsRead
  "list" waited for on the main thread (20 s at most), as the Mac's own
  tree lists a folder synchronously as it opens; nil (no answer, the
  connection lost) keeps what the tree has, and a listing's error (a
  folder gone) lists it empty. MCTreeEntry and FileItem gained `ignored`
  and `outside` (only a host sets them): an ignored row is drawn in
  `tree.git-ignored`'s color with the tip "Ignored", as the page's tree,
  since no git runs for the window yet; a link out of the folder is dimmed
  and never listed into. Sizes and dates are not in the host's listing, so
  those columns are empty for its rows and no folder totals are counted.
  The tree's view code is the same for both: only where the listings come
  from differs. The window is made with `initWithRootPath:listTree:NO`
  (main.mm), so its folder is never listed from the Mac's disk, and
  `startRemoteWorkspace` (from `useRemoteSessionLink:`) lists the root
  through the host. No Worktrees node (`withWorktreesNode:` reads the Mac's
  disk); `revealPath:` and `treeOpenFoldersTo:` ask the host
  (`treeHasFileAt:`, a refresh of the folder on the way) rather than
  `fileExistsAtPath:`.
- **Following the remote disk**: `mutible host --stdio` now watches
  (`HostOptions::watchDisk`, Welcome flag 4), and a remote link's client
  hears the disk (Hello flag 32, `Link::addDiskListener`, set in
  `attachClient` for Kind::Remote only). The workspace tells the host which
  folders to watch (`watchFolders:hidden:`, FsRead "watch" for window 0,
  the headless host's own folder): every folder the tree has listed
  (`loadedTreeFolders`), with Show Hidden Files' rule, sent once per main
  queue turn after an expand, a reload, a listing taken in or a reveal
  (`remoteTreeFoldersChanged`), only when it differs from the last sent,
  and again on a new link. FsChanged's listings come back as MCTreeEntry
  arrays and go through `applyTreeListings:stats:reshowRoot:`, the
  FSEvents path's own, so the open folders, the selection and the scroll
  stay. The disk listener runs inside the link's dispatch, which may be
  inside a read's wait, so the workspace takes it on the next turn.
- **Quick Open** (`MCPaletteContext listFiles`, set by
  `addRemoteFilesToPaletteContext:`, one line in main.mm's
  `showPaletteWithText:`): the palette calls it instead of walking the
  disk; the workspace asks FsRead "files" with `hidden` true (the Mac's
  Quick Open lists dotfiles) through `Link::stream`, and the palette ranks
  the list as before.
- **Find in Folder** (`SearchPanel hostSearch` and `cancelHostSearch`, set
  by `searchOnHost:` in `makeSearchPanel`): `runSearch:` sends FsRead
  "search" with the query, the three toggles, files to include and
  exclude, and `hidden` true, and shows each batch of rows as it comes
  (`Searching… N in M files`), then the last answer's counts through
  `showFound:...`, the local search's own status line (a time limit on the
  host says so). A row's path is the folder joined to the host's relative
  path, so clicking opens it as any result, read through the host.
  **Replace in Folder is refused** (`readyToReplace` says "Replace in
  Folder does not work in a window over SSH yet…", Replace All disabled
  with that tooltip, the context menu's replace items disabled): the
  Mac's Replace edits open tabs through their buffers and writes the rest
  itself, and the host's replace (#307) answers a page's rows with its
  own rules (a page's documents edited on the host); joining the two
  cleanly is its own change. The TODO list is refused too (it scans the
  disk).
- **`Link::stream`** (SessionLink.h): a heavier read's answers handed to a
  handler after each dispatch (`pumpStreams`), done once the last came or
  the host is gone; `cancelStream` sends FsRead "cancel".
- **New files**: `mutible host --stdio` takes a file not there yet in a
  folder that is (`Shared::stdioTarget`, also checked for a link in the
  path and for what it refuses), its Welcome `{"file", "new": true}`
  (`Link::askedFileNew`). The window marks the path new
  (`showRemoteFile:isNew:`, from `openRemoteAddress:`, so a window already
  open on the folder learns it too, as does one whose host located the
  address in its folder, "new" in its answer; a fresh window from
  `startRemoteWorkspace`), and `loadActiveTab` opens a new path whose read
  fails as an empty tab, `untitled` (unsaved, not "(deleted)", no
  auto-save), clean until typed in; Cmd+S goes through
  `writeTextThroughHost:`, which gives the host the path (DocPath) and the
  host's save makes the file (`SaveDone::created`). **New File** in a
  remote window's tree does the same (`openNewRemoteFile:`: a name the
  folder's listing has already is refused, as on the Mac). The Mac's own
  launcher still refuses `mutible new.txt` for a file that is not there.
- **Refused in a remote window, with a status note** (`refuseOverSsh:`,
  "X does not work in a window over SSH yet: the files are on host:path.
  The terminal runs there."): New Folder, Rename, Move to Trash (the
  tree's and the tab menu's, through `renamePath:` and `trashPath:`),
  Reveal in Finder, a drop into the tree (`validateDrop:` refuses at once;
  `acceptDrop:` says why), and the TODO list. No row drags out
  (`pasteboardWriterForItem:` gives nothing: a remote path is no file URL
  of the Mac's), and Quick Look (Space) passes over a host's rows. The
  host has no operation for any of these yet; each would be an FsRead-like
  write op of its own, and the terminal does them meanwhile.

#### Checks (second slice)

- `make test`: `hostserver:stdio-target` (a folder, a trailing slash, a
  file, a new file, one through a link, a missing folder with its
  sentence, `missing/..`, a file as a folder, an empty path);
  `diskwatch:stdio` (`--stdio` with watching over two pipes: Welcome
  flags 4 and 8, the file named new, the watch answered for two folders,
  a listing through the host, a file made on disk reaching the renderer
  as its folder's listing, an untitled document given its path and saved
  by the host, which makes the file).
- `make guitest SUITES=remote_ssh` (the stand-in's folder now holds src/,
  a .gitignore and an ignored log): the tree's top level from the host
  (folders first, the log marked ignored, its rows' source the
  workspace) and no `MCTreeList` of the folder at any point; src opened
  through the host; two files made on disk coming into the tree (the
  workspace's notices counted); Return on a row opening its file through
  the host; New Folder's note; Cmd+P through the menu key listing the
  host's files without the ignored log and opening src/util.c; Find in
  Folder's "2 matches in 2 files" (the log left out) from the host, a
  row opening src/main.c, Replace All refused with its sentence and the
  file untouched; `ssh://standin/<folder>/src/fresh.txt` with an empty
  untitled tab, typed into and made by Cmd+S (since the next section, a
  tab of the open window; at first a window of its own on src); and,
  after Reconnect, a file made on disk coming into the tree from the new
  host. Not run here (the builder had no screen to use): CI runs it. The
  look of the dimmed rows and the search's progress line need the owner's
  eyes, as does a real ssh to the ThinkPad.

#### Addresses an open window holds (2026-11-21, third slice)

Before this, `mutible ssh://host/proj/src/a.txt` opened a second window
serving src (the file's folder: the address starts a host of its own)
even with a window on `ssh://host/proj` open. Now an ssh:// address goes
as a local path does (docs/notes/opening.md): a file that an open
window's folder holds opens in that window, and the address of a window's
own folder brings it to front.

- **Who decides** (`openRemoteAddress:`, main.mm): before `forRemote`,
  each open remote window not disconnected is asked
  (`remotePathOfAddress:isRoot:isDir:isNew:`, EditorController+Remote.mm):
  the address's machine and account must be the window's link's
  (`Shared::sshMachineKey`, as `forRemote`'s registry compares them: user,
  host and port as written, so `pi` and `eric@pi` are two), and then the
  window's host says where the path is (`Link::locate`, FsRead "locate",
  5 s at most on the main thread). A file inside goes to the window with
  the innermost folder (its rootPath longest), through
  `showRemoteFile:isNew:`, so it is read through that window's host and a
  missing file in an existing folder opens as #322's new untitled tab; the
  folder itself brings its window to front. A folder below a window's
  folder opens a window of its own, as a local folder does. Anything else
  (no window holds it, another machine, a host that did not answer or is
  too old for the read) falls to `forRemote` as before: a new window on the
  address's folder, or the window on that very link.
- **The remote's paths, never the Mac's** (`Shared::locateInFolder`,
  SessionFiles.h): the host resolves the asked path as `mutible host
  --stdio` would (`~` as its own HOME, else the password database's;
  "." and ".." by name, as the CLI's `absolutePath`; then the folder's
  real place, symlinks followed, and a file's name kept, as
  `stdioTarget`), and compares real places with its folder's. It answers
  only `inside` and, when inside, `rel` from the folder, `dir` and `new`:
  nothing of a path outside, so the read stays confined like every other.
  A file there that is a link out of the folder is not inside (the tree
  never opens one), and keeps a window of its own. The Mac spells the
  path under the link's folder (the Welcome's, resolved), as the window's
  rows and tabs are spelled, so a link to the folder or a `..` in the
  address lands on the tab already open.
- **Checks.** `make test`: `hostserver:locate` (a file by `~`, by its
  absolute path, through a link to the folder and with `..`; the folder by
  `~` and through the link with a trailing slash; a folder below; a new
  file; outside: another folder, the home itself, a missing folder, a link
  out of the folder, `/`, an empty path, a file as a folder; and through
  `readWorkspace` with the host's own HOME). `make guitest
  SUITES=remote_ssh`: src/util.c's address opening in the open window
  (its tab closed first) with no new window and no ssh run (the
  stand-in's pid unchanged), main.c's through a link to the folder and by
  `..` landing on the tab spelled under the folder, the folder's address
  and the link's with a trailing slash bringing the window to front, the
  new file's tab in the open window made by Cmd+S through its host, and
  `ssh://other/...` (another machine; the stand-in serves the same disk)
  and a file in a scratch folder outside each opening a window of their
  own, closed with their hosts. Not run here: CI runs it.

#### The GTK port over SSH (2026-11-21, first slice)

`mutible ssh://host/path` (and `mbl`) opens a GTK window on a folder of
another machine, by the same core as the Mac's (`HostLink::spawn`,
`sshCommand`, `explainSshFailure`, the Welcome's flags 1, 2 and 32). The
GTK binary hands an `ssh://` argument to `handleCommandLine` (main.cpp),
which `openRemoteAddress`es it; no other argument is read as a path.

- **The link** (`linux/src/SessionLink.{h,cpp}`): `Kind::Remote`, made by
  `SessionLink::connectRemote(address, done)`. The spawn is cheap, so it
  runs on the main loop; the Welcome is waited for by a 20 ms poll on the
  main loop (the client's wake dispatches the host's messages there), 30 s
  at most, so nothing blocks on ssh's connection and no GTask is needed.
  `done` is always called from the main loop, never inside the call. A
  failure (ssh's status and last words, through `explainSshFailure`; a
  Welcome without flags 1, 2 and 32 or no folder: "too old") closes the
  link first, so ssh's end is reaped, and gives a null link and the words.
  `key()` (the machine's ssh:// and the folder) is what Reconnect moves
  windows by. One link per machine and path as addressed; a live one is
  given again. `readText` is the Mac's (FsRead "read" in 4 MB pieces, 64
  MB at most, decoded as a local file is).
- **The window** is `newWindow(folder, file, nullptr, link)`: an ordinary
  window put on the link, its title `file — host:path — mutible`
  (`WindowTitle::Input::remote`, " (disconnected)" while lost, this
  machine's home not used). `Editor::loadInto` reads a remote window's
  files through the link (no stat, no sniff, no viewers: images, PDFs,
  media, databases are not offered), the large-file question is skipped,
  and a file the Welcome says is new (`"new": true`) opens as an empty
  untitled tab at its path, which Ctrl+S makes through the host. In a
  `Document` (`remote()`) nothing of this machine's disk at the path is
  looked at: no stamp (`rememberDisk`), no file monitor, no external-change
  check, no reload from disk, and `save` is the host's write alone, never
  the local write that a lost host falls back to for a local folder: with
  the connection gone it says "It is on host:path, and the connection
  there is lost. Reconnect (in the status bar) to save it there; your text
  is kept here." `Persistence::setRemote` turns off the window's session,
  backups and auto-save (a folder of this machine at the same path is
  another folder); remote windows are left out of the windows brought
  back at the next launch and of the recent folders; no language server
  (no observer) and no change bars (`GitGutter`); Open Folder in a remote
  window opens its folder in a window of its own. Closing a remote window
  detaches and then `Link::detach()`es, which ends the remote host.
- **Terminals** (`Terminal::spawnShell`): on a remote link the TermSpec has
  `hostShell = true`, `TERM`, `COLORTERM` and `TERM_PROGRAM` only
  (bash's `--rcfile` and zsh's `ZDOTDIR` are this machine's files);
  `shellDirectory` never reads `/proc/<pid>/cwd` for a pid that is the
  other machine's. **The remote's own integration** (2026-11-22): when
  `Client::hostIntegrates()` (Welcome flag 128) the TermSpec also carries a
  fresh nonce (`remoteNonce_`) and `integration = {"zsh", "bash"}`; the
  view believes the marks only once `termIntegrated`'s shell name arrives
  (before `termOpened`; `HostListener::termIntegrated` sets `nonce_` and
  `bashShell_`), so `shellState()`, the busy question, the held line and
  Run File treat it as a local integrated shell (the host reads the marks;
  `applyShell` is unchanged). An older host, a shell that is neither zsh
  nor bash, or bash before 4.4 gets no name: `nonce_` stays empty and the
  shell is unmarked as before. `attachShell` (a held terminal) does not
  read `/proc/<pid>/comm` of a remote pid: it finds the nonce and the
  shell's name in `remoteMarks()` (Terminal.cpp, a process-wide map by the
  link's key and the terminal's id, as the Mac's `HostNonces`; set in
  `termIntegrated`, erased when the shell exits or the terminal closes), so
  a terminal re-attached after a reconnect keeps its marks. One that this
  process never opened (before a relaunch) stays unmarked. remote_ssh
  checks the marked prompt, `sleep 2` busy then idle, `false`'s status 1,
  and after the drop and the reconnect by itself the same shell's prompt
  marked and `(exit 3)`'s status 3, with the login bash;
  zsh was not installed where this was written.
- **A dropped connection**: the link's lost listener says so in the status
  bar (the core's `explainSshFailure` of the reaped status, "Disconnected
  from host:path: ... Your text is kept here; Reconnect opens it there
  again"), shows Reconnect and retitles the window. Reconnect runs
  `connectRemote` for the same address and moves every window and terminal
  on the old link to the new one by `key()` (`rehostWindows`,
  `Editor::rehost`: each buffer opened on the new host from its text, the
  file's text as the host's saved text, undo started again; terminals get
  new shells). A host that cannot be had says why in the status bar and the
  window waits.
- **Failures**: an alert "Could not open ssh://..." with the core's
  sentence (a password or passphrase or host key to confirm: run `ssh host`
  once; mutible not installed there; too old); the same words go to the
  command line's stderr.
- **What the first slice left out** (the tree, Quick Open and Find in
  Folder came in the second, below): `ssh://` addresses opening in an
  existing window (each opens a window, or brings forward the one on that
  link), git, language servers and the session browser for such a window,
  and a host that outlives the connection (the Mac session's next core
  change).
- **Checked**: `remote_ssh` (RemoteSshSuite.cpp): a stand-in for ssh runs
  this build's `mutible` as the remote, so the "remote" is this machine
  through `host --stdio`: three failing stand-ins (a password asked for,
  mutible missing, no `--stdio`) each give an alert with the core's
  words and no window; then the window, its title, its tab read through
  the host (no stamp), ssh's arguments, typing and Ctrl+S written by the
  host, a terminal whose parent is the host in the stand-in's environment,
  the connection killed (disconnected title, Reconnect button, the text
  kept and typed into, a save refused with its words), Reconnect (a new
  host, everything typed there, saved there, a new shell that runs a
  command), and the host ending with the window. No real ssh is ever run.

#### The GTK window's tree, Quick Open and Find in Folder over SSH (2026-11-21, second slice)

The Mac's #322 on GTK: the three consumers of the folder read the host, never
this machine's disk at that path.

- **The async layer** (`SessionLink::Link`): the host's answers already
  arrive on the main loop (the client's wake, `dispatchOnMain`), and the
  Client is not thread-safe, so none of this blocks or leaves the main
  thread. `readAsync(json, done(ok, answer))` sends one FsRead and polls its
  `readAnswer` at the end of each `dispatch()`; `stream(json, fn(batch,
  done))` and `cancelStream(req)` do the same for the "files" and "search"
  reads (0 from a host without Welcome flag 8); a lost link answers every
  read and stream still waiting (failure, an empty last batch) so no
  callback is kept for ever. A remote link's client `hearDisk`s (Hello flag
  32): the host's FsChanged notices are queued and delivered to
  `addDiskListener`'s functions from an idle of their own, never inside a
  dispatch (which a settle can run in the middle of anything).
- **`RemoteWorkspace`** (`linux/src/RemoteWorkspace.{h,cpp}`, plain C++, the
  Mac's MCRemoteWorkspace): the folder as the host resolved it, the paths
  both ways (`relative`, `absolute`), `listFolder` ("list" with hidden: the
  tree's own filter hides dotfiles, as it does for a local listing),
  `watchFolders` (the folders with a store in the tree, sent through
  `Client::watchFolders` once per turn of the loop, again to a new host:
  `attachLink` in `rehostApp`), `listFiles`, `search`/`cancelSearch`.
  Counters (`listings`, `notices`, `fileLists`, `searches`) are for checks.
- **The tree** (`FileTree` given the workspace): `makeDirModel` makes the
  folder's store as always but with no `GFileMonitor`, no Worktrees node and
  no `access()`: `startListing` asks the workspace, builds the entries'
  `GFileInfo`s on the main thread (name, type, a `standard::file` that is
  never opened, the host's `ignored` mark as object data, shown in
  tree.git-ignored's color) and hands them to the same sort and splice path
  as a local listing's (`sortedListing`, `listingIn`), so open folders, the
  selection and the scroll are kept. A link out of the folder ("outside") is
  a leaf. A notice names the folders whose listing the host sent again; the
  tree lists those again through its pacer (`RemoteStores::changed`, as a
  monitor's event would) instead of applying the notice's own copy, so a
  listing never lands on one still going in. The lookups of this disk (the
  `lstat` for a selected row that went, `inTree`'s `g_file_test`, the lost
  focus check, the focus monitors) are skipped for a remote tree. Show
  Hidden Files is the filter's, as locally.
- **Refused with the status note** "X does not work in a window over SSH yet:
  the files are on host:path. The terminal runs there." (`refuseOverSsh`):
  New Folder, Rename, Move to Trash, drops into the tree, Reveal in Files.
  New File asks the name and opens an empty untitled tab at the path, which
  its first save makes through the host. Find in Folder's TODOs, and Replace in
  Folder's one row and Preserve Case, say so in the panel's status line
  (Replace All itself goes to the host: the fifth slice's note below).
- **Quick Open** (`PalettePanel::Context::remoteList`): the host's file list
  fills the same `files_`/`fileKeys_` as the local walk's, with the same
  generation guard and ranking; picks open through the host as any file.
- **Find in Folder** (`SearchPanel::setHostSearch`): the query goes as a
  "search" stream (hidden dotfiles on, as the local search reads them), rows
  are added as each batch comes ("Searching... N lines so far"), the last
  answer gives "N matches in M files" and the usual notes; a newer search or
  the panel's close cancels the stream; the scope stays the folder.
- **Not done**: the browser's `locate` (ssh:// addresses opening in an open
  window, slice 3), Replace in Folder over SSH (as the Mac). (`Link::readText`
  is kept for the check that times it; no open uses it since the fourth
  slice, below.)
- **Checked**: `remote_ssh`'s second half, in the same stand-in: the tree's
  top level from the host (folders first, the ignored log marked, counted
  listings), src opened, two files made on disk appear through the notices,
  Enter opens a row through the host, New Folder's note, Ctrl+P lists the
  host's files without the ignored log and opens src/main.c, Find in Folder
  "2 matches in 2 files" with the log left out and a row opening its file,
  Replace All refused with the files untouched, and a file made after
  Reconnect appearing from the new host.

#### A host that outlives the connection (2026-11-21, fourth slice)

Before this, the remote host was `--stdio`'s own and died with the ssh
connection, taking the remote terminals, unsaved host-side state and undo
with it. Now `--stdio` is a relay to the folder's lasting host, the Mac
connects again by itself, and the window takes up what the host kept.

- **Find or start** (`Shared::connectOrStartHost`, SessionServer.h): the
  folder's socket (`findHostSocket`, `hostSocketName`) in
  `withLastingFolder(socketFolders(), lastingSocketDir())`, so a host the
  user's own GTK app started for the folder (XDG_RUNTIME_DIR) is found
  too; a socket nothing listens on counts as none; none, it starts
  `<self> host --folder DIR --lasting` with `Shared::startDetached` (a go-
  between forks it in a session of its own and exits, so it is init's
  child, not the relay's; SIGHUP ignored; stdin /dev/null; stdout and
  stderr appended to `host-<hash>.log` beside the socket, 0600; every
  descriptor above 2 closed) and waits up to 10 s for its socket. Two
  relays starting at once both end up on the one host that took the lock.
  `<self>` is `_NSGetExecutablePath` on the Mac (a link's name kept, so
  `ps` says mutible), /proc/self/exe on Linux (the PPA's binary hands
  `host` to `mutibleCliMain`). No socket folder or no path to itself:
  `--stdio` serves the window itself as before, saying so on stderr.
- **`--lasting`** (`runHost`): the socket in `lastingSocketDir()`, which is
  ControlPaths' rule without XDG_RUNTIME_DIR on Linux (`/tmp/mutible-<uid>`
  or `$TMPDIR`'s), the Mac's first socket folder there; SIGHUP ignored
  (`takeStopSignals(false)`); idle time `Shared::lastingIdleMs` of
  MUTIBLE_HOST_IDLE_MINUTES, else `kLastingIdleMs` (four hours); the
  busy rule (unsaved, running) as every headless host. Every `mutible host`
  now passes its environment as the shells' (`HostOptions::shellEnv`), so
  a window over SSH relayed to any host there gets a real environment in
  its terminals (only TermSpec's hostShell reads it).
- **The relay** (`Shared::relayStdio`): blocking both ways (the host never
  blocks on a connection, the Mac's reader always reads), each side's bytes
  passed as they come but the host's Welcome, whose json gets `{"file",
  "new"}` from `stdioTarget` as the one-shot host's `setAskedFile` gave it.
  The renderer's input ending ends it, and the CLI closes the socket (the
  host detaches the renderer); the host going closes stdout (ssh ends).
- **Resuming** (`Client::setResume`, Hello json `{"resume": token}`,
  `Host::setDrop`): each remote link has a random token
  (`NewResumeToken`), carried to the link made again for it (by
  `reconnectRemote` and by `forRemote` over a lost link). A Hello with a
  token makes the host disconnect, at once, any other renderer with that
  token (its seats, its open step, its place among the terminals'
  viewers), ignore and send nothing to it (`dropped_`), and tell the
  server (`HostServer`'s drop callback marks the connection dead, so the
  stale relay there ends). Without that, a dead TCP connection that the
  remote sshd notices only hours later (TCPKeepAlive) keeps a viewer that
  never acks, and the terminal stops being read once its unacked bytes
  pass `kTermCredit`.
- **Connecting again on the Mac** (`MCSession::reconnectRemote`,
  SessionLink.mm): ssh spawned and the client attached without waiting
  (`attachClient` with no timeout); `Link::dispatch` sees the Welcome
  (`idBase()`) or ssh's end (`lost()`) and calls `finishConnecting`,
  which checks the Welcome (`takeWelcome`, too old a host refused),
  registers the link under the address and calls back on the next main
  queue turn; 30 s with neither ends the try. Links trying are held in
  `Connecting()`. The window's lost listener (`sessionHostWentAway`) sets
  `MCSessionWindow reconnecting`, `reconnectAttempt` and a new
  `reconnectRound`, and schedules tries by `Shared::reconnectDelayMs`
  (0.5, 1, 2, 4, 8, 16, then 30 s, twelve tries, about three and a half
  minutes); a try from an older round, a closing window or a link already
  moved does nothing. Success moves every window on the lost link
  (`moveWindowsToLink:`); the last try failing shows Reconnect (which ran
  the blocking `forRemote`, carrying the token; since the fifth slice one
  more `reconnectRemote` try, "Reconnecting to host:path…" in the status
  bar meanwhile).
- **Taking up the host again** (`moveToSessionLink:`): over SSH it asks the
  new link's `sessionState()`; the window's record still there means
  `MCSessionWindow resumeOn:` (the same window id, `Link::adoptWindow`),
  else `moveTo:`. Each tab whose document id the host holds:
  `MCSessionDoc reattachOn:` (the lost client's entry closed, the document
  opened under its id with an empty text, the host's text captured as
  `initWithTab:held:` does, then the tab's difference from it as one
  "Edit" step through `textWillChangeFrom:to:`, so typing while away and
  edits lost in flight are undoable on top of the host's history); one it
  does not hold, or that does not answer, `rehostOn:saved:` as before.
  Each terminal whose `lostSessionTerminal` (kept by `hostWentAway`) the
  host holds: `TerminalView reattachOn:place:`, an `MCSessionTermPlace`
  from the state's pid, size and shell, through `attachHeldShell` (a fresh
  screen from the host's replay, scrollback included, parsed before
  `reattachOn:place:` returns, then live output);
  else `rehostOn:`. While the connection is down a remote terminal says
  its shell runs on there.

#### Checks (fourth slice)

- `make test`: `hostserver:lasting-rules` (`lastingIdleMs`,
  `withLastingFolder`, `reconnectDelayMs` and its total, `--lasting` on the
  command line and in the usage); `hostserver:start-detached` (not this
  process's child, a session of its own, SIGHUP it sent itself ignored,
  /dev/null in, its log 0600 with its output, a descriptor of the test's
  not kept, a program not there); `hostserver:lasting` (find or start
  through a callback, once; the relay's Welcome naming the file; a
  document typed into and a terminal with output; a second relay with the
  same resume token while the first is left open and silent: the first
  dropped by the host, the document under its id unsaved with the host's
  text and undo, the terminal's replay and the same shell typing on, three
  thousand lines through it; the renderer going ends the relay and the host
  stays; a start that fails says why).
- `make guitest SUITES=remote_ssh`: the terminal's shell's parent is the
  lasting host, not the relay; `sleep 600` running and text typed, the
  relay killed with the stand-in refusing to connect: "(reconnecting)", no
  Reconnect button, the lasting host alive, typing kept, two refused
  tries; the stand-in let through: the window back by itself on a new
  relay, the same terminal id with its earlier output, sleep still
  running, Ctrl+C and the same shell's pid, the document's text with what
  was typed meanwhile, unsaved, the host's text the tab's, two undos going
  back past the drop and two redos, Cmd+S; then the window's close ending
  its relay and the lasting host ending after MUTIBLE_HOST_IDLE_MINUTES
  (0.05 there). Not run here (the builder had no screen to use): CI runs
  it. A real drop between two machines (sleep, a network change, the
  remote sshd keeping the dead connection) needs the owner.

#### Connecting off the main thread (2026-11-21, fifth slice)

Before this, `mutible ssh://host/path` waited on the main thread for ssh to
connect and the host there to answer (`forRemote`, up to 30 s on a slow or
unreachable machine): the app beachballed, its other windows froze, and the
failure's alert came after. Since #334 only the tries after a drop ran off
the main thread. Now the first connect does too, and so does Reconnect.

- **The link** (`MCSession::connectRemote`, SessionLink.h, which replaced
  `forRemote`): the live link for the machine and path when there is one
  (given on the next turn), else ssh spawned and the client attached
  without waiting, through `startConnecting`, which `reconnectRemote` uses
  too: `Link::dispatch` sees the Welcome (`idBase()`) or ssh's end
  (`lost()`) and calls `finishConnecting`, which takes the Welcome
  (`takeWelcome`, too old a host refused), makes the title's label from
  the address (a file's folder for a file), registers the link and answers
  `done` on the next main queue turn; 30 s with neither ends the try. A
  lost link registered for the address gives its resume token, as
  `forRemote` did. `done` is never called inside the call, and never for a
  cancelled try.
- **How far it got** (`Shared::ConnectProgress`, SessionServer.h, in the
  core with `hostserver:connect-progress`): Connecting, Starting, Opening,
  Open, or Failed or Cancelled, which end it from any stage before Open
  and then nothing moves it; `passed(stage)` says a stage was reached even
  if too short to be seen. Starting is `mutible host --stdio` saying
  `Shared::kStdioStartedLine` ("mutible: host --stdio started") on its
  standard error as the first thing it does (tools/mutible-cli.cpp), which
  ssh carries back: the link's `progress()` looks at the command's stderr
  (`HostLink::stderrText`) while connecting, and dispatch looks once more
  before taking the Welcome. A host from before this says nothing, so the
  line goes from connecting to opening. `explainSshFailure` leaves that
  line out of what it quotes (`withoutStdioStarted`). The line: "Connecting
  to host…", "Starting mutible on host…", "Opening <the Welcome's folder>
  on host…".
- **Cancel** (`Link::cancelConnecting`): the progress cancelled, the try's
  `done` dropped, then `HostLink::terminate()` (new in the core: SIGKILL to
  the command's process group and pid while it is not reaped, so the pid
  is still its), and `finishConnecting(false)`, whose next-turn close
  reaps it at once. A failed try's close terminates first too, so the 30 s
  timeout's ssh, still running, is not waited for on the main thread
  (close's hang-up waits up to 2.5 s).
- **The connecting window** (`MCRemoteConnect`, mac/src/RemoteConnect.{h,mm}):
  `openRemoteAddress:` (main.mm, now void) asks the open windows first, as
  before (#327); then an address with the same machine, account and path as
  a connect under way (`pendingForAddress:`, `MCSession::remoteName`) brings
  that connect's window to front; one on the same machine and account
  (`pendingOnMachineOf:`) is queued on it (`queueAddress:`), since the
  window it opens may hold it; else `connectTo:opened:ended:` shows a
  small window at once (460 by 118, not tabbed: a spinner, the line, the
  address, Cancel with Esc as its key; the close button cancels too) and
  polls the link's progress every 100 ms (common modes). The Welcome: the
  line says "Opening …", and 50 ms later (so it is drawn) `opened` makes
  the editor window on the link (`openWindowOnRemoteLink:`, what followed
  `forRemote` before) and the small window closes. A failure: "Could not
  open <address>" with `explainSshFailure`'s words as a sheet on the small
  window, which closes when it is answered. `ended` then routes the queued
  addresses again (`openRemoteAddress:`), so a file of the folder just
  opened goes to its window through its host, and one the window does not
  hold connects on its own; a cancelled connect drops its queue (they
  would wait on the same machine). `+pending` lists the connects under way;
  applicationDidFinishLaunching counts them as windows opened, so a launch
  by `mutible ssh://...` neither restores the last session's windows nor
  opens the cwd while it connects.
- **Reconnect** over SSH (`reconnectSessionHost:`): one `reconnectRemote`
  try, the button hidden and "Reconnecting to host:path…" in the status bar
  meanwhile (`MCSessionWindow reconnectPressed`, so a second press waits);
  failing, "Could not reconnect to host:path: why" and the button again;
  succeeding, every window on the lost link moves, as the automatic tries
  do. GTK's Reconnect was already one async try (#338).
- **The GTK port** (#340 and before) polls the Welcome on its main loop
  (`connectRemote`, a 20 ms timeout) with no window until it comes, and
  each address opens a window of its own; the Mac's small window, its
  stages, Cancel and the queue are not ported yet.

#### Checks (fifth slice)

- `make test`: `hostserver:connect-progress` (each stage's line, the
  stages passed, `stdioStarted` on a line of its own, an older host's
  connecting straight to opening, opened only from opening, cancel and
  failure ending it for good); `hostserver:ssh-command`
  (`explainSshFailure` leaving `--stdio`'s line out, alone, before and
  after another); `hostserver:spawn` (`terminate()` killing a command and
  the child in its group at once, then nothing).
- `make guitest SUITES=remote_ssh`, its first steps, with the stand-in
  sleeping (the number in its `ssh-slow` file) after it records its pid:
  `openURLs:` returning with no editor window and one `MCRemoteConnect`
  saying "Connecting to standin…" (its title `standin:<file> — mutible`);
  a 50 ms timer firing while the stand-in sleeps; Esc through the window's
  key equivalents cancelling it, the stand-in's pid gone, no window and no
  alert; the stand-in refusing: "Could not open ssh://standin/<folder>",
  "Connection refused" in its words, as a sheet on the connecting window,
  which closed; then a 2 s sleep with the same address again (one connect)
  and src/util.c's queued, the timer firing ten times or more meanwhile,
  the stages passed through Starting and Opening ("Opening <folder> on
  standin…" shown), one editor window, util.c's address opened in it
  through its host, and the suite going on from there as before (the
  `ssh://other/...` and outside-folder windows waited for). Not run here
  (the builder had no screen to use): CI runs it. The small window's look
  and a real slow ssh (an unreachable host's 20 s ConnectTimeout, Cancel
  meanwhile) need the owner's eyes.

#### The GTK window over SSH, the lasting host (2026-11-21, third slice)

The Mac's #334 (bac9506): `host --stdio` finds or starts a detached `--lasting`
host per folder (its socket in `$TMPDIR/mutible-<uid>`, ended after four hours
idle, `MUTIBLE_HOST_IDLE_MINUTES`), so a window over SSH can lose its
connection and come back to the same host. The GTK port:

- **One token per window** (`Link::resume_`, 16 random bytes in hex, made by
  `connectRemote` and kept by `reconnectRemote` from the lost link), said in
  every connection's Hello (`Client::setResume`, before `connect`), so the host
  drops the stale connection of that window. A fresh `host --stdio` per try.
- **Connecting again by itself** (main.cpp, `startAutoReconnect`,
  `scheduleAutoReconnect`, `tryAutoReconnect`): the lost listener of a remote
  link starts the tries instead of showing Reconnect. Each waits
  `Shared::reconnectDelayMs(attempt)` (0.5 s doubling to 30 s), and after
  `kReconnectAttempts` the window says so and Reconnect shows (the manual
  Reconnect, also by `reconnectRemote`, stays). The title says "(reconnecting)"
  meanwhile (the Mac's words), then "(disconnected)". A round counter voids a
  timer or an answer of an earlier round (a Reconnect, a closed window). A try
  that fails leaves the lost link registered (`connectRemoteFor` registers a
  new link only once it has its Welcome), so its token is still there for the
  next one.
- **Taking up the host's state** (`rehostApp`): the new link's state query says
  which documents, terminals and window record the host still holds under the
  ids this window used. `Link::resumeWindowFrom` makes the window's record the
  host's own again; `Document::reattach` opens the same id (an empty text opens
  a document the host holds), takes the host's text without applying it
  (`capturing_`), and sends what the buffer has beyond it as an edit outside
  the history (as `hostSavedFromDisk` does), so the host's undo and unsaved
  count carry on; `Terminal::reattach` clears VTE and attaches the held shell
  (`attachShell`, the host's replay redraws it), from `lostTerm_`, the host
  term the lost listener noted. What the host does not hold (it ended
  meanwhile) opens anew as slice 1's Reconnect did (`rehost`).
- **A closing remote window closes its things on the host** (`detachWindow`):
  its record, files and shells, as the Mac's `closeOnRemoteHost`; with a lasting
  host, detaching them would leave a running shell that keeps the host alive for
  ever.
- **A local window shares a lasting host** (`forFolder`): with
  `editor.session-host = off` and `MUTIBLE_HOST` unset, when
  `findHostSocket(folder, withLastingFolder(socketFolders(), lastingSocketFolder()))`
  finds a host for the folder (one a Mac window over SSH started on this
  machine), the window attaches to it (`Kind::Socket`, `startedHost() == 0`)
  instead of making a second host; nothing found, the default is as it was. The
  headless socket mode looks in the lasting folder too. `lastingSocketFolder()`
  is `mutible-cli`'s `lastingSocketDir()` on Linux (`MUTIBLE_CONTROL_DIR`,
  `$TMPDIR`, never `XDG_RUNTIME_DIR`).
- **Checked** in `remote_ssh` (the stand-in refuses while a flag file exists,
  so the tries are seen): the drop, "(reconnecting)", no Reconnect button, text
  typed away, two refused tries, then a connection by itself to the same host,
  the document's id the same, the shell the same (a variable, its pid and its
  parent), a save; a second drop that exhausts the tries (the attempt counter set
  to all but the last, then one real refused try), Reconnect shown with its
  words, and the user's Reconnect to the same host; the window closing ends the
  shell and the lasting host after its idle time; and a lasting host started by
  the check for another folder, a window opened on it with `MUTIBLE_HOST` unset,
  attached over its socket. Every host the checks start is ended by its pid.

#### Traps

- **XDG_RUNTIME_DIR does not last.** systemd removes /run/user/<uid> when
  the user's last session ends, which on a machine reached only by ssh is
  the dropped connection: a lasting host's socket there would vanish and
  the next connection would start a second host. Hence
  `lastingSocketDir()`. A GTK app on that machine with
  editor.session-host = headless looks only in XDG_RUNTIME_DIR, so it does
  not find a lasting host and may start a second host for the folder (two
  socket folders, two locks). With systemd's KillUserProcesses=yes (not
  Ubuntu's default) the lasting host is killed at logout all the same;
  `loginctl enable-linger` keeps it.
- **A detached host must hold nothing of the relay's.** `--stdio`'s dups of
  fds 0 and 1 are not close-on-exec; a host keeping them would keep ssh's
  pipes open, so sshd would never see the session end. `startDetached`
  closes every descriptor above 2, and the relay marks its dups
  close-on-exec too.
- **A stale connection holds a terminal's credit.** See "Resuming": the
  remote may keep a dead connection's relay attached for hours, and the
  host reads a pty only while every viewer has credit.
- **A terminal taken up again is parsed before the window says so.**
  `attachHeldShell` settles, so the host's replay is in the backlog when
  it returns, but the backlog was parsed only by the drain, a timer at
  the next turn: a timer already due fired before it, so a check that
  ran from one (remote_ssh's look for the output from before the drop,
  after a reconnect longer than its 50 ms poll) found the fresh, empty
  screen (CI on #338, and main's retry before #337). `reattachOn:place:`
  now drains the replay before it returns; the check waits for the text.
- **Killing the stand-in's group kills only the relay now.** The lasting
  host is in a session of its own; a suite that starts one ends it by its
  idle time or by the pid its terminal reported, never by a pattern.
- **A stand-in that serves the Mac's own disk hides local reads.** The
  GUI check's "remote" folder is a scratch folder of this Mac's, so any
  code that reads or stamps the tab's path locally passes there and fails
  on a real remote. Every local look in a remote window goes through
  `sessionIsRemote`; a new one must too.
- **A terminal id names a terminal only on its own host.** Every host
  gives its first renderer the same range, so ids repeat across hosts.
  `HostNonces` was keyed by the id alone: in the full GUI run an SSH
  window's terminal, taken up again after a drop, found the nonce of
  host_reattach's local terminal of the same id, so it believed the
  integration was on, waited for marks its remote shell never sends, and
  neither saw `sleep` as a program nor typed a command (remote_ssh
  passed alone, failed after host_reattach). Anything kept per terminal
  across links is keyed by the host too.
- **A remote pid is not a process here.** `proc_name`, `KERN_PROC_*` and
  `proc_pidpath` of a remote terminal's pids name whatever local process
  has that number; TerminalView's `_remote` guards each.
- **`exec /bin/sh -c` in a stand-in may fork rather than exec**, leaving
  the host a grandchild; kill the stand-in's process group (it is a
  session leader: `HostLink::spawn`), never its pid alone.
- **`MCGuiAlertsShown()` is the whole run's**, every suite's before this
  one's too: "no question was asked" counts from the suite's start (#314's
  first CI run failed on fourteen alerts of earlier suites, and passed
  alone on retry).
- **A wait counted in naps is not a wait in time.** `HostLink`'s waits
  (`reap`, `close`'s grace before the hang-up) use steady_clock deadlines;
  and no core check bounds `close()` by the wall clock (#314's first CI
  run): `hostserver:spawn` checks it hung the command up instead.
- **A line that is not a message ends `--stdio` silently** (the connection
  is dropped, as any peer's is), so a hand test must send real kinds
  (`session.hello`, not `Hello`).
- **An address naming a file serves that file's folder.** `ssh://host/proj/
  src/x.c`, when no open window holds it, is a host of proj/src, a key of
  its own, so it opens a window on src (#322's first CI run expected the
  tab in the proj window, left the src window open, and every later suite
  drove that window as the newest: dozens of failures in
  replace_in_folder, semantic_tokens, snippets, ...; since the third slice
  the proj window takes it, but another machine's address or a file
  outside still opens a window). A suite that opens a window closes it,
  and steps that type into a tab put that tab on show first.
- **Compare remote paths on the remote.** The open window's folder is the
  host's real path, and an address may say `~`, go through a link or hold
  `..`; neither the Mac's disk (the stand-in's folder happens to be on it,
  so a local realpath would pass the GUI check and fail on a real remote)
  nor the address's spelling decides, only the host's "locate".
- **A listener inside the link's dispatch may be inside a read's wait.**
  `Client::read` (the tree's listing) processes every message that comes
  meanwhile, FsChanged's included, so the disk listener only queues the
  notice for the next main-queue turn; a tree changed inside a listing of
  the same tree would lose rows.
- **The tree's own checks see a remote folder only by its source.** The
  stand-in's folder is on this Mac, so a listing from the Mac's disk would
  look right; `remote_ssh` checks `MCTreeListedFolders()` never names it
  and that the rows carry the host's `ignored` mark, which only a host
  sets.
- **Every wait on the host is a round trip on the main thread.** Over SSH
  that is the network's (8 ms on the owner's LAN, 200 ms and more when
  Wi-Fi loses a packet). Wait for a request's own answer (`Client::read`,
  `readAll`, `readFile`), never `settle()` behind it: the Ping adds a
  message each way and a wait on the slower of the two. Reads that go
  together go together (`readAll`, the tree's `treePrefetchFolders:`), and
  a new wait on the way to opening a file shows in remote_ssh's counts of
  `Client::waits()`.

#### Opening a file over SSH: one round trip (2026-11-21)

The owner on 1.6.19: opening a file in `mutible ssh://thinkpad/~/minicode`,
from the tree or Cmd+P, "takes a second" on a LAN of 8 ms round trips.
What an open waited for on the main thread, measured through a stand-in
for ssh that delays each direction 10 ms (25 ms a round trip with the
stand-in's own cost) and stalls 3% of its chunks 200 ms, with a driver on
the core's client and `mutible host --stdio` (the numbers are the PR's):

- **The read.** `Link::readText` asked FsRead "read" a 4 MB piece at a
  time and waited with `settle()` after each: a Ping behind the read, so
  two messages each way and the wait for the later one. A source file was
  one piece, about one round trip (29 ms here, the read and its Ping
  travelling together) and 110 ms on average with the stalls; a 12 MB file
  four round trips in turn (470 ms, 1.3 s with stalls). Now
  `Client::readFile` waits only for the read's own answer: one message
  each way, one round trip under 4 MB (29 ms, 80 ms with stalls), and past
  that, its size known from the first answer, the pieces left asked four
  at a time (the 12 MB file in two waits, 370 ms, 820 ms with stalls; 64
  MB in five, not sixteen). The GTK port's `readText` uses it too.
- **Cmd+P into folders the tree has not listed.** Revealing the file
  (`treeOpenFoldersTo:widen:`) listed each folder on the way in turn,
  `FsRead "list"` waited for, before the read: a file two folders down
  was three round trips. Now the folders on the way not listed yet are
  asked together first (`treePrefetchFolders:hidden:`, MCTreeSource's
  optional method, `Client::readAll`), each answer taken once by the
  listing that follows in the same turn, the rest let go at its end: two
  round trips for any depth.
- **`Link::locate`** (an address an open window may hold) waited with
  `settle()` behind its read too; now `Client::read`.
- Not on the way: the client never polls (`waitFor` sleeps on a condition
  until the reader thread delivers), the host answers a read on its own
  thread at once, DocOpen and the window's tab report do not wait, and
  the palette's file list streams (`files`, 1,463 files of this checkout
  in two dispatches, 50 ms). The DocOpen still sends the file's text back
  up (the host opens its document from the renderer's text), which costs
  bandwidth, not a wait.
- `Client::waits()` counts every wait (`waitFor`); `remote_ssh` bounds
  them: a tree row's file opened with one wait at most, Quick Open's with
  one, and Quick Open's into two folders not listed (`lib/inner/deep.c`,
  made on disk mid-suite) with two, the folders listed by the prefetch.
  The core's `hostserver:read-file` counts them for readFile (one, two
  for three pieces, three for six, one for a file over the limit) and
  readAll (one for three listings), with the host's refusals.

The stand-in reproduces the network, not a full second at 8 ms: a small
file's read was about one round trip before this too. Whatever else the
owner's open spends on the Mac is outside these counts; remote_ssh's notes
give a row's open time and its waits on CI's runner.

#### The Mac window's tree changes files on the host (2026-11-21, sixth slice)

The tree's file operations (#344, Welcome flag 64) and Replace All (the
page's "replace", #307) in a Mac window over SSH, as GTK's Replace All
(#343). No src/ change.

- **The link** (`Link::fileOp`, `doesFileOps`): `Client::requestFileOp`
  waited for on the main thread (20 s, as `locate`), its answer returned
  whole; `Link::replace` is `requestReplace` kept as a stream, as GTK's.
  `MCRemoteWorkspace` turns absolute paths into the folder's relative ones
  (`renamePath:to:`, `movePath:into:`, `deletePath:` with "permanent",
  `makePath:folder:`), each returning nil when done, else the host's
  sentence (or that it did not answer, or is too old, or the connection
  is lost), and counts `fileOps` and `replaces` for the checks.
- **The window** (EditorController+Remote.mm, the tree's methods branching
  to it after their prompts; docs/notes/tree.md has the tree's side): a
  rename or move calls `pathMovedFrom:to:` for the open tabs (their text,
  unsaved state and undo kept; `currentPath` sends DocPath, the path the
  host has already), then `refreshTree:` and `revealPath:`. A tab's
  document moved by someone else's operation follows DocDirty's
  "moved": `hostWrote:json:` marks the MCSessionWrite `moved` (no text),
  and `tab:writtenByHost:` hands it to `remoteTab:movedTo:` instead of
  taking it as a save. A delete is asked first ("Delete “x”
  permanently?", the informative text saying the host has no Trash, so
  it cannot be put back), sent with "permanent", and each open tab at or
  under the path is marked gone (and unsaved, for text) as
  `tabWentMissing:` marks one: the host leaves documents an app's window
  holds to that app, so the window marks them itself. New File asks the
  host to make the file, then opens it; New Folder makes the folder. A
  refusal is an alert ("“b.txt” was not renamed.", the host's sentence
  under it). Without flag 64 (or with the connection lost) New Folder,
  Rename and Delete are disabled in the menus and say why from their keys
  (`refuseFileOpsOverSsh:`), and New File falls back to the untitled tab
  its first save makes.
- **Replace in Folder** (`SearchPanel hostReplace`, `hostReplaces`,
  `hostPlace`, set by `replaceOnHost:` from `searchOnHost:`): Replace All
  asks the local question, then sends the rows the search showed, by file
  in the search's order, the dismissed ones (kept as `_hostDismissed`,
  since the host checks a file against all its rows) as `"on": false`; a
  file whose tab has unsaved changes (`replaceStateOfPath:`, over SSH the
  tab's own `dirty` or `gone`, never this Mac's disk) is not sent and is
  named. Replace in This File sends one file's rows, without the
  question, as locally. The answer becomes the status ("Replaced 2
  matches in 2 files (1 open in tabs, unsaved). Left alone, with unsaved
  changes: r3.txt", the host's own sentences after "Left alone:"), and the
  search runs again with it as its note (`runHostSearch:` now takes the
  note, which it dropped before). Preserve Case (the host ignores it) and
  Replace This Match (the host replaces a row's whole line) are refused
  with a note, unless the host has Welcome flag 2048 ("Preserve Case and
  one match through the host", below); a host without flags 8 and 16, or a lost link, disables
  Replace All with a tooltip saying so.
- **Checks** (`remote_ssh`, on the stand-in's disk): Shift+Cmd+N in the
  tree with its prompt typed into (`MCGuiTypeInPrompts`, new in the
  harness) makes ops/made; New File makes ops/new.txt and opens it; F2's
  Rename of a.txt with unsaved text in its tab renames it on disk
  (unsaved text not written), the same tab now renamed.txt with its text,
  the title following, and Cmd+S writing renamed.txt through the host;
  renaming b.txt onto renamed.txt is refused ("renamed.txt already
  exists." in the alert) with both files as they were; b.txt dragged onto
  into/ (the drag's item `MCTreeRowPasteboardType`, validateDrop's Move,
  a drag from outside the tree refused, acceptDrop) moves it, its tab
  following; Delete with Cancel keeps gone.txt, then deletes it, the tab
  staying, gone, unsaved, "(deleted)" in the title; Replace All of "swap"
  rewrites r1.txt on disk, edits r2.txt's clean tab unsaved (the disk as
  it was), leaves r3.txt's tab with typing alone and named, in the words
  above. Not run here (the builder had no screen to use): CI runs it.
- **Traps.** A local Move to Trash closes the clean tabs of what went; a
  delete on the host leaves them, marked deleted, since nothing can bring
  the file back but saving it. The prompts are NSAlerts with a text field,
  which the harness answered with the field as it was, so a check could
  not name anything until `MCGuiTypeInPrompts`.

#### Viewers over SSH (2026-11-21, seventh slice)

Before this, a picture, PDF, audio or video file, SQLite database, or
anything else the Mac shows in a viewer that reads its file itself either
failed in a remote window ("Cannot display", the bytes not being text) or,
worse, would have read the Mac's disk at the remote path. Now they show
from copies read through the host. Core: `src/RemoteCache.{h,cpp}`
(`remotecache:*`); the Mac: `EditorController+RemoteViewers.mm` (no
ivars: its state is an associated `MCRemoteFileCache`),
`RemoteFileCache.{h,mm}`, and `Link::readBytes` and `Link::fetchBytes`.

- **One read decides.** `loadActiveTab` in a remote window (not for a
  held or restored buffer) calls `loadRemoteFile:viewer:`, which reads the
  file once (`Link::readBytes`, `Client::readFile`, 64 MB at most,
  `RemoteCache::kMaxBytes`, the host's own `kMaxFollowed`) and asks
  `RemoteCache::showFor` (name first, then the head, then whether the
  bytes decode, as `loadActiveTab` decides on this Mac). Text goes on to
  the text path with those bytes already decoded (no second read, so a
  row's open still waits once), and the viewers over or beside text are
  allowed now (CSV and TSV tables, the JSON outline, notebooks:
  `MCViewerKindForHead`); an HTML page is left as source, since its page
  loads the file itself. Anything else is written to the window's folder
  of copies and shown by the same show methods a local file uses
  (`showImageAtPath:`, `showPDFAtPath:`, `showMediaAtPath:`,
  `showViewer:`), given the copy; one that does not decode falls to the
  text path as on this Mac.
- **The copies.** `<NSTemporaryDirectory()>/mutible-ssh-copies/w<pid>-<n>`
  (`RemoteCache::windowFolderName`), made 0700 with `mkdir` (never one
  there already), the folder of folders 0700 too; each copy at its path
  from the remote folder (`RemoteCache::placeOf`: the name and extension
  kept, so the viewers choose as they would, and two files of one name
  never share a copy), written 0600 through `mkstemp` and renamed over,
  so a viewer never reads half a file. The tab's `currentPath`, the title
  and the tree's selection stay the remote path; `viewerPathOf:` is the
  one way to the copy (`showViewer:` and `showActiveTab` use it). The
  folder goes in `closeOnRemoteHost` (`removeRemoteCopies`) and with the
  cache object; `+[MCRemoteFileCache removeLeftovers]`, on a utility
  queue from `applicationDidFinishLaunching:`, removes the folders whose
  process is not running (`RemoteCache::ownerOfFolder`, `kill(pid, 0)`),
  never anything else there.
- **Too large.** Over 64 MB the host says so after its first piece and
  nothing more is read: `RemoteCache::tooLargeMessage` in the editor's
  slot (`setPlainMessage:`, shown again with the tab), not an alert.
  Before, a text file that size said "Cannot display".
- **Following the host's disk.** The copied files' folders join the
  tree's in the watch (`remoteCopiedFolders`, from
  `remoteTreeFoldersChanged`); the workspace's `onListings` now also calls
  `remoteFoldersChanged:` with the folders the notice named. Copies there
  are marked stale (`RemoteCache::mayHaveChanged`: the file's own
  folder); the one on show is read again without waiting
  (`Link::fetchBytes`, the pieces past 4 MB asked in turn from
  `pumpFetches`, inside the link's dispatch) and, when its fingerprint
  (`RemoteCache::fingerprint`) differs, written and shown again through
  the show methods `checkExternalChange` uses (a PDF keeps its page and
  zoom). A copy in a tab not on show is read again by `showActiveTab`
  (through `loadActiveTab`) when it comes back. One read at a time for a
  path (`fetching`); a notice that comes while it reads (`takeAgain`)
  reads it again once it ends, since an editor's save is a write and a
  rename, and a read between the two finds the old bytes.
- **Markdown pictures.** A remote window's Markdown preview never calls
  `MCMarkdownLoadImage` on a path: `remoteMarkdownPicture:waiting:` turns
  the `src` into a file of the remote folder (`RemoteCache::markdownPicture`:
  relative, or absolute inside the folder, `..` by name; nothing outside,
  no `~`, no file://), fetches it without waiting into the same folder of
  copies while its alt text stands in (it joins `_awaitedWebImages`, and
  `MCMarkdownWebImageNotification` brings the render, as for a web
  picture), and shows a stale copy while it reads it again, drawing the
  page again only when it changed. A picture that could not be read is
  not asked again until its folder changes. data: pictures show as
  before; video and audio a Markdown file names play only from a web
  address over SSH (a file URL would be this Mac's).
- **Read-only, for now.** A copy is never written back. Nothing the
  viewers offer edits a copy today: SQLite and notebooks are read-only
  everywhere, the large table too, and CSV edits are the tab's text,
  saved through the host as any text. A database's copy has no -wal
  beside it, so it opens immutable, without the changes still in the
  writer's WAL there. The LaTeX preview is not offered over SSH: it
  writes its scratch copy and output beside the file, so a .tex opens as
  text (`isLatex` off) with a status note naming the host; Export PDF and
  SyncTeX go with it.
- **Checks.** `make test`: `remotecache:folders`, `:place`, `:show`,
  `:message`, `:refresh`, `:markdown`. `remote_ssh` (not run here; CI
  runs it): a PNG, a PDF and a sparse 65 MB file made on the stand-in's
  disk come into the tree; the PNG opened from its row with one wait,
  shown at 37 by 23 pixels from a copy under `+root` (the folders 0700,
  the copy 0600), the tab, the title and the tree's selection on the
  remote path, no stamp; the PNG rewritten at 50 by 40 there shown again
  by the host's notice (`refreshes` counted); the PDF's three pages from a
  copy; the PNG's tab shown again from its copy; the large file's
  placeholder with no alert and no copy; the folder of copies gone once
  the window closed. Not checked by a suite: a Markdown page's pictures
  over SSH, the SQLite and Quick Look viewers over SSH, the launch's
  removal of a dead process's folder, and the look of the placeholder,
  which needs the owner's eyes.
- **Traps.** The stand-in's folder is this Mac's, so a viewer handed the
  tab's path would show the right file in the GUI check and nothing (or
  another file) on a real remote: every path a viewer gets goes through
  `viewerPathOf:`. A method named `copy...` is in ARC's copy family (its
  result taken as retained), hence `localPathOf:` and `localCopyOf:`.

#### Git over SSH (2026-11-22, stage 9's first slice, Welcome flag 256)

A window over SSH had no Source Control: its panel, change bars, tree
colors and branch ran this Mac's git on a path only the other machine has.
Now the host runs git for it. Core: `src/SessionGit.{h,cpp}`; the Mac's
side is in docs/notes/git.md, "Over SSH".

- **One request** (FsRead "git", SessionGit.h): `{"op": "git", "dir",
  "args", "timeout"}` with the command's standard input as the message's
  `bytes`, answered by one FsData `{"op": "git", "ok", "status", "err",
  "timedOut"}` with standard output as the `bytes` (base64 on the wire, so
  blobs and patches cross whole), or `{"op": "git", "error", "reason"}`
  when not run (`args`, `remote`, `outside`, `missing`, `readonly`,
  `busy`). An argument vector, where the apps already spawn git, so their
  parsing (GitStatus, GitModel, QuickDiff) is reused unchanged; narrower
  requests (status, diff, show) would have meant a second code path in
  every caller. `Client::requestGit` queues it behind the renderer's edits
  and saves (a commit after Cmd+S sees the saved file), and sends nothing
  to a host without flag 256 (`hostRunsGit`).
- **On a worker** (`Host::onGit`, `ReadWorkers::startTask`, answers with
  bytes now): never on the host's thread; at most `kMaxGitJobs` (16)
  reads and tasks at once, one past that refused `busy`. `runGit`
  (SessionWebGit.h) runs it: `git -C dir`, no shell, its own process
  group, stdin from an unlinked scratch file, GIT_OPTIONAL_LOCKS=0, no
  prompt, no editor, GIT_DIR and friends dropped; the request's time limit
  (else `Git::timeoutFor`, at most 600 s), and now a `cancel` flag (the
  worker's: the renderer went, or the host ends) that stops it within a
  tenth of a second; `GitOut::timedOut` is new.
- **Held to what the apps run** (`gitArgsRefusal`): global options only
  `--literal-pathspecs` and `-c` with core.quotePath or log.showSignature
  (no `-C`, `--git-dir`, `-c core.sshCommand=...`); the subcommands the
  panel, the change bars, the tree colors, the review and line history
  use; `reset` without --hard, --merge or --keep, `rm` only with
  --cached, `switch` without -f, `stash` push, pop, list or show,
  `worktree list`, `remote` names only; no `--output`, `--exec`,
  `--upload-pack`, `--ext-diff`, `--unsafe-paths` anywhere before "--";
  `diff --no-index` only between /dev/null and relative paths without
  "..". ls-remote, clone and submodule are refused (`remote`). Fetch, pull
  and push run since the third slice (below, "Fetch, pull and push over
  SSH"). Folder (`gitDirAllowed`): `dir` resolved on the host must be
  the session's folder, inside it, or the top level of the repository the
  folder is in (asked of git in the folder only when `dir` is outside it),
  so a link out of the folder leads nowhere. Not a wall against the
  renderer, which may already run a shell there; it keeps an app's mistake
  inside the folder. Refused from a reader and from a guest (`readonly`):
  a page has its own reads (SessionWebGit.h).
- **Refreshing.** The host's watch already says `"git": true` in FsChanged
  for a write in the folder or in .git's index, HEAD or refs; the Mac's
  `MCRemoteWorkspace` now hears it (`onGitChanged`, `gitNotices`).
- **For GTK**: done, see "The GTK window over SSH, git" below; the texts
  (`gitTooOldText`, `gitLostText`) are shared.
- **Checks.** `hostgit:args` (every argument vector the apps build passes,
  each refusal above refused), `:dir`,
  `:words` (the Discard plans and texts over SSH), `:run` (a real
  repository: status, a relative dir and "", stdin and stdout, a failure's
  status and words, every refusal reason, a link out, a folder below the
  top level run at the top level and nowhere else of the repository, a
  cancel), `:wire` (through the encoding: binary stdin and stdout, stage,
  commit, git log there, a refusal, a guest and a reader refused, an older
  host's Welcome sending nothing). GUI: remote_ssh's git block (docs/notes/
  git.md). Not run here: CI runs it.

#### Fetch, pull and push over SSH (2026-11-22, stage 9's third slice)

No new kind or flag: the same FsRead "git" (flag 256), with the host's
allow-list grown. A host from before this answers them with its old
refusal ("do not work in a window over SSH yet"), which the panel shows.

- **Held to syncPlan** (`remoteOpRefusal`): `fetch <remote>`, `pull`,
  `push`, `push --set-upstream <remote> <branch>` and harmless options
  (`--ff-only`, `--rebase`, `--tags`, `-q`, ...); the repository operand a
  configured remote's name (letters, digits, `._-/`, no leading `.` or
  `/`, no `..`), never a URL, path or transport (`ext::`, `file://`);
  never `--force`, `--force-with-lease`, `--delete`, `--mirror`, `--all`,
  `--prune` on a push, a `+` or `:` refspec, `--upload-pack`,
  `--receive-pack`, `--exec`, `-o`. ls-remote, clone and submodule stay
  refused.
- **Never a prompt** (`runGitRequest` with `Web::GitSpawn`): a session of
  its own (`POSIX_SPAWN_SETSID`: no controlling terminal for ssh to ask
  on), `remoteGitSettings`: GIT_TERMINAL_PROMPT=0, `GIT_ASKPASS=` (empty:
  git asks no askpass, core.askPass included), `SSH_ASKPASS=`,
  SSH_ASKPASS_REQUIRE=never, GCM_INTERACTIVE=never, and
  `GIT_SSH_COMMAND=ssh -o BatchMode=yes` unless the environment has
  GIT_SSH_COMMAND or GIT_SSH or `git config --get core.sshCommand` there
  says one (the user's way to run ssh is used as it is). The base
  environment is the host's own (`ownEnv_`, its login shell's: the user's
  ssh agent and variables), else the process's.
- **Time**: `Git::timeoutFor` (fetch 120 s, pull 300, push 600), at most
  `kMaxGitSeconds`; on a worker, so the host's thread never waits, and on
  the panel's queue in the window.
- **Words**: `gitCredentialsText(host, remote, out, err)` when
  `GitUi::needsCredentials`: "origin needs credentials set up on host:
  ..." and the line that says why (`GitUi::credentialsLine`, else git's
  last line). The old refusal, `gitRemoteOpText`, went once neither app
  used it (GTK's runner stopped refusing them on 2026-11-22).
- **Checks.** `hostgit:args` (syncPlan's steps pass; forced, deleting,
  URL, path and transport forms refused; `remoteGitSettings` with and
  without the user's GIT_SSH_COMMAND, GIT_SSH and core.sshCommand; the
  credentials words), `hostgit:sync` (a bare origin on the same disk:
  publish, push, fetch, pull; an ssh stand-in on the host's PATH run with
  `-o BatchMode=yes` and no terminal, failing at once; the user's
  GIT_SSH_COMMAND and core.sshCommand used as they are). GUI: remote_ssh's
  git block (docs/notes/git.md).

#### Formatters over SSH (2026-11-22, stage 9's third slice, Welcome flag 1024)

A window over SSH ran Format Document's formatter on the Mac against a
path only the other machine has. Now its host plans and runs it there.
Core: `src/SessionFormat.{h,cpp}`; the Mac's side is in
docs/notes/formatting.md, "Over SSH".

- **One request** (FsRead "format"): `{"op": "format", "path", "setting",
  "consent", "first", "last", "projectOnly", "timeout"}` with the
  document's text as the bytes, answered by one FsData `{"op": "format",
  "kind": "run" | "unavailable" | "consent" | "failed", "ok", "message",
  "tool", "style", "ranged", "serverMayFormat", "missing",
  "consentFolder", "consentConfig"}` with the formatted text as the bytes,
  or `{"op": "format", "error", "reason"}` when not run (`args`,
  `outside`, `setting`, `readonly`, `busy`). `Client::requestFormat`
  queues it behind the renderer's edits and saves and sends nothing to a
  host without flag 1024 (`hostFormats`). Only from an app's window.
- **On a worker** (`Host::onFormat`, `ReadWorkers::startTask`, at most
  `kMaxGitJobs` with git and the reads): `runFormatRequest` holds the
  file's folder (resolved) inside the session's folder, refuses a
  format.<lang> naming a program outside the formatter table
  (`formatSettingRefusal`, `Formatter::knownPrograms`), decides with
  `FormatRun::decide` on `hostFormatEnv` (the host's disk, PATH and the
  usual folders through SessionLsp's `serverSearchDirs`, its
  $VIRTUAL_ENV and home; the environment is `ownEnv_`, else the
  process's), and runs the program with `runProgram` (`ServerProcess`, a
  session of its own, the text on stdin, stdout and the first 64 KB of
  stderr kept, SIGTERM then SIGKILL at the limit or on cancel; SIGPIPE
  blocked on the worker on Linux) in the file's folder.
  `FormatRun::outcome` makes the answer.
- `mutible host` now links Formatter, FormatRun and InstallHints
  (Makefile's SESSION_HOST_SRC).
- **For GTK** (not done): docs/notes/formatting.md, "Over SSH".
- **Checks.** `hostformat:request`, `:setting`, `:run`, `:wire`
  (docs/notes/formatting.md lists what each holds). GUI: remote_ssh's
  formatter block. Not run here: CI runs it.

#### The review pages over SSH (2026-11-28, the Mac)

No new request or flag: FsRead "git" (flag 256) and the file reads the
viewers already use. The Mac's window now does what GTK's did first (#359,
#366, #368, "The GTK window over SSH, the review pages and comparisons"
below), on the same core pieces: Review Changes and a commit's page read
the host's repository, `ChangeReview::readUncommitted` reads the changed
files with `ImageReading::readWork` (`MCRemoteWorkspace workReader`, one
`Link::fetchBytes` per file, waited for on the page's queue), the page's
Discard of a block or lines and its conflict choices are `git apply` there
(`discardTextOnHost`, `writeWorkOnHost`), a comparison made again from its
record reads its sides there, and line history blames there. A clean tab
of a file git wrote takes the host's text (`followHostFile:`). Still
refused: `mutible diff` and an agent's worktree page. The Mac side is in
docs/notes/git.md, "Over SSH". Checks: `review:plan-over-ssh`,
`review-read:host-work-tree` (now also `Read::head`); GUI: remote_ssh's
git block.

#### Language servers over SSH (2026-11-22, stage 9's second slice, Welcome flag 512)

A window over SSH started no language server (the Mac would have run
clangd or basedpyright on paths only the other machine has). Now its host
runs them there. Core: `src/SessionLsp.{h,cpp}`; the Mac's side is in
docs/notes/lsp.md, "Over SSH".

- **The protocol** (new kinds, so a host from before them is never sent
  one: `Client::startServer` sends nothing without flag 512,
  `hostRunsServers`): LspStart {term: the server's id, a renderer-made id
  as a terminal's, window, json: `ServerRequest` {key, commands (each a
  command line in words, tried in order), allowed (the folder's answer),
  fileDir}}; LspInput {term, bytes}; LspStop {term}; LspStarted {term, v:
  pid, json: `startedJson` {argv, command, verdict, file,
  initializationOptions, settings}}; LspOutput {term, bytes: its standard
  output as read, 64 KB at most a message, framed by the renderer's
  `Lsp::Reader`}; LspExited {term, flag: wait status (-1), name: "missing",
  "waits", "failed", "busy" when it never started, json {stderr (its last
  4 KB), tried, file}}; LspFiles {window, json {changes: [[path, type]]}}.
  The JSON-RPC is relayed as bytes, not parsed by the host. Only from an
  app's window (`refusedFromViewer`'s default refuses a reader's and a
  guest's). The renderer's LspInput and LspStop go through the outbox
  (`queue` + `pump`), behind an edit in flight and a save, so a didSave
  reaches a server after the host wrote the file.
- **The plan** (`planServer`, on the host's thread: a few stats): the
  first command whose program is found on the host's PATH (its own
  environment, `ownEnv_`, else the process's) or the usual folders
  (`serverSearchDirs`: an ssh command's PATH lacks ~/.profile's); for rust
  and typescript `Lsp::checkProjectCode` on the host's disk with the
  window's `allowed` (and `ownTypescript` with the host's tsserver); the
  environment with PATH the program's folder first. Started with
  `ServerProcess` (posix_spawn, its own session, signals at their
  defaults, no other descriptor, the folder as its working directory,
  non-blocking pipes), at most `kMaxServersPerRenderer` (16) a renderer.
  `mutible host` now links LspServers, LspFeatures, LspText, LspProtocol,
  LspSync and LspCompletion for the check (Makefile's SESSION_HOST_SRC).
- **The loop**: `pollSet` gives each server's stdout, stderr and (while
  bytes wait) stdin with `PollFd::server` 1, 3 and 2; `serverReady` reads
  (64 KB a turn, as a pty's) or flushes; `serversTick` (from `tick`) reaps
  a server whose output ended (and one asked to stop), sends what it wrote
  last and LspExited, and signals one asked to stop (SIGTERM after
  `kServerGraceMs`, SIGKILL after `kServerKillMs`, to its group), waking
  every 50 ms while any is ending.
- **Lifetime**: a server is its renderer's: LspStop, WindowClose of the
  window its request named, and the renderer's disconnect stop it. A drop
  therefore ends it; the window starts it again once connected
  (`remoteHostReconnected`), which reopens its documents. Re-attaching a
  live server across a drop would need the messages lost in the drop
  replayed both ways (the client's document versions and copies), so it is
  not done.
- **Watched files** (`serversDiskChanged`, after `diskChanged`): while a
  server runs, each batch's folders that the watch filter takes are listed
  and compared with what they held (`FolderStamps`: names, lstat times and
  sizes; the folder and the open documents' folders remembered when the
  first server starts, so the first change there is compared; a folder
  never seen reports what changed since that start as Changed), `.git`
  and node_modules packages left out, and sent as LspFiles to each
  renderer with a server, those under its window's folder.
- **Words** (`serversTooOldText`, `serverMissingText`, `serversLostText`,
  `serverExitText`) are shared with GTK.
- **For GTK**: done, see "The GTK window over SSH, language servers"
  below; docs/notes/lsp.md, "Over SSH".
- **Checks.** `hostlsp:request`, `:find` (the search folders' order, nvm's
  newest first, a ~/ path), `:plan` (the first command found, what was
  looked for, the environment's PATH, rust-analyzer restricted, waiting on
  a cargo configuration, free once allowed, a second server never held
  back), `:stamps` (made, changed, gone, a file turned folder, a folder
  never seen, a folder gone, a real folder), `:words` (and the status line
  naming the host, and processId null), `:process` (cat's bytes both ways
  and its end, stderr kept, a group signalled, a program not there),
  `:wire` (through the encoding: started on the second command, bytes both
  ways, LspFiles for a file made after it started, stopped with status 0,
  "missing" with what was looked for, a guest and a reader refused, a
  disconnect ending it, a lost host telling "lost", nothing sent before the
  Welcome). GUI: remote_ssh's language server block. Not run here: CI runs
  it.

### LaTeX typeset by the host (the preview over SSH, slice 1: core only)

A window over SSH previews a .tex file that is on the host's disk, so the
host typesets it there with its own tectonic and the window gets the PDF and
the SyncTeX file back. `SessionTypeset.{h,cpp}`; core only (2026-11-28):
GTK's preview using it is slice 2 (HANDOFF 179), the Mac's after it
("The Mac's side" below); the managed download there is slice 3.

- **The request** (the style of FsRead's "format"): `FsRead {window, json:
  {"op": "typeset", "doc", "view", "gen", "timeout"}}` -> `FsData {json:
  {"op": "typeset", "view", "gen", "ok", "missing", "superseded",
  "stopped", "error", "log", "status", "scratch", "stem", "pdf", "synctex",
  "transcript"}, bytes: PDF + SyncTeX + TeX's transcript}` (the sizes in the
  json; one answer, as a formatter's), or `{"error", "reason"}` not run
  (`readonly`: only an app's window, `nodoc`, `unsaved`: the document has no
  file on the host, `args`, `busy`). `doc` is the held document: the text
  typeset is the host's copy, unsaved edits included (the client queues the
  request behind its edits). `view` is the window's key for one preview
  (the local preview's `<view>`), `gen` is echoed. `{"op": "typesetStop",
  "view"}` is answered by nothing. Welcome flag **8192**, `kHostTypesets`
  (`Client::hostTypesets()`); an old host has no flag and a client sends
  nothing (`requestTypeset` returns 0).
- **On the host**: the hidden sibling `.<name>.<pid>-<view>.mutible.tex`
  (`LatexScratch::siblingName`, the pid the host's, the view a number the
  host gives each (renderer, key)) is written beside the file, so `\input`,
  `\includegraphics` and `.bib` resolve; its `sibling.record` goes first into
  the preview's work folder, `$TMPDIR/mutible-host-latex-<uid>/<16 hex of the
  path's SHA-256>-<pid>-<start>-<view>` (mode 0700, owner checked). tectonic
  is run with the apps' arguments, `--untrusted --synctex --keep-logs
  --chatter minimal --color never --outdir <work folder> <sibling>`, in the
  file's folder, the host's environment, in a group of its own (SIGTERM, then
  SIGKILL a second later: `runProgram`, which gained a `stopWhen` predicate).
  Its limit is the apps' five minutes (`kTypesetSeconds`); the request's
  `timeout` can only lower it (the checks use one second). The PDF is capped
  at 64 MB with a clear error. stdout and stderr come back as `log`, stdout
  first (the apps merge them; the host's pipes are separate).
- **One run at a time per preview, the newest wins.** `TypesetPreviews`
  (host thread) keeps a `TypesetSlot` per (renderer, view): `latest` is the
  newest run's number, `run` a mutex. A new request bumps `latest`, so the
  run in flight stops (it polls the predicate every 50 ms) and answers
  `superseded`; the new worker takes the mutex only when the old one has
  cleaned up, which matters because both write the same sibling name.
- **The sibling never lingers.** It and the work folder are removed (a
  destructor, through a descriptor of the folder so a rename does not
  strand it): when the run ends, ok or not; when a newer run replaces it;
  by `typesetStop`; when this window closes the document (`onClose`); when
  its renderer goes (`disconnect`: `stopAll` and the workers' `cancelAll`);
  when the host ends (`~ReadWorkers` cancels and joins the workers). After a
  crash, `Host`'s constructor calls `sweepTypesetFolders`: folders whose
  owner pid is gone (`ownerGone`) are removed, and the sibling their record
  names only while it is still exactly the bytes recorded and has a preview
  copy's name (`LatexScratch::decide`); a folder of a live process is left.
  The outputs are read into the answer before the folder goes, so nothing
  stays at idle: a stop answers `stopped` ("The preview was closed.") to
  its own request, after the files are gone.
- **tectonic there**: `MUTIBLE_TECTONIC` (the host's environment, else the
  process's), the managed folder (`$XDG_DATA_HOME/mutible/bin/tectonic`,
  `~/.local/share/...`; on a Mac host `~/Library/Application
  Support/Mutible/bin/tectonic`), then PATH and the usual folders
  (`serverSearchDirs`, as formatters). Missing: `{"missing": true, "error":
  "tectonic is not installed on <host>. Looked for it in MUTIBLE_TECTONIC
  (...), <managed path>, PATH and the usual folders."}`; no download offer
  (slice 3).
- **What an app calls, in order**: `client.hostTypesets()` (else
  `typesetTooOldText(host)`); `req = client.requestTypeset(doc, window,
  view, gen)` when its debounce fires (0 means not sent); on its wake and
  `dispatch()`, `client.typesetAnswer(req, &reply)` (false until the
  answer is there; a lost connection never answers: `typesetLostText`);
  drop a reply whose `gen` is not its newest or that is `superseded`;
  `reply.missing` shows `reply.error` (the install offer is slice 3);
  `!reply.ok` shows `reply.error` and `reply.log`; on `ok`,
  `writeTypesetFiles(reply, workFolder, withTranscript, &files, &err)`
  writes `<stem>.pdf`, `<stem>.synctex.gz` (and `.log`) the names a local
  typeset leaves, `reply.scratch` being the host's sibling path that
  SyncTeX's input lines name (the app maps it to its own tab's file: it is
  beside the document, `.name.pid-view.mutible.tex`), `reply.transcript`
  TeX's own log for the problems list. `client.stopTypeset(view)` when the
  preview or its tab closes (the host does it too on DocClose and
  disconnect; send it anyway for a preview closed with its document still
  open).
- **The GTK side (slice 2, HANDOFF 179)**: `Link::typesetAsync(doc, view,
  gen, done)` (the answer pumped with the other reads; `done(false, {})`
  when the link is lost first) and `Link::hostTypesets()`;
  `LatexPreview::RemoteHost` (Latex.h) is what `Editor::makeLatex` gives a
  remote window's preview: `unavailable()` (too old, lost), `typeset`,
  `stop`, `read`. The view is the preview's instance number. One run at a
  time as locally (a change during a run queues one more); the host's
  `superseded` and `stopped` are dropped. Check: `remote_ssh`'s LaTeX block
  (a stand-in tectonic that records the sibling's text, the folder's
  listing and its working folder; typing, a failing run, a slow run
  stopped by switching the preview off and by closing the tab, the link
  dropped and reconnected, a host with no tectonic).
- **The Mac's side** (2026-11-28; GTK's is HANDOFF 179): `Link::typeset(doc,
  view, gen, done)` and `stopTypeset(view)` (mac/src/SessionLink.h), the
  answers pumped in `dispatch()` beside git's and every one still waiting
  answered with `answered == false` once the host is gone or the link is
  let go of; `Link::typesets()` is `hostTypesets()` on a live link.
  `latexHost:forTab:` (EditorController+Remote.mm) gives the tab's
  `LatexView` an `MCLatexHost` (Latex.h): `connected`, `typesets`,
  `typeset`, `stop`, `read`, each looking the tab's document and its link
  up when called (Reconnect changes both). The view is the preview's
  number (`LatexScratch::Owner`'s). The preview's side is in
  docs/notes/latex.md ("Over SSH the host typesets"). Check:
  `remote_ssh`'s LaTeX block (a stand-in tectonic in the host's
  environment that records the sibling's text, the folder's listing, its
  working folder, its arguments and its output folder; the PDF shown,
  forward search to the document and to an input, an input's click read
  through the host, typing, a failing run's error on its line, a slow run
  stopped by switching the preview off and by closing the tab with
  nothing left there, a host without flag 8192 (its `typesets` swapped),
  a host with no tectonic, skipped when this Mac has one where the host
  would look).
- **The install (slice 3, HANDOFF 180)**: when tectonic is missing the host
  can fetch the pinned release itself. `FsRead {"op": "typesetInstall"}`
  (same flag 8192, an app's window only; no new bit, 8192 being
  unreleased), answered `{"op": "typesetInstall", "ok": true, "path",
  "version"}` or `{"error", "reason"}`, the reasons `readonly`, `busy`,
  `nopin`, `nopath`, `nocurl`, `download`, `checksum`, `unpack`, `write`,
  `stopped`. The pins are core (`tectonicPins()` in `SessionTypeset.h`:
  0.17.0 for x86_64 and aarch64 Linux musl and x86_64 and aarch64 Apple
  Darwin; GTK's `Latex.cpp` reads the core's, and since 2026-11-28 so does
  the Mac's `Latex.mm` (`hostTectonicPin()`), whose own copy was deleted
  once its values were checked equal: the one table).
  `installTectonic` (a worker, one at a time process-wide, the second
  answered `busy`): that machine's `curl -fsSL --proto =https` (else
  `wget -q --https-only`; `tectonicFetchCommand`, no shell, `nocurl` when
  neither is there) into `.tectonic-install-XXXXXX` in the managed folder,
  the archive's SHA-256 against the pin (`checksum`: thrown away), that
  machine's `tar -xzf archive -C <staging> tectonic`, a plain file only,
  chmod 0755, `rename` onto `<managed folder>/tectonic`; the staging folder
  goes whatever happens, so nothing partial stays. For checks,
  `MUTIBLE_TECTONIC_DOWNLOAD=file://<archive>` replaces the download and
  `MUTIBLE_TECTONIC_DOWNLOAD_SHA256` (honoured only with it) replaces the
  hash the stand-in is held to; any other value of the first is ignored.
  A `missing` typeset answer now also carries `canInstall` (the host has a
  pin for its system and a managed folder), `version` and `installPath`
  (`TypesetReply::canInstall`, `installVersion`, `installPath`).
  **What an app calls**: on `reply.missing && reply.canInstall`, show the
  offer naming the machine, the version and `installPath`'s folder; on the
  user's yes `req = client.requestTypesetInstall()` (0 means not sent); on
  `dispatch()`, `client.typesetInstallAnswer(req, &r)` (false until it is
  there, a minute or more on a slow network; a lost connection never
  answers); `r.ok` then `requestTypeset` again; else show `r.error` (the
  host's own words) and keep the offer. The existing calls are unchanged.
  GTK: `Link::typesetInstallAsync(done)`, `RemoteHost::install`,
  `LatexPreview::showRemoteMissing` (the log page's offer: the same words
  as the local one, plus the machine, "tectonic 0.17.0" and the folder
  there; the bar's button reads "Download tectonic on <host>…" and is the
  consent, as the local "Download…" is), `downloadRemote`,
  `finishRemoteInstall` (a typeset asked while it runs waits for it).
  Checks: core `hosttypeset:install` (the pins, the fetch command, the
  stand-in archive installed at the managed path with mode 0755 and found
  by `findTectonic`, a wrong hash, an archive without tectonic, a file that
  is no archive and a missing one each refused with nothing left, a guest
  refused, a second request answered `busy` while a `tar` stand-in waits)
  and `remote_ssh`'s last LaTeX block (the offer, a first press with the
  archive gone showing the host's reason, a second installing into the
  scratch XDG data folder and the preview typesetting with it). A real
  download from GitHub is never made by a check.
  **The Mac** (2026-11-28): `Link::typesetInstall(done)` (mac/src/
  SessionLink.h; answered in `pumpTypesets` with the typesets, and with
  `answered == false` once the host is gone or the link let go of),
  `MCLatexHost::install` (Latex.h, made by `latexHost:forTab:`), and
  `LatexView`'s `showHostMissing:`, `installOnHost` (the button's press,
  the only caller) and `finishHostInstall:`, with GTK's words and
  behaviour (docs/notes/latex.md, "The Mac's window over SSH offers it").
  Check: `remote_ssh`'s last LaTeX block on the Mac; its stand-in ssh
  gives the remote a HOME of its own (the suite's home file), since a Mac
  host's managed folder is `$HOME/Library/Application Support/Mutible/
  bin`, the same as this Mac's own preview's under the harness's HOME:
  installed there, the stand-in would be every later suite's tectonic.
- **Checks**: core `hosttypeset:run` (the held text beside the file, the
  disk's untouched, the apps' arguments and the file's folder as cwd, the
  sibling there during the run and gone after, the work folder empty, the
  files written for a viewer, a failing run's log, a PDF past 64 MB, a
  guest and an unknown document refused, a newer run superseding a looping
  one whose group dies, the time limit, and stop, document close and
  disconnect each removing sibling and folder), `:missing` (what was looked
  for, the managed folder and PATH finding it), `:sweep` (a dead owner's
  sibling removed, one whose bytes changed left, a user's file left, a live
  owner's left), `:old` (no flag, nothing sent). The tectonic is a script;
  the real one is never run.
- **Traps.** The sibling's name is the same for every run of a preview, so
  a newer run must wait for the older one's cleanup (the slot's mutex) or
  the old run's removal deletes the new input. The host's workers answer a
  cancelled run after removing its files, never before. A repository shows
  the sibling for the length of the run; a SIGKILLed host leaves it until
  the next host starts.

### Still to do

- **Stage 8, after the fourth slice** (in order of value): open clean tabs following the remote
  disk (the host leaves a document an app's window holds to the window,
  which has no stamps of a remote file); the host's listing carrying
  sizes, dates and the execute bit for the tree's columns and icons;
  connecting off the main thread with a progress line; the GTK port asking
  for the remote's integration (the host side is in, "The remote's own
  integration"); an HTML page over SSH (the LaTeX
  preview is in, "LaTeX typeset by the host", with the download of a missing tectonic there; viewers for pictures, PDFs, media, SQLite and Quick
  Look are in, "Viewers over SSH"); a new window over SSH taking up what a crashed
  app, or a window closed while disconnected, left on the lasting host
  (closing a connected window closes what it had there, but those leave it
  until the idle time, or for good while it is unsaved or running); the first connection and Reconnect off the main
  thread too (only the automatic tries are); then the rest of stage 9 (git with fetch, pull and push, language servers, formatters, the review pages and line history are in: "Git over SSH", "Fetch, pull and push over SSH", "Formatters over SSH", "Language servers over SSH" and "The review pages over SSH" above; agents)
  and the parts left out above (ports for the browser pane, Finder drags,
  Quick Look).
- **Stage 7, after the watching, the Mac's and GTK's saves, Quick Open and
  Find in Folder, and the page's New File, Save As and Replace** (in order
  of value): the windows hearing the host's watching instead of their own
  streams ("The host watches the disk", what could move); GTK's page
  without New File and Save As (its `SessionBrowser.cpp` would give
  `Options::newFile` and `saveAs` as the Mac's do; Replace already works
  there, on the host); the page closing a headless host's documents (a
  page's untitled document with text stays until it is saved or the host
  ends); a page's Replace taking out one match of several on a line; the
  listings FsChanged carries, a file's read and the write (a save's, a
  replace's open documents) on a worker rather than the host's thread.
- Lines are re-sent whole per edit; a long line typed into from a browser
  wants character splices.
- No snapshot or patch messages exist yet: the view polls the host's state
  every half second for tabs and documents (terminal sizes come with
  `TermShell`).
- Several carets, folding, find, completion and the rest of the editor
  are the Mac's and GTK's, not the page's; so is reordering tabs, which
  waits for the host to decide tabs (stage 6's note). Closing goes to the
  window (R7), not the host.
- Mac terminals opened before the setting is on are the app's own.
- Typing the session had not confirmed when the connection drops is lost
  (the page says so); it is not resent on reconnecting.
- A headless host's page cannot open text files (no window
  decides tabs); it shows pictures, PDFs, media, HTML, tables, notebooks
  and databases (R3), and a LaTeX document's text, saying the window's
  own page shows its pages (it typesets nothing). Source Control, the
  review of uncommitted changes (R3's fourth slice), and the window's
  open commit and worktree pages with every review's pictures (its last
  slice) are in; the page does not follow the window to a review page.

#### The GTK window over SSH, opening a file without waiting (2026-11-21, fourth slice)

`Editor::loadInto` on a remote link no longer calls `Link::readText` (the
main thread waiting up to 20 s a piece). It calls `Document::beginLoading`,
the large-file path's loading state: the tab is there at once showing
"Opening...", typing and saving are off (`loading()`), and
`Editor::documentLoaded` finishes it (the caret and scroll restore, the
preview choice, or the same "Could not open" and "Larger than..." messages).
Every caller that reads a file (the tree, Quick Open, Find in Folder rows,
the command line's file, a reopened closed tab, a session's unread tab shown,
the other group's mirror) goes through `loadInto`, so all of them are async,
and each already handled a loading tab for large files.

- **How.** `Link::readTextAsync(path, stop, done)` asks FsRead "read" pieces
  one after another, each the next from the previous one's answer (so from
  `dispatch()`, never inside a call), through `readBytesAsync` (slice 2's
  `readAsync` drops the bytes of an answer; this one hands them over). `done`
  gets the bytes, or `ok` false (lost link, error, past 64 MB). Then the
  worker the local large-file load already has decodes
  (`FolderSearch::decodeFileText`), validates UTF-8, counts, and lexes, so
  none of that is on the main thread either; the pieces go into the buffer
  in the main loop's idle slices as before. `Link` is now
  `enable_shared_from_this` (the chain holds a weak pointer, so a link that
  goes ends it with a failure).
- **Closing a loading tab** sets the load's `stop` flag (`cancelLoading`): the
  chain asks nothing more and ignores the answer in flight.
- **Traps.** A remote document's `beginLoading` must not `stat` the path: it
  is the other machine's, and a file of that name may exist here. A
  reconnect while a file loads fails the read (the old link answers every
  waiting read with failure) and the tab says "Could not open"; opening it
  again works.
- **Checked** (`remote_ssh`): a 10 MB remote file's tab is loading when
  `openFile` returns, a tick every 2 ms on the main loop keeps running with
  the longest gap far under the old blocking read's stall (numbers in the
  commit), the text equals the file, a tab closed while loading is safe, and
  a file that is not text says so as before.

#### The GTK window over SSH, an address an open window's folder holds (2026-11-21, fifth slice)

The Mac's #327 (90ddcf40) on GTK. `openRemoteAddress` (main.cpp), before it
connects anything, asks each open remote window that is not dead or lost
whether its folder holds the address: the address's machine key
(`Shared::sshMachineKey`, now `Link::machine()`) must be the link's, then the
window's host answers `Link::locate` (FsRead "locate", `Shared::locateInFolder`;
a blocking `settle`, 5 s at most, as the Mac's). A file inside goes to the
innermost such window (longest folder): opened through its host
(`openFileCb`), a file not there yet in an existing folder as an empty
untitled tab (`addUntitled`, as New File), the window's own folder brings it
forward. A folder below a window's, another machine, a file outside, a host
too old to answer, or a lost link falls through to `connectRemote` as before
(a new window on the file's folder, or the window already on that link). The
path in the tab is as the host resolved it (a link, "..", `~`), spelled under
the window's folder.

- **Trap.** The locate is a wait on the host inside the command line's
  handler, so it runs before `g_application_hold` and returns without
  connecting; a window whose host does not answer costs its 5 s before the
  next window is asked.
- **Checked** (`remote_ssh`, 133 checks): util.c's address opens as a tab of
  the open window, no new window and no new ssh run; main.c through a link
  to the folder and by ".." lands on its tab under the folder's own name; the
  folder's address and the link's bring the window forward and open nothing;
  src/fresh.txt, not there yet, an empty untitled tab saved by the host;
  `ssh://other/...` and a file outside the folder each a window of their own,
  closed with their host. The new file's tab counts as dirty on GTK (as New
  File's), unlike the Mac's.

#### The GTK window over SSH, Replace All through the host (2026-11-21, sixth slice)

Replace All in a window over SSH is the host's "replace" op (FsRead; the
browser page's `Server::onReplace`), no src/ change. `SearchPanel::
replaceAllOnHost` sends what the page sends: the query and its toggles, the
replacement, `hidden` true (as the search read them), and for each file the
rows the search showed, `{line, text, count, on}`, in the search's order.
The host checks every file against all its rows, so the rows dismissed since
the search (kept in `hostDismissed_`, GTK drops them from `hits_`) go as
`on:false`. A file whose tab holds changes the host
lacks (`holdOf`, as the local Replace All) is not sent. The question and its words are
the local one's ("Replace 2 matches in 2 files?", "Each becomes ... the
others are written to disk. Left alone, since their tabs have unsaved
changes: x."); its counts are the rows' (a file the search truncated is
checked by the host against rows it was not sent: left alone and said).

- **The host's side.** `Host::onReplace` edits each document it holds with no
  unsaved changes as one host step (a window's tab for it shows the new text
  through the normal edit path, unsaved, undone there), skips a dirty one
  (`unsaved`), and gives the other files to a worker, which rewrites them with
  the save rules (encoding, stamp checked, atomically). The answer
  (`replaced`, `files`, `edited`, `editedMatches`, `skipped[{why}]`, `error`)
  becomes the status: "Replaced 2 matches in 2 files (1 open in tabs,
  unsaved). Left alone, with unsaved changes: fresh.c. Now ...", the host's
  own `why` sentences after "Left alone:".
- **Where.** `Link::replace` (`Client::requestReplace`, a stream like search),
  `RemoteWorkspace::replace`, `SearchPanel::setHostReplace`. Without it (a
  host whose Welcome lacks flag 16, `hostWritesForPages`: every host of this
  tree sets it) or a lost link, the status line refuses with a note.
- **Traps.** A host without Welcome flag 2048 ignores Preserve Case
  (`searchOptions`) and replaces every match of a row's line, so a client
  refuses both with a note unless `Client::hostReplacesOne()` (below).
- **Checked** (`remote_ssh`): a panel without the op refuses; with it, util.c
  (closed) is rewritten on disk, main.c's clean tab shows the new text unsaved
  with the disk as it was, fresh.c's tab with a typed change is left alone
  and named, and the question and the status are in the words above.

#### Preserve Case and one match through the host (2026-11-22, Welcome flag 2048)

Replace in Folder's two refusals over SSH (the host ignored Preserve Case and
replaced a row's whole line) are gone for a host that says it can.

- **Protocol.** The "replace" request's `preserveCase` (bool, the same
  spelling the local options use; read by `searchOptions`, so
  `FolderSearch::replaceInText` and `TextFind`'s one `preserveCase` do the
  work for held documents and files alike). A row of a file may carry
  `byteColumn` (0-based byte of the match in the raw line,
  `ReplaceRow::only`): such a row is the only one of the request. The host
  checks the line still reads as the row showed, then replaces the match
  starting there (`FolderSearch::replaceMatchInText`, `TextFind::
  replaceOneInText`, the local Replace This Match's function); no match
  starting there, a changed line or more than one row is `ReplaceCheck::
  Changed`, reported as "changed since the search" like a stale row. A row
  without `byteColumn` and a request without `preserveCase` behave as before
  (the Mac's shape). The search rows carry `byteColumn` now (the first
  match's, the one Replace This Match replaces).
- **Flag.** Welcome flag 2048, `kHostReplacesOne` (SessionSearch.h), set in
  the Host's Welcome (SessionHost.cpp) beside 1024; `Client::hostReplacesOne()`. A client sends
  neither field without it (an older host would ignore them and replace
  wrongly). Welcome flags: 1 saves, 2 saves in an encoding, 4 watches the
  disk, 8 searches and lists on workers, 16 writes for pages, 32 hostShell
  terminal, 64 file operations, 128 shell integration, 256 git, 512 language
  servers, 1024 formatters, 2048 this, 4096 a deleted or returned file
  (see "A file gone on the host's disk", below).
- **GTK.** `Link::replacesOne`, `RemoteWorkspace::hostReplacesOne`,
  `SearchPanel::setHostReplace(replace, replacesOne)`; `replaceMatchOnHost`
  sends the row (no question, as the local one) and the answer goes through
  `hostReplaced`. A panel whose host lacks the flag keeps the two notes. A
  tab with unsaved changes is refused with a note, as Replace All names it.
- **The Mac** (2026-11-28): `Link::replacesOne` (mac/src/SessionLink.h),
  `MCRemoteWorkspace replacesOne`, and the panel's `hostReplacesOne` block
  (set in `replaceOnHost:`). With it, Replace All and Replace in This File
  send `preserveCase`, and Replace This Match (`replaceMatchOnHost:`) sends
  the row alone with its `byteColumn`, read from the host's search row; a
  tab with unsaved changes is refused with a note. Without it the two
  refusals stay, naming the host as too old. Checked in `remote_ssh` (the
  block after Replace All: the flag taken away refuses both and changes
  nothing; then Foo foo FOO becomes Bar foo FOO, then Bar bar BAR).
- **Checked.** Core `host:replace-one` (preserve case on "Foo"/"FOO", one
  match, a stale column, the old shape); `remote_ssh`'s Preserve Case block.

#### The GTK window over SSH, the connecting window (2026-11-21, seventh slice)

The Mac's #342 on GTK: `mutible ssh://host/path` shows a small window while
ssh connects and mutible starts there (Reconnect does not: see below).
The connecting itself was already off the main thread on GTK (the Welcome
polled every 20 ms, 30 s at most); what was missing was saying so and a way
to stop it.

- **The words are the Mac's** (`Shared::ConnectProgress::line`, the core's):
  "Connecting to host…", "Starting mutible on host…" (once `mutible host
  --stdio` said `kStdioStartedLine` on ssh's standard error; an older host
  skips it), "Opening <the Welcome's folder> on host…", then the window
  closes as the editor window opens; "Stopped connecting to host." after
  Cancel. The title is "host:path — mutible" (`sshLabel`, the Mac's with
  its em dash), a second line holds the address, and a spinner and Cancel
  complete it.
- **Where.** `ConnectWindow` (linux/src/ConnectWindow.{h,cpp}, a GtkWindow,
  not modal, presented once; a child of none: only the
  command line's first connect uses it). `SessionLink::connectRemote`/`reconnectRemote`
  now return the link while it connects (`Link::connecting()`, `progress()`,
  `target()`, `commandPid()`, `onProgress()`, `cancelConnecting()`; null
  when the address is bad or ssh cannot run, the live link, not connecting,
  when another window's try got there first, so no window shows for it). The
  poll already running looks at the command's stderr
  (`HostLink::stderrText`) each turn before it looks for the Welcome, so a
  Starting too short to be seen has still passed (`progress().passed`).
  `onProgress` is one listener the window sets; it is called on the main
  loop when the stage changes.
- **Cancel** (the button, Esc, the close button): `Link::cancelConnecting`
  kills ssh's process group by its pid (`HostLink::terminate`, the core's),
  lets go of the transport, and the poll lets go of the try without calling
  `done` (so the caller has nothing to say: no alert, no window, the
  registry entry gone). The command line's `g_application_hold` is released
  by the window's `cancelled` callback, since `done` would have.
- **Reconnect and the tries by themselves show no window**, as on the Mac
  (`tryAutoReconnect` says what it does in the status bar and the title; a
  window per try would pop up every half minute for four minutes). A press
  of Reconnect over SSH says "Reconnecting to <label>…" in the status bar
  and shows **Stop** beside it (`App::stopButton`, Reconnect hidden meanwhile);
  Stop and Esc in the window (a capture-phase key controller that takes Esc
  only while `App::connectingLink` is set) call `stopReconnect`:
  `cancelConnecting`, Reconnect shown again, "Stopped connecting to <label>…
  Your text is kept here; Reconnect tries again". The Mac has no Stop for a
  Reconnect; this is GTK's own addition. A failed try shows Reconnect again
  with "Could not reconnect to <label>: why"; no alert.
- **A failure** closes the window first and then shows today's alert
  ("Could not open <address>", the core's words); the Mac's alert is a sheet
  on its connecting window, which GTK has no equivalent of.
- **Traps.** `Link::cancelConnecting` can only run while `connecting()`; a
  window whose Cancel comes after the Welcome (the same turn) does nothing,
  and the editor window opens. The window object outlives its GtkWindow (the
  checks keep the shared_ptr to read its lines): `window()` is null once it
  is over, so look it up in `ConnectWindow::pending()` while it shows.
- **Checked** (`remote_ssh`; the stand-in sleeps while a flag file exists,
  after writing its pid): a first connect shows the window ("Connecting to
  standin…", its title, no editor window), Cancel leaves no window, no
  alert, no link, nothing said, ssh's pid and group gone; the same address
  again, slow, then let through: the lines were Connecting, Starting
  mutible, Opening <folder>, in that order, and the window closed when the
  editor window opened; the automatic tries after a drop (many) showed no
  window; Reconnect by the user showed none (shownCount unchanged) but the status
  text and Stop, Stop and then Esc each left the window disconnected with
  Reconnect shown and ssh's pid and group gone, and the third press
  connected.

#### The tree's file operations on the host (2026-11-21, Welcome flag 64)

A window over SSH could not rename, move, delete or make files and folders
in its tree (the local disk is not the host's). The host now does them: five
more FsRead ops, `Client::requestFileOp(window, json)` to send one,
`hostDoesFileOps()` (Welcome flag 64) to know the host has them; 0 from the
request, nothing sent, for an older host, which a renderer shows as "this
host is too old". Logic in `SessionFiles.{h,cpp}` (`doFileOp`, over real
files, tested alone), the documents in `Host::onFileOp`.

- **Requests** (paths `rel`, '/'-separated from the folder, never ""):
  `{"op": "rename", "path", "name"}` (same folder), `{"op": "move", "path",
  "to"}` (a folder, "" the session's), `{"op": "delete", "path",
  "permanent": true}`, `{"op": "newFile" | "newFolder", "path"}` (the new
  one's path; its folder must be there, no folders are made on the way).
  Queued behind the renderer's edits; the answer is one FsData through
  `readAnswer`: `{"op", "path", "ok": true, "dir", "to" (rename, move),
  "docs": [{doc, path}] (documents that followed), "gone": [doc] (delete)}`
  or `{"op", "path", "error": a sentence, "reason"}` and nothing changed.
- **No Trash in the core.** Trashing is platform code (the Mac's
  NSWorkspace, GTK's GIO), so a delete without `"permanent": true` is
  refused (`notrash`, "This host has no Trash: delete x permanently, or
  leave it."); a renderer asks its person first and sends it permanent.
  A folder goes with everything in it (`remove_all`, no link followed).
- **Refusals** (`reason`): `path` (absolute, "..", ".", empty name, NUL,
  "" for the folder itself), `outside` (a folder of the path, or the
  destination, that leads out by its real place: a link out), `missing`
  (source, folder or destination not there), `exists` (target there:
  nothing is replaced, a rename to the same name too), `name` (empty, ".",
  "..", '/', NUL, over 255 bytes), `into-itself`, `notrash`, `readonly` (a
  renderer that only reads), `failed` (the system's reason, "it is on
  another disk" for a move across disks). A link as the last name is itself
  renamed, moved or deleted, never what it points at. A file made
  between the check and the rename is never replaced: the rename is the
  system's no-replace one (Linux's renameat2 RENAME_NOREPLACE, the Mac's
  renamex_np RENAME_EXCL; EEXIST then refuses as `exists`), falling back to
  a plain rename only on a disk or kernel without it, and for a case-only
  rename of the file itself.
- **Documents follow.** Every host document whose path is the moved path or
  below it takes the new path (text, history and dirty state as they were),
  and every renderer that hears DocDirty (Hello flag 8) gets DocDirty flag 2
  with json `{"path", "from", "moved": true}` (no stamp or encodingName: the
  file was not written; a listener of `hearWrites` must tell it from a save
  by "moved"). The requester gets both, and the answer's "docs". A document
  under a deleted path is looked at again at once: an unedited or edited one
  is kept, unsaved and gone (DocDisk 2, DocDirty), as a file deleted on disk
  is; one an app's window has open is that app's to follow (it reads its own
  file), so the host leaves it. A new file or folder touches no document.
- **The tree hears** without waiting for the system's watcher: the host
  hands `diskChanged` the changed folders (the parents, and the moved folder
  below), so FsChanged with the open folders' listings goes out as for any
  change (only when the host watches).
- **For the renderers**: an untitled tab saved through the host still works
  for New File; the Mac's and GTK's tree actions go through
  `requestFileOp` when the window is over SSH and refuse otherwise as now;
  a tab whose document moved retitles from DocDirty's "moved" (the
  `path` is absolute, spelled under the folder).
- **Checked** (`hostfiles:op`, `hostfiles:refuse`, `hostfiles:docs`,
  tests/session_fileops_tests.inc): each op on a scratch folder, a reader
  refused, the tree's listing heard, every refusal above with nothing
  changed (links out, "..", names, existing targets, an old host's Welcome),
  documents following a rename and a folder move for both renderers and
  saving to the new path, delete marking them gone.

#### The GTK window over SSH, the tree's file operations (2026-11-21, seventh slice)

A GTK window over SSH whose host has Welcome flag 64
(`RemoteWorkspace::hostDoesFileOps`) does New Folder, New File, Rename,
Delete and a row dragged onto a folder through the host's `requestFileOp`
(`Link::fileOpAsync`, `RemoteWorkspace::fileOp`: answered on the main loop
as any read, never waited for). No src/ change. `overSshFileOp` (main.cpp)
sends one and shows a refusal's `error` sentence, as the host spells it, in
the status bar, changing nothing; the local actions are unchanged.

- **Rename** (the tree's name box, F2) sends `{rename, path, name}`; **move**
  a drop of a tree row on a folder, one request per row, `to` the folder's
  path from the window's folder ("" the folder itself); **New Folder** and
  **New File** the name box's name under the target folder (a new file is
  then revealed and opened, as the local one is; a host without flag 64
  keeps the untitled tab that a save makes); the new rows come from the
  host's FsChanged.
- **Delete** asks first, in Question's window with words of the local
  one's: "Delete “x” permanently?", its detail saying the machine has no
  Trash for mutible, buttons "Delete Permanently" and "Cancel"; only then
  `{delete, permanent: true}`. The row goes at once (`FileTree::removing`)
  and every tab of it or under it stays, in both groups, clean ones too:
  `forgetGone(app, path, true)` calls `Editor::pathDeleted`, which
  `Document::markGone`s each, as the Mac's `remoteDeletePath:` (2026-11-28,
  HANDOFF 175; before, `forgetGone` closed the clean ones, the local
  Trash's rule). A marked tab is titled "x (deleted)", a loaded text tab is
  unsaved (the dot, closing asks), a picture, PDF or player only marked; a
  save writes the file again through the host and clears the mark.
- **Tabs follow** two ways, whichever comes first: the answer calls
  `Editor::pathMoved(from, to, onHost)` for this window (paths under a
  renamed or moved folder too, non-text tabs too), and the host's DocDirty
  flag 2 with `"moved"` (which every renderer of the document gets, this
  window's other documents of the same file too) reaches `Document::
  hostWrote`, which takes it as a move, not a save, and calls
  `Document::movedByHost`, then `DocumentHost::documentMovedByHost`
  (Editor: `pathMoved(from, now, true)`). Either way the document is told
  its path without sending it back (`setPathFromHost`: the host has it
  already), keeps its text, history and dirty state, and a save writes the
  new name.
- **Not done.** Dropping files from another program is still refused (they
  are on this machine); several selected rows (the tree selects one);
  other windows over SSH to the same host follow through the notice only
  for text documents (their Go Back places and title do not follow); the Mac
  still refuses all of these.
- **Checked** (`remote_ssh`): each op through the stand-in, disk and tree
  rows and tabs, a refused rename (the host's sentence, nothing changed), and
  the question's Cancel.

#### The GTK window over SSH, git (2026-11-22, stage 9's first slice on GTK)

A GTK window over SSH had its Source Control, change bars and tree colors
off (slice 1: this machine's repository at that path is another one). They
are the host's now (Welcome flag 256, "Git over SSH" above), by the same
seam as the Mac's but at the thread rather than the queue.

- **The seam is the thread** (`linux/src/GitRun.{h,cpp}`): every git the
  panel, the change bars and the tree colors run goes through
  `runGitWithin` on a one-thread pool of their own. A `GitRunner`
  (`hostGitRunner(ws)`) is held by each of the three (`setHost`); their
  `post()` wraps each job in a `GitRunScope`, a thread-local the job's
  `runGitWithin` finds and hands the command to instead of spawning git.
  Their code and the core's parsing run unchanged. The runner, on that
  thread: fetch, pull, push (`Git::talksToRemote`) went through the same path from
  2026-11-22 (they were answered at once with `gitRemoteOpText` before);
  refused on the main thread (it would wait on itself);
  else an idle on the main loop asks `RemoteWorkspace::git` (`Link::gitAsync`
  over `Client::requestGit`; the answer is a `byteReads_` entry, read by
  `gitReplyFrom`) and the thread waits on a condition variable, at most the
  command's limit plus 30 seconds. No link, no host flag 256 (`gitTooOldText`)
  and a lost connection (`gitLostText`; `Link::failPending` answers the
  waiting ones) come back as status -1 with the sentence, which the panel
  shows as its error line. Never run on the main thread: a window's other
  git callers (below) still run this machine's git.
- **The window** (main.cpp `makeGitPanel`, the tree colors where the tree is
  made): the panel gets `setHost` and the root the host spells, the gutter
  `setHost`, the tree colors `setHost` before `setRoot` (no realpath here).
  `RemoteWorkspace::onGit` (FsChanged's `"git": true`, `gitNotices`) has the
  panel `refresh()`, the bars `refreshSoon()` and the colors `lookSoon()`;
  Reconnect calls it too. Nothing is watched on this disk (the panel's
  `watch`, the gutter's and the colors' `GitDirWatch`, off).
- **What differs.** (Review Changes and the commit pages were refused in
  this slice and are routed in the next one, below.) Discard, one row, several, the menu bar's and a
  hunk's, use `GitUi::discardBatchPlanOverSsh`, `discardPlanOverSsh`,
  `hunkPlanOverSsh`: `keepCopyArgs` first, the object named in the words
  (`keptCopiesText`), nothing for Undo Discard; an untracked file is
  refused. Fetch, pull, push, Sync and autofetch ran through the host
  from 2026-11-22 (they said `gitRemoteOpText` before). The gutter's `sourceOverSshFor` takes the file's path
  in its repository from `rev-parse --show-prefix`, asks the index entry at
  every look and reads the blob again only when its object changed.
- **Refused, not routed** (this slice; the next one routes the pages and
  comparisons): `mutible diff`, the agents' worktrees (none made) and
  Apply to Main. A host too old for flag 256 (`gitTooOldText`) could not
  be made by the stand-in: remote_ssh checks the no-host answer
  (`gitLostText`) and Push's, not that one.
- **Checks.** remote_ssh's git block (a window on a repository of its own
  through the stand-in; `gitRuns` and `gitNotices` counted, since the
  stand-in's folder is this machine's and a git run here would pass the
  same checks): the panel lists a modified file, no Review Changes, the
  branch and the tree's change count, a change bar, a row's diff, stage and
  commit (the commit read from the repository's log on disk), a change made
  there listed by the host's notice, an untracked discard refused, a
  discard keeping its copy as an object `git cat-file -p` shows, fetch, pull
  and push refused with nothing sent, a graph row showing the host's `git show`
  and no page, Review Changes and Compare refused with their notes and
  nothing opened, and a runner without a host.

#### The GTK window over SSH, the review pages and comparisons (2026-11-22, stage 9's second slice on GTK)

Review Changes, a commit's review page and a revision's comparison are the
host's now, not refused. No new request: the same FsRead "git" and "read".

- **The pages' git** is the panel's: `ChangeReviewPage::reload` and every
  action run through `GitPanel::runOnGitThread`, which is `post()`, so they
  already sit in the panel's `GitRunScope` and the core's `readUncommitted`
  and `readCommit` ask the host for `ls-files`, `cat-file --batch`, `diff`
  and `show` without a line changed. The panel shows its Review Changes
  button and sets `onReview`/`onReviewCommit` over SSH too. Stage and
  Unstage (a block, a line, a file) are git only and work as locally.
- **The work tree's bytes** (the changed files, a conflict's file) are not
  git: `GitRunner` (GitRun.h) is now a `std::function` with a `readFile`,
  `hostGitRunner`'s, which asks `RemoteWorkspace::readFile`
  (`Link::readTextAsync`) from an idle and waits on the git thread;
  `hostWorkReader()` gives the thread's. The page hands it to the core as
  `ChangeReview::ImageReading::readWork` (src/ChangeReviewRead.h, the one
  src change: the three-line `workFile` in ChangeReviewRead.cpp; core test
  `review-read:host-work-tree`), which `readUncommitted` uses instead of
  `readFileStable`. The Mac can set the same hook from its
  `MCGitRunnerQueue`.
- **Discard of a block or lines and the conflict choices** (item 172) write
  the host's work tree with `git apply` of one whole-file patch from the
  file as the page read it (`x.workBytes`) to the new text
  (`ChangeReview::workPatch`, `writeWorkOnHost`, `discardTextOnHost`, core
  test `review-read:git`): git refuses it when the file moved since (every
  old line is in the patch), which is the stale check, and writes it there,
  so a clean tab of the file takes the host's text at once (`Editor::followHostFile`: a GTK tab over SSH does not follow the host's disk by itself; the page's `workWritten` hook). Discard asks
  with the no-Trash words, first keeps the file as it is as a git object
  there (`keepCopyArgs`) and names it in the page's message; no Undo
  Discard. A text with a NUL (UTF-16) or a name with a quote is refused. A
  tab with unsaved text is refused as locally.
- **Still refused on the page** (a note on the page's message line): the
  worktree page (Apply to Main, not made over SSH). Mark Resolved is git
  only and works.
- **Comparisons** (`Editor::openComparison`): over SSH the thread runs in
  `GitRunScope(hostGitRunner(remoteWs_))`; `sideText` then reads a file side
  through `hostWorkReader()` and a revision side with `rev-parse
  --show-toplevel` and `show rev:path` in the host's folder (no realpath).
  The review page's Side by Side carries its texts and shows as locally. An
  agent's proposed change (`decisionPrompt`) stays refused, as does `mutible
  diff` (it reads this computer's files). GTK has no Compare with a Revision
  command or line history: remake of a recorded comparison
  (`Editor::remakeComparison`) is the revision path, and what remote_ssh
  checks. Session restore of pages stays off over SSH (no session there).
- **Checks.** remote_ssh's git block: Review Changes opens the page with the
  modified file and its host-read text (`gitRuns` rises), a row opens the
  page, Stage on a block stages it there (`git diff --cached` on disk), a
  graph row opens the commit's page with its files, a comparison with the
  first commit's text and the work tree's, an agent's decision refused.

#### The GTK window over SSH, language servers (2026-11-22, stage 9's second slice on GTK)

The Mac's #358 on GTK (Welcome flag 512). A GTK window over SSH had no
language server (slice 1 left the session unobserved: this machine's clangd
on the host's paths would read another folder). Its host runs them now, with
no change in `src/`: the seam is the transport, as on the Mac.

- **The transport** (`linux/src/LspRemote.{h,cpp}`, `Server::startRemote` in
  `LspProcess.cpp`): `lspgtk::RemoteHost` is the window's host as the place
  its servers run, made by `RemoteHost::make` (its files listener holds it
  weakly, which a constructor cannot) on the window's link and its session
  window's id (`Link::hostWindowId` names the host's own). A remote `Server`
  has no process: its `Lsp::Client` writes go out as `LspInput`
  (`Client::serverInput`, behind the window's edits and saves, so a didSave
  follows the host's write), `LspOutput` goes into `client_->receive` on the
  main thread, `closeInput` is `LspStop` (the host closes its input, SIGTERM
  after 2 s, SIGKILL after 3; the session's own 2 s timer only closes the
  input), `pid()` is the other machine's (shown, never signalled) and a
  remote server is not in `gServers` (`LspTerminateAllServers`,
  `LspRunningServerCount`). `Link::runsServers()` and
  `Link::addFilesListener` (`Client::hearFiles`, one listener per client
  fanned out) are the link's two additions; the files notice is deferred a
  turn of the loop (it comes inside a dispatch, which a wait can run in the
  middle of anything).
- **Where the host is given (the Mac's #358 trap).** The Mac gave it before
  the window's `LspSession` existed, so the host went to nobody and no
  server started. Here `newWindow` makes the session first, then calls
  `useRemoteHost(link, sessionWindowId)`, and only then
  `Editor::setObserver(lsp)`, which is what makes the session hear of the
  first file: no document reaches a session without its host. A session
  that already had servers (none should) stops them and starts the file's
  again. Reconnect (`reconnectWindow`, after `remoteWs->attachLink`) calls
  `remoteHostReconnected`: the stale servers stopped, the notes and the
  not-installed marks forgotten, the file on show started again through the
  new link, which opens every tab's file on it anew.
- **Starting** (`LspSessionRemote.cpp`, `launchRemoteServer` from
  `launchServer`): the settings' commands (or the defaults) go as a
  `ServerRequest`, unresolved; nothing is looked for on this machine (no
  program, Python interpreter, Ruff rule, compile flags, install offer).
  `serverForKey` wires the same callbacks and, for a remote server, waits
  to `initialize` until `onStarted` (`remoteServerStarted`: what the host
  found, the project-code verdict as initializationOptions and settings,
  `initialize(root, 0)`: processId null). A refusal ends the server with its
  why (`Server::refusal`, in `serverExited`'s note): "missing" names the
  host and the programs looked for (no install bar: `notInstalled_` is not
  set; asked again after 30 s, on the window becoming active), "waits"
  keeps the file that decided for the bar's question, "lost" (the drop)
  says the connection, anything else says it did not start with the end of
  its stderr. A host without flag 512 gets `serversTooOldText` and no
  server; a lost one `serversLostText`.
- **Consent per host and folder.** `LspSession::consentRoot()` is the
  link's `machine() + folder()` (`ssh://standin/home/me/proj`) for a remote
  window, and `FolderConsent::keyFor` keeps an `ssh://` key as it is, so an
  answer never applies to a folder of this machine's with the same path.
  The bar (`ConsentBar`'s host root), Ask Again About This Folder's Tools
  and the session read it through `consentRootOf` in main.cpp; the request's
  `allowed` carries the answer and the host checks the folder's code on its
  own disk. The Python environment question is never asked (the server
  finds its own there).
- **Files changed there.** `updateFileWatcher` makes no inotify watch
  (`watchedFolders()` is empty); the host's `LspFiles` go to
  `filesChangedOnDisk` as a batch matched on the main thread.
- **Workspace edits to files no tab holds** (stage 9, third slice): the file
  is read through the host (`Link::readText`, waiting, as the Mac's
  `languageServerDiskText`; `Editor::readHostTextForEdit`), the text kept in
  `preread_` so `loadInto` makes the tab with it at once (no "Opening"
  tab to wait for), then the edit is applied as for a local file: a kept tab,
  one undo step, nothing saved (a save is the host's write). `applyEdit`
  forgets what was read when it ends, however it ends.
- **URIs.** A remote window's document URIs and the paths read from the
  server's URIs (`lspui::uriOf(path, remote)`, `canonicalUri`,
  `LspSession::realOf`) are never run through this machine's `realpath`: a
  link that exists only here at a remote file's path is not followed.
- **Not done.** Each flush of a document's edits settles its host copy (one
  round trip; the Mac follows the storage instead). Go to Definition outside
  the folder (the host reads only inside it) is not looked at. A host that
  is too old (no flag 512) could not be made by the stand-in.
- **Checks.** remote_ssh's language server block (see its header):
  a window on a folder of its own through the stand-in, a scripted server
  (`build/fakelsp`) as lsp.fakelang for `.fk` files and another as
  lsp.rust. Its parent is not the app, the app runs no server of its own
  (`LspRunningServerCount() == 0`), initialize carries the remote's
  rootUri and a null processId, the diagnostics, completion through the
  host, didSave after the host's write, Go to Definition opening util.fk
  through the host, a file made there reaching the watchers (no inotify),
  restricted Rust, the bar's Allow kept for `ssh://standin<folder>` and not
  the folder here, the server started again by the host with its defaults,
  and both servers gone with the window.

#### The GTK window over SSH, formatters, fetch, pull and push (2026-11-22, stage 9's third slice on GTK)

The Mac's #361 on GTK, with no change in `src/`.

- **Fetch, pull, push, Sync, autofetch.** `hostGitRunner` no longer refuses
  `Git::talksToRemote` commands; `GitVerbs.cpp`'s `runSync` and
  `autoFetchTickAt` no longer stop over SSH. The host's allow-list takes them
  as `syncPlan` writes them and runs them with its own credentials, in a
  session of its own, with no prompt (`GIT_TERMINAL_PROMPT=0`, ssh in batch
  mode). A failure that wanted a credential says
  `Shared::gitCredentialsText`. The thread waits the command's limit plus 30
  s, the host stops git at its own; the main loop is never held.
- **Formatters.** `SessionLink::Link::runsFormatters` / `formatAsync` (flag
  1024), `FormatRunner::fromHost`, `Formatting::Host::remoteFormat` (see
  formatting.md, "Over SSH on GTK"). Consent per host and folder
  (`consentRoot()`); no format on save offer in a remote window.
- **Checks.** remote_ssh: fetch, pull and push against a bare repository
  on the stand-in's disk (the host has the commit, the other clone's commit
  arrives by Fetch and Pull), a force, a deletion, a refspec with + and a URL
  refused in the host's sentences, an origin whose ssh refuses the key says
  the credentials sentence at once; and the formatter block (Format Document
  and format on save through a scripted shfmt on the host, a program outside
  the formatter table refused there).

#### The GTK window over SSH, viewers (2026-11-21, eighth slice)

The Mac's #348 on GTK: a picture, PDF, audio or video file or SQLite
database in a window over SSH shows from a copy read through the host,
while the tab, the title and the tree keep the remote path. Before, such a
file said "Cannot display" (its bytes are not text). Core rules are the
Mac's, `src/RemoteCache.{h,cpp}` (no src/ change); GTK:
`RemoteCopies.{h,cpp}` (the folder of copies, as `MCRemoteFileCache`) and
`EditorRemoteViewers.cpp` (what `EditorController+RemoteViewers.mm` is).

- **One read decides, without waiting.** `Editor::loadInto` already asks the
  host for the file's bytes (`Document::beginLoading`, `Link::readTextAsync`,
  64 MB, the pieces in turn from `dispatch()`). Before the bytes go to the
  worker that decodes them, `DocumentHost::documentBytesRead` asks the
  editor: `MediaView::handles` (a picture, PDF, video or audio by name; a
  PDF only in a build with poppler) or a SQLite head (`FileSniff`) takes
  them, the editor writes the copy (`RemoteCopies::store`), calls
  `setMedia` or `setDatabase` and `Document::setViewerPath(copy)`, and the
  document is no longer loading. `showActive` opens `viewerPath()` (the copy
  over SSH, else the path). Everything else is decoded as text as before, so
  CSV and TSV tables, the JSON outline and notebooks (decided from the text
  by the document) already worked and need nothing here. The copy is a
  synchronous write on the main thread (a 64 MB file is the worst case; the
  Mac's is the same).
- **The copies.** `<$XDG_RUNTIME_DIR, else the temp folder>/mutible-ssh-
  copies-<uid>/w<pid>-<n>` (`RemoteCache::windowFolderName`), made 0700 (the
  folder of folders too, refused when it is not ours or not private), each
  copy at its place from the remote folder (`RemoteCache::placeOf`, so its
  name and extension choose the viewer and two files of a name never share),
  0600, through a `mkstemp` file in its folder renamed over. The folder goes
  in `Editor::closeOnHost` (window close), in the destructor of the editor's
  `RemoteCopies`, and `RemoteCopies::removeLeftovers()` at launch removes
  the ones whose process is gone (`RemoteCache::ownerOfFolder`, `kill(pid,
  0)`), nothing else. A viewer's tab renamed by the tree keeps its copy
  (`pathMoved` does not `setPath` the viewer).
- **Following the host's disk.** `RemoteWorkspace::watchAlso` adds the
  copied files' folders to the tree's in the one FsRead "watch";
  `RemoteWorkspace::onFiles` (a second callback, the tree owns `onChanged`)
  gives the editor the folders of a notice. `RemoteCopies::foldersChanged`
  marks the copies stale (`RemoteCache::mayHaveChanged`); each is read again
  (`Editor::fetchCopy`, `readTextAsync`, one at a time per path, a notice
  during a read reads once more) and written only when its fingerprint
  differs. The viewers already watch their file: `MediaView` and
  `SqliteView` reload from the rewritten copy (a PDF keeps its page), so the
  editor does not show it again itself. A tab not on show is refreshed too,
  at once, not when it comes back.
- **Too large, refusals.** Over 64 MB the first piece's answer says so and
  nothing more is read: the tab says "... is too large to open over SSH"
  (`Editor::textRead`, no alert, no copy; the core's
  `tooLargeMessage` names this Mac, so the GTK sentence is its own). A file
  the host cannot read is "Could not open" as before. A picture, PDF or
  player that does not decode from its copy says "Cannot display" (it is
  never read from this machine's disk at the remote path).
- **Markdown pictures.** A remote window's `Markdown::Hooks::remotePicture`
  (also the side preview's, `MarkdownSide::remotePicture`) is asked for each
  picture that is not a web or data: address: `Editor::remotePicture` makes
  the remote file with `RemoteCache::markdownPicture` (inside the window's
  folder only; nothing of this machine's disk, no `~`, no file://), and
  returns its copy's file (shown through a file URI, so characters of the
  name are never taken for an escape) or "" while it is fetched, when the
  alt text stands in; the page is drawn again when it arrives and changed.
  A stale copy is shown and read again. One that could not be read is not
  asked again until its folder changes. Video and audio a page names do not
  play from the host (GTK's preview has none, as on the Mac).
- **Read-only.** A copy is never written back; the viewers edit nothing (a
  CSV's edits are the tab's text, saved through the host as any text). A
  database is shown as copied, without a -wal file there. The LaTeX preview
  is not touched by this slice (see the Linux notes).
- **Checked** (`remote_ssh`): a PNG in a subfolder from the tree's folder
  (37 by 23, the copy 0600 in a 0700 window folder under the root, the tab
  and title on the remote path, no stamp), rewritten at 50 by 40 on the host
  and shown again (`refreshes`), a three-page PDF (`pageCount`), a CSV's
  table, a JSON's outline, a Markdown page whose in-folder picture shows
  (20 by 10) and whose picture outside the folder and one by `..` stay alt
  text, a database in its viewer from a copy, a sound opened without an
  alert, a sparse 65 MB file's note with no copy, and the window's folder of
  copies gone once the window closes.
- **Not done.** Real ssh never run; the look of the note and of a PDF
  refreshed under the reader needs the owner's eyes. Quick Look-only
  documents have no viewer on GTK (as locally): they say "Cannot display".

#### A file gone on the host's disk, told to an app's window (2026-11-28, Welcome flag 4096)

A file open in a window over SSH that the host's machine deletes (`rm` in
its terminal, `git checkout`, `git rm`, `git stash`, a build) marks that
window's tabs as a local file deleted on disk does (HANDOFF 176).

- **Protocol.** No new message: `DocDisk` (flag 2 gone, 0 in step) already
  existed, for a document no app's window holds (the host follows those
  itself, `lookAtDisk`). For a document an app's window holds the host
  leaves the text alone (the app follows its own tab), but `lookAtAppDoc`
  now says when the file goes and when it is back: flag 2 once when the
  path stops existing (only if it existed when the document was opened or
  seen when the document was opened or named (DocPath; GTK names a tab's file after opening it), so a file not made yet is no deletion), flag 0 once when it
  exists again, each to the renderers that have a (non-viewer) seat, keep
  their own backups (an app) and heard the disk (Hello flag 32): a page or a
  renderer without the document gets nothing. The host's own copy, its
  `disk` state and `diskState()` are not touched.
- **Changed in place** (same flag, 2026-11-28): flag 1 to the same
  renderers, once for each version of the file. For a document no app holds,
  1 means "changed on disk under unsaved changes, kept"; for an app's window
  the host does not know its unsaved state, so 1 means only "the file is no
  longer what you last read or wrote": the window decides (a clean tab
  follows, one with edits asks). `lookAtAppDoc` keeps `appStamp`, the file's
  stamp as the window last had it: taken at open and at DocPath, set by the
  host's own saves (DocSave and Save As, so a write from the window through
  the host never echoes), and moved by each look. A stamp that moved is
  read once, and 1 is sent unless the text is the window's saved text (a
  touch, a change back, an own write by a window that saves itself and
  tells DocSaved: its saved text is what it wrote, so no echo, though a
  window that saves itself may hear one between its write and its DocSaved
  and must compare, as GTK's `checkExternalChange` does). A file that
  comes back takes its stamp without 1 (0 already says to read it). The
  first look at a document with no stamp (one a page opened) only takes it.
- **How the host notices.** The existing disk watch: `diskChanged` already
  calls `lookAtDisk` for every document whose folder had an event (the
  document's folder is watched at open, whatever the ignore files say);
  `lookAtDisk` hands an app's document to `lookAtAppDoc`, one `stat`. No
  polling.
- **Flag.** Welcome flag 4096, `kHostTellsDocsGone` (SessionProtocol.h);
  `Client::hostTellsDocsGone()`. The notice reaches an app through
  `Client::hearDisk`'s second callback (`document(doc, disk)`, in dispatch).
  Old clients: a client that hears the disk and gives that callback
  nothing (the Mac's `[](DocId,int){}`, GTK before) drops it; an old host
  never sends it (no flag), and a new one sends it only as `DocDisk`,
  which no old client mishandles.
- **GTK.** `Link` routes the callback to the document's `DocNotices::
  hostDisk(disk)` (by id, as `hostDirty`); `Document::hostDisk` defers a
  turn, `takeHostDisk`: 2 is `markGone()` (both groups share the Document);
  0 with the mark set clears it: a buffer equal to what it last read follows
  the file's text read through the host (`followHostText`, as
  `Editor::followHostFile`), one with edits is counted against the new
  text (`rememberDisk` and `checkDirty`, the host told, `tellHostSaved`) and
  stays unsaved, without asking. A picture, PDF or player tab of a remote
  file holds no host document, so it is not marked. 1 sets `hostChanged_` and
  calls `checkExternalChange`, whose remote branch reads the file through the
  host (`Link::readText`) and then runs the local code: equal to what it
  last read, nothing; a clean tab follows it as one undoable step
  (`applyDiskText`, caret and scroll kept); a tab with edits asks
  `documentChangedOnDisk` (Keep Mine or Reload, only for the tab on show;
  not on show, `hostChanged_` stays set and the next show asks, as the
  local path asks again); Reload reads through the host too
  (`reloadFromDisk`).
- **The Mac** (2026-11-28, HANDOFF 176 and 177). `SessionLink.mm`'s
  `attachClient` gives a remote link's `hearDisk` a document callback that,
  when `hostTellsDocsGone()`, finds the tab's `MCSessionDoc` by client and
  id (`DocRegistry`, as DocDirty does) and calls its `hostDisk:`, which
  defers a turn and asks the tab's owner `tab:diskFromHost:`
  (`EditorController+Remote.mm`; `MCDiskFromHostNotices` counts them for
  the checks). An older host sends nothing, so nothing changes there; a
  local window's link hears no disk at all. 2: `markRemoteTabGone:` (the
  tree's `remoteDeletePath:` uses it too): `gone`, unsaved when it is
  loaded text, the strip and title redrawn. 0, only on a gone tab (the 0 a
  window's own save could bring is nothing): `tabCameBack:`, then a read
  through the host (`sessionRemoteTextOf:`): a clean tab takes it with
  `takeDiskRead:intoCleanTab:` (one "Reload from Disk" step, the host told
  it saved), one with edits is counted against it (`savedText`, `savedAs`)
  without asking, as GTK's. 1 on a loaded text tab not gone: clean, read and
  followed at once, on show or not (as `checkTabsOnDisk` follows a local
  file); with edits, `t.hostChanged` is set and, when the tab is on show in
  the key window, the question is asked on a later run-loop turn
  (`performSelector:afterDelay:0`, not inside the GCD block, which would
  hold the main queue and the link's dispatch while the alert is up), else
  by `checkExternalChange`, whose remote branch is
  `askAboutHostChangeOf:`, on the next show or focus: the host's text
  equal to `savedText` is nothing (an own write, a change back), Keep Mine
  takes the file's text as `savedText` and tells the host (`savedAs`, so
  the host compares the next change with it), Reload is
  `takeDiskText:forTab:` (history forgotten, as locally) and `savedAs`.
  While `hostChanged` is set, Cmd+S and Save All ask Keep Mine, Reload or
  Cancel (`remoteDiskDecisionForTab:`, from `diskDecisionForTab:`; Reload
  reads through the host, `reloadTabFromDisk:`), and auto-save skips the
  tab with the local note. A save (`tab:tookSaveOf:`) and any read
  (`takeDiskRead:`, `takeDiskText:`) clear it.
- **The host after a save that makes a gone file again** (2026-11-28):
  DocSave and Save As call `Host::appSaved`: `appStamp` as before, and a
  gone file made again clears `appToldGone` and tells the other app
  windows with a seat 0 at once (`tellApp`'s `except`, the saver, which
  knows from its save answer). Before, the flag stayed set until the next
  look sent the 0, and a removal before that look (an `rm` right after a
  save) was never told: the look saw it gone, as told.
- **Checked.** Core `diskwatch:host` (an app's window that hears the disk:
  gone once, back once, a window without the document nothing, a file not
  made yet no notice, the host's copy untouched; gone, the window's save,
  removed before the host looked: told again; no 0 after a save);
  `remote_ssh` on GTK (a clean and a typed tab, files unlinked on the
  stand-in's disk and written again). On the Mac, `remote_ssh` (files
  changed on the stand-in's disk): a clean tab's file removed is marked
  "(deleted)", stays open and unsaved, and Cmd+S writes it there with no
  question; removed again and made with other text, the mark clears and
  the tab reads it; rewritten in place, the clean tab follows, never
  marked unsaved by the host, Undo ("Reload from Disk") gives the old text
  back, unsaved, and Redo the new; a tab with typed text whose file is
  rewritten asks "“mine.txt” changed on disk.", Keep Mine keeps the text
  with the file's as its saved text, Cmd+S then writes without asking, and
  that save brings no notice in the 3 s after it. Not run locally (another
  agent had the screen); CI runs it.
- **Trap** (2026-11-28, a FLAKY remote_ssh on #386): the host looks at
  the file when the window's DocOpen reaches it (`appHadFile`,
  `appStamp`), not when the window read it. `showFile:` returns once the
  text is read through the host, before the host has taken the open, so
  the check's `unlink` in the same step sometimes came first: the host
  saw no file at open, took it for one not made yet, and never told the
  deletion (the Keep Mine step's rewrite had the same race, with the
  stamp taken after it). The checks now wait for `HostTookOpen` (the
  client's `unconfirmed(doc)` is 0) before they change the disk. The same
  race exists for a user only when a file is deleted between its read and
  the open, milliseconds; it then is not marked "(deleted)".
