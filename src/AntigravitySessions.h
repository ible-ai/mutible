// AntigravitySessions.h — C++17 and the system libsqlite3 (through
// SqliteRead.h). Which Antigravity (`agy`) conversations worked in a
// folder, for the Agents panel: agy lists every conversation in
// `~/.gemini/antigravity-cli/conversation_summaries.db`, and each
// one's steps are in `~/.gemini/antigravity-cli/brain/<id>/
// .system_generated/logs/transcript.jsonl` (AgentTranscript::antigravity()
// reads those); ~/.gemini is agent.antigravity-home's default.
//
// The database is agy's own, open while agy runs: it is read through
// SqliteRead::Database, which opens it read-only (mode=ro, query_only, an
// authorizer that lets only reads run; immutable=1 when no -shm is beside
// it), so mutible never writes it, never makes a file beside it, and holds
// a shared lock only while its one SELECT runs. Nothing here writes
// anything.
//
// Its table, as agy 1.1.22 has it (checked against the owner's copy of
// two sessions): conversation_summaries (conversation_id, title, preview,
// step_count, last_modified_time, workspace_uris, status, source,
// project_id, agent_name, parent_conversation_id, nesting_depth, ...,
// not_fully_idle, killed, last_user_input_time, ...). Times are text,
// "2026-12-20 21:17:39.679758+00:00"; workspace_uris a JSON list of
// file:// URIs; status "CASCADE_RUN_STATUS_IDLE" for a session at rest;
// title "" until agy names it, preview the first prompt. Columns are read
// by name, so one added or moved does no harm, and a missing one reads as
// empty. Not yet seen (read tolerantly): a running session's status, a
// subagent's row (parent_conversation_id, nesting_depth), a workspace
// path with characters a URI escapes.
#pragma once
#include "AgentIndex.h"

#include <string>
#include <vector>

namespace AntigravitySessions {

struct Summary {
    std::string id;             // conversation_id
    std::string title;
    std::string preview;        // the first prompt, as agy keeps it
    std::string status;         // "CASCADE_RUN_STATUS_IDLE", ...
    std::string parentId;       // parent_conversation_id, "" for a top-level one
    std::vector<std::string> workspaces;   // absolute paths, from workspace_uris
    int steps = 0;              // step_count
    double lastModified = 0;    // Unix seconds
    double lastUserInput = 0;
    bool killed = false;
    bool notFullyIdle = false;
};

// <antigravity home>/antigravity-cli (the home is agent.antigravity-home,
// ~/.gemini by default: Settings::antigravityHome), and the database and
// brain folder in it.
std::string cliDir(const std::string &antigravityHome);
std::string databasePath(const std::string &cliDir);
std::string brainDir(const std::string &cliDir);
// A conversation's transcript: <brain>/<id>/.system_generated/logs/transcript.jsonl.
// "" for an id that could leave the folder (a '/', "..", empty).
std::string transcriptPath(const std::string &brainDir, const std::string &id);

// "file:///a/b%20c" -> "/a/b c"; "" for anything but a local file URI.
std::string pathFromFileUri(const std::string &uri);
// workspace_uris: a JSON list of URIs. A list cut short (the reader keeps
// at most SqliteRead::kMaxCellBytes of a value) still gives its whole
// URIs; a bare path is taken as it is.
std::vector<std::string> workspacePaths(const std::string &urisJson);

// Done for now: killed, or idle and not "not fully idle", or a status that
// says it ended (DONE, COMPLETE, CANCEL, ERROR). Anything else, a running
// status included, is not: the panel then goes by the transcript's date.
bool finished(const Summary &s);

// A run mutible's own Cmd+I bar started (its prompt begins with the
// inline agent's preamble): not work in the folder, so not listed.
bool isInlineRun(const Summary &s);

// The rows of a page of conversation_summaries, by column name.
std::vector<Summary> fromPage(const std::vector<std::string> &columns,
                              const std::vector<std::vector<std::string>> &rows);

// Reads the database (read-only, as above): every conversation, at most
// `limit`. False with `why` when it is missing or cannot be read.
bool read(const std::string &databasePath, std::vector<Summary> *out, std::string *why,
          size_t limit = 5000);

// The sessions as the index lists them: each with its transcript in
// `brainDir`, its folders, title, preview, times and whether it is done;
// mutible's own Cmd+I runs left out.
std::vector<AgentIndex::CatalogEntry> catalog(const std::vector<Summary> &summaries,
                                              const std::string &brainDir);

// The conversations a running agy is in, from the files it holds open (the
// Mac's libproc, Linux's /proc/<pid>/fd): agy 1.6.2 keeps its current
// conversation's <cli>/conversations/<id>.db (and -wal, -shm) open, its
// <cli>/presence/<id>.lock, and its <cli>/brain/<id> folder. Its log
// (<cli>/log/cli-<time>.log, "Starting language server process with pid
// N", then "Created conversation <id>") says it too, but in words a
// version may change; daemon/cli_<port>.json gives the pid and no
// conversation. Ids in the order first seen, no duplicates; only paths
// under `cliDir` (its real path, as the system reports open files) count,
// any when it is "".
std::vector<std::string> conversationsInOpenFiles(const std::vector<std::string> &paths,
                                                  const std::string &cliDir);

// For AgentIndex::Options::catalog: reads `cliDir`'s database on every
// call (an empty list when there is none).
std::function<std::vector<AgentIndex::CatalogEntry>()> catalogReader(const std::string &cliDir);

}  // namespace AntigravitySessions
