// AntigravityReview.cpp — see AntigravityReview.h.
#include "AntigravityReview.h"

#include <cctype>

namespace AntigravityReview {

const char *const kRejectedReason = "The user rejected this change in mutible.";

namespace {

std::string lower(const std::string &s) {
    std::string r = s;
    for (char &c : r) c = (char)std::tolower((unsigned char)c);
    return r;
}

// args[key], the key matched without regard to case.
const Json &arg(const Json &args, const char *key) {
    static const Json null;
    if (!args.isObject()) return null;
    const std::string want = lower(key);
    for (const auto &kv : args.items())
        if (lower(kv.first) == want) return kv.second;
    return null;
}

size_t count(const std::string &text, const std::string &needle) {
    if (needle.empty()) return 0;
    size_t n = 0;
    for (size_t at = text.find(needle); at != std::string::npos;
         at = text.find(needle, at + needle.size()))
        n++;
    return n;
}

std::string replaceAll(const std::string &text, const std::string &from, const std::string &to) {
    std::string out;
    size_t pos = 0;
    for (size_t at = text.find(from); at != std::string::npos; at = text.find(from, pos)) {
        out.append(text, pos, at - pos);
        out += to;
        pos = at + from.size();
    }
    out.append(text, pos, std::string::npos);
    return out;
}

bool startsWith(const std::string &s, const std::string &p) {
    return s.size() >= p.size() && s.compare(0, p.size(), p) == 0;
}
bool endsWith(const std::string &s, const std::string &p) {
    return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0;
}

std::string decision(const char *what) {
    return Json::object({{"decision", what}}).dump();
}

std::string refusal(const std::string &reason) {
    return Json::object({{"decision", "deny"}, {"reason", reason}}).dump();
}

std::string overwrite(Json fields) {
    return Json::object({{"decision", "auto_approve"}, {"overwrite", std::move(fields)}}).dump();
}

}   // namespace

ProposedEdit fromToolCall(const std::string &name, const Json &args) {
    ProposedEdit e;
    e.tool = name;
    const std::string path = arg(args, "Path").asString();
    if (path.empty() || path[0] != '/') return e;
    if (name == "edit_file") {
        const Json &target = arg(args, "Target"), &replacement = arg(args, "Replacement");
        if (!target.isString() || !replacement.isString() || target.asString().empty()) return e;
        e.kind = ProposedEdit::Replace;
        e.path = path;
        e.target = target.asString();
        e.replacement = replacement.asString();
        e.allowMultiple = arg(args, "AllowMultiple").asBool(false);
    } else if (name == "write_file") {
        const Json &content = arg(args, "Content");
        if (!content.isString()) return e;
        e.kind = ProposedEdit::Write;
        e.path = path;
        e.content = content.asString();
        e.append = arg(args, "Append").asBool(false);
    }
    return e;
}

ProposedEdit parseHookInput(const std::string &text) {
    Json in;
    if (!Json::parse(text, in) || !in.isObject()) return ProposedEdit();
    if (in["hookEventName"].asString() != "PreToolUse") return ProposedEdit();
    const Json &call = in["toolCall"];
    ProposedEdit e = fromToolCall(call["name"].asString(), call["args"]);
    e.toolCallId = call["id"].asString();
    e.conversationId = in["conversationId"].asString();
    e.cwd = in["cwd"].asString();
    return e;
}

Applied apply(const ProposedEdit &edit, const std::string &before, bool exists) {
    Applied a;
    switch (edit.kind) {
    case ProposedEdit::None:
        a.error = "not an edit";
        return a;
    case ProposedEdit::Write:
        a.ok = true;
        a.after = edit.append && exists ? before + edit.content : edit.content;
        a.start = edit.append && exists ? before.size() : 0;
        a.end = edit.append && exists ? before.size() : before.size();
        return a;
    case ProposedEdit::Replace: {
        if (!exists) {
            a.error = "the file does not exist";
            return a;
        }
        const size_t n = count(before, edit.target);
        if (n == 0) {
            a.error = "the target is not in the file";
            return a;
        }
        if (n > 1 && !edit.allowMultiple) {
            a.error = "the target appears " + std::to_string(n) + " times in the file";
            return a;
        }
        a.ok = true;
        if (n == 1) {
            a.start = before.find(edit.target);
            a.end = a.start + edit.target.size();
            a.after = before.substr(0, a.start) + edit.replacement + before.substr(a.end);
        } else {
            a.after = replaceAll(before, edit.target, edit.replacement);
            a.start = 0;
            a.end = before.size();
        }
        return a;
    }
    }
    return a;
}

std::string reply(Verdict verdict, const ProposedEdit &edit, const std::string &before,
                  const std::string &accepted, const std::string &reason) {
    if (edit.kind == ProposedEdit::None || verdict == Verdict::Pass) return "{}";
    const std::string why = reason.empty() ? std::string(kRejectedReason) : reason;
    if (verdict == Verdict::Reject) return refusal(why);
    if (verdict == Verdict::Accept) return decision("auto_approve");

    // AcceptEdited: what the proposal would give, against what was kept.
    // A Write shows a missing file as empty, so `before` empty is "new".
    const bool exists = edit.kind == ProposedEdit::Replace || !before.empty();
    const Applied proposed = apply(edit, before, exists);
    if (!proposed.ok) return "{}";   // agy's own call fails the same way
    if (accepted == proposed.after) return decision("auto_approve");
    if (accepted == before) return refusal(why);

    if (edit.kind == ProposedEdit::Write) {
        if (!edit.append || !exists) return overwrite(Json::object({{"Content", accepted}}));
        if (startsWith(accepted, before))
            return overwrite(Json::object({{"Content", accepted.substr(before.size())}}));
        return refusal("The user kept a different version of " + edit.path +
                       " in mutible than an append can write; ask before changing it.");
    }

    // Replace: keep Target when the user's change stays inside its span.
    if (!edit.allowMultiple) {
        const std::string prefix = before.substr(0, proposed.start);
        const std::string suffix = before.substr(proposed.end);
        if (accepted.size() >= prefix.size() + suffix.size() && startsWith(accepted, prefix) &&
            endsWith(accepted, suffix))
            return overwrite(Json::object(
                {{"Replacement",
                  accepted.substr(prefix.size(), accepted.size() - prefix.size() - suffix.size())}}));
    }
    if (before.empty())
        return refusal("The user kept a different version of " + edit.path +
                       " in mutible than this edit can write; ask before changing it.");
    return overwrite(Json::object(
        {{"Target", before}, {"Replacement", accepted}, {"AllowMultiple", false}}));
}

}   // namespace AntigravityReview
