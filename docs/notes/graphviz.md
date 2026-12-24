# Graphviz

Area notes for Graphviz graphs (.dot and .gv files, and ```dot blocks in
Markdown). Added 2026-12-24 with the first part of the feature: the DOT
model, the edit planner, the files, the picture and the jump between the
picture and the source. Editing from the picture (labels in place, adding
and connecting nodes, deleting, renaming, a style menu) is the second
part, and calls only the edit planner below.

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
  (EditorController+PageSide.mm's `_sideGraph`, `jumpsOnClick`, the
  buffer shown 0.4 s after typing stops, the caret followed after 0.1 s).
  EditorController+Graphviz.mm holds the controller's side:
  `graphvizTargetAtCaret` and `graphvizShowInSource:` (selects
  `selectionFor(target)`, leaving the full picture first).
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
  caret, the full page's Command-click, graphviz.preview = false, the
  download (a wrong checksum refused), a stand-in viz.js in the web view,
  ```dot blocks in Markdown, and a real dot when installed.

## Traps

- viz.js throws before drawing on a page with no base address (above).
- Graphviz keeps `\\` in a quoted ID as two characters; never unescape it
  in the model, or a round trip changes the graph.
- `std::apply` is found by ADL for a call named `apply` with std
  arguments: the planner's is `applyEdits`.
- The SVG's edge titles carry ports (`a:p->b`): match by the node names
  before the first colon (`edgeTitleMatches`), not the whole title.
