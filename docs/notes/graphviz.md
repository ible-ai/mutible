# Graphviz

Area notes for Graphviz graphs (.dot and .gv files, and ```dot blocks in
Markdown). Added 2026-12-24 in two parts: first the DOT model, the edit
planner, the files, the picture and the jump between the picture and the
source; then editing from the picture (labels in place, adding and
connecting nodes, deleting, renaming, a style menu), which calls only the
edit planner below.

## The core (`src/`, tested by `dot:*` and `fuzz:dot`)

- **`DotGraph.{h,cpp}`** (namespace `Dot`): a tolerant DOT parser keeping
  byte ranges for everything (each statement with and without its `;`,
  every ID, attribute, list, subgraph keyword, brace, and node mention),
  so an edit replaces only the bytes it means. It never throws: a broken
  graph gives what it could read plus `errors` (line, column, message),
  as dot's own words do not say where in a line the trouble is. Quoted
  IDs follow Graphviz: `\"` is a quote, a backslash before a newline joins
  lines, and every other backslash stays (`\\` is two characters, as dot
  keeps it for its own escapes like `\n` and `\N`). Nesting is capped at
  200 so a hostile file cannot overflow the stack. Lookups: `nodeIndex`,
  `subgraphIndex`, `stmtAt`, `targetAt` (what the caret is on),
  `selectionFor` (what to select for a target), `stmtFor`, `attribute`.
  `Target` is what the picture and the source share: a node by name, an
  edge by its index in `edges` (source order, a chain's links one each, as
  dot numbers them), a cluster by name, or the graph.
- **`match(graph, items)`** pairs the SVG's objects with targets: dot puts
  each node, edge and cluster in a `<g class="node|edge|cluster">` whose
  `<title>` is its name (an edge's `tail->head`, or `--`, with ports as
  `a:p->b`), in source order. Edges are matched by title in order, so two
  edges between the same nodes stay apart.
- **`DotEdits.{h,cpp}`**: the edit planner part two calls. Every function
  takes the source and returns a `Plan` (`edits`, `error`, `id`, `ok()`);
  `applyEdits(src, plan.edits)` gives the new source, and the GUI applies
  the same edits to the buffer as one undo step. Nothing is reformatted:
  a new statement takes its siblings' indentation (tabs detected) and the
  file's majority `;` habit. The functions:
  - `setLabel(src, target, text)`: an HTML label stays HTML (`<text>`),
    any other is quoted only when it must be.
  - `setAttribute(src, target, name, value)` (the value written as an ID,
    quoted when needed), `setAttributeRaw` (the value's source as given,
    for `<...>`), `removeAttribute` (an empty plan when nothing is set).
    On an edge in a chain (`a -> b -> c`) the chain is split first so the
    attribute lands on that link only; edges written from a `{ }` group
    with several edges are refused with a message saying so.
  - `addNode(src, id = "", attrs = {}, cluster = "")`: `Plan::id` is the
    name used (`nextFreeId(graph, "n")` when none is given); an empty
    source becomes `digraph {\n    n1;\n}\n`.
  - `addEdge(src, tail, head, attrs = {})`: `->` or `--` by the graph.
  - `deleteNode(src, name)` (its statements and every edge touching it,
    chains split around it), `deleteEdge(src, edgeIndex)`,
    `deleteTarget(src, target)` (a cluster is refused).
  - `rename(src, target, newName)`: a node's every mention follows, each
    keeping its own quoting; a cluster's name follows into `lhead` and
    `ltail`; the graph's name too.
  - For the picture (part two, `dot:edits-picture`): `editsBetween(a, b)`
    (one edit, never inside a UTF-8 character) and `chain(src, steps)`
    (each step on the last one's result, the plan the whole change as one
    edit, so a gesture making two changes is one undo step);
    `addNodeFrom(src, tail, cluster)` (a node and the edge to it: a drag
    dropped on the canvas); `labelForEditing` (what a label field opens
    with: the label as it shows, a node's name when it has none or `\N`,
    an HTML label's markup) and `editLabel` (no edits when the text is
    unchanged); `styleWith`/`styleHas` (style's comma list: a line style
    replaces another, solid is never written), `toggleStyle`,
    `setFillColor` (adds "filled", without which a fill does not show),
    `styleAttributes(kind)` and `removeStyle` (what the menu writes, and
    nothing else); the menu's lists (`menuShapes`, `menuStyles`,
    `menuArrowheads`, `menuDirections`, `menuColors` with sRGB for the
    swatches).
