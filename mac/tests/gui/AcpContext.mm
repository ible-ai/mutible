// AcpContext.mm — the `acp` suite's steps for what goes with a message in
// the Antigravity Conversation pane (ConversationContext.h), called from
// AcpSuite.mm: a window of its own, its agent the stand-in under a name that
// is not agy. What was sent is read from the stand-in's log, whole prompts
// compared block by block.
//
// The editor's selection as a chip (it follows, goes, stays off once
// removed), a sent message's chips and a click on one, unsaved text as a
// copy, lines that moved since Option+K put them there, "@" and "/" with
// the keyboard and the mouse, pictures and files pasted and dropped, an
// agent that takes neither copies nor pictures, and the look: dark, light,
// narrow, and more chips than fit. MC_GUI_SNAPSHOTS saves the pictures.
#import "Harness.h"
#import "AppSettings.h"
#import "ControlServer.h"
#import "ConversationChips.h"
#import "ConversationContext.h"
#import "ConversationPane.h"
#import "ConversationPicker.h"
#import "ConversationSession.h"
#import "ConversationTranscript.h"
#import "EditorController.h"
#import "EditorController+Private.h"

#include "AcpPane.h"

#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wprotocol"
#pragma clang diagnostic ignored "-Wobjc-protocol-property-synthesis"
@interface MCAcpSuiteDrag : NSObject <NSDraggingInfo>
@property(nonatomic, strong) NSPasteboard *board;
@end
@implementation MCAcpSuiteDrag
- (id)draggingSource { return nil; }
- (NSPasteboard *)draggingPasteboard { return self.board; }
- (NSDragOperation)draggingSourceOperationMask { return NSDragOperationCopy | NSDragOperationGeneric; }
- (NSWindow *)draggingDestinationWindow { return nil; }
- (NSPoint)draggingLocation { return NSZeroPoint; }
- (NSInteger)draggingSequenceNumber { return 1; }
@end
#pragma clang diagnostic pop

// Dropped on `view` as AppKit does it: entered, prepare, perform.
static NSDragOperation AcpDrop(NSView *view, void (^fill)(NSPasteboard *)) {
    MCAcpSuiteDrag *drag = [MCAcpSuiteDrag new];
    drag.board = [NSPasteboard pasteboardWithUniqueName];
    [drag.board clearContents];
    fill(drag.board);
    id<NSDraggingDestination> to = (id<NSDraggingDestination>)view;
    const NSDragOperation op = [to draggingEntered:drag];
    if (op != NSDragOperationNone && [to prepareForDragOperation:drag]) [to performDragOperation:drag];
    else [to draggingExited:drag];
    [drag.board releaseGlobally];
    return op;
}

