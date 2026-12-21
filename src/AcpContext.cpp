// AcpContext.cpp — see AcpContext.h.
#include "AcpContext.h"

#include "AcpAsk.h"   // shownPath, plainlyShown
#include "IdeLink.h"  // base64
#include "LineDiff.h"
#include "Text.h"

#include <algorithm>

namespace Acp {

namespace {

std::string withoutSlash(std::string p) {
    while (p.size() > 1 && p.back() == '/') p.pop_back();
    return p;
}

std::string baseOf(const std::string &path) {
    const std::string p = withoutSlash(path);
    const size_t slash = p.rfind('/');
    return slash == std::string::npos || p == "/" ? p : p.substr(slash + 1);
}

std::string linesIn(int first, int last) {   // "5" or "5-6"
    return std::to_string(first) + (last > first ? "-" + std::to_string(last) : "");
}

std::string linesSaid(int first, int last) {   // ", line 5" or ", lines 5-6"
    if (first <= 0) return "";
    return (last > first ? ", lines " : ", line ") + linesIn(first, last);
}

int lineCount(const std::u16string &t) {
    return (int)std::count(t.begin(), t.end(), u'\n') + (!t.empty() && t.back() != u'\n');
}

// Lines [first, last], the last one's "\n" too.
std::u16string linesOf(const std::u16string &t, int first, int last) {
    size_t at = 0;
    int line = 1;
    auto past = [&](int upTo) {   // to the start of line `upTo`
        while (line < upTo && at < t.size()) {
            const size_t nl = t.find(u'\n', at);
            at = nl == std::u16string::npos ? t.size() : nl + 1;
            ++line;
        }
        return at;
    };
    const size_t start = past(first);
    return t.substr(start, past(last + 1) - start);
}

std::string megabytes(size_t bytes) {
    const size_t tenths = (bytes * 10 + (1u << 20) - 1) >> 20;   // never less than it is
    return std::to_string(tenths / 10) + (tenths % 10 ? "." + std::to_string(tenths % 10) : "") +
           " MB";
}

std::string nameOf(const Attachment &a) {
    if (a.path.empty()) return a.name.empty() ? "Image" : a.name;
    return plainlyShown(baseOf(a.path), true) + (a.kind == Attachment::Kind::Folder ? "/" : "");
}

bool embeds(const AgentInfo *agent) { return !agent || agent->embeddedContext; }
bool takesImages(const AgentInfo *agent) { return !agent || agent->image; }

bool same(const Attachment &a, const Attachment &b) {
    return a.kind != Attachment::Kind::Image && a.kind == b.kind && a.path == b.path &&
           a.first == b.first && a.last == b.last;
}

}  // namespace

// ------------------------------------------------------------------ lines
LineSpan movedLines(const std::u16string &from, const std::u16string &to, int first, int last) {
    LineSpan none;
    if (first <= 0) return none;
    if (last < first) last = first;
    if (from == to) return {first, last};
    const size_t a = (size_t)first - 1, end = (size_t)last;   // [a, end), 0-based
    long long now = (long long)a, nowEnd = (long long)end;
    size_t whole = 0, wholeEnd = 0;   // the new lines of a hunk that holds all of them
    for (const LineDiff::Hunk &h : LineDiff::diff(from, to, 40000, 0.25, false)) {
        const size_t hEnd = h.oldLine + h.oldLines;
        const long long gained = (long long)h.newLines - (long long)h.oldLines;
        if (hEnd <= a) {
            now += gained;
            nowEnd += gained;
            continue;
        }
        if (h.oldLine >= end) break;
        // It touches them: a start inside it is as far from its start, an
        // end inside it as far from its end.
        if (h.oldLine <= a && a < hEnd)
            now = (long long)h.newLine + (long long)std::min(a - h.oldLine, h.newLines);
        if (h.oldLine < end && end <= hEnd)
            nowEnd = (long long)(h.newLine + h.newLines) -
                     (long long)std::min(hEnd - end, h.newLines);
        else
            nowEnd += gained;
        if (h.oldLine <= a && end <= hEnd) {
            whole = h.newLine;
            wholeEnd = h.newLine + h.newLines;
        }
    }
    if (nowEnd <= now) {
        if (wholeEnd <= whole) return none;
        now = (long long)whole;
        nowEnd = (long long)wholeEnd;
    }
    return {(int)now + 1, (int)nowEnd};
}

void look(Attachment &a, const FileText &now) {
    if (a.kind != Attachment::Kind::File) return;
    a.unsaved = now.unsaved;
    a.deleted = a.tooLong = false;
    a.text.clear();
    if (now.read && a.first > 0) {
        if (a.basis) {
            const LineSpan s = movedLines(*a.basis, now.text, a.first, a.last);
            if (s.first) {
                a.first = s.first;
                a.last = s.last;
            } else {
                a.deleted = true;   // its lines and their text kept, for an undo
                return;
            }
        } else if (a.first > lineCount(now.text) + 1) {
            a.deleted = true;
            return;
        }
        if (!a.basis || *a.basis != now.text)
            a.basis = std::make_shared<const std::u16string>(now.text);
    }
    a.savedFirst = a.first;
    a.savedLast = a.last;
    if (!now.read || !now.unsaved) return;
    if (a.first > 0) {
        const LineSpan s = movedLines(now.text, now.saved, a.first, a.last);
        a.savedFirst = s.first;
        a.savedLast = s.last;
    }
    a.text = Model::utf8FromUtf16(a.first > 0 ? linesOf(now.text, a.first, a.last) : now.text);
    if (a.text.size() > kCopyBytes) {
        a.tooLong = true;
        a.text = std::string();
    }
}

// ------------------------------------------------------------------ chips
std::string Chip::spoken() const { return note.empty() ? label : label + " (" + note + ")"; }

Chip chipOf(const Attachment &a, const std::string &folder, const std::string &agentName,
            const AgentInfo *agent) {
    Chip c;
    c.id = a.id;
    c.kind = a.kind;
    c.label = nameOf(a);
    const std::string where =
        a.path.empty() ? c.label : plainlyShown(shownPath(a.path, folder), true);
    if (!a.path.empty()) {
        c.target.kind = LinkTarget::Kind::File;
        c.target.path = a.path;
    }
    if (a.kind == Attachment::Kind::Image) {
        c.tip = where + ", " + megabytes(a.data.size());
        if (!takesImages(agent)) {
            c.note = "not sent";
            c.problem = true;
            c.tip = agentName + " does not take images, so " + where + " is not sent.";
        }
        return c;
    }
    if (a.kind == Attachment::Kind::Folder) {
        c.tip = where + "/";
        return c;
    }
    int first = a.first, last = a.last;
    if (a.deleted) {
        c.label += ":" + linesIn(first, last);
        c.note = "lines deleted";
        c.problem = true;
        c.tip = "The lines of " + where + " it named are not in the file any more, so nothing is sent.";
        return c;
    }
    const bool copy = a.unsaved && !a.tooLong && embeds(agent);
    if (a.unsaved && !copy) {
        first = a.savedFirst;
        last = a.savedLast;
    }
    c.target.line = a.first;
    c.target.endLine = a.last;
    if (first > 0) c.label += ":" + linesIn(first, last);
    c.tip = where + linesSaid(first, last);
    if (copy) {
        c.note = "unsaved";
        c.tip += ". It has unsaved changes, so a copy of the text as you see it is sent.";
    } else if (a.unsaved) {
        c.note = "saved file";
        c.problem = true;
        c.tip += a.tooLong ? ". Its unsaved text is longer than " + megabytes(kCopyBytes)
                           : ". " + agentName + " does not take copies of unsaved text";
        c.tip += ", so the saved file is what is sent, without your unsaved changes.";
    }
    return c;
}

Chip chipOf(const Attached &a, const std::string &folder) {
    Chip c;
    c.kind = a.kind == Attached::Kind::Image ? Attachment::Kind::Image : Attachment::Kind::File;
    c.target = readLink(a.uri, folder);
    if (c.target.kind != LinkTarget::Kind::File) {
        const LinkTarget::Kind kind = c.target.kind;
        c.label = kind == LinkTarget::Kind::Web ? plainlyShown(a.uri, true)
                  : a.kind == Attached::Kind::Image ? "Image" : plainlyShown(a.uri, true);
        c.tip = c.label;
        return c;
    }
    if (!c.target.path.empty() && c.target.path.back() == '/') c.kind = Attachment::Kind::Folder;
    c.label = plainlyShown(baseOf(c.target.path), true);
    if (c.kind == Attachment::Kind::Folder) c.label += "/";
    if (c.target.line > 0) c.label += ":" + linesIn(c.target.line, c.target.endLine);
    c.tip = plainlyShown(shownPath(c.target.path, folder), true) +
            linesSaid(c.target.line, c.target.endLine);
    if (a.kind == Attached::Kind::Copy) {
        c.note = "unsaved";
        c.tip += ", sent as a copy with the changes not saved then";
    }
    return c;
}

// ----------------------------------------------------------------- blocks
Json promptBlocks(const std::string &text, const std::vector<Attachment> &chips,
                  const AgentInfo &agent, const std::string &agentName,
                  std::vector<std::string> *unsent) {
    Json out = Json::array();
    out.push(textBlock(text));
    for (const Attachment &a : chips) {
        if (a.kind == Attachment::Kind::Image) {
            if (agent.image) {
                Json b = Json::object({{"type", "image"},
                                       {"mimeType", a.mimeType},
                                       {"data", IdeLink::base64(a.data)}});
                if (!a.path.empty()) b.set("uri", fileUri(a.path));
                out.push(b);
            } else if (unsent) {
                unsent->push_back(nameOf(a) + " was not sent: " + agentName +
                                  " does not take images.");
            }
        } else if (a.kind == Attachment::Kind::Folder) {
            out.push(resourceLinkBlock(withoutSlash(a.path) + "/"));
        } else if (a.deleted) {
            if (unsent)
                unsent->push_back(nameOf(a) + ":" + linesIn(a.first, a.last) +
                                  " was not sent: its lines are not in the file any more.");
        } else if (a.unsaved && !a.tooLong && agent.embeddedContext) {
            out.push(resourceBlock(a.path, a.text, "text/plain", a.first, a.last));
        } else if (a.unsaved) {
            out.push(resourceLinkBlock(a.path, a.savedFirst, a.savedLast));
        } else {
            out.push(resourceLinkBlock(a.path, a.first, a.last));
        }
    }
    return out;
}

// -------------------------------------------------------------- the draft
bool Draft::select(const Selection &s) {
    // Taken off, it comes back with another selection in its file, or
    // after none. One that an edit elsewhere in the file moved is the same.
    auto r = removed_.find(s.path);
    if (r != removed_.end()) {
        const Selection &off = r->second;
        const bool moved = s.generation != off.generation && s.end - s.start == off.end - off.start;
        if ((off.start == s.start && off.end == s.end) || moved) r->second = s;
        else removed_.erase(r);
    }
    const bool shows = !s.path.empty() && s.end > s.start && !removed_.count(s.path);
    now_ = s;
    if (!shows) {
        const bool had = !selected_.path.empty();
        selected_ = Attachment();
        return had;
    }
    if (selected_.path == s.path && selected_.first == s.first && selected_.last == s.last &&
        selected_.unsaved == s.unsaved)
        return false;
    Attachment a;
    a.selection = true;
    a.id = nextId_++;
    a.path = s.path;
    a.first = a.savedFirst = s.first;
    a.last = a.savedLast = s.last;
    a.unsaved = s.unsaved;
    selected_ = std::move(a);
    return true;
}

uint64_t Draft::add(Attachment a) {
    for (const Attachment &had : added_)
        if (same(had, a)) return had.id;
    a.id = nextId_++;
    a.selection = false;
    added_.push_back(std::move(a));
    return added_.back().id;
}

bool Draft::covered() const {
    for (const Attachment &a : added_)
        if (same(a, selected_)) return true;
    return false;
}

bool Draft::remove(uint64_t id) {
    auto off = [&] {
        removed_[selected_.path] = now_;
        selected_ = Attachment();
    };
    if (!selected_.path.empty() && selected_.id == id) {
        off();
        return true;
    }
    for (size_t i = 0; i < added_.size(); ++i) {
        if (added_[i].id != id) continue;
        // The selection it stood for goes too, or its chip would come back
        // under the same words.
        if (!selected_.path.empty() && same(added_[i], selected_)) off();
        added_.erase(added_.begin() + (std::ptrdiff_t)i);
        return true;
    }
    return false;
}

void Draft::sent() { added_.clear(); }

std::vector<Attachment> Draft::chips() const {
    std::vector<Attachment> out;
    if (!selected_.path.empty() && !covered()) out.push_back(selected_);
    out.insert(out.end(), added_.begin(), added_.end());
    return out;
}

size_t Draft::imageBytes() const {
    size_t n = 0;
    for (const Attachment &a : added_) n += a.data.size();
    return n;
}

// ------------------------------------------------------- typed in the box
Typed typedAt(const std::u16string &text, size_t caret) {
    Typed t;
    if (caret > text.size() || caret == 0) return t;
    auto space = [](char16_t c) {
        return c == u' ' || c == u'\t' || c == u'\n' || c == u'\r' || c == 0xA0 || c == 0x2028 ||
               c == 0x2029;
    };
    size_t start = caret;
    while (start > 0 && !space(text[start - 1])) --start;
    if (start == caret) return t;
    if (start == 0 && text[0] == u'/') {
        // "/usr/bin" is a path.
        if (text.find(u'/', 1) < caret) return t;
        t.kind = Typed::Kind::Command;
    } else {
        while (start < caret && (text[start] == u'(' || text[start] == u'[' ||
                                 text[start] == u'{' || text[start] == u'"' ||
                                 text[start] == u'\''))
            ++start;
        if (start == caret || text[start] != u'@') return t;
        t.kind = Typed::Kind::File;
    }
    t.start = start;
    t.query = text.substr(start + 1, caret - start - 1);
    return t;
}

// --------------------------------------------------------------- pictures
std::string imageType(const std::string &b) {
    if (b.compare(0, 8, "\x89PNG\r\n\x1a\n") == 0) return "image/png";
    if (b.compare(0, 3, "\xFF\xD8\xFF") == 0) return "image/jpeg";
    if (b.compare(0, 6, "GIF87a") == 0 || b.compare(0, 6, "GIF89a") == 0) return "image/gif";
    if (b.size() > 12 && b.compare(0, 4, "RIFF") == 0 && b.compare(8, 4, "WEBP") == 0)
        return "image/webp";
    return "";
}

std::string imageRefused(const std::string &name, size_t bytes, size_t already,
                         const std::string &agentName, const AgentInfo *agent) {
    if (!takesImages(agent)) return agentName + " does not take images.";
    if (bytes > kImageBytes)
        return name + " is " + megabytes(bytes) + "; an image can be at most " +
               megabytes(kImageBytes) + ".";
    if (already + bytes > kImagesBytes)
        return name + " does not fit: the images of one message can be at most " +
               megabytes(kImagesBytes) + " together.";
    return "";
}

}  // namespace Acp
