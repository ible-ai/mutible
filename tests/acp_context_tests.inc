// acp_context_tests.inc — the `acp-context:*` groups of run_tests.cpp
// (AcpContext.h: what a prompt in a conversation pane carries besides its
// words). Included after acp_rows_tests.inc, whose helpers it uses with
// acp_pane_tests.inc's.

#include "AcpContext.h"

namespace {

std::string spanText(const std::u16string &from, const std::u16string &to, int first, int last) {
    const Acp::LineSpan s = Acp::movedLines(from, to, first, last);
    return s.first ? std::to_string(s.first) + "-" + std::to_string(s.last) : "gone";
}

Acp::Attachment contextFile(const std::string &path, int first = 0, int last = 0) {
    Acp::Attachment a;
    a.path = path;
    a.first = first;
    a.last = last;
    return a;
}

Acp::FileText contextText(const std::u16string &text) {
    Acp::FileText f;
    f.read = true;
    f.text = text;
    return f;
}

Acp::FileText contextText(const std::u16string &text, const std::u16string &saved) {
    Acp::FileText f = contextText(text);
    f.unsaved = true;
    f.saved = saved;
    return f;
}

// The chips' words, as a pane draws them: "a.py:2-3 (unsaved) | b.py".
std::string chipWords(const std::vector<Acp::Attachment> &chips, const Acp::AgentInfo *agent = nullptr) {
    std::string s;
    for (const Acp::Attachment &a : chips)
        s += (s.empty() ? "" : " | ") + Acp::chipOf(a, "/w", "Antigravity", agent).spoken();
    return s;
}

Acp::Draft::Selection contextSelection(const std::string &path, size_t start, size_t end, int first,
                                       int last, uint64_t generation = 1) {
    Acp::Draft::Selection s;
    s.path = path;
    s.start = start;
    s.end = end;
    s.first = first;
    s.last = last;
    s.generation = generation;
    return s;
}

std::string typedText(const std::u16string &text, size_t caret = (size_t)-1) {
    const Acp::Typed t = Acp::typedAt(text, caret == (size_t)-1 ? text.size() : caret);
    if (t.kind == Acp::Typed::Kind::None) return "none";
    return std::string(t.kind == Acp::Typed::Kind::File ? "file " : "command ") +
           std::to_string(t.start) + " " + Model::utf8FromUtf16(t.query);
}

// The prompt's blocks of the last session/prompt among the lines.
Json contextPrompt(const std::vector<std::string> &lines) {
    Json found;
    for (const std::string &l : lines) {
        Json m;
        if (Json::parse(l, m) && m["method"].asString() == "session/prompt")
            found = m["params"]["prompt"];
    }
    return found;
}

// Answers initialize and session/new with these promptCapabilities.
void contextReady(Acp::Pane &p, const std::vector<std::string> &first, bool embedded, bool image,
                  std::vector<std::string> &sent) {
    Json init;
    CHECK(first.size() == 1 && Json::parse(first[0], init));
    const Json caps = Json::object({{"embeddedContext", embedded}, {"image", image}});
    std::vector<std::string> next = p.receive(
        Json::object({{"jsonrpc", "2.0"},
                      {"id", init["id"]},
                      {"result", Json::object({{"protocolVersion", 1},
                                               {"agentCapabilities",
                                                Json::object({{"promptCapabilities", caps}})}})}})
            .dump());
    Json made;
    CHECK(next.size() == 1 && Json::parse(next[0], made));
    for (const std::string &l :
         p.receive(Json::object({{"jsonrpc", "2.0"},
                                 {"id", made["id"]},
                                 {"result", Json::object({{"sessionId", "s1"}})}})
                       .dump()))
        sent.push_back(l);
}

}  // namespace

