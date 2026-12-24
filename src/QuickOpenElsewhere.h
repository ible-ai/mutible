// QuickOpenElsewhere.h — Quick Open's second section: files found by name
// elsewhere on the machine (on the Mac, by Spotlight, macOS's own index),
// listed under the window's folder's own matches.
//
// The palette asks the machine's index for files whose names hold every
// word of nameWords(query), a moment after typing stops, and ranks what
// comes back with rows(): the index's answers less the noise (isNoise: the
// Library, caches, node_modules, .git's insides, build output, the insides
// of app bundles, the Trash), less anything inside the window's folder
// (which the first section lists), each once, ranked by how well the name
// matches (CommandPalette::rankFiles's tiers), then by when the file was
// last used or changed, newest first. Each row's label is the path with
// home spelled "~". Opening one picks a window by ProjectRoot.h.
//
// Pure C++17, no I/O: the search itself is the GUI's (mac/src/SpotlightFiles).
#pragma once
#include "CommandPalette.h"

#include <cstddef>
#include <string>
#include <vector>

namespace QuickOpenElsewhere {

// Letters a query needs before the machine is searched.
constexpr size_t kMinLetters = 2;
// Rows the section lists at most.
constexpr size_t kMaxRows = 50;
// Answers one search reads at most, before noise is dropped (a two-letter
// name matches tens of thousands of files).
constexpr size_t kMaxHits = 5000;

// The words a file's name must hold, each anywhere in it, case ignored, for
// the palette's query (its Files mode, the text as typed): the part after
// the last '/', split at spaces, with the index's wildcard and quoting
// characters (* ? " \) dropped. Empty, so no search, when fewer than
// kMinLetters characters are left in all.
std::vector<std::string> nameWords(const std::u16string& query);

// Is path one nobody opens from Quick Open: not absolute; under
// home/Library, /Library (the system's support files: Ruby's gems, SDKs,
// caches), /System, /private/var, /usr, /bin, /sbin or /cores; inside a folder Quick Open skips in a folder
// (FolderSearch::isSkippedDirectory: .git, node_modules, build, dist,
// DerivedData, venv, __pycache__, ...), a cache (Caches, .cache), the Trash
// (.Trash, .Trashes) or the index's own folders; inside or itself a bundle
// (.app, .framework, .bundle, .plugin, .appex, .xpc, .kext, .xcarchive,
// .xcframework, .dSYM, .sdk, .photoslibrary); or a .DS_Store.
bool isNoise(const std::string& path, const std::string& home);

// Is path folder itself or inside it (lexically, both absolute)?
bool isInside(const std::string& path, const std::string& folder);

// One file the index found. Times are seconds since 1970, 0 when unknown.
struct Hit {
    std::string path;      // absolute
    double lastUsed = 0;   // opened last (kMDItemLastUsedDate)
    double changed = 0;    // its content changed last
};

// A hit worth listing, its label made: what rows() ranks for each key typed.
struct Candidate {
    size_t hit = 0;          // into the hits
    std::u16string label;    // the path, home spelled "~"
    size_t nameAt = 0;       // where the file's name starts in label
    double when = 0;         // used or changed last, whichever is later
};

// The hits worth listing, in their order: noise and files inside any of
// listedFolders (the window's folder, as spelled and resolved) left out,
// each path once. Made once when the index answers.
std::vector<Candidate> candidates(const std::vector<Hit>& hits, const std::string& home,
                                  const std::vector<std::string>& listedFolders);

// A row of the section.
struct Row {
    size_t hit = 0;               // into the hits
    std::u16string label;         // the path, home spelled "~"
    size_t nameAt = 0;            // where the file's name starts in label
    CommandPalette::Match match;  // index is the hit's; positions are in label
};

// The candidates that match query, best first, at most limit. A query
// without '/' is matched against the name first (any such match beats one
// that needs the folders), then against the label; one with '/' against
// the label. Within a tier the file used or changed most lately comes
// first, then the finer score, then the shorter label. An empty query
// keeps them all.
std::vector<Row> rows(const std::vector<Candidate>& candidates, const std::u16string& query,
                      size_t limit = kMaxRows);
// The same from the hits (candidates, then rows).
std::vector<Row> rows(const std::vector<Hit>& hits, const std::u16string& query,
                      const std::string& home, const std::vector<std::string>& listedFolders,
                      size_t limit = kMaxRows);

}  // namespace QuickOpenElsewhere
