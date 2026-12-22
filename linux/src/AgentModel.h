// AgentModel.h — one window's view of the agents that worked in its folder
// (PARITY.md item 3.5, part one; the Mac's MCAgentModel in mac/src/AgentModel.mm).
// The core's AgentIndex lives on a worker thread of its own (it is not
// thread-safe and its rows point into it); what the main loop sees is an
// immutable Snapshot copied out of it and handed over with g_idle_add.
//
// Read-only toward Claude Code's data: the transcripts and scratchpads are
// only stat'ed and read. Changes are followed with GFileMonitor on the
// transcripts folder, the scratchpads' folder and each project folder in the
// first, plus a slow poll while the panel shows (monitors are not recursive,
// and a subagent's transcript is two folders down); a folder that is not
// there yet is watched through the nearest one above it that is.
//
// Where the files are: $MUTIBLE_CLAUDE_PROJECTS, else ~/.claude/projects;
// $MUTIBLE_CLAUDE_TMP, else /tmp/claude-<uid>.
//
// Antigravity's sessions (agy, AntigravitySessions.h; the Mac's second
// index in MCAgentModel) are listed beside Claude Code's, newest first,
// whatever agent.harness says, since agy may run in a terminal anyway: a
// second index over its conversation list and transcripts, in
// $MUTIBLE_ANTIGRAVITY_DIR, else agent.antigravity-home's antigravity-cli
// folder (~/.gemini/antigravity-cli), followed with GFileMonitor on that
// folder (a write to its database's -wal is a change) and its brain
// folder, or on the folder above it while agy has made none, never
// further up. Its rows carry the agent's name ("Antigravity"). Read only,
// as Claude Code's.
#pragma once

#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "AgentIndex.h"

namespace AgentModelData {

struct File {
    std::string path;
    AgentIndex::Place place = AgentIndex::Place::Outside;
    int writes = 0, edits = 0, failed = 0;
    bool exists = true;
    std::string folderText;   // as AgentView::folderText says
};

struct Group {
    AgentIndex::Place place = AgentIndex::Place::Main;
    std::string title;
    std::vector<File> files;
};

struct Work {
    std::string transcript, sessionId, agentId, parent;
    std::string name, title, agentType, cwd, gitBranch;
    std::string worktreePath, worktreeBranch, scratchpad;
    double started = 0, lastActivity = 0, written = 0;
    bool finished = false;
    int badLines = 0, filesTouched = 0, bashCommands = 0, depth = 0;
    std::vector<Group> groups;
    std::vector<Work> subagents;
    // Whose session it is: "" for Claude Code's, "Antigravity" for agy's.
    std::string agent;
    // Written in the last two minutes and not marked finished.
    bool runningAt(double now) const {
        return !finished && now - std::max(lastActivity, written) <= 120;
    }
    // The branch, led by the agent for another agent's session
    // ("Antigravity · main"), as the Mac's MCAgentWork.whereText.
    std::string whereText() const {
        const std::string branch = worktreeBranch.empty() ? gitBranch : worktreeBranch;
        if (agent.empty()) return branch;
        return branch.empty() ? agent : agent + " · " + branch;
    }
};

struct Snapshot {
    std::vector<Work> sessions;     // newest first, subagents nested
    size_t sessionCount = 0;        // with the subagents
    std::vector<std::string> scratchpads;
    bool loaded = false;            // the first refresh has finished
    bool projectsMissing = false;   // the transcripts folder is not there
    bool antigravityMissing = false;   // Antigravity's folder is not there
    std::string projectsDir, tmpRoot, antigravityDir;
    unsigned generation = 0;
};

}  // namespace AgentModelData

class AgentModel {
public:
    // `folder` is the window's folder (any spelling).
    explicit AgentModel(const std::string& folder);
    ~AgentModel();   // stops the thread and the monitors

    // Called on the main loop whenever a new snapshot was published.
    std::function<void()> onChange;

    std::shared_ptr<const AgentModelData::Snapshot> snapshot() const;
    void setFolder(const std::string& folder);
    // Reread what changed (coalesced).
    void refresh();
    // The slow poll runs only while the panel shows.
    void setPanelShown(bool shown);
    const std::string& projectsDir() const { return projectsDir_; }
    const std::string& tmpRoot() const { return tmpRoot_; }

    static std::string defaultProjectsDir();
    static std::string defaultTmpRoot();
    // Antigravity's antigravity-cli folder: $MUTIBLE_ANTIGRAVITY_DIR, else
    // AntigravitySessions::cliDir of what antigravityHome says (main.cpp
    // sets it to agent.antigravity-home resolved), else of ~/.gemini.
    static std::string defaultAntigravityDir();
    static std::function<std::string()> antigravityHome;
    // The folder its sessions are read from now; it follows the setting at
    // the next refresh.
    std::string antigravityDir() const;

    struct Impl;
private:
    std::unique_ptr<Impl> impl_;
    std::string projectsDir_, tmpRoot_;
};
