// PaletteSuite.mm — `make guitest SUITES=palette`: the palette over the
// window. Shift+Cmd+P lists the menu's commands with their keys, a fuzzy
// query ranks word starts first, Return runs the command and puts the
// keyboard back, and the command comes first next time; a command's
// other names find it ("keymap" Keyboard Shortcuts…); Cmd+P lists the
// folder's files and opens one, the keyboard in its text even when the
// tree had it (and Go to Symbol from the tree too); Ctrl+G goes to a line
// and column; Esc
// changes nothing; deleting the ">" turns commands into files. Round 13:
// a file an agent wrote since the last listing is found, Return waiting
// for the folder to be read again when it comes first; one written while
// the palette is open shows in it; and an ignored file opened lately is
// offered, one never opened is not.
#import "Harness.h"
#import "EditorController.h"
#import "PalettePanel.h"

namespace {
NSTextView *Text(EditorController *c) { return [c valueForKey:@"textView"]; }
NSView *Palette(EditorController *c) { return MCCommandPaletteIn(c.window); }
NSArray<NSString *> *Labels(EditorController *c) { return MCCommandPaletteLabels(Palette(c)); }
NSString *Selected(EditorController *c) {
    NSInteger i = MCCommandPaletteSelection(Palette(c));
    NSArray *l = Labels(c);
    return i >= 0 && i < (NSInteger)l.count ? l[(NSUInteger)i] : nil;
}
NSTextView *FieldEditor(EditorController *c) {
    return (NSTextView *)MCCommandPaletteField(Palette(c)).currentEditor;
}
void Type(EditorController *c, NSString *s) {
    NSTextView *ed = FieldEditor(c);
    [ed insertText:s replacementRange:ed.selectedRange];
}
void Command(EditorController *c, SEL sel) { [FieldEditor(c) doCommandBySelector:sel]; }
NSUInteger LineOf(NSString *text, NSUInteger at) {
    NSUInteger n = 1;
    for (NSUInteger i = 0; i < at && i < text.length; i++) n += [text characterAtIndex:i] == '\n';
    return n;
}
}  // namespace

