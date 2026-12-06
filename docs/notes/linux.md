# The Linux port

Area notes moved out of `CLAUDE.md` (see its "Area notes" list). The text
below is as it stood there; section names quoted in it ("see ...") are
found through that list.

## The Linux port

`linux/PARITY.md` is the plan for catching up with the Mac, and its list says
what is done; start there. `linux/HANDOFF.md` (items 1 to 14) and `BUILD-LINUX.md` (build, and what is
unverified). It shares the highlighter, Markdown, tasks, settings, comments,
AutoIndent, KeepSorted, FolderSearch, TextFind, LatexDoc, SyncTex, Json,
LspClient, TermLinks, GitStatus, GitGraph and GitModel; VTE is its terminal. The core
lists in `linux/meson.build` and `linux/Makefile` must agree
(`linux:build-lists`; CI builds only with Meson). Its traps are in HANDOFF.md:
accelerators taking keys from VTE (`Commands::linuxTerminalTakes`, once `updateShellKeys`; VTE's cursor colors, item 110), the selection color
(`ThemeCss.cpp`), one click and autoselect in the tree, `settleOnCaret`,
`<Ctrl>greater`, `ScrollSettle.h`, links acted on from an idle, embedded
widgets off the view before a re-render, `Terminal::topRow`, an Alt+letter
forwarded to a field typing nothing (the hints' search box, item 108;
`docs/notes/settings-and-keys.md`), two submenus of one label in a popover
menu, whose second button opens the first's page (bookmarks, item 112),
a list's rows remade under the keyboard, which leaves the window's focus
on the removed row until GTK's next frame, every key until then lost
(`ListKeyboard.h`; the Agents and Processes panels, item 110),
a tab strip's reveal waiting for its frame undoing a wheel turned before
it (`TabStrip::settle`, item 115),
an autohide popover closing, and its typing lost, when another program
takes the keyboard (GDK's grab on X11, the compositor on Wayland;
`PopoverKeep.h`, item 120),
a scroller with nothing focusable inside taking the focus itself, so a row
trashed under the keyboard sent it to the sidebar icons' scroller rather
than the next row (`gtk_widget_set_can_focus` off there, item 125), a text view under a box in a scroller laying its whole buffer out at once (a 1 MB output: 12 s of CPU, a 1.1 s stall), and text put in before tagged text taking the tags that begin there (the Evidence page, item 184).

A homogeneous `GtkStack`, GTK's default, measures every page, the hidden
ones too, and a page with text outside a scroller has a least height that
grows with its font: the Agents panel, hidden behind the tree, made the
window grow from 720 to 990 px tall at agents.font-size = 20 (item 183). A
stack whose pages are panels or page tabs is sized by the page on show
(`gtk_stack_set_vhomogeneous` and `hhomogeneous` off: the sidebar's, the
editor's slot, MediaView's), and a panel's text belongs inside its scroll;
the sidebar's stack sits in a scroller of its own besides, so a panel taller
than the sidebar scrolls there. A label in a bar the window's width depends
on is ellipsized, and `gtk_button_set_label` can hand a button a new label
without the old one's ellipsis (the status bar's branch, item 183).

