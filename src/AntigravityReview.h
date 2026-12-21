// AntigravityReview.h — pure C++, no I/O. Reviewing Antigravity's (`agy`)
// file edits in mutible before they are made: what a PreToolUse hook is
// handed for agy's edit tools, the text the file would hold afterwards, and
// the hook's answer once the user has decided. A prototype for the editor
// connection with agy (.grades/agy-editor-connection.md, option C): the
// Mac side (the hook's command waiting on the window, the comparison tab
// with its decision bar) is not written yet.
//
// What agy 1.6.1 does, recorded in a scratch folder (agy acp, a workspace
// .agents/hooks.json; tests/fixtures/antigravity/hooks):
//   - edit_file's arguments are Path, Target and Replacement (and
//     AllowMultiple, named in agy's error text: "Target appears %d times in
//     the file; ... set AllowMultiple to true to replace every occurrence");
//     Target must appear exactly once otherwise. write_file's are Path and
//     Content. The Target is the hunk alone, with no line numbers, so the
//     whole file's before and after are worked out here.
//   - A PreToolUse hook may take as long as its timeout (35 s was waited
//     for) and agy waits for it.
//   - {"decision": "deny", "reason": ...} refuses the call; the model is
//     told "tool call denied by pre-tool hook: <reason>".
//   - {"decision": "auto_approve"} runs it without agy's own prompt.
//     {"decision": "allow"} does NOT skip the prompt: agy still asked.
//   - "overwrite" replaces arguments before the call runs (Replacement was
//     replaced and the file got the hook's text; the model is told so).
//   - `{}` is "carry on": agy's own permission checks and prompt.
// Not seen: AllowMultiple set, write_file on an existing file (an Overwrite
// or Append argument; agy's text says "Overwrite and Append cannot both be
// true"), the ReplacementChunks form, and an overwritten Target. Those are
// read as written below and refused when unsure.
#pragma once
#include "Json.h"
#include <string>

namespace AntigravityReview {

struct ProposedEdit {
    enum Kind { None, Replace, Write };
    Kind kind = None;               // None: not an edit mutible reviews
    std::string tool;               // "edit_file", "write_file"
    std::string toolCallId;
    std::string path;               // as agy sent it (absolute)
    std::string target, replacement;   // Replace
    bool allowMultiple = false;        // Replace: every occurrence
    std::string content;               // Write
    bool append = false;               // Write: Append was true
    std::string conversationId, cwd;   // from the hook's input, when read from one
};

// A tool call's name and arguments: a hook's toolCall {name, args}, or an
// ACP tool call's name and rawInput. Arguments are read in any case, as
// agy's own names vary (Path, path).
ProposedEdit fromToolCall(const std::string &name, const Json &args);
// A PreToolUse hook's stdin. None for another event or tool, or bad JSON.
ProposedEdit parseHookInput(const std::string &text);

struct Applied {
    bool ok = false;
    std::string after;      // the whole file once the edit is made
    std::string error;      // why it would fail (agy would fail too)
    // Replace with one occurrence: the replaced bytes of `before`.
    size_t start = 0, end = 0;
};
// What the file would hold after the edit, given what it holds now
// (`exists` false for a file that is not there yet).
Applied apply(const ProposedEdit &edit, const std::string &before, bool exists);

enum class Verdict {
    Pass,           // not ours, or no answer: agy's own checks ("{}")
    Accept,         // run it as proposed, without agy's prompt
    Reject,         // refuse it
    AcceptEdited,   // run it so the file ends as `accepted`
};

// The hook's stdout. `before` is the file as it was shown, `accepted` the
// text the user kept (AcceptEdited; Accept and Reject ignore it). Accepted
// text equal to the proposal is an Accept, equal to `before` a Reject. For
// Replace, a change kept inside the replaced span overwrites Replacement
// alone; a change outside it overwrites Target with the whole file and
// Replacement with the accepted text. Where the edited text cannot be
// expressed (an append whose kept text does not start with the file, an
// empty file under Replace), the answer is a refusal saying so.
std::string reply(Verdict verdict, const ProposedEdit &edit, const std::string &before,
                  const std::string &accepted = "", const std::string &reason = "");

// The default refusal's reason, as the model reads it.
extern const char *const kRejectedReason;

}   // namespace AntigravityReview
