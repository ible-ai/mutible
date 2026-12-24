// quick_open_elsewhere_tests.inc — the `elsewhere:*` and `projectroot:*`
// groups of run_tests.cpp (QuickOpenElsewhere.h: Quick Open's files from
// elsewhere on the machine; ProjectRoot.h: the folder a file belongs to),
// kept in their own file and included there.

namespace {

// A disk of the paths given: folders end in '/', anything else is a file.
ProjectRoot::Probe prProbe(std::set<std::string> entries, std::vector<std::string> *asked = nullptr) {
    return [entries, asked](const std::string &path) {
        if (asked) asked->push_back(path);
        if (entries.count(path + "/")) return ProjectRoot::Entry::Directory;
        if (entries.count(path)) return ProjectRoot::Entry::File;
        return ProjectRoot::Entry::None;
    };
}

std::vector<std::string> eoLabels(const std::vector<QuickOpenElsewhere::Row> &rows) {
    std::vector<std::string> out;
    for (const auto &r : rows) out.push_back(toU8(r.label, nullptr));
    return out;
}

QuickOpenElsewhere::Hit eoHit(const std::string &path, double used = 0, double changed = 0) {
    QuickOpenElsewhere::Hit h;
    h.path = path;
    h.lastUsed = used;
    h.changed = changed;
    return h;
}

}  // namespace

