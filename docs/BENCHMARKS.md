# mutible benchmarks

This is the detail behind the comparisons in the [README](../README.md): how much memory mutible uses against the apps people usually use for the same work, and how quickly it does a set of everyday tasks against VS Code and Zed. Each table gives the date, the machine, and the versions it was measured with.

## Memory

The workload runs on a copy of this repository: tests/run_tests.cpp open with clangd, a shell in the terminal, demo/paper/notes.tex typeset by tectonic with the PDF on screen, and one web page. mutible does all of it in one window; the other side is VS Code with only the clangd extension, Chrome with a fresh profile, and Preview for the PDF. Both sides run the same clangd, and every app runs on a scratch profile. A process counts for a side when the app started it or macOS holds the app responsible for it, so WebKit's and Electron's helpers and the language server are included.

On the Mac, the numbers are the physical footprint, the median of five samples after a minute of settling, on an M3 Mac with 16 GB and macOS 27, on 5 December 2026 with mutible 1.6.30, VS Code 1.107.1, and Chrome 158:

|   | Memory | Without clangd |
| --- | --- | --- |
| mutible | 765 MB | 208 MB |
| VS Code, Chrome and Preview | 1,786 MB | 1,213 MB |

Where the Mac's memory went, in MB:

| | mutible side | VS Code side |
| --- | --- | --- |
| The editor | 109 (mutible) | 640 (VS Code) |
| clangd | 557 | 573 |
| The web page and the PDF | 77 (WebKit) | 301 (Chrome) and 210 (Preview) |
| System helpers and the shell | 20 | 63 |

On 21 September 2026, with mutible 1.3.3, the totals were 320 MB against 1,283 MB. clangd on the same file took 87 MB then, and mutible's own process 154 MB.

On disk, Mutible.app 1.6.30 is 19 MB and Visual Studio Code.app 1.107.1 is 659 MB.

On Linux, the numbers are the proportional set size (PSS), the median of five samples after a minute of settling, on an i7-8550U with Ubuntu 26.04 and a virtual display with no GPU, on 14 November 2026 with mutible 1.5.24, VS Code 1.145.2, Chrome 157, and Papers 50.2:

|   | Memory | Without clangd |
| --- | --- | --- |
| mutible | 957 MB | 453 MB |
| VS Code, Chrome and Papers | 2,081 MB | 1,578 MB |

The two systems count memory differently, so compare each table only within itself. `make membench-mac` and `make membench-linux` run the workload on scratch profiles, so you can measure the version you have.

## Speed

The task benchmark drives mutible, VS Code, and Zed through the same twelve tasks with posted keys and clicks, and times each step from its last input to the moment its result showed, read through the Accessibility API, the disk, git, or the screen. The first six tasks are mutible's own features; the last six are ones where VS Code and Zed are expected to be strong. Memory is the peak physical footprint of the app with its helpers and language servers during the task. On an M3 Mac with 16 GB, on 5 December 2026 with mutible 1.6.30, VS Code 1.107.1, and Zed 1.29.2:

| Task | mutible | VS Code | Zed |
| --- | --- | --- | --- |
| Stage one hunk from the uncommitted changes | 0.38 s, 138 MB | 0.40 s, 895 MB | 2.11 s, 557 MB |
| Show a PDF, PNG, MP4, CSV, notebook, and SQLite file | 1.30 s, 216 MB | 8.71 s, 1,197 MB (the CSV as text) | 4.90 s, 262 MB (three refused, two as text) |
| Stop a server left running on a port | 0.15 s, 50 MB | no such view | no such view |
| Open a localhost page in the app | 0.26 s, 344 MB | 0.54 s, 796 MB | no browser |
| Open a 500 MB log and find a line near its end | 2.13 s, 1,174 MB | 4.10 s, 1,412 MB | 1.96 s, 5,357 MB |
| Open a file from Finder, ready to type | 0.25 s, 271 MB | 1.28 s, 719 MB | 0.68 s, 432 MB |
| Go to a definition in another file | 0.48 s, 320 MB | 0.48 s, 1,557 MB | 1.34 s, 522 MB |
| Rename a function across three files | 0.75 s, 376 MB | 0.66 s, 1,640 MB | 2.46 s, 488 MB |
| Replace a string in three files | 0.31 s, 69 MB | 1.34 s, 781 MB | 1.26 s, 558 MB |
| Open a file as it was in an older commit | 0.21 s, 114 MB | 0.55 s, 873 MB | 1.82 s, 487 MB |
| Switch to a light theme | 0.05 s, 68 MB | 0.25 s, 810 MB | 0.07 s, 278 MB |
| Rename a variable with a cursor on each use | 0.24 s, 538 MB | 0.23 s, 814 MB | 0.70 s, 457 MB |

mutible was the fastest, or within 10% or a tenth of a second of the fastest, on all twelve tasks, and had the lowest peak memory on eleven. Its rename timed out on the first run and took 0.75 s when that task was run again on its own.

The other measures, per task, are in each run's report: CPU time of the app's process tree, memory once the app had settled, launch time, and the clicks, key chords, and typed keys each app needed. Each task starts from a fresh copy of a small fixture (a git repository with four commits and uncommitted changes, the media files, a page served on localhost, and Python files for the language-server tasks), and each app runs on a scratch profile. For the definition and rename tasks, mutible and Zed both use basedpyright, and VS Code its Python extension. A language server starts with the first Python file, so one still starting counts in the task's time.

`make taskbench-mac` runs the benchmark on your own Mac. It takes over the screen while it runs, and the terminal it runs in needs Accessibility permission, and Screen Recording for the results read from the screen.
