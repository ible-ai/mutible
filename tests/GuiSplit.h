// GuiSplit.h — CI's GUI checks as several processes at once, each taking a
// share of the suites balanced by the time each took on CI. Plain C++17,
// header only, used by the Mac's harness (mac/tests/gui/Harness.mm,
// MC_GUI_SHARD=<k>/<n>) and tested by the core's `gui-split:*` groups.
//
// The times are a committed table, mac/tests/gui/suite-times.txt, one
// "<suite> <seconds>" a line (# starts a comment), made from a CI run's
// log by scripts/gui-suite-times.sh. Every process reads the same table
// and the same suites and so draws the same split; none needs to know
// what the others run. The split is the greedy one: the suites by time,
// longest first, each to the process with the least time so far (the
// lowest numbered on a tie). A suite the table lacks (one added since it
// was made) goes, after those, to the process with the least time then,
// counted at the table's median, so a new suite lands where there is
// room rather than all of them in one process, as they did in the second
// of the two lists CI kept by hand until 2026-12-22.
#pragma once
#include <algorithm>
#include <cstdlib>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace GuiSplit {

// "<k>/<n>", 1 <= k <= n <= 16: this process's share and how many there
// are. Anything else is false, so a typo is said rather than run as some
// other share.
inline bool parseShard(const std::string &text, int *k, int *n) {
    const size_t slash = text.find('/');
    if (slash == std::string::npos || slash == 0 || slash + 1 >= text.size()) return false;
    for (size_t i = 0; i < text.size(); i++)
        if (i != slash && (text[i] < '0' || text[i] > '9')) return false;
    if (slash > 2 || text.size() - slash - 1 > 2) return false;
    const int a = std::atoi(text.substr(0, slash).c_str());
    const int b = std::atoi(text.substr(slash + 1).c_str());
    if (b < 1 || b > 16 || a < 1 || a > b) return false;
    *k = a;
    *n = b;
    return true;
}

// The table's text: "<suite> <seconds>" a line, blank lines and anything
// after # left out. A line that is not a name and a number is in `bad`.
inline std::map<std::string, double> parseTimes(const std::string &text,
                                                std::vector<std::string> *bad = nullptr) {
    std::map<std::string, double> out;
    std::istringstream in(text);
    for (std::string line; std::getline(in, line);) {
        const size_t hash = line.find('#');
        if (hash != std::string::npos) line.erase(hash);
        std::istringstream words(line);
        std::string name, seconds, extra;
        if (!(words >> name)) continue;
        char *end = nullptr;
        const double s = (words >> seconds) ? std::strtod(seconds.c_str(), &end) : -1;
        if (seconds.empty() || !end || *end || s < 0 || (words >> extra)) {
            if (bad) bad->push_back(line);
            continue;
        }
        out[name] = s;
    }
    return out;
}

// What a suite the table lacks is counted at: the table's median, or 10 s
// for an empty table.
inline double unknownTime(const std::map<std::string, double> &times) {
    if (times.empty()) return 10;
    std::vector<double> v;
    for (const auto &[name, s] : times) v.push_back(s);
    std::sort(v.begin(), v.end());
    return v.size() % 2 ? v[v.size() / 2] : (v[v.size() / 2 - 1] + v[v.size() / 2]) / 2;
}

// Each suite's process, 0 to n-1, in the order the suites were given.
inline std::vector<int> split(const std::vector<std::string> &suites,
                              const std::map<std::string, double> &times, int n) {
    std::vector<int> out(suites.size(), 0);
    if (n <= 1) return out;
    std::vector<size_t> known, unknown;
    for (size_t i = 0; i < suites.size(); i++)
        (times.count(suites[i]) ? known : unknown).push_back(i);
    std::stable_sort(known.begin(), known.end(), [&](size_t a, size_t b) {
        const double ta = times.at(suites[a]), tb = times.at(suites[b]);
        return ta != tb ? ta > tb : suites[a] < suites[b];
    });
    std::vector<double> load(n, 0);
    const double guess = unknownTime(times);
    auto place = [&](size_t i, double t) {
        int best = 0;
        for (int p = 1; p < n; p++)
            if (load[p] < load[best]) best = p;
        out[i] = best;
        load[best] += t;
    };
    for (size_t i : known) place(i, times.at(suites[i]));
    for (size_t i : unknown) place(i, guess);
    return out;
}

}   // namespace GuiSplit
