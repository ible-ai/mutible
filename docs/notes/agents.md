# Agents: the inline agent, Request a Change, the IDE link, the workspace

Area notes moved out of `CLAUDE.md` (see its "Area notes" list). The text
below is as it stood there; section names quoted in it ("see ...") are
found through that list.

## The inline agent, Request a Change and restarting (Mac)

- **The inline agent** (Cmd+I, `AgentPanel.mm`; hover is Option+Cmd+I). What
  has the keyboard decides: a text file in the editor or a Markdown preview (on
  the source) is an edit; an idle terminal a command; anything else (tree, git
  panel, browser, LaTeX preview, picture, busy terminal, another window) a
  task. Cmd+Return in the bar makes any request a task. `MCAgentContext`
  carries blocks, so the bar knows nothing of the views. `MCAgentRun` runs
  `/bin/zsh -l -c 'exec <agent.command> -p --tools Read,Grep,Glob
  --no-session-persistence --output-format stream-json --verbose
  --include-partial-messages'` in the folder, the prompt on stdin (written off
  the main thread: a big buffer outgrows a pipe), five minutes at most, exit
  127 as not installed. stdout is read as it comes into `InlineAgent::Stream`
  on a serial queue of its own (text deltas, tool calls, the result line; no
  JSON at all means plain text, as the GUI suites' stand-ins print), and a
  `preview` of it reaches the bar at most every 80 ms. The prompt
  (`InlineAgent::editPrompt`) asks for SEARCH/REPLACE blocks or an answer;
  `applyEdits` matches each SEARCH ever more loosely about whitespace, all or
  nothing, so typing elsewhere meanwhile does no harm; a SEARCH found in
  several places is taken only where exactly one touches the selection (a
  caret: holds it), else refused (D22, 2026-11-07), and after a match that
  ignored indentation the REPLACE lines are re-indented to the file's. **The
  edit is pending, not made**: the session keeps every request's blocks
  (`_rounds`) and what they make of the buffer (`pendingText`), the bar shows
  `InlineAgent::pendingDiff` (SideBySide's rows and word changes), the lines
  it replaces are tinted red (lines only added: the line above underlined
  green, its break tinted); Return (Keep) applies the rounds again to the
  buffer as it is then, placed by the selection they were shown with moved
  through the user's edits (`InlineAgent::moveOffset`), never the caret of
  the moment, and when that is not the change the bar showed
  (`InlineAgent::sameChange`) the bar shows the new diff and waits for
  Return again; else the result goes in through `replaceSourceWithText:`
  as one undo step; Esc drops it, nothing to restore. A bar closed from
  elsewhere with an edit waiting says in the status bar that it was not made.
  Commands are typed, never run. `make guitest SUITES=agent_panel` streams
  `tests/fixtures/claude/stream` (written to the SDK's message shapes, not
  recorded) through a stand-in script; never run the real Claude Code there. Tasks write the prompt to
  `$TMPDIR/Mutible-agent/` and run `cd <root> && <agent.command> "$(cat
  file)"` in a new terminal tab. Traps: `NSTextView string` is the live
  storage, so "the text before" must be a copy; the bar's place uses line
  fragments up to the caret only (the first Cmd+I once laid out the whole file:
  1.7 s); `firstRectForCharacterRange:` gave nothing usable offscreen.
- **Request a Change** (Shift+Cmd+K, `ChangePanel.mm`, an `MCChangeSession` per
  window): `MCChangeBar` across the top of the right pane, laid out first
  (`layoutChangeBarIn:`), styled as developer mode (an amber stripe, the
  sidebar tinted 13% amber, a DEV pill, the source folder) so it is not taken
  for an ordinary field; its box wraps and grows to 10 lines
  (`heightForWidth:`). Return sends, Shift or Option+Return adds a line, Esc
  (`complete:`) closes. The prompt (`ChangeRequest::prompt`: the request, then
  asking for `make`, CLAUDE.md, and no commit, push or release) goes to
  `$TMPDIR/Mutible-change/request-<pid>-<n>.txt`, and `cd <source> &&
  <develop.command> "$(cat <file>)"` is typed into a new terminal tab (or
  Claude's previous idle one), focused; the whole prompt on the line had
  flooded it, the tab title and zsh's history. Source folder
  (`MCChangeSourceFolder`): `develop.source`, else the checkout the bundle was
  built in, else `MCChangeCloneFolder()` (`~/Library/Application
  Support/Mutible/source`), cloned on first use by one typed line (`(git clone
  --branch v<version> <repo> <dir> || git clone <repo> <dir>) && cd <dir> &&
  claude ...`). "Source" means a Makefile and `mac/src/EditorController.mm`. A 2 s
  timer watches `<source>/Mutible.app/Contents/_CodeSignature/CodeResources`
  (codesign is `make app`'s last step, and that file is its target, so a
  `make` with nothing to do leaves it alone) and offers Restart once it is
  newer and stable. Prompt files whose writer has quit, or a day old, are removed as
  the next is written (`MCRemoveStalePromptFiles`, the inline agent's too).
- **Restart** (`AppDelegate restartIntoApp:resumingIn:source:command:`,
  `MCRestarting`): the quit questions titled "Restart mutible?", leaving
  Claude's terminal out; unsaved tabs come back from backups;
  `applicationWillTerminate` writes `MCRestart` and `MCLaunchAfterExit` spawns
  a detached `/bin/sh` that waits for our pid and runs `open -n
  <source>/Mutible.app`; the new process takes a record under two minutes old
  (`reopenAfterRestart:`), brings every window back from sessions.json
  (written by that same quit; see "Every window comes back") and runs `develop.command --continue` in the
  resuming window (never the record's command, and only in a folder that
  looks like the source). After a restart the user runs the repo's build until the next `brew
  upgrade`. Restart mutible (mutible menu, the status bar's ↻,
  `restartMutible:`; no key, Cmd+R is Refresh) uses
  `NSBundle.mainBundle.bundlePath` (beeps when not a .app).
- `mc-dev` (the user's `~/Code/dotfiles/shell/aliases.sh`) runs the repo's
  build; launching a build registers it with Launch Services, so Finder may
  offer two mutibles (`lsregister -u` it).

## New Agent Task (Mac, A8, 2026-11-18)

- Edit > New Agent Task… (`mutible.agent.newTask`, Option+Shift+Cmd+A,
  beside Shift+Cmd+A's panel; Mac only, no Linux row yet). Core
  `AgentTask.{h,cpp}` (`agenttask:*`): `nameFromPrompt` (first four words
  that say something, ASCII, 32 bytes), `sanitizeName` (a branch and a
  folder: `[A-Za-z0-9._-]`, no `..`, no `.lock`, 60 bytes), `uniqueName`
  (-2, -3), `worktreePath` (`<folder>/.claude/worktrees/<name>`, where
  Claude Code's own go and where `MCAgentModel`, the tree's Worktrees node,
  Compare with Main and Apply to Main look, so nothing of the review is
  new), `insideClaudeHome` (a window on ~ would write ~/.claude: refused),
  `worktreeAddArgs` (`worktree add -b <name> <path> HEAD`), and
  `startCommand`: `cd <wt> && <agent.command> '<prompt>'` when the prompt
  is one line of at most 160 bytes, else `"$(cat <file>)"` from
  `$TMPDIR/Mutible-task/task-<pid>-<n>.txt` (Request a Change's lesson:
  a long line floods the terminal, its title and history). The
  `agenttask:shell` group runs the line through /bin/sh with printf for
  claude: quotes, `$( )`, backticks and `!` arrive as one argument and
  nothing in them runs.
- Also in View > Source Control (keyless; Edit's item keeps the key, the
  keymap's primary being the first visible item), the Source Control
  panel's right click and the agents panel's (a nil-targeted item), since
  round 13's walkers found it only in Edit. `git worktree add`, the exclude
  line and the folder are `MCAddWorktree` (WorktreeMaker.{h,mm}), shared
  with Create Worktree… (docs/notes/git.md); the exclude line's words are
  the core's `AgentTask::excludePattern`/`withExcludeLine`
  (`agenttask:worktree`).
- Mac `AgentTaskBar.{h,mm}`: `MCAgentTaskBar` (a bar across the top of
  the right pane under Request a Change's, blue where that one is amber:
  the prompt box, wrapping and growing to 8 lines, the name field, which
  follows the prompt until typed in, `nameEdited`, and the branch and
  folder it gives) and `MCAgentTaskSession`, owned by `MCAgentWindow`
  (`tasks`, made on first use; EditorController has `newAgentTask:`,
  `agentTaskBarDidChange`, `layoutAgentTaskBarIn:` in
  `relayoutRightArea`, and the colors in `applySettings`). `begin` looks
  at the repository on its own queue (toplevel, HEAD, branch, `status
  --porcelain` count) for the line beside the heading
  (`AgentTask::startsFromText`: uncommitted changes stay behind) or the
  refusal; `start` looks again (so it never trusts a stale look), picks a
  free name against `for-each-ref refs/heads` and the folders, runs `git
  worktree add` (300 s limit), adds `/<rel>.claude/worktrees/` to the
  common dir's `info/exclude` when `check-ignore` says the folder is not
  ignored (never .gitignore), then types the line into a terminal tab
  (`changeTerminalRunning:focus:`, Request a Change's, which makes room
  for Claude's screen) and `[MCAgentModel addTask:]`. The agent command is
  looked for as the language servers' are (`MCResolveCommand`), plus
  Claude Code's old `~/.claude/local/claude` (read only, a shell alias
  names it); not found, the bar says the inline agent's sentence
  (claude.com/claude-code, agent.command).
- The panel: `MCAgentModel tasks` (in memory, newest first, forgotten
  with the folder) and `pendingTasks`, those no indexed session works in
  (its worktreePath, or a cwd in the task's folder, by realpath). Their
  rows (`T <name> | starting · <name> · <age>`) sit above the sessions
  with a blue ring; a click shows the terminal (else Compare with Main);
  the menu has Show Terminal, Compare with Main…, Open Worktree in New
  Window and Copy Worktree Path. Once Claude Code writes its transcript
  the session row stands for the task. Session rows with a worktree gained
  Compare with Main… (`onCompareWorktree`, MCAgentWindow's
  `compareWorktreeAt:`). A worktree page the window has open also shows,
  read-only, on the session's page in a browser (R3's last slice,
  session-host.md, "The window's commit and worktree pages, and
  pictures"): the server reads it with the core's `readWorktree`, only
  for a worktree the folder's repository's `worktree list` names, against
  the branch that list says the main checkout is on; no Apply to Main
  there.
- Checked by `make guitest SUITES=agent_task` (a stand-in claude script;
  the transcript it writes for a SESSION prompt goes to the suite's
  scratch MUTIBLE_CLAUDE_PROJECTS). Not run against a real Claude Code
  session: its folder-trust question for the new worktree is answered in
  the terminal.

## Agent harnesses: Claude Code and Antigravity (Mac, 2026-12-20)

- **Why**: the owner's employer asks for Google's Antigravity CLI (`agy`)
  for agentic work. **The choice** is `agent.harness` = auto | claude |
  antigravity (`Settings::agentHarness`, `agentKind()` against
  agent.command, `developKind()` against develop.command); auto goes by
  the command's program (`AgentHarness::programOf`, the words
  ClaudeHooks::startsClaude used to skip: assignments, exec, env, ...), so
  `agent.command = agy` alone is enough, and `agent.harness = antigravity`
  with no command runs agy for both commands. `antigravity` (the IDE's own
  launcher, like `code`) is not the CLI and stays Claude Code.
- **Core** `AgentHarness.{h,cpp}` (`harness:*`, no I/O, no dependencies:
  Settings.cpp and ClaudeHooks.cpp call it, so every port's list has it):
  `info(kind)` (name, program, install hint, and the capability flags
  `ideLink`, `hooks`, `transcripts`, `planUsage`, `inlineReadOnly`; only
  `ideLink` is false for Antigravity since agy 1.6),
  `inlineShellLine`/`inlineFlags`/`inlineSettings` (agy's deny rules,
  below), `inlinePrompt` (Antigravity's asks it to change nothing),
  `inlineNote` ("" for both since agy 1.6), `withFirstPrompt` (`claude '<p>'`, `agy -i '<p>'`),
  `continueCommand`, `startsAgent`/`isAgentProgramPath` (ClaudeHooks'
  two forward here), `transcriptRoot`. `AgentTask::startCommand` and
  `ChangeRequest::{startCommand,cloneThenStartCommand,resumeCommand}` take
  the kind (Claude Code by default, so their old callers read the same).
  `IdeLink::mentionText(kind, ...)`: agy's prompt takes `@path` and says
  nothing of lines, so `@src/a.ts (lines 40-45)`, a path with white space
  in quotes; a `#` is no trouble to it. `InlineAgent::Stream(kind)` reads
  agy's stream (below).
- **agy 1.1.22, as read** from `--help` (and `agy help <sub>`) and
  antigravity.google/docs/cli (headless, modes, permissions, reference,
  at-mentions), **then checked against two real runs** the owner made
  (2026-12-20; copies, paths made neutral, in
  `tests/fixtures/antigravity/stream`: `read.jsonl`, `agy
  --output-format stream-json --sandbox -p "Read a.py ..."`, and
  `denied.jsonl`, `--mode accept-edits -p "Change a.py ..., then run
  python3 a.py"`). The stream: one JSON object a line named by
  `"event"`, the payload under the same key: `init` (`init.cwd`,
  `init.tools`, `init.permission_mode`: `request-review` in both runs,
  even under --mode accept-edits), `step_update` (`step_index`, `state`
  ACTIVE|DONE|ERROR, `step_type` user_input|agent_response|tool,
  `tool_name`, `text_delta`, `duration_seconds`, `usage`, `tool_info
  {name, parameters, output, error {type, message}}`), `result`
  (`status` SUCCESS|ERROR|..., `response`, `error`, `duration_seconds`,
  `num_turns`, `usage`, `denied_actions [{action, display_name}]`).
  What the runs showed that the docs did not: **a response step's DONE
  line carries only its last piece** (`"\n"`), not the whole text, so
  every `text_delta` is appended, the DONE line's too; a step that only
  thinks and calls a tool has no text at all; the tools in the stream are
  **`read_file`, `edit_file` and `run_command` with `Path` and
  `CommandLine`** (init.tools lists view_file, replace_file_content and
  the rest, which never appeared); a done read has `output` "1 lines, 12
  bytes"; **a refused tool is `state: ERROR`** with `tool_info.error`,
  and **`-p` auto-denies any tool that needs a permission it cannot
  prompt for** (stderr: `jetski: no output produced — a tool required
  the "command" permission that headless mode cannot prompt for, so it
  was auto-denied ...`; the result is still SUCCESS, with an empty
  `response` and `denied_actions`). The parser takes a response step's
  deltas as its text (a new step's text replaces the last, as a later
  Claude turn's does), an ACTIVE tool step as the activity (parameters
  looked up with any case: Path, AbsolutePath, TargetFile, CommandLine,
  Query, ...; edit_file, sed_file and the replace and write tools are
  named as changes), any other state clearing it, and the result's
  `response` as the reply; another status is a failure with `error` (a
  string or `{message}`), and so is an empty response with
  `denied_actions` ("Antigravity gave no answer: it was not allowed to
  run a command, which it cannot ask about when the bar runs it.").
  `answer.jsonl`, `edit.jsonl` and `error.jsonl` are written in the
  recorded shapes. **Not yet seen**: a command that ran (its output's
  shape), a write_to_file or multi-file edit, an ERROR result, a
  subagent.
- **The inline agent with agy** (since agy 1.6, 2026-12-20): `exec agy
  --output-format stream-json --sandbox --settings '<json>' -p "$(cat)"`
  (the prompt is -p's value; MCAgentRun still writes it to stdin, and the
  shell reads it into the argument; at most about 120 KB, well under
  ARG_MAX). **Held to reading** by `--settings` (agy 1.6: "Settings for
  this session only, never saved: a JSON object of settings.json keys"):
  `{"permissions":{"deny":["write_file(*)","command(*)","mcp(*)"]}}`
  (`AgentHarness::inlineSettings`), then the user's own deny and ask
  rules copied from ~/.gemini/antigravity-cli/settings.json (read only;
  `$MUTIBLE_ANTIGRAVITY_DIR` in the checks), since whether agy adds a
  --settings list to the user's or puts it in their place is not
  documented, and either way none of theirs is lost (their allow rules
  are not carried). **Checked against agy 1.6.1** in a scratch folder:
  with no --settings, `--sandbox -p "Run the shell command: echo '# two'
  >> a.py"` changed a.py (so the bar's 1.1.22 line was not read-only in
  1.6.1); with the rules, that command and an edit_file under `--mode
  accept-edits` were refused ("Permission denied for write_file(...).
  Matches user-configured deny rule."), and a read went through
  (`tests/fixtures/antigravity/stream/denyrule.jsonl`: the refused edit's
  step is state ERROR and the result a SUCCESS whose response says so).
  So `inlineReadOnly` is true and the bar's "nothing stops it" note is
  gone, but `inlinePrompt` still asks agy to change nothing, since its
  write tools are refused, not hidden, and it would otherwise try one and
  answer with the refusal. Never `--dangerously-skip-permissions`, never
  `--mode`. --settings is in agy's changelog by 1.5.8 and absent from
  1.1.22's --help; an agy without it refuses the flag and the bar's run
  fails (not tried; the docs say agy 1.6 or later). The three runs printed
  nothing on stderr, so `mcp(*)` is a rule agy takes.
- **Terminals**: tasks, Request a Change and Cmd+Return type `agy -i
  '<prompt>'` (or `-i "$(cat <file>)"`); a restart resumes with `agy
  --continue`. `TerminalView runsAntigravity` (the typed program, or the
  foreground binary named agy) is where Insert @-Mention types; no IDE
  link, so else the clipboard.
- **What hides**: View > Claude Code IDE Link (hidden while the harness has
  no link, on each settings change). The Agents panel's plan usage shows
  agy's own figures ("Antigravity's plan usage", below). The
  Agents panel's hooks line offers agy's hook while the harness is
  Antigravity (below). The Agents panel lists agy's sessions beside
  Claude Code's ("Antigravity's sessions in the Agents panel", below). The
  hints panel's row says "@-mention in Antigravity";
  the menu item keeps the registry's title.
- Trap: agy refuses a bare argument ("Prompts are read only from
  -p/--print, -i/--prompt-interactive, or stdin"), so a task's first
  prompt goes after `-i`, and `-p` takes the prompt as its value; nothing
  in agy 1.1.22 made one run read-only (1.6's `--settings` does).
- **Flags checked against agy 1.6.1's --help** (2026-12-20): `-p`/`--print`,
  `-i`/`--prompt-interactive`, `--output-format stream-json`, `--sandbox`,
  `--mode accept-edits|auto|plan`, `--continue` are as 1.1.22 had them, and
  the stream-json shape is unchanged (a read-only 1.6.1 run matched
  read.jsonl; read_file's output no longer has `<line>:` prefixes, which
  the parser never read). New and not used: `--print-timeout` (the bar
  has its own stop), `--effort`, `--input-format stream-json` (one turn
  per stdin line; the bar runs one turn), `agy agentview`, `--hub`,
  `--remote-agent`.
- **Linux** (2026-12-21, `linux/PARITY.md` 3.10, HANDOFF item 189):
  InlineAgentBar asks its `harness` hook (`agentKind()`) and builds the
  run with `inlineShellLine`, agy's settings.json read through
  `AgentModel::defaultAntigravityDir()`; a task is `withFirstPrompt`.
  Checked by `agent_panel`'s Antigravity steps (a stand-in of another
  name: the flags, the deny rule carried and the allow rule not, the
  answer, the placeholder, `-i`).
- Checked by `harness:*` (including `harness:shell`: the task's line and
  the bar's line through /bin/sh with printf standing in for agy, the
  --settings JSON one word with a user's rule holding a quote;
  `harness:inline-settings`), and the GUI steps in `agent_panel` (a
  stand-in agy streams the fixture: the arguments with --settings and the
  scratch HOME's deny rule carried in, its allow rule not, no note, the
  tool step, the edit kept; its error),
  `agent_task` (a stand-in agy gets `-i` and the prompt; the bar names
  Antigravity) and `idelink` (the item hidden; the mention typed into a
  stand-in agy's prompt, then the clipboard). Those GUI steps were compiled
  in this change, not run.

## Antigravity under another name (Mac, 2026-12-21)

- **Why**: the owner's employer uses an internal build of Antigravity's CLI
  under another program name, which behaves as agy does and may keep its
  data outside ~/.gemini. Nothing may assume the program is `agy`.
- **One source for the program**: `AgentHarness::programPath(kind,
  commandLine)` (the configured line's program word as written, path kept,
  arguments, variables and env/exec wrappers dropped; `info(kind).program`
  only when the line names none) and `programName` (its base name). For
  agent.command: `Settings::agentProgramPath()`. A session runs the whole
  command line (tasks, Request a Change, Cmd+I, `--continue`); a subcommand
  of the tool runs programPath (`AntigravityUsage::shellLine`: `<program>
  usage --json`; the ACP client's `<program> acp` should too). Recognising
  it in a terminal: `startsAgent(kind, line, names)` and
  `isAgentProgramPath(kind, path, names)` take
  `Settings::agentProgramNames(kind)` (agent.command's and develop.command's
  program names when their kind is `kind`) beside the default name;
  `TerminalView runsAgent:` (so runsAntigravity, runsClaudeCode) and
  `lookForClaude` (the hooks offer) pass them. `auto` still knows
  Antigravity only by the name `agy` (`kindOfCommand`): another name needs
  `agent.harness = antigravity`, which REFERENCE.md and the default
  settings file say.
- **Messages name the configured program**: `AntigravityUsage::parse` and
  `failureLine` take the program's name ("corp-agent exited with status
  1"), as do the usage model's time-out line and the panel's "Asking
  corp-agent for the plan's usage…" (`MCAntigravityUsageModel
  programName`). Other text says "Antigravity" (the hooks question, the
  bar's tooltip, the Agents panel's hooks line). The usage model asks again
  at once when the configured line changes, not after its minute.
- **The data folder**: `agent.antigravity-home` (a Path key: spaces kept,
  `auto` or unset is ~/.gemini, a leading ~ the home folder;
  `AgentHarness::antigravityHome(setting, home)`,
  `Settings::antigravityHome(home)`). `AntigravitySessions::cliDir` and
  `AntigravityHooks::hooksPath` now take that folder (`<it>/antigravity-cli`,
  `<it>/config/hooks.json`); `transcriptRoot` takes it as a third argument.
  `MCAgentModel defaultAntigravityDir` ($MUTIBLE_ANTIGRAVITY_DIR still
  first, for the checks) follows it, and a model re-points its index and
  its FSEvents watch when the setting changes; the inline agent reads
  settings.json from there, and `MCAntigravityHooksPath` writes there.
- **agy's own folders vary independently** (`strings` on agy 1.6.1, not
  run): it has `--gemini_dir`, `--app_data_dir` and `--cli_dir_name`
  flags, a GEMINI_HOME and a JETSKI_APP_DATA_DIR variable, and resolves a
  GeminiDir, an AppDataDir and a ConfigDir separately ("failed to resolve
  GeminiDir", "failed to resolve ConfigDir", "CLI app data directory:
  %s"). mutible derives both of its folders from one setting, as asked; a
  build whose cli folder is not named antigravity-cli under its home (a
  different `--cli_dir_name`) would need a second setting for that folder.
- **The hook's flag**: `mutible notify --from-antigravity-hook` is what
  Install Antigravity Hooks… writes since 1.6.38; `--from-agy-hook`, in
  hooks 1.6.37 and earlier wrote, is still parsed (`CliCommand::
  fromAntigravityHook` for both) and `isOurCommand` counts it, so such a
  hook is installed as it stands and is never offered again or rewritten
  for the rename alone (the hook's behaviour did not change).
- **Linux** (2026-12-21): the same settings, read through the shared
  `Settings` (agentKind, agentCommand, agentProgramNames,
  antigravityHome), so another name works there as on the Mac.
- Checked by `harness:choice` (programPath, programName, antigravityHome,
  transcriptRoot's third argument), `harness:settings` (agentProgramPath,
  agentProgramNames, auto not knowing another name, the setting parsed
  and expanded), `harness:lines` (a renamed program end to end: the task's
  line, the bar's line, `--continue`, usage, startsAgent and
  isAgentProgramPath with the configured names), `agyusage:command` (the
  messages in the program's name), `agyhooks:*` (the new flag, the old one
  parsed and its hook counted as installed and not rewritten, hooksPath in
  another folder), `agysessions:*` (cliDir), `settings:default-file`
  (171 keys); the `agents` suite (a stand-in `corp-agent` by full path
  with arguments and `agent.harness = antigravity` driving the usage line
  and its failure line; the sessions read from `agent.antigravity-home =
  ~/Library/Corp Agent`, then leaving the list when the setting goes back
  to ~/.gemini and returning when set again) and the `attention` suite (a
  stand-in `corp-agent` brings the hooks bar, whose tooltip names
  ~/corp-data/config/hooks.json; the hook written there; the terminal
  `runsAntigravity`; the dots through `--from-antigravity-hook` and the old
  flag; a hook of the old spelling counted as installed).

## The waiting dots with Antigravity (Mac, 2026-12-20)

- **What agy's hooks are** (antigravity.google/docs/hooks, its "Antigravity
  CLI" tab, then agy 1.6.1's embedded docs and a live run, below):
  `~/.gemini/config/hooks.json` for every workspace, or a workspace's
  `.agents/hooks.json` (mutible writes only the first; hooks in
  `~/.gemini/antigravity-cli/settings.json` are not loaded). The file maps
  hook *names* to their events (no top-level "hooks" key), each name with
  an optional `"enabled": false`; PreToolUse and PostToolUse take
  `[{"matcher": <regex on the tool name>, "hooks": [handler]}]`,
  SessionStart, PreInvocation, PostInvocation and Stop a list of handlers
  directly; a handler is `{"type": "command", "command", "timeout"}`
  (seconds, 30 by default). stdin is camelCase JSON: hookEventName,
  conversationId, rootConversationId (a subagent's top-level one),
  transcriptPath, cwd, workspacePaths, and per event toolCall {id, name,
  args}, Stop's terminationReason, fullyIdle. stdout is read as JSON; `{}`
  means "allow" for PreToolUse, which is "carry on to the normal permission
  checks", not auto-approval. A failing or silent hook is logged and
  ignored. There is **no event for a permission prompt** and Stop does not
  carry the reply.
- **Core** `AntigravityHooks.{h,cpp}` (`agyhooks:*`): `parseHookInput`,
  `decide` (PreToolUse of ask_question waiting with
  `toolCall.args.questions[0].question`; PostToolUse clear; PreInvocation
  clear; Stop done, USER_CANCELED clear; a subagent's Stop and
  PreInvocation, by rootConversationId, nothing), `notifyArgsFromHook`
  (the same notify request as Claude Code's, the conversation as
  session_id), and the file: `configuration` (one named hook,
  `mutible-waiting-dots`: PreInvocation and Stop for every call,
  PreToolUse and PostToolUse with `"matcher": "ask_question"`, so no other
  tool call starts a process; timeout 10), `merge` (that key set in its
  place or appended, every other key as it was; refused when the file is
  not an object or the key not one; a key the user turned off with
  `"enabled": false` counts as installed and is left alone), `removeHook`,
  `install` and `uninstall` (ClaudeHooks' read, backup and atomic write;
  missing folders 0700, a new file 0600; uninstall backs up, then writes
  the rest, or removes a file that held only our hook, but writes `{}` to
  a symlinked one so the dotfiles file stays). `AttentionBoard::apply`:
  PreInvocation does not clear a mark a question set (a subagent's or a
  parallel model call), only that tool's PostToolUse or typing does.
- **CLI**: `mutible notify --from-antigravity-hook` (and the old
  `--from-agy-hook`, "Antigravity under another name" above;
  `CliCommand::fromAntigravityHook`, `fromHook` set too) prints `{}` on every way out, so agy never logs a
  hook that printed no JSON; outside mutible it does nothing else.
- **Mac** `AntigravityHooksOffer.{h,mm}`: the terminal posts
  `MCTerminalAntigravityDidStartNotification` from `lookForClaude` (the
  typed line's program is agy or the configured program, or a second later
  the foreground binary is), and a bar offers Turn On… once per launch (muted for good by Not
  Now, `MCInstallBarMuted("antigravity-hooks")`), whatever agent.harness
  says, since agy runs in the terminal. mutible > Install Antigravity
  Hooks… and Remove Antigravity Hooks… (`mutible.installAntigravityHooks`,
  `mutible.removeAntigravityHooks`), and the Agents panel's line while the
  harness is Antigravity, run the same two-press flows: the question with
  the JSON, the write, then where it went and the backup. The question,
  the bar's tooltip and the "on" notice say what agy cannot report.
- Checked by `agyhooks:*` and the `attention` suite's last steps (a
  stand-in agy brings the bar, Cancel then Add the Hook into the scratch
  HOME's hooks file beside a user's hook, Stop, PreInvocation and
  ask_question marking tab 2 through the built CLI, another tool's
  PostToolUse and a model call keeping the question, the undo from the
  menu giving the user's file back; since agy 1.6.1, the three matcher
  groups, transcript_full.jsonl handed over as transcript.jsonl, and
  ask_permission marking the tab until its own PostToolUse). The file's
  shape, the stdin field names and `{}` were confirmed by the live run
  above. **Still only a real agy session can confirm**: that the user's
  ~/.gemini/config/hooks.json is loaded (the docs say so), that
  PreToolUse for ask_question and ask_permission fires before agy waits
  for the answer, and that a subagent's events carry another
  conversationId.
- **agy 1.6.1** (2026-12-20): the hook mechanism is unchanged for the
  user's file. Evidence (`strings` on the binary): the hooks guide still
  says hooks.json lives in a "customization root"; the JSON configs guide
  names the roots `.agents/` in a project "or `~/.gemini/config/`
  globally"; the customization prompt lists Skills, Rules, Plugins and
  "MCP Servers (`mcp_config.json`) and Hooks (`hooks.json`)" in each root;
  the changelog since 1.1.22 keeps saying "user and workspace hooks.json"
  and drops neither. What 1.6 added is **Agent Plugins**:
  `plugins/<name>/hooks.json` inside a root (or installed with `agy plugin
  install`), whose handlers may run only a bare program name or a ./ path
  inside the plugin ("hooks.json of plugin %s: %s handler %d has command
  %q, which is not a bare name or a ./ path in the plugin, and is
  skipped"), plus a portable Agent Plugins spec ($schema; SessionStart,
  PreToolUse, PostToolUse, Stop, UserPromptSubmit). That rule is the
  plugins' alone, so mutible keeps writing the user's file and no plugin
  is installed. **Live** (agy 1.6.1, scratch folder, a workspace
  `.agents/hooks.json` with one named hook on every event running an
  absolute path, `--sandbox -p`, read-only prompt): every event fired
  (SessionStart, PreInvocation, PreToolUse and PostToolUse of read_file,
  PostInvocation, Stop), `{}` on stdout was taken quietly (exit 0, no
  stderr), and `--log-file` said "loaded 0 named hooks from 0 hooks.json
  file(s)", then "loaded 1 named hooks from 1 hooks.json file(s)" (the
  user's pass, then the workspace's). stdin, as sent: artifactDirectoryPath,
  conversationId, rootConversationId (equal at the top level), cwd,
  hookEventName, lastUserInput, modelName, transcriptPath (**now
  `.../logs/transcript_full.jsonl`**; transcript.jsonl is still written
  beside it, and `mutibleTranscript` maps the one to the other before
  notify), workspacePaths; PreInvocation adds invocationNum and
  initialNumSteps, the tool events stepIdx and toolCall {args, id, name},
  PostToolUse error and result, Stop continuationActive, error,
  executionNum, fullyIdle, terminationReason. **New tools that wait for
  the user**: init.tools now lists `ask_permission` ("ask for permission
  after a failure due to insufficient permissions") and
  `ask_custom_permission`; the hook has a matcher group each beside
  ask_question's (a group each, not `a|b`: the docs' alternation example
  is written `run_command\|view_file`, which in Go's regexp is a literal
  bar), and their PreToolUse is "Antigravity asks for permission".
  `installed()` wants all three groups, so a 1.6.36 hook is offered again
  and merged in its place. Not testable here: the user's own file being
  read (writing ~/.gemini is not allowed); the owner can put the hook in
  with Install Antigravity Hooks… and run `agy --log-file /tmp/agy.log -p
  hi` in a folder with no .agents: the log should say "loaded 1 named
  hooks from 1 hooks.json file(s)" before the workspace is attached, and a
  terminal's tab should go green when the turn ends.
- **Linux** (2026-12-21, `linux/src/AntigravityHooksOffer.{h,cpp}`):
  the bar alone (Terminal's `onAntigravityStarted`, by the typed command
  or the foreground program after a second), no menu items or panel line;
  checked by `antigravity_hooks_offer`.
- Trap: agy has no hook event for its own prompt before a tool runs, and
  Stop carries no reply, so with agy a session at a permission prompt shows no dot and a
  turn that ends by asking in prose shows done; say so wherever the dots
  are offered for it.

## Antigravity's sessions in the Agents panel (Mac, 2026-12-20)

- **Read from two real sessions** of agy 1.1.22 the owner ran
  (2026-12-20; copies, paths made `@FOLDER@`, in
  `tests/fixtures/antigravity/cli`): `brain/<id>/.system_generated/logs/`
  holds `transcript.jsonl` and `transcript_full.jsonl` (the same steps;
  the first has each tool argument JSON-encoded in a string,
  `"Path":"\"/p/a.py\""`, `"WaitMsBeforeAsync":"5000"`, the second the
  values themselves) and `chunks/` (a copy, one chunk so far); steps also
  leave `steps/<n>/output.txt`. mutible reads `transcript.jsonl`; both
  decode alike. **A step a line**: `step_index`, `source` (USER_EXPLICIT,
  MODEL), `type` (USER_INPUT, PLANNER_RESPONSE, GENERIC), `status` (DONE,
  ERROR, with `error`), `created_at` (Z), `model`, token counts,
  `content`, `tool_calls [{name, args}]`. A USER_INPUT's content is the
  prompt in `<USER_REQUEST>`, then `<ADDITIONAL_METADATA>` and
  `<USER_SETTINGS_CHANGE>` blocks nobody typed. A tool's result is the
  next step, a GENERIC whose content starts "Created At: ...\nCompleted
  At: ...". Tools seen: `read_file {Path}`, `edit_file {Path, Target,
  Replacement}` (its result "Made 1 replacement in <path> starting at
  line 1 (+1/-1 lines)."), `run_command {CommandLine, WaitMsBeforeAsync,
  toolSummary}` (refused: status ERROR, "Encountered error in step
  execution: permission check failed ... user denied permission to run
  command"). **The list**: `conversation_summaries.db`, table
  conversation_summaries (conversation_id, title, preview, step_count,
  last_modified_time, workspace_uris, status, source, project_id,
  agent_name, parent_conversation_id, nesting_depth, not_fully_idle,
  killed, last_user_input_time, raw_summary, ...); title was "" for both,
  preview the prompt, status CASCADE_RUN_STATUS_IDLE, workspace_uris
  `["file:///<cwd>"]`, times text "2026-12-20 21:17:39.679758+00:00";
  WAL, with -wal and -shm beside it while agy runs.
- **Core**: `AgentTranscript::antigravity()` (a second Format; agy's tools
  named as Claude Code's, read_file Read, edit_file and
  replace_file_content Edit, multi_replace_file_content MultiEdit,
  write_to_file Write, run_command Bash, grep_search Grep, find_by_name
  Glob, so `AgentIndex`, `AgentEvidence` and `AgentEdits` read both
  alike; calls carry no id, so the k-th call of step i is answered by step
  i + 1 + k, ids `agy-step-<n>`; `formatFor(path)` picks the format by the
  path's `/.system_generated/logs/transcript.jsonl`, so
  `AgentEvidence::Reader(transcript)` and `AgentEdits::collect` need no
  change at their callers). `AgentEdits::changesFromInput` reads
  edit_file's Target and Replacement (and, unseen, the docs'
  TargetContent, ReplacementContent, AllowMultiple, ReplacementChunks,
  CodeContent), each through one more JSON decode. `AgentIndex::Options::
  catalog`: sessions another agent lists itself, each with its folders,
  ids, title, preview, times and whether it is done; a catalogued
  session's folder comes from the list on every refresh (its lines have
  none), its transcript is read from where the last read stopped, a
  subagent carries its parent's id as its session id and its own as its
  agent id, as Claude Code's do. `AgentIndex::mergeRows` puts two
  indexes' rows in one list, groups kept. `AntigravitySessions`
  (`agysessions:*`): the database read through `SqliteRead::Database`
  (mode=ro, query_only, the read-only authorizer; immutable=1 when no
  -shm is beside it), its path resolved first (SqliteRead's
  SQLITE_OPEN_NOFOLLOW refuses a path through any symlink, /tmp
  included); columns by name; `workspacePaths` (whole URIs from a list
  the 2,000-byte cell cap cut short), `finished` (killed, or IDLE and
  not not_fully_idle, or a status that says it ended), `isInlineRun` (a
  preview that starts with the inline agent's preamble: the Cmd+I bar's
  own `agy -p` runs are left out), `catalog`, `catalogReader`.
  `AgentView::taskMatches`: a task's "starting" row goes when a session
  works in its worktree (Claude Code's cwd, agy's workspace) or, for a
  workspace wider than the worktree, when the session's first prompt is
  the task's and it began at most a minute before the task.
- **Mac**: `MCAgentModel` keeps a second index for agy
  (`$MUTIBLE_ANTIGRAVITY_DIR`, else `~/.gemini/antigravity-cli`), always,
  whatever agent.harness says, since agy may run in a terminal anyway;
  FSEvents watch its folder with the others (a write to the database's
  -wal is an event), or ~/.gemini until agy makes it, never further up
  (the Claude folders' "nearest folder that exists" would have watched
  the whole home folder on a Mac without agy). Rows merge newest first; `MCAgentWork.agent` is
  "Antigravity" for its rows, and `whereText` leads with it ("Antigravity
  · branch"), so the detail line says whose session it is. The empty
  panel's note names the harness's folder. The Evidence page says
  "Antigravity" where it said "Claude" (who wrote, the info line, a
  refused edit's note) and takes its folder from the model's session,
  since agy's lines name none.
- Checked by `agysessions:*` (the fixture tree built in a scratch folder,
  its database made by sqlite3 in WAL mode: the rows, read-only with no
  file made beside it, a row agy has not checkpointed seen while its
  writer is open; the format on both recorded transcripts; the index's
  rows, nesting, counts and incremental reads; the Evidence entries and
  the refused command's output; the edit's before and after) and the
  `agents` suite's last steps (a scratch HOME's ~/.gemini/antigravity-cli
  from the fixtures, a window on its folder: two rows named Antigravity,
  the subagent under its session, a task's starting row gone, the edit's
  Evidence and the read session's answer). Those GUI steps were compiled
  in this change, not run.
- **Still guesses** (the reader is tolerant of them): what a command that
  ran leaves (its output's shape, in a GENERIC's content or in
  steps/<n>/output.txt), write_to_file's and multi_replace_file_content's
  arguments, several tool calls in one step answered in order, a
  subagent's row and transcript (parent_conversation_id, nesting_depth,
  its USER_INPUT's source), a running session's status, a title agy
  fills in, and a long session's transcript.jsonl beside its chunks/.
- **Linux** (2026-12-21): `AgentModel`'s worker builds a second
  `AgentIndex::Index` over the catalog and merges its rows; the folder
  follows `agent.antigravity-home` on the 2 s poll; Evidence takes the
  session's folder from the panel. Checked by `agents`' part four.
- Trap: agy's tool arguments in transcript.jsonl are JSON inside JSON
  strings; read one without the second decode and a path keeps its
  quotes, and a file never matches.

## Antigravity's plan usage (Mac, 2026-12-20)

- **Source**: `agy usage --json` (agy 1.5.22 added `agy usage`, the same
  as `agy -p "/usage"`; 1.6.1's output is
  `tests/fixtures/antigravity/usage/weekly.json`): one line, `status`,
  `response` (a tab-separated table), `command.data {description, groups
  [{name, description, buckets [{id, name, description, window,
  remaining_fraction, reset_time}]}]}`. The changelog adds what the
  parser also takes: `remaining_amount` for a counted bucket, both left
  out when agy has no figure, no reset time, groups with no buckets (a
  shared-pool Workspace plan). It took about 2.5 s and leaves no process
  behind (its pipes close).
- **Core** `AntigravityUsage.{h,cpp}` (`agyusage:*`): `parse` (the last
  JSON line, so a warning before it is harmless; a status that is not
  SUCCESS or no data is an error in agy's words), `describe` ("Gemini
  Models: 92% of the weekly limit left; it resets in 6 d 18 h.", a count,
  no figure, none left, under 1%, a group's description when it has no
  buckets), `shellLine` (`exec '<agent.command's program>' usage --json`,
  through `AgentHarness::programPathOf`, which keeps the path
  `programOf` strips), `failureLine`, `kMinInterval` (60 s).
- **Mac** `AntigravityUsageModel.{h,mm}`: one per app; `/bin/zsh -l -c`
  the shell line on its own queue with the inline agent's PATH, both
  pipes drained, stopped after 30 s; at most once a minute and never two
  at once however often `refresh` is called (the Agents panel calls it on
  every reload, its model's changes and its 30 s timer; Claude Code's
  forecast reads at most every 5 s, so agy is never asked more often);
  posts MCUsageModelDidChangeNotification. `MCUsageView` shows its lines
  while agent.harness is Antigravity (agy's description as the tooltip,
  no "Log plan usage" action, its height without it), Claude Code's
  forecast otherwise, switching on the next refresh.
- Checked by `agyusage:*` and the `agents` suite's plan usage steps (a
  stand-in agy named by agent.command prints the fixture: the line, the
  tip, no action, `usage --json` as its arguments; five reloads run it no
  more; its failure's line; Claude Code's forecast and action back).
  **Only the owner can see** the real panel with a signed-in agy.
- **Linux** (2026-12-21): `AntigravityUsageModel` in
  `linux/src/UsageView.{h,cpp}`, `$SHELL -l -c` on a thread of its own,
  the same limits; checked by `plan_usage`'s Antigravity steps.

## An editor connection for Antigravity (phase 1, 2026-12-20)

The design and its options are in `.grades/agy-editor-connection.md`
(not in the repo). What agy 1.6.1 offers an editor, **recorded** in a
scratch folder (`agy acp --sandbox --gemini-dir <scratch>`, so nothing
under ~/.gemini; fixtures in `tests/fixtures/antigravity/acp` and
`.../hooks`, read by `agyreview:*`):

- **Interactive agy has no IDE link**: no lock file, no env variable, no
  `/ide`; `agy --ide-mcp-port` is refused ("flags provided but not
  defined"); `--settings` refuses `mcpServers` ("unknown setting"). The
  only ways in from a terminal are a global `~/.gemini/config/mcp_config.json`
  entry (or a plugin) and hooks.
- **`agy acp`** (ACP over stdio, newline-delimited JSON-RPC, protocol
  1): initialize advertises loadSession, image/audio/embeddedContext,
  session resume/close/load/list/fork, http MCP, three authMethods (the
  saved Google login works with no `authenticate`). session/new answers
  `modes` (default, accept-edits, auto, plan), `models` and
  `configOptions`, then sends available_commands_update and usage_update.
  A turn streams session_info_update (a title), tool_call and
  tool_call_update (agy's own tool names in a `name` field: read_file,
  edit_file, write_file, run_command, `mcp_<server>_<tool>`,
  call_mcp_tool; `kind` read, edit, execute, other; status in_progress,
  pending, completed, failed), agent_message_chunk with a `messageId`,
  agent_thought_chunk and usage_update; the reply is `{stopReason,
  usage}`. **agy never called fs/read_text_file, fs/write_text_file or
  terminal/create**, though the client offered them: it reads, writes
  and runs commands itself. session/request_permission comes for edits,
  writes, commands and MCP tools, with two options only (`allow`
  allow_once, `deny` reject_once) and an id that is a string ("1"); its
  diff is the hunk alone (Target/Replacement, no line numbers), the
  completed update's diff the whole file. A denied call is `failed` and
  the turn ends with no reply. Plan mode wrote its plan as a Markdown
  artifact in the brain folder; no ACP `plan` update came. An embedded
  `resource` (an unsaved copy) was used as sent; a `resource_link` with
  `#L10-12` made agy read those lines itself.
- **`agy acp --ide-mcp-port P`** runs `nc 127.0.0.1 P` and talks MCP
  (newline-delimited JSON-RPC) as `antigravity-client`: `server/discover`
  first (-32601 is fine), then initialize at 2025-11-25, tools/list; the
  tools are loaded up front as `mcp_ide-tools_<name>` (agy called
  getOpenEditors unasked in plan mode), each call asking permission.
  Anyone on the machine can connect to that port first; it has no token.
  An HTTP MCP server in session/new gets its `Authorization` header, but
  its tools load lazily (agy reads a schema file, then `call_mcp_tool`).
- **PreToolUse hooks gate edits** (a workspace `.agents/hooks.json` under
  agy acp): agy waited 35 s for the hook; `{"decision": "deny", "reason"}`
  refused the call and the model read the reason; `"auto_approve"` ran it
  with no prompt; **`"allow"` still prompted**; `overwrite` of
  Replacement changed what was written (the model is told). Core
  `AntigravityReview` (prototype) builds those answers;
  `IdeLink::McpServer` now answers a method it lacks with -32601 before
  initialize too, so agy's `server/discover` gets "not found".
- Trap: a PreToolUse hook's `"allow"` is not an approval; only
  `"auto_approve"` skips agy's own prompt.

## The ACP client (phase 2, option A; PR 1, 2026-12-21)

The owner chose option A: an agent conversation in a pane of mutible's
own, over the Agent Client Protocol. The plan, its PRs and the UI choices
waiting for the owner are in `.grades/agy-editor-connection.md`, "Phase 2
plan (option A)". PR 1 is the client with no UI:

- **Core** `AcpClient.{h,cpp}` and `AcpConversation.{h,cpp}` (`acp:*`, in
  `tests/acp_tests.inc`), tool-neutral (Claude Code through an adapter
  and Gemini CLI speak it too). `Acp::LineSplitter` frames stdout (64 MB a
  line at most, a longer one dropped whole); `Acp::Client` makes the
  requests (initialize, session/new, load, resume, list, prompt, the
  session/cancel notification, set_mode, set_model, set_config_option),
  keeps the table of those awaiting an answer, feeds session/update into
  each session's `Acp::Conversation`, and holds permission requests until
  `answerPermission`. It offers no fs and no terminal, and answers
  fs/*, terminal/* and any other request it lacks with -32601 at once.
  The conversation joins message and thought chunks by messageId **within
  a turn** (Trap: agy's ids, "step-3", come again in later turns), contiguous
  chunks without one, and applies tool-call updates field by field
  (content replaced whole); an unknown update kind is counted
  (`ignoredKinds`) and never fatal. `Acp::launchLine(kind, agentCommand)`
  is `exec <the program agent.command names> <AgentHarness::acpArguments>`:
  never a program name written in (an employer's build of agy has
  another name); `acpArguments` is `{"acp"}` for Antigravity and empty
  for Claude Code. A TODO there names `AgentHarness::programPathOf`, which
  the change making the harness generic may rename.
- **Tests** replay every recorded `agy acp` session
  (`tests/fixtures/antigravity/acp/*`, `hooks/*-acp`): each line the probe
  sent is made again with the client's own calls and must equal it (agy
  accepted those), each line agy sent is received, and the conversation
  is checked against what the run did.
- **Recorded for this PR** (agy 1.6.1, `agy acp --sandbox --gemini-dir
  <scratch>`, nothing under ~/.gemini): `acp/cancel-config-list.jsonl`
  (set_config_option answers the options; set_model answers `{}` and
  sends config_option_update; a turn cancelled at its permission request,
  answered "cancelled", fails the call as "user denied permission" and
  ends `stopReason: "cancelled"`, as does one cancelled mid-answer, its
  text kept; session/list's shape) and `acp/load-resume.jsonl`
  (session/load in a new process replays user_message_chunk without ids,
  the finished tool call and agent_message_chunk, then answers the modes,
  models and options; no thoughts, no title; session/resume replays
  nothing and sends the title).
- **Mac** `AcpProcess.{h,mm}` (`MCAcpProcess`): `/bin/zsh -l -c <line>` in
  the folder with the inline agent's environment, stdout framed on a
  queue of its own and delivered a batch at a time on the main thread,
  writes on a serial queue (F_SETNOSIGPIPE on its stdin), the last 16 KB
  of stderr, `onExit` after the last line, `closeInput`, `stop` (SIGTERM,
  then SIGKILL). Not wired to any UI yet.
- Checked by `make guitest SUITES=acp`: a stand-in agent under another
  name (`tests/fake_acp.py`, shared with the GTK port's `acp` suite, replaying read-edit.jsonl with the
  client's own ids) started from agent.harness = antigravity and its
  agent.command, the client driven through both turns and the permission
  (allowed), a 3 MB line whole, closing stdin ends it, `stop` ends one
  that ignores it (status 143).

## The Antigravity Conversation pane (phase 2, option A; PR 2, 2026-12-21)

The owner's ten decisions for the whole pane are in
`.grades/agy-editor-connection.md` ("Owner's decisions, in one list", now
decided). PR 2 is the bare pane:

- **Core** `AcpPane.{h,cpp}` (`acp-pane:*`, `tests/acp_pane_tests.inc`):
  `Acp::Pane`, what a pane does and shows with no process and no view.
  `started(PaneAgent)` makes a fresh `Acp::Client` and gives initialize;
  Initialized sends session/new in the pane's folder; a prompt typed
  before the session is ready waits (`pending`) and goes on SessionReady;
  `needsProcess` (a prompt waits, no process) tells the port to start one,
  `wantsStop` (the session refused) to end it. `rows()` are
  the user's prompts, agent messages, thoughts, one
  row per tool call with its state ("running", "done", "failed",
  "waiting for you" while a permission request for it waits), notices
  ("Stopped." for a turn ended `cancelled`, a prompt's error, the process
  ending mid-turn) placed among the entries by their index, and earlier
  processes' rows kept above the new session's. `status()`: Starting,
  working, waiting for the user's answer, Stopped, **not installed**
  (exit 127 before a session: zsh's "command not found" and "no such
  file"), **not signed in** (session/new or initialize refused with ACP's
  auth_required -32000, or a message about signing in, or stderr saying so
  before the session), a failure with stderr's last line, and
  Unavailable (the harness has no ACP server). The program's name in
  every message is the configured one (`PaneAgent::program`). Replayed
  against read-edit (up to its permission) and cancel-config-list, with
  the recording's request ids mapped to the pane's and requests the pane
  does not make (set_config_option, session/list) left out.
  `Acp::Event::code` now carries the agent's error code.
- **Mac** `ConversationSession.{h,mm}` (`MCConversationSession`: the
  window's MCAcpProcess and Acp::Pane; the line from the settings at each
  start, `Acp::launchLine(agentKind, agentCommand, acpSandboxArguments
  when agent.conversation-sandbox is on)`, never a program name written
  in; a process that ended is kept in a set until reaped when its window
  closed), `ConversationPane.{h,mm}` (`MCConversationPane`: header with
  the name, the title, and for the agent Start or, while it runs, a menu
  with Stop Antigravity (since PR 5: two buttons said "Stop" during a
  turn, and only the turn's does now); the status line;
  the conversation, below; the composer: Return sends, Shift or Option+Return
  a line, Esc clears; Send is Stop while a turn runs), and
  `EditorController+Conversation.mm` with its Ivars header.
- **Where it goes**: the side slot, the browser's place. Showing the pane
  sets `browserVisible = NO`; `conversationShown` is "wanted and no
  browser over it", so a browser shown later takes the slot and the pane
  comes back when the browser goes. Layout's hooks: `relayoutRightArea`
  lays it out at `browserRect` (`showSide`), Maximize Pane's
  `MCPaneBrowser` is the side slot whichever holds it,
  `paneWithKeyboard`, the divider (`makeSideDivider`, made by whichever
  comes first; a drag to the right edge hides whichever shows and brings
  the same one back, `_sideDragHidConversation`), the terminal bar's
  drag to the top, `collapseRightAreaIfEmpty`, `toggleEditor`'s focus
  (`sidePaneShown`, `focusSidePane`). Width: its own since 2026-12-21
  (below, "Its idle stop and its own width").
- **The key** (⌃⌘I, VS Code's Open Chat, id `workbench.action.chat.open`;
  every menu key was dumped first, and only Show When Created's ⌃⇧⌘I is
  near, after it in the menus): hidden, it shows the pane with the
  keyboard in the composer (starting the agent the first time); shown
  without the keyboard, it gives it; shown with it, it hides.
  `MCConversationValidateMenuItem` titles the item "Antigravity
  Conversation", or "(needs agent.harness = antigravity)" and off while
  the harness has no ACP server.
- **The setting** `agent.conversation-sandbox` (off by default; the
  owner's decision 9): `--sandbox` after `acp` (AgentHarness::
  acpSandboxArguments).
- **Built since**: the idle stop, and the pane's own width (below).
- Checked by `acp-pane:*` and the `acp` suite (a window of its own: the
  item and key, the item under Claude Code, the key opening the pane in
  the browser's place with the composer focused, the stand-in
  `fake_acp.py --live` started as `corp-agent-live acp`, a reply whose
  first chunk shows before the stand-in lets the rest go, the tool row,
  Stop cancelling a turn that waits for session/cancel, the header's
  Stop and a message starting it again below, the key hiding and showing
  the pane, the not-installed and not-signed-in lines with `--sandbox`
  passed, and the window's close ending the agent by its recorded pid).
- Trap: a refused session makes the port stop the process, so the pane's
  exit must keep "not signed in" rather than read the stop as the user's
  (Pane::exited checks the refusal before `stopping`).

### Its permission requests (PR 4 of the plan, made before PR 3; 2026-12-21)

- **Core** `AcpAsk.{h,cpp}` (`acp-ask:*`, `tests/acp_ask_tests.inc`):
  `makeAsk` reads a request (an edit's diffs, a command and its folder,
  an MCP tool's server, name and arguments, else its title and
  arguments), `placeEdit` puts an edit in the file as it is now, and
  `askText` is every word and button of the bar. agy's MCP calls come in
  two shapes (`mcp_<server>_<tool>`, and `call_mcp_tool` with
  ServerName, ToolName and Arguments). Nothing is cut, control and
  bidirectional characters are written out (`plainlyShown`), and
  arguments that are `true` (AllowMultiple) are listed. Titles: Allow and
  Deny for a lone allow_once and reject_once (the only two with keys, so
  no key gives more than once), the agent's words for the rest; the
  answer is always the agent's optionId.
- **Placing** is `EditPlacement::replace` (tool-neutral,
  `AntigravityReview::apply` uses it): the old text exactly once, or the
  hunk is shown alone with the reason, also with AllowMultiple, `Append`,
  several files, a file that is not text, or one over 16 MB.
- **Which one waits** (`Acp::Pane::ask`, `askId`, `asksWaiting`,
  `answer`): the first; `answer` takes its number and does nothing for
  any other. The number is the process's count and the client's own
  (`Permission::number`). The client also answers "cancelled" to a
  request that crossed session/cancel, replaces one sent again under the
  same id, and drops one the agent takes back (`$/cancel_request`, from
  the schema, not seen from agy).
- **A denial's reason** waits in the pane (a row "sent when this turn
  ends") and is the next prompt, "Denied: <reason>", on the turn's end;
  a turn stopped or an agent gone leaves it shown with "Not sent.".
- **Mac** `ConversationAsk.{h,mm}` (`MCConversationAsk`: reads the file
  off the main thread, the comparison, what a press does; its host is
  `EditorController+Conversation`), `ConversationAskBar.{h,mm}` (the bar,
  in the composer's place through the pane's `asking`; the draft stays),
  and `MCComparison`'s ask mode (`docs/notes/viewers.md`).
- **What keeps a press honest**: Allow and Deny are off for 0.4 s after a
  request appears or what it shows changes (`settleTime`), so a press for
  the one before cannot land on it; a held key and a double click's
  second click answer nothing; Allow places the edit again and, when the
  file is not what was shown, shows it as it is now and answers nothing;
  unsaved changes in any window are saved first (`saveTab:`), and a save
  that fails allows nothing.
- **Keys**: `mutible.conversation.allow` and `.deny`, `When::Request`
  (`docs/notes/settings-and-keys.md`). Command+Delete in the reason with
  text in it is the field's; Command+Return there does not allow (a note
  says why), since many boxes take it as "send", and Return denies with
  the reason.
- **Keyboard**: the bar takes it over from the composer it covers and
  gives it back; from anywhere else it stays. When a comparison that had
  it closes, it goes to the pane, so a second Command+Return does not
  add a line to the file shown next. `userIsInDocument` leaves the pane
  out, so an edit asked for while you type in the pane shows its
  comparison at once, and one asked for while you type in the editor
  opens it in a tab beside yours.
- Checked by the `acp` suite's `AcpPermissionSteps`, the stand-in asking
  what `ask.json` says and carrying out what is allowed. The look needs
  the owner's eyes, and so do the real keys.
- **Trap**: agy numbers its permission requests from "1" again in each
  process, so a press must be matched by the pane's own number, never by
  the request's id.
- **Trap**: the first Allow answered can bring the next request up under
  the same pointer and key; without the wait, a double press allows a
  request nobody read.

### What it draws (PR 3 of the plan, 2026-12-21)

- **Core** `AcpRows.{h,cpp}` (`acp-rows:*`, `tests/acp_rows_tests.inc`,
  replayed against every tool call in agy's recordings): `readLink`,
  `messageRuns`, `thoughtLine`, `toolRow` and `toolDetail`, `planSummary`,
  `contextMeter`. A row is named by the call's arguments (the command, the
  file, the MCP tool), not the agent's title. A command agy calls
  completed with another exit code than 0 reads "exit 2" in the error
  color; a call whose turn ended before it did reads "stopped". An edit's
  line counts are made once, as the diff arrives (`Diff::added`).
- **Agent text is untrusted.** `readLink` is the only way to something
  that opens: `file://` on this computer (no host, so no share is
  mounted), a path, or http(s). `messageRuns` turns pictures and media,
  local ones too, into links to them, clears "mermaid" (mmdc would be
  handed the text), and leaves a link to anything else as its words. On
  the Mac every link's value is an `MCConversationLink` object, not an
  address, so AppKit's own Open Link, dragging, and previews have nothing
  to open, and an agent cannot write one. `openMarkdownLink:` must not be
  used for agent text: it hands any scheme to NSWorkspace.
- **What changed**: `Pane::items` gives each row a key (kept for the
  pane's life; the process's count and the entry's place) and a stamp
  that moves whenever the row would (the entry's or call's `version`,
  waiting, live), without making text. `MCConversationTranscript`
  (`ConversationTranscript.{h,mm}`) puts again only rows whose stamp or
  opened state differs, and of a message only the MarkdownPage pieces
  from the first that differs (`markdownFragmentForRuns:from:to:width:`,
  then `MCFitMarkdown`). Streaming a paragraph into 300 messages is about
  2.5 ms, against 190 ms for all of it. The pane draws at most every 80
  ms, and at most a quarter of the time when a draw is slower.
- **What stays**: the selection's ends and the character at the view's
  top move along with each edit (`replace:with:`). It follows the end only
  when it was there; sending goes to the end; opening a row never scrolls.
  While the mouse is down nothing is drawn (`_mouseDown`), and a click's
  own edit waits for the button.
- **A finished edit's comparison** (`openConversationChange:`) has no
  `askPrompt` and no `decisionPrompt`, so no Allow or Deny, and never
  takes the preview tab of a request that waits.
- **The plan** (`ConversationPlan.{h,mm}`) is over the composer while the
  turn that sent it runs, and after it while a step is left, until the
  next prompt. No recording of agy 1.6.1 has one.
- Checked by the `acp` suite's `AcpRenderingSteps` (`AcpRendering.mm`),
  the stand-in playing `play.json`.
- **Trap**: a text block's margin is drawn in its background color, so the
  room above a box is the padding of an unseen block round it (`Spaced`).
- **Trap**: the last turn's tokens come with the prompt's answer
  (`usage`), not with usage_update, so the tooltip has none until a turn
  has ended.

### What goes with a message (PR 5 of the plan, 2026-12-21)

- **Core** `AcpContext.{h,cpp}` (`acp-context:*`,
  `tests/acp_context_tests.inc`): `Attachment` (a file, its lines, a
  folder, a picture), `Draft` (the message being written: the editor's
  selection and the user's own), `chipOf` (what a chip says, before it is
  sent and after), `promptBlocks`, `look` and `movedLines`, `typedAt`,
  `imageType` and `imageRefused`.
- **Only a chip is sent**, and it says what goes. `submit:` looks at every
  chip again, shows them, and sends those. Nothing outside the folder is
  added but by a drop, a paste, Option+K, or the selection's own chip.
  Without a selection the open file is not attached, and nothing is in a
  window over SSH (the agent runs on this Mac).
- **Blocks**: a saved file is a `resource_link`, `#L10-12` for lines
  (`acp/attach-deny-run.jsonl`: agy read exactly those). Unsaved text is a
  `resource` with the chip's lines alone and the same `#L` in its uri. With
  no `embeddedContext`, or over 1 MB, the link goes with the lines as they
  are in the saved file, and the chip says "saved file". Until the agent
  has answered initialize it is taken to take both; the chips are said
  again when it has.
- **Lines at sending time**: a chip keeps the text its lines are of
  (`basis`), and `look` carries them over by LineDiff. A prompt typed
  while the agent starts is looked at when its session is ready
  (`Pane::setLook`), not when Return was pressed. Lines deleted: the chip
  says so, nothing goes, and an undo brings them back.
- **The selection** (`Draft::select`) comes from
  `conversationSelectionChanged`, called once a run-loop turn by the
  editor's `textViewDidChangeSelection:` and by `updateTitle`. Removed, it
  stays off until another selection in that file, or none; another tab and
  back is not another. Sent, it stays while it is selected.
- **Mac** `ConversationContext.{h,mm}` (`MCConversationContext`: the draft,
  drops and pastes, the list), `ConversationChips.{h,mm}`,
  `ConversationPicker.{h,mm}` (the list's view, never the first
  responder). `MCConversationContextHost` is the window's part. Quick
  Open's list is `MCQuickOpenList` (`PalettePanel.h`): the palette's own
  cache, walk, recent files, and ranking.
- **The list's keys** come through the box's `doCommandBySelector:`
  (`takesCommand:`). Return with it open never sends; with nothing to pick
  it closes it. Esc closes it for that word. It opens by typing, never by
  moving the caret.
- **Pictures**: PNG, JPEG, GIF, and WebP go as they are, told by their
  first bytes; TIFF, HEIC, and BMP are made PNG. 10 MB each, 15 MB a
  message (they are a third longer in base64). A paste takes text before a
  picture beside it (a spreadsheet's cells are both); a drop takes the
  picture.
- Checked by the `acp` suite's `AcpContextSteps` (`AcpContext.mm`): the
  prompts the stand-in got, compared whole. `caps.json` and
  `commands.json` say what it takes and offers. A real drag, a real
  screenshot, and the look need the owner.
- **Trap**: a scroll view given a background loses its own layer's border
  when AppKit next displays it, so the box's border is a view over it
  (`MCBoxEdge`).
- **Trap**: TextKit breaks a line between an attachment (a chip's icon)
  and the word after it; `shouldBreakLineByWordBeforeCharacterAtIndex:`
  keeps them together, so what is copied holds no joiners.
- **Trap**: a text view that takes no pictures leaves Edit > Paste off
  for one, so `validateUserInterfaceItem:` answers for it.

### Its modes and past conversations (PR 6 of the plan, 2026-12-21)

- **Core** `AcpModes.{h,cpp}` (`acp-modes:*`): `pickersOf` makes the row
  under the box from what the session offers, the mode first (from
  `modes`; the "mode" option agy also sends is the same thing and is left
  out), then each select of `configOptions`. The `models` list is unstable
  and not used. `modeAsks` says whether a mode always asks: only ids known
  to (default, normal, ask, plan, manual, read-only) whose words do not
  say otherwise, so a mode nobody knows stands out.
- **A mode seen not to ask** (2026-12-21, from the real agy): agy 1.6.1's
  Default says "Ask before edits and commands, per your permission
  settings", and the last words are the ones that count. It asked before
  every command, but whether it asked before an edit depended on the
  settings, the folder and presets agy fetches: with a fresh
  `--gemini-dir` it edited files in the folder unasked everywhere, and
  with the owner's settings it asked in a folder under the home folder
  and not in one under `$TMPDIR`. So the pane watches: an edit, deletion
  or move of a file in the conversation's folder that completes in a turn
  of this process with no permission request for it marks the mode on
  (`Pane::judgeTools`, `Picker::actedUnasked`, `seenUnasked`, `asks`).
  The conversation says it once ("Antigravity edited words.txt without
  asking you. In Default mode it does not ask before every edit, so the
  mode is marked."), the button stands out with its own tip, and the menu
  marks it, for the pane's life. Files outside the folder do not count
  (Plan wrote its plan in agy's own folder unasked), but for one under
  agy's temp grant since 2026-12-21 ("Default marked up front", below),
  nor do commands (one
  run unasked was let through by the user's own rules), nor a replayed
  history.
- **What the real agy 1.6.1 did** (2026-12-21, `acp/live-*.jsonl`,
  `acp-pane:live-*`, `acp:replay-live-*`): Accept edits asked before a
  command; Auto ran one unasked; Plan read, wrote its plan to
  `<gemini dir>/antigravity-cli/brain/<session>/implementation_plan.md`
  unasked and left the file alone. A change of mode while a request
  waits is answered at once. It never sends two permission requests at
  once: two commands in one turn are asked one after the other. Denied
  with a reason, the reason went as the next prompt and it did as told.
  session/list leaves out a session with no turns and one made by
  `agy -p`, though session/load opens the latter; a loaded session comes
  back in Default whatever it was left in. The chips' blocks (a link with
  `#L5-6`, a copy of unsaved lines, a folder link ending in "/", a PNG)
  were all read as meant. Not signed in is -32000 "Authentication
  required" to session/new, and the process exits 0 once stopped.
- **The mode on show is the agent's**, never the one asked for: a pick
  reads "Default → Plan" until the agent has answered, and stands out if
  either does not ask. Shift+Tab waits 0.35 s before it sends
  (`cycleMode`, `sendPicks`), so the modes passed on the way to Plan are
  never turned on. A prompt sent meanwhile waits for the picks, and is
  "Not sent." when one is refused.
- **The mode remembered** (the owner's decision 8) is per harness, in the
  defaults (`conversationMode.<name>`), written only by a pick the agent
  took. It is set after session/new and before the first prompt; one no
  longer offered is left alone, so the agent's default holds. The agent's
  own change is said in the conversation and not remembered. A session
  opened again keeps the mode the agent gives it.
- **Going to another conversation** (`newConversation`, `openPast`):
  `switchWarning` says what would be lost (a turn, a message not sent, a
  waiting request) and the Mac asks. The turn is then cancelled, the new
  session/new or session/load goes to the same process, and prompts wait
  for it. Updates of the session left are dropped. session/close is not
  sent: agy names the ability, but no recording has it, so what it does to
  the saved session is not known.
- **Open Past Conversation…** is session/list for the window's folder in
  the palette (`MCPalettePick`). None, a failure, and an agent without the
  ability are said in the palette's empty line. A session another window
  has goes to that window.
- **After a restart** `TabSessions::Conversation` (id, title, folder,
  shown) is in the folder's session and in each window's record. The pane
  comes back with the title and no agent: an agent is a process a window,
  about a second and its memory each, and most windows brought back are
  not talked to. The box getting the keyboard, or a message, starts it
  (`wake`). It opens the session with session/load, which replays the
  rows; session/resume is for the agent stopped or ended while the pane
  still has them. A session refused is a new one with a notice.
- **One window a conversation**: a second window on the folder leaves it
  to the one that has it (`WindowWithSession`), since two processes would
  write one session. Open in Conversation is off while a session is
  running in a terminal for the same reason.
- **The dots**: the pane is a place of its own on `Attention::Board`
  (numbers from `kFirstPane`), told by `conversationChanged` from
  `Pane::news`. The agent's process is given no `MUTIBLE_TERMINAL_ID`,
  `MUTIBLE_PID`, or `MUTIBLE_NONCE` (a mutible started in a mutible's
  terminal has them), so an installed hook in it finds no tab and says
  nothing. A session that is in both (a hook's terminal and the pane)
  counts once, and its Agents row takes the pane's.
- **Command+W** hides the pane, as it closes the browser with its last
  tab, and the agent goes on; it never reaches an editor tab.
- Checked by `acp-modes:*`, `acp-sessions:*`, `attention:panes`, the `acp`
  suite's `AcpSessionSteps` (`AcpSessions.mm`), and Open in Conversation
  in `agents`.
- **Trap**: agy answers session/set_mode with `{}` and says the mode in an
  update after it, and it may have changed the mode itself meanwhile: an
  answer must not hide a mode that does not ask.
- **Trap**: a mode's words do not say what it asks about. agy's Default
  edited files in the folder without asking, depending on where the
  folder is and on agy's settings, and the stand-in and the first
  recordings (made where it asked) hid it; a mode is marked once seen,
  and since 2026-12-21 also foreseen from agy's rule ("Default marked up
  front", below).
- **Trap**: the first tab a window shows writes the folder's session again,
  so whatever is brought back after `restoreSession` must be read before
  it (`recallConversationFromSession`), or it is saved as gone.

### Its idle stop and its own width (2026-12-21)

- **Measured first** (agy 1.6.1, `agy acp --sandbox --gemini-dir
  <scratch under $TMPDIR>`, one tiny prompt, nothing under ~/.gemini):
  one process, no children. Its footprint was 85 MB after initialize,
  128 MB once session/new had answered (about 1.2 s), 133 MB after the
  prompt and 137 MB 90 s later (resident 141, 210, 218 and 222 MB), with
  0.01 s of CPU in those 90 s. So each window with a pane nobody talks to
  holds about 130 MB doing nothing: eight agent windows, about 1 GB. Worth
  stopping, as language servers are (`docs/notes/lsp.md`, "Idle
  windows"), though each costs a third of a TypeScript server; it starts
  again in about a second, so the default is 30 minutes, twice the
  servers'.
- **The setting** `agent.conversation-idle-minutes` (30; fractions, 0
  never, at most a week; `Settings::conversationIdleMinutes`), read at
  each check, and a settings change looks again at once.
- **Core** (`acp-pane:idle-*`): `Acp::idleVerdict` (the same shape as
  `Lsp::idleVerdict`: never, not yet with when to look, stop, or busy and
  look again in `kIdleBusyRecheck` 30 s), `Pane::canRest` (a session, no
  turn, no permission request, no prompt or denial's reason waiting, no
  pick, conversation or list on its way), `Pane::stoppingIdle` (like
  `stopping`, and the exit makes the pane `State::Resting`, whose status
  line says, not as a problem, "Antigravity was stopped after 30 minutes
  with nothing to do, to save memory. Your next message starts it again,
  and the conversation goes on."; `idleSpan` words the time), and
  `Pane::activity`, which moves on the user's acts and on a change of
  state or of the requests waiting, never on a notification alone (a
  usage_update), so the clock is about use. The next prompt starts a
  process that goes on with the session as after any end (session/resume,
  else session/load, `Target::Continue`), the rows kept above. **A prompt
  sent while the process ends** waits for the next one (`sendPending`
  holds while `stopping_`); after the user's own Stop it is still "Not
  sent.".
- **Mac** (`ConversationSession.mm`): the clock (CLOCK_MONOTONIC) starts
  again when `activity` moves (in `changed`) and when the user types in
  the box (`noteUse`, from the pane's `textDidChange:`); the check is a
  `dispatch_after` held weakly with a token, armed from `changed`, and a
  draft (`hasDraft`: words in the box, or chips the user added, not the
  selection's own) holds it. The stop is `closeInput` then `stop`, as the
  user's. Focusing the box does not start a resting agent (a restored
  pane's does, `wake`, which is for State::Idle alone); the next message
  does.
- **Its own width**: `_conversationFraction` (0 until the bar is dragged
  while it shows; 0.5 then, as the browser's first), and
  `sideFraction`/`setSideFraction:` give `relayoutRightArea` and
  `browserBarDraggedTo:` the share of whichever holds the slot. It is
  `TabSessions::Conversation::fraction` (written when set; alone it keeps
  nothing), so the folder's session and each window's record carry it,
  and `restoreConversation` puts it back. The core's `RightArea::State`
  has `sideIsConversation` and `conversationFraction` and
  `RightArea::sideFraction` for the GTK port (`rightarea:conversation-width`).
- Checked by the `acp` suite's `AcpIdleSteps` (`AcpIdle.mm`): at 0.04
  minutes, not during a turn, not while a permission request waits, not
  with a draft, not at 0; then stopped (its pid gone), the status line,
  the conversation as it was, and the next message resuming it in a new
  process (`initialize resume prompt`); the two widths through the
  browser shown and hidden, Maximize Pane and back, and the window's
  record brought back.
- Trap: a prompt sent between the stop and the process's exit must not
  go to the process that is ending; it waits for the next start.

### Default marked up front where it will edit unasked (2026-12-21)

- **The evidence** (`.grades/agy-default-mode.md`: twelve runs of agy
  1.6.1, each a case in `agygrants:runs`): Default asks before writing a
  file unless a write grant covers it. The grants: agy's temp folder (Go's
  os.TempDir(): $TMPDIR as agy's process got it, /tmp when empty, the
  whole tree, symlinks resolved, whether or not in the workspace, and that
  one folder only), and a `write_file(...)` allow rule in
  `<antigravity home>/antigravity-cli/settings.json`. First match wins:
  `"toolPermission": "strict"` asks; an ask or deny rule for write_file or
  read_file covering the folder asks; `"always-proceed"` never asks; then
  the temp folder, then an allow rule. trustedWorkspaces, --sandbox and
  allowNonWorkspaceAccess change nothing. session/new tells nothing (byte
  for byte the same either way), so it is foreseen from local inputs.
- **Core** `AntigravityGrants.{h,cpp}` (`agygrants:*`): `parseSettings`
  (no rules for a missing, unreadable or non-object file), `tempGrant`,
  `covers` (a rule against a folder: Yes, Maybe, No), `within`, and
  `foresee`, which gives `unasked`, `partly`, `everyMode` and the reason
  in plain words. agy's path patterns are documented only by example, so
  a rule covers the folder plainly only as `*`, `**`, the folder or one
  above it, alone or with `/**`; a glob reaching into it, a path inside
  it, a relative path or the tool's name alone is Maybe, and a forecast
  leans towards warning: a Maybe allow rule warns ("may allow writing some
  files here"), a Maybe ask rule does not stop a warning. Not read: saved
  project grants (`<antigravity home>/config/projects/*.json`, format not
  examined) and an organization's admin policy; the after-the-fact mark
  covers those.
- **The pane** (`Acp::Pane::setGrants`, `EditGrants`, `forecast`): the
  port gives the temp folder, agy's own folder, the home and the rules,
  and a resolver for the folder's symlinks; the forecast is made for the
  conversation's folder (`folder()`, so a past conversation's or a new
  one's) and kept until the folder or the grants change. `pickers()` puts
  the foreseen modes in `Picker::foreseenUnasked` (only
  `AntigravityGrants::kReviewMode`, the agent's "default" id, or every
  mode that says it asks under always-proceed), `foreseenWhy`, and
  `foreseen` for the one on; `asks` counts them, so the button and the
  menu mark them as a mode seen editing unasked is marked. Nothing is
  foreseen while `EditGrants::known` is false (Claude Code, or before a
  start).
- **The gap closed**: `judgeTools` also counts a file outside the folder
  that is under the temp grant and not under agy's own folder (Plan writes
  its plan there unasked, and the folder may itself be under $TMPDIR), in
  one of the pane's turns, unasked. #457's rules hold otherwise: no
  replayed history, no commands, and the after-the-fact mark and its
  notice stay beside the forecast.
- **Mac**: `MCAcpProcess temporaryFolder` (TMPDIR of the environment the
  agent is given, /tmp when empty, realpath'd; a login profile that sets
  TMPDIR is not seen) is taken at each start; `MCAntigravitySettingsWatch`
  (one per app, made by the first Antigravity start) reads `<MCAgentModel
  defaultAntigravityDir>/settings.json` (agent.antigravity-home, so the
  work build's file too) and watches it by kqueue: the file for a write in
  place, the nearest existing folder above it for creation, deletion and
  an atomic save; agy's own files beside it fire that folder's events, so
  it re-reads only when the file's inode, size or time moved. A change
  posts `MCAntigravitySettingsDidChangeNotification`, and each
  `MCConversationSession` gives its pane the grants again. The tooltip
  (`ConversationModes`) adds the reason, and Default's menu item carries
  it as its own tooltip.
- **Not done, on purpose**: mutible never changes agy's environment or
  settings to make it ask. A user who wants Default to ask in a temp
  folder adds an ask rule, `{"permissions": {"ask":
  ["write_file(<folder>)"]}}`, to that settings.json (REFERENCE.md says
  so).
- Checked by `agygrants:*`, `acp-modes:foreseen`,
  `acp-pane:temp-grant-judged`, and the `acp` suite's `AcpForecastSteps`
  (`AcpForecast.mm`): marked before the first message in a folder under
  the harness's TMPDIR (its scratch world's `t/`) with the tooltip and
  the menu item's; not marked in the suite's own folder (the scratch
  root's `acp/`, beside `t/`, not under it); marked once a settings.json
  under a scratch agent.antigravity-home (with a space in it) appears
  with an allow rule, unmarked when it is written over in place without
  it, marked again after an atomic save, unmarked when it is deleted; and
  an edit completed unasked on a file under `t/`, outside the folder,
  marks the mode as seen.
- **Trap**: the harness's TMPDIR is not `NSTemporaryDirectory()`, which
  is the user's own `/var/folders/.../T` whatever TMPDIR says (Cocoa asks
  confstr). A check of the agent's temp grant takes `getenv("TMPDIR")`, as
  the agent's environment does; the first run of these checks made its
  folder in the user's real temp folder (removed by the step after).
- **Trap**: the harness's folders are not under the agent's temp grant:
  TMPDIR is `/tmp/mcgui-*/t/` and the suites' folders are beside `t/`, so
  the other acp checks (a Default that does not stand out) hold as they
  were.

## The Claude Code IDE link (Mac, agent.ide-link)

Claude Code's `/ide` answered per window, as VS Code's extension does. Off by
default; View > Claude Code IDE Link (`MCIdeLinkMenuItem`, its own target)
writes `agent.ide-link` through `Settings::withValue`. Core `IdeLink.{h,cpp}`
(`ide:*` tests): SHA-1, base64, the upgrade handshake, RFC 6455 frames, MCP
over JSON-RPC with a tool table, the lock file, the tools' JSON shapes. Mac
`IdeLinkServer.mm`: sockets on the main queue, the lock file, the tools.

- **The protocol, as read** from Claude Code 2.1.319 (the bun binary's
  embedded JS: search it for "Failed to read IDE lockfile", "ws-ide",
  "callIdeRpc", "openDiff") and the VS Code extension 2.1.318
  (`~/.vscode/extensions/anthropic.claude-code-*/extension.js`: "Fre(",
  "Wnt(", the tool handlers): `$CLAUDE_CONFIG_DIR/ide` or `~/.claude/ide`,
  `<port>.lock` 0600 holding pid, workspaceFolders, ideName, transport "ws",
  runningInWindows, authToken. Claude Code connects to `ws://127.0.0.1:port`
  with subprotocol "mcp" and `X-Claude-Code-Ide-Authorization`, sends
  `ide_connected {pid}`, listens for `selection_changed {text, filePath,
  fileUrl, selection}` (0-based lines, UTF-16 characters), calls `openDiff
  {old_file_path, new_file_path, new_file_contents, tab_name}` and expects
  `[FILE_SAVED, text]` or `[DIFF_REJECTED, tab]` (it writes the file itself),
  then `close_tab`; `getDiagnostics {uri?}` before and after edits (it
  compares the answer's uri with the one it sent, so answer under that
  spelling). It shows the model only getDiagnostics and executeCode. It uses
  openDiff only when its global `diffTool` is "auto". It auto-connects when
  CLAUDE_CODE_SSE_PORT is the port (mutible's terminals get it,
  `MCIdeLinkTerminalEnvironment`), else /ide lists lock files whose folders
  hold its cwd (unresolved, so the lock lists the folder as spelled and
  resolved); it skips the pid check outside VS Code and JetBrains terminals,
  and deletes lock files of dead pids itself.
- **Rules kept**: 127.0.0.1 only, a 48-hex-digit secret per window, Host must
  be loopback, nothing said before the token; writes nothing under ~/.claude
  but its own lock file (temp file and rename, removed on window close,
  setting off and atexit); removes at start only lock files with ideName
  mutible, another pid, that pid gone. openFile goes through
  `openTabForAgent:preview:quiet:` (beside the user while they type) and
  highlights startText..endText with an empty note; openDiff is a
  comparison tab (`showComparison:preview:NO quiet:YES`) with a decision bar
  (`MCComparison decisionPrompt/onDecision`, CompareView) and Accept and
  Reject per hunk, FILE_SAVED carrying `acceptedText`; closing the tab
  rejects (`closePageOf:` calls `tabClosed`); close_tab and closeAllDiffTabs
  close only comparisons the link offered. Not offered: saveDocument,
  executeCode. `selection_changed` is remembered per client (`IdeConn
  lastSelection`), so one who joins while a selection waits on the 0.3 s
  timer is not sent it twice. A client that goes leaves its diff saying so.
- **Insert @-Mention in Claude Code** (2026-12-10, `AtMention.{h,mm}`,
  core `IdeLink::mentionLines/atMentionedJson/mentionText`, `ide:mention`;
  Option+K and Option+Cmd+K, id `claude-code.insertAtMentioned`). The VS
  Code extension 2.1.319 has two commands: `claude-vscode.insertAtMention`
  (Option+K, its panel: `@path#5-10`) and `claude-code.insertAtMentioned`
  (Cmd+Option+K, Claude Code in a terminal): the latter sends the CLI
  `at_mentioned {filePath, lineStart?, lineEnd?}` (fsPath, 0-based lines,
  none for an empty selection) and Claude Code (its `tengu_ext_at_mentioned`)
  writes `@relative#Ln-m ` at its prompt's cursor. Its mention refuses a
  path with # or ". mutible: the Claude Code terminal typed into last
  (TerminalView `runsClaudeCode`, `lastTypedAt`); joined to the link (the
  client's ide_connected pid descends from that terminal's shell) it gets
  at_mentioned, else the mention is pasted into its prompt (bracketed when
  Claude Code asked for it, spaced on both sides); no Claude terminal, a
  linked client from elsewhere (the last to join); none, the clipboard.
  An empty selection names the caret's line (the extension names none),
  and whole lines selected end at the line before the caret's. Paths are
  realpath'd, as Claude Code's getcwd is. Claude Code's own handler is
  compiled in 2.1.341 and was not read; its behaviour above is from the
  extension and the telemetry name.
- Checked by `make guitest SUITES=idelink` (a WebSocket client on a thread;
  `MC_GUI_NODE=/opt/homebrew/bin/node` adds node's own client) and the
  `ide:*` groups. Not run against a real Claude Code session.

## The agent workspace (Mac)

- **Core**: `AgentTranscript` reads Claude Code's JSONL behind a `Format`
  interface (a second agent would be a second Format), skimming lines for type,
  timestamp, ids, cwd, gitBranch, version, text and each tool call's file_path,
  command and description; outputs are byte ranges read later by `readOutput`
  from two 64 KB windows. Bad lines are counted and skipped, unknown fields
  ignored, Claude Code's request copies left out; only user and assistant lines
  count. `Tail` reads whole lines from the last offset, holding back a line
  being written, and restarts on a replaced or shrunk file. `AgentIndex` finds
  sessions whose cwd is the folder or inside it, from the files' own cwd (the
  first decides), never from the lossy encoded folder names; a file whose first
  cwd is elsewhere is read for 64 KB once. Not thread-safe: copy rows out.
  `AgentEdits` (2026-11-15, `agentedits:*`): one session's Edit,
  MultiEdit, Write and NotebookEdit calls on one file (`collect`: a
  tool call's input is a `Block::input` Span, read once on demand, never
  kept per line; paths through `samePath`, realpath and /private/tmp =
  /tmp), and `analyze` against the file as it is: each change stands or
  is gone, and undone last first while each new text is found exactly
  once (a created Write ends it with no file) gives the file before the
  session; anything ambiguous stops that with a sentence saying why.
  Refused calls, and calls with no result yet (2026-11-19: one waiting at
  Claude Code's permission prompt is not made, and was read as made, so
  the page said something had changed the text or rebuilt a wrong
  before), are left out of the reckoning, Unknown; the page counts the
  latter apart ("with no result yet and not counted").
  `AgentEvidence` also lists the file edits (`Evidence::edits`).
  `AgentEvidence`: every Bash call, test commands recognised anywhere in a
  chain past env, time, timeout and assignments (pytest forms, make test and
  check, ctest, npm/pnpm/yarn test, cargo test, go test, python -m unittest,
  tox, nox, jest and vitest, through npx, uvx and the like), their summaries read
  from the tail, no verdicts. **Entries** (A6, 2026-11-16, `evidence:entries`):
  `Evidence::entries` is the session item by item, each an `EntryKind`
  (prompt, message, command, edit, tool, subagent, sent, received,
  notification, hook; commands and edits point into their lists) so a
  port gives each its own look. A text-only user line is a prompt (origin
  human or coordinator), a message from another session (origin `peer`,
  named by `origin.name`, its `body`), a task notification (its
  `<summary>`) or a slash command; an `attachment` line of a `hook_*` type
  with something said is a hook. SendMessage's `to` is named by what a
  peer message said of that id, or a subagent's task (`toolUseResult.agentId`
  of its Agent call). A command keeps `toolUseResult.stderr`
  (`stderrLineCount`: Claude Code appends it to the output). Entry text is
  cut at 16 KB. Paths: `~/.claude/projects`
  (`$MUTIBLE_CLAUDE_PROJECTS`), the `/private/tmp/claude-<uid>` scratchpads
  (`$MUTIBLE_CLAUDE_TMP`). Fixtures: `tests/fixtures/claude`.
- **The panel's column** stays the list's width (`autoresizesOutlineColumn`
  off, `fitColumn` on layout, expansion and the clip view's frame
  changes), so a title's "…" is at the pane's edge once rows expand
  (2026-11-15; file rows' paths had widened it off screen); a file row's
  name and folder each give way in the middle.
- **Mac**: `MCAgentModel` keeps the index on one serial queue and git on
  another, copies rows to the main thread, follows FSEvents on transcripts and
  scratchpads, and empties (saying so) if the transcripts folder goes.
  `MCAgentWindow` is made lazily. The Agents panel (Shift+Cmd+A) swaps in like
  the git panel: sessions newest first, subagents nested, files in the folder,
  the worktree and outside (gone ones struck through); a click on a file
  is `MCSessionFilePage` (AgentPages, kind `session-file`), what that
  session changed there (each change an `InlineAgent::pendingDiff`, in
  syntax colors from `ChangeReview::syntaxByLine` of each side as written,
  the whole as an MCComparison of before and now when `analyze` rebuilt it),
  read on its own queue and again on the model's change notification;
  the row menu keeps Open. The Evidence view lists the edits among the
  commands, each a link to that page. The Evidence view
  (`MCEvidencePage`, an `EditorPage`): under its title, one text view in
  the page's only scroll (2026-12-13; the message and the last test had a
  box each before, and the commands a scroller of their own under them):
  the final message whole, the last test command's result, then the
  entries in order, every command with the first
  and last 20 lines of output read lazily (Show all up to 1 MB); Open in
  Terminal types a command at the session's folder. `renderParts` writes
  again only the parts that changed (the top, and one per entry, compared
  by what each was made from, `showsAs:`) and puts the line that was at the
  top of the view back there, so a session at work, read again as its
  transcript grows, never moves the reader; outputs read before are in the
  first step of a new read. **Trap**: two attributed strings with text
  blocks never compare equal unless they hold the same `NSTextBlock`
  objects, so compare the data a part was made from, not its text.
  **Trap**: with non-contiguous layout, asking for the glyph at a point can
  lay out lines above the view, and AppKit then scrolls to keep its place,
  so a scroll position read before the question is stale after it
  (`readingPlace` asks again).
  Everything on the page follows agents.font-size, the fixed-width text
  too. **Each kind its own
  look** (A6, 2026-11-16, the owner's "hard to skim"; `agents` suite's
  kinds steps): prompts, Claude's messages and messages to and from other
  sessions are Markdown through the window's own builder
  (`MCAgentWorkHost agentMarkdown:width:`, +Markdown's
  `markdownFragmentFor:width:` over `markdownFragmentForRuns:`, which saves and puts back the preview's
  page state, math left as TeX), fonts scaled to the page's text (13 points, or as
  agents.font-size makes it) and moved to the
  entries' indent by an outer text block (`FitMarkdown`; a table stays
  page-wide). Built on the main thread a slice of about 12 ms a turn, plain
  text until then, cached per entry with its text (dropped on a settings
  change and a settled new width). Colors: the command in
  `syntax.function`, tool names in `syntax.keyword`, sessions and
  subagents in `syntax.type`, hooks in `syntax.comment`, links in
  `markdown.link`, your prompt's label in `markdown.heading`, output in a
  box tinted as a Markdown code block, stderr, an exit line, a tool's
  error and a failed hook in the diagnostics' error color, the rest muted.
- **Waiting for you** (spec feature 7, 2026-11-06): a terminal's id
  (`TerminalView terminalID`, what `mutible state` reports) is given when it
  is made, not on first use, because its shell gets it as
  `MUTIBLE_TERMINAL_ID`, with `MUTIBLE_PID` (inherited ones are dropped).
  `mutible hooks --install` (run by the user only; backs up, merges, a second
  run changes nothing; a symlinked settings.json stays a link and a
  hard-linked one is written in place, `ClaudeHooks::writeSettingsFile`) adds `mutible notify --from-hook` to Claude Code's
  Notification, Stop, UserPromptSubmit and PostToolUse hooks, and since
  2026-12-10 PreToolUse (the asking tools only) and PermissionRequest
  ("Needs you at once" below). **The app
  offers it too** (2026-11-15, `ClaudeHooksOffer.{h,mm}`, the owner's yes
  to writing ~/.claude/settings.json on the user's two presses): the
  terminal posts `MCTerminalClaudeDidStartNotification` when a typed
  command's program is `claude` (`ClaudeHooks::startsClaude`) or, a second
  later, the foreground binary is Claude Code's
  (`isClaudeProgramPath`: a native install's process is named for its
  version), and a bar over that window's terminals (`MCTerminalPanel
  noticeBar`, an `MCInstallBar` in `showMessage:` form) offers Turn On…
  once per launch (`MCInstallBarTakeOffer`), muted for good by Not Now
  (`MCInstallBarMuted("claude-hooks")`), never once the hooks are in;
  mutible > Install Claude Code Hooks… (`mutible.installClaudeHooks`)
  and the Agents panel header's line (shown while they are missing) run
  the same `MCInstallClaudeHooks`: a question with the JSON to be added,
  then `ClaudeHooks::install` (the CLI's code, moved to the core), then
  where it wrote and the backup. The command is `commandFor`'s: plain
  `mutible notify --from-hook` when `MCFindProgram(@"mutible")` finds
  it, else the bundle's launcher by its quoted path. The harness gives
  every run a scratch `CLAUDE_CONFIG_DIR`; tests never touch ~/.claude; notify never
  starts mutible and with --from-hook prints nothing and exits 0 whatever
  happens. Core: `ClaudeHooks` (hook JSON, the settings merge) and
  `AttentionBoard` (marks, sessions); Mac: `MCTerminalAttention` draws it
  (the tab's dot and tooltip, the Dock badge, Ctrl+Cmd+W, Show Terminal in
  the Agents panel, the session's scratchpad and worktrees first for a
  clicked path). Typing (the grid's `onTyped`, the input line's edits) and
  closing reach it as Terminal.h notifications. `make guitest
  SUITES=attention`.
- **Needs you at once** (2026-12-10, round 13's weight-3 task: two
  sessions, one asked, and the dot came a minute later while the sidebar
  said "running" for both). Claude Code's Notification for a question is
  its idle one, 60 s on, so the hooks no longer wait for it. The CLI
  decides, in the core (`ClaudeHooks::decide`, `hooks:decide`): Stop is
  waiting, its message the question, when the reply's last paragraph ends
  with "?" (`questionAtEnd`: past emphasis, quotes and brackets; a list of
  choices after the question gives way to it; a closing code block does
  not ask; `hooks:question-at-end`), else done. The reply is Stop's
  `last_assistant_message` (2.1.341 sends it), else the transcript's last
  256 KB (`lastReplyInTranscript`, for older Claude Codes). PreToolUse,
  installed with `"matcher": "AskUserQuestion|ExitPlanMode"` so other
  calls run no hook, is waiting with the question (or "Claude has a plan
  for you to approve"); PermissionRequest is waiting, "Claude needs your
  permission to use <tool>". The notify carries `tool` for the tool
  events, and `Attention::Board::apply` (the seven-argument form,
  `attention:what-clears`) keeps a waiting mark against what is no
  answer: a PostToolUse of another tool (a parallel call, a background
  subagent's) after a question or permission, any PostToolUse after a
  Stop that asked (the session is idle), and Claude Code's idle
  Notification after any of them (its message would replace the
  question). UserPromptSubmit and typing answer everything. Done stays
  done until typing or the next prompt; the idle Notification after a
  plain done turns it orange, as before ("idle at its prompt"). **The
  Agents row agrees with the tab**: a top-level session's row takes its
  terminal's mark (`terminalForSession:`, then `AgentView::rowState`):
  "waiting for you" with the tab's orange dot, or "done" with the
  finished grey; otherwise the transcript's running or finished. The
  panel reloads on `MCTerminalAttentionDidChangeNotification`, and its
  summary counts the waiting ("1 waiting · 1 running · 2 sessions").
  **Upgrading**: the six events are `events()`; a settings file with the
  four from before is not `installed()` but `partlyInstalled()`, so the
  bar comes back once per launch as "mutible can show the moment a Claude
  Code session asks you something." with Update…, and the question shows
  only the two new events' JSON; nothing is written without the user's
  two presses, and Not Now keeps it muted. Old hooks still get the Stop
  question, since the CLI decides. Seen with Claude Code 2.1.341 under
  `claude -p --settings` (a scratch file, `--setting-sources ""`): Stop's
  `last_assistant_message` and PermissionRequest's `tool_name`;
  AskUserQuestion does not exist in `-p`, so its PreToolUse input is the
  tool's documented `tool_input.questions[].question`. The Linux app gets
  the Stop question and the new events' marks through the same CLI but
  still calls the five-argument `apply` and its Agents rows read only the
  transcript (`linux/HANDOFF.md` should take it up). Checked by
  `SUITES=attention` (round 13's section, run by the nightly).
  Trap: Claude Code's Notification for a question or an idle prompt
  comes a minute after it asks, so "waiting" must come from Stop's reply,
  PreToolUse and PermissionRequest, and a PostToolUse is an answer only
  from the tool that asked. Trap: once a Control+Command key reaches the main menu,
  AppKit redraws its own Emoji & Symbols and Start Dictation items in their
  Globe-key form beside hidden twins with the same key; a menu key clash
  check must skip them (ControlSuite does).

## The plan usage forecast (Mac, A13, 2026-11-18)

- **Where**: under the Agents panel's heading (`MCUsageView`,
  `UsageView.{h,mm}`), between the hooks line and the sessions: the
  5-hour window, the week, the burn rate, unseen usage (the fit's line is
  the text's tooltip), then "Log plan usage from Claude Code's status
  line…" or "Stop logging plan usage…". `MCUsageModel` is one per app (the
  plan is the user's, not a folder's), refreshed by the panel's reload
  (its model's changes and the 30 s timer; at most once in 5 s), on its
  own serial queue.
- **Core** `ClaudeUsage.{h,cpp}` (`usage:*`): `parseUsageLine` skims an
  assistant line (type, timestamp, requestId, sessionId, isSidechain,
  message.id, message.model, message.usage) without decoding the reply;
  only the usage object goes through `Json::parse`. A line with all-zero
  tokens (`<synthetic>`) is no usage. Cache writes: the total is
  `cache_creation_input_tokens`, the hour's share
  `cache_creation.ephemeral_1h_input_tokens` (an advisor turn's split
  covers only its first iteration; the rest is priced as 5 minutes).
  `Tally` dedupes by message id plus request id (ccusage's rule: without
  a request id, plus the session, plus the time unless the id is `msg_`),
  keeping the main thread's copy over a subagent's, then the larger.
  `priceFor` is a table of API list prices (USD per million; 5 m writes
  1.25 times input, 1 h writes 2 times; Haiku 5.5 above 100K and Sonnet
  4/4.5 above 200K context at their long prices for the whole request;
  fast mode 2 times, Opus 4.6's 6), longest name first, an unknown model
  its family's newest price. `Scanner` reads files changed in the last
  8 days (`kHorizon`) from where it stopped, whole lines, 4 MB windows
  growing to 64 MB for one line; a replaced or shorter file is read again
  and the tally drops the copies. `blocks` and `blockCostPerHour` are
  ccusage's. Samples: `v1 <time> <5h %> <5h reset> <week %> <week reset>`
  ("-" for a missing window), then the status line's `session_id` when
  it gives one (2026-11-19; a 6-field line still reads). **Several
  sessions** (round 10's agents Medium 2): each session's status line
  reports its own last reply's percentages, so an idle session's
  reading, logged when the user types into it, is old. `readingTimes`
  puts each sample at its session's last reply at or before it was
  logged (the transcripts' entries by session id) and drops a session's
  repeats of one reading; then within a window a reading with an earlier
  reset, or the same reset and a lower percent, than one before it is
  stale and left out (the percent never falls within a window, so
  nothing starts the fit over; lines without a session rely on this
  alone). The forecast's current percent is the newest reading so
  ordered. `worthLogging` skips a sample that is an `olderReading` than
  the log's last line, so two sessions do not alternate a line a run.
  `fitScale`: per window (one resets_at),
  readings from the window's start (reset minus 5 h or 7 d, when the
  transcripts reach back that far) to the first sample, then sample to
  sample once $0.25 or 2 points moved; the scale is the readings'
  percent-per-dollar median weighted by dollars, so a minority of
  readings with unseen usage does not move it; each reading's excess over
  scale times cost is unseen usage. `forecast`: the last sample plus the
  scale times the cost since; the rate over 15 min, 1 h and the window
  (the week: 1 h, 5 h and the window), the middle one central, the
  others the range; a window that reset since the last sample is worked
  out (5 h from the first request after the reset). `describe` gives the
  lines every port shows. Credit to ccusage (MIT) in the header and in
  `docs/REFERENCE.md`; nothing of it is linked.
- **The wrapper** `ClaudeStatusLine.{h,cpp}` (`statusline:*`) and
  `mutible statusline [--then COMMAND]` (mutible-cli, intercepted before
  the command line parse: it runs every few seconds; about 20 ms with a
  chain): the sample goes to `usageDir` (Mac: ~/Library/Application
  Support/Mutible/usage; XDG state elsewhere; `$MUTIBLE_USAGE_DIR`),
  skipped when the last line says the same and is under a minute old, the
  log moved to `.1` past 1 MB. Then `/bin/sh -c COMMAND` with the same
  stdin (fed on a thread), its stdout and stderr ours, 10 s at most,
  signals passed on; exit 0 always. The launcher, with no mutible-cli,
  still runs the chained command. Trap: the status line runs every few
  seconds, so `mutible statusline` is handled before the command line's
  parse and reads no more than the last 512 bytes of its log.
- **Install and undo**: the waiting dots' consent pattern exactly
  (`StatusLineOffer.{h,mm}`: a question with the JSON that goes in, the
  write only on the second yes, a backup first, then where it went). The
  old command travels in the new one (`mutible statusline --then
  '<old>'`), every other key of statusLine (padding, refreshInterval) and
  of the file kept. Install keeps a record (`statusline-install.json` in
  the usage folder: the file before and as written); undo writes the old
  file back byte for byte while the file is still what install wrote (or
  removes it, when install made it), else puts back only statusLine (its
  old command, or none) after a backup.
- Checked by `make guitest SUITES=agents` (the plan usage steps at its
  end: a fixture transcript and log, the forecast's lines, install over
  an existing statusLine in a scratch CLAUDE_CONFIG_DIR with Cancel
  first, the built mutible-cli logging and chaining, undo restoring the
  file byte for byte). Not yet run against a real Claude Code session's
  status line; the look of the section in a narrow sidebar needs the
  owner's eyes.
- **Linux** (2026-11-18, `linux/HANDOFF.md` item 103): the same section
  in the GTK Agents panel, over the same core and wording
  (`linux/src/UsageView.{h,cpp}`: `UsageModel`, one per app, on a
  GThreadPool of one thread; `StatusLineOffer.{h,cpp}`: the two presses
  through `Question`, the JSON in its preview box). The log is in
  `$XDG_STATE_HOME/mutible/usage`. Checked by the `plan_usage` GUI suite
  (both "no reading yet" and the fitted forecast, Cancel then install
  over an existing statusLine in a scratch CLAUDE_CONFIG_DIR, the built
  `mutible statusline` logging and chaining, undo byte for byte, and a
  symlinked settings file kept a link through both).

## The Agents dashboard (Mac, 2026-12-23)

- The owner's call for the Dock menu's Agents Dashboard: "Every agent,
  every folder". The window is a pane window
  (`EditorController+PaneWindow.mm`, docs/notes/sessions.md) whose
  `MCAgentWindow.everyFolder` makes `MCAgentModel initEveryFolder`: both
  indexes get `AgentIndex::Options::everyFolder` (every session with a
  cwd is in, no folder set, no worktree git runs) and `recentSeconds` of
  two days: an older session, unless pinned by a running process, is read
  only to its first prompt (`File::headOnly`, at most 256 KB, 64 KB
  chunks) and marked `Session::summaryOnly`; written again, it is read in
  full from the start. `AgentIndex::projectFolder` gives a session's
  folder (the cwd, or the folder above the outermost
  `/.claude/worktrees/`), `AgentView::groupByFolder` the groups (newest
  first, "no folder" last) and `folderTitle` their headings; the panel
  shows `MCAgentFolderGroup` rows ("D <title> | <n>" in
  `rowDescriptions`), open by default, under the running agents. A
  summary-only row's detail has no counts (`detailLine` with -1). The
  model's `terminals` block gives every window's `controlTerminals`, so
  an agent in any window's terminal has a row, and Show Terminal there
  goes through `MCRevealTerminal` as ever.
- Cost: the first listing of a Mac with a long history reads each old
  transcript's head only; `agentindex:every-folder` checks a 2,000-line
  old session reads under 200 KB.

## Agents running in the window's terminals (Mac, 2026-12-22)

- **What the owner hit**: `mutible` run from `/` opened a window on `/`; a
  terminal in it started in `/`; the window then opened ~/Code/zigging. The
  shell stayed in `/`, but `mutible state` said the terminal's cwd was
  zigging. agy run there recorded its workspace as `file:///`, and the
  Agents panel, which listed agy conversations by workspace, showed nothing
  for the conversation running in the window's own terminal.
- **The rule** (the owner's words): "regardless of how the spec came to
  be, we should be able to show what is running." Every agent (Claude Code,
  agy) running in one of the window's terminals gets a row: its session's,
  whatever folder it recorded, or, when no recorded session matches, a row
  from the process and the terminal alone. Matching by folder stays for
  sessions not running in the window's terminals.
- **What agy 1.6.2 exposes** (read on the owner's Mac, 2026-12-22, read
  only): the running agy holds open its current conversation's
  `<cli>/conversations/<id>.db` (-wal, -shm), `<cli>/presence/<id>.lock`
  and `<cli>/brain/<id>` (a folder). Its log `<cli>/log/cli-<time>.log`
  (agy's stdout and stderr) starts "Starting language server process with
  pid N" and later says "Created conversation <id>", but in words a version
  may change, and every `agy usage --json` run leaves one too.
  `daemon/cli_<port>.json` has the pid, a port and a CSRF token, and no
  conversation. The presence folder holds a lock for every conversation
  ever opened, not only live ones. mutible uses the open files.
- **Claude Code** keeps `<config>/sessions/<pid>.json` while it runs
  (`pid`, `sessionId`, `cwd`, `status`, ...; 2.1.345), the config folder
  being the projects folder's parent. A Claude Code session started from a
  shell outside the window's folder had the same gap, and the same fix.
- **Core**: `AgentIndex::Index::setPinned(ids)` lists those sessions
  whatever folder they worked in (a catalogued one by its own or its
  parent's id, a Claude Code one by its transcript's name, `<id>.jsonl`
  or `<id>/subagents/...`), even with no folder (a window on `/` or home,
  where only the pinned are visited and nothing else is read); an id added
  re-reads a session decided out, an id removed starts afresh.
  `AgentIndex::claudeSessionOfProcess`, `claudeSessionFile`,
  `AntigravitySessions::conversationsInOpenFiles` (paths under the cli
  folder's real path only), `AgentView::RunningAgent`, `sessionsOf`,
  `unlisted`, `runningName` (the title less "Antigravity CLI · " or
  Claude Code's ✳ and spinner), `runningDetail`.
- **Mac**: `MCAgentModel` asks the window's terminals (`terminals`, set by
  MCAgentWindow from the host's `controlTerminals`) every 2 s and before
  each refresh: `runsAntigravity` or `runsClaudeCode`, `foregroundPid`
  (new on TerminalView: the foreground process group's leader, 0 on a
  remote shell), the title. A change refreshes. On the queue,
  `findSessionsOf:` lists an agy's open files through libproc
  (PROC_PIDLISTFDS, PROC_PIDFDVNODEPATHINFO: about a hundred descriptors,
  well under a millisecond, only for agy processes in the window's
  terminals; never lsof) and reads a Claude Code's sessions file; the ids
  found are pinned for the model's life (so a session that ran here stays
  after the agent exits, and across a folder change). A row so found
  carries its terminal (`MCAgentWork.terminal`: its state from the tab's
  dot, Show Terminal in its menu). An agent with no row is an
  `MCAgentRunning` ("R <state> <name> | <detail>"), drawn as a session
  row with a dot, after the pending tasks; a pending task's own terminal
  gets no running row.
- **The terminal's folder** (part B): `TerminalView setDirectory:` (the
  window's folder changed) set `_cwd` to the new folder whether or not the
  ` cd` was typed, and it is typed only at an idle, integrated prompt. Now
  `_cwd` follows only the shell: OSC 7 (the integration's precmd) after the
  typed cd, and, for a shell without the integration, `directory` asks
  libproc for the shell's cwd. With no shell yet, the next one starts in
  the new folder. Kept from before, unlike VS Code (which never cds an
  existing terminal when the folder changes): an idle shell at its prompt
  is still moved, as the owner has had since 1.0. Linux was right already
  (`Terminal::directory()`: VTE's OSC 7, then /proc/<pid>/cwd; no cd typed).
- Checked by `agentindex:pinned`, `agentindex:claude-process`,
  `agysessions:open-files`, `agysessions:pinned`, `agentview:running`, and
  the `agents` suite's steps from "a terminal whose shell is outside the
  window's folder runs agy in another folder's conversation": a stand-in
  agy (a shell script typed as agy) in a terminal started in another
  folder holds "Fix the build"'s conversation files open, and its row comes
  with its terminal; then one holding none gets an R row, whose Show
  Terminal works, gone when it ends. Linux: `linux/PARITY.md` item 3.13.

## Traps

Each trap's first sentence, in the order it appears above; the whole
text is in place in its section.

- The inline agent, Request a Change and restarting (Mac): Traps: `NSTextView string` is the live storage, so "the text before" must be a copy; the bar's place uses line fragments up to the caret only (the first Cmd+I once laid out the whole file: 1.7 s);
- The agent workspace (Mac): Trap: Claude Code's Notification for a question or an idle prompt comes a minute after it asks, so "waiting" must come from Stop's reply, PreToolUse and PermissionRequest, and a PostToolUse is an answer only from the tool that asked.
- The agent workspace (Mac): Trap: once a Control+Command key reaches the main menu, AppKit redraws its own Emoji & Symbols and Start Dictation items in their Globe-key form beside hidden twins with the same key; a menu key clash check must skip them (ControlSuite does).
- Agent harnesses: Trap: agy refuses a bare argument ("Prompts are read only from -p/--print, -i/--prompt-interactive, or stdin"), so a task's first prompt goes after `-i`, and `-p` takes the prompt as its value; nothing in agy 1.1.22 makes one run read-only.
- Antigravity's sessions in the Agents panel: Trap: agy's tool arguments in transcript.jsonl are JSON inside JSON strings; read one without the second decode and a path keeps its quotes, and a file never matches.
- An editor connection for Antigravity: Trap: a PreToolUse hook's `"allow"` is not an approval; only `"auto_approve"` skips agy's own prompt.
- The ACP client: Trap: agy's messageIds ("step-3") come again in later turns, so join chunks by id only within a turn, or a new answer is appended to an old one.
- The Antigravity Conversation pane: Trap: a refused session makes the port stop the process, so the pane's exit must keep "not signed in" rather than read the stop as the user's.
- The Antigravity Conversation pane: Trap: agy numbers its permission requests from "1" again in each process, so a press must be matched by the pane's own number, never by the request's id.
- The Antigravity Conversation pane: Trap: `openMarkdownLink:` hands any scheme to NSWorkspace; a link in an agent's text goes through `Acp::readLink` and opens by the pane's host only.
- The Antigravity Conversation pane: Trap: a text block's margin is drawn in its background color; room about a box is an outer block's padding.
- The Antigravity Conversation pane: Trap: the first Allow answered can bring the next request up under the same pointer and key; without the wait, a double press allows a request nobody read.
- The Antigravity Conversation pane: Trap: a scroll view given a background loses its own layer's border when AppKit next displays it, so the box's border is a view over it.
- The Antigravity Conversation pane: Trap: TextKit breaks a line between an attachment and the word after it; the layout manager's delegate keeps a chip's icon with its name.
- The Antigravity Conversation pane: Trap: a text view that takes no pictures leaves Edit > Paste off for one, so `validateUserInterfaceItem:` answers for it.
- The Antigravity Conversation pane: Trap: agy answers session/set_mode with `{}` and says the mode in an update after it; an answer must not hide a mode that does not ask.
- The Antigravity Conversation pane: Trap: a mode's words do not say what it asks about; agy's Default edited files in the folder without asking, depending on where the folder is and on agy's settings, so a mode is marked once seen, and also foreseen from agy's rule.
- The Antigravity Conversation pane: Trap: the first tab a window shows writes the folder's session again, so whatever is brought back after `restoreSession` must be read before it.
- The waiting dots with Antigravity: Trap: agy has no hook event for a permission prompt, and Stop carries no reply, so with agy a session at a permission prompt shows no dot and a turn that ends by asking in prose shows done; say so wherever the dots are offered for it.
- The plan usage forecast (Mac, A13, 2026-11-18): Trap: the status line runs every few seconds, so `mutible statusline` is handled before the command line's parse and reads no more than the last 512 bytes of its log.
- The agent workspace (Mac): Trap: two attributed strings with text blocks never compare equal unless they hold the same `NSTextBlock` objects, so compare the data a part was made from, not its text.
- The agent workspace (Mac): Trap: with non-contiguous layout, asking for the glyph at a point can lay out lines above the view and scroll it, so a scroll position read before the question is stale after it.
- The Antigravity Conversation pane's idle stop: Trap: a prompt sent between the idle stop and the process's exit must wait for the next process (`sendPending` holds while stopping), or it is written into the one that is ending and lost.
- Default marked up front where it will edit unasked: Trap: the harness's TMPDIR is not `NSTemporaryDirectory()`, which is the user's own `/var/folders/.../T` whatever TMPDIR says; a check of the agent's temp grant takes `getenv("TMPDIR")`.
- Default marked up front where it will edit unasked: Trap: the harness's folders are not under the agent's temp grant (TMPDIR is `/tmp/mcgui-*/t/`, the suites' folders beside `t/`), so the other acp checks hold as they were.
- Agents running in the window's terminals: Trap: a session's recorded folder is where the agent was started, not the window's; a shell left outside the window's folder (the window opened another folder, the shell was busy or not at its prompt) records `/` or home, which no folder match ever lists. Find a running agent's session from its process, never from its folder alone.
- Agents running in the window's terminals: Trap: open files' paths from libproc are real paths (`/private/tmp/...`), so the cli folder they are matched against must be realpath'd first, or the GUI checks' `/tmp` home matches nothing.
- Agents running in the window's terminals: Trap: agy's presence folder keeps a lock file for every conversation ever opened; only the one an agy process holds open is live, so listing the folder says nothing about what runs.
