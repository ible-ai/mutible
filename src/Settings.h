// Settings.h — pure C++. Mutible's settings file: parsing it, and resolving
// the colors each part of the window is drawn with.
//
// The file is plain `key = value` lines. Blank lines and lines starting with
// `#` are comments, and a value may be followed by a `# comment`. Keys are
// case-insensitive; if one appears twice the last wins. A bad line is
// reported with its line number and otherwise ignored, so one typo never
// throws away the rest of the file.
//
// Colors are #RGB, #RRGGBB or #RRGGBBAA. Opacity is a number from 0 to 1 or a
// percentage (80%). A surface's background color is drawn at its opacity
// (falling back to window.opacity), while text keeps its own alpha, so text
// stays solid over a see-through panel.
#pragma once
#include "AgentHarness.h"        // Choice, Kind
#include "AutoIndent.h"          // Preference
#include "SyntaxHighlighter.h"   // TokenStyle
#include "WrapIndent.h"
#include <algorithm>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

struct Rgba {
    uint8_t r = 0, g = 0, b = 0;
    double a = 1.0;              // 0 transparent … 1 opaque

    static Rgba hex(uint32_t rgb, double alpha = 1.0) {
        Rgba c;
        c.r = (rgb >> 16) & 0xFF; c.g = (rgb >> 8) & 0xFF; c.b = rgb & 0xFF;
        c.a = alpha;
        return c;
    }
    uint32_t rgb() const { return (uint32_t(r) << 16) | (uint32_t(g) << 8) | b; }
    bool operator==(const Rgba& o) const {
        return r == o.r && g == o.g && b == o.b && a == o.a;
    }
    bool operator!=(const Rgba& o) const { return !(*this == o); }
};

// The parts of the window with their own background and text color.
enum class Surface { Titlebar, Sidebar, Editor, Terminal, Browser, Statusbar };
constexpr int kSurfaceCount = 6;

// The panels and pages around the editor and the terminal whose text has a
// size the settings file can set (Settings::fontSize), each by a key of its
// own (Settings::fontSizeKey), with workbench.font-size under them all:
//   Tree       tree.font-size: the file tree.
//   Git        git.font-size: the Source Control panel, the pages it opens in
//              the editor's slot (the review of every change, a commit), and
//              Show Line History's box beside the gutter.
//   Search     search.font-size: Find in Folder (and Replace in Folder).
//   Agents     agents.font-size: the Agents panel with its usage forecast,
//              and the pages it opens in the editor's slot (a session's
//              Evidence, the commands and their output in their fixed-width
//              font included; what a session changed in a file).
//   Processes  processes.font-size: the Processes panel.
//   Problems   problems.font-size: the Problems list.
//   Palette    palette.font-size: the command palette, Quick Open, and the
//              lists drawn as it is (the theme picker).
//   Hints      hints.font-size: the shortcut hints panel, before the
//              editor's zoom scales it as it always has.
//   Statusbar  statusbar.font-size: the status bar.
//   Tabs       tabs.font-size: the editor's, the terminal's and the
//              browser's tab titles (the key it always was, which
//              tabsFontSize() still reads alone).
// The editor's and the terminal's text keep editor.font-size and
// terminal.font-size, and their zoom; a diff's lines shown in these pages
// keep the editor's size, or on the Mac the diff's own (an Evidence page's commands are the page's text,
// and follow agents.font-size). The size is the element's main text: its
// secondary text (captions, counts, dim lines, headings) stays relative to
// it, which is each port's work, as is its default when nothing is set.
enum class FontElement { Tree, Git, Search, Agents, Processes, Problems, Palette, Hints,
                         Statusbar, Tabs };
constexpr int kFontElementCount = 10;

enum class MarkdownColor { Heading, Link, Code, Quote, Done };
constexpr int kMarkdownColorCount = 5;

// The file tree's names colored by git status (tree.git-modified and the
// rest), in this order.
enum class TreeGitColor { Modified, Added, Untracked, Deleted, Ignored, Conflict };
constexpr int kTreeGitColorCount = 6;

// The colors a language server's semantic tokens add to the lexer's
// (syntax.class and the rest, in this order; a function takes
// syntax.function). Lsp::SemanticStyle says which token gets which.
enum class SemanticColor { Class, Variable, Parameter, Property, Constant };
constexpr int kSemanticColorCount = 5;

// A color value on one line of the settings file, in UTF-16 offsets.
struct ColorSpan {
    size_t start, length;
    Rgba color;
};

struct SettingsError {
    int line;                    // 1-based
    std::string message;
};

// A part of the window as a right click names it, and the settings keys that
// color it and size its text, for "Adjust Appearance…": the settings file
// opens at the first key and all of them are marked. Keys of its own come
// first, in the order they appear in defaultFileText (a panel drawn in
// another part's colors, as the Agents panel in the sidebar's, opens at its
// font size, before those colors), then the window.* keys it falls back to,
// then workbench.font-size when it has a font-size key.
struct AppearanceSurface {
    const char* id;                  // "tree", "editor", "terminal", ...
    const char* title;               // "File Tree", for menus
    std::vector<const char*> keys;
    bool placeholder;                // for views not built yet; kept out of menus
};

// A color theme: a color for everything the settings file can color. The
// settings file's `theme` key picks one (dark-modern, VS Code's own
// default, when unset), and a color set in the file wins over the theme's,
// as workbench.colorCustomizations do in VS Code. The themes are VS Code's
// own built-in ones, read off their theme files and mapped onto mutible's
// fewer keys: a surface's background and text, the seven syntax styles,
// the Markdown preview's colors, its code background, the ruler, the
// terminal's input line, the gutter's line numbers and the bracket match.
struct Theme {
    const char* id;              // "dark-modern", the value of the theme key
    const char* title;           // "Dark Modern", for menus
    bool dark;                   // dark backgrounds: the window's controls go dark too
    uint32_t background[kSurfaceCount], text[kSurfaceCount];   // indexed by Surface
    uint32_t syntax[kTokenStyleCount];   // by TokenStyle; [0] is unused (editor text)
    uint32_t markdown[kMarkdownColorCount];
    uint32_t codeBackground, ruler, terminalInput;
    uint32_t lineNumber, lineNumberActive, bracketMatch;
    // What VS Code's semantic token map gives the theme's classes,
    // variables, parameters, properties and constants (SemanticColor
    // order), read off the scopes each type probes.
    uint32_t semantic[kSemanticColorCount];
    // Bracket pairs by depth (VS Code's editorBracketHighlight.foreground1
    // to 3), then an unexpected closer's (drawn at 80%).
    uint32_t bracket[4];
};

