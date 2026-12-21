// EditPlacement.h — pure C++, no I/O. Where an agent's edit goes in a file:
// an agent proposing a change often sends the hunk alone (the text to
// replace and its replacement, with no line numbers), so the whole file
// before and after is worked out here, as the agent will do it. Neutral:
// Antigravity's edit_file (AntigravityReview.h) and an Agent Client
// Protocol diff (AcpAsk.h) both use it.
#pragma once
#include <cstddef>
#include <string>

namespace EditPlacement {

struct Placed {
    bool ok = false;
    std::string after;      // the whole file once the edit is made
    std::string error;      // why it has no one place ("the target is not in the file")
    int found = 0;          // how many times the target is in the file
    // With one occurrence: the replaced bytes of `before`.
    size_t start = 0, end = 0;
};

// `target`, which must be in `before` exactly once unless `allowMultiple`
// (every occurrence is then replaced), replaced with `replacement`. An
// empty target has no place.
Placed replace(const std::string &before, const std::string &target,
               const std::string &replacement, bool allowMultiple = false);

}   // namespace EditPlacement
