// BrowserOpenInSuite.cpp — browser.open-in on Linux (`./build/mutible-guitest
// browser_open_in`; the Mac's browser_open_in suite, over the core's
// WebOpenIn rule and linux/src/BrowserOpenIn.h). Another browser is a
// recorder script here, nothing leaves this machine:
//   - a program's path: BROWSER's open-url sends a web address to it (not
//     to the CLI's fallback), and the pane does not move;
//   - an agent's `mutible browse` keeps a local page in the agent page and
//     sends a remote one to the program, answering page "outside";
//   - a remote address typed in the pane's bar goes to the program, the
//     pane's page kept;
//   - a desktop file's path: it is launched through GIO with the address;
//   - "default": the desktop's handler (the harness's recorder);
//   - a name nothing on this machine has: the pane opens the page (one
//     served from this process), and the status bar says the browser was
//     not found.
#include "Harness.h"

#include "AppSeam.h"
#include "Browser.h"
#include "BrowserPages.h"
#include "Terminal.h"
#include "WindowLayout.h"

#include <gio/gio.h>

#include <map>
#include <memory>
#include <string>
#include <sys/stat.h>
#include <unistd.h>

namespace {

struct Run {
    bool done = false;
    int exitCode = -1;
    std::string out, err;
};

std::shared_ptr<Run> client(const std::vector<std::string>& args, const std::map<std::string, std::string>& env) {
    auto run = std::make_shared<Run>();
    GSubprocessLauncher* l = g_subprocess_launcher_new(
        (GSubprocessFlags)(G_SUBPROCESS_FLAGS_STDOUT_PIPE | G_SUBPROCESS_FLAGS_STDERR_PIPE));
    for (const auto& kv : env) g_subprocess_launcher_setenv(l, kv.first.c_str(), kv.second.c_str(), TRUE);
    std::vector<const char*> argv;
    const std::string exe = MCGuiBuildDir() + "/mutible";
    argv.push_back(exe.c_str());
    for (const std::string& a : args) argv.push_back(a.c_str());
    argv.push_back(nullptr);
    GError* error = nullptr;
    GSubprocess* p = g_subprocess_launcher_spawnv(l, argv.data(), &error);
    g_object_unref(l);
    if (!p) {
        run->err = error ? error->message : "spawn failed";
        run->done = true;
        g_clear_error(&error);
        return run;
    }
    g_subprocess_communicate_async(
        p, nullptr, nullptr,
        +[](GObject* source, GAsyncResult* res, gpointer data) {
            auto* holder = static_cast<std::shared_ptr<Run>*>(data);
            Run& r = **holder;
            GBytes *out = nullptr, *err = nullptr;
            g_subprocess_communicate_finish(G_SUBPROCESS(source), res, &out, &err, nullptr);
            if (out) r.out.assign((const char*)g_bytes_get_data(out, nullptr), g_bytes_get_size(out));
            if (err) r.err.assign((const char*)g_bytes_get_data(err, nullptr), g_bytes_get_size(err));
            if (out) g_bytes_unref(out);
            if (err) g_bytes_unref(err);
            r.exitCode = g_subprocess_get_if_exited(G_SUBPROCESS(source))
                             ? g_subprocess_get_exit_status(G_SUBPROCESS(source))
                             : -1;
            r.done = true;
            delete holder;
            g_object_unref(source);
        },
        new std::shared_ptr<Run>(run));
    return run;
}

// A page on 127.0.0.1 for the browser that is not found: the pane loads
// it (a refused connection left WebKitGTK's tab at about:blank in a full
// run, and on its address in a run alone).
GSocketService* gServer = nullptr;
int gPort = 0;

gboolean onIncoming(GThreadedSocketService*, GSocketConnection* conn, GObject*, gpointer) {
    GInputStream* in = g_io_stream_get_input_stream(G_IO_STREAM(conn));
    char buf[4096];
    if (g_input_stream_read(in, buf, sizeof buf - 1, nullptr, nullptr) <= 0) return TRUE;
    const std::string body = "<title>Served here</title><p>the pane's</p>";
    const std::string all = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nConnection: close\r\n"
                            "Content-Length: " + std::to_string(body.size()) + "\r\n\r\n" + body;
    g_output_stream_write_all(g_io_stream_get_output_stream(G_IO_STREAM(conn)), all.data(), all.size(),
                              nullptr, nullptr, nullptr);
    g_io_stream_close(G_IO_STREAM(conn), nullptr, nullptr);
    return TRUE;
}

std::string served() { return "http://127.0.0.1:" + std::to_string(gPort) + "/missing"; }

std::shared_ptr<Run> gRun;
std::string gSettingsWere, gBrowser, gGot, gFallback, gFallbackGot, gDesktop, gDesktopGot, gUserUrl;
size_t gLaunched = 0;

Browser* browser() { return MCGuiApp().browser; }
bool has(const std::string& s, const std::string& w) { return s.find(w) != std::string::npos; }

std::map<std::string, std::string> appEnv() {
    return {{"MUTIBLE_TERMINAL_ID", std::to_string(MCGuiApp().terminal->controlId())},
            {"MUTIBLE_PID", std::to_string((int)getpid())},
            {"MUTIBLE_OPEN_FALLBACK", gFallback}};
}

void openIn(const std::string& value) {
    MCGuiSetSettings(gSettingsWere + "\nbrowser.open-in = " + value + "\n");
}

std::string status() {
    GtkWidget* l = MCGuiApp().statusLabel;
    return l && GTK_IS_LABEL(l) ? gtk_label_get_text(GTK_LABEL(l)) : "";
}

}  // namespace

