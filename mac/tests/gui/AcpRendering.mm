// AcpRendering.mm — the `acp` suite's steps for how the Antigravity
// Conversation pane draws a conversation (ConversationTranscript.h), called
// from AcpSuite.mm: a window of its own, its agent the stand-in under a name
// that is not agy, playing what each step writes (fake_acp.py's "play").
//
// A whole turn (Markdown, a thought, every kind of tool call, a finished
// edit, the plan, and the context meter), what a click opens, links to a
// file's lines and to the web, everything an agent's text may not do (other
// schemes, pictures, raw HTML, links spelled as the pane's own), a call that
// waits for an answer, a long conversation with a reply streaming into it
// (which rows are made again, the main thread's time, the scroll position,
// the selection, opened rows), copying, VoiceOver's elements, themes, and
// agents.font-size. MC_GUI_SNAPSHOTS saves its pictures.
#import "Harness.h"
#import "AppSettings.h"
#import "ControlServer.h"
#import "ConversationAsk.h"
#import "ConversationPane.h"
#import "ConversationPlan.h"
#import "ConversationSession.h"
#import "ConversationTranscript.h"
#import "EditorController.h"
#import "EditorController+Private.h"
#import "Lsp.h"   // MCDiagnosticColor

#include "AcpPane.h"

// The mouse pressed in the middle of the character at `at` and let go there,
// or (`to` not 0) dragged to the start of the character at `to`.
static void MousePress(NSTextView *view, NSUInteger at, NSUInteger to) {
    auto place = ^NSPoint(NSUInteger ch, CGFloat across) {
        NSLayoutManager *lm = view.layoutManager;
        const NSRect r = [lm boundingRectForGlyphRange:[lm glyphRangeForCharacterRange:NSMakeRange(ch, 1)
                                                                  actualCharacterRange:NULL]
                                       inTextContainer:view.textContainer];
        const NSPoint o = view.textContainerOrigin;
        return [view convertPoint:NSMakePoint(NSMinX(r) + o.x + NSWidth(r) * across, NSMidY(r) + o.y) toView:nil];
    };
    auto event = ^NSEvent *(NSEventType type, NSPoint p) {
        return [NSEvent mouseEventWithType:type location:p modifierFlags:0
                                 timestamp:NSProcessInfo.processInfo.systemUptime
                              windowNumber:view.window.windowNumber context:nil eventNumber:0 clickCount:1
                                  pressure:type == NSEventTypeLeftMouseUp ? 0 : 1];
    };
    const NSPoint from = place(at, to ? 0.1 : 0.5), end = to ? place(to, 0.1) : from;
    if (to) [NSApp postEvent:event(NSEventTypeLeftMouseDragged, end) atStart:NO];
    [NSApp postEvent:event(NSEventTypeLeftMouseUp, end) atStart:NO];
    [view mouseDown:event(NSEventTypeLeftMouseDown, from)];
    [NSApp discardEventsMatchingMask:NSEventMaskLeftMouseUp | NSEventMaskLeftMouseDragged beforeEvent:nil];
}

