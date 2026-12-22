// AntigravityHooksOffer.cpp — see AntigravityHooksOffer.h.
#include "EnvLock.h"
#include "AntigravityHooksOffer.h"

#include <ctime>
#include <memory>

#include <unistd.h>

#include "AgentHarness.h"
#include "AgentModel.h"
#include "AntigravityHooks.h"
#include "ClaudeHooks.h"
#include "ConsentBar.h"
#include "ControlProtocol.h"
#include "Question.h"

namespace AntigravityHooksOffer {

const char* const kKey = "antigravity-hooks";

namespace {

bool gOffered = false;   // once per launch, across windows

// What Antigravity cannot report, said wherever the dots are offered.
const char* const kNoPermissionEvent =
    "Antigravity has no hook event for the prompt it shows before running a tool, so a session "
    "waiting there shows no dot, and a turn that ends by asking in its reply shows as finished.";

std::string tilde(const std::string& path) {
    const char* home = g_get_home_dir();
    const std::string h = home ? home : "";
    if (!h.empty() && path.compare(0, h.size(), h) == 0 && (path.size() == h.size() || path[h.size()] == '/'))
        return "~" + path.substr(h.size());
    return path;
}

bool readHooks(std::string& text, std::string* error) {
    bool exists = false;
    std::string err;
    if (ClaudeHooks::readSettingsFile(hooksPath(), text, exists, err)) return true;
    if (error) *error = err;
    return false;
}

void notice(GtkWindow* parent, const std::string& message, const std::string& detail,
            std::function<void()> then) {
    Question::tell(parent, message, detail, std::move(then));
}

}  // namespace

std::string hooksPath() {
    std::string home;
    if (AgentModel::antigravityHome) home = AgentModel::antigravityHome();
    if (home.empty()) {
        const char* h = getenv("HOME");
        home = AgentHarness::antigravityHome("", h && *h ? h : g_get_home_dir());
    }
    return AntigravityHooks::hooksPath(home);
}

std::string command() {
    gchar* found;
    {
        EnvLock::EnvRead env;
        found = g_find_program_in_path("mutible");
    }
    if (found) {
        g_free(found);
        return AntigravityHooks::kCommand;
    }
    char path[4096];
    const ssize_t n = readlink("/proc/self/exe", path, sizeof path - 1);
    if (n <= 0) return AntigravityHooks::kCommand;
    path[n] = 0;
    return AntigravityHooks::commandFor(path);
}

bool installed() {
    std::string text;
    return readHooks(text, nullptr) && AntigravityHooks::installed(text);
}

void ask(GtkWindow* parent, std::function<void(bool)> done) {
    const std::string path = hooksPath(), cmd = command();
    std::string text, error;
    if (!readHooks(text, &error)) {
        notice(parent, "Antigravity's hooks file could not be read", error, [done] { if (done) done(false); });
        return;
    }
    ClaudeHooks::MergeResult plan = AntigravityHooks::merge(text, cmd);
    if (!plan.ok) {
        notice(parent, "Antigravity's hooks file was left alone",
               tilde(path) + " was not changed: " + plan.error + ". Fix the file, then try again.",
               [done] { if (done) done(false); });
        return;
    }
    if (!plan.changed) {
        notice(parent, "The hook is already in",
               tilde(path) + " already has mutible's hook, \"" + AntigravityHooks::kHookName +
                   "\"; nothing was changed.",
               [done] { if (done) done(true); });
        return;
    }
    const std::string detail =
        "This adds the hook below, \"" + std::string(AntigravityHooks::kHookName) + "\", to " + tilde(path) +
        ": Antigravity's " + ClaudeHooks::eventList(plan.added) + " events then run `" + cmd +
        "`, which marks the mutible terminal a session runs in when it has finished its turn or asks "
        "you a question or for more permission. " + kNoPermissionEvent +
        " Your own hooks stay as they are, and the file is backed up first; to take it out again, "
        "remove the \"" + AntigravityHooks::kHookName + "\" key from the file.";
    const std::string lines = ControlChannel::prettyJson(AntigravityHooks::configuration(cmd));
    Question::Spec spec;
    spec.message = "Add mutible's hook to Antigravity's hooks file?";
    spec.detail = detail;
    spec.preview = lines;
    spec.buttons = {"Add the Hook", "Cancel"};
    spec.defaultButton = 0;
    spec.cancelButton = 1;
    Question::ask(parent, spec, [parent, path, cmd, done](int answer) {
        if (answer != 0) {
            if (done) done(false);
            return;
        }
        // Read and merged again: the file may have changed while the
        // question was up.
        ClaudeHooks::InstallResult r = AntigravityHooks::install(path, cmd, (long)time(nullptr));
        if (!r.ok) {
            notice(parent, "The hook was not added", r.error, [done] { if (done) done(false); });
        } else if (!r.changed) {
            notice(parent, "The hook is already in", tilde(path) + " already has it; nothing was changed.",
                   [done] { if (done) done(true); });
        } else {
            const std::string backup = r.backup.empty()
                ? "It is a new file, so there was nothing to back up."
                : "The file as it was is in " + tilde(r.backup) + ".";
            notice(parent, "The hook is on",
                   "Written to " + tilde(path) + ". " + backup +
                       " Antigravity sessions started from now on in mutible's terminals mark their "
                       "tabs: orange while one asks you a question or for more permission, green when "
                       "its turn has finished. " + kNoPermissionEvent,
                   [done] { if (done) done(true); });
        }
    });
}

GtkWidget* takeBar(GtkWindow* parent, bool shown, std::function<void()> gone) {
    if (!ClaudeHooks::shouldOffer(ConsentBar::installMuted(kKey), installed(), gOffered, shown))
        return nullptr;
    gOffered = true;
    GtkWidget* box = gtk_box_new(GTK_ORIENTATION_HORIZONTAL, 8);
    gtk_widget_add_css_class(box, "minicode-consent-bar");
    GtkWidget* label =
        gtk_label_new("mutible can show which Antigravity session has finished or asks you something.");
    gtk_label_set_xalign(GTK_LABEL(label), 0);
    gtk_label_set_wrap(GTK_LABEL(label), TRUE);
    gtk_widget_set_hexpand(label, TRUE);
    const std::string tip =
        "A hook in Antigravity's hooks file then puts a green dot on a terminal's tab when its "
        "Antigravity session has finished its turn, and an orange one while it asks you a question or "
        "for more permission. " + std::string(kNoPermissionEvent) + " Turn On shows what goes into " +
        tilde(hooksPath()) + " before anything is written. Not Now stops this offer.";
    gtk_widget_set_tooltip_text(label, tip.c_str());
    GtkWidget* on = gtk_button_new_with_label("Turn On…");
    GtkWidget* later = gtk_button_new_with_label("Not Now");
    GtkWidget* close = gtk_button_new_with_label("×");
    gtk_widget_add_css_class(close, "flat");
    gtk_widget_set_tooltip_text(close, "Close (it stays closed until mutible starts again)");
    for (GtkWidget* w : {label, on, later, close}) gtk_box_append(GTK_BOX(box), w);
    for (GtkWidget* b : {on, later, close}) gtk_widget_set_valign(b, GTK_ALIGN_CENTER);
    auto leave = std::make_shared<std::function<void()>>(std::move(gone));
    // A weak pointer to the window keeps the question's parent honest.
    auto* win = new GtkWindow*(parent);
    g_object_add_weak_pointer(G_OBJECT(parent), (gpointer*)win);
    g_object_set_data_full(G_OBJECT(box), "mc-win", win, [](gpointer p) {
        GtkWindow** w = static_cast<GtkWindow**>(p);
        if (*w) g_object_remove_weak_pointer(G_OBJECT(*w), (gpointer*)w);
        delete w;
    });
    struct Ctx { GtkWindow** win; std::shared_ptr<std::function<void()>> leave; };
    auto bind = [&](GtkWidget* b, void (*fn)(GtkButton*, gpointer)) {
        g_signal_connect_data(b, "clicked", G_CALLBACK(fn), new Ctx{win, leave},
                              [](gpointer d, GClosure*) { delete static_cast<Ctx*>(d); }, (GConnectFlags)0);
    };
    bind(on, [](GtkButton*, gpointer d) {
        Ctx* c = static_cast<Ctx*>(d);
        if (!*c->win) return;
        auto leave = c->leave;
        ask(*c->win, [leave](bool in) { if (in && *leave) (*leave)(); });
    });
    bind(later, [](GtkButton*, gpointer d) {
        ConsentBar::setInstallMuted(kKey, true);
        auto leave = static_cast<Ctx*>(d)->leave;
        if (*leave) (*leave)();
    });
    bind(close, [](GtkButton*, gpointer d) {
        auto leave = static_cast<Ctx*>(d)->leave;
        if (*leave) (*leave)();
    });
    return box;
}

void forgetOffer() { gOffered = false; }

}  // namespace AntigravityHooksOffer
