// EvidencePage.h — the Evidence view of one agent session (PARITY.md item
// 3.5, part two; the Mac's MCEvidencePage in mac/src/AgentPages.mm), a page in an
// editor tab (EditorPage.h). One document in one scroll (item 184, the
// owner's report of 2026-11-30: the commands sat in a sub-window under two
// boxes of their own, about one command in view at a time): under the
// session's name and the line about it, what the agent said last, the last
// test command's result, then every shell command the agent ran, in order,
// with what it said it was for, whether it failed, and the first and last 20
// lines of its output. All of it below the title is one read-only text
// view, the page's only scrollable, so GTK lays it out a screen at a time
// however long it grows (a text view under a box in a scroller would
// measure the whole buffer, and an output shown whole is up to 1 MB). The
// outputs are read lazily from the transcript (only its ends; "Show all"
// reads up to 1 MB) on a thread of its own, and the page follows the
// transcript as it grows, rewriting only the parts that changed so the
// place being read stays put. Open in Terminal types the command at the
// session's folder and never presses Return. Read-only toward Claude
// Code's data.
//
// Text sizes: every size on the page follows the root's font, which has
// the CSS class minicode-evidence (the title's title-3 is relative to it,
// the text view's tags set no size), so one rule on that class
// (agents.font-size, when it comes) scales the whole page.
#pragma once
#include <gtk/gtk.h>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>
#include "AgentEvidence.h"
#include "EditorPage.h"

class EvidencePage : public EditorPage {
public:
    // `folder` is the session's folder as the Agents panel has it, for a
    // transcript whose lines name none (Antigravity's).
    EvidencePage(const std::string& transcript, const std::string& name,
                 const std::string& folder = std::string());
    ~EvidencePage() override;
    GtkWidget* widget() override { return root_; }
    GtkWidget* focusWidget() override { return commands_; }
    std::string key() const override { return "evidence:" + transcript_; }
    std::string title() const override { return "Evidence: " + name_; }

    // The CSS class on the page's root that sets its text size.
    static constexpr const char* kCssClass = "minicode-evidence";

    // command, the folder it ran in.
    std::function<void(const std::string&, const std::string&)> onOpenInTerminal;

    // Reread what changed (coalesced).
    void update();
    // For the checks and the links.
    bool loaded() const { return loaded_; }
    bool outputsLoaded() const { return outputsLoaded_; }
    std::string finalMessageText() const;
    std::string lastTestText() const { return lastTestText_; }
    // The Commands part of the page (from its heading on), and the whole of it.
    std::string commandsText() const;
    std::string pageText() const;
    std::string infoText() const { return info2_; }   // the line under the title, for the checks
    size_t commandCount() const { return cmds_.size(); }
    void expand(size_t index);
    void collapse(size_t index);
    bool isExpanded(size_t index) const { return index < cmds_.size() && cmds_[index].haveFull; }
    void openInTerminal(size_t index);
    // The link under a point of the commands view (view coordinates), for clicks.
    bool linkAt(double x, double y, std::string* name) const;
    // The page's text view (everything under the title) and its one scroller.
    GtkWidget* commandsView() const { return commands_; }
    GtkWidget* scroller() const { return scroll_; }

private:
    struct Cmd {
        std::string desc, command, cwd, result, testName, summary, summaryLine;
        bool commandCut = false, answered = false, isError = false, isTest = false;
        bool summaryFailed = false, loaded = false, whole = false, haveFull = false, fullCut = false;
        std::vector<std::string> head, tail;
        long long omitted = 0;
        std::string full;
    };
    struct Shown {
        std::vector<Cmd> cmds;
        std::string final, cwd, info;
        int lastTest = -1;
        bool outputs = false;
    };
    struct Loaded {
        AgentTranscript::Output out;
        std::string full;
        bool haveFull = false, fullCut = false;
    };
    // A part of the page (what the agent said, the last test, the Commands
    // heading, one command): its runs of text, each with its tags. The
    // buffer is rewritten a part at a time, only where a part changed.
    struct Run {
        std::string text;
        std::vector<std::string> tags;
    };
    struct Part {
        std::vector<Run> runs;
        uint64_t sum = 0;   // of its text and tags, to see it changed
        int chars = 0;      // its length in the buffer
    };
    std::string transcript_, name_, folder_;
    GtkWidget *root_ = nullptr, *title_ = nullptr, *info_ = nullptr, *commands_ = nullptr,
              *scroll_ = nullptr;
    GtkTextBuffer* buffer_ = nullptr;
    std::vector<Cmd> cmds_;
    std::string final_, cwd_, info2_, lastTestText_;
    int lastTest_ = -1;
    bool loaded_ = false, outputsLoaded_ = false, closed_ = false;
    std::vector<Part> shown_;   // what the buffer holds, part by part
    std::shared_ptr<bool> alive_ = std::make_shared<bool>(true);
    // The worker's side, under mutex_.
    std::mutex mutex_;
    std::unique_ptr<AgentEvidence::Reader> reader_;
    std::map<std::string, Loaded> outputs_;
    std::map<size_t, bool> wantFull_;
    bool updating_ = false, again_ = false, force_ = false, started_ = false;
    unsigned timer_ = 0;
    std::thread worker_;
    void work();
    void show(Shown s);
    void render();
    std::vector<Part> parts();
    void lastTestPart(Part& p);
    void write(std::vector<Part> parts);
    void insertRuns(int at, const std::vector<Run>& runs);
    static int tick(void*);
    static void onPressed(GtkGestureClick*, int, double, double, gpointer);
};
