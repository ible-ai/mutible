// editor_links_tests.inc — the `editor-links:` groups of run_tests.cpp:
// TermLinks::urlAt, the web address under a byte of a line of the editor's
// text, which Ctrl+click (⌘-click on the Mac) opens in the browser pane;
// and the square brackets and emphasis that end a URL, for the terminal's
// links as much as the editor's.

namespace {

// The URL urlAt finds under the byte `at` bytes into `needle`'s first
// place in `line`, "" when none ("<no needle>" when the line lacks it).
std::string urlUnder(const std::string& line, const std::string& needle, size_t at) {
    const size_t p = line.find(needle);
    if (p == std::string::npos) return "<no needle>";
    TermLinks::Link l;
    return TermLinks::urlAt(line, p + at, l) ? l.target : std::string();
}

// The same through the UTF-16 overload: the text the span covers, and in
// *units the most it read in one lookup.
std::string urlUnder16(const std::u16string& text, size_t offset, size_t* units = nullptr) {
    TermLinks::Link l;
    size_t read = 0;
    const bool found = TermLinks::urlAt(
        text.size(),
        [&](size_t start, size_t n, char16_t* out) {
            read += n;
            if (start + n <= text.size()) std::copy_n(text.data() + start, n, out);
        },
        offset, l);
    if (units) *units = std::max(*units, read);
    if (!found) return "";
    // What the port underlines is what it opens.
    const std::string span = Model::utf8FromUtf16(text.substr(l.start, l.length));
    return span == l.target ? span : "<span " + span + " for " + l.target + ">";
}

}  // namespace