static void testQuickOpenElsewhere() {
    using namespace QuickOpenElsewhere;
    const std::string home = "/Users/me";

    GROUP("projectroot:git-root");
    {
        using ProjectRoot::gitRootAbove;
        using ProjectRoot::folderFor;
        // An ordinary clone: .git a folder at the root.
        auto clone = prProbe({"/Users/me/Code/app/.git/"});
        CHECK(gitRootAbove("/Users/me/Code/app/src/deep", clone) == "/Users/me/Code/app");
        CHECK(gitRootAbove("/Users/me/Code/app", clone) == "/Users/me/Code/app");
        CHECK(gitRootAbove("/Users/me/Code/app/", clone) == "/Users/me/Code/app");
        CHECK(gitRootAbove("/Users/me/Code", clone).empty());
        CHECK(folderFor("/Users/me/Code/app/src/main.c", home, clone) == "/Users/me/Code/app");
        // A linked worktree (or a submodule): .git is a file, and the
        // nearest one wins over the repository it belongs to.
        auto worktree = prProbe({"/Users/me/Code/app/.git/", "/Users/me/Code/app/wt/.git"});
        CHECK(gitRootAbove("/Users/me/Code/app/wt/src", worktree) == "/Users/me/Code/app/wt");
        CHECK(folderFor("/Users/me/Code/app/wt/a.txt", home, worktree) == "/Users/me/Code/app/wt");
        CHECK(folderFor("/Users/me/Code/app/b.txt", home, worktree) == "/Users/me/Code/app");
        // No repository: the file's own folder. The walk asks every folder
        // up to and including "/", and nothing above it.
        std::vector<std::string> asked;
        auto none = prProbe({}, &asked);
        CHECK(folderFor("/Users/me/notes/todo.md", home, none) == "/Users/me/notes");
        CHECK(asked.size() == 4 && asked.back() == "/.git");
        if (!asked.empty() && asked.front() != "/Users/me/notes/.git")
            std::printf("  first asked: %s\n", asked.front().c_str());
        CHECK(!asked.empty() && asked.front() == "/Users/me/notes/.git");
        CHECK(folderFor("/todo.md", home, none) == "/");
        // A repository at home or at "/" is not taken: every loose file
        // would open a window on all of it.
        auto dotfiles = prProbe({"/Users/me/.git/"});
        CHECK(gitRootAbove("/Users/me/Downloads", dotfiles) == "/Users/me");
        CHECK(folderFor("/Users/me/Downloads/x.txt", home, dotfiles) == "/Users/me/Downloads");
        CHECK(folderFor("/Users/me/Downloads/x.txt", home + "/", dotfiles) == "/Users/me/Downloads");
        CHECK(folderFor("/Users/me/Downloads/x.txt", "", dotfiles) == "/Users/me");
        auto atRoot = prProbe({"/.git/"});
        CHECK(folderFor("/opt/x/y.txt", home, atRoot) == "/opt/x");
        // A repository below home's still wins over home's own.
        auto both = prProbe({"/Users/me/.git/", "/Users/me/Code/app/.git/"});
        CHECK(folderFor("/Users/me/Code/app/x.txt", home, both) == "/Users/me/Code/app");
        // Nothing to walk.
        CHECK(gitRootAbove("relative/dir", clone).empty());
        CHECK(gitRootAbove("", clone).empty());
        CHECK(gitRootAbove("/Users/me/Code/app", nullptr).empty());
        CHECK(ProjectRoot::parentFolder("/a/b.txt") == "/a");
        CHECK(ProjectRoot::parentFolder("/a") == "/");
        CHECK(ProjectRoot::parentFolder("/a/b/") == "/a");
        CHECK(ProjectRoot::parentFolder("x").empty());
    }

    GROUP("projectroot:disk");
    {
        // The real probe, on a scratch folder: a repository with a folder
        // .git, a worktree with a file .git, and a loose folder.
        char tmpl[] = "/tmp/mc-projectroot-XXXXXX";
        const char *made = mkdtemp(tmpl);
        CHECK(made != nullptr);
        if (made) {
            const std::string d = made;
            mkdir((d + "/repo").c_str(), 0755);
            mkdir((d + "/repo/.git").c_str(), 0755);
            mkdir((d + "/repo/src").c_str(), 0755);
            mkdir((d + "/wt").c_str(), 0755);
            std::ofstream(d + "/wt/.git") << "gitdir: " << d << "/repo/.git/worktrees/wt\n";
            mkdir((d + "/loose").c_str(), 0755);
            const ProjectRoot::Probe disk = ProjectRoot::diskProbe();
            CHECK(disk(d + "/repo/.git") == ProjectRoot::Entry::Directory);
            CHECK(disk(d + "/wt/.git") == ProjectRoot::Entry::File);
            CHECK(disk(d + "/loose/.git") == ProjectRoot::Entry::None);
            CHECK(ProjectRoot::folderFor(d + "/repo/src/a.c", "/nonexistent-home", disk) == d + "/repo");
            CHECK(ProjectRoot::folderFor(d + "/wt/b.c", "/nonexistent-home", disk) == d + "/wt");
            // /tmp is no repository on any machine this runs on.
            CHECK(ProjectRoot::folderFor(d + "/loose/c.txt", "/nonexistent-home", disk) == d + "/loose");
            std::remove((d + "/wt/.git").c_str());
            for (const char *sub : {"/repo/.git", "/repo/src", "/repo", "/wt", "/loose", ""})
                rmdir((d + sub).c_str());
        }
    }

    GROUP("elsewhere:words");
    {
        auto words = [](const char *q) { return nameWords(toU16(q)); };
        CHECK(words("").empty());
        CHECK(words("a").empty());                     // one letter: no search
        CHECK(words(" a ").empty());
        CHECK(words("ab") == std::vector<std::string>{"ab"});
        CHECK((words("main  test") == std::vector<std::string>{"main", "test"}));
        CHECK(words("src/main.c") == std::vector<std::string>{"main.c"});   // the name's part
        CHECK(words("src/").empty());
        CHECK(words("src/m").empty());
        CHECK(words("a*b?\"c\\") == std::vector<std::string>{"abc"});   // no wildcards or quotes
        CHECK(words("**").empty());
        CHECK(words("a b") == (std::vector<std::string>{"a", "b"}));    // two letters in all
        CHECK(words("é") .empty());                                     // one character, two bytes
        CHECK(words("éè") == std::vector<std::string>{"éè"});
    }

    GROUP("elsewhere:noise");
    {
        CHECK(!isNoise("/Users/me/Code/app/main.c", home));
        CHECK(!isNoise("/Users/me/notes.md", home));
        CHECK(!isNoise("/Users/me/.zshrc", home));                  // a dotfile is a file
        CHECK(!isNoise("/Users/me/.config/fish/config.fish", home));
        CHECK(!isNoise("/Applications/notes.txt", home));
        CHECK(!isNoise("/Volumes/Disk/Projects/a.py", home));
        CHECK(!isNoise("/Users/me/Code/app/Library/x.swift", home));  // only home's Library
        CHECK(isNoise("relative/path.c", home));
        CHECK(isNoise("", home));
        CHECK(isNoise("/Users/me/Library/Preferences/x.plist", home));
        CHECK(isNoise("/Users/me/Library/Application Support/Code/User/settings.json", home));
        CHECK(isNoise("/System/Library/CoreServices/x.plist", home));
        CHECK(isNoise("/Library/Caches/com.apple.x/y.db", home));
        CHECK(isNoise("/Library/Developer/CommandLineTools/SDKs/x/module.modulemap", home));
        CHECK(isNoise("/private/var/folders/xy/T/tmp.txt", home));
        CHECK(isNoise("/usr/local/include/zlib.h", home));
        CHECK(isNoise("/Library/Ruby/Gems/2.6.0/gems/rake/lib/makefile.rb", home));
        CHECK(!isNoise("/private/etc/hosts", home));   // a system file people do edit
        // Folders Quick Open skips, caches, the Trash.
        CHECK(isNoise("/Users/me/Code/app/node_modules/left-pad/index.js", home));
        CHECK(isNoise("/Users/me/Code/app/.git/HEAD", home));
        CHECK(isNoise("/Users/me/Code/app/build/obj/main.o", home));
        CHECK(isNoise("/Users/me/Code/app/dist/app.js", home));
        CHECK(isNoise("/Users/me/Code/x/DerivedData/y.swift", home));
        CHECK(isNoise("/Users/me/Code/app/.venv/lib/x.py", home));
        CHECK(isNoise("/Users/me/Code/app/__pycache__/x.pyc", home));
        CHECK(isNoise("/Users/me/.cache/pip/x.whl", home));
        CHECK(isNoise("/Users/me/.Trash/old.txt", home));
        CHECK(isNoise("/Volumes/Disk/.Trashes/501/old.txt", home));
        CHECK(isNoise("/Users/me/Code/app/Caches/x.txt", home));
        // A file named like a skipped folder is still a file.
        CHECK(!isNoise("/Users/me/Code/app/build", home));
        CHECK(!isNoise("/Users/me/Code/app/scripts/node_modules", home));
        // Bundles and their insides.
        CHECK(isNoise("/Applications/Safari.app/Contents/Info.plist", home));
        CHECK(isNoise("/Applications/Safari.app", home));
        CHECK(isNoise("/Library/Frameworks/Python.framework/Versions/3.13/README", home));
        CHECK(isNoise("/Users/me/Pictures/Photos Library.photoslibrary/database/x.db", home));
        CHECK(isNoise("/Users/me/Code/app/x.xcarchive/Info.plist", home));
        CHECK(!isNoise("/Users/me/Code/app/apps/main.c", home));   // ".app" must end the name
        CHECK(isNoise("/Users/me/Code/app/.DS_Store", home));
        // A home given with a trailing '/', or none.
        CHECK(isNoise("/Users/me/Library/x.txt", home + "/"));
        CHECK(!isNoise("/Users/me/Library/x.txt", ""));
    }

    GROUP("elsewhere:inside");
    {
        CHECK(isInside("/Users/me/Code/app/a.c", "/Users/me/Code/app"));
        CHECK(isInside("/Users/me/Code/app/a.c", "/Users/me/Code/app/"));
        CHECK(isInside("/Users/me/Code/app", "/Users/me/Code/app"));
        CHECK(!isInside("/Users/me/Code/application/a.c", "/Users/me/Code/app"));
        CHECK(!isInside("/Users/me/Code/a.c", "/Users/me/Code/app"));
        CHECK(isInside("/anything/at/all", "/"));
        CHECK(!isInside("/a/b", ""));
        CHECK(isInside("/Users/me/Code/app/./src/../a.c", "/Users/me/Code/app"));
    }

    GROUP("elsewhere:rows");
    {
        std::vector<Hit> hits = {
            eoHit("/Users/me/Code/other/src/parser.c", 0, 100),
            eoHit("/Users/me/Code/app/src/parser.c", 0, 900),          // in the window's folder
            eoHit("/Users/me/Library/Caches/parser.c", 0, 999),        // noise
            eoHit("/Users/me/Notes/parser-notes.md", 500, 10),
            eoHit("/Users/me/Code/other/node_modules/parser/index.js", 0, 999),
            eoHit("/Users/me/Code/other/src/parser.c", 0, 100),        // twice
            eoHit("/Volumes/Disk/old/myparser.h", 0, 2000),
            eoHit("/Users/me/Code/third/parsers/readme.txt", 0, 3000),   // only its folder matches
        };
        const std::vector<std::string> listed = {"/Users/me/Code/app", "/private/x/app"};
        std::vector<Row> r = rows(hits, u"parser", home, listed);
        std::vector<std::string> l = eoLabels(r);
        if (l.size() != 4)
            for (const std::string &s : l) std::printf("    %s\n", s.c_str());
        // Names that start with the query first, the newer of them first
        // (parser-notes was used at 500, parser.c changed at 100); then a
        // name holding it further in; then the one matched only by its folder.
        CHECK((l == std::vector<std::string>{"~/Notes/parser-notes.md", "~/Code/other/src/parser.c",
                                             "/Volumes/Disk/old/myparser.h",
                                             "~/Code/third/parsers/readme.txt"}));
        // Indexes into the hits; positions in the label, on the name.
        CHECK(r.size() == 4 && r[1].hit == 0 && r[1].match.index == 0);
        if (r.size() == 4) {
            CHECK(r[1].nameAt == std::string("~/Code/other/src/").size());
            CHECK(r[1].match.positions.size() == 6 && r[1].match.positions.front() == r[1].nameAt);
            CHECK(r[1].match.tier == CommandPalette::Tier::Prefix);
        }
        // The cap.
        CHECK(rows(hits, u"parser", home, listed, 2).size() == 2);
        // A query with '/' matches the label.
        l = eoLabels(rows(hits, u"other/src", home, listed));
        CHECK(!l.empty() && l.front() == "~/Code/other/src/parser.c");
        // Typed further than the index was asked: what no longer matches goes.
        l = eoLabels(rows(hits, u"parsern", home, listed));
        CHECK((l == std::vector<std::string>{"~/Notes/parser-notes.md"}));
        // The candidates: noise, the listed folder and the second copy gone,
        // a path the index would never give made plain.
        std::vector<Candidate> cs = candidates(hits, home, listed);
        CHECK(cs.size() == 4 && cs[0].hit == 0 && cs[0].when == 100 && cs[1].when == 500);
        std::vector<Hit> odd = {eoHit("/Users/me/Code/app/./x/../y.c"), eoHit("/Users/me//z/w.c")};
        cs = candidates(odd, home, listed);
        CHECK(cs.size() == 1 && cs.size() == 1 && toU8(cs[0].label, nullptr) == "~/z/w.c");
        CHECK(candidates(hits, home, {"/"}).empty());
        // Case is ignored; a query of spaces matches everything kept.
        CHECK(rows(hits, u"PARSER", home, listed).size() == 4);
        CHECK(rows(hits, u"  ", home, listed).size() == 4);
        // Same tier and time: the shorter label first.
        std::vector<Hit> tie = {eoHit("/Users/me/a/long/name/x/test.txt"), eoHit("/Users/me/b/test.txt")};
        l = eoLabels(rows(tie, u"test", home, {}));
        CHECK((l == std::vector<std::string>{"~/b/test.txt", "~/a/long/name/x/test.txt"}));
        // Many hits rank quickly (the palette ranks them for each key typed).
        std::vector<Hit> many;
        for (int i = 0; i < (int)kMaxHits; i++)
            many.push_back(eoHit("/Users/me/Projects/p" + std::to_string(i % 97) + "/src/module_" +
                                     std::to_string(i) + "_handler.cpp",
                                 0, i));
        // The candidates once, when the index answers (off the main thread);
        // the rows per key. Unoptimized on an M3's efficiency cores: 240 ms,
        // 240 ms and 30 ms (35, 37 and 4 on the others); quadratic work
        // would take minutes.
        double t0 = cpuMs();
        const std::vector<Candidate> cands = candidates(many, home, listed);
        CHECK_TIME(cpuMs() - t0, 600);
        CHECK(cands.size() == kMaxHits);
        t0 = cpuMs();
        std::vector<Row> big = rows(cands, u"mod hand");
        CHECK_TIME(cpuMs() - t0, 600);
        t0 = cpuMs();
        CHECK(rows(cands, u"zzz").empty());   // most keys rule most files out at once
        CHECK_TIME(cpuMs() - t0, 100);
        CHECK(big.size() == kMaxRows);
        CHECK(!big.empty() && toU8(big.front().label, nullptr).find("module_4999_") != std::string::npos);
    }
}
