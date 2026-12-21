// AcpContext.h — pure C++, no I/O. What a prompt in a conversation pane
// carries besides its words (AcpPane.h): files, lines of files and pictures,
// each shown as a chip over the box before it is sent and in the
// conversation after. Here: the chips of the prompt being written (Draft),
// what a chip says, the prompt's blocks (session/prompt's `prompt`), lines
// that move with the edits made since a chip was put there, "@" and "/"
// typed in the box, and which pictures are taken.
//
// What it decides:
//   - Only a chip is ever sent, and a chip sends what it says: a saved file
//     is a link the agent reads itself ("resource_link", its lines in the
//     address, "#L10-12", which agy 1.6.1 read as exactly those lines). One
//     with unsaved changes is a copy ("resource") of its text as the editor
//     has it, of the chip's lines alone when it has lines. An agent that
//     takes no copies (promptCapabilities.embeddedContext) gets the link,
//     with the lines as they are in the saved file, and the chip says so.
//   - Lines are worked out when the prompt goes (`look`): a chip keeps the
//     text its lines were taken from, and the line diff between that and the
//     text now says where they are. Lines deleted since are not sent, and
//     the chip says that; undoing the deletion brings them back.
//   - The editor's selection is a chip by itself (Draft::select). It goes
//     with the selection and stays off, once removed, until another
//     selection is made in that file.
#pragma once

#include "AcpClient.h"
#include "AcpRows.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

namespace Acp {

// The largest picture taken, and the most of them with one prompt, in bytes
// (base64 makes them a third longer on the wire; models take about 20 MB a
// request). A copy of unsaved text longer than kCopyBytes is not sent: the
// saved file is.
constexpr size_t kImageBytes = 10u << 20;
constexpr size_t kImagesBytes = 15u << 20;
constexpr size_t kCopyBytes = 1u << 20;

struct Attachment {
    enum class Kind { File, Folder, Image };
    Kind kind = Kind::File;
    uint64_t id = 0;               // the draft's, never used again
    bool selection = false;        // the editor's selection, which the draft follows
    std::string path;              // absolute; "" for a pasted picture
    int first = 0, last = 0;       // lines as the editor has them, 1-based; 0: the whole file

    // ---- as last looked at
    bool unsaved = false;          // the editor has changes that are not on disk
    bool deleted = false;          // its lines are gone from the text
    bool tooLong = false;          // unsaved, and longer than kCopyBytes
    int savedFirst = 0, savedLast = 0;   // the lines in the saved file; 0: not in it
    std::string text;              // unsaved: what a copy holds
    std::shared_ptr<const std::u16string> basis;   // the text its lines are of

    // ---- a picture
    std::string name;              // "Pasted image", when it has no path
    std::string mimeType, data;    // its bytes
};

// A file's text now, as the port has it. Not needed (read false) for a whole
// file with no unsaved changes.
struct FileText {
    bool read = false;
    bool unsaved = false;
    std::u16string text;           // the editor's, or the file's when it is not open
    std::u16string saved;          // unsaved: what is on disk
};
// Brings a file's chip up to its text now.
void look(Attachment &a, const FileText &now);

// Lines [first, last] of `from` as they are in `to`: {0, 0} when they are
// gone. Lines put in between them count, lines put in at either end do not.
struct LineSpan {
    int first = 0, last = 0;
};
LineSpan movedLines(const std::u16string &from, const std::u16string &to, int first, int last);

// ---- what a chip says
struct Chip {
    uint64_t id = 0;
    Attachment::Kind kind = Attachment::Kind::File;
    std::string label;             // "total.py:5-6"
    std::string note;              // "unsaved", "saved file", "lines deleted", "not sent"; ""
    std::string tip;               // the whole of it, a sentence or two
    bool problem = false;          // it is not sent, or not as it looks in the editor
    LinkTarget target;             // what a click opens; None for a pasted picture
    // Its words in a line, for VoiceOver and the conversation: "total.py:5-6 (unsaved)".
    std::string spoken() const;
};
// `agent` null: not known yet (it has not started), taken to take both.
Chip chipOf(const Attachment &a, const std::string &folder, const std::string &agentName,
            const AgentInfo *agent);
// One of a prompt that was sent.
Chip chipOf(const Attached &a, const std::string &folder);

// ---- the prompt
// Its blocks: the words, then the chips in order. `unsent` gets a sentence
// for each chip left out.
Json promptBlocks(const std::string &text, const std::vector<Attachment> &chips,
                  const AgentInfo &agent, const std::string &agentName,
                  std::vector<std::string> *unsent = nullptr);

// ---- the chips of the prompt being written
class Draft {
public:
    struct Selection {
        std::string path;
        size_t start = 0, end = 0;       // which selection it is, in the text's units
        uint64_t generation = 0;         // of the text: another after any edit
        int first = 0, last = 0;
        bool unsaved = false;
    };
    // The active editor's selection now; an empty one has start == end, and
    // `path` is "" when nothing on show has a selection. True when a chip
    // came, went or changed.
    bool select(const Selection &now);
    // The user's own: @, Option+K, a drop, a paste. The same file and lines
    // twice are one chip. Returns its id.
    uint64_t add(Attachment a);
    bool remove(uint64_t id);
    // The prompt went: only the selection's chip stays.
    void sent();
    // In order, the selection's first; not there while a chip of the user's
    // names the same lines.
    std::vector<Attachment> chips() const;
    // The user's own, and the selection's (its path "" for none), to be
    // looked at again in place.
    std::vector<Attachment> &added() { return added_; }
    Attachment &selected() { return selected_; }
    size_t imageBytes() const;

private:
    std::vector<Attachment> added_;
    Attachment selected_;
    Selection now_;
    std::map<std::string, Selection> removed_;   // by file, the selection taken off
    uint64_t nextId_ = 1;
    bool covered() const;
};

// ---- typed in the box
struct Typed {
    enum class Kind { None, File, Command };
    Kind kind = Kind::None;
    size_t start = 0;              // of its "@" or "/", in UTF-16 units
    std::u16string query;          // from after it to the caret
};
// What the caret is in: a word that starts with "@", or the first word of
// the box when it starts with "/" and is no path.
Typed typedAt(const std::u16string &text, size_t caret);

// ---- pictures
// "image/png", ... from the first bytes, for the kinds sent as they are
// (PNG, JPEG, GIF, WebP); "" for any other.
std::string imageType(const std::string &bytes);
// Why one of `bytes` is not taken, with `already` bytes of them there; ""
// when it is.
std::string imageRefused(const std::string &name, size_t bytes, size_t already,
                         const std::string &agentName, const AgentInfo *agent);

}  // namespace Acp