// A value on one line of the settings file, in UTF-16 offsets.
struct ValueSpan {
    size_t start = 0, length = 0;
};

class Settings {
public:
    // Parse the file's text. Problems are appended to `errors` if given.
    static Settings parse(const std::string& text,
                          std::vector<SettingsError>* errors = nullptr);

    // The file written the first time settings are opened: every key, with
    // its default, commented out.
    static const char* defaultFileText();

    static bool parseColor(const std::string& s, Rgba& out);
    static bool parseOpacity(const std::string& s, double& out);
    static const char* surfaceName(Surface s);

    // Editing support for the settings file in the editor. findColor finds
    // the color value of a "key = #color" line, commented out or not.
    static bool findColor(const std::u16string& line, ColorSpan& out);
    // #RRGGBB, or #RRGGBBAA when not fully opaque. Uppercase.
    static std::string formatColor(const Rgba& c);
    // The line with its color replaced, and uncommented if it was a
    // commented-out setting ("# editor.text = #D4D4D4"), so a picked color
    // takes effect. Lines without a color come back unchanged.
    static std::u16string setColor(const std::u16string& line, const Rgba& c);
    // The value of a "key = value" line, commented out or not: the first word
    // after the '='. False for a line with no key or no value.
    static bool findValue(const std::u16string& line, ValueSpan& out);
    // The value of a "*.opacity = 0.8" line (or 80%), commented out or not.
    static bool findOpacity(const std::u16string& line, ValueSpan& out, double& value);
    // The line with its opacity replaced (as a percentage if it was written
    // as one, else a decimal with at most two places) and uncommented, as
    // setColor does. Lines without an opacity come back unchanged.
    static std::u16string setOpacity(const std::u16string& line, double value);

    // Every theme, in menu order (dark ones, then light ones), and one by id
    // (null for an unknown id).
    static const std::vector<Theme>& themes();
    static const Theme* findTheme(const std::string& id);
    // The settings text with `theme = id` in it: the line that sets the theme
    // changed, else the commented-out "# theme = ..." line uncommented, else a
    // new line after the file's opening comment. With commentColors, every
    // line that sets a color of its own (and so would cover the theme's) is
    // commented out too, so the theme shows whole; nothing else changes.
    static std::string withTheme(const std::string& text, const std::string& id,
                                 bool commentColors);
    // The settings text with `key = value` in it: the line that sets the key
    // changed (a comment after its value kept), else its commented-out line
    // uncommented, else a new line at the end. Nothing else changes.
    static std::string withValue(const std::string& text, const std::string& key,
                                 const std::string& value);
    // How many lines of the text set a color (uncommented), which a theme's
    // color would give way to.
    static int colorOverrides(const std::string& text);
    // Whether `key` (lowercase) takes a color: *.background, *.text,
    // syntax.*, markdown's colors, editor.ruler-color, the gutter's and the
    // bracket match's.
    static bool isColorKey(const std::string& key);

    // Every surface "Adjust Appearance…" knows, and one by id (or null).
    static const std::vector<AppearanceSurface>& appearanceSurfaces();
    static const AppearanceSurface* appearanceSurface(const std::string& id);
    // The 0-based line of the settings text that holds `key`: the last line
    // that sets it (the one that wins), else the first commented-out
    // "# key = ..." line. -1 when the key is nowhere in the text.
    static int findKeyLine(const std::string& text, const std::string& key);
    // The lines of defaultFileText for a surface's keys that `text` has
    // nowhere, not even commented out (a file written before those keys
    // existed), each with the comment lines just above it there, in the
    // default file's order and with a blank line between its sections. ""
    // when none are missing or the surface is unknown.
    static std::string missingSurfaceLines(const std::string& text, const std::string& surface);
    // What Adjust Settings adds at the end of `text` for `surface`: the
    // line break the text lacks at its end, a blank line, "# Added by
    // Adjust Settings: the <title> keys this file did not have yet.", then
    // missingSurfaceLines. "" when nothing is missing. The Mac builds the
    // same in EditorController+Settings.mm (appendSettingsLines:).
    static std::string adjustSettingsAddition(const std::string& text,
                                              const std::string& surface);
    // The 0-based lines of `text` holding a surface's keys (findKeyLine),
    // in the surface's key order, each line once: the line Adjust Settings
    // puts the caret on first, and every line it tints. Empty for an
    // unknown surface or a text with none of them.
    static std::vector<int> surfaceKeyLines(const std::string& text, const std::string& surface);

    // Black or white text, whichever reads better on a swatch of `c` drawn
    // over the editor background.
    Rgba contrastText(const Rgba& c) const;

    // The theme the file picks (dark-modern when it names none).
    const Theme& theme() const { return *theme_; }
    // Shows another theme without the file naming it (the theme picker's
    // preview, ThemePicker.h): every color the theme gives changes, and the
    // colors the file sets still win. `t` must be one of themes().
    void setTheme(const Theme& t) { theme_ = &t; }
    // Whether the editor's background, as resolved, is dark: the window's
    // own controls (scroll bars, menus in it, text fields) follow this.
    bool isDark() const;

    // A surface's background color with its opacity applied.
    Rgba background(Surface s) const;
    // surface.opacity, else window.opacity, else 1.
    double opacity(Surface s) const;
    // surface.text, else window.text, else the built-in default.
    Rgba text(Surface s) const;
    // Whether surface.text or window.text was given. The browser only
    // recolors its URL bar when asked, since that field follows the system.
    bool textIsSet(Surface s) const;

