// EditorLinksSuite.cpp — `./build/mutible-guitest editor_links`: web
// addresses in the editor's text (EditorUrls.h, HANDOFF.md item 185), with a
// real pointer (XTest) over a .txt with UTF-8 before its URL and a Python
// file with a URL in a comment:
//   - resting on a URL shows "Ctrl+click to open" as the view's tooltip,
//     never on plain text, and no underline without Ctrl;
//   - Ctrl held over it underlines exactly the URL (not the sentence's
//     full stop after it) and turns the pointer into a hand; Ctrl let go
//     takes both away;
//   - a plain click on it only moves the caret: no selection, nothing
//     opened;
//   - Ctrl+click on it loads it in the browser pane, the caret, the
//     selection and the carets as they were; a Markdown link's URL with
//     parentheses of its own opens whole; Ctrl+click on a word opens
//     nothing;
//   - in a Python file under the scripted language server, Ctrl+click on a
//     name still goes to its definition, and Ctrl+click on the comment's
//     URL opens it and asks for no definition;
//   - a file of 300,001 lines, in large-file mode, has its links too, and so
//     does a line of 30,000 characters, most of it hidden (LongLines).
#include "Harness.h"

#include "AppSeam.h"
#include "Browser.h"
#include "Carets.h"
#include "DocumentView.h"
#include "Editor.h"
#include "EditorUrls.h"
#include "FakeLsp.h"
#include "TermLinks.h"
#include "WindowLayout.h"

#include <glib/gstdio.h>

#include <algorithm>
#include <memory>
#include <string>

namespace {

Editor* ed() { return MCGuiApp().editor; }
EditorUrls* urls() { return ed()->urls(); }
GtkWidget* view() { return ed()->textView(); }

// Pages from a server inside this process on 127.0.0.1, so the address
// clicked loads and stays (as terminal_links serves its hyperlink's page).
GSocketService* gServer = nullptr;
int gPort = 0;

gboolean onIncoming(GThreadedSocketService*, GSocketConnection* conn, GObject*, gpointer) {
    GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(conn));
    char buf[4096];
    const gssize n = g_input_stream_read(in, buf, sizeof buf - 1, nullptr, nullptr);
    if (n <= 0) return TRUE;
    const std::string body = "<title>Editor link</title><p>the editor link's page</p>";
    const std::string all = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n"
                            "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    GOutputStream* out = g_io_stream_get_output_stream(G_IO_STREAM(conn));
    g_output_stream_write_all(out, all.data(), all.size(), nullptr, nullptr, nullptr);
    g_io_stream_close(G_IO_STREAM(conn), nullptr, nullptr);
    return TRUE;
}

std::string web(const std::string& path) {
    return "http://127.0.0.1:" + std::to_string(gPort) + "/" + path;
}
const std::string kRest = TermLinks::restHint(false, "");
const char* kServer = "editorlinks";

std::string txt() { return MCGuiProjectFile("editor-links/links.txt"); }
std::string py() { return MCGuiProjectFile("editor-links/links_def.py"); }
std::string big() { return MCGuiProjectFile("editor-links/links-300k.txt"); }

// The point `offset` characters into the first `text` in the view's
// buffer, in the view's coordinates (the middle of that character).
bool pointAt(const std::string& text, int offset, double* x, double* y) {
    GtkTextView* tv = GTK_TEXT_VIEW(view());
    GtkTextIter start, at, end;
    gtk_text_buffer_get_start_iter(gtk_text_view_get_buffer(tv), &start);
    if (!gtk_text_iter_forward_search(&start, text.c_str(), GTK_TEXT_SEARCH_TEXT_ONLY, &at, &end,
                                      nullptr))
        return false;
    gtk_text_iter_forward_chars(&at, offset);
    GdkRectangle r;
    gtk_text_view_get_iter_location(tv, &at, &r);
    int wx, wy;
    gtk_text_view_buffer_to_window_coords(tv, GTK_TEXT_WINDOW_WIDGET, r.x + std::max(1, r.width / 2),
                                          r.y + r.height / 2, &wx, &wy);
    *x = wx;
    *y = wy;
    return r.height > 0;
}

// The character offset of the first `text` in the buffer, -1 when absent.
int offsetOf(const std::string& text) {
    GtkTextIter start, at, end;
    gtk_text_buffer_get_start_iter(ed()->buffer(), &start);
    if (!gtk_text_iter_forward_search(&start, text.c_str(), GTK_TEXT_SEARCH_TEXT_ONLY, &at, &end,
                                      nullptr))
        return -1;
    return gtk_text_iter_get_offset(&at);
}

void moveOnto(const std::string& text, int offset) {
    double x = 0, y = 0;
    GCHECK(pointAt(text, offset, &x, &y));
    MCGuiMoveTo(view(), x, y);
}