void testEditorLinks() {
    using TermLinks::Link;

    GROUP("editor-links:url-at");
    {
        const std::string s = "notes: https://example.com/a?b=1 then more";
        const size_t p = s.find("https");
        Link l;
        l.target = "untouched";
        CHECK(!TermLinks::urlAt(s, 2, l) && l.target == "untouched");   // "notes:"
        CHECK(!TermLinks::urlAt(s, p - 1, l));                            // the space before
        CHECK(TermLinks::urlAt(s, p, l));                                 // its first byte
        CHECK(l.kind == Link::Url && l.target == "https://example.com/a?b=1");
        CHECK(l.start == p && l.length == l.target.size());
        CHECK(s.substr(l.start, l.length) == l.target);
        const size_t last = p + l.target.size() - 1;
        Link m;
        CHECK(TermLinks::urlAt(s, last, m) && m.target == l.target);      // its last byte
        CHECK(!TermLinks::urlAt(s, last + 1, m));                         // the space after
        CHECK(!TermLinks::urlAt(s, s.size(), m));                         // past the end
        CHECK(!TermLinks::urlAt("", 0, m));
    }
    // At the end of a line, with nothing after it.
    CHECK(urlUnder("see https://x.io/end", "end", 2) == "https://x.io/end");
    CHECK(urlUnder("https://x.io", "https", 0) == "https://x.io");
    // http, https and file are URLs, as in the terminal; a bare scheme is not.
    CHECK(urlUnder("go http://localhost:8080/", "local", 0) == "http://localhost:8080/");
    CHECK(urlUnder("file:///tmp/a.txt", "tmp", 0) == "file:///tmp/a.txt");
    CHECK(urlUnder("just https:// here", "https", 3).empty());
    CHECK(urlUnder("xhttps://x.io", "https", 2).empty());   // inside a word

    GROUP("editor-links:not-files");
    // File references are the terminal's; in the editor a path is a word.
    CHECK(urlUnder("src/main.cpp:42:7: error", "main", 0).empty());
    CHECK(urlUnder("see ./docs/README.md.", "README", 0).empty());
    CHECK(urlUnder("  File \"/tmp/x/run.py\", line 17", "run", 0).empty());
    // A path just before a URL on the line does not take it.
    CHECK(urlUnder("a.cpp:1 https://x.io/p", "x.io", 0) == "https://x.io/p");

    GROUP("editor-links:markdown");
    {
        const std::string s = "[text](https://x.y/a_(b)) after";
        CHECK(urlUnder(s, "text", 1).empty());
        CHECK(urlUnder(s, "https", 0) == "https://x.y/a_(b)");
        CHECK(urlUnder(s, "(b)", 1) == "https://x.y/a_(b)");
        CHECK(urlUnder(s, ")) after", 0) == "https://x.y/a_(b)");   // the URL's own ')'
        CHECK(urlUnder(s, ")) after", 1).empty());                   // Markdown's
    }
    {
        const std::string s = "an autolink <https://x.y/p> here";
        CHECK(urlUnder(s, "https", 0) == "https://x.y/p");
        CHECK(urlUnder(s, "<https", 0).empty());
        CHECK(urlUnder(s, "> here", 0).empty());
    }
    {
        // The text of a link a URL too: two links, not one through "](".
        const std::string s = "[https://a.b/c](https://a.b/d)";
        CHECK(urlUnder(s, "https://a.b/c", 3) == "https://a.b/c");
        CHECK(urlUnder(s, "https://a.b/d", 3) == "https://a.b/d");
        CHECK(urlUnder(s, "](", 0).empty());
        auto v = TermLinks::find(s);
        CHECK(v.size() == 2);
    }
    CHECK(urlUnder("![a picture](https://x.y/p.png \"its title\")", "p.png", 0) == "https://x.y/p.png");
    CHECK(urlUnder("**https://x.y/bold** and", "bold", 0) == "https://x.y/bold");
    CHECK(urlUnder("`https://x.y/code`", "code", 0) == "https://x.y/code");
    CHECK(urlUnder("- [ ] read https://x.y/todo", "todo", 0) == "https://x.y/todo");

    GROUP("editor-links:brackets");
    // An IPv6 host keeps its brackets, the closing one at the end too.
    CHECK(urlUnder("open http://[::1]:8080/x now", "8080", 0) == "http://[::1]:8080/x");
    CHECK(urlUnder("open http://[::1]", "::1", 0) == "http://[::1]");
    // An unmatched one is the text's.
    CHECK(urlUnder("[see https://x.y/a]", "x.y", 0) == "https://x.y/a");
    CHECK(urlUnder("https://x.y/a]b", "x.y", 0) == "https://x.y/a");

    GROUP("editor-links:punctuation");
    CHECK(urlUnder("Go to https://x.y/a.", "x.y", 0) == "https://x.y/a");
    CHECK(urlUnder("https://x.y/a, and", "x.y", 0) == "https://x.y/a");
    CHECK(urlUnder("(https://x.y/a)", "x.y", 0) == "https://x.y/a");
    CHECK(urlUnder("(see https://x.y/a).", "x.y", 0) == "https://x.y/a");
    CHECK(urlUnder("'https://x.y/a';", "x.y", 0) == "https://x.y/a");
    CHECK(urlUnder("url = \"https://x.y/a\"", "x.y", 0) == "https://x.y/a");
    CHECK(urlUnder("ends https://x.y/a?!", "x.y", 0) == "https://x.y/a");
    // The trailing punctuation itself opens nothing.
    CHECK(urlUnder("Go to https://x.y/a.", "a.", 1).empty());
    // A dot inside it is its own.
    CHECK(urlUnder("https://x.y/v1.2/f.txt.", "f.txt", 0) == "https://x.y/v1.2/f.txt");

    GROUP("editor-links:two-on-a-line");
    {
        const std::string s = "https://a.io/1 and https://b.io/2, both";
        CHECK(urlUnder(s, "a.io", 0) == "https://a.io/1");
        CHECK(urlUnder(s, "b.io", 0) == "https://b.io/2");
        CHECK(urlUnder(s, " and ", 1).empty());
        // Two joined by a comma with no space are one run, and urlAt answers
        // as find() does for it.
        const std::string t = "https://a.io/1,https://b.io/2";
        CHECK(urlUnder(t, "a.io", 0) == TermLinks::find(t)[0].target);
    }

    GROUP("editor-links:utf8");
    {
        // Bytes before the URL that are more than one each: the offset and
        // the span are bytes, as the ports convert them.
        const std::string s = "café — voir https://exemple.fr/été?q=1 ici";
        const size_t p = s.find("https");
        CHECK(p == 15);   // "café" is 5 bytes, "—" 3
        Link l;
        CHECK(TermLinks::urlAt(s, p, l) && l.start == p);
        CHECK(l.target == "https://exemple.fr/été?q=1");
        CHECK(l.length == std::string("https://exemple.fr/été?q=1").size());
        // Inside the URL's own two-byte é, on either byte.
        const size_t e = s.find("été");
        Link m;
        CHECK(TermLinks::urlAt(s, e + 1, m) && m.target == l.target);
        CHECK(!TermLinks::urlAt(s, s.find("café") + 4, m));   // é's second byte, no URL
        // A CJK line.
        const std::string cjk = "参见 https://例子.测试/路径 吧";
        CHECK(urlUnder(cjk, "https", 0) == "https://例子.测试/路径");
    }

    GROUP("editor-links:reach");
    {
        using TermLinks::kUrlReach;
        // A long URL within reach is found from its first byte and its last.
        const std::string longUrl = "https://x.y/" + std::string(kUrlReach - 100, 'a');
        Link l;
        CHECK(TermLinks::urlAt(longUrl, 0, l) && l.target == longUrl);
        CHECK(TermLinks::urlAt(longUrl, longUrl.size() - 1, l) && l.target == longUrl);
        // A run longer than the reach either side holds no URL.
        const std::string tooLong = "https://x.y/" + std::string(kUrlReach + 10, 'a');
        CHECK(!TermLinks::urlAt(tooLong, 0, l));
        CHECK(!TermLinks::urlAt(tooLong, tooLong.size() - 1, l));
        // A piece of a line that holds more than the reach before the
        // offset answers as the whole line does (here: no URL, since a word
        // runs into it), never as if the piece began the line.
        const std::string line = std::string(3 * kUrlReach, 'w') + "https://x.y/p";
        const size_t at = line.find("https");
        CHECK(!TermLinks::urlAt(line, at, l));
        const std::string piece = line.substr(at - kUrlReach - 1);
        CHECK(!TermLinks::urlAt(piece, kUrlReach + 1, l));
        // Spaces bound the run, however long the line.
        const std::string spaced = std::string(3 * kUrlReach, 'w') + " https://x.y/p " +
                                   std::string(3 * kUrlReach, 'w');
        CHECK(urlUnder(spaced, "x.y", 0) == "https://x.y/p");
        CHECK(urlUnder(spaced.substr(spaced.find("https") - kUrlReach - 1), "x.y", 0) ==
              "https://x.y/p");
    }

    GROUP("editor-links:bounded");
    {
        // A minified line of 4 MB: each lookup reads the run around the
        // offset, at most the reach either side, never the line. 100
        // lookups read under 1 MB (16 to 24 ms unoptimized on the
        // ThinkPad); the whole line each time would be 400 MB, seconds.
        std::string big;
        big.reserve(4u << 20);
        while (big.size() < (4u << 20)) big += "a=1;if(a){b(\"https://x.y/q?a=1\")}else{c()}";
        std::string run(4u << 20, 'z');   // no space at all
        Link l;
        int found = 0;
        const double t0 = cpuMs();
        for (int i = 1; i <= 50; i++) {
            if (TermLinks::urlAt(big, (size_t)i * (big.size() / 51), l)) found++;
            TermLinks::urlAt(run, (size_t)i * (run.size() / 51), l);
        }
        const double ms = cpuMs() - t0;
        std::printf("  editor-links:bounded: 100 lookups in 4 MB lines, %.1f ms CPU\n", ms);
        // The minified line is one run longer than the reach: no URL.
        CHECK(found == 0);
        CHECK_TIME(ms, 500);
    }

    GROUP("editor-links:utf16");
    {
        // Two lines; the second has an emoji (two units, four bytes), accents
        // composed (one unit, two bytes) and combining, and CJK before its
        // URL, and a full stop after it.
        const std::u16string s =
            u"first https://a.io/1\n\U0001F680 caf\u00E9 e\u0301t\u00E9 \u53C2 https://x.y/p?q=1. fin";
        const size_t p = s.find(u"https://x.y");
        const std::string url = "https://x.y/p?q=1";
        CHECK(urlUnder16(s, p) == url);
        CHECK(urlUnder16(s, p + url.size() - 1) == url);
        CHECK(urlUnder16(s, p + url.size()).empty());   // the full stop
        CHECK(urlUnder16(s, p - 1).empty());            // the space
        TermLinks::Link l;
        const auto read = [&](size_t start, size_t n, char16_t* out) {
            std::copy_n(s.data() + start, n, out);
        };
        CHECK(TermLinks::urlAt(s.size(), read, p + 4, l));
        CHECK(l.kind == Link::Url && l.start == p && l.length == url.size());
        // The line before ends at its newline.
        CHECK(urlUnder16(s, 6) == "https://a.io/1");
        CHECK(urlUnder16(s, s.find(u'\n')).empty());
        CHECK(urlUnder16(s, s.size()).empty());
        CHECK(urlUnder16(u"", 0).empty());
    }
    {
        // Characters of more than one unit or byte inside the URL: the span
        // covers them whole, from either half of a pair.
        const std::u16string s = u"voir https://x.y/\u00E9t\u00E9/\U0001F600/fin ici";
        const std::string url = Model::utf8FromUtf16(u"https://x.y/\u00E9t\u00E9/\U0001F600/fin");
        const size_t e = s.find(u"\U0001F600");
        CHECK(urlUnder16(s, e) == url);
        CHECK(urlUnder16(s, e + 1) == url);
        CHECK(urlUnder16(s, s.find(u"/fin") + 3) == url);
        // One that ends in a pair.
        CHECK(urlUnder16(u"https://x.y/\U0001F600 a", 13) ==
              Model::utf8FromUtf16(u"https://x.y/\U0001F600"));
        // Half a pair (a text view may hold one) neither breaks the count
        // nor hides a URL after it.
        std::u16string lone = u"? https://x.y/z";
        lone[0] = (char16_t)0xD83D;
        CHECK(urlUnder16(lone, 5) == "https://x.y/z");
    }
    // Every place a line ends.
    for (const char16_t* eol : {u"\n", u"\r", u"\r\n", u"\u2028", u"\u2029"}) {
        const std::u16string s = std::u16string(u"https://a.io/1") + eol + u"https://b.io/2";
        CHECK(urlUnder16(s, 10) == "https://a.io/1");
        CHECK(urlUnder16(s, s.size() - 1) == "https://b.io/2");
    }

    GROUP("editor-links:utf16-window");
    {
        using TermLinks::kUrlReach;
        const size_t window = 2 * (kUrlReach + 1) + 1;
        // A line of four million characters: one window is read, and a URL
        // far into it is found at its place in the whole text, after
        // characters of two units too.
        std::u16string line;
        while (line.size() < 2000000) line += u"\U0001F680 mot ";
        const size_t p = line.size();
        line += u"https://x.y/far";
        const size_t end = line.size();
        while (line.size() < 4000000) line += u" caf\u00E9";
        size_t units = 0;
        CHECK(urlUnder16(line, p, &units) == "https://x.y/far");
        CHECK(urlUnder16(line, end - 1, &units) == "https://x.y/far");
        CHECK(urlUnder16(line, 10, &units).empty());
        CHECK(urlUnder16(line, line.size() - 1, &units).empty());
        CHECK(units <= window);
        // With no blank in it (a minified file) no URL is found in reach of
        // none, as in the byte overload, and no more is read.
        std::u16string run(4000000, u'z');
        run.replace(2000000, 13, u"\"https://x.y/");
        CHECK(urlUnder16(run, 2000004, &units).empty());
        CHECK(units <= window);
        // A window that starts inside a pair.
        std::u16string pairs;
        while (pairs.size() < 2 * kUrlReach) pairs += u"\U0001F680";
        pairs += u" https://x.y/p";
        CHECK(urlUnder16(pairs, pairs.size() - 1) == "https://x.y/p");
        CHECK(urlUnder16(pairs, pairs.size() - 2) == "https://x.y/p");
        // The reach is the byte overload's, whichever side is long.
        const std::u16string at = u"https://x.y/" + std::u16string(kUrlReach - 100, u'a');
        CHECK(urlUnder16(at, 0) == Model::utf8FromUtf16(at));
        CHECK(urlUnder16(at, at.size() - 1) == Model::utf8FromUtf16(at));
        const std::u16string past = u"https://x.y/" + std::u16string(kUrlReach + 10, u'a');
        CHECK(urlUnder16(past, 0).empty());
        CHECK(urlUnder16(past, past.size() - 1).empty());
        const double t0 = cpuMs();
        for (int i = 1; i <= 50; i++) {
            urlUnder16(line, (size_t)i * (line.size() / 51));
            urlUnder16(run, (size_t)i * (run.size() / 51));
        }
        const double ms = cpuMs() - t0;
        std::printf("  editor-links:utf16-window: 100 lookups in lines of 4,000,000 units, %.1f ms CPU\n", ms);
        CHECK_TIME(ms, 500);
    }
}