MC_GUI_SUITE(browser_open_in) {
    MCGuiStep("a recorder for the other browser, one for the CLI's fallback, and a desktop file", [] {
        GCHECK(browser() != nullptr && MCGuiApp().terminal != nullptr);
        if (!browser()) return;
        browser()->closeAgentPage();
        MCGuiApp().layout->showBrowser();
        const char* file = g_getenv("MUTIBLE_SETTINGS");
        gSettingsWere = file ? MCGuiReadFile(file) : std::string();
        if (gSettingsWere.empty()) gSettingsWere = "lsp.enabled = false\n";
        auto recorder = [](const std::string& name, const std::string& log) {
            const std::string path = MCGuiProjectFile(name);
            MCGuiWriteFile(path, "#!/bin/sh\nfor a in \"$@\"; do echo \"$a\" >> '" + log + "'; done\n");
            chmod(path.c_str(), 0755);
            return path;
        };
        gGot = MCGuiProjectFile("open-in-got.txt");
        gFallbackGot = MCGuiProjectFile("open-in-fallback.txt");
        gDesktopGot = MCGuiProjectFile("open-in-desktop.txt");
        gBrowser = recorder("corp-browser", gGot);
        gFallback = recorder("open-in-fallback.sh", gFallbackGot);
        const std::string desktopExec = recorder("desktop-browser", gDesktopGot);
        gDesktop = MCGuiProjectFile("corp-browser.desktop");
        MCGuiWriteFile(gDesktop, "[Desktop Entry]\nType=Application\nName=Corp Browser\nExec=" + desktopExec +
                                     " %U\nMimeType=x-scheme-handler/https;\n");
        MCGuiWriteFile(MCGuiProjectFile("open-in.html"), "<title>Kept</title><p>kept in the pane</p>");
        gServer = g_threaded_socket_service_new(2);
        gPort = g_socket_listener_add_any_inet_port(G_SOCKET_LISTENER(gServer), nullptr, nullptr);
        GCHECK(gPort > 0);
        g_signal_connect(gServer, "run", G_CALLBACK(onIncoming), nullptr);
        g_socket_service_start(gServer);
        openIn(gBrowser);
    });
    MCGuiWait("the user's page is made", 30, [] { return browser() && browser()->userProbe() != nullptr; });
    MCGuiStep("a local page in the user's page first", [] {
        browser()->load("file://" + MCGuiProjectFile("open-in.html"));
    });
    MCGuiWait("it shows", 30, [] { return browser()->userProbe()->title() == "Kept"; });

    // ---- a program's path
    MCGuiStep("open-url of a web address", [] {
        gUserUrl = browser()->userProbe()->url();
        gRun = client({"open-url", "https://example.com/from-terminal"}, appEnv());
    });
    MCGuiWait("open-url answered and the program got it", 30, [] {
        return gRun->done && has(MCGuiReadFile(gGot), "https://example.com/from-terminal");
    });
    MCGuiStep("the program got it, the fallback nothing, the pane did not move", [] {
        MCGuiNote("open-url: exit %d, out %s, err %s", gRun->exitCode, gRun->out.c_str(), gRun->err.c_str());
        GCHECK(gRun->exitCode == 0);
        GCHECK_EQ_STR(MCGuiReadFile(gGot), "https://example.com/from-terminal\n");
        GCHECK(!MCGuiFileExists(gFallbackGot));
        GCHECK_EQ_STR(browser()->userProbe()->url(), gUserUrl);
        gRun = client({"browse", "http://127.0.0.1:9/local"}, appEnv());
    });
    MCGuiWait("browse of a local page answered", 30, [] { return gRun->done; });
    MCGuiStep("a local page stays in the agent page", [] {
        MCGuiNote("browse local: %s %s", gRun->out.c_str(), gRun->err.c_str());
        GCHECK(gRun->exitCode == 0);
        GCHECK(!has(gRun->err, "browser.open-in"));
        GCHECK(browser()->hasAgentPage());
        browser()->closeAgentPage();
        gRun = client({"browse", "https://example.com/from-agent"}, appEnv());
    });
    MCGuiWait("browse of a remote page answered", 30, [] {
        return gRun->done && has(MCGuiReadFile(gGot), "from-agent");
    });
    MCGuiStep("it went to the program, page outside; no agent page", [] {
        MCGuiNote("browse remote: %s %s", gRun->out.c_str(), gRun->err.c_str());
        GCHECK(gRun->exitCode == 0);
        // The CLI says where it went (page "outside", its app).
        GCHECK(has(gRun->err, "browser.open-in sends pages that are not local to corp-browser"));
        GCHECK(!browser()->hasAgentPage());
        // The pane's own bar.
        gtk_editable_set_text(GTK_EDITABLE(browser()->urlEntry()), "example.com/typed");
        g_signal_emit_by_name(browser()->urlEntry(), "activate");
    });
    MCGuiWait("the typed address went to the program", 10, [] {
        return has(MCGuiReadFile(gGot), "https://example.com/typed");
    });
    // Negative check: a load the pane should not start is given time to show.
    MCGuiPause(0.5);
    MCGuiStep("the pane kept its page, and the bar shows it again", [] {
        GCHECK_EQ_STR(browser()->userProbe()->url(), gUserUrl);
        const char* bar = gtk_editable_get_text(GTK_EDITABLE(browser()->urlEntry()));
        MCGuiNote("the bar: %s", bar ? bar : "");
        GCHECK(!has(bar ? bar : "", "typed"));
        openIn(gDesktop);
        gRun = client({"open-url", "https://example.com/desktop-file"}, appEnv());
    });

    // ---- a desktop file
    MCGuiWait("the desktop file's program got it", 30, [] {
        return gRun->done && has(MCGuiReadFile(gDesktopGot), "https://example.com/desktop-file");
    });
    MCGuiStep("launched through GIO with the address; \"default\" next", [] {
        GCHECK(gRun->exitCode == 0);
        GCHECK(!MCGuiFileExists(gFallbackGot));
        openIn("default");
        gLaunched = MCGuiLaunchedUris().size();
        gRun = client({"open-url", "https://example.com/default"}, appEnv());
    });
    MCGuiWait("the desktop's handler got it", 30, [] {
        return gRun->done && MCGuiLaunchedUris().size() > gLaunched;
    });
    MCGuiStep("the default browser, as the desktop's handler", [] {
        GCHECK_EQ_STR(MCGuiLaunchedUris().back(), "https://example.com/default");
        GCHECK(!MCGuiFileExists(gFallbackGot));
        GCHECK_EQ_STR(browser()->userProbe()->url(), gUserUrl);
        // A browser nothing here has: the pane opens it, and says why.
        openIn("No Such Browser Anywhere");
        gRun = client({"open-url", served()}, appEnv());
    });
    // The note is made before the answer goes back, and the status bar
    // keeps it for a few seconds: read it as soon as the answer is in.
    MCGuiWait("answered", 30, [] { return gRun->done; });
    MCGuiStep("the status bar says the browser was not found", [] {
        MCGuiNote("status: %s", status().c_str());
        GCHECK(has(status(), "No Such Browser Anywhere"));
        GCHECK(has(status(), "was not found"));
        GCHECK(!MCGuiFileExists(gFallbackGot));
    });
    MCGuiWait("the pane took it", 20, [] {
        return has(browser()->userProbe()->url(), served()) && browser()->userProbe()->title() == "Served here";
    });
    MCGuiStep("(what the pane holds)", [] {
        for (int i = 0; i < browser()->tabCount(); i++)
            MCGuiNote("tab %d%s: %s", i, i == browser()->activeTab() ? " (active)" : "",
                      browser()->tabUrl(i).c_str());
        MCGuiNote("the user's page: %s", browser()->userProbe()->url().c_str());
    });

    MCGuiStep("(cleanup: the setting and the files as they were)", [] {
        MCGuiSetSettings(gSettingsWere);
        if (gServer) {
            g_socket_service_stop(gServer);
            g_object_unref(gServer);
            gServer = nullptr;
        }
        for (const std::string& f : {gGot, gFallbackGot, gDesktopGot, gBrowser, gFallback, gDesktop,
                                     MCGuiProjectFile("desktop-browser"), MCGuiProjectFile("open-in.html")})
            unlink(f.c_str());
    });
    MCGuiHideBrowserPane();
}
