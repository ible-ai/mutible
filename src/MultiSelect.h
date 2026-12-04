// MultiSelect.h — several rows or tabs selected at once (the file tree's
// Command-click and Shift-click, the editor tabs' Command-click), and what
// a command does with them: the order they were picked in, which of them a
// right click acts on, and the two that Compare Selected compares. Items
// are named by strings (a tree row's path, a tab's id), so any list can
// use it. Header only, no I/O.
#pragma once

#include <algorithm>
#include <string>
#include <vector>

namespace MultiSelect {

// The selection in the order it was made: the items of `previous` still in
// `current`, in their order, then those new in `current`, in its order (a
// Shift-click's range comes in row order). A list view reports only which
// rows are selected; calling this after each click keeps the order.
inline std::vector<std::string> ordered(const std::vector<std::string> &previous,
                                        const std::vector<std::string> &current) {
    std::vector<std::string> out;
    out.reserve(current.size());
    auto in = [](const std::vector<std::string> &v, const std::string &s) {
        return std::find(v.begin(), v.end(), s) != v.end();
    };
    for (const std::string &p : previous)
        if (in(current, p) && !in(out, p)) out.push_back(p);
    for (const std::string &c : current)
        if (!in(out, c)) out.push_back(c);
    return out;
}

// What a right click's command acts on, as in Finder and VS Code: the whole
// selection when the clicked item is part of it, else the clicked item
// alone. With no clicked item (a key, the menu bar), the selection.
inline std::vector<std::string> actedOn(const std::vector<std::string> &selection,
                                        const std::string &clicked) {
    if (clicked.empty()) return selection;
    if (std::find(selection.begin(), selection.end(), clicked) != selection.end())
        return selection;
    return {clicked};
}

// The paths to move or trash: those inside another of them go with it, so
// a folder and a file inside it are one move, never a move and a miss.
inline std::vector<std::string> outermost(const std::vector<std::string> &paths) {
    std::vector<std::string> out;
    for (const std::string &p : paths) {
        bool inside = false;
        for (const std::string &q : paths) {
            if (&q == &p || q.empty()) continue;
            const std::string dir = q.back() == '/' ? q : q + "/";
            if (p.size() > dir.size() && p.compare(0, dir.size(), dir) == 0) {
                inside = true;
                break;
            }
        }
        if (!inside && std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
    }
    return out;
}

// Compare Selected: exactly two different items, the first picked on the
// left. `ok` false says why not, in a sentence for the status bar.
struct Pair {
    bool ok = false;
    std::string left, right;
    std::string why;
};
inline Pair comparePair(const std::vector<std::string> &picked) {
    Pair p;
    std::vector<std::string> two;
    for (const std::string &s : picked)
        if (!s.empty() && std::find(two.begin(), two.end(), s) == two.end()) two.push_back(s);
    if (two.size() == 2) {
        p.ok = true;
        p.left = two[0];
        p.right = two[1];
    } else if (two.size() < 2) {
        p.why = "Select two files to compare: Command-click the second one.";
    } else {
        p.why = "Compare Selected compares two files; " + std::to_string(two.size()) +
                " are selected.";
    }
    return p;
}

}   // namespace MultiSelect
