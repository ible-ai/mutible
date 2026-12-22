// CI's GUI checks split by time into processes (tests/GuiSplit.h), and the
// committed table of times it reads (mac/tests/gui/suite-times.txt).
#include "GuiSplit.h"
#include <dirent.h>

static void testGuiSplit() {
    GROUP("gui-split:shard");
    {
        int k = 0, n = 0;
        CHECK(GuiSplit::parseShard("1/3", &k, &n) && k == 1 && n == 3);
        CHECK(GuiSplit::parseShard("3/3", &k, &n) && k == 3 && n == 3);
        CHECK(GuiSplit::parseShard("12/16", &k, &n) && k == 12 && n == 16);
        for (const char *bad : {"", "3", "0/3", "4/3", "1/0", "1/17", "/3", "1/", "a/3", "1/3x", "-1/3",
                                "1 /3", "001/3"})
            CHECK(!GuiSplit::parseShard(bad, &k, &n));
    }

    GROUP("gui-split:times");
    {
        std::vector<std::string> bad;
        const auto t = GuiSplit::parseTimes("# a comment\n\nacp 41.5\n  tree 3   # trailing\n"
                                            "oops\nlatex x\nfolding 2 3\nzoomfit 12\n",
                                            &bad);
        CHECK(t.size() == 3 && t.at("acp") == 41.5 && t.at("tree") == 3 && t.at("zoomfit") == 12);
        CHECK(bad.size() == 3);
        CHECK(GuiSplit::unknownTime(t) == 12);
        CHECK(GuiSplit::unknownTime({}) == 10);
        CHECK(GuiSplit::unknownTime({{"a", 2}, {"b", 4}}) == 3);
    }

    GROUP("gui-split:split");
    {
        // Longest first, each to the least loaded (the lowest numbered on a
        // tie): 50 | 30+15+10 | 25+20.
        const std::vector<std::string> s = {"a", "b", "c", "d", "e", "f"};
        const std::map<std::string, double> t = {{"a", 50}, {"b", 30}, {"c", 25},
                                                 {"d", 20}, {"e", 15}, {"f", 10}};
        const auto out = GuiSplit::split(s, t, 3);
        CHECK(out == std::vector<int>({0, 1, 2, 2, 1, 1}));
        // One process takes everything.
        CHECK(GuiSplit::split(s, t, 1) == std::vector<int>(6, 0));
        // The same suites in another order are split the same way.
        const std::vector<std::string> r(s.rbegin(), s.rend());
        const auto back = GuiSplit::split(r, t, 3);
        for (size_t i = 0; i < s.size(); i++) CHECK(back[s.size() - 1 - i] == out[i]);
        // Suites the table lacks go to the least loaded process, one at a
        // time, each counted at the median (22.5), not all to one: x to
        // the third (45 so far), then y to the first (50).
        const std::vector<std::string> u = {"a", "b", "c", "d", "e", "f", "x", "y"};
        const auto withNew = GuiSplit::split(u, t, 3);
        CHECK(withNew[6] == 2 && withNew[7] == 0);
        // Each process's sum stays within the longest suite of the others'.
        std::vector<double> load(3, 0);
        for (size_t i = 0; i < u.size(); i++)
            load[withNew[i]] += t.count(u[i]) ? t.at(u[i]) : GuiSplit::unknownTime(t);
        CHECK(*std::max_element(load.begin(), load.end()) - *std::min_element(load.begin(), load.end()) <=
              50);
    }

    GROUP("gui-split:table");
    {
        // The committed table names only suites that are (a stale name
        // would only be ignored, but says the table is out of date), and
        // every Mac suite but the ones run only when named.
        std::ifstream f("mac/tests/gui/suite-times.txt");
        DIR *dir = opendir("mac/tests/gui");
        if (!f || !dir) {
            if (dir) closedir(dir);
            std::printf("  (mac/tests/gui/suite-times.txt not found here; its check skipped)\n");
            return;
        }
        std::set<std::string> suites;
        while (dirent *e = readdir(dir)) {
            const std::string name = e->d_name;
            if (name.size() < 4 || name.compare(name.size() - 3, 3, ".mm") != 0) continue;
            std::ifstream sf("mac/tests/gui/" + name);
            std::stringstream ss;
            ss << sf.rdbuf();
            const std::string text = ss.str(), mark = "MC_GUI_SUITE(";
            for (size_t at = text.find(mark); at != std::string::npos; at = text.find(mark, at + 1)) {
                size_t b = at + mark.size(), c = b;
                while (c < text.size() && (std::islower((unsigned char)text[c]) ||
                                           std::isdigit((unsigned char)text[c]) || text[c] == '_'))
                    ++c;
                if (c > b && c < text.size() && text[c] == ')') suites.insert(text.substr(b, c - b));
            }
        }
        closedir(dir);
        std::stringstream ts;
        ts << f.rdbuf();
        std::vector<std::string> bad;
        const auto times = GuiSplit::parseTimes(ts.str(), &bad);
        for (const std::string &b : bad) std::printf("  suite-times.txt: not a name and seconds: %s\n", b.c_str());
        CHECK(bad.empty());
        for (const auto &[name, s] : times)
            if (!suites.count(name)) std::printf("  suite-times.txt names %s, which is no suite\n", name.c_str());
        for (const auto &[name, s] : times) CHECK(suites.count(name) == 1);
        int lacking = 0;
        for (const std::string &s : suites)
            if (s[0] != '_' && !times.count(s)) {
                std::printf("  suite-times.txt lacks %s (counted at the median until it is measured)\n",
                            s.c_str());
                lacking++;
            }
        CHECK(suites.size() >= 70);
        // A few new suites are fine (each goes where there is room); many
        // means the table is out of date: scripts/gui-suite-times.sh.
        CHECK(lacking <= 8);
    }
}
