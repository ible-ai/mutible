// IndentSettingsSuite.mm — `make guitest SUITES=indent_settings`: the
// indentation settings (editor.tab-size, editor.insert-spaces and
// editor.detect-indentation, and each for one language, through
// Settings::indentFor and AutoIndent::resolve) reaching the editor's
// Return and Tab through the text view's own command path, as a key press
// does: 2 for TypeScript leaves Python at 4; a file indented by 4 keeps 4
// until detection is off, which the next key follows without reopening
// the file; tabs for every file, at one caret and at several.
#import "Harness.h"
#import "EditingCommands.h"
#import "EditorController.h"
#import "Lsp.h"   // CodeTextView
#import "MultiCaretView.h"

namespace {

CodeTextView *Editor(EditorController *c) { return [c valueForKey:@"textView"]; }

// A command as a key press sends it (Return, Tab), in its own undo group.
void Press(NSTextView *tv, SEL command) {
    MCGuiUndoGroup(tv.undoManager, ^{ [tv doCommandBySelector:command]; });
}

// The text with "|" at the caret.
NSString *WithCaret(NSTextView *tv) {
    NSString *s = tv.string;
    const NSUInteger caret = tv.selectedRange.location;
    return [NSString stringWithFormat:@"%@|%@", [s substringToIndex:caret],
                                      [s substringFromIndex:caret]];
}

}  // namespace

MC_GUI_SUITE(indent_settings) {
    __block EditorController *c = nil;
    __block CodeTextView *tv = nil;
    NSString *ts = MCGuiProjectFile(@"indent_settings.ts");
    NSString *ts4 = MCGuiProjectFile(@"indent_settings_four.ts");
    NSString *py = MCGuiProjectFile(@"indent_settings.py");
    NSString *cfile = MCGuiProjectFile(@"indent_settings.c");
    NSString *base = @"lsp.enabled = false\n";
    NSString *ts2 = [base stringByAppendingString:@"editor.tab-size.typescript = 2\n"];
    // The caret after "y();" in the file indented by 4, 8 spaces deep.
    void (^afterCall)(void) = ^{
        GCHECK([c showFile:ts4]);
        tv.selectedRange = NSMakeRange([tv.string rangeOfString:@"y();"].location + 4, 0);
    };

    MCGuiStep(@"TypeScript, Python and C files with no indentation, and one by 4", ^{
        MCGuiWriteFile(ts, @"function f() {");
        MCGuiWriteFile(ts4, @"function g() {\n    if (x) {\n        y();\n    }\n}\n");
        MCGuiWriteFile(py, @"def f():");
        MCGuiWriteFile(cfile, @"a\nb");
        MCGuiSetSettings(ts2);
        c = MCGuiController();
        tv = Editor(c);
        [c focusEditor:nil];
    });

    MCGuiStep(@"editor.tab-size.typescript = 2: Return after { indents by 2, Tab by 2 more", ^{
        GCHECK([c showFile:ts]);
        tv.selectedRange = NSMakeRange(tv.string.length, 0);
        Press(tv, @selector(insertNewline:));
        MCGuiNote(@"after Return: %@", WithCaret(tv));
        GCHECK([WithCaret(tv) hasPrefix:@"function f() {\n  |"]);
        Press(tv, @selector(insertTab:));
        GCHECK([WithCaret(tv) hasPrefix:@"function f() {\n    |"]);
    });

    MCGuiStep(@"and Python stays at 4", ^{
        GCHECK([c showFile:py]);
        tv.selectedRange = NSMakeRange(tv.string.length, 0);
        Press(tv, @selector(insertNewline:));
        MCGuiNote(@"after Return: %@", WithCaret(tv));
        GCHECK_EQ_STR(WithCaret(tv), @"def f():\n    |");
    });

    MCGuiStep(@"a TypeScript file indented by 4 keeps 4 while detection is on", ^{
        afterCall();
        Press(tv, @selector(insertNewline:));
        Press(tv, @selector(insertTab:));
        MCGuiNote(@"after Return and Tab: %@", WithCaret(tv));
        GCHECK([WithCaret(tv) containsString:@"y();\n            |\n"]);   // 8 + 4
        [tv.undoManager undo];
        [tv.undoManager undo];
    });

    MCGuiStep(@"editor.detect-indentation.typescript = false: the next Tab is 2", ^{
        MCGuiSetSettings([ts2 stringByAppendingString:@"editor.detect-indentation.typescript = false\n"]);
        afterCall();
        Press(tv, @selector(insertNewline:));
        Press(tv, @selector(insertTab:));
        MCGuiNote(@"after Return and Tab: %@", WithCaret(tv));
        GCHECK([WithCaret(tv) containsString:@"y();\n          |\n"]);   // 8 + 2
        [tv.undoManager undo];
        [tv.undoManager undo];
    });

    MCGuiStep(@"editor.insert-spaces = false: Tab in C is a tab, at several carets too", ^{
        MCGuiSetSettings([base stringByAppendingString:@"editor.insert-spaces = false\n"]);
        GCHECK([c showFile:cfile]);
        [tv.multiCarets setCaretRanges:@[ [NSValue valueWithRange:NSMakeRange(0, 0)],
                                          [NSValue valueWithRange:NSMakeRange(2, 0)] ]];
        Press(tv, @selector(insertTab:));
        GCHECK_EQ_STR(tv.string, @"\ta\n\tb");
        [tv.multiCarets clear];
        [tv.undoManager undo];
        GCHECK_EQ_STR(tv.string, @"a\nb");
    });

    MCGuiStep(@"without the setting, several carets in C get 4 spaces", ^{
        MCGuiSetSettings(base);
        [tv.multiCarets setCaretRanges:@[ [NSValue valueWithRange:NSMakeRange(0, 0)],
                                          [NSValue valueWithRange:NSMakeRange(2, 0)] ]];
        Press(tv, @selector(insertTab:));
        GCHECK_EQ_STR(tv.string, @"    a\n    b");
        [tv.multiCarets clear];
    });

    MCGuiStep(@"undo everything and save, so no question is left open", ^{
        for (NSString *path in @[ ts, ts4, py, cfile ]) {
            GCHECK([c showFile:path]);
            while (tv.undoManager.canUndo) [tv.undoManager undo];
            [c saveCurrentFile:nil];
        }
    });
}