- **`GraphvizRender.{h,cpp}`** (namespace `Graphviz`): the pinned viz.js
  (`kVizJsVersion` 3.32.0, `kVizJsUrl`, `kVizJsSha256`, `kVizJsBytes`,
  `kVizGraphvizVersion` 16.1.3), `drawer(engine, haveDot, haveVizJs)`,
  `dotArguments()` (`-Tsvg`, the source on stdin), `vizScript()` (the
  async body run in the web view), `key()` (the cache key: version,
  drawer, theme, source), `problemFrom()` (dot's or viz.js's words to a
  line and a message: "Error: <stdin>: syntax error in line 3 near '--'"
  becomes line 3, "syntax error near '--'"), `themed()` (the white sheet
  removed; on a dark theme default black strokes, fills and unfilled text
  turned to the foreground, text inside a filled shape left alone), and
  `isGraphvizRun()`/`blocks()` for Markdown (```dot, ```graphviz, ```gv).
- Files: `FileSniff::Kind::Graphviz`, `FileIcon::Type::Graphviz`, the
  `dot` highlighting family (`lexDotLine`; an HTML label spanning lines
  carries `LexState::DotHtml`), `//` line comments, and Markdown's code
  fence languages.

## The Mac

- **`GraphvizDraw.{h,mm}`**: who draws. `MCGraphvizDrawer()` reads
  graphviz.engine: auto is dot when `MCGraphvizDotPath()` finds it
  (`$MUTIBLE_DOT`, else the login PATH and the usual folders), else viz.js
  when `MCGraphvizJsPath()` finds a copy matching the pinned checksum.
  dot runs on a serial queue in its own process group with the source on
  stdin from a temporary file, stdout and stderr polled, killed after
  `kDotSeconds`. viz.js runs in one hidden `WKWebView` (never in a
  window; a non-persistent store; a content rule list refusing every
  load; a navigation delegate allowing only its own page). **Trap**: that
  page needs a `<base href="https://mutible.invalid/">`: viz.js makes its
  own address with `new URL("viz-global.js", document.baseURI)`, which
  throws on about:blank ("cannot be parsed as a URL") before it draws
  anything. It loads nothing from that address (its WebAssembly is inside
  the script). SVGs are kept in memory (64, by `Graphviz::key`).
  `MCGraphvizPdfOfSvg` turns a themed SVG into a PDF at its own size, for
  Markdown. The download (`MCDownloadGraphviz`) is Mermaid's: ephemeral
  session, SHA-256 checked, written atomically to Application
  Support/Mutible/graphviz/viz-3.32.0.js; the checks point it elsewhere
  with `MUTIBLE_VIZJS_DOWNLOAD` and `MUTIBLE_VIZJS_SHA256`, and
  `MUTIBLE_VIZJS` names a copy to use as is.
- **`GraphvizPage.{h,mm}`**: the picture, a view with a note line above a
  web view showing the SVG inline. The page's own CSP runs no script; the
  page script (`mcSetSvg`, `mcItems`, `mcHighlight`, the click listener)
  is a user script in `WKContentWorld.defaultClientWorld`, and clicks come
  back through a weak message handler. After each SVG goes in, `mcItems`
  lists the objects and `Dot::match` pairs them with the source the
  picture was drawn from (`matched`), so a click or the caret never uses a
  newer, unparsed buffer. A failed draw keeps the old SVG and says "Line
  N: message (the picture is from before)". The same source twice draws
  nothing.
- **Where it shows**: as a viewer over the tab's text (`MCViewerGraphviz`
  in FileViewers, previewMode by graphviz.preview), and beside the source
  (EditorController+PageSide.mm's `_sideGraph`, the buffer shown 0.4 s
  after typing stops, the caret followed after 0.1 s).
  EditorController+Graphviz.mm holds the controller's side:
  `graphvizTargetAtCaret` (an edge's whole stretch selected is that edge,
  not its tail node), `graphvizShowInSource:` (Command-click: selects
  `selectionFor(target)` with the keyboard, leaving the full picture
  first) and `graphvizRevealInSource:` (a plain click beside the source:
  the same selection, the picture keeping the keyboard).