MC_GUI_SUITE(palette) {
    __block EditorController *c = nil;
    __block BOOL terminalWas = NO;
    NSString *big = MCGuiProjectFile(@"big.txt");
    NSString *deep = MCGuiProjectFile(@"pal/deeper/quick-open-target.md");

    MCGuiStep(@"Shift+Cmd+P: the menu's commands with \">\"", ^{
        MCGuiWriteFile(deep, @"# Target\n");
        c = MCGuiController();
        // Quick Open opens through the tree, which may not have listed the
        // new folder yet on a busy machine (FSEvents brings it a moment
        // later); a file in it would then not open. Seen in a whole run.
        [c refreshTree:nil];
        [c focusEditor:nil];
        GCHECK([c showFile:MCGuiProjectFile(@"README.md")]);
        [c.window makeFirstResponder:Text(c)];
        terminalWas = [[c valueForKey:@"terminalVisible"] boolValue];
        GCHECK(MCGuiPerformMenuKey(c.window, 35, NSEventModifierFlagCommand | NSEventModifierFlagShift,
                                   nil, nil));
        GCHECK(Palette(c) != nil);
        GCHECK_EQ_STR(MCCommandPaletteField(Palette(c)).stringValue, @">");
        GCHECK(c.window.firstResponder == FieldEditor(c));
        NSArray *l = Labels(c);
        GCHECK(l.count > 50);
        GCHECK([l containsObject:@"View > Toggle Terminal"]);
        // Hidden second keys (Cmd+J) are not listed twice.
        NSUInteger n = 0;
        for (NSString *s in l) n += [s isEqualToString:@"View > Toggle Terminal"];
        GCHECK(n == 1);
        NSInteger i = [l indexOfObject:@"View > Toggle Terminal"];
        if (i != NSNotFound) GCHECK_EQ_STR(MCCommandPaletteKeys(Palette(c))[(NSUInteger)i], @"⇧⌘T");
    });
    MCGuiStep(@"\"tog term\" ranks Toggle Terminal first; Return runs it", ^{
        Type(c, @"tog term");
        GCHECK_EQ_STR(Selected(c), @"View > Toggle Terminal");
        Command(c, @selector(insertNewline:));
        GCHECK(Palette(c) == nil);
    });
    MCGuiWait(@"the terminal toggled", 5, ^BOOL {
        return [[c valueForKey:@"terminalVisible"] boolValue] != terminalWas;
    });
    MCGuiStep(@"the keyboard went back; the command is first next time", ^{
        // Toggle Terminal gives the keyboard to the terminal when it opens.
        GCHECK(Palette(c) == nil);
        [c toggleTerminal:nil];   // as it was
        [c focusEditor:nil];
        GCHECK(MCGuiPerformMenuKey(c.window, 35, NSEventModifierFlagCommand | NSEventModifierFlagShift,
                                   nil, nil));
        GCHECK_EQ_STR(Labels(c).firstObject, @"View > Toggle Terminal");
        GCHECK_EQ_STR(Selected(c), @"View > Toggle Terminal");
    });
    MCGuiStep(@"Esc closes it; nothing ran", ^{
        BOOL now = [[c valueForKey:@"terminalVisible"] boolValue];
        Command(c, @selector(cancelOperation:));
        GCHECK(Palette(c) == nil);
        GCHECK([[c valueForKey:@"terminalVisible"] boolValue] == now);
        GCHECK(c.window.firstResponder == Text(c));
    });
    // Round 13's walkers typed these, found nothing, and concluded there
    // was no keymap: each finds Keyboard Shortcuts… first by its other
    // names (Commands::paletteWords), and "preferences" finds Settings….
    MCGuiStep(@"\"keymap\", \"keybindings\" and \"preferences\" find their commands", ^{
        GCHECK(MCGuiPerformMenuKey(c.window, 35, NSEventModifierFlagCommand | NSEventModifierFlagShift,
                                   nil, nil));
        GCHECK(Palette(c) != nil);
        for (NSString *q in @[ @"keymap", @"keybindings", @"keyboard shortcuts",
                               @"open keyboard shortcuts" ]) {
            Command(c, @selector(selectAll:));
            Type(c, [@">" stringByAppendingString:q]);
            NSString *got = Selected(c);
            if (![got isEqualToString:@"mutible > Keyboard Shortcuts…"])
                NSLog(@"\"%@\" selects %@", q, got);
            GCHECK_EQ_STR(got, @"mutible > Keyboard Shortcuts…");
        }
        Command(c, @selector(selectAll:));
        Type(c, @">preferences");
        GCHECK_EQ_STR(Selected(c), @"mutible > Settings…");
        Command(c, @selector(cancelOperation:));
        GCHECK(Palette(c) == nil);
    });
    // ------------------------------------------------------- Quick Open
    MCGuiStep(@"Cmd+P: the folder's files", ^{
        GCHECK(MCGuiPerformMenuKey(c.window, 35, NSEventModifierFlagCommand, nil, nil));
        GCHECK(Palette(c) != nil);
        GCHECK_EQ_STR(MCCommandPaletteField(Palette(c)).stringValue, @"");
    });
    MCGuiWait(@"listed", 10, ^BOOL { return MCCommandPaletteFilesListed(Palette(c)); });
    MCGuiStep(@"\"qot\" finds the file by its name's word starts; Return opens it", ^{
        Type(c, @"qot");
        GCHECK([Selected(c) containsString:@"quick-open-target.md"]);
        if (![Selected(c) containsString:@"quick-open-target.md"])
            MCGuiNote(@"for qot: %@ of %lu", [Labels(c) subarrayWithRange:NSMakeRange(0, MIN(5u, Labels(c).count))],
                      (unsigned long)Labels(c).count);
        Command(c, @selector(insertNewline:));
    });
    MCGuiWait(@"opened", 5, ^BOOL { return [[c valueForKey:@"currentPath"] hasSuffix:@"quick-open-target.md"]; });
    MCGuiStep(@"the keyboard in the opened file's text", ^{
        MCGuiNote(@"first responder after Quick Open: %@", c.window.firstResponder.className);
        GCHECK(c.window.firstResponder == Text(c));
    });
    // From the tree (1.6.9: the palette gave the keyboard back to the tree
    // as it closed, so typing after Cmd+P went to the tree, not the file).
    MCGuiStep(@"Cmd+P with the tree holding the keyboard", ^{
        GCHECK([c showFile:MCGuiProjectFile(@"README.md")]);
        NSOutlineView *tree = [c valueForKey:@"outline"];
        [c.window makeFirstResponder:tree];
        GCHECK(c.window.firstResponder == tree);
        GCHECK(MCGuiPerformMenuKey(c.window, 35, NSEventModifierFlagCommand, nil, nil));
        GCHECK(Palette(c) != nil);
    });
    MCGuiWait(@"listed from the tree", 10, ^BOOL { return MCCommandPaletteFilesListed(Palette(c)); });
    MCGuiStep(@"\"qot\", Return", ^{
        Type(c, @"qot");
        GCHECK([Selected(c) containsString:@"quick-open-target.md"]);
        Command(c, @selector(insertNewline:));
    });
    MCGuiWait(@"opened from the tree", 5, ^BOOL {
        return [[c valueForKey:@"currentPath"] hasSuffix:@"quick-open-target.md"];
    });
    MCGuiStep(@"the keyboard in the file's text, not the tree", ^{
        MCGuiNote(@"first responder after Quick Open from the tree: %@",
                  c.window.firstResponder.className);
        GCHECK(c.window.firstResponder == Text(c));
        // Go to Symbol from the tree too: the heading, the keyboard in the text.
        [c.window makeFirstResponder:[c valueForKey:@"outline"]];
        GCHECK(MCGuiPerformMenuKey(c.window, 31, NSEventModifierFlagCommand | NSEventModifierFlagShift,
                                   nil, nil));
        GCHECK(Palette(c) != nil);
        GCHECK_EQ_STR(MCCommandPaletteField(Palette(c)).stringValue, @"@");
    });
    MCGuiWait(@"the file's heading listed", 10, ^BOOL {
        return [Labels(c) containsObject:@"Target"] && Selected(c) != nil;
    });
    MCGuiStep(@"Return goes to it, the keyboard in the text", ^{
        Command(c, @selector(insertNewline:));
        GCHECK(Palette(c) == nil);
    });
    MCGuiWait(@"the keyboard in the text after Go to Symbol", 5, ^BOOL {
        return c.window.firstResponder == Text(c);
    });
    MCGuiStep(@"\">\" deleted in the commands lists files", ^{
        GCHECK(MCGuiPerformMenuKey(c.window, 35, NSEventModifierFlagCommand | NSEventModifierFlagShift,
                                   nil, nil));
        Command(c, @selector(deleteBackward:));
        GCHECK_EQ_STR(MCCommandPaletteField(Palette(c)).stringValue, @"");
    });
    MCGuiWait(@"files again, the one just opened first", 10, ^BOOL {
        return MCCommandPaletteFilesListed(Palette(c)) && Labels(c).count > 0;
    });
    MCGuiStep(@"recently opened first", ^{
        GCHECK([Labels(c).firstObject containsString:@"quick-open-target.md"]);
        Command(c, @selector(cancelOperation:));
    });
    // -------------------------------------------------------- Go to Line
    MCGuiStep(@"Ctrl+G \":\", then 120:6", ^{
        GCHECK([c showFile:big]);
        [c.window makeFirstResponder:Text(c)];
        GCHECK(MCGuiPerformMenuKey(c.window, 5, NSEventModifierFlagControl, nil, nil));
        GCHECK_EQ_STR(MCCommandPaletteField(Palette(c)).stringValue, @":");
        Type(c, @"120:6");
        Command(c, @selector(insertNewline:));
        GCHECK(Palette(c) == nil);
    });
    MCGuiStep(@"the caret on line 120, column 6, the keyboard in the editor", ^{
        NSUInteger at = Text(c).selectedRange.location;
        GCHECK(LineOf(Text(c).string, at) == 120);
        NSRange line = [Text(c).string lineRangeForRange:NSMakeRange(at, 0)];
        GCHECK(at - line.location == 5);
        GCHECK(c.window.firstResponder == Text(c));
    });

    // ------------------------------------------- an agent's new file (round 13)
    NSString *summary = MCGuiProjectFile(@"pal/docs/agent-summary.md");
    MCGuiStep(@"a file written since the last listing; Cmd+P, its name and Return at once", ^{
        MCGuiWriteFile(summary, @"# What changed\n");
        MCPaletteListingDelay = 0.5;   // the folder's walk comes back after Return
        GCHECK(MCGuiPerformMenuKey(c.window, 35, NSEventModifierFlagCommand, nil, nil));
        // The last listing shows at once, the walk still out.
        GCHECK(MCCommandPaletteShowsFiles(Palette(c)) && !MCCommandPaletteFilesListed(Palette(c)));
        Type(c, @"agent-summary");
        MCGuiNote(@"before the walk: %@", Selected(c));
        GCHECK(![Selected(c) hasSuffix:@"agent-summary.md"]);
        Command(c, @selector(insertNewline:));
        GCHECK(Palette(c) != nil);   // waiting for the list, nothing opened
        GCHECK(![[c valueForKey:@"currentPath"] hasSuffix:@"agent-summary.md"]);
    });
    MCGuiWait(@"the new file opened once the folder was read", 5, ^BOOL {
        return [[c valueForKey:@"currentPath"] hasSuffix:@"agent-summary.md"];
    });
    MCGuiStep(@"the palette closed, the keyboard in the file", ^{
        MCPaletteListingDelay = 0;
        GCHECK(Palette(c) == nil);
        GCHECK(c.window.firstResponder == Text(c));
        GCHECK(MCGuiPerformMenuKey(c.window, 35, NSEventModifierFlagCommand, nil, nil));
    });
    MCGuiWait(@"listed", 10, ^BOOL { return MCCommandPaletteFilesListed(Palette(c)); });
    MCGuiStep(@"a file written while the palette is open", ^{
        Type(c, @"later-note");
        GCHECK(![Selected(c) hasSuffix:@"later-note.md"]);
        MCGuiWriteFile(MCGuiProjectFile(@"pal/docs/later-note.md"), @"later\n");
    });
    MCGuiWait(@"shows in it without opening it again", 5, ^BOOL {
        return [Selected(c) hasSuffix:@"pal/docs/later-note.md"];
    });
    MCGuiStep(@"an ignored file: offered once opened, as VS Code's history is", ^{
        Command(c, @selector(cancelOperation:));
        MCGuiWriteFile(MCGuiProjectFile(@"pal/.gitignore"), @"logs/\n");
        MCGuiWriteFile(MCGuiProjectFile(@"pal/logs/test.log"), @"PASS a\n");
        MCGuiWriteFile(MCGuiProjectFile(@"pal/logs/other.log"), @"PASS b\n");
        GCHECK([c showFile:MCGuiProjectFile(@"pal/logs/test.log")]);
        GCHECK(MCGuiPerformMenuKey(c.window, 35, NSEventModifierFlagCommand, nil, nil));
    });
    MCGuiWait(@"listed with the ignore file", 10, ^BOOL {
        return MCCommandPaletteFilesListed(Palette(c));
    });
    MCGuiStep(@"test.log is there, other.log is not", ^{
        Type(c, @"log");
        MCGuiNote(@"for log: %@", Labels(c));
        GCHECK([Labels(c) containsObject:@"pal/logs/test.log"]);
        GCHECK(![Labels(c) containsObject:@"pal/logs/other.log"]);
        Command(c, @selector(cancelOperation:));
        for (NSString *f in @[@"pal/.gitignore", @"pal/logs", @"pal/docs"])
            [[NSFileManager defaultManager] removeItemAtPath:MCGuiProjectFile(f) error:nil];
    });
}