    Rgba syntax(TokenStyle s) const;          // Plain is the editor's text color
    // syntax.class, .variable, .parameter, .property and .constant: the
    // colors of names a language server's semantic tokens say what they are.
    Rgba semanticColor(SemanticColor c) const;
    // syntax.bracket-1 to 3 (i = 0 to 2, a bracket pair's color by depth in
    // turn) and syntax.bracket-unexpected (3).
    Rgba bracketColor(int i) const;
    Rgba markdown(MarkdownColor c) const;
    Rgba markdownCodeBackground() const;      // follows the editor's opacity
    // The terminal's input line draws no background of its own (it is part of
    // the panel), only its text, a little brighter than the output's.
    Rgba terminalInputText() const;
    // The terminal's cursor, opaque: the terminal's text color (no built-in
    // theme has a cursor color of its own), as the Mac's grid draws it; and
    // the character under a block cursor, in the terminal's background,
    // opaque. A renderer sets both: VTE's own default for an unset cursor
    // color with a set cursor text was the background, so no cursor showed
    // (linux/HANDOFF.md item 108).
    Rgba terminalCursor() const;
    Rgba terminalCursorText() const;

    bool blur() const { return blur_; }
    // window.dock-menu: Linux's recent folders in the dock icon's menu.
    bool dockMenu() const { return dockMenu_; }
    const std::string& material() const { return material_; }
    // False when anything behind the window can show through.
    bool windowIsOpaque() const;
    // The title bar is drawn by Mutible rather than the system: when any
    // titlebar key is set, or the window isn't opaque (a system title bar
    // would sit there as a solid strip).
    bool customTitlebar() const;

    // markdown.web-images: whether the Markdown preview fetches pictures
    // from https addresses (on by default). Off, they show their alt text.
    bool webImages() const { return webImages_; }
    // html.scripts: whether a page opened from an .html file runs its
    // scripts. ask (the default) shows the page with them off and asks;
    // on runs them, as Safari does; off never does.
    enum class HtmlScripts { Ask, On, Off };
    HtmlScripts htmlScripts() const { return htmlScripts_; }
    // markdown.math: whether the Markdown preview typesets math (on by
    // default, where tectonic is found). Off, formulas show as their TeX.
    bool math() const { return math_; }
    // markdown.mermaid: whether the Markdown preview draws ```mermaid
    // blocks (on by default, where mermaid-cli's mmdc is found). Off, they
    // show as their source.
    bool mermaid() const { return mermaid_; }
    // graphviz.preview: whether a .dot or .gv file opens as its picture (on,
    // the default) or as its source (off), the picture a Shift+Cmd+V away.
    bool graphvizPreview() const { return graphvizPreview_; }
    // graphviz.engine: what draws a Graphviz graph, in the page and in
    // Markdown's ```dot blocks. auto (the default) uses the dot command
    // when it is installed, else the pinned WebAssembly Graphviz once it is
    // downloaded; dot and wasm use only that one.
    enum class GraphvizEngine { Auto, Dot, Wasm };
    GraphvizEngine graphvizEngine() const { return graphvizEngine_; }
    // graphviz.show-hidden: whether a Graphviz picture draws its invisible
    // nodes and edges (style=invis), ghosted, so they can be selected and
    // connected (off, the default; View > Show Hidden Nodes and Edges
    // flips it for the running app). The file is never changed for it.
    bool graphvizShowHidden() const { return graphvizShowHidden_; }
    // markdown.max-width: the longest line of a rendered Markdown page, in
    // points of text at 100% zoom (kDefaultMarkdownMaxWidth, about GitHub's
    // article width at the preview's 15-point body); it grows with the
    // preview's zoom, and the page is centered in a wider pane. 0 (off)
    // lets lines run the whole width of the pane.
    static constexpr int kDefaultMarkdownMaxWidth = 840;
    int markdownMaxWidth() const { return markdownMaxWidth_; }