## Editing from the picture (`GraphvizPage+Editing.mm`)

- **The selection is the outline.** `_hlTarget` is both: a click selects
  (beside the source the source's selection follows, and the caret
  following then outlines the same thing), the caret beside the source
  selects, and every edit acts on it. Part one's side click gave the
  source the keyboard; now the picture keeps it so Delete, F2 and Return
  act on what was clicked (Command-click still gives the source the
  keyboard).
- **The mouse** reaches the page as messages from the page script
  (`pageMessage:`): `click` (with `meta`), `dblclick` (an object, or the
  canvas with the cluster whose box holds the point; a cluster's own
  double-click counts only on its label's text), `connect` (from, to, or
  to nothing and the cluster under the drop), `menu` and `scroll`. The
  checks send the same dictionaries, or dispatch the DOM events the
  script listens to. Edges get a transparent 10-pixel copy of their path
  (`mc-hit`) so a thin edge can be clicked; the outline's CSS skips it.
- **The connect gesture is a plain drag from a node** (decided
  2026-12-24): nodes cannot be moved (dot lays them out), so a drag from
  one has no other meaning, and it is the first thing people try. It does
  not fight scrolling (a trackpad scroll is no drag) or selection (the
  picture's text is not selectable, `user-select: none`). Five pixels of
  movement start it; a dashed line in a fixed layer that takes no clicks
  follows the pointer, and the node under it is outlined dashed
  (`mc-drop`). A drop on a node adds `tail -> head`; on the canvas,
  `addNodeFrom` (the new node's label field then opens); on the same node,
  nothing. The click that follows the release is swallowed. Esc lets go.
- **Every edit** is planned on the source the picture was drawn from,
  which must be the buffer now (`currentSource`); otherwise the picture is
  drawn again and the edit refused with a status note, never planned on
  other text (an edge is known only by its index, and a tab switch would
  put another file under the picture). `apply:to:name:keep:` turns the
  plan into UTF-16 ranges for `onEdit`, draws the result at once and
  selects `keep` (the node by its new name, the new node, the new edge,
  the same edge, nothing after a delete). The controller's `onEdit`
  (`graphvizApplyRanges:`) uses the text view's
  `replaceRanges:withStrings:actionName:` beside the source (so the
  highlighter, folds, the server, the session host and backups see an
  edit as typing) and `setViewerText:actionName:reshow:` (the CSV
  viewer's path) on the full picture. Undo names: Edit Label, Add Node,
  Connect, Delete, Rename, Style, Remove Style.
- **Command+Z with the picture's keyboard** goes to the tab's undo manager
  (`MCGraphvizWebView undo:`, which also draws the picture from the buffer
  at once), not WebKit's.
- **The field** (`MCGraphvizField`, a plain NSTextView) is placed by the
  label's box from `mcRect` (its text's client rect, the visual viewport's
  offset and scale, else the view's magnification), as wide and tall as
  its text, centered on the label, and moved on a scroll. Return applies,
  Shift+Return or Option+Return a new line (none in a rename), Tab applies
  and opens the next node's (after the picture of the new text is drawn:
  `_pendingField`, opened by `pictureDidShow`), Esc cancels. Losing the
  keyboard applies it; the page leaving the screen (`setAside`) applies it
  when the picture is still the buffer's and else drops it
  (`settleField`). A refused rename (a name in use) beeps, says why and
  keeps the field. Quotes and dashes are not substituted in it.
- **Keys**: the app's key monitor asks `MCGraphvizPageTakesKeyDown` after
  the hints' search box and before the keymap, for the picture's own keys
  (Delete and forward delete, Return, Tab and Shift+Tab, Esc; nothing with
  Command, Control or Option). Command+Return (Add Node), F2 (Rename) and
  Command+Delete are the registry's page keys (`mutible.graphviz.*`,
  When::Page, selectors `graphviz…InPicture:` the page answers), so the
  editor keeps those keys; Edit > Graphviz's items (`graphvizAddNode:`
  and the rest) reach the page through the responder chain while it or
  its field has the keyboard, and the controller forwards them to the
  picture on show from elsewhere (`graphvizPageOnShow`,
  `validateGraphvizItem:`).