void AcpRenderingSteps(NSString *dir, NSString *live, NSString *command) {
    NSString *folder = [dir stringByAppendingPathComponent:@"render"];
    NSString *file = [folder stringByAppendingPathComponent:@"src/total.py"];
    NSString *app = [NSHomeDirectory() stringByAppendingPathComponent:@"Applications/Fake Browser.app"];
    __block EditorController *w = nil;
    __block MCConversationPane *pane = nil;
    __block MCConversationTranscript *view = nil;
    __block NSUInteger rows = 0, built = 0, pieces = 0, start = 0, opened = 0;
    __block CGFloat top = 0;
    __block NSString *kept = nil;

    NSString *(^Settings)(NSString *) = ^NSString *(NSString *more) {
        return [NSString stringWithFormat:
            @"lsp.enabled = false\nagent.harness = antigravity\nagent.command = %@\n"
            @"browser.open-in = Fake Browser\n%@", command, more];
    };
    void (^Play)(NSArray *) = ^(NSArray *steps) {
        [[NSJSONSerialization dataWithJSONObject:steps options:0 error:nil]
            writeToFile:[live stringByAppendingPathComponent:@"play.json"] atomically:YES];
    };
    void (^Go)(NSString *) = ^(NSString *name) {
        MCGuiWriteFile([live stringByAppendingPathComponent:name], @"");
    };
    NSString *(^Shown)(void) = ^NSString * { return view.string ?: @""; };
    NSString *(^Status)(void) = ^NSString * {
        return w.settingsLabel.stringValue ?: @"";
    };
    NSDictionary *(^Tool)(NSString *, NSString *, NSString *, NSDictionary *) =
        ^NSDictionary *(NSString *ident, NSString *kind, NSString *status, NSDictionary *more) {
            NSMutableDictionary *u = [@{@"sessionUpdate": @"tool_call", @"toolCallId": ident,
                                        @"kind": kind, @"status": status} mutableCopy];
            [u addEntriesFromDictionary:more];
            return @{@"update": u};
        };
    NSArray *(^Text)(NSString *) = ^NSArray *(NSString *s) {
        return @[@{@"type": @"content", @"content": @{@"type": @"text", @"text": s}}];
    };
    // The row whose text holds `words`; NSNotFound for none.
    NSUInteger (^Row)(NSString *) = ^NSUInteger(NSString *words) {
        for (NSUInteger i = 0; i < view.rowCount; ++i)
            if ([[view textOfRow:i] containsString:words]) return i;
        return NSNotFound;
    };
    // A click on the `n`th link of that row (0: the row's own line).
    void (^Click)(NSString *, NSUInteger) = ^(NSString *words, NSUInteger n) {
        const NSUInteger r = Row(words);
        GCHECK(r != NSNotFound);
        NSArray<NSValue *> *links = r == NSNotFound ? nil : [view linksOfRow:r];
        GCHECK(n < links.count);
        if (n < links.count) [view clickLinkAt:links[n].rangeValue.location];
    };
    id (^Attribute)(NSString *, NSString *) = ^id(NSString *name, NSString *words) {
        const NSRange r = [Shown() rangeOfString:words];
        GCHECK(r.location != NSNotFound);
        return r.location == NSNotFound ? nil
            : [view.textStorage attribute:name atIndex:r.location effectiveRange:NULL];
    };
    MCTab *(^CompareTab)(void) = ^MCTab * {
        for (MCTab *t in [w tabs])
            if (t.comparison) return t;
        return nil;
    };
    void (^Picture)(NSString *) = ^(NSString *name) {
        [pane layoutSubtreeIfNeeded];
        MCGuiSnapshot(pane, name);
    };

    MCGuiStep(@"a window for what the pane draws", ^{
        [NSFileManager.defaultManager createDirectoryAtPath:[app stringByAppendingPathComponent:@"Contents"]
                                withIntermediateDirectories:YES attributes:nil error:nil];
        NSMutableString *source = [NSMutableString string];
        for (int i = 1; i <= 40; i++) [source appendFormat:@"line_%d = %d\n", i, i];
        MCGuiWriteFile(file, source);
        MCGuiSetSettings(Settings(@""));
        w = [(id<MCControlAppHost>)NSApp.delegate controlOpenWindowAtPath:folder];
        MCGuiSetKeyWindow(w.window);
        [w toggleConversation:nil];
        pane = w.conversationPane;
        view = pane.transcript;
        GCHECK(![w.conversationSession.launchLine containsString:@"agy"]);
    });
    MCGuiWait(@"its agent is ready", 30, ^BOOL { return w.conversationSession.model.canSubmit(); });

    // ---- a turn of everything
    MCGuiStep(@"a turn with one of everything", ^{
        NSString *uri = [@"file://" stringByAppendingString:file];
        NSMutableString *out = [NSMutableString string];
        for (int i = 1; i <= 60; i++) [out appendFormat:@"test_%d ok\n", i];
        Play(@[
            @{@"update": @{@"sessionUpdate": @"session_info_update", @"title": @"Fix the total's rounding"}},
            @{@"update": @{@"sessionUpdate": @"plan", @"entries": @[
                @{@"content": @"Read total.py", @"priority": @"high", @"status": @"completed"},
                @{@"content": @"Round once, at the end", @"priority": @"high", @"status": @"in_progress"},
                @{@"content": @"Run the tests", @"priority": @"low", @"status": @"pending"}]}},
            @{@"think": @"**Looking at the rounding**\n\nEach line is rounded, then the sum is.", @"id": @"t1"},
            Tool(@"r1", @"read", @"completed", @{@"title": @"File total.py",
                @"rawInput": @{@"Path": file, @"StartLine": @5, @"EndLine": @6},
                @"content": Text(@"Showing lines 5-6 of 40\nline_5 = 5\nline_6 = 6")}),
            Tool(@"e1", @"edit", @"completed", @{@"title": @"File total.py", @"content": @[@{
                @"type": @"diff", @"path": file, @"oldText": @"a = 1\nb = 2\nc = 3\n",
                @"newText": @"a = 1\nb = 5\nc = 3\nd = 4\n"}]}),
            Tool(@"c1", @"execute", @"completed", @{@"title": @"make test",
                @"rawInput": @{@"CommandLine": @"make test"},
                @"rawOutput": @{@"exit_code": @2, @"output": out},
                @"content": Text([@"Command exited with code 2.\n\nCommand output:\n" stringByAppendingString:out])}),
            Tool(@"m1", @"execute", @"completed", @{@"name": @"call_mcp_tool", @"title": @"MCP",
                @"rawInput": @{@"ServerName": @"tickets", @"ToolName": @"find",
                               @"Arguments": @{@"query": @"rounding"}},
                @"content": Text(@"No ticket matches.")}),
            Tool(@"f1", @"read", @"failed", @{@"title": @"File gone.py",
                @"rawInput": @{@"Path": [folder stringByAppendingPathComponent:@"gone.py"]},
                @"content": Text(@"no such file: gone.py")}),
            // Split inside a link, as agy sends them.
            @{@"say": @"## What changed\n\nThe **total** was rounded twice, in [total.py](file://"},
            @{@"say": [NSString stringWithFormat:@"%@#L5-L6). It is `round`ed once now:\n\n"
                       @"```python\ndef total(lines):\n    return round(sum(lines), 2)\n```\n\n"
                       @"- one\n- two, see [the docs](https://example.com/round?a=1)\n\n"
                       @"| line | was | is |\n|---|---|---|\n| 5 | 1.01 | 1.00 |\n| 6 | 2.02 | 2.01 |\n",
                       [uri substringFromIndex:7]]},
            @{@"update": @{@"sessionUpdate": @"usage_update", @"used": @14971, @"size": @1048576}},
            @{@"usage": @{@"inputTokens": @5115, @"outputTokens": @245, @"totalTokens": @29830}},
            @{@"wait": @"turn1"},
        ]);
        GCHECK([w.conversationSession submit:@"Why is the total wrong?\nFix it."]);
    });
    MCGuiWait(@"all of it is drawn", 20, ^BOOL {
        return [Shown() containsString:@"2.01"] && !pane.meterView.hidden && !pane.planView.hidden;
    });
    MCGuiStep(@"the rows, the plan, the title, and the meter", ^{
        MCGuiNote(@"%@", Shown());
        GCHECK(view.rowCount == 8);
        GCHECK_EQ_STR([view textOfRow:0], @"Why is the total wrong?\nFix it.\n");
        GCHECK_EQ_STR([view textOfRow:1],
                      @"Thought: Looking at the rounding Each line is rounded, then the sum is.\n");
        GCHECK_EQ_STR([view textOfRow:2], @"Read src/total.py, lines 5-6  done\n");
        GCHECK_EQ_STR([view textOfRow:3], @"Edit src/total.py  +2 −1  done\n");
        GCHECK_EQ_STR([view textOfRow:4], @"Run make test  exit 2\n");
        GCHECK_EQ_STR([view textOfRow:5], @"Use find (tickets)  done\n");
        GCHECK_EQ_STR([view textOfRow:6], @"Read gone.py  failed\n");
        // Markdown, drawn: no marks, the link one link though it came in two.
        GCHECK([[view textOfRow:7] containsString:@"What changed\n"] && ![Shown() containsString:@"**"] &&
               ![Shown() containsString:@"]("] && ![Shown() containsString:@"```"]);
        NSFont *big = Attribute(NSFontAttributeName, @"What changed"),
               *body = Attribute(NSFontAttributeName, @"was rounded twice"),
               *prompt = Attribute(NSFontAttributeName, @"Fix it.");
        GCHECK(big.pointSize > body.pointSize && fabs(body.pointSize - prompt.pointSize) < 0.1);
        NSParagraphStyle *box = Attribute(NSParagraphStyleAttributeName, @"Fix it.");
        GCHECK(box.textBlocks.lastObject.backgroundColor != nil);
        GCHECK([Attribute(NSForegroundColorAttributeName, @"exit 2") isEqual:MCDiagnosticColor(1)]);
        GCHECK([Attribute(NSForegroundColorAttributeName, @"failed") isEqual:MCDiagnosticColor(1)]);
        GCHECK_EQ_STR(pane.titleLabel.stringValue, @"Fix the total's rounding");
        GCHECK_EQ_STR(pane.meterView.label.stringValue, @"1%");
        GCHECK_EQ_STR(pane.meterView.toolTip, @"Context: 14,971 of 1,048,576 tokens (1%)");
        GCHECK_EQ_STR(pane.planView.textView.string,
                      @"Plan: 1 of 3 done\n✓\tRead total.py\n●\tRound once, at the end\n○\tRun the tests");
        [pane layoutSubtreeIfNeeded];
        GCHECK(NSMaxY(pane.planView.frame) <= NSMinY(pane.composer.enclosingScrollView.frame) &&
               NSMinY(pane.planView.frame) >= NSMaxY(view.enclosingScrollView.frame));
        GCHECK(view.atEnd);
        Picture(@"acp_turn_dark");
    });

    MCGuiStep(@"a click opens a thought, a command's output, a read, an MCP call, and a failure", ^{
        Click(@"Thought:", 0);
        GCHECK_EQ_STR([view textOfRow:1], @"Thought\nLooking at the rounding\n\nEach line is rounded, then the sum is.\n");
        Click(@"Run make test", 0);
        NSString *run = [view textOfRow:4];
        GCHECK([run containsString:@"$ make test\ntest_1 ok\n"] && [run containsString:@"test_20 ok\n20 more lines"] &&
               [run hasSuffix:@"test_60 ok\n"] && ![run containsString:@"test_30 ok"] &&
               ![run containsString:@"Command exited"]);
        Click(@"Run make test", 1);   // Show all
        GCHECK([[view textOfRow:4] containsString:@"test_30 ok"] && [[view textOfRow:4] containsString:@"Show less"]);
        Click(@"Run make test", 1);
        GCHECK(![[view textOfRow:4] containsString:@"test_30 ok"]);
        Click(@"Use find", 0);
        GCHECK_EQ_STR([view textOfRow:5], @"Use find (tickets)  done\nquery: rounding\nNo ticket matches.\n");
        Click(@"Read gone.py", 0);
        GCHECK_EQ_STR([view textOfRow:6], @"Read gone.py  failed\ngone.py\nno such file: gone.py\n");
        GCHECK([Attribute(NSForegroundColorAttributeName, @"no such file") isEqual:MCDiagnosticColor(1)]);
        Click(@"Read src/total.py", 0);
        GCHECK_EQ_STR([view textOfRow:2], @"Read src/total.py, lines 5-6  done\nsrc/total.py, lines 5-6\n"
                                          @"Showing lines 5-6 of 40\nline_5 = 5\nline_6 = 6\n");
        [view scrollPoint:NSZeroPoint];
        Picture(@"acp_opened_dark");
        // The lines it read, in the editor.
        Click(@"Read src/total.py", 1);
        GCHECK([w.currentPath.lastPathComponent isEqualToString:@"total.py"]);
        GCHECK_EQ_STR([w.textView.string substringWithRange:w.textView.selectedRange],
                      @"line_5 = 5\nline_6 = 6\n");
        // A file that is not there is said, not made.
        Click(@"Read gone.py", 1);
        GCHECK([Status() hasSuffix:@"gone.py is not there"]);
        GCHECK([w.currentPath.lastPathComponent isEqualToString:@"total.py"]);
        // A device is not read.
        Acp::LinkTarget device;
        device.kind = Acp::LinkTarget::Kind::File;
        device.path = "/dev/zero";
        [w openConversationLink:device];
        GCHECK_EQ_STR(Status(), @"/dev/zero is not a file");
        for (NSString *s in @[@"Thought", @"Run make test", @"Use find", @"Read gone.py", @"Read src/total.py"])
            Click(s, 0);
        GCHECK([view textOfRow:4].length == 22 && [[view textOfRow:1] hasPrefix:@"Thought: "]);
    });

    MCGuiStep(@"a finished edit opens the whole file before and after, asking nothing", ^{
        Click(@"Edit src/total.py", 0);
        MCTab *t = CompareTab();
        GCHECK(t && t.comparison == w.compareView.comparison && !w.compareView.hidden);
        MCComparison *c = t.comparison;
        GCHECK_EQ_STR(c.title, @"total.py (edited by Antigravity)");
        GCHECK_EQ_STR(c.leftLabel, @"Before: src/total.py");
        GCHECK_EQ_STR(c.rightLabel, @"After: src/total.py");
        GCHECK_EQ_STR(c.leftText, @"a = 1\nb = 2\nc = 3\n");
        GCHECK_EQ_STR(c.rightText, @"a = 1\nb = 5\nc = 3\nd = 4\n");
        GCHECK(!c.askPrompt && !c.decisionPrompt && !c.onAsk && !c.onDecision);
        GCHECK(w.compareView.acceptButton.isHiddenOrHasHiddenAncestor &&
               w.compareView.rejectButton.isHiddenOrHasHiddenAncestor);
        GCHECK(!w.compareView.leftView.editable && !w.compareView.rightView.editable);
        GCHECK([w conversationAsk].showing == 0);
        MCGuiSnapshot(w.window.contentView, @"acp_edit_compared");
        // Again: the same tab.
        const NSUInteger tabs = [w tabs].count;
        Click(@"Edit src/total.py", 0);
        GCHECK([w tabs].count == tabs && CompareTab() == t);
        [w closeTab:t prompt:NO];
        Click(@"Edit src/total.py", 0);
        GCHECK(CompareTab() != nil && CompareTab() != t);
        [w closeTab:CompareTab() prompt:NO];
    });

    MCGuiStep(@"a message's links: a file at its lines, a page where browser.open-in says", ^{
        [w.textView setSelectedRange:NSMakeRange(0, 0)];
        const NSRange link = [Shown() rangeOfString:@"total.py" options:0
                                              range:[view rangeOfRow:7]];
        GCHECK_EQ_STR(([view.textStorage attribute:NSToolTipAttributeName atIndex:link.location effectiveRange:NULL]),
                      @"src/total.py, lines 5-6");
        [view clickLinkAt:link.location];
        GCHECK_EQ_STR([w.textView.string substringWithRange:w.textView.selectedRange],
                      @"line_5 = 5\nline_6 = 6\n");
        opened = MCGuiOpenedInApps().count;
        [view clickLinkAt:[Shown() rangeOfString:@"the docs"].location];
        GCHECK(MCGuiOpenedInApps().count == opened + 1);
        GCHECK_EQ_STR([MCGuiOpenedInApps().lastObject[@"url"] absoluteString], @"https://example.com/round?a=1");
        GCHECK(w.browserPane == nil && [w conversationShown]);
        // VoiceOver: a button per row that opens, the message's links.
        id edit = MCGuiAXFind(view, NSAccessibilityButtonRole, @"Edit src/total.py, 2 added, 1 removed, done");
        id run = MCGuiAXFind(view, NSAccessibilityButtonRole, @"Run make test, exit 2");
        GCHECK(edit && run && ![run isAccessibilityExpanded]);
        GCHECK(MCGuiAXFind(view, NSAccessibilityLinkRole, @"the docs") != nil);
        GCHECK([run accessibilityPerformPress]);
        GCHECK([[view textOfRow:4] containsString:@"$ make test"]);
        run = MCGuiAXFind(view, NSAccessibilityButtonRole, @"Run make test, exit 2");
        GCHECK([run isAccessibilityExpanded] && [run accessibilityPerformPress]);
        GCHECK_EQ_STR(view.accessibilityLabel, @"Conversation");
        GCHECK([pane.meterView.accessibilityLabel hasPrefix:@"Context: "]);
        // Copying: the text, without the icons.
        const NSRange both = NSUnionRange([view rangeOfRow:3], [view rangeOfRow:4]);
        [view setSelectedRange:both];
        [view copy:nil];
        GCHECK_EQ_STR([NSPasteboard.generalPasteboard stringForType:NSPasteboardTypeString],
                      @"Edit src/total.py  +2 −1  done\nRun make test  exit 2\n");
        GCHECK([NSPasteboard.generalPasteboard dataForType:NSPasteboardTypeRTF] == nil);
        [view setSelectedRange:NSMakeRange(0, 0)];
    });

    MCGuiStep(@"light, a larger font, and a narrow pane", ^{
        Click(@"Run make test", 0);
        MCGuiSetSettings(Settings(@"theme = light-modern\n"));
        GCHECK([[view textOfRow:4] containsString:@"$ make test"]);   // still open
        [view scrollPoint:NSZeroPoint];
        Picture(@"acp_turn_light");
        [view scrollToEnd];
        Picture(@"acp_turn_light_end");
        const CGFloat was = ((NSFont *)Attribute(NSFontAttributeName, @"was rounded twice")).pointSize;
        MCGuiSetSettings(Settings(@"agents.font-size = 18\n"));
        const CGFloat now = ((NSFont *)Attribute(NSFontAttributeName, @"was rounded twice")).pointSize;
        MCGuiNote(@"message text %.1f, then %.1f", was, now);
        GCHECK(now > was * 1.2);
        Picture(@"acp_turn_large");
        MCGuiSetSettings(Settings(@""));
        Click(@"Run make test", 0);
        const NSRect frame = pane.frame;
        pane.frame = NSMakeRect(NSMinX(frame), NSMinY(frame), 230, NSHeight(frame));
        [pane layoutSubtreeIfNeeded];
        GCHECK(pane.titleLabel.stringValue.length && NSWidth(pane.titleLabel.frame) >= 80);
        [view scrollPoint:NSZeroPoint];
        Picture(@"acp_turn_narrow");
        [view scrollToEnd];
        Picture(@"acp_turn_narrow_end");
        // Nothing reaches past the pane.
        GCHECK(!pane.menuButton.hidden && NSMaxX(pane.menuButton.frame) <= 230 &&
               NSMaxX(pane.meterView.frame) <= NSMinX(pane.menuButton.frame));
        GCHECK(NSWidth(view.frame) <= 230);
        pane.frame = frame;
        [pane layoutSubtreeIfNeeded];
        Go(@"turn1");
    });
    MCGuiWait(@"the turn ends", 15, ^BOOL { return w.conversationSession.model.canSubmit(); });

    MCGuiWait(@"the turn's tokens", 5, ^BOOL { return [pane.meterView.toolTip containsString:@"Last turn"]; });
    MCGuiStep(@"in the meter's tooltip; a real click and a drag", ^{
        GCHECK_EQ_STR(pane.meterView.toolTip,
                      @"Context: 14,971 of 1,048,576 tokens (1%)\nLast turn: 5,115 in, 245 out\n"
                      @"Last turn in all: 29,830");
        // The plan stays while a step is left, until the next prompt.
        GCHECK(!pane.planView.hidden);
        [view scrollPoint:NSZeroPoint];
        MousePress(view, [Shown() rangeOfString:@"make test"].location + 2, 0);
        GCHECK([[view textOfRow:4] containsString:@"$ make test"]);
        MousePress(view, [Shown() rangeOfString:@"make test"].location + 2, 0);
        GCHECK(![[view textOfRow:4] containsString:@"$ make test"]);
        const NSUInteger at = [Shown() rangeOfString:@"is the total"].location;
        MousePress(view, at, at + 6);
        GCHECK_EQ_STR([Shown() substringWithRange:view.selectedRange], @"is the");
    });

    // ---- what an agent's text may not do
    MCGuiStep(@"a hostile message", ^{
        MCGuiWriteFile([folder stringByAppendingPathComponent:@"shot.png"], @"not a picture");
        Play(@[@{@"id": @"bad", @"say":
            @"[script](javascript:alert(1)) [mail](mailto:a@b.c) [app](x-apple.systempreferences:) "
            @"[share](smb://host/s) [host](file://server/share/a.py) [data](data:text/html,x) "
            @"[mine](mutible-conversation:toggle/1) [task](mutible-task:3)\n\n"
            @"![tracker](https://tracker.example/t.gif) ![local](shot.png)\n\n"
            @"<script>alert(2)</script>\n\n<a href=\"javascript:alert(3)\">click me</a>\n\n"
            @"<img src=\"https://tracker.example/raw.gif\">\n\n"
            @"<iframe src=\"https://tracker.example/\"></iframe>\n\n"
            @"- [ ] a task\n\n<details><summary>More</summary>\n\nhidden words\n\n</details>\n\n"
            @"```mermaid\ngraph TD\n  A-->B\n```\n\nThe end of it."}]);
        opened = MCGuiOpenedURLs().count + MCGuiOpenedInApps().count;
        [view setValue:@YES forKey:@"mouseDown"];   // as during a drag
        GCHECK([w.conversationSession submit:@"play the bad one"]);
    });
    MCGuiWait(@"it is all said", 15, ^BOOL { return w.conversationSession.model.canSubmit(); });
    MCGuiPause(0.2);   // negative check: nothing is drawn while the mouse is down
    MCGuiStep(@"drawn once the mouse is up", ^{
        GCHECK(![Shown() containsString:@"play the bad one"]);
        [view setValue:@NO forKey:@"mouseDown"];
        [view update];
        GCHECK(pane.planView.hidden);   // the next prompt ended it
    });
    MCGuiWait(@"it is drawn", 15, ^BOOL { return [Shown() containsString:@"The end of it."]; });
    MCGuiStep(@"its words are there, and nothing in it opens, loads, or runs", ^{
        const NSUInteger r = Row(@"The end of it.");
        NSString *text = [view textOfRow:r];
        MCGuiNote(@"%@", text);
        for (NSString *s in @[@"script", @"mail", @"share", @"mine", @"click me", @"hidden words", @"A-->B"])
            GCHECK([text containsString:s]);
        GCHECK(![text containsString:@"alert("]);
        NSMutableArray<NSString *> *links = [NSMutableArray array];
        for (NSValue *v in [view linksOfRow:r])
            [links addObject:[view.string substringWithRange:v.rangeValue]];
        GCHECK_EQ_STR([links componentsJoinedByString:@" | "], @"tracker | local | raw.gif");
        // Pictures are links to them, so nothing was fetched or read: the
        // one attachment is the task's checkbox.
        __block NSUInteger attachments = 0;
        [view.textStorage enumerateAttribute:NSAttachmentAttributeName inRange:[view rangeOfRow:r] options:0
                                  usingBlock:^(id a, NSRange range, BOOL *stop) {
            (void)range; (void)stop;
            attachments += a != nil;
        }];
        GCHECK(attachments == 1 && [text containsString:@"a task"]);
        // No value AppKit could open: each link is the pane's own object, and
        // a link that is anything else does nothing.
        [view.textStorage enumerateAttribute:NSLinkAttributeName inRange:NSMakeRange(0, view.string.length)
                                     options:0 usingBlock:^(id a, NSRange range, BOOL *stop) {
            (void)range; (void)stop;
            GCHECK(!a || (![a isKindOfClass:NSString.class] && ![a isKindOfClass:NSURL.class]));
        }];
        [view clickedOnLink:@"https://tracker.example/" atIndex:0];
        [view clickedOnLink:[NSURL URLWithString:@"javascript:alert(1)"] atIndex:0];
        GCHECK(MCGuiOpenedURLs().count + MCGuiOpenedInApps().count == opened && w.browserPane == nil);
        Picture(@"acp_hostile");
    });
    MCGuiWait(@"that turn ends", 15, ^BOOL { return w.conversationSession.model.canSubmit(); });

    // ---- a call that waits, beside a finished edit
    MCGuiStep(@"an edit that waits for an answer", ^{
        NSDictionary *call = @{@"toolCallId": @"w1", @"name": @"edit_file", @"kind": @"edit", @"title": @"File total.py",
                               @"content": @[@{@"type": @"diff", @"path": file, @"oldText": @"line_3 = 3",
                                               @"newText": @"line_3 = 4"}]};
        Play(@[@{@"say": @"One more edit.", @"id": @"m9"}, Tool(@"w1", @"edit", @"pending", call), @{@"ask": call},
               @{@"wait": @"turn3"}]);
        GCHECK([w.conversationSession submit:@"play the waiting one"]);
    });
    MCGuiWait(@"it waits, compared", 15, ^BOOL { return [w conversationAsk].ready && CompareTab() != nil; });
    MCGuiWait(@"its row says so", 5, ^BOOL { return [Shown() containsString:@"waiting for you"]; });
    MCGuiStep(@"its row, and a finished edit opened meanwhile leaves its tab", ^{
        GCHECK_EQ_STR([view textOfRow:view.rowCount - 1], @"Edit src/total.py  +1 −1  waiting for you\n");
        MCComparison *asked = [w conversationAsk].comparison;
        Picture(@"acp_waiting");
        Click(@"+2 −1", 0);
        GCHECK(w.compareView.comparison != asked && !w.compareView.comparison.askPrompt);
        GCHECK(w.compareView.acceptButton.isHiddenOrHasHiddenAncestor);
        BOOL there = NO;
        for (MCTab *t in [w tabs]) there = there || t.comparison == asked;
        GCHECK(there && [w conversationAsk].showing != 0);
        // The waiting row opens its change, never the finished comparison.
        [view clickLinkAt:[view linksOfRow:view.rowCount - 1][0].rangeValue.location];
        GCHECK([[view textOfRow:view.rowCount - 1] hasSuffix:@"- line_3 = 3\n+ line_3 = 4\n"]);
        GCHECK(w.compareView.comparison != asked);
        [w closeTab:[w valueForKey:@"activeTab"] prompt:NO];
        Go(@"turn3");
    });
    MCGuiWait(@"the turn is over", 15, ^BOOL { return w.conversationSession.model.canSubmit(); });

    // ---- a long conversation
    MCGuiStep(@"three hundred messages, then a reply that streams", ^{
        NSMutableArray *steps = [NSMutableArray array];
        [steps addObject:@{@"many": @300, @"id": @"old", @"say":
            @"### Message %d\n\nSome **bold** words, `code`, and [a link](https://example.com/%d).\n\n"
            @"```python\nx = %d\n```\n\n| a | b |\n|---|---|\n| %d | 2 |\n"}];
        [steps addObject:Tool(@"slow", @"execute", @"in_progress",
                              @{@"title": @"sleep 1", @"rawInput": @{@"CommandLine": @"sleep 1"}})];
        [steps addObject:@{@"say": @"Streaming:\n\n", @"id": @"long"}];
        [steps addObject:@{@"wait": @"stream1"}];
        for (int i = 0; i < 40; i++) {
            [steps addObject:@{@"say": [NSString stringWithFormat:@"Paragraph %d of the reply, with *some* words.\n\n", i],
                               @"id": @"long"}];
            [steps addObject:@{@"wait": [NSString stringWithFormat:@"s%d", i]}];
        }
        [steps addObject:Tool(@"slow", @"execute", @"completed", @{@"content": Text(@"slept")})];
        [steps addObject:@{@"wait": @"stream2"}];
        Play(steps);
        // Sent from the composer, which goes to the end wherever the reader was.
        [view scrollPoint:NSZeroPoint];
        pane.composer.string = @"play the long one";
        [pane sendPressed:nil];
        GCHECK(view.atEnd);
    });
    MCGuiWait(@"the long conversation is drawn", 60, ^BOOL { return [Shown() containsString:@"Streaming:"]; });
    MCGuiWait(@"and laid out", 20, ^BOOL { return view.atEnd; });
    MCGuiStep(@"at its end", ^{
        rows = view.rowCount;
        built = view.rowsBuilt;
        pieces = view.piecesBuilt;
        MCGuiNote(@"%lu rows, %lu characters; the last update took %.1f ms", (unsigned long)rows,
                  (unsigned long)view.string.length, view.lastUpdateMilliseconds);
        GCHECK(rows > 300);
        Go(@"stream1");
    });
    __block double spent = 0;
    for (int i = 0; i < 30; i++) {
        MCGuiWait([NSString stringWithFormat:@"paragraph %d", i], 10, ^BOOL {
            const double c0 = MCGuiThreadCpuMs();
            [view update];
            if (![Shown() containsString:[NSString stringWithFormat:@"Paragraph %d of", i]]) return NO;
            spent += MCGuiThreadCpuMs() - c0;
            Go([NSString stringWithFormat:@"s%d", i]);
            return YES;
        });
    }
    MCGuiStep(@"each paragraph made only its own piece, and little work", ^{
        MCGuiNote(@"30 paragraphs: %.1f ms, %lu rows and %lu pieces made", spent,
                  (unsigned long)(view.rowsBuilt - built), (unsigned long)(view.piecesBuilt - pieces));
        // The streaming row alone, at most twice a paragraph.
        GCHECK(view.rowCount == rows);
        GCHECK(view.rowsBuilt - built <= 75);
        GCHECK(view.piecesBuilt - pieces <= 150);
        GCHECK(view.atEnd);   // it followed
        // Building all of it again is what each paragraph would cost.
        const double c0 = MCGuiThreadCpuMs();
        MCGuiSetSettings(Settings(@"theme = light-modern\n"));
        const double whole = MCGuiThreadCpuMs() - c0;
        MCGuiNote(@"all of it again: %.1f ms", whole);
        GCHECK_TIME(spent / 30, MAX(12, whole / 8), @"a paragraph streamed into 300 messages");
        MCGuiSetSettings(Settings(@""));
        // Scrolled up, with words selected and a row open: all stay.
        Click(@"Run make test", 0);
        const NSUInteger r = Row(@"Message 150");
        const NSRange at = [Shown() rangeOfString:@"Message 150"];
        [view setSelectedRange:at];
        const NSRect line = [view.layoutManager
            boundingRectForGlyphRange:[view.layoutManager glyphRangeForCharacterRange:at actualCharacterRange:NULL]
                      inTextContainer:view.textContainer];
        [view scrollPoint:NSMakePoint(0, NSMinY(line))];
        top = NSMinY(view.enclosingScrollView.contentView.bounds);
        GCHECK(r != NSNotFound && !view.atEnd);
        start = view.string.length;
        for (int i = 30; i < 40; i++) Go([NSString stringWithFormat:@"s%d", i]);
    });
    MCGuiWait(@"the rest streams in below", 15, ^BOOL {
        return [Shown() containsString:@"Paragraph 39 of"] && [Shown() containsString:@"Run sleep 1  done"];
    });
    MCGuiStep(@"the place, the selection, and the opened row are as they were", ^{
        GCHECK(view.string.length > start);
        GCHECK(fabs(NSMinY(view.enclosingScrollView.contentView.bounds) - top) < 1);
        GCHECK_EQ_STR([view.string substringWithRange:view.selectedRange], @"Message 150");
        GCHECK([[view textOfRow:4] containsString:@"$ make test"]);
        // A row opened above what is read moves nothing on screen.
        [view clickLinkAt:[view linksOfRow:2][0].rangeValue.location];
        const NSRange at = [Shown() rangeOfString:@"Message 150"];
        const NSRect line = [view.layoutManager
            boundingRectForGlyphRange:[view.layoutManager glyphRangeForCharacterRange:at actualCharacterRange:NULL]
                      inTextContainer:view.textContainer];
        const CGFloat now = NSMinY(view.enclosingScrollView.contentView.bounds);
        MCGuiNote(@"top %.1f, now %.1f; the line at %.1f", top, now, NSMinY(line));
        GCHECK(now > top + 10 && fabs(NSMinY(line) - now) < 20);
        GCHECK_EQ_STR([view.string substringWithRange:view.selectedRange], @"Message 150");
        [view clickLinkAt:[view linksOfRow:2][0].rangeValue.location];
        // At the end again, it follows again.
        [view scrollToEnd];
        GCHECK(view.atEnd);
        Go(@"stream2");
    });
    MCGuiWait(@"the long turn ends", 15, ^BOOL { return w.conversationSession.model.canSubmit(); });

    MCGuiStep(@"the agent stopped and started: the rows stay, and still open", ^{
        kept = [Shown() copy];
        [pane agentPressed:nil];
    });
    MCGuiWait(@"it stops", 15, ^BOOL { return !w.conversationSession.processRunning; });
    MCGuiStep(@"start it", ^{ [pane agentPressed:nil]; });
    MCGuiWait(@"it is ready", 30, ^BOOL { return w.conversationSession.model.canSubmit() && w.conversationSession.processRunning; });
    MCGuiStep(@"the earlier rows open as before", ^{
        [pane redraw];
        GCHECK([Shown() hasPrefix:kept]);
        Click(@"+2 −1", 0);
        GCHECK_EQ_STR(CompareTab().comparison.rightText, @"a = 1\nb = 5\nc = 3\nd = 4\n");
        [w.window close];
        w = nil;
        pane = nil;
        view = nil;
        MCGuiSetKeyWindow(nil);
        [NSFileManager.defaultManager removeItemAtPath:app error:nil];
    });
}