static void testAcpContext() {
    using namespace Acp;

    GROUP("acp-context:moved-lines");
    {
        const std::u16string t = u"1\n2\n3\n4\n5\n6\n";
        CHECK(spanText(t, t, 2, 4) == "2-4");
        CHECK(spanText(t, u"0\n1\n2\n3\n4\n5\n6\n", 2, 4) == "3-5");
        CHECK(spanText(t, u"2\n3\n4\n5\n6\n", 2, 4) == "1-3");
        CHECK(spanText(t, u"1\n2\n3\n4\nnew\n5\n6\n", 2, 4) == "2-4");       // after them
        CHECK(spanText(t, u"1\nnew\n2\n3\n4\n5\n6\n", 2, 4) == "3-5");       // before them
        CHECK(spanText(t, u"1\n2\nnew\n3\n4\n5\n6\n", 2, 4) == "2-5");       // among them
        CHECK(spanText(t, u"1\n2\nthree\n4\n5\n6\n", 2, 4) == "2-4");        // one of them edited
        CHECK(spanText(t, u"1\n2\nthree\n4\n5\n6\n", 3, 3) == "3-3");
        CHECK(spanText(t, u"1\ntwo\nthree\nfour\n5\n6\n", 3, 3) == "3-3");   // one of three edited
        CHECK(spanText(t, u"1\n2\n4\n5\n6\n", 2, 4) == "2-3");               // one of them deleted
        CHECK(spanText(t, u"1\n5\n6\n", 2, 4) == "gone");
        CHECK(spanText(t, u"1\n6\n", 4, 6) == "2-2");                        // its start deleted
        CHECK(spanText(t, u"", 1, 6) == "gone" && spanText(t, u"", 3, 3) == "gone");
        CHECK(spanText(t, u"0\n1\n2\n4\n5\n5a\n6\n", 3, 5) == "4-5");
        CHECK(spanText(t, t, 0, 0) == "gone");
    }

    GROUP("acp-context:look");
    {
        const std::u16string saved = u"a\nb\nc\nd\n";
        AgentInfo takes, plain;
        takes.protocolVersion = plain.protocolVersion = 1;
        takes.embeddedContext = takes.image = true;

        // A saved file: a link, its lines where they are now.
        Attachment a = contextFile("/w/src/a.py", 2, 3);
        look(a, contextText(saved));
        CHECK(a.first == 2 && a.last == 3 && !a.unsaved && a.text.empty());
        look(a, contextText(u"new\na\nb\nc\nd\n"));
        CHECK(a.first == 3 && a.last == 4);
        CHECK(promptBlocks("hi", {a}, takes, "Antigravity").dump() ==
              R"j([{"type":"text","text":"hi"},{"type":"resource_link","uri":"file:///w/src/a.py#L3-4","name":"a.py (lines 3-4)"}])j");

        // Unsaved: a copy of its lines alone, as the editor has them.
        look(a, contextText(u"new\nmore\na\nB\nc\nd\n", saved));
        CHECK(a.first == 4 && a.last == 5 && a.unsaved && a.text == "B\nc\n");
        CHECK(a.savedFirst == 2 && a.savedLast == 3);
        CHECK(promptBlocks("hi", {a}, takes, "Antigravity")[1].dump() ==
              R"j({"type":"resource","resource":{"uri":"file:///w/src/a.py#L4-5","mimeType":"text/plain","text":"B\nc\n"}})j");
        // An agent that takes no copies: the lines of the saved file, said.
        CHECK(promptBlocks("hi", {a}, plain, "Antigravity")[1]["uri"].asString() == "file:///w/src/a.py#L2-3");
        CHECK(chipWords({a}) == "a.py:4-5 (unsaved)" && chipWords({a}, &takes) == "a.py:4-5 (unsaved)");
        CHECK(chipWords({a}, &plain) == "a.py:2-3 (saved file)");
        CHECK(chipOf(a, "/w", "Antigravity", &plain).tip ==
              "src/a.py, lines 2-3. Antigravity does not take copies of unsaved text, so the saved file "
              "is what is sent, without your unsaved changes.");
        CHECK(chipOf(a, "/w", "Antigravity", &plain).problem);

        // Deleted: nothing goes, and the chip says so; an undo brings them back.
        look(a, contextText(u"a\nd\n", saved));
        CHECK(a.deleted && chipWords({a}) == "a.py:4-5 (lines deleted)");
        std::vector<std::string> unsent;
        CHECK(promptBlocks("hi", {a}, takes, "Antigravity", &unsent).size() == 1);
        CHECK(unsent.size() == 1 &&
              unsent[0] == "a.py:4-5 was not sent: its lines are not in the file any more.");
        look(a, contextText(u"new\nmore\na\nB\nc\nd\n", saved));
        CHECK(!a.deleted && a.first == 4 && a.last == 5 && a.text == "B\nc\n");

        // Lines only the editor has: the saved file whole, when no copy can go.
        Attachment b = contextFile("/w/b.py", 2, 2);
        look(b, contextText(u"a\nnew\nb\nc\nd\n", saved));
        CHECK(b.savedFirst == 0 && chipWords({b}, &plain) == "b.py (saved file)");
        CHECK(promptBlocks("hi", {b}, plain, "Antigravity")[1]["uri"].asString() == "file:///w/b.py");

        // A whole file, unsaved; too long for a copy; saved again.
        Attachment c = contextFile("/w/my notes/c#1.md");
        look(c, contextText(u"x\n", u"y\n"));
        CHECK(promptBlocks("hi", {c}, takes, "Antigravity")[1].dump() ==
              R"j({"type":"resource","resource":{"uri":"file:///w/my%20notes/c%231.md","mimeType":"text/plain","text":"x\n"}})j");
        look(c, contextText(std::u16string(kCopyBytes + 1, u'x'), u"y\n"));
        CHECK(c.tooLong && c.text.empty() && chipWords({c}, &takes) == "c#1.md (saved file)");
        CHECK(promptBlocks("hi", {c}, takes, "Antigravity")[1]["type"].asString() == "resource_link");
        look(c, FileText());
        CHECK(!c.unsaved && !c.tooLong && chipWords({c}) == "c#1.md");

        // The last line without its newline, and a folder.
        Attachment d = contextFile("/w/d.py", 2, 9);
        look(d, contextText(u"a\nb\nc", u"a\n"));
        CHECK(d.text == "b\nc");
        Attachment f = contextFile("/w/src");
        f.kind = Attachment::Kind::Folder;
        CHECK(chipWords({f}) == "src/");
        CHECK(promptBlocks("hi", {f}, takes, "Antigravity")[1].dump() ==
              R"j({"type":"resource_link","uri":"file:///w/src/","name":"src/"})j");
        // A name cannot reorder or hide what the chip says.
        CHECK(chipWords({contextFile("/w/a\u202Eyp.exe")}).find("\u202E") == std::string::npos);
    }

    GROUP("acp-context:draft");
    {
        Draft d;
        CHECK(d.chips().empty() && !d.select({}));
        CHECK(d.select(contextSelection("/w/a.py", 4, 9, 2, 3)));
        CHECK(chipWords(d.chips()) == "a.py:2-3" && d.chips()[0].selection);
        CHECK(!d.select(contextSelection("/w/a.py", 4, 8, 2, 3)));      // the same lines
        CHECK(d.select(contextSelection("/w/a.py", 4, 12, 2, 4)) && chipWords(d.chips()) == "a.py:2-4");
        CHECK(d.select(contextSelection("/w/a.py", 4, 4, 2, 2)) && d.chips().empty());

        // Removed: off until another selection.
        d.select(contextSelection("/w/a.py", 4, 9, 2, 3));
        CHECK(d.remove(d.chips()[0].id) && d.chips().empty());
        CHECK(!d.select(contextSelection("/w/a.py", 4, 9, 2, 3)) && d.chips().empty());
        d.select(contextSelection("/w/b.py", 1, 1, 1, 1));              // another tab and back
        d.select(contextSelection("/w/a.py", 4, 9, 2, 3));
        CHECK(d.chips().empty());
        d.select(contextSelection("/w/a.py", 14, 19, 4, 5, 2));         // moved by an edit above it
        CHECK(d.chips().empty());
        d.select(contextSelection("/w/a.py", 14, 20, 4, 5, 2));         // another selection
        CHECK(chipWords(d.chips()) == "a.py:4-5");
        d.remove(d.chips()[0].id);
        d.select(contextSelection("/w/a.py", 20, 20, 5, 5, 2));         // none, then the same again
        d.select(contextSelection("/w/a.py", 14, 20, 4, 5, 2));
        CHECK(chipWords(d.chips()) == "a.py:4-5");

        // The user's own: once each, the selection's only beside other lines.
        const uint64_t pinned = d.add(contextFile("/w/a.py", 4, 5));
        CHECK(d.add(contextFile("/w/a.py", 4, 5)) == pinned);
        CHECK(chipWords(d.chips()) == "a.py:4-5" && !d.chips()[0].selection);
        d.add(contextFile("/w/a.py"));
        d.select(contextSelection("/w/a.py", 0, 2, 1, 1, 2));
        CHECK(chipWords(d.chips()) == "a.py:1 | a.py:4-5 | a.py");
        // Taking off the one that stood for the selection takes both.
        d.select(contextSelection("/w/a.py", 14, 20, 4, 5, 2));
        CHECK(d.remove(pinned) && chipWords(d.chips()) == "a.py");
        CHECK(!d.remove(pinned) && !d.remove(999));

        // Sent: only the selection's stays.
        d.select(contextSelection("/w/a.py", 0, 2, 1, 1, 2));
        d.sent();
        CHECK(chipWords(d.chips()) == "a.py:1");
        d.select({});
        CHECK(d.chips().empty());
    }

    GROUP("acp-context:typed");
    {
        CHECK(typedText(u"@") == "file 0 " && typedText(u"see @tot") == "file 4 tot");
        CHECK(typedText(u"see @src/total.py now", 9) == "file 4 src/");
        CHECK(typedText(u"a\n@b") == "file 2 b" && typedText(u"(@b") == "file 1 b");
        CHECK(typedText(u"me@example.com") == "none" && typedText(u"see @tot ") == "none");
        CHECK(typedText(u"see") == "none" && typedText(u"", 0) == "none" && typedText(u"@x", 0) == "none");
        CHECK(typedText(u"/") == "command 0 " && typedText(u"/pl") == "command 0 pl");
        CHECK(typedText(u"/plan it") == "none" && typedText(u"/plan it", 3) == "command 0 pl");
        CHECK(typedText(u" /pl") == "none" && typedText(u"do /pl") == "none");
        CHECK(typedText(u"/usr/bin/x") == "none");
    }

    GROUP("acp-context:images");
    {
        CHECK(imageType("\x89PNG\r\n\x1a\n....") == "image/png" && imageType("\xFF\xD8\xFF\xE0") == "image/jpeg");
        CHECK(imageType("GIF89a...") == "image/gif" && imageType("RIFF1234WEBPVP8 ") == "image/webp");
        CHECK(imageType("").empty() && imageType("II*").empty() && imageType("<svg/>").empty());
        AgentInfo takes, plain;
        takes.protocolVersion = plain.protocolVersion = 1;
        takes.image = true;
        CHECK(imageRefused("a.png", 100, 0, "Antigravity", &takes).empty());
        CHECK(imageRefused("a.png", 100, 0, "Antigravity", nullptr).empty());
        CHECK(imageRefused("a.png", 100, 0, "Antigravity", &plain) == "Antigravity does not take images.");
        CHECK(imageRefused("a.png", kImageBytes, 0, "Antigravity", &takes).empty());
        CHECK(imageRefused("a.png", kImageBytes + 1, 0, "Antigravity", &takes) ==
              "a.png is 10.1 MB; an image can be at most 10 MB.");
        CHECK(imageRefused("a.png", 6u << 20, 10u << 20, "Antigravity", &takes) ==
              "a.png does not fit: the images of one message can be at most 15 MB together.");

        Attachment i;
        i.kind = Attachment::Kind::Image;
        i.name = "Pasted image";
        i.mimeType = "image/png";
        i.data = "\x89PNG";
        CHECK(promptBlocks("hi", {i}, takes, "Antigravity")[1].dump() ==
              R"j({"type":"image","mimeType":"image/png","data":"iVBORw=="})j");
        std::vector<std::string> unsent;
        CHECK(promptBlocks("hi", {i}, plain, "Antigravity", &unsent).size() == 1 && unsent.size() == 1 &&
              unsent[0] == "Pasted image was not sent: Antigravity does not take images.");
        CHECK(chipWords({i}) == "Pasted image" && chipWords({i}, &plain) == "Pasted image (not sent)");
        i.path = "/w/shot 1.png";
        CHECK(promptBlocks("hi", {i}, takes, "Antigravity")[1]["uri"].asString() == "file:///w/shot%201.png");
    }

    GROUP("acp-context:pane");
    {
        // Ready: looked at as it goes, and shown in the prompt's row.
        Pane p("/w");
        std::vector<std::string> sent;
        std::u16string now = u"a\nb\nc\n", saved = now;
        int looks = 0;
        p.setLook([&](std::vector<Attachment> &chips) {
            ++looks;
            for (Attachment &a : chips) look(a, now == saved ? contextText(now) : contextText(now, saved));
        });
        CHECK(p.capabilities() == nullptr && p.commands().empty());
        std::vector<std::string> first = p.started(kPaneAgy);
        Attachment a = contextFile("/w/src/a.py", 2, 2);
        look(a, contextText(now));
        // Typed while it starts: it waits with its chips, and goes with the
        // lines where they are by then.
        CHECK(p.submit("why?", {a}, sent) && sent.empty() && looks == 0);
        CHECK(p.rows().size() == 1 && p.rows()[0].pending && p.rows()[0].chips.size() == 1 &&
              p.rows()[0].chips[0].spoken() == "a.py:2");
        now = u"new\na\nb\nc\n";
        contextReady(p, first, true, true, sent);
        CHECK(looks == 1 && p.capabilities() && p.capabilities()->embeddedContext && p.turnRunning());
        CHECK(contextPrompt(sent).size() == 2 &&
              contextPrompt(sent)[1]["resource"]["uri"].asString() == "file:///w/src/a.py#L3-3" &&
              contextPrompt(sent)[1]["resource"]["text"].asString() == "b\n");
        CHECK(p.rows().size() == 1 && !p.rows()[0].pending && p.rows()[0].text == "why?");
        const Chip c = p.rows()[0].chips.at(0);
        CHECK(c.spoken() == "a.py:3 (unsaved)" && c.target.path == "/w/src/a.py" && c.target.line == 3);
        // Its commands, once it says them.
        p.receive(sessionUpdate(Json::object(
            {{"sessionUpdate", "available_commands_update"},
             {"availableCommands", Json::array().push(Json::object({{"name", "plan"}, {"description", "Plan"}}))}})));
        CHECK(p.commands().size() == 1 && p.commands()[0].name == "plan");

        // An agent that takes neither: a link to the saved lines, the picture
        // left out and said.
        Pane q("/w");
        sent.clear();
        q.setLook([&](std::vector<Attachment> &chips) {
            for (Attachment &x : chips) look(x, contextText(now, saved));
        });
        contextReady(q, q.started(kPaneAgy), false, false, sent);
        Attachment pic;
        pic.kind = Attachment::Kind::Image;
        pic.name = "Pasted image";
        pic.mimeType = "image/png";
        pic.data = "x";
        CHECK(q.submit("look", {contextFile("/w/src/a.py", 3, 3), pic}, sent));
        CHECK(contextPrompt(sent).size() == 2 &&
              contextPrompt(sent)[1]["uri"].asString() == "file:///w/src/a.py#L2-2");
        CHECK(q.rows().size() == 2 && q.rows()[0].chips.size() == 1 &&
              q.rows()[1].text == "Pasted image was not sent: Antigravity does not take images.");
        // Chips alone are no message.
        Pane r("/w");
        CHECK(!r.submit("  ", {contextFile("/w/a.py")}, sent));
        // A prompt never sent keeps its chips on show.
        r.started(kPaneAgy);
        CHECK(r.submit("go", {contextFile("/w/a.py")}, sent));
        r.exited(127, "");
        CHECK(r.rows().size() == 2 && r.rows()[0].chips.size() == 1 && r.rows()[1].text == "Not sent.");

        // agy's recording: the copy and the lines, as the row shows them.
        const std::vector<Json> rows = agyReviewFixture("acp/attach-deny-run.jsonl");
        Conversation conv("s", "/private/tmp/agy-probe/work");
        for (const Json &row : rows)
            if (row["msg"]["method"].asString() == "session/prompt" && conv.entries().empty())
                conv.addPrompt(row["msg"]["params"]["prompt"]);
        const std::vector<Attached> &was = conv.entries().at(0).attachments;
        CHECK(was.size() == 2);
        CHECK(chipOf(was.at(0), conv.cwd()).spoken() == "a.py (unsaved)");
        const Chip lines = chipOf(was.at(1), conv.cwd());
        CHECK(lines.spoken() == "b.py:10-12" && lines.tip == "b.py, lines 10-12" &&
              lines.target.line == 10 && lines.target.endLine == 12);
        // The same chips made here are the same blocks agy took.
        AgentInfo takes;
        takes.embeddedContext = true;
        Attachment link = contextFile("/private/tmp/agy-probe/work/b.py", 10, 12);
        CHECK(promptBlocks("x", {link}, takes, "Antigravity")[1].dump() ==
              R"j({"type":"resource_link","uri":"file:///private/tmp/agy-probe/work/b.py#L10-12","name":"b.py (lines 10-12)"})j");
        Attached picture;
        picture.kind = Attached::Kind::Image;
        CHECK(chipOf(picture, "/w").spoken() == "Image" &&
              chipOf(picture, "/w").target.kind == LinkTarget::Kind::None);
    }
}
