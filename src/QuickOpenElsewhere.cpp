// QuickOpenElsewhere.cpp — Quick Open's files from elsewhere on the machine
// (see QuickOpenElsewhere.h).
#include "QuickOpenElsewhere.h"

#include "FolderPicker.h"   // abbreviate, normalize
#include "FolderSearch.h"   // isSkippedDirectory, isSkippedFile
#include "LspClient.h"      // Lsp::toUtf8, Lsp::toUtf16

#include <algorithm>
#include <set>

namespace QuickOpenElsewhere {

namespace {

bool startsWith(const std::string& s, const std::string& prefix) {
    return s.size() >= prefix.size() && s.compare(0, prefix.size(), prefix) == 0;
}

bool endsWith(const std::string& s, const std::string& suffix) {
    return s.size() > suffix.size() && s.compare(s.size() - suffix.size(), suffix.size(), suffix) == 0;
}

char16_t lower16(char16_t c) { return c >= u'A' && c <= u'Z' ? char16_t(c - u'A' + u'a') : c; }

std::u16string lowered(std::u16string s) {
    for (char16_t& c : s) c = lower16(c);
    return s;
}

std::u16string trimmed16(const std::u16string& s) {
    size_t b = 0, e = s.size();
    while (b < e && (s[b] == u' ' || s[b] == u'\t')) b++;
    while (e > b && (s[e - 1] == u' ' || s[e - 1] == u'\t')) e--;
    return s.substr(b, e - b);
}

// Characters in a UTF-8 string (lead bytes).
size_t characters(const std::string& s) {
    size_t n = 0;
    for (unsigned char c : s) n += (c & 0xC0) != 0x80;
    return n;
}

// A component that is a bundle: an application, a framework, a plug-in, a
// library of photos, an archive of a build.
bool isBundle(const std::string& name) {
    static const char* const kBundles[] = {".app",    ".framework", ".bundle",       ".plugin",
                                           ".appex",  ".xpc",       ".kext",         ".xcarchive",
                                           ".xcframework", ".dSYM", ".sdk",          ".photoslibrary"};
    for (const char* ext : kBundles)
        if (endsWith(name, ext)) return true;
    return false;
}

// A folder whose files nobody opens by name: caches, the Trash, the
// index's and the file system's own.
bool isNoiseFolder(const std::string& name) {
    static const std::set<std::string> kFolders = {
        "Caches", "Cache", ".cache", ".Trash", ".Trashes", ".Spotlight-V100", ".fseventsd",
        ".DocumentRevisions-V100", ".npm", ".cargo", ".rustup", ".gradle", ".m2", "site-packages"};
    return kFolders.count(name) > 0 || FolderSearch::isSkippedDirectory(name);
}

}  // namespace

std::vector<std::string> nameWords(const std::u16string& query) {
    std::string q = Lsp::toUtf8(query);
    const size_t slash = q.rfind('/');
    if (slash != std::string::npos) q = q.substr(slash + 1);
    std::vector<std::string> words;
    std::string word;
    size_t letters = 0;
    auto flush = [&] {
        if (!word.empty()) {
            letters += characters(word);
            words.push_back(word);
        }
        word.clear();
    };
    for (char c : q) {
        if (c == ' ' || c == '\t') { flush(); continue; }
        if (c == '*' || c == '?' || c == '"' || c == '\\' || (unsigned char)c < 0x20) continue;
        word.push_back(c);
    }
    flush();
    if (letters < kMinLetters) words.clear();
    return words;
}

bool isNoise(const std::string& path, const std::string& home) {
    if (path.empty() || path[0] != '/') return true;
    std::string h = home;
    while (h.size() > 1 && h.back() == '/') h.pop_back();
    if (h.size() > 1 && startsWith(path, h + "/Library/")) return true;
    static const char* const kPlaces[] = {"/System/", "/Library/", "/private/var/", "/usr/",
                                          "/bin/", "/sbin/", "/cores/"};
    for (const char* p : kPlaces)
        if (startsWith(path, p)) return true;
    size_t at = 1;
    while (at <= path.size()) {
        size_t end = path.find('/', at);
        const bool last = end == std::string::npos;
        if (last) end = path.size();
        const std::string name = path.substr(at, end - at);
        if (!name.empty()) {
            if (isBundle(name)) return true;
            if (last && FolderSearch::isSkippedFile(name)) return true;
            if (!last && isNoiseFolder(name)) return true;
        }
        if (last) break;
        at = end + 1;
    }
    return false;
}

bool isInside(const std::string& path, const std::string& folder) {
    if (folder.empty() || path.empty()) return false;
    const std::string p = FolderPicker::normalize(path), f = FolderPicker::normalize(folder);
    if (p == f) return true;
    return f == "/" ? p[0] == '/' : startsWith(p, f + "/");
}

std::vector<Candidate> candidates(const std::vector<Hit>& hits, const std::string& home,
                                  const std::vector<std::string>& listedFolders) {
    std::vector<std::string> folders;
    for (const std::string& f : listedFolders)
        if (!f.empty()) folders.push_back(FolderPicker::normalize(f));
    std::vector<Candidate> out;
    std::set<std::string> seen;
    for (size_t i = 0; i < hits.size(); i++) {
        const Hit& h = hits[i];
        if (isNoise(h.path, home)) continue;
        // The index's paths are normalized already; anything else is made so.
        const bool plain = h.path.find("//") == std::string::npos &&
                           h.path.find("/.") == std::string::npos;
        const std::string path = plain ? h.path : FolderPicker::normalize(h.path);
        bool listed = false;
        for (const std::string& f : folders)
            listed = listed || path == f || (f == "/" ? true : startsWith(path, f + "/"));
        if (listed || !seen.insert(path).second) continue;
        Candidate c;
        c.hit = i;
        c.label = Lsp::toUtf16(FolderPicker::abbreviate(path, home));
        const size_t slash = c.label.rfind(u'/');
        c.nameAt = slash == std::u16string::npos ? 0 : slash + 1;
        c.when = std::max(h.lastUsed, h.changed);
        out.push_back(std::move(c));
    }
    return out;
}

std::vector<Row> rows(const std::vector<Candidate>& cands, const std::u16string& query,
                      size_t limit) {
    using namespace CommandPalette;
    const std::u16string q = lowered(trimmed16(query));
    const bool pathQuery = q.find(u'/') != std::u16string::npos;
    std::u16string need;
    for (char16_t c : q)
        if (c != u' ') need.push_back(c);
    struct Ranked {
        size_t cand = 0;
        Match match;
        int group = 0;   // 0: the name matched (the label, for a query with '/'), 1: the label
    };
    std::vector<Ranked> out;
    for (size_t i = 0; i < cands.size(); i++) {
        const Candidate& c = cands[i];
        const std::u16string& label = c.label;
        Ranked r;
        r.cand = i;
        Match& m = r.match;
        m.index = c.hit;
        m.tier = Tier::Prefix;
        if (!q.empty()) {
            // The query's characters in order somewhere, before any alignment.
            size_t k = 0;
            for (size_t j = 0; j < label.size() && k < need.size(); j++)
                if (lower16(label[j]) == need[k]) k++;
            if (k < need.size()) continue;
            const std::u16string name = label.substr(c.nameAt);
            const std::u16string lname = lowered(name);
            std::vector<size_t> pos;
            int score = 0;
            if (!pathQuery && q.size() <= lname.size() && lname.compare(0, q.size(), q) == 0) {
                m.score = 1000 - int(name.size());
                for (size_t n = 0; n < q.size(); n++)
                    if (q[n] != u' ') m.positions.push_back(c.nameAt + n);
            } else if (!pathQuery && match(q, name, &score, &pos)) {
                m.tier = tierOf(name, pos);
                m.score = score;
                for (size_t p : pos) m.positions.push_back(c.nameAt + p);
            } else if (match(q, label, &score, &pos)) {
                r.group = pathQuery ? 0 : 1;
                m.tier = tierOf(label, pos);
                m.score = score;
                m.positions = pos;
            } else {
                continue;
            }
        }
        out.push_back(std::move(r));
    }
    std::stable_sort(out.begin(), out.end(), [&cands](const Ranked& a, const Ranked& b) {
        if (a.group != b.group) return a.group < b.group;
        if (a.match.tier != b.match.tier) return a.match.tier < b.match.tier;
        const Candidate &ca = cands[a.cand], &cb = cands[b.cand];
        if (ca.when != cb.when) return ca.when > cb.when;
        if (a.match.score != b.match.score) return a.match.score > b.match.score;
        if (ca.label.size() != cb.label.size()) return ca.label.size() < cb.label.size();
        return ca.label < cb.label;
    });
    std::vector<Row> result;
    for (size_t i = 0; i < out.size() && i < limit; i++) {
        Row row;
        const Candidate& c = cands[out[i].cand];
        row.hit = c.hit;
        row.label = c.label;
        row.nameAt = c.nameAt;
        row.match = std::move(out[i].match);
        result.push_back(std::move(row));
    }
    return result;
}

std::vector<Row> rows(const std::vector<Hit>& hits, const std::u16string& query,
                      const std::string& home, const std::vector<std::string>& listedFolders,
                      size_t limit) {
    return rows(candidates(hits, home, listedFolders), query, limit);
}

}  // namespace QuickOpenElsewhere