static NSData *AcpPNG(NSInteger side) {
    NSBitmapImageRep *rep = [[NSBitmapImageRep alloc] initWithBitmapDataPlanes:NULL pixelsWide:side
        pixelsHigh:side bitsPerSample:8 samplesPerPixel:4 hasAlpha:YES isPlanar:NO
        colorSpaceName:NSDeviceRGBColorSpace bytesPerRow:0 bitsPerPixel:0];
    return [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}

void AcpContextSteps(NSString *dir, NSString *live, NSString *command) {
    NSString *folder = [dir stringByAppendingPathComponent:@"context"];
    NSString *total = [folder stringByAppendingPathComponent:@"src/total.py"];
    NSString *lines = [folder stringByAppendingPathComponent:@"src/lines.py"];
    NSString *outside = [dir stringByAppendingPathComponent:@"outside.txt"];
    NSString *shot = [folder stringByAppendingPathComponent:@"shot.png"];
    __block EditorController *w = nil;
    __block MCConversationPane *pane = nil;
    __block MCConversationContext *context = nil;
    __block NSUInteger prompts = 0;
    const unsigned short kReturn = 36, kEsc = 53, kUp = 126, kDown = 125, kTab = 48;

    NSString *(^Settings)(NSString *) = ^NSString *(NSString *more) {
        return [NSString stringWithFormat:
            @"lsp.enabled = false\nagent.harness = antigravity\nagent.command = %@\n%@", command, more];
    };
    void (^WriteJson)(NSString *, id) = ^(NSString *name, id value) {
        [[NSJSONSerialization dataWithJSONObject:value options:0 error:nil]
            writeToFile:[live stringByAppendingPathComponent:name] atomically:YES];
    };
    // The prompts the stand-in got, whole.
    NSArray<NSArray *> *(^Prompts)(void) = ^NSArray<NSArray *> * {
        NSMutableArray *out = [NSMutableArray array];
        NSString *log = [NSString stringWithContentsOfFile:[live stringByAppendingPathComponent:@"live.jsonl"]
                                                  encoding:NSUTF8StringEncoding error:nil];
        for (NSString *line in [log componentsSeparatedByString:@"\n"]) {
            NSData *d = [line dataUsingEncoding:NSUTF8StringEncoding];
            NSDictionary *m = d.length ? [NSJSONSerialization JSONObjectWithData:d options:0 error:nil] : nil;
            if ([m[@"method"] isEqual:@"session/prompt"]) [out addObject:m[@"params"][@"prompt"]];
        }
        return out;
    };
    void (^Sent)(NSArray *) = ^(NSArray *blocks) {
        NSArray *got = Prompts().lastObject;
        if (![got isEqual:blocks]) MCGuiNote(@"got %@\nwanted %@", got, blocks);
        GCHECK([got isEqual:blocks]);
    };
    NSDictionary *(^Words)(NSString *) = ^(NSString *text) { return @{@"type": @"text", @"text": text}; };
    NSString *(^Uri)(NSString *, NSString *) = ^NSString *(NSString *path, NSString *at) {
        return [NSString stringWithFormat:@"file://%@%@", path, at];
    };
    NSDictionary *(^Link)(NSString *, NSString *, NSString *) =
        ^(NSString *path, NSString *at, NSString *said) {
            return @{@"type": @"resource_link", @"uri": Uri(path, at),
                     @"name": [path.lastPathComponent stringByAppendingString:said]};
        };
    NSDictionary *(^Copy)(NSString *, NSString *, NSString *) =
        ^(NSString *path, NSString *at, NSString *text) {
            return @{@"type": @"resource",
                     @"resource": @{@"uri": Uri(path, at), @"mimeType": @"text/plain", @"text": text}};
        };
    NSString *(^Chips)(void) = ^NSString * {
        return [context.chipsView.words componentsJoinedByString:@" | "];
    };
    void (^WaitChips)(NSString *, NSString *) = ^(NSString *what, NSString *chips) {
        MCGuiWait(what, 10, ^BOOL { return [Chips() isEqualToString:chips]; });
    };
    void (^SelectLines)(NSUInteger, NSUInteger) = ^(NSUInteger first, NSUInteger last) {
        NSString *s = w.textView.string;
        NSUInteger at = 0, start = 0;
        for (NSUInteger l = 1; l <= last && at < s.length; ++l) {
            if (l == first) start = at;
            at = NSMaxRange([s lineRangeForRange:NSMakeRange(at, 0)]);
        }
        w.textView.selectedRange = NSMakeRange(start, at - start);
    };
    void (^Type)(NSString *) = ^(NSString *text) {
        [pane.composer insertText:text replacementRange:pane.composer.selectedRange];
    };
    void (^Clear)(void) = ^{
        [pane.composer insertText:@"" replacementRange:NSMakeRange(0, pane.composer.string.length)];
    };
    void (^Key)(unsigned short) = ^(unsigned short code) {
        const unichar c = code == kUp ? NSUpArrowFunctionKey : code == kDown ? NSDownArrowFunctionKey
                          : code == kReturn ? '\r' : code == kTab ? '\t' : 0x1b;
        NSString *s = [NSString stringWithCharacters:&c length:1];
        // The app's keys first, then the box's own.
        if (MCGuiPressKey(w.window, code, 0)) return;
        [(NSView *)w.window.firstResponder
            keyDown:[NSEvent keyEventWithType:NSEventTypeKeyDown location:NSZeroPoint modifierFlags:0
                                    timestamp:NSProcessInfo.processInfo.systemUptime
                                 windowNumber:w.window.windowNumber context:nil characters:s
                  charactersIgnoringModifiers:s isARepeat:NO keyCode:code]];
    };
    void (^Send)(NSString *) = ^(NSString *text) {
        [pane focusComposer];
        Clear();
        Type(text);
        prompts = Prompts().count;
        Key(kReturn);
    };
    void (^Answered)(void) = ^{
        MCGuiWait(@"the message is answered", 20, ^BOOL {
            return Prompts().count == prompts + 1 && w.conversationSession.model.canSubmit();
        });
    };
    void (^Picture)(NSString *) = ^(NSString *name) {
        [pane redraw];
        [pane layoutSubtreeIfNeeded];
        MCGuiSnapshot(pane, name);
    };
    // A press on a row of the list.
    void (^PressRow)(NSInteger) = ^(NSInteger row) {
        NSTableView *t = context.picker.table;
        const NSRect r = [t rectOfRow:row];
        const NSPoint p = [t convertPoint:NSMakePoint(NSMidX(r), NSMidY(r)) toView:nil];
        auto event = ^NSEvent *(NSEventType type) {
            return [NSEvent mouseEventWithType:type location:p modifierFlags:0
                                     timestamp:NSProcessInfo.processInfo.systemUptime
                                  windowNumber:w.window.windowNumber context:nil eventNumber:0
                                    clickCount:1 pressure:type == NSEventTypeLeftMouseUp ? 0 : 1];
        };
        [NSApp postEvent:event(NSEventTypeLeftMouseUp) atStart:NO];
        [t mouseDown:event(NSEventTypeLeftMouseDown)];
        [NSApp discardEventsMatchingMask:NSEventMaskLeftMouseUp beforeEvent:nil];
    };

    MCGuiStep(@"a window for what goes with a message", ^{
        NSMutableString *source = [NSMutableString string];
        for (int i = 1; i <= 40; i++) [source appendFormat:@"line_%d = %d\n", i, i];
        MCGuiWriteFile(total, source);
        MCGuiWriteFile(lines, @"a\nb\nc\nd\n");
        MCGuiWriteFile([folder stringByAppendingPathComponent:@"docs/my notes.md"], @"# Notes\n");
        MCGuiWriteFile(outside, @"not of the folder\n");
        [AcpPNG(4) writeToFile:shot atomically:YES];
        WriteJson(@"caps.json", @{@"embeddedContext": @YES, @"image": @YES});
        WriteJson(@"commands.json", @[
            @{@"name": @"plan", @"description": @"Plan before changing anything"},
            @{@"name": @"compact", @"description": @"Make the conversation shorter"},
            @{@"name": @"grill-me", @"description": @"Ask me questions about the plan"}]);
        MCGuiSetSettings(Settings(@""));
        w = [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:folder];
        MCGuiSetKeyWindow(w.window);
        [w openFileAtPath:total];
        [w toggleConversation:nil];
        pane = w.conversationPane;
        context = [w conversationContext];
        GCHECK(pane && context && context.pane == pane);
        GCHECK(![w.conversationSession.launchLine containsString:@"agy"]);
    });
    MCGuiWait(@"its agent is ready, its commands said", 30, ^BOOL {
        return w.conversationSession.model.canSubmit() && w.conversationSession.model.commands().size() == 3 &&
               w.textView.string.length > 100;
    });

    // ---- the editor's selection
    MCGuiStep(@"a file on show, nothing selected: no chip; then lines selected", ^{
        w.textView.selectedRange = NSMakeRange(3, 0);
        GCHECK_EQ_STR(Chips(), @"");
        SelectLines(5, 6);
    });
    WaitChips(@"the selection's chip", @"total.py:5-6");
    MCGuiStep(@"it says its file and follows", ^{
        GCHECK_EQ_STR(context.chipsView.tips.firstObject, @"src/total.py, lines 5-6");
        [pane layoutSubtreeIfNeeded];
        GCHECK(!context.chipsView.hidden && NSHeight(context.chipsView.frame) > 10);
        w.textView.selectedRange = [w.textView.string rangeOfString:@"_8 ="];
    });
    WaitChips(@"another selection", @"total.py:8");
    MCGuiStep(@"none", ^{ w.textView.selectedRange = NSMakeRange(0, 0); });
    WaitChips(@"the chip goes with the selection", @"");
    MCGuiStep(@"selected again, and taken off", ^{ SelectLines(5, 6); });
    WaitChips(@"it is back", @"total.py:5-6");
    MCGuiStep(@"its button takes it off, and it stays off", ^{
        NSButton *off = context.chipsView.removeButtons.firstObject;
        GCHECK_EQ_STR(off.accessibilityLabel, @"Remove total.py:5-6");
        [off performClick:nil];
        GCHECK_EQ_STR(Chips(), @"");
        [w openFileAtPath:lines];
        [w openFileAtPath:total];
        Send(@"without it");
    });
    Answered();
    MCGuiStep(@"what was taken off is not sent", ^{
        GCHECK_EQ_STR(Chips(), @"");
        Sent(@[Words(@"without it")]);
        SelectLines(10, 12);
    });
    WaitChips(@"another selection comes on again", @"total.py:10-12");
    MCGuiStep(@"sent as a link to those lines", ^{ Send(@"why these?"); });
    Answered();
    MCGuiStep(@"the message shows it, and a click opens the file there", ^{
        Sent(@[Words(@"why these?"), Link(total, @"#L10-12", @" (lines 10-12)")]);
        GCHECK_EQ_STR(Chips(), @"total.py:10-12");   // the selection is still there
        [pane redraw];
        MCConversationTranscript *view = pane.transcript;
        NSUInteger row = NSNotFound;
        for (NSUInteger i = 0; i < view.rowCount; ++i)
            if ([[view textOfRow:i] hasPrefix:@"why these?"]) row = i;
        GCHECK(row != NSNotFound);
        MCGuiNote(@"%@", [view textOfRow:row]);
        GCHECK([[view textOfRow:row] containsString:@"total.py:10-12"]);
        NSArray<NSValue *> *links = [view linksOfRow:row];
        GCHECK(links.count == 1);
        [w openFileAtPath:lines];
        if (links.count) [view clickLinkAt:links[0].rangeValue.location];
        GCHECK_EQ_STR(w.currentPath, total);
        GCHECK_EQ_STR([w.textView.string substringWithRange:w.textView.selectedRange],
                      @"line_10 = 10\nline_11 = 11\nline_12 = 12\n");
    });

    // ---- unsaved text, and Option+K
    MCGuiStep(@"Option+K in the editor: the lines as a chip of the user's", ^{
        SelectLines(20, 21);
        [w.window makeFirstResponder:w.textView];
        GCHECK(MCGuiPressKey(w.window, 40, NSEventModifierFlagOption));
        GCHECK(w.window.firstResponder == pane.composer);
        GCHECK_EQ_STR(Chips(), @"total.py:20-21");
        w.textView.selectedRange = NSMakeRange(0, 0);
        // An edit above them, not saved: the chip's lines move.
        [w.textView insertText:@"new = 0\nmore = 0\n" replacementRange:NSMakeRange(0, 0)];
        GCHECK(w.dirty);
        w.textView.selectedRange = NSMakeRange(0, 0);
    });
    WaitChips(@"where they are now, and that a copy goes", @"total.py:22-23 (unsaved)");
    MCGuiStep(@"an edit right before sending is in what goes", ^{
        const NSRange at = [w.textView.string rangeOfString:@"line_21 = 21"];
        [w.textView insertText:@"line_21 = 'x'" replacementRange:at];
        [w.textView insertText:@"top\n" replacementRange:NSMakeRange(0, 0)];
        w.textView.selectedRange = NSMakeRange(0, 0);
        Send(@"and these?");
    });
    Answered();
    MCGuiStep(@"a copy of those lines alone, as the editor has them", ^{
        Sent(@[Words(@"and these?"), Copy(total, @"#L23-24", @"line_20 = 20\nline_21 = 'x'\n")]);
        GCHECK_EQ_STR(Chips(), @"");
        [w saveCurrentFile:nil];
    });
    MCGuiWait(@"saved", 10, ^BOOL { return !w.dirty; });
    MCGuiStep(@"Option+K with nothing selected: the whole file", ^{
        [w.window makeFirstResponder:w.textView];
        GCHECK(MCGuiPressKey(w.window, 40, NSEventModifierFlagOption));
        GCHECK_EQ_STR(Chips(), @"total.py");
        [context.chipsView.removeButtons.firstObject performClick:nil];
        GCHECK_EQ_STR(Chips(), @"");
    });

    // ---- "@"
    MCGuiStep(@"@ in the box", ^{
        [pane focusComposer];
        Clear();
        Type(@"compare @");
    });
    MCGuiWait(@"the folder's files", 10, ^BOOL {
        return !context.picker.hidden && context.picker.rows.count == 4;
    });
    MCGuiStep(@"it narrows as Quick Open does; Esc closes it alone", ^{
        MCGuiNote(@"%@", context.picker.rows);
        Type(@"li");
        GCHECK(context.picker.rows.count >= 1 && [context.picker.rows[0] isEqualToString:@"lines.py   src"]);
        Picture(@"acp_context_files");
        Key(kEsc);
        GCHECK(context.picker.hidden);
        GCHECK_EQ_STR(pane.composer.string, @"compare @li");
        Type(@"n");   // the same word: it stays closed
        GCHECK(context.picker.hidden && w.window.firstResponder == pane.composer);
        [pane.composer insertText:@"compare @" replacementRange:NSMakeRange(0, pane.composer.string.length)];
        GCHECK(context.picker.hidden);
        Clear();
        Type(@"compare @");
    });
    MCGuiWait(@"another @ opens it", 10, ^BOOL { return context.picker.rows.count == 4; });
    MCGuiStep(@"Down, Up, and Return pick, and never send", ^{
        prompts = Prompts().count;
        Type(@"py");
        GCHECK(context.picker.rows.count == 2 && context.picker.selected == 0);
        Key(kUp);
        GCHECK(context.picker.selected == 0);
        Key(kDown);
        GCHECK(context.picker.selected == 1);
        Key(kDown);
        GCHECK(context.picker.selected == 1);
        Key(kUp);
        NSString *picked = [context.picker.rows[0] componentsSeparatedByString:@" "][0];
        Key(kReturn);
        GCHECK(context.picker.hidden);
        GCHECK_EQ_STR(Chips(), picked);
        GCHECK_EQ_STR(pane.composer.string, ([NSString stringWithFormat:@"compare %@ ", picked]));
        Type(@"with @notes");
    });
    MCGuiWait(@"the notes", 10, ^BOOL { return context.picker.rows.count == 1; });
    MCGuiStep(@"a click picks", ^{
        [pane layoutSubtreeIfNeeded];
        PressRow(0);
        GCHECK(context.picker.hidden && w.window.firstResponder == pane.composer);
        GCHECK([pane.composer.string hasSuffix:@" with my notes.md "]);
        GCHECK(context.chipsView.words.count == 2 && [Chips() hasSuffix:@" | my notes.md"]);
        Type(@"@zzzz");
    });
    MCGuiWait(@"nothing matches", 10, ^BOOL {
        return !context.picker.hidden && [context.picker.message isEqualToString:@"No file of the folder matches"];
    });
    MCGuiStep(@"Return with nothing to pick closes the list and sends nothing", ^{
        Key(kReturn);
        GCHECK(context.picker.hidden && Prompts().count == prompts && pane.composer.string.length);
        // Another word: an address is not a mention.
        Clear();
        Type(@"mail me@example.com");
        GCHECK(context.picker.hidden);
        while (context.chipsView.removeButtons.count) [context.chipsView.removeButtons[0] performClick:nil];
    });

    // ---- "/"
    MCGuiStep(@"/ lists the agent's commands", ^{
        Clear();
        Type(@"/");
        GCHECK(!context.picker.hidden && context.picker.rows.count == 3);
        GCHECK_EQ_STR(context.picker.rows[0], @"/plan   Plan before changing anything");
        Picture(@"acp_context_commands");
        Type(@"co");
        GCHECK(context.picker.rows.count == 1);
        Key(kTab);
        GCHECK_EQ_STR(pane.composer.string, @"/compact ");
        GCHECK(context.picker.hidden && Prompts().count == prompts);
        Type(@"now");
        Key(kReturn);
    });
    Answered();
    MCGuiStep(@"the command as typed", ^{
        Sent(@[Words(@"/compact now")]);
        Type(@"see /pl");
        GCHECK(context.picker.hidden);
        Clear();
    });

    // ---- pictures and files, pasted and dropped
    MCGuiStep(@"a picture pasted", ^{
        NSPasteboard *pb = NSPasteboard.generalPasteboard;
        [pb clearContents];
        [pb setData:AcpPNG(4) forType:NSPasteboardTypePNG];
        NSMenuItem *paste = [[NSMenuItem alloc] initWithTitle:@"Paste" action:@selector(paste:) keyEquivalent:@""];
        GCHECK([pane.composer validateUserInterfaceItem:paste]);
        [pane.composer paste:nil];
        GCHECK_EQ_STR(Chips(), @"Pasted image");
        // Text with a picture beside it is text.
        [pb clearContents];
        [pb setString:@"look" forType:NSPasteboardTypeString];
        [pb setData:AcpPNG(4) forType:NSPasteboardTypePNG];
        [pane.composer paste:nil];
        GCHECK_EQ_STR(pane.composer.string, @"look");
        GCHECK_EQ_STR(Chips(), @"Pasted image");
        // Files on the box, and on the conversation above it.
        GCHECK(AcpDrop(pane.composer, ^(NSPasteboard *b) {
            [b writeObjects:@[[NSURL fileURLWithPath:outside], [NSURL fileURLWithPath:shot]]];
        }) == NSDragOperationCopy);
        GCHECK(AcpDrop(pane, ^(NSPasteboard *b) {
            [b writeObjects:@[[NSURL fileURLWithPath:[folder stringByAppendingPathComponent:@"docs"]]]];
        }) == NSDragOperationCopy);
        GCHECK(AcpDrop(pane, ^(NSPasteboard *b) { [b setString:@"x" forType:NSPasteboardTypeString]; }) ==
               NSDragOperationNone);
        GCHECK_EQ_STR(Chips(), @"Pasted image | outside.txt | shot.png | docs/");
        GCHECK_EQ_STR(pane.composer.string, @"look");
        GCHECK([context.chipsView.tips[1] hasSuffix:@"outside.txt"] &&
               [context.chipsView.tips[1] length] > 20);   // its whole path
        prompts = Prompts().count;
        Key(kReturn);
    });
    Answered();
    MCGuiStep(@"what went", ^{
        NSString *data = [AcpPNG(4) base64EncodedStringWithOptions:0];
        NSString *docs = [folder stringByAppendingPathComponent:@"docs"];
        Sent(@[Words(@"look"), @{@"type": @"image", @"mimeType": @"image/png", @"data": data},
               Link(outside, @"", @""),
               @{@"type": @"image", @"mimeType": @"image/png", @"data": data, @"uri": Uri(shot, @"")},
               @{@"type": @"resource_link", @"uri": Uri(docs, @"/"), @"name": @"docs/"}]);
        GCHECK_EQ_STR(Chips(), @"");
        // Too large: said, and the file goes as a file.
        NSString *big = [folder stringByAppendingPathComponent:@"big.png"];
        NSMutableData *d = [AcpPNG(4) mutableCopy];
        [d increaseLengthBy:Acp::kImageBytes];
        [d writeToFile:big atomically:YES];
        AcpDrop(pane, ^(NSPasteboard *b) { [b writeObjects:@[[NSURL fileURLWithPath:big]]]; });
        [NSFileManager.defaultManager removeItemAtPath:big error:nil];
        GCHECK_EQ_STR(Chips(), @"big.png");
        GCHECK_EQ_STR(context.chipsView.message,
                      @"big.png is 10.1 MB; an image can be at most 10 MB. big.png is attached as a file.");
        Picture(@"acp_context_refused");
        [context.chipsView.removeButtons.firstObject performClick:nil];
        GCHECK(context.chipsView.message.length == 0);
    });

    // ---- the look
    MCGuiStep(@"every kind of chip", ^{
        [w openFileAtPath:lines];
        [w.textView insertText:@"z\n" replacementRange:NSMakeRange(0, 0)];
        SelectLines(2, 4);
        Clear();
        Type(@"The rounding is off by a cent. Compare total.py with the picture.");
        [context addFile:total first:5 last:6];
        [context addFile:[folder stringByAppendingPathComponent:@"docs/my notes.md"] first:0 last:0];
        [NSPasteboard.generalPasteboard clearContents];
        [NSPasteboard.generalPasteboard setData:AcpPNG(4) forType:NSPasteboardTypePNG];
        [pane.composer paste:nil];
    });
    WaitChips(@"all of them", @"lines.py:2-4 (unsaved) | total.py:5-6 | my notes.md | Pasted image");
    MCGuiStep(@"dark, light, narrow", ^{
        Picture(@"acp_context_chips");
        prompts = Prompts().count;
        [pane focusComposer];
        Key(kReturn);
    });
    Answered();
    MCGuiStep(@"sent, with new ones in the box", ^{
        Type(@"And the same for");
        [context addFile:total first:0 last:0];
        Picture(@"acp_context_sent");
        MCGuiSetSettings(Settings(@"theme = light-modern\n"));
        Picture(@"acp_context_light");
        const NSRect frame = pane.frame;
        pane.frame = NSMakeRect(NSMinX(frame), NSMinY(frame), 230, NSHeight(frame));
        for (int i = 1; i <= 12; i++) [context addFile:total first:i last:i + 20];
        Type(@" @");
        [pane layoutSubtreeIfNeeded];
        Picture(@"acp_context_narrow");
        // They take their share and scroll; nothing is past the pane.
        GCHECK(NSMaxX(context.chipsView.frame) <= 230 && NSHeight(context.chipsView.frame) < NSHeight(frame) * 0.4);
        GCHECK(NSMinY(context.picker.frame) >= 30 && NSMaxY(context.picker.frame) <= NSMinY(context.chipsView.frame));
        for (NSButton *b in context.chipsView.removeButtons)
            GCHECK(NSMaxX([b convertRect:b.bounds toView:pane]) <= 230);
        // A sent chip is on one line, its icon with it.
        NSLayoutManager *lm = pane.transcript.layoutManager;
        for (NSValue *v in [pane.transcript linksOfRow:pane.transcript.rowCount - 2]) {
            const NSRange g = [lm glyphRangeForCharacterRange:v.rangeValue actualCharacterRange:NULL];
            GCHECK(NSMinY([lm lineFragmentRectForGlyphAtIndex:g.location effectiveRange:NULL]) ==
                   NSMinY([lm lineFragmentRectForGlyphAtIndex:NSMaxRange(g) - 1 effectiveRange:NULL]));
        }
        MCGuiSetSettings(Settings(@""));
        Clear();
        while (context.chipsView.removeButtons.count) [context.chipsView.removeButtons[0] performClick:nil];
        pane.frame = frame;
        [pane layoutSubtreeIfNeeded];
        GCHECK(context.chipsView.hidden);
        // ---- an agent that takes neither copies nor pictures
        WriteJson(@"caps.json", @{});
        [pane agentPressed:nil];
    });
    MCGuiWait(@"it stops", 15, ^BOOL { return !w.conversationSession.processRunning; });
    MCGuiStep(@"written while it is stopped: a copy, as far as is known", ^{
        [w openFileAtPath:lines];
        SelectLines(3, 4);
    });
    MCGuiStep(@"start it", ^{ [pane agentPressed:nil]; });
    MCGuiWait(@"it is ready, and the chip says what will go", 30, ^BOOL {
        return w.conversationSession.model.canSubmit() && w.conversationSession.processRunning &&
               [Chips() isEqualToString:@"lines.py:2-3 (saved file)"];
    });
    MCGuiStep(@"a picture is refused, and said", ^{
        GCHECK([context.chipsView.tips.firstObject containsString:@"without your unsaved changes"]);
        [pane focusComposer];
        [pane.composer paste:nil];
        GCHECK_EQ_STR(context.chipsView.message, @"Antigravity does not take images.");
        Type(@"why?");
        GCHECK(context.chipsView.message.length == 0);
        prompts = Prompts().count;
        Key(kReturn);
    });
    Answered();
    MCGuiStep(@"the saved lines went; with the pane hidden Option+K is as before", ^{
        Sent(@[Words(@"why?"), Link(lines, @"#L2-3", @" (lines 2-3)")]);
        [w toggleConversation:nil];
        GCHECK(pane.hidden);
        [w.window makeFirstResponder:w.textView];
        GCHECK(MCGuiPressKey(w.window, 40, NSEventModifierFlagOption));
        GCHECK_EQ_STR([NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString],
                      @"@src/lines.py (lines 3-4)");
        [w saveCurrentFile:nil];
    });
    MCGuiWait(@"saved", 10, ^BOOL { return !w.dirty; });
    MCGuiStep(@"closed", ^{
        [NSFileManager.defaultManager removeItemAtPath:[live stringByAppendingPathComponent:@"caps.json"] error:nil];
        [NSFileManager.defaultManager removeItemAtPath:[live stringByAppendingPathComponent:@"commands.json"]
                                                 error:nil];
        [w.window close];
        w = nil;
        pane = nil;
        context = nil;
        MCGuiSetKeyWindow(nil);
    });
}