    // editor.keep-sorted-on-save: sort every keep-sorted block in a file
    // when it is saved (off by default).
    bool keepSortedOnSave() const { return keepSortedOnSave_; }
    // editor.organize-imports-on-save: Cmd+S first runs the file's language
    // servers' source.organizeImports action (Ruff's own where it runs), as
    // VS Code's editor.codeActionsOnSave does, before format.on-save; off by
    // default. Never on an auto-save.
    bool organizeImportsOnSave() const { return organizeImportsOnSave_; }
    // workbench.enable-preview: a file opened by a single click in the tree,
    // a search result or a code navigation goes in the window's preview tab,
    // which the next such file replaces (VS Code's
    // workbench.editor.enablePreview, on by default).
    bool enablePreview() const { return enablePreview_; }
    // workbench.enable-preview-from-quick-open: Quick Open (Cmd+P) opens in
    // the preview tab too (VS Code's enablePreviewFromQuickOpen, off).
    bool enablePreviewFromQuickOpen() const { return enablePreviewFromQuickOpen_; }
    // workbench.sidebar-icons: a row of icons at the top of the sidebar, one
    // per panel that takes its place (the file tree, Source Control, Agents,
    // and Processes), with their counts; on by default (the Mac and the GTK port).
    bool sidebarIcons() const { return sidebarIcons_; }
    // explorer.auto-reveal: when another tab comes on show, the file tree
    // opens its folders, selects its row and centers it unless it is in
    // view (VS Code's explorer.autoReveal, centered); on by default.
    bool explorerAutoReveal() const { return explorerAutoReveal_; }
    // editor.auto-save: off (the default), after-delay (each file with
    // unsaved changes is written once typing has paused for
    // editor.auto-save-delay milliseconds, 1000 by default, as VS Code's
    // files.autoSave afterDelay), or focus-change (written when the editor
    // loses the keyboard: another pane, another tab, another window or app).
    // Auto-saves never format and never sort keep-sorted blocks, and never
    // write over a file changed on disk since it was read.
    enum class AutoSave { Off, AfterDelay, FocusChange };
    AutoSave autoSave() const { return autoSave_; }
    int autoSaveDelay() const { return autoSaveDelay_; }
    // files.hot-exit (the Mac's, 2026-11-18): on-exit (the default) quits
    // without asking about unsaved changes, which are kept in the backups
    // and come back unsaved with their windows at the next launch, as VS
    // Code's files.hotExit onExit; off asks Save, Don't Save or Cancel at
    // quit, as before. Closing a tab or a window asks either way.
    enum class HotExit { Off, OnExit };
    HotExit hotExit() const { return hotExit_; }
    // window.on-launch (the Mac's, 2026-12-23, the owner's): what a launch
    // with nothing to open (the Dock, Finder, `open -a`) brings up. scratch
    // (the default) opens one window on a new temporary workspace, a folder
    // of its own under Application Support that the first Save asks a
    // place for (ScratchWorkspace.h); restore brings back every window
    // open at the last quit, as VS Code's window.restoreWindows all; last
    // only the window in front then. Whatever the value, a window with
    // unsaved changes in the backups comes back, and Request a Change's
    // restart brings back every window.
    enum class OnLaunch { Scratch, Restore, Last };
    OnLaunch onLaunch() const { return onLaunch_; }
    // editor.ruler: the columns a thin vertical line marks in the editor,
    // ascending ({100} by default; empty for off). editor.ruler-color is the
    // line's color.
    const std::vector<int>& rulers() const { return rulers_; }
    Rgba rulerColor() const;
    // editor.font-size: the editor's font in points (13 by default, 6 to
    // 72). Zooming (Cmd+= and Cmd+-) adds to it without touching the file.
    double editorFontSize() const { return editorFontSize_; }
    static constexpr double kMinFontSize = 6, kMaxFontSize = 72;
    // Whether the file sets editor.font-size (or terminal.font-size) at
    // all. The GTK port starts from the desktop's own size when it does
    // not, as it always did; the Mac uses the defaults.
    bool editorFontSizeSet() const { return editorFontSizeSet_; }
    // tabs.font-size, in points: set only when the file gives it; unset, the
    // platform's own size (Linux: the interface font, macOS: 12).
    bool tabsFontSizeSet() const { return tabsFontSizeSet_; }
    double tabsFontSize() const { return tabsFontSize_; }
    bool terminalFontSizeSet() const { return terminalFontSizeSet_; }
    // The size of an element's text, in points (FontElement): its own key
    // when the file sets it, else workbench.font-size when the file sets
    // that, else `platformDefault`, the port's own tuned size for it. Each
    // key takes 6 to 72, or auto (the same as leaving it out).
    double fontSize(FontElement e, double platformDefault) const;
    // Whether the file gives the element a size, by its own key or by
    // workbench.font-size; unset, a port may keep following the desktop's
    // font, as the GTK port's tab titles do.
    bool fontSizeSet(FontElement e) const;
    // The element's key, "tree.font-size", for the docs and Adjust Settings.
    static const char* fontSizeKey(FontElement e);
    // editor.line-numbers: the gutter beside the editor with each line's
    // number (on, the default), none (off), or numbers counted from the
    // caret's line, which shows its own (relative, as VS Code's).
    enum class LineNumbers { Off, On, Relative };
    LineNumbers lineNumbers() const { return lineNumbers_; }
    // editor.word-wrap: long lines wrap at the pane's edge (on, the
    // default), or run on past it with a horizontal scroll bar (off).
    bool wordWrap() const { return wordWrap_; }
    // editor.wrapping-indent: where a wrapped line's continuation starts
    // (WrapIndent.h): same (the default, as VS Code's editor.wrappingIndent),
    // indent, or none.
    WrapIndent::Mode wrappingIndent() const { return wrappingIndent_; }
    // editor.tab-size (1 to 16), editor.insert-spaces and
    // editor.detect-indentation, each also for one language's files as
    // editor.tab-size.<language or extension> (typescript, py; the names
    // are AutoIndent::settingNames): what they ask of `filename`'s
    // indentation, for AutoIndent::resolve. Nothing set gives detect's
    // answer back.
    AutoIndent::Preference indentFor(const std::string& filename) const;
    // editor.auto-close: brackets and quotes close as they are typed, are
    // typed over and deleted in pairs, by VS Code's rules for the file's
    // language (AutoClose; on, the default, as VS Code's
    // editor.autoClosingBrackets and autoClosingQuotes "languageDefined").
    bool autoClose() const { return autoClose_; }
    // editor.session-host: each document's text, version and undo history
    // belong to the in-process session host (SESSION-DESIGN.md stage 4b;
    // SessionLink.h on the Mac), the editor's storage its mirror. Off, the
    // default for now, the Mac's editor owns them as before. True for
    // `headless` too, which the Mac takes as `on` for now.
    bool sessionHost() const { return sessionHostMode_ != SessionHostMode::Off; }
    // Its three values. `headless` (stage 6): the host is a `mutible host`
    // process of the folder's own, found or started and attached to over
    // its socket (the GTK port's SessionLink.h); off and on both mean the
    // in-process host on Linux, whose editor always uses one.
    enum class SessionHostMode { Off, On, Headless };
    SessionHostMode sessionHostMode() const { return sessionHostMode_; }
    bool sessionHostHeadless() const { return sessionHostMode_ == SessionHostMode::Headless; }
    // editor.session-web-idle-minutes: how long a browser's view of the
    // session (SessionWeb.h) stays open with nothing from its browser, in
    // minutes (fractions allowed); 0 for ever. 60 by default.
    double sessionWebIdleMinutes() const { return sessionWebIdleMinutes_; }
    static constexpr double kMaxSessionWebIdleMinutes = 10080;   // a week
    // editor.large-file-optimizations: a file over LargeFile's thresholds
    // (VS Code's: 20 MB or 300,000 lines) opens without highlighting,
    // folding, bracket matching or a language server (on, the default, as
    // VS Code's editor.largeFileOptimizations).
    bool largeFileOptimizations() const { return largeFileOptimizations_; }
    // editor.inlay-hints: what a language server says between the words
    // (a variable's type, a parameter's name) drawn in the text without
    // being part of it, VS Code's editor.inlayHints.enabled: on (the
    // default), off, on-unless-pressed (hidden while Control and Option are
    // held down) or off-unless-pressed (shown only then). VS Code's
    // spellings onUnlessPressed and offUnlessPressed are taken too.
    // editor.inlay-hint-color and editor.inlay-hint-background color them,
    // VS Code's editorInlayHint.foreground and .background unless set.
    enum class InlayHints { On, Off, OnUnlessPressed, OffUnlessPressed };
    InlayHints inlayHintsMode() const { return inlayHints_; }
    // Whether hints can show at all (any mode but off).
    bool inlayHints() const { return inlayHints_ != InlayHints::Off; }
    // Whether they show in `mode`, with Control+Option held down or not.
    static bool inlayHintsShown(InlayHints mode, bool pressed);
    // editor.inlay-hint-parameter-names: whether a parameter's name before
    // an argument (side="BUY") shows too. Off by default (the owner's call,
    // 2026-11-14): those labels lengthen calls the most, and no formatter
    // can count them, since they are not in the file.
    bool inlayHintParameterNames() const { return inlayHintParameterNames_; }
    // editor.git-gutter: change bars beside the line numbers of a file git
    // tracks (QuickDiff.h; on, the default, as VS Code's scm.diffDecorations
    // "all"). editor.git-added, editor.git-modified and editor.git-deleted
    // (kind 0, 1, 2) color them, VS Code's editorGutter.*Background unless
    // set, dark or light with the theme.
    bool gitGutter() const { return gitGutter_; }
    Rgba gitGutterColor(int kind) const;
    Rgba inlayHintColor() const;
    Rgba inlayHintBackground() const;
    // editor.spell-check: misspelled words in prose marked with a dotted
    // underline, from the system's checker (SpellCheck.h): off, prose-only
    // (the default: Markdown, LaTeX, and commit messages), or on (comments,
    // docstrings, sentence-like strings, and plain text too).
    // editor.spell-check-color colors the underline, VS Code's
    // editorInfo.foreground unless set, dark or light with the theme.
    enum class SpellCheck { Off, ProseOnly, On };
    SpellCheck spellCheck() const { return spellCheck_; }
    Rgba spellCheckColor() const;
    // editor.merge-current and editor.merge-incoming: the lines of a merge
    // conflict's current side (ours, after "<<<<<<<") and incoming side
    // (theirs, before ">>>>>>>"), in the editor and on the review page,
    // VS Code's merge.currentContentBackground and
    // merge.incomingContentBackground in every theme unless set. The
    // markers' lines and the Keep buttons take the same color more
    // strongly, as VS Code's merge.*HeaderBackground.
    Rgba mergeCurrentColor() const;
    Rgba mergeIncomingColor() const;
    // editor.semantic-highlighting: a language server that names what each
    // word is (semantic tokens) colors it so, over the lexer's colors (on,
    // the default, as VS Code's editor.semanticHighlighting.enabled with a
    // built-in theme).
    bool semanticHighlighting() const { return semanticHighlighting_; }
    // editor.bracket-pair-colorization: brackets in code colored by depth
    // (BracketPairs.h; on, the default, as VS Code's
    // editor.bracketPairColorization.enabled).
    bool bracketPairColorization() const { return bracketPairColorization_; }
    // The gutter's background: editor.gutter-background, else the editor's
    // own; editor.opacity applies to either.
    Rgba gutterBackground() const;
    // editor.line-number-color and editor.line-number-active-color (the
    // number of the caret's line), from the theme unless set.
    Rgba lineNumberColor() const;
    Rgba lineNumberActiveColor() const;
    // editor.bracket-match: the box drawn around the bracket beside the
    // caret and its partner (filled with the same color, faintly).
    Rgba bracketMatchColor() const;
    // tree.git-modified, tree.git-added, tree.git-untracked,
    // tree.git-deleted, tree.git-ignored and tree.git-conflict: a tree
    // row's name in a git folder, by its status (Git::Decoration). Unset,
    // VS Code's gitDecoration.* colors, its dark ones in a dark theme and
    // its light ones in a light theme (no built-in theme sets its own).
    Rgba treeGitColor(TreeGitColor c) const;