GTK keeps a list scrolled sideways anchored at its rows' far end: a tree a
drag's autoscroll had nudged 9 px right jumped to 236 px when a font change
made its rows wider, every name out of view, a blank tree that failed
font_sizes in CI's order only (behind tree_drags, eleven suites earlier;
item 183). The file tree has no sideways scroll now (names shortened with
"…"); a list that keeps one must expect its scroll to move when its rows'
width does. A flake that needs a long list of suites before it: log the
state it trips on (here the adjustment's value, with a backtrace) across a
replay of the order (`MC_GUI_IN_ORDER=1`) rather than guess at the suite
just before.

Two `query-tooltip` handlers on one widget: GTK runs them in the order they
were connected and stops at the first that returns TRUE, so the editor's
URL hint (`EditorUrls`) is connected in the Editor's constructor, before
the language server's, made later in main.cpp (item 185). A handler that
has nothing to show returns FALSE, never TRUE with nothing set. Two
capture-phase click gestures on one widget both get "pressed" for the same
press, whichever claims it: the language server's Ctrl+click asked for a
definition beside the URL's open until it asked `EditorUrls::takesPress`
first (item 185).

A popover menu takes its size as it pops up, and GTK shows or hides its
section lines afterwards, in an idle of its own: a section that
`hidden-when` had just made visible brought two lines after the size was
taken, and under X11 the tree's menu came up 26 px short, Adjust Settings…
scrolled out of view (adjust_settings, item 182). `gtk_popover_present`
from an idle did not grow it, as the list view it hangs from places its
children by hand, so `FileTree::onRightClick` pops the menu up from an
idle, once the lines are in.

A text view's adjustment sending "changed" with a range that holds an
offset says nothing about a buffer just replaced: GTK's size-allocate sends
one with the old text's upper bound still set (13,457 px against a 642 px
page), before it measures the new text, and in the same allocation scrolls
to the new text's first line, where `gtk_text_buffer_set_text` put its top
line. The Markdown page held its scroll offset that way after a render, so
a click on a task box in a long page went back to its top (the owner's
report, item 186). A page rendered again keeps its top line by source line
through `settleOnPlace` (`Editor::rerenderPreview`), and a change that only
ticks boxes is drawn in place with no render (`Editor::tickPageInPlace`);
`gtk_text_view_scroll_to_mark` on a page just rendered landed on the wrong
line. Whether a view stayed put is a count of the frames drawn (the frame
clock's after-paint): the final scroll passed on lucky runs while the page
had been drawn at its top first (task_boxes).

A "map" handler that changes what a widget shows undoes what its caller set
just before showing it. The browser pane's makes a home tab when it is shown
with none, and selecting that tab shows Yours: `mutible browse` into a pane
with no tabs showed the agent page, then the pane, and the map put Yours
back over it, the agent's page loaded out of sight (item 188). Here the map
came inside `WindowLayout::showBrowser`; in a window not mapped yet it comes
later, so reordering the caller is not enough, and the handler keeps the
page that was on show. New Browser Tab showed the pane and then made its
tab, so a pane with none got two; a caller makes what the pane is to show
before it shows the pane, as the ones that load a page do. WebKitGTK's `webkit_web_view_get_uri` gives an
address as soon as it is asked for, but a view whose first load has not
finished goes back to that load's address until it has, and only then
commits the new page: a check that a page landed reads something only the
committed page has (its title), not the address (item 188).

## Traps

Each trap's first sentence, in the order it appears above; the whole
text is in place in its section.

- The Linux port: Its traps are in HANDOFF.md: accelerators taking keys from VTE (`Commands::linuxTerminalTakes`, once `updateShellKeys`; VTE's cursor colors, item 110), the selection color (`ThemeCss.cpp`), one click and autoselect in the tree, `settleOnCaret`, `<Ctrl>greater`, `ScrollSettle.h`, links acted on from an idle, embedded widgets off the view before a re-render, `Terminal::topRow`, an Alt+letter forwarded to a field typing nothing (the hints' search box, item 108; `docs/notes/settings-and-keys.md`), two submenus of one label in a popover menu, whose second button opens the first's page (bookmarks, item 112), a list's rows remade under the keyboard, which leaves the window's focus on the removed row until GTK's next frame, every key until then lost (`ListKeyboard.h`; the Agents and Processes panels, item 110), a tab strip's reveal waiting for its frame undoing a wheel turned before it (`TabStrip::settle`, item 115), an autohide popover closing, and its typing lost, when another program takes the keyboard (GDK's grab on X11, the compositor on Wayland; `PopoverKeep.h`, item 120), a scroller with nothing focusable inside taking the focus itself, so a row trashed under the keyboard sent it to the sidebar icons' scroller rather than the next row (`gtk_widget_set_can_focus` off there, item 125), a text view under a box in a scroller laying its whole buffer out at once (a 1 MB output: 12 s of CPU, a 1.1 s stall), and text put in before tagged text taking the tags that begin there (the Evidence page, item 184).
- The Linux port: A homogeneous `GtkStack`, GTK's default, measures every page, the hidden ones too, and a page with text outside a scroller has a least height that grows with its font: the Agents panel, hidden behind the tree, made the window grow from 720 to 990 px tall at agents.font-size = 20 (item 183).
- The Linux port: GTK keeps a list scrolled sideways anchored at its rows' far end: a tree a drag's autoscroll had nudged 9 px right jumped to 236 px when a font change made its rows wider, every name out of view, a blank tree that failed font_sizes in CI's order only (behind tree_drags, eleven suites earlier; item 183).
- The Linux port: Two `query-tooltip` handlers on one widget: GTK runs them in the order they were connected and stops at the first that returns TRUE, so the editor's URL hint (`EditorUrls`) is connected in the Editor's constructor, before the language server's, made later in main.cpp (item 185). Two capture-phase click gestures on one widget both get "pressed" for the same press, whichever claims it (item 185).
- The Linux port: A popover menu takes its size as it pops up, and GTK shows or hides its section lines afterwards, in an idle of its own: a section that `hidden-when` had just made visible brought two lines after the size was taken, and under X11 the tree's menu came up 26 px short, Adjust Settings… scrolled out of view (adjust_settings, item 182).
- The Linux port: A text view's adjustment sending "changed" with a range that holds an offset says nothing about a buffer just replaced: GTK's size-allocate sends one with the old text's upper bound still set, before it measures the new text, and in the same allocation scrolls to the new text's first line (the Markdown page after a click on a task box, item 186).
- The Linux port: A "map" handler that changes what a widget shows undoes what its caller set just before showing it: the browser pane's home tab, made on a map with no tabs, put Yours back over the agent page `browse` had just shown, and New Browser Tab, showing the pane before making its tab, made two (item 188). WebKitGTK's `webkit_web_view_get_uri` gives an address as soon as it is asked for, but a view whose first load has not finished goes back to that load's address until it has (item 188).
