// AgentView.h — pure C++17, no dependencies. The small decisions behind the
// Agents panel, the worktrees in the file tree and the Evidence view
// (AgentsPanel.mm, AgentWindow.mm, AgentPages.mm), kept here so they are
// tested: how a session's files are grouped, the words a row shows, what
// `git diff --name-status -z` and `git worktree list` mean for a worktree,
// and how a test summary is put into words. The model itself is
// AgentIndex.h and AgentEvidence.h.
#pragma once
#include "AgentEvidence.h"
#include "AgentIndex.h"

#include <set>
#include <string>
#include <vector>

namespace AgentView {

// ------------------------------------------------------------ the panel
// A session's written or edited files in the panel's three groups (R2.6),
// in the order In the folder, In its worktree, Outside the folder; empty
// groups left out, and files only read or whose every call failed left out.
struct FileGroup {
    AgentIndex::Place place;
    std::vector<size_t> files;   // indexes into Session::files, in the order first touched
};
std::vector<FileGroup> groupFiles(const std::vector<AgentIndex::FileTouch> &files);

// The folder a file row shows beside its name: from the window's folder
// ("src", "" at its top) for a file in it, from its worktree for one in a
// worktree (the session's own, else whichever .claude/worktrees/<x> holds
// it), "scratchpad/..." in the session's scratchpad, else the whole folder
// with the home folder as "~".
std::string folderText(const std::string &path, AgentIndex::Place place,
                       const std::string &folder, const std::string &worktree,
                       const std::string &scratchpad, const std::string &home);

// "3 files, 12 commands", "1 file, 1 command", "no files, 2 commands",
// "no files or commands".
std::string countsText(int files, int commands);

// The row's second line, from its parts: state ("running" or "finished"),
// the age as the GUI words it ("5 min"), where it works (the worktree's
// branch, else the session's own branch), and the counts. Empty parts are
// left out; they are joined with " · ". Counts below 0 (a session read only
// to its first prompt, AgentIndex::Session::summaryOnly) are left out too.
std::string detailLine(bool running, const std::string &age, const std::string &where,
                       int files, int commands);

// A session row's state. The transcript alone says running (written in the
// last two minutes, not marked finished) or finished; the hooks say more,
// and sooner, for a session in one of mutible's terminals: Claude Code
// writes its transcript while it waits on a question too, so a waiting
// session would read "running" for two minutes. The terminal's mark
// (AttentionBoard, the tab's dot) wins: waiting for you, or done (the turn
// ended). A subagent's row (depth > 0) keeps the transcript's word: the
// mark is its parent's.
enum class RowState { Running, Finished, Waiting, Done };
// mark: 0 none, 1 waiting, 2 done (Attention::Mark's order).
RowState rowState(bool running, int mark, int depth);
// "running", "finished", "waiting for you", "done".
const char *stateWords(RowState s);
// One word, for `rowDescriptions` and tests: running, finished, waiting, done.
const char *stateWord(RowState s);
std::string detailLine(RowState state, const std::string &age, const std::string &where,
                       int files, int commands);
// The panel's summary: "1 waiting · 2 running · 3 sessions", "1 session";
// "" for none.
std::string summaryLine(int waiting, int running, int total);

// ------------------------------------- agents in the window's terminals
// The owner's rule (2026-12-22): "regardless of how the spec came to be, we
// should be able to show what is running." Every agent (Claude Code, agy)
// running in one of the window's terminals has a row: its session's, found
// from its process (Claude Code's sessions/<pid>.json, the conversation
// files agy holds open) and listed whatever folder it recorded
// (Index::setPinned); or, when no recorded session matches, a row from the
// process and the terminal alone. Matching by folder stays for the
// sessions not running in the window's terminals.
struct RunningAgent {
    long long terminal = 0;     // the terminal's id (TerminalView terminalID)
    int pid = 0;                // its process, 0 when not known (a remote terminal)
    std::string agent;          // "Claude Code", "Antigravity"
    std::string title;          // the terminal's title
    std::vector<std::string> sessions;   // the session ids its process is in; [] unknown
};
// Every session id the running agents are in: Index::setPinned's.
std::set<std::string> sessionsOf(const std::vector<RunningAgent> &running);
// Those with no row among the listed sessions (`listed`: the ids of every
// row, a session's own and a subagent's): each gets a row of its own, in
// the order given.
std::vector<size_t> unlisted(const std::vector<RunningAgent> &running,
                             const std::set<std::string> &listed);
// Such a row's name: the terminal's title without the agent's own marks
// ("Antigravity CLI · Fix the build" and "✳ Fix the build" are "Fix the
// build"), else "<agent> in a terminal" for a title that says nothing (empty,
// the program's or the shell's own name).
std::string runningName(const std::string &title, const std::string &agent);
// Its second line: "running · Antigravity · in a terminal, no session found"
// ("waiting for you · ..." and "done · ..." from the terminal's mark).
std::string runningDetail(RowState state, const std::string &agent);

// What the panel shows when it has no rows.
//   projectsMissing: the transcripts folder is not there. `agent` names
//   whose ("Claude Code", "Antigravity").
//   everyFolder: the Agents dashboard, which lists every folder's.
std::string emptyText(bool projectsMissing, bool loaded, const std::string &projectsDir,
                      const std::string &agent = "Claude Code", bool everyFolder = false);

// ------------------------------------------------ the Agents dashboard
// The Dock menu's Agents Dashboard (2026-12-23, the owner's "every agent,
// every folder"): every Claude Code and Antigravity session on the Mac,
// grouped by the folder it worked in (AgentIndex::projectFolder), the
// group with the newest activity first and each group's sessions newest
// first.
struct DashboardSession {
    std::string cwd;            // where it worked
    std::string worktree;       // its worktree, "" for none
    double lastActivity = 0;    // Unix seconds
};
struct FolderGroup {
    std::string folder;         // "" for sessions that recorded none
    double newest = 0;          // its newest session's last activity
    std::vector<size_t> sessions;   // indexes into the list given, newest first
};
std::vector<FolderGroup> groupByFolder(const std::vector<DashboardSession> &sessions);
// A group's heading: the folder with the home folder as "~" ("~/Code/shop",
// "/srv/app", "~" itself), or "No folder recorded".
std::string folderTitle(const std::string &folder, const std::string &home);

// --------------------------------------------------------- the worktrees
// A worktree row's badge: "3 ahead · modified", "up to date", "1 ahead",
// "modified"; "" while git has not answered (ahead < 0 and not dirty).
std::string worktreeBadge(int ahead, bool dirty);

// The branch a worktree is compared with (R2.9): the main worktree's branch
// ("main"), or its commit when it is detached; "" when there is none.
std::string mainRef(const std::vector<AgentIndex::Worktree> &all);

// What a worktree's changed file is compared with (R2.9): the main branch
// as it was where the worktree's branch left it (the merge base), so main's
// later work never shows as the agent deleting it. `mergeBase` is what
// `merge-base` printed (whitespace ignored); when it is not a commit (no
// common commit, or the command failed) the main branch's tip is used. The
// label names it for the left pane: "main at the branch point (1a2b3c4)",
// or "main".
struct CompareBase {
    std::string ref;     // what `show <ref>:<path>` takes
    std::string label;
};
CompareBase compareBase(const std::string &mainRef, const std::string &mergeBase);

// Whether a window's folder gets agent sessions indexed: never for the root
// folder or the home folder, which would take in every session on the Mac
// (every transcript read in full on the first refresh).
bool indexesFolder(const std::string &folder, const std::string &home);

// One changed file of a worktree against its main branch.
struct Change {
    char status = 'M';      // M, A, D, R, C, T, U, or '?' for untracked
    std::string path;       // as git prints it, relative to the worktree
    std::string from;       // a rename's or copy's old path
};
// `git diff --name-status -z -M <base>` (status, NUL, path, NUL; R and C
// with a score and two paths), then `git ls-files --others
// --exclude-standard -z` as untracked files. Sorted by path, no duplicates.
std::vector<Change> parseChanges(const std::string &nameStatusZ, const std::string &untrackedZ);

// ---------------------------------------------------------- the evidence
// A test run's summary in words, failures first: "1 failed, 3630 passed",
// "12 passed, 1 skipped", "2 errors, 5 passed"; "" when none was found.
std::string summaryText(const AgentEvidence::Summary &s);

// What the Evidence view says about a command's result: "running" (no
// result yet), "error" or "ok".
const char *resultWord(const AgentEvidence::Command &c);

// Lines between an output's head and tail, as the expander says it:
// "1,234 more lines", "1 more line", or "more lines" when unknown (-1).
std::string moreLinesText(long long omitted);

// A line of output cut for display: at most `max` bytes, on a UTF-8
// character boundary, with "…" added when cut.
std::string clipLine(const std::string &line, size_t max = 400);

// ------------------------------------------------- paths in the terminal
// The "not found in …" note (R2.11): the path as written and the roots
// tried, as "Not found: src/a.py (looked in ~/p, ~/p/.claude/worktrees/x)".
// `home` is shortened to "~".
std::string notFoundText(const std::string &target, const std::vector<std::string> &tried,
                         const std::string &home);

// ------------------------------------------------- a task's session
// Does an indexed session stand for a task New Agent Task started (its
// "starting" row then goes)? Paths already resolved (realpath). When the
// session works in the task's worktree: its worktree is the task's, or
// its folder is the task's or inside it (Claude Code's cwd, agy's
// workspace). Else, for an agent that may name another folder (agy's
// workspace can be wider than its cwd): its first prompt, as the panel
// shows it, is the task's, and it began no earlier than a minute before
// the task.
bool taskMatches(const std::string &taskPath, const std::string &taskPrompt, double taskStarted,
                 const std::string &sessionWorktree, const std::string &sessionCwd,
                 const std::string &sessionPrompt, double sessionStarted);

}  // namespace AgentView