    // The terminal. terminal.mode: grid (the default) makes each new
    // terminal a real one, the cell grid with zsh's own line editor, prompt
    // and key bindings; line is the older log with an input line below it,
    // kept for a release as a fallback. A change applies to terminals opened
    // after it. terminal.scrollback: lines kept above a grid terminal's
    // screen (10000 by default, 0 for none, at most 100000).
    // terminal.option-as-meta: Option sends ESC before the key, for the
    // shell's Meta bindings (true by default); false lets Option type the
    // characters the keyboard layout puts on it (@ { | on many European
    // layouts) and dead keys. terminal.font-size: the terminal's font in
    // points (12 by default, 6 to 72); the editor's zoom adds to it too.
    bool terminalLineMode() const { return terminalLineMode_; }
    double terminalFontSize() const { return terminalFontSize_; }
    int terminalScrollback() const { return terminalScrollback_; }
    bool terminalOptionAsMeta() const { return terminalOptionAsMeta_; }
    // terminal.mac-style-keys (Linux only, false by default): for a
    // Mac-style remapper (Toshy, Kinto), which sends the key beside the
    // space bar, the Mac's Cmd, as Ctrl and the physical Ctrl as Super.
    // While the terminal has the keyboard, Ctrl keys are mutible's, as Cmd
    // keys are in the Mac's Terminal, and Super keys go to the program as
    // their Ctrl key (Commands::linuxMacStyleKey).
    bool terminalMacStyleKeys() const { return terminalMacStyleKeys_; }
    // terminal.activate-venv: a new terminal starts with the folder's Python
    // environment active, as VS Code's shellStartup activation does: its
    // bin first on PATH, VIRTUAL_ENV set, its name before the prompt and a
    // deactivate function (true by default). Nothing of the environment's
    // is run to do it; the folder's own .venv waits for the same yes the
    // language servers wait for.
    bool terminalActivateVenv() const { return terminalActivateVenv_; }
    // terminal.close-on-exit: `exit`, or Ctrl+D at an empty prompt, closes
    // the terminal (on, the default, as Terminal.app, VS Code and Zed do);
    // off leaves it saying "Process exited" until Return starts a new
    // shell. A shell killed by a signal never closes its terminal
    // (TerminalExit.h). The Mac's terminals and the GTK port's.
    bool terminalCloseOnExit() const { return terminalCloseOnExit_; }
    // terminal.multiline-paste-warning: auto (the default), always or
    // never; when a paste of several lines asks first
    // (TerminalScreen::checkPaste, VS Code's enableMultiLinePasteWarning).
    const std::string& terminalPasteWarning() const { return terminalPasteWarning_; }
    // terminal.cursor-style: block (the default), bar or underline, the grid
    // terminal's cursor until a program asks for a shape of its own
    // (DECSCUSR), as VS Code's terminal.integrated.cursorStyle.
    const std::string& terminalCursorStyle() const { return terminalCursorStyle_; }

