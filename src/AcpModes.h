// AcpModes.h — pure C++, no I/O. The pickers under a conversation pane's
// composer: the mode, and whatever else the agent lets a session set.
//
// They are made from what the agent offers, never from names known here:
// the session's `modes`, and its `configOptions` (agy 1.6.1: model,
// thought_level, and "mode" once more, which is left out when `modes` came
// too). The schema's unstable `models` list is not used: agy's says the
// same as its options, with a model and its thinking level in one id.
//
// What a mode may do without asking is the agent's business and its words
// are all there is to go by, so `modeAsks` believes only what it knows: a
// mode with a usual name for one that asks (default, plan, ask, ...) whose
// description does not say otherwise. Every other mode stands out in the
// pane, one it has never heard of too. Nor are the words always true: agy
// 1.6.1's Default ("Ask before edits and commands, per your permission
// settings") edited files in its folder without asking, depending on the
// user's settings and on presets agy fetches, so the pane also marks a
// mode it has seen do that (Acp::Pane, `actedUnasked`), and one the agent's
// settings say will do it in the folder (`foreseenUnasked`).
#pragma once

#include "AcpConversation.h"

#include <string>
#include <vector>

namespace Acp {

struct Picker {
    std::string id;              // the option's id; "mode" for the session's modes
    std::string name;            // "Mode", "Model", "Thinking Level"
    std::string category;        // the option's ("model", "thought_level"); "mode" for modes
    bool isMode = false;
    bool fromModes = false;      // set with session/set_mode, else as an option
    std::string current;         // the value on now
    std::string currentName;
    std::string wantedName;      // the one asked for and not on yet, else ""
    bool standsOut = false;      // the mode on, or asked for, does not always ask first
    // The modes the pane saw edit a file without asking, though their words
    // say they ask; `seenUnasked` when the one on is among them.
    std::vector<std::string> actedUnasked;
    bool seenUnasked = false;
    // The modes foreseen to edit files in the folder without asking, before
    // any has (the agent's own settings and the folder: AntigravityGrants.h),
    // and why in plain words; `foreseen` when the one on is among them.
    std::vector<std::string> foreseenUnasked;
    std::string foreseenWhy;
    bool foreseen = false;
    std::vector<Choice> choices;
    std::string nameOf(const std::string &value) const;   // the value itself when not offered
    const Choice *choice(const std::string &value) const;
    // modeAsks, unless the mode was seen, or is foreseen, editing without
    // asking.
    bool asks(const Choice &mode) const;
};

// Whether a mode is known to ask before it edits a file or runs a command.
bool modeAsks(const Choice &mode);

// The mode first, then the select options in the agent's order. None for a
// conversation whose agent offers none.
std::vector<Picker> pickersOf(const Conversation &c);

// The value after `value` in the picker's order, round again at the end.
std::string nextValue(const Picker &p, const std::string &value);

// The mode on: the session's, or its "mode" option's; "" for none.
std::string modeOf(const Conversation &c);

}  // namespace Acp