void clickOn(const std::string& modifiers, const std::string& text, int offset) {
    double x = 0, y = 0;
    GCHECK(pointAt(text, offset, &x, &y));
    if (modifiers.empty()) MCGuiClick(view(), x, y);
    else MCGuiClickWith(modifiers, view(), x, y);
}

int caretOffset() {
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_mark(ed()->buffer(), &it, gtk_text_buffer_get_insert(ed()->buffer()));
    return gtk_text_iter_get_offset(&it);
}

int caretLine() {
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_mark(ed()->buffer(), &it, gtk_text_buffer_get_insert(ed()->buffer()));
    return gtk_text_iter_get_line(&it);
}

bool hasSelection() { return gtk_text_buffer_get_has_selection(ed()->buffer()); }

// The caret and the selection's other end, "insert/bound".
std::string selection() {
    GtkTextBuffer* b = ed()->buffer();
    GtkTextIter ins, bound;
    gtk_text_buffer_get_iter_at_mark(b, &ins, gtk_text_buffer_get_insert(b));
    gtk_text_buffer_get_iter_at_mark(b, &bound, gtk_text_buffer_get_selection_bound(b));
    return std::to_string(gtk_text_iter_get_offset(&ins)) + "/" + std::to_string(gtk_text_iter_get_offset(&bound));
}

void placeCaret(int offset) {
    GtkTextIter it;
    gtk_text_buffer_get_iter_at_offset(ed()->buffer(), &it, offset);
    gtk_text_buffer_place_cursor(ed()->buffer(), &it);
}

bool browserAt(const std::string& url) {
    const MCGuiAppWindow w = MCGuiApp();
    return w.layout->browserShown() && w.browser && w.browser->tabUrl(w.browser->activeTab()) == url;
}

void noteBrowser() {
    const MCGuiAppWindow w = MCGuiApp();
    if (w.browser)
        MCGuiNote("browser %s, tab %d of %d: %s \"%s\"; last opened %s", w.layout->browserShown() ? "shown" : "hidden",
                  w.browser->activeTab(), w.browser->tabCount(),
                  w.browser->tabUrl(w.browser->activeTab()).c_str(),
                  w.browser->tabTitle(w.browser->activeTab()).c_str(), urls()->lastOpened().c_str());
}

std::string gSettings;
std::string gSelection;
int gDefinitions = 0;

}  // namespace