    // search.use-ignore-files: Find in Folder, Replace in Folder, the TODO
    // list and Quick Open leave out what the folder's .gitignore and .ignore
    // files ignore (true by default, VS Code's search.useIgnoreFiles).
    bool searchUseIgnoreFiles() const { return searchUseIgnoreFiles_; }
    // search.quick-open-spotlight: Quick Open (Cmd+P) lists, under the folder's
    // own files, files elsewhere on the Mac whose names match, found by
    // Spotlight (QuickOpenElsewhere.h); on by default, macOS only.
    bool searchQuickOpenSpotlight() const { return searchQuickOpenSpotlight_; }

    // Language servers. lsp.enabled turns the whole client on or off (on by
    // default). lsp.<server> names the command for one server key (cpp,
    // python, go, rust, typescript; latex, markdown, toml and shell, which
    // run only when installed; or a name of the user's own): a whole command
    // line, arguments and all, unlike every other value. "" when the file
    // names none, so the built-in search applies.
    bool lspEnabled() const { return lspEnabled_; }
    std::string lspCommand(const std::string& server) const;
    // lsp.<server> = off (or none, false): leave that language alone.
    // lsp.<server>.also is a second server beside the main one, read the
    // same way with "<server>.also" ("" for unset or auto: the built-in
    // rule, Lsp::defaultAlsoCommand).
    bool lspOff(const std::string& server) const;
    // The built-in server keys, each documented with its default command.
    static const std::vector<std::string>& lspServers();
    // lsp.<server>.extensions: the files a server handles, by extension
    // (lowercase, no dot), for a server of the user's own (lsp.yaml =
    // yaml-language-server --stdio with lsp.yaml.extensions = yaml yml), or
    // more files for a built-in one. A name of the user's own needs both
    // lines; the file says so on the line that has only one.
    const std::map<std::string, std::vector<std::string>>& lspExtensions() const {
        return lspExtensions_;
    }
    // Every server key the settings name besides the built-in ones, sorted.
    std::vector<std::string> lspCustomServers() const;
    // lsp.idle-minutes: a window's language servers stop once it has gone
    // unused this long, and start again when it is used (Lsp::idleVerdict);
    // fractions allowed, 0 never. 15 by default. lsp.<server>.idle-minutes
    // sets one server's (a second server, "python.also", follows its
    // language's). rust and cpp are 0 unless their own line says otherwise:
    // rust-analyzer and clangd take minutes to index a large project again.
    double lspIdleMinutes(const std::string& server) const;
    // lsp.share-servers: windows on folders of one repository share a
    // server process where they can (Lsp::shareKey). On by default.
    bool lspShareServers() const { return lspShareServers_; }
    static constexpr double kMaxLspIdleMinutes = 10080;   // a week
    // python.interpreter: the Python the Python language server analyses
    // with, for folders that have not chosen their own (Select Python
    // Interpreter). A path, which may hold spaces; "" (or auto) lets
    // Mutible pick: the folder's .venv, venv or env, then $VIRTUAL_ENV,
    // then the server's own choice.
    const std::string& pythonInterpreter() const { return pythonInterpreter_; }

