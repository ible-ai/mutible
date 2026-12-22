// AntigravityGrants.h — pure C++, no I/O. Whether Antigravity's Default mode
// will edit files in a folder without asking, foreseen from what is on this
// computer before the conversation's first message, so the Conversation pane
// can say so up front (Acp::Pane marks the mode; the after-the-fact mark for
// an edit seen made unasked stays beside it).
//
// What decides it, from agy 1.6.1 (.grades/agy-default-mode.md, twelve runs
// against the real agy, and its changelog and docs). Default asks before
// writing a file (a session/request_permission for edit_file or write_file)
// unless the file is covered by a write grant, of which there are two:
//
//   1. The system temp folder: Go's os.TempDir(), which is $TMPDIR as agy's
//      own process sees it at launch, or /tmp when TMPDIR is empty or unset,
//      with everything under it, symlinks resolved (/var/folders is
//      /private/var/folders). It holds whether or not the file is in the
//      workspace, and only that one folder: with TMPDIR set, /tmp is not.
//   2. A `write_file(...)` allow rule in <antigravity home>/antigravity-cli/
//      settings.json ("permissions": {"allow": [...]}) naming the file or a
//      folder above it; `write_file(*)` names everything.
//
// Overrides, first match wins: `"toolPermission": "strict"` asks before
// everything, reads too; an `ask` or `deny` rule for write_file or read_file
// on the path asks (or refuses), beating both grants; `"toolPermission":
// "always-proceed"` never asks, in any mode. The workspace itself grants
// nothing, and trustedWorkspaces, --sandbox and allowNonWorkspaceAccess
// change nothing (runs 2, 4 and 12). Commands are another matter: Default
// asked before every one.
//
// Not read: saved project grants (<antigravity home>/config/projects/*.json,
// whose format was not examined; empty for the owner) and an organization's
// admin policy, which agy fetches. The pane's after-the-fact mark is for
// those, and for an agy that has changed its rule.
//
// The pane only warns; it never changes agy's environment or settings to
// make it ask. A user who wants Default to ask in a temp folder can add an
// `ask` rule for it (`write_file(<folder>)`) to that settings.json.
#pragma once

#include <string>
#include <vector>

namespace AntigravityGrants {

// The mode the forecast is about: agy 1.6.1's Default ("Ask before edits
// and commands, per your permission settings"), its request-review mode.
// The id is the agent's own, from session/new, not a program name.
constexpr const char *kReviewMode = "default";

// What settings.json says that bears on it. Rules as written ("write_file(
// /Users/me/work)"); other tools' rules are kept too and ignored.
struct Rules {
    std::vector<std::string> allow, ask, deny;
    std::string toolPermission;   // as written; "" when not set
    bool operator==(const Rules &o) const {
        return allow == o.allow && ask == o.ask && deny == o.deny &&
               toolPermission == o.toolPermission;
    }
    bool operator!=(const Rules &o) const { return !(*this == o); }
};
// settings.json's text ("" when there is none or it could not be read).
// Text that is not a JSON object (a UTF-8 byte order mark allowed, as agy
// allows) gives no rules.
Rules parseSettings(const std::string &text);

// The temp folder agy grants, from TMPDIR as the agent is started with it:
// "/tmp" when that is empty. The caller resolves symlinks in it.
std::string tempGrant(const std::string &tmpdir);

// Whether a rule names a folder, all of it.
enum class Cover {
    No,      // not the folder, nor anything in it
    Maybe,   // some of it, or a pattern whose meaning is not plain
    Yes,     // the folder and everything in it
};
// Whether `rule` ("write_file(/a/b)") is one of `tool`'s ("write_file") and
// covers `folder` (absolute, symlinks resolved). A leading ~ in the rule's
// path is `home`. agy's path patterns are documented only by example
// (`write_file(*)`, and a folder's path in the runs), so a rule is Yes only
// when it plainly covers the whole folder: `*`, `**`, the folder or one
// above it, alone or followed by `/**`. A glob that may reach into the
// folder, a path inside it, or a relative path is Maybe.
Cover covers(const std::string &rule, const std::string &tool, const std::string &folder,
             const std::string &home);

// Whether `path` is `folder` or inside it, by their text: both absolute,
// /private/var and /var one, trailing slashes and a climb ("/../") not
// counted as inside.
bool within(const std::string &path, const std::string &folder);

struct Inputs {
    std::string folder;    // the conversation's, symlinks resolved
    std::string tempDir;   // tempGrant(TMPDIR as the agent is started), resolved
    std::string home;      // for a ~ in a rule
    Rules rules;
    std::string agentName = "Antigravity";
};

struct Forecast {
    // Default will edit files in the folder without asking (some files,
    // when `partly`).
    bool unasked = false;
    bool partly = false;
    // It will not ask in any mode: "toolPermission": "always-proceed".
    bool everyMode = false;
    // Why, in plain words with no closing stop: for the mode's tooltip when
    // unasked, and for the checks either way.
    std::string reason;
    std::string rule;      // the rule or setting that decided it, as written; "" for none
    bool operator==(const Forecast &o) const {
        return unasked == o.unasked && partly == o.partly && everyMode == o.everyMode &&
               reason == o.reason && rule == o.rule;
    }
};

// agy's rule for Default in `in.folder`, first match wins (see the top):
// strict asks; an ask or deny rule covering the folder asks; always-proceed
// never asks; the temp folder, then an allow rule, edit unasked (an allow
// rule that may cover part of it, `partly`); else it asks. A forecast
// leans towards warning: an ask rule that only may cover the folder does
// not stop the warning, and an allow rule that only may cover it gives one.
Forecast foresee(const Inputs &in);

}  // namespace AntigravityGrants
