<h1>
<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/brand/mutible-header-dark@2x.png">
  <img alt="mutible" src="docs/brand/mutible-header-light@2x.png" width="410" height="120">
</picture>
</h1>

*Your machine, in plain sight.*

Quickly explore your files, open and render just about anything, edit it in realtime, or watch your agents work through it all.

mutible is a small native app for macOS and Linux, with no Electron and no third-party libraries. Code opens in an editor with language servers behind it, Markdown and LaTeX as pages you can edit, and PDFs, pictures, video, spreadsheets, and databases in viewers of their own. A terminal, a browser, a git panel, and a dashboard of what your Claude Code sessions did are a keystroke away.

The operating system's own components show web pages, PDFs, video, and documents such as Word and Keynote files; the rest, from the editor to the Markdown renderer, is written from scratch. On the Mac it is a download of about 8 MB, and on the same work it used less than half the memory of VS Code, Chrome, and Preview together, or about a sixth leaving out the language server both run.

![Clicking through the demo folder in mutible](docs/demos/tour.gif)

```
brew install --cask ible-ai/tap/mutible
```

mutible was called minicode until 1.6.0. The `minicode` command still works for now, and on the Mac the first launch brings over minicode's settings, sessions, and backups. <!-- rename-mutible: keep -->

Ubuntu, Android, and building from source are under [Get started](#get-started). Most of what follows works on both macOS and Linux; the [reference](docs/REFERENCE.md) says where the Mac is ahead.

## Highlights

### A folder, opened in place

The file tree follows the disk and colors each name by its git status. A click opens a file in a preview tab, as in VS Code, and a double click keeps it. Tabs come back with the folder, and unsaved changes are backed up as you type, so a crash loses nothing. <kbd>⇧⌘P</kbd> runs any command by name, and <kbd>⌘P</kbd> opens any file from a few letters of its name.

### An IDE

![clangd flagging an error, completing a member, showing hover info and jumping to a definition](docs/demos/lsp.gif)

With a language server installed (clangd, basedpyright, gopls, rust-analyzer, typescript-language-server, or any other you name), mutible has completion with snippets, errors as you type, hover, go to definition, rename, references, quick fixes, a problems list, semantic colors, and on the Mac inlay hints. Format Document uses your project's formatter. The editor has several cursors, folding, find and replace across the folder, a split editor, and a large-file mode for logs of tens of megabytes. A missing server or formatter comes with the command that installs it.

### Git, down to the line

![Saving a change, then staging that hunk and committing it in the source control panel](docs/demos/git.gif)

Pressing <kbd>⇧⌘G</kbd> or <kbd>⌃⇧G</kbd> swaps the tree for a source control panel: changes and their diffs, the commit graph with what is and is not pushed, and push, pull, and fetch. Stage or discard a file, a hunk, or the lines you select, and a discard can be undone. Bars beside the line numbers mark what changed, and a click on one reverts or stages that change alone.

### A real terminal

![The terminal panel running ls, git log and a Python script](docs/demos/terminal.gif)

Pressing <kbd>⌃&#96;</kbd> opens your own zsh, with your prompt, completion, and plugins. On the Mac the terminal emulator is mutible's own: vim, htop, ssh, and Claude Code draw in it as in Terminal.app, lines rewrap when it resizes, and <kbd>⌘↑</kbd> and <kbd>⌘↓</kbd> jump between the commands you ran. Terminals open in tabs and side by side, and <kbd>⌘</kbd>-clicking src/main.cpp:42:7 opens that line.

### A browser beside the code

![Command clicking a grep result to open it at its line, then a URL that opens in the browser panel](docs/demos/links.gif)

Pressing <kbd>⇧⌘B</kbd> opens a browser with tabs to the right of the editor, the terminal across the bottom under both. URLs printed in the terminal open there, and so do the local pages that Vite and Claude Code open. Bookmarks are .url files in a folder, and `mutible https://example.com` opens the browser in a window of its own.

### Markdown, LaTeX, and Graphviz, edited on the page

![Editing a quote by double clicking it in the Markdown page beside its source](docs/demos/markdown.gif)

![Editing a list entry by double clicking it in the typeset page](docs/demos/latex.gif)

Markdown renders as GitHub renders it, with tables, task lists, footnotes, math, and Mermaid diagrams, beside its source or in its place. A .tex file is typeset by tectonic as you type and shown as its PDF. In either, double click a paragraph, a heading, a table cell, or an equation, and a small editor opens on the source behind it.

![Retyping a node's label, connecting two nodes by dragging, and filling a node from its menu, in a Graphviz picture beside its source](docs/demos/graphviz.gif)

A .dot file shows as its picture, and the picture edits the source: retype a label in place, add, connect, and delete nodes, and set styles, layout options, and hidden nodes from a right click.

### Everything else opens in place

![Opening a PNG and then a PDF from the file tree](docs/demos/files.gif)

Pictures, PDFs, video, and audio open in the editor's pane. CSV files open as a table you can edit, JSON gets an outline, Jupyter notebooks render with their outputs, and SQLite databases open read-only with a box for queries. On the Mac, anything else, from a Word document to a Keynote deck, opens as a Quick Look preview in a tab.

### Claude Code

![The Agents panel listing the folder's Claude Code sessions, and one session's final message and test runs](docs/demos/agents.gif)

mutible works with [Claude Code](https://docs.anthropic.com/en/docs/claude-code), which you install yourself. <kbd>⌘I</kbd> asks it for a change at the cursor and shows the diff before applying it. With the `mutible` command an agent opens a file at a line with a note, shows a side-by-side diff, or runs the tests in a terminal you can watch. The Agents panel lists the sessions that worked in the folder, with the files each changed and the commands it ran, and the Processes panel shows what they left running. Claude Code's /ide can link to mutible too.

### Settings and themes

![Picking new colors for the file tree, the editor and the status bar](docs/demos/settings.gif)

Settings are one text file, opened by <kbd>⌘,</kbd> and applied when saved. Every color shows as a swatch that opens the color picker, panels can be translucent, and View > Theme switches between VS Code's built-in themes. Adjust Settings, at the end of every right click menu, opens the file at that part's keys, and keys.conf changes any shortcut.

## Memory and speed

On a Mac, with clangd, a terminal, a typeset LaTeX document, and a web page open, mutible used 765 MB where VS Code, Chrome, and Preview together used 1,786 MB, or 208 MB against 1,213 MB leaving out the clangd both run. On Linux, against VS Code, Chrome, and Papers, it was 957 MB against 2,081 MB.

In a benchmark that drives mutible, VS Code, and Zed through the same twelve tasks, mutible was the fastest, or within 10% or a tenth of a second of the fastest, on all twelve, and used the least memory on eleven. It showed a PDF, a picture, a video, a table, a notebook, and a SQLite database in 1.3 s against VS Code's 8.7 s, and opened a file from Finder ready to type in 0.25 s, against 1.28 s for VS Code and 0.68 s for Zed.

[docs/BENCHMARKS.md](docs/BENCHMARKS.md) has the method, every task, and how to run both benchmarks yourself.

## Get started

On a Mac with Apple silicon and macOS 11 or later:

```
brew install --cask ible-ai/tap/mutible
```

The app is not notarized, which needs a paid Apple Developer account, so the cask clears the quarantine flag for you. On Ubuntu 26.04, use the PPA:

```
sudo add-apt-repository ppa:echansen/minicode
sudo apt install mutible
```

For Android phones with a hardware keyboard, the APK is on the [releases page](https://github.com/ible-ai/mutible/releases/latest); [android/README.md](android/README.md) covers setting it up with Termux.

Either install puts a `mutible` command on your PATH: give it folders, files, or a web address, or nothing for the current folder, and `mutible -h` lists the options. Scripts and agents use the same command to drive a running mutible (`mutible open main.py:42 --note "..."`, `mutible diff`, `mutible term --run "make test"`), as the [reference](docs/REFERENCE.md#driving-mutible-from-the-command-line-and-agents) describes.

To build it on a Mac you need only the Xcode command line tools:

```
git clone https://github.com/ible-ai/mutible.git
cd mutible
make
make run DIR=demo
```

[BUILD-LINUX.md](BUILD-LINUX.md) has the Linux build, and `make test` runs the shared core's tests.

## Keys

Linux uses Ctrl where the Mac uses Command, with VS Code's Linux key where VS Code has the command. <kbd>⇧⌘H</kbd> shows the keys that apply right now, and the [reference](docs/REFERENCE.md#keyboard-shortcuts) lists every one, Android's included.

⌘ is Command, ⇧ Shift, ⌥ Option, ⌃ Control.

| Action | macOS | Linux |
| --- | --- | --- |
| Run any command by name | <kbd>⇧⌘P</kbd> | <kbd>Ctrl+Shift+P</kbd> |
| Open a file of the folder by name | <kbd>⌘P</kbd> | <kbd>Ctrl+P</kbd> |
| Find in the file, or in the whole folder | <kbd>⌘F</kbd>, <kbd>⇧⌘F</kbd> | <kbd>Ctrl+F</kbd>, <kbd>Ctrl+Shift+F</kbd> |
| Toggle the sidebar | <kbd>⌘B</kbd> | <kbd>Ctrl+B</kbd> |
| Toggle the terminal | <kbd>⌃&#96;</kbd> | <kbd>Ctrl+&#96;</kbd> |
| Toggle the browser | <kbd>⇧⌘B</kbd> | <kbd>Ctrl+Shift+B</kbd> |
| Toggle the source control panel | <kbd>⇧⌘G</kbd> or <kbd>⌃⇧G</kbd> | <kbd>Ctrl+Shift+G</kbd> |
| Toggle the Markdown or LaTeX preview | <kbd>⇧⌘V</kbd> | <kbd>Ctrl+Shift+V</kbd> |
| Show the Markdown page beside its source | <kbd>⌃⌘V</kbd> | <kbd>Ctrl+Alt+V</kbd> |
| Split the editor | <kbd>⌘&#92;</kbd> | <kbd>Ctrl+&#92;</kbd> |
| Add the next occurrence to the selection | <kbd>⌘D</kbd> | <kbd>Ctrl+D</kbd> |
| Go to definition, rename | <kbd>F12</kbd>, <kbd>F2</kbd> | <kbd>F12</kbd>, <kbd>F2</kbd> |
| Show quick fixes | <kbd>⌘.</kbd> | <kbd>Ctrl+.</kbd> |
| Format the file | <kbd>⌥⇧F</kbd> | <kbd>Ctrl+Shift+I</kbd> |
| Run the open file in the terminal | <kbd>⇧⌘⏎</kbd> | <kbd>Ctrl+Shift+Enter</kbd> |
| Ask the inline agent | <kbd>⌘I</kbd> | <kbd>Ctrl+I</kbd> |
| Toggle the Agents panel | <kbd>⇧⌘A</kbd> | <kbd>Ctrl+Shift+A</kbd> |
| Open the settings file | <kbd>⌘,</kbd> | <kbd>Ctrl+,</kbd> |
| Show the shortcut hints | <kbd>⇧⌘H</kbd> | <kbd>Ctrl+Shift+H</kbd> |

## More

- [docs/REFERENCE.md](docs/REFERENCE.md): every feature in detail, the language servers and formatters and how to install them, the settings, the command line and agents, the Linux and Android ports, every shortcut, and the limitations.
- [docs/BENCHMARKS.md](docs/BENCHMARKS.md): the memory and speed comparisons, how they were measured, and how to run them.
- [ROADMAP.md](ROADMAP.md): what is planned.
- [BUILD-LINUX.md](BUILD-LINUX.md) and [linux/README.md](linux/README.md): building and installing the Linux version, and what has been checked on it.
- [android/README.md](android/README.md): the Android version.

## License

MIT; see [LICENSE](LICENSE).