    // Run File (Shift+Cmd+Return). run.terminal = new runs each file in a new
    // terminal; current (the default) types the command into the terminal on
    // show. run.<language> is a command template for a language, a whole
    // command line like lsp.<server> (see RunFile.h for its placeholders);
    // off leaves a language without one.
    bool runInNewTerminal() const { return runInNewTerminal_; }
    // The template for a file extension (lowercase, no dot): run.<extension>,
    // else run.<its language>, else the built-in default. "" when there is
    // none or it is off.
    std::string runTemplate(const std::string& extension) const;
    // The language an extension's run command is listed under: python for
    // py, sh for bash, and so on; the extension itself otherwise.
    static std::string runLanguage(const std::string& extension);
    // The ▶ beside each test (Runnables.h): test.<language> (python, go,
    // rust, js) as written, a command template or off; "" when the file
    // does not set it, so the built-in one applies.
    std::string testTemplate(const std::string& language) const;
    // Format Document. format.<lang> (python, cpp, go, rust, shell; see
    // Formatter.h) is a whole command line like lsp.*, "" when the file
    // names none, so the project's configuration and then Google's style
    // apply. format.on-save formats before Cmd+S writes the file: false
    // (the default), true (whatever Format Document would run), or project
    // (only a formatter the project configures or format.<lang> names,
    // Formatter::projectChose; what the offer after Cmd+S writes).
    std::string formatCommand(const std::string& lang) const;
    enum class FormatOnSave { Off, On, Project };
    FormatOnSave formatOnSaveMode() const { return formatOnSave_; }
    bool formatOnSave() const { return formatOnSave_ != FormatOnSave::Off; }
    // Request a Change to mutible (macOS). develop.command is the agent
    // command line the request is handed to, a whole command line like
    // lsp.* (the harness's program when unset: "claude", or "agy" with
    // agent.harness = antigravity). develop.source is mutible's source
    // folder, a path that may hold spaces (a leading ~ is the GUI's to
    // expand); "" lets mutible find it (the folder its own build is in,
    // else its own clone in Application Support, made on first use).
    std::string developCommand() const {
        return developCommand_.empty() ? AgentHarness::defaultProgram(agentHarness_)
                                       : developCommand_;
    }
    const std::string& developSource() const { return developSource_; }
    // The inline agent (Cmd+I, macOS) and New Agent Task. agent.command is
    // the agent's command line, a whole command line like lsp.* (the
    // harness's program when unset): print mode is added to it for an
    // answer in the bar, and it runs as written, with the request, for a
    // task handed to a terminal.
    std::string agentCommand() const {
        return agentCommand_.empty() ? AgentHarness::defaultProgram(agentHarness_)
                                     : agentCommand_;
    }
    // agent.harness: which agent CLI those commands are (AgentHarness.h):
    // auto (the default) goes by agent.command's program, claude or
    // antigravity say so whatever the command is called.
    AgentHarness::Choice agentHarness() const { return agentHarness_; }
    AgentHarness::Kind agentKind() const {
        return AgentHarness::resolve(agentHarness_, agentCommand());
    }
    AgentHarness::Kind developKind() const {
        return AgentHarness::resolve(agentHarness_, developCommand());
    }
    // The program agent.command runs (AgentHarness::programPath for
    // agentKind()): a full path or ~/ as written, without its arguments;
    // the harness's default program when unset. What runs the tool's own
    // subcommands (agy's `usage --json`) takes it from here.
    std::string agentProgramPath() const {
        return AgentHarness::programPath(agentKind(), agentCommand());
    }
    // The configured programs' base names a terminal is seen to run `kind`
    // by, beside its default name (AgentHarness::startsAgent): agent.command's
    // when agentKind() is kind, develop.command's when developKind() is.
    std::vector<std::string> agentProgramNames(AgentHarness::Kind kind) const {
        std::vector<std::string> out;
        auto add = [&](const std::string &n) {
            if (!n.empty() && std::find(out.begin(), out.end(), n) == out.end()) out.push_back(n);
        };
        if (agentKind() == kind) add(AgentHarness::programName(kind, agentCommand()));
        if (developKind() == kind) add(AgentHarness::programName(kind, developCommand()));
        return out;
    }
    // agent.antigravity-home: the folder Antigravity keeps its data in
    // (agy's --gemini_dir), as written ("" when unset or auto, which is
    // ~/.gemini). antigravityHome(home) resolves it (a leading ~ is `home`);
    // its antigravity-cli folder (sessions, settings.json) and
    // config/hooks.json are derived from that.
    const std::string& antigravityHomeSetting() const { return antigravityHome_; }
    std::string antigravityHome(const std::string& home) const {
        return AgentHarness::antigravityHome(antigravityHome_, home);
    }
    // agent.ide-link: whether each window offers Claude Code the IDE link
    // (`/ide`: the selection, diagnostics, files opened and diffs offered
    // in the window). Off by default.
    bool ideLink() const { return ideLink_; }
    // agent.conversation-sandbox: whether the Antigravity conversation pane
    // runs its agent in the agent's sandbox (`agy acp --sandbox`,
    // AgentHarness::acpSandboxArguments). Off by default (the owner's
    // decision, 2026-12-21); read each time the pane starts its agent.
    bool conversationSandbox() const { return conversationSandbox_; }
    // agent.conversation-idle-minutes: the conversation pane's agent is
    // stopped once the pane has had nothing to do for this long (no turn
    // running, no request or message waiting: Acp::idleVerdict), and starts
    // again, going on with the conversation, at the next message. Fractions
    // allowed, 0 never. 30 by default: an idle `agy acp` 1.6.1 held about
    // 130 MB (its footprint; 210 MB resident) and starts again in about a
    // second.
    double conversationIdleMinutes() const { return conversationIdleMinutes_; }
    static constexpr double kMaxConversationIdleMinutes = 10080;   // a week
    // control.page-any-origin: whether agents may read the text, console
    // and pictures of any page in the browser pane (`mutible page`), not
    // only local ones (off by default; PageCheck.h).
    bool pageAnyOrigin() const { return pageAnyOrigin_; }
    // browser.bookmarks: the folder of web bookmarks (.url files) that
    // `mutible https://...` opens its browser window on and Save Page as
    // Bookmark writes to, as written in the file ("~" not expanded); empty
    // for the default, ~/Bookmarks (WebBookmark.h).
    const std::string& browserBookmarks() const { return browserBookmarks_; }
    // browser.open-in: where web addresses open, as written (WebOpenIn.h
    // reads it); empty for the browser pane ("mutible").
    const std::string& browserOpenIn() const { return browserOpenIn_; }
    // browser.open-in.drive: whether the browser browser.open-in names is
    // driven through its AppleScript dictionary (WebDrive.h): Auto for the
    // Chromium family by bundle id, On for any app as one of them, Off for
    // a plain open of every address.
    enum class BrowserDrive { Auto, On, Off };
    BrowserDrive browserDrive() const { return browserDrive_; }
    // browser.open-in.place: where a window the driven browser opens for a
    // workspace goes; Beside puts it beside mutible's window (WebDrive.h).
    enum class BrowserPlace { Off, Beside };
    BrowserPlace browserPlace() const { return browserPlace_; }
    // control.page-input: whether `mutible page --paste` may type Cmd+A and
    // Cmd+V into the field the user clicked into on the agent page (off by
    // default; PageCheck.h).
    bool pageInput() const { return pageInput_; }
    static const std::vector<std::string>& formatLanguages();
    // git.autofetch: fetch the folder's repository in the background, as
    // VS Code's git.autofetch (off by default); git.autofetch-period, the
    // seconds between fetches (180, VS Code's default and the least, to
    // 86400). See GitUi::autoFetchDue.
    bool gitAutoFetch() const { return gitAutoFetch_; }
    int gitAutoFetchPeriod() const { return gitAutoFetchPeriod_; }