- **The menu** (`menuForTarget:`, a right click on an object, the canvas
  for the graph, or inside a cluster's box for that cluster) is built
  from the core's lists with the current values checked; a color is a
  Graphviz name, or Other… (the shared color panel, not continuous, its
  color written as #RRGGBB when let go).
- **Zoom**: `MCGraphvizPage pageZoomStep:` (the web view's magnification
  by `MCZoomStep`); PageZoom's `PageViewFor` takes any view answering
  `pageZoomStep:`, and `zoomPage:` sends it.
- **Markdown** (`MarkdownGraphviz.{h,mm}`): Mermaid's pattern, one graph at
  a time, PDFs in memory (100), keyed by source, drawer and theme.
  Waiting blocks carry `MCMarkdownMermaidAttribute` (one keep-place path
  for both), and `MCGraphvizPictureIsReady` answers for its keys.

## Checks

- `make test`: `dot:*` (lexing, parsing, tolerance, lookups, SVG matching,
  every edit, round trips through `applyEdits` and the parser, the render
  helpers, the files) and `fuzz:dot` (random and truncated graphs through
  the parser and every edit, under ASan in `make test-asan`).
- GUI suite `graphviz` (mac/tests/gui/GraphvizSuite.mm): a stand-in dot
  (`MUTIBLE_DOT`) printing a known SVG, the picture matched and themed,
  the error line with the picture kept, the side preview's click and
  caret, the full page's Command-click, editing from the picture (a label
  by double-click with two lines, a node added on the canvas with its
  field opening once drawn, a drag connecting two nodes and a drop on the
  canvas, Delete through the key monitor, F2 with a name in use refused,
  the style menu, the selection kept across the redraw, the side page's
  edit as the text view's step, each undone by name), graphviz.preview =
  false, the download (a wrong checksum refused), a stand-in viz.js in the
  web view, ```dot blocks in Markdown, and a real dot when installed.

## Traps

- viz.js throws before drawing on a page with no base address (above).
- Graphviz keeps `\\` in a quoted ID as two characters; never unescape it
  in the model, or a round trip changes the graph.
- `std::apply` is found by ADL for a call named `apply` with std
  arguments: the planner's is `applyEdits`.
- The SVG's edge titles carry ports (`a:p->b`): match by the node names
  before the first colon (`edgeTitleMatches`), not the whole title.
- The page's `graphvizShowSelectionInSource:` is not named
  `graphvizShowInSource:`: the controller has that selector taking a
  `Dot::Target`, and a menu item sending it with an `id` would reach it.
- Never plan an edit on a buffer the picture was not drawn from: an edge
  is an index, and after a tab switch the text under the picture is
  another file's.
- The stand-in dot prints one SVG for every source and the drawer caches
  SVGs by source: a check that needs a new object drawn writes the
  stand-in's SVG before the edit that draws it (`Svg3`), and the cached
  source draws nothing new.
- A GUI step is one undo group: make each edit in its own step and undo
  in another.