MC_GUI_SUITE(editor_links) {
    MCGuiHideBrowserPane();
    MCGuiStep("a server for the links' pages", [] {
        gServer = g_threaded_socket_service_new(2);
        g_signal_connect(gServer, "run", G_CALLBACK(onIncoming), nullptr);
        GError* error = nullptr;
        GInetAddress* lo = g_inet_address_new_loopback(G_SOCKET_FAMILY_IPV4);
        GSocketAddress* at = g_inet_socket_address_new(lo, 0);
        GSocketAddress* eff = nullptr;
        g_socket_listener_add_address(G_SOCKET_LISTENER(gServer), at, G_SOCKET_TYPE_STREAM,
                                      G_SOCKET_PROTOCOL_TCP, nullptr, &eff, &error);
        GCHECK(error == nullptr);
        if (eff) gPort = g_inet_socket_address_get_port(G_INET_SOCKET_ADDRESS(eff));
        g_clear_object(&eff);
        g_object_unref(at);
        g_object_unref(lo);
        g_clear_error(&error);
        g_socket_service_start(gServer);
        GCHECK(gPort > 0);
    });
    MCGuiStep("a text file of links, UTF-8 before the first; opened", [] {
        gSettings = MCGuiReadFile(g_getenv("MUTIBLE_SETTINGS"));
        MCGuiWriteFile(txt(), "Links to read:\n"
                              "café — voir " + web("page.html") + ". Then more words.\n"
                              "[docs](" + web("md_(x)") + ") and plain words here\n");
        MCGuiOpenFileKept(txt());
    });
    MCGuiWait("it shows, laid out", 10, [] {
        return ed()->currentPath() == txt() && ed()->isSource() && MCGuiTextLaidOut(view());
    });

    // ---- the rest's hint
    MCGuiStep("the caret at the start; the pointer rests on the URL", [] {
        placeCaret(0);
        GCHECK_EQ_STR(urls()->lastOpened(), "");
        moveOnto("127.0.0.1", 4);
    });
    MCGuiWait("\"Ctrl+click to open\" as the tooltip", 10, [] { return urls()->lastHint() == kRest; });
    MCGuiStep("no underline and no hand without Ctrl; onto plain words", [] {
        GCHECK_EQ_STR(kRest, "Ctrl+click to open");
        GCHECK_EQ_STR(urls()->underlined(), "");
        GCHECK(!urls()->handShown());
        moveOnto("Then more", 2);
    });
    MCGuiWait("no hint off the URL", 10, [] { return urls()->lastHint().empty(); });

    // ---- Ctrl held: the underline and the hand
    MCGuiStep("Ctrl held, the pointer onto the URL", [] {
        MCGuiHoldModifier("ctrl", true);
        moveOnto("127.0.0.1", 6);
    });
    MCGuiWait("underlined, the hand", 10, [] {
        return urls()->underlined() == web("page.html") && !urls()->drawnUnderlines().empty() &&
               urls()->handShown();
    });
    MCGuiStep("the underline is the URL's, its full stop left out", [] {
        // A picture to look at (MC_GUI_SNAPSHOTS): the underline under the URL.
        MCGuiSnapshot(view(), "editor-link-underline");
        GtkTextView* tv = GTK_TEXT_VIEW(view());
        GtkTextIter a, z;
        const int start = offsetOf("http://127.0.0.1");
        const int end = start + (int)g_utf8_strlen(web("page.html").c_str(), -1);
        gtk_text_buffer_get_iter_at_offset(ed()->buffer(), &a, start);
        gtk_text_buffer_get_iter_at_offset(ed()->buffer(), &z, end);   // the '.'
        GdkRectangle ra, rz;
        gtk_text_view_get_iter_location(tv, &a, &ra);
        gtk_text_view_get_iter_location(tv, &z, &rz);
        const GdkRectangle u = urls()->drawnUnderlines().front();
        MCGuiNote("underline x %d to %d, y %d; URL from x %d to %d, its line y %d to %d", u.x, u.x + u.width,
                  u.y, ra.x, rz.x, ra.y, ra.y + ra.height);
        GCHECK(urls()->drawnUnderlines().size() == 1);
        GCHECK(u.x == ra.x);
        GCHECK(u.x + u.width == rz.x);
        GCHECK(u.y >= ra.y && u.y < ra.y + ra.height);
        MCGuiHoldModifier("ctrl", false);
    });
    MCGuiWait("Ctrl let go: no underline, no hand", 10, [] {
        return urls()->underlined().empty() && !urls()->handShown();
    });
    MCGuiStep("Ctrl held over plain words", [] {
        moveOnto("plain words", 3);
        MCGuiHoldModifier("ctrl", true);
    });
    MCGuiPause(0.6);   // a negative check: nothing to underline there
    MCGuiStep("no underline there", [] {
        GCHECK_EQ_STR(urls()->underlined(), "");
        GCHECK(!urls()->handShown());
        MCGuiHoldModifier("ctrl", false);
    });

    // ---- a plain click
    MCGuiStep("a plain click on the URL", [] { clickOn("", "127.0.0.1", 3); });
    MCGuiWait("the caret moves there", 10, [] {
        const int start = offsetOf("http://127.0.0.1");
        return caretOffset() >= start + 9 && caretOffset() <= start + 12;
    });
    MCGuiPause(0.6);   // a negative check: nothing opens from a plain click
    MCGuiStep("only the caret: no selection, nothing opened", [] {
        MCGuiNote("caret at %d, the URL from %d", caretOffset(), offsetOf("http://127.0.0.1"));
        noteBrowser();
        GCHECK(!hasSelection());
        GCHECK_EQ_STR(urls()->lastOpened(), "");
        GCHECK(!MCGuiApp().layout->browserShown());
    });

    // ---- Ctrl+click
    MCGuiStep("the caret elsewhere; Ctrl+click on the URL", [] {
        placeCaret(3);
        gSelection = selection();
        clickOn("ctrl", "127.0.0.1", 8);
    });
    MCGuiWait("its page loads in the browser pane", 15, [] {
        return browserAt(web("page.html")) &&
               MCGuiApp().browser->tabTitle(MCGuiApp().browser->activeTab()) == "Editor link";
    });
    MCGuiStep("the address without its full stop; the caret and selection as they were", [] {
        noteBrowser();
        GCHECK_EQ_STR(urls()->lastOpened(), web("page.html"));
        GCHECK_EQ_STR(selection(), gSelection);
        GCHECK(!hasSelection());
        GCHECK(!ed()->carets()->active());
        GCHECK(ed()->currentPath() == txt());
    });
    MCGuiHideBrowserPane();

    // ---- a Markdown link's URL, with parentheses of its own
    MCGuiStep("Ctrl+click inside the Markdown link's URL", [] { clickOn("ctrl", "md_(x)", 4); });
    MCGuiWait("the whole address opens, Markdown's ')' left out", 15, [] {
        return urls()->lastOpened() == web("md_(x)") && MCGuiApp().layout->browserShown();
    });
    MCGuiHideBrowserPane();
    MCGuiStep("Ctrl+click on the link's text, which is no URL", [] { clickOn("ctrl", "docs", 1); });
    MCGuiPause(0.6);   // a negative check: nothing opens
    MCGuiStep("nothing opened", [] {
        noteBrowser();
        GCHECK_EQ_STR(urls()->lastOpened(), web("md_(x)"));
        GCHECK(!MCGuiApp().layout->browserShown());
    });

    // ---- go to definition, under the scripted language server
    MCGuiStep("a Python file, a URL in a comment; a server whose definition is line 1", [] {
        MCGuiWriteFile(py(), "def target():\n"
                             "    return 1\n"
                             "# see " + web("py-doc.html") + " for more\n"
                             "value = target()\n");
        const std::string script =
            "{\"rules\": [{\"method\": \"textDocument/definition\", \"result\": {\"uri\": \"${uri:" + py() +
            "}\", \"range\": {\"start\": {\"line\": 0, \"character\": 4}, "
            "\"end\": {\"line\": 0, \"character\": 10}}}}]}";
        MCGuiSetSettings(gSettings + "\nlsp.enabled = true\nlsp.python = " + MCGuiFakeLsp(kServer, script) + "\n");
        MCGuiOpenFileKept(py());
    });
    MCGuiWait("the server has the file", 20, [] {
        return ed()->currentPath() == py() && MCGuiTextLaidOut(view()) &&
               MCGuiFakeLspReceived(kServer, "textDocument/didOpen", "links_def.py") > 0;
    });
    MCGuiStep("the caret on the last line; Ctrl+click on the call's name", [] {
        placeCaret(offsetOf("value"));
        gDefinitions = MCGuiFakeLspReceived(kServer, "textDocument/definition");
        clickOn("ctrl", "target()\n", 2);
    });
    MCGuiWait("at the definition, on line 1", 10, [] {
        return caretLine() == 0 && MCGuiFakeLspReceived(kServer, "textDocument/definition") == gDefinitions + 1;
    });
    MCGuiStep("Ctrl+click on the comment's URL", [] {
        gDefinitions = MCGuiFakeLspReceived(kServer, "textDocument/definition");
        gSelection = selection();
        clickOn("ctrl", "py-doc", 2);
    });
    MCGuiWait("its page loads in the browser pane", 15, [] { return browserAt(web("py-doc.html")); });
    MCGuiPause(0.5);   // a negative check: no definition request on its way
    MCGuiStep("no definition asked; the caret and selection where the jump left them", [] {
        noteBrowser();
        GCHECK(MCGuiFakeLspReceived(kServer, "textDocument/definition") == gDefinitions);
        GCHECK_EQ_STR(selection(), gSelection);
        GCHECK(caretLine() == 0);
    });
    MCGuiHideBrowserPane();

    // ---- large-file mode, and a line longer than the part shown of it
    MCGuiStep("300,001 lines (large-file mode), the second 30,000 characters long", [] {
        MCGuiSetSettings(gSettings);
        std::string s = "first " + web("large.html") + " line\n";
        s += "long: " + web("long.html") + " " + std::string(30000, 'w') + "\n";
        for (int i = 2; i < 300001; i++) s += "x = 1\n";
        MCGuiWriteFile(big(), s);
        MCGuiOpenFileKept(big());
    });
    MCGuiWait("open in large-file mode, laid out", 20, [] {
        Document* d = ed()->documentFor(big());
        return ed()->currentPath() == big() && ed()->isSource() && d && d->isLargeFile() &&
               d->largeFileFeaturesOff() && MCGuiTextLaidOut(view());
    });
    MCGuiStep("Ctrl+click on the first line's URL", [] { clickOn("ctrl", "large.html", 1); });
    MCGuiWait("it opens", 15, [] {
        return urls()->lastOpened() == web("large.html") && MCGuiApp().layout->browserShown();
    });
    MCGuiHideBrowserPane();
    MCGuiStep("Ctrl+click on the long line's URL", [] { clickOn("ctrl", "long.html", 1); });
    MCGuiWait("it opens", 15, [] {
        return urls()->lastOpened() == web("long.html") && MCGuiApp().layout->browserShown();
    });
    MCGuiHideBrowserPane();

    MCGuiStep("put back: the pointer off the text, the server off, the tabs closed, the files gone", [] {
        MCGuiMoveTo(MCGuiApp().statusBar);
        MCGuiSetSettings(gSettings);
        Editor* e = ed();
        for (const std::string& path : {big(), py(), txt()})
            for (Document* d : e->documents())
                if (d->path() == path) {
                    e->closeTab(d);
                    break;
                }
        g_unlink(big().c_str());
        g_unlink(py().c_str());
        g_unlink(txt().c_str());
        g_rmdir(MCGuiProjectFile("editor-links").c_str());
        if (gServer) {
            g_socket_service_stop(gServer);
            g_socket_listener_close(G_SOCKET_LISTENER(gServer));
            g_object_unref(gServer);
            gServer = nullptr;
        }
    });
}