    // Every key with one value of its own, from the key table (Settings.cpp),
    // in table order: "window.opacity", "theme", "editor.ruler", ... The
    // families matched by prefix (surfaces' .background, .text and
    // .opacity, syntax.*, markdown.*, lsp.*, run.*, test.*, format.*) are not in it.
    static std::vector<std::string> tableKeys();

private:
    const Theme* theme_ = findTheme("dark-modern");
    struct SurfaceSettings {
        std::optional<Rgba> background, text;
        std::optional<double> opacity;
    };
    SurfaceSettings surfaces_[kSurfaceCount];
    std::optional<double> windowOpacity_;
    std::optional<Rgba> windowText_;
    bool blur_ = false;
    bool dockMenu_ = true;
    std::string material_ = "under-window";
    std::optional<Rgba> syntax_[kTokenStyleCount];
    std::optional<Rgba> markdown_[kMarkdownColorCount];
    bool titlebarKeySet_ = false;
    bool lspEnabled_ = true;
    bool lspShareServers_ = true;
    bool webImages_ = true;
    HtmlScripts htmlScripts_ = HtmlScripts::Ask;
    bool math_ = true;
    bool mermaid_ = true;
    bool graphvizPreview_ = true;
    GraphvizEngine graphvizEngine_ = GraphvizEngine::Auto;
    bool graphvizShowHidden_ = false;
    int markdownMaxWidth_ = kDefaultMarkdownMaxWidth;
    bool ideLink_ = false;
    bool conversationSandbox_ = false;
    double conversationIdleMinutes_ = 30;
    bool keepSortedOnSave_ = false;
    bool organizeImportsOnSave_ = false;
    bool enablePreview_ = true;
    bool enablePreviewFromQuickOpen_ = false;
    bool sidebarIcons_ = true;
    bool explorerAutoReveal_ = true;
    bool gitAutoFetch_ = false;
    int gitAutoFetchPeriod_ = 180;
    AutoSave autoSave_ = AutoSave::Off;
    int autoSaveDelay_ = 1000;
    HotExit hotExit_ = HotExit::OnExit;
    OnLaunch onLaunch_ = OnLaunch::Scratch;
    std::vector<int> rulers_ = {100};
    std::optional<Rgba> rulerColor_;
    double editorFontSize_ = 13;
    bool editorFontSizeSet_ = false, terminalFontSizeSet_ = false;
    bool tabsFontSizeSet_ = false;
    double tabsFontSize_ = 12;
    // workbench.font-size and each FontElement's own key but Tabs, which
    // keeps tabsFontSize_ (by FontElement, so [Tabs] stays empty).
    std::optional<double> workbenchFontSize_;
    std::optional<double> fontSizes_[kFontElementCount];
    LineNumbers lineNumbers_ = LineNumbers::On;
    bool wordWrap_ = true;
    WrapIndent::Mode wrappingIndent_ = WrapIndent::Mode::Same;
    AutoIndent::Preference::Layer indent_;
    std::map<std::string, AutoIndent::Preference::Layer> indentOf_;   // by language or extension
    bool autoClose_ = true;
    SessionHostMode sessionHostMode_ = SessionHostMode::Off;
    double sessionWebIdleMinutes_ = 60;
    InlayHints inlayHints_ = InlayHints::On;
    bool inlayHintParameterNames_ = false;
    std::optional<Rgba> inlayHintColor_, inlayHintBackground_;
    SpellCheck spellCheck_ = SpellCheck::ProseOnly;
    std::optional<Rgba> spellCheckColor_;
    std::optional<Rgba> mergeCurrent_, mergeIncoming_;
    bool gitGutter_ = true;
    std::optional<Rgba> gitGutterColor_[3];
    bool largeFileOptimizations_ = true;
    bool semanticHighlighting_ = true;
    std::optional<Rgba> semantic_[kSemanticColorCount];
    bool bracketPairColorization_ = true;
    std::optional<Rgba> bracket_[4];
    std::optional<Rgba> gutterBackground_, lineNumberColor_, lineNumberActiveColor_,
        bracketMatchColor_;
    std::optional<Rgba> treeGit_[kTreeGitColorCount];
    bool terminalLineMode_ = false;
    int terminalScrollback_ = 10000;
    double terminalFontSize_ = 12;
    bool terminalOptionAsMeta_ = true;
    bool terminalMacStyleKeys_ = false;
    bool terminalActivateVenv_ = true;
    bool terminalCloseOnExit_ = true;
    std::string terminalPasteWarning_ = "auto";
    std::string terminalCursorStyle_ = "block";
    bool searchUseIgnoreFiles_ = true;
    bool searchQuickOpenSpotlight_ = true;
    std::map<std::string, std::string> lspCommands_;
    std::map<std::string, std::vector<std::string>> lspExtensions_;
    double lspIdleMinutes_ = 15;
    std::map<std::string, double> lspIdleMinutesOf_;   // lsp.<server>.idle-minutes
    bool runInNewTerminal_ = false;
    std::map<std::string, std::string> runCommands_;
    std::map<std::string, std::string> testCommands_;
    std::map<std::string, std::string> formatCommands_;
    FormatOnSave formatOnSave_ = FormatOnSave::Off;
    std::string pythonInterpreter_;
    std::string developCommand_;
    std::string developSource_;
    std::string agentCommand_;
    AgentHarness::Choice agentHarness_ = AgentHarness::Choice::Auto;
    std::string antigravityHome_;
    bool pageAnyOrigin_ = false;
    std::string browserBookmarks_;
    std::string browserOpenIn_;
    BrowserDrive browserDrive_ = BrowserDrive::Auto;
    BrowserPlace browserPlace_ = BrowserPlace::Off;
    bool pageInput_ = false;

    bool apply(const std::string& key, const std::string& value,
               std::string& error);

    // The key table: one row per key with one value of its own, saying how
    // its value is read from the line and how it is applied. A new setting
    // of that kind is a row here (plus its default in defaultFileText, which
    // settings:key-table checks), not another branch in apply().
    enum class ValueKind {
        Word,          // one word; anything after it must be a comment
        CommandLine,   // to the end of the line or a " #" outside quotes
        Path,          // to the end of the line or a " #"; may be empty
    };
    struct KeyRule {
        const char* key;
        ValueKind value;
        bool color;    // its value is a color (isColorKey, the swatches)
        bool (*apply)(Settings& s, const std::string& value, std::string& error);
    };
    static const std::vector<KeyRule>& keyTable();
    static const KeyRule* findKeyRule(const std::string& key);
};
