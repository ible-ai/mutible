// AntigravityUsage.h — pure C++, no I/O. The plan usage of Antigravity's
// CLI (`agy`), for the Agents panel's PLAN USAGE while agent.harness is
// Antigravity, as ClaudeUsage.h is for Claude Code's.
//
// agy 1.6 prints it with `agy usage --json` (one line; the same as `agy -p
// "/usage" --output-format json`), recorded 2026-12-20 from agy 1.6.1 in
// tests/fixtures/antigravity/usage/weekly.json:
//
//   {"conversation_id": "", "status": "SUCCESS", "response": "<the text
//    table>", ..., "command": {"name": "usage", "data": {"description":
//    "...", "groups": [{"name": "Gemini Models", "description": "...",
//    "buckets": [{"id": "gemini-weekly", "name": "Weekly Limit Remaining",
//    "description": "...", "window": "weekly", "remaining_fraction":
//    0.92, "reset_time": "2026-12-27T21:17:35Z"}]}]}}}
//
// What agy's changelog adds: a bucket may give `remaining_amount` (a count)
// instead of a fraction, or neither ("quota info unavailable"; both are
// left out of the JSON when missing), may have no reset time, and a plan
// may have groups with no buckets at all (a shared-pool Workspace plan).
// Anything else (status not SUCCESS, no command.data) is an error, with
// agy's own words when it gave any.
//
// Unlike Claude Code's, this is agy's own figure for the whole account, so
// there is no forecast: what is left of each limit, and when it resets.
//
// The program asked is agent.command's (AgentHarness::programPath), `agy`
// only by default, and every message names it as configured: `program`
// below is its base name (AgentHarness::programName), "agy" by default.
#pragma once
#include "AgentHarness.h"
#include <string>
#include <vector>

namespace AntigravityUsage {

struct Bucket {
    std::string id, name, description, window;   // window: "weekly", ...
    double remainingFraction = -1;   // 0..1; -1 when not given
    double remainingAmount = -1;     // a count; -1 when not given
    double resetTime = 0;            // Unix seconds; 0 when not given
};

struct Group {
    std::string name, description;
    std::vector<Bucket> buckets;
};

struct Report {
    bool ok = false;
    std::string error;        // when not ok: why, in agy's words when it gave any
    std::string description;  // command.data.description: how the limits work
    std::vector<Group> groups;
};

// `agy usage --json`'s output (its last line that is a JSON object, so a
// warning printed before it does not matter). False, with `error`, when it
// is not agy's answer or agy reports a failure; `program` names it there
// ("jetski printed nothing").
bool parse(const std::string &output, Report &out,
           const std::string &program = AgentHarness::info(AgentHarness::Kind::Antigravity).program);

// The report as lines of prose for the panel, at `now` (Unix seconds):
//   "Gemini Models: 92% of the weekly limit left; it resets in 6 d 18 h."
//   "Gemini Models: 40 left of the daily limit."
//   "Gemini Models: weekly limit, no figure given."
//   "Gemini Models: Credits, 2.5 left." for a bucket with no window
//   "<group>: <its description>" for a group with no buckets
// and one line for a failure or a report with nothing in it.
std::vector<std::string> describe(const Report &r, double now);

// The shell line that asks agy, for `/bin/zsh -l -c`: "exec <program>
// usage --json", the program agent.command runs as written
// (AgentHarness::programPath: its options and variables dropped, since
// `usage` takes none of them; quoted, a leading ~/ left to the shell), or
// "agy" when it names none.
std::string shellLine(const std::string &agentCommand);

// What the panel says when the program could not be run or said nothing it
// can read: its exit status and the first line of what it printed on
// stderr, the program named as `program` (its base name).
std::string failureLine(int status, const std::string &stderrText,
                        const std::string &program =
                            AgentHarness::info(AgentHarness::Kind::Antigravity).program);

// The least time between two runs of `agy usage` (a process and a network
// request each): a minute. The Agents panel asks on each reload, and its
// Claude Code forecast at most every 5 s, so this is never more often.
constexpr double kMinInterval = 60;

}  // namespace AntigravityUsage
