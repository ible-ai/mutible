// ConversationContext.mm — see ConversationContext.h.
#import "ConversationContext.h"
#import "ConversationChips.h"
#import "ConversationPane.h"
#import "ConversationPicker.h"
#import "ConversationSession.h"
#import "PalettePanel.h"   // MCQuickOpenList
#import "PanelFont.h"

#include "CommandPalette.h"

static NSString *XNS(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size()
                                  encoding:NSUTF8StringEncoding] ?: @"";
}
static std::u16string XU16(NSString *s) {
    std::u16string u(s.length, u'\0');
    if (s.length) [s getCharacters:reinterpret_cast<unichar *>(&u[0]) range:NSMakeRange(0, s.length)];
    return u;
}
static std::string Bytes(NSData *d) { return std::string((const char *)d.bytes, d.length); }

static const size_t kMostRows = 50;       // in the list
static const NSTimeInterval kLookAfter = 0.3;

@implementation MCConversationContext {
    MCConversationSession *_session;
    __weak id<MCConversationContextHost> _host;
    Acp::Draft _draft;
    BOOL _selectScheduled;
    NSColor *_text;
    // ---- the list
    Acp::Typed _typed;                    // what it is for
    BOOL _open;
    BOOL _dismissed;                      // Esc closed it for the word at _dismissedAt
    size_t _dismissedAt;
    MCQuickOpenList *_files;
    std::vector<std::string> _values;     // its rows: a path from the folder, a command's name
    size_t _commandsShown;
}

- (instancetype)initWithSession:(MCConversationSession *)session
                           host:(id<MCConversationContextHost>)host {
    if (!(self = [super init])) return nil;
    _session = session;
    _host = host;
    _text = NSColor.textColor;
    _chipsView = [[MCConversationChipsView alloc] initWithFrame:NSZeroRect];
    _picker = [[MCConversationPicker alloc] initWithFrame:NSZeroRect];
    _picker.hidden = YES;
    __weak MCConversationContext *weakSelf = self;
    _chipsView.onRemove = ^(uint64_t chip) { [weakSelf removeChip:chip]; };
    _chipsView.onOpen = ^(uint64_t chip) { [weakSelf openChip:chip]; };
    _picker.onPick = ^(NSInteger row) { [weakSelf pick:row]; };
    session.look = ^(std::vector<Acp::Attachment> &chips) {
        MCConversationContext *me = weakSelf;
        for (Acp::Attachment &a : chips) [me look:a];
    };
    return self;
}

- (void)setPane:(MCConversationPane *)pane {
    _pane = pane;
    pane.context = self;
}

- (void)setBackground:(NSColor *)background text:(NSColor *)text {
    _text = text;
    [_chipsView setTextColor:text];
    [_picker setBackground:background text:text];
    if (_open) [self fillPicker];
}

// ------------------------------------------------------------- the chips
- (NSString *)agentName {
    const std::string &name = _session.model.agent().name;
    return name.empty() ? @"Antigravity" : XNS(name);
}

- (void)show {
    const Acp::Pane &m = _session.model;
    std::vector<Acp::Chip> chips;
    for (const Acp::Attachment &a : _draft.chips())
        chips.push_back(Acp::chipOf(a, m.folder(), self.agentName.UTF8String, m.capabilities()));
    [_chipsView showChips:chips];
    self.pane.needsLayout = YES;
}

- (void)look:(Acp::Attachment &)a {
    id<MCConversationContextHost> host = _host;
    if (host && a.kind == Acp::Attachment::Kind::File) Acp::look(a, [host conversationTextOf:a]);
}

- (void)lookAtAll {
    for (Acp::Attachment &a : _draft.added()) [self look:a];
    Acp::Attachment &s = _draft.selected();
    if (s.path.empty()) return;
    s.basis.reset();   // the editor moves its selection's lines, not a comparison
    [self look:s];
}

- (void)refresh {
    id<MCConversationContextHost> host = _host;
    if (!host) return;
    _draft.select([host conversationSelection]);
    [self lookAtAll];
    [self show];
}

- (void)editorChanged {
    __weak MCConversationContext *weakSelf = self;
    if (!_selectScheduled) {
        _selectScheduled = YES;
        dispatch_async(dispatch_get_main_queue(), ^{
            MCConversationContext *me = weakSelf;
            if (!me) return;
            me->_selectScheduled = NO;
            id<MCConversationContextHost> host = me->_host;
            if (host && me->_draft.select([host conversationSelection])) [me show];
        });
    }
    // Once typing pauses: it compares whole texts.
    [NSObject cancelPreviousPerformRequestsWithTarget:self selector:@selector(textsMayHaveChanged)
                                               object:nil];
    [self performSelector:@selector(textsMayHaveChanged) withObject:nil afterDelay:kLookAfter];
}

- (void)textsMayHaveChanged {
    if (_draft.chips().empty()) return;
    [self lookAtAll];
    [self show];
}

- (void)sessionChanged {
    [self show];
    // Commands said while "/" is being typed.
    const size_t commands = _session.model.commands().size();
    if (commands == _commandsShown) return;
    _commandsShown = commands;
    NSTextView *box = self.pane.composer;
    if (box && box.window.firstResponder == box && [box.string hasPrefix:@"/"])
        [self composerChanged:YES];
}

- (void)addFile:(NSString *)path first:(int)first last:(int)last {
    Acp::Attachment a;
    a.path = path.UTF8String ?: "";
    a.first = first;
    a.last = last;
    [self look:a];
    _draft.add(std::move(a));
    if (id<MCConversationContextHost> host = _host) _draft.select([host conversationSelection]);
    _chipsView.message = @"";
    [self show];
}

- (void)removeChip:(uint64_t)chip {
    _draft.remove(chip);
    _chipsView.message = @"";
    [self show];
}

- (void)openChip:(uint64_t)chip {
    for (const Acp::Attachment &a : _draft.chips()) {
        if (a.id != chip) continue;
        const Acp::Chip c =
            Acp::chipOf(a, _session.model.folder(), self.agentName.UTF8String, nullptr);
        if (c.target.kind != Acp::LinkTarget::Kind::None) [_host openConversationLink:c.target];
        return;
    }
}

- (BOOL)hasOwnChips {
    return !_draft.added().empty();
}

- (BOOL)submit:(NSString *)text {
    [self refresh];
    if (![_session submit:text chips:_draft.chips()]) return NO;
    _draft.sent();
    _chipsView.message = @"";
    [self closePicker];
    [self show];
    return YES;
}

// -------------------------------------------------------- drops and pastes
static NSArray<NSString *> *PathsOn(NSPasteboard *pb) {
    NSMutableArray<NSString *> *paths = [NSMutableArray array];
    for (NSURL *u in [pb readObjectsForClasses:@[NSURL.class]
                                       options:@{NSPasteboardURLReadingFileURLsOnlyKey: @YES}])
        if (u.filePathURL.path.length) [paths addObject:u.filePathURL.path.stringByStandardizingPath];
    return paths;
}

static NSPasteboardType PictureOn(NSPasteboard *pb) {
    return [pb availableTypeFromArray:@[NSPasteboardTypePNG, NSPasteboardTypeTIFF]];
}

+ (BOOL)canTake:(NSPasteboard *)pb dropped:(BOOL)dropped {
    if (PathsOn(pb).count) return YES;
    if (!dropped && [pb availableTypeFromArray:@[NSPasteboardTypeString]]) return NO;
    return PictureOn(pb) != nil;
}

- (BOOL)take:(NSPasteboard *)pb dropped:(BOOL)dropped {
    if (![MCConversationContext canTake:pb dropped:dropped]) return NO;
    NSMutableArray<NSString *> *said = [NSMutableArray array];
    NSArray<NSString *> *paths = PathsOn(pb);
    for (NSString *path in paths) {
        NSString *why = [self addPath:path];
        if (why) [said addObject:why];
    }
    if (!paths.count) {
        NSPasteboardType type = PictureOn(pb);
        NSData *d = [pb dataForType:type];
        NSString *why = [self addPicture:[type isEqualToString:NSPasteboardTypePNG] ? d : PNGOf(d)
                                    name:dropped ? @"Dropped image" : @"Pasted image" path:nil];
        if (why) [said addObject:why];
    }
    [self show];
    _chipsView.message = [said componentsJoinedByString:@" "];
    self.pane.needsLayout = YES;
    return YES;
}

static NSData *PNGOf(NSData *d) {
    if (!d.length) return nil;
    NSBitmapImageRep *rep = [NSBitmapImageRep imageRepWithData:d];
    return [rep representationUsingType:NSBitmapImageFileTypePNG properties:@{}];
}

// Why it was not taken as a picture, nil when it was.
- (NSString *)addPicture:(NSData *)data name:(NSString *)name path:(NSString *)path {
    if (!data.length) return [name stringByAppendingString:@" could not be read."];
    const std::string why =
        Acp::imageRefused(name.UTF8String, data.length, _draft.imageBytes(),
                          self.agentName.UTF8String, _session.model.capabilities());
    if (!why.empty()) return XNS(why);
    Acp::Attachment a;
    a.kind = Acp::Attachment::Kind::Image;
    a.path = path.UTF8String ?: "";
    a.name = name.UTF8String;
    a.data = Bytes(data);
    a.mimeType = Acp::imageType(a.data);
    if (a.mimeType.empty()) return [name stringByAppendingString:@" is not an image."];
    _draft.add(std::move(a));
    return nil;
}

// A dropped or pasted file: a picture goes as one when it can, else as a
// file. A sentence when it is not what the user may expect.
- (NSString *)addPath:(NSString *)path {
    NSDictionary *info = [NSFileManager.defaultManager
        attributesOfItemAtPath:path.stringByResolvingSymlinksInPath error:nil];
    NSString *name = path.lastPathComponent;
    Acp::Attachment a;
    a.path = path.UTF8String ?: "";
    if ([info.fileType isEqualToString:NSFileTypeDirectory]) {
        a.kind = Acp::Attachment::Kind::Folder;
        _draft.add(std::move(a));
        return nil;
    }
    if (![info.fileType isEqualToString:NSFileTypeRegular])
        return [name stringByAppendingString:info ? @" is not a file." : @" is not there."];
    // Told by its first bytes, and by its name for the kinds made PNG.
    NSFileHandle *f = [NSFileHandle fileHandleForReadingAtPath:path];
    NSData *start = [f readDataUpToLength:16 error:nil];
    [f closeFile];
    const BOOL sent = !Acp::imageType(Bytes(start)).empty();
    const BOOL made = !sent && [@[@"heic", @"heif", @"tif", @"tiff", @"bmp"]
        containsObject:path.pathExtension.lowercaseString];
    NSString *why = nil;
    if (sent || made) {
        // Its size first: nothing larger is read.
        const std::string refused =
            Acp::imageRefused(name.UTF8String, sent ? (size_t)info.fileSize : 0, _draft.imageBytes(),
                              self.agentName.UTF8String, _session.model.capabilities());
        if (!refused.empty()) {
            why = XNS(refused);
        } else {
            NSData *d = [NSData dataWithContentsOfFile:path];
            why = [self addPicture:made ? PNGOf(d) : d name:name path:path];
        }
        if (!why) return nil;
        why = [NSString stringWithFormat:@"%@ %@ is attached as a file.", why, name];
    }
    [self look:a];
    _draft.add(std::move(a));
    return why;
}

// ------------------------------------------------------ the list: @ and /
- (void)composerChanged:(BOOL)typed {
    if (typed && _chipsView.message.length) {
        _chipsView.message = @"";
        self.pane.needsLayout = YES;
    }
    NSTextView *box = self.pane.composer;
    if (!box || box.hasMarkedText) return;
    const NSRange sel = box.selectedRange;
    const std::u16string text = XU16(box.string);
    Acp::Typed t = sel.length ? Acp::Typed() : Acp::typedAt(text, sel.location);
    using Kind = Acp::Typed::Kind;
    if (t.kind == Kind::None) {
        _dismissed = NO;
        [self closePicker];
        return;
    }
    if (_dismissed && _dismissedAt == t.start) return;
    _dismissed = NO;
    // Opened by typing, never by the caret passing over a word.
    if (!_open && !typed) return;
    // Nothing to list: "/" and "@" are only text.
    if (t.kind == Kind::Command && _session.model.commands().empty()) {
        [self closePicker];
        return;
    }
    if (t.kind == Kind::File && !_files) {
        NSString *folder = [_host conversationListsFolder];
        if (!folder) {
            [self closePicker];
            return;
        }
        _files = [[MCQuickOpenList alloc] initWithRoot:folder recentFiles:[_host recentTabPaths]];
        __weak MCConversationContext *weakSelf = self;
        _files.onList = ^{
            MCConversationContext *me = weakSelf;
            if (me && me->_open && me->_typed.kind == Kind::File) [me fillPicker];
        };
        [_files read];
    }
    if (!typed && t.kind == _typed.kind && t.start == _typed.start && t.query == _typed.query) return;
    _typed = t;
    _open = YES;
    [self fillPicker];
}

- (void)closePicker {
    _open = NO;
    [_files stop];
    _files = nil;   // the folder is read again the next time
    _values.clear();
    if (_picker.hidden) return;
    _picker.hidden = YES;
    self.pane.needsLayout = YES;
}

- (void)composerLeft { [self closePicker]; }

- (NSAttributedString *)row:(NSString *)name marks:(const std::vector<size_t> &)marks
                     detail:(NSString *)detail {
    NSColor *muted = [_text colorWithAlphaComponent:0.62];
    NSMutableAttributedString *s = [[NSMutableAttributedString alloc]
        initWithString:name attributes:@{NSFontAttributeName: MCPanelFont(FontElement::Agents, 12),
                                         NSForegroundColorAttributeName: _text}];
    for (size_t at : marks)
        if (at < name.length)
            [s addAttribute:NSFontAttributeName
                      value:MCPanelFont(FontElement::Agents, 12, NSFontWeightBold)
                      range:NSMakeRange(at, 1)];
    if (detail.length)
        [s appendAttributedString:[[NSAttributedString alloc]
            initWithString:[@"   " stringByAppendingString:detail]
                attributes:@{NSFontAttributeName: MCPanelFont(FontElement::Agents, 11),
                             NSForegroundColorAttributeName: muted}]];
    return s;
}

- (void)fillPicker {
    const BOOL first = _picker.hidden;
    const NSInteger was = _picker.selected;
    const std::string chosen =
        !first && was > 0 && (size_t)was < _values.size() ? _values[(size_t)was] : "";
    NSMutableArray<NSAttributedString *> *rows = [NSMutableArray array];
    NSString *message = @"";
    _values.clear();
    if (_typed.kind == Acp::Typed::Kind::File) {
        for (const CommandPalette::Match &m : [_files match:_typed.query]) {
            NSString *path = _files.files[m.index], *name = path.lastPathComponent;
            const size_t before = path.length - name.length;
            std::vector<size_t> marks;
            for (size_t at : m.positions)
                if (at >= before) marks.push_back(at - before);
            [rows addObject:[self row:name marks:marks detail:path.stringByDeletingLastPathComponent]];
            _values.push_back(path.UTF8String ?: "");
            if (_values.size() == kMostRows) break;
        }
        message = _files.files ? @"No file of the folder matches" : @"Reading the folder\u2026";
    } else {
        const std::vector<Acp::Command> &commands = _session.model.commands();
        std::vector<std::u16string> names;
        for (const Acp::Command &c : commands) names.push_back(XU16(XNS(c.name)));
        for (const CommandPalette::Match &m : CommandPalette::rankFiles(names, _typed.query, {})) {
            std::vector<size_t> marks;
            for (size_t at : m.positions) marks.push_back(at + 1);
            [rows addObject:[self row:[@"/" stringByAppendingString:XNS(commands[m.index].name)]
                                marks:marks detail:XNS(commands[m.index].description)]];
            _values.push_back(commands[m.index].name);
        }
        message = [NSString stringWithFormat:@"%@ has no such command", self.agentName];
    }
    // A row the user moved to stays selected when the list comes again.
    NSInteger select = 0;
    for (size_t i = 0; i < _values.size() && !chosen.empty(); ++i)
        if (_values[i] == chosen) select = (NSInteger)i;
    _picker.hidden = NO;
    [_picker showRows:rows selected:select message:message];
    self.pane.needsLayout = YES;
}

- (void)pick:(NSInteger)row {
    NSTextView *box = self.pane.composer;
    if (!_open || row < 0 || (size_t)row >= _values.size() || !box) return;
    const std::string value = _values[(size_t)row];
    const Acp::Typed t = _typed;
    const NSRange word = NSMakeRange(t.start, t.query.size() + 1);
    NSString *put = nil;
    if (t.kind == Acp::Typed::Kind::File) {
        // The name stays in the sentence, so "compare @a with @b" reads.
        NSString *path = [[_host conversationListsFolder] stringByAppendingPathComponent:XNS(value)];
        put = [XNS(value).lastPathComponent stringByAppendingString:@" "];
        [self closePicker];
        [self addFile:path first:0 last:0];
    } else {
        put = [NSString stringWithFormat:@"/%@ ", XNS(value)];
        [self closePicker];
    }
    if (NSMaxRange(word) <= box.string.length) {
        [box breakUndoCoalescing];
        [box insertText:put replacementRange:word];
    }
    [self.pane focusComposer];
}

- (BOOL)takesCommand:(SEL)command {
    if (!_open) return NO;
    if (command == @selector(moveUp:)) [_picker moveBy:-1];
    else if (command == @selector(moveDown:)) [_picker moveBy:1];
    else if (command == @selector(scrollPageUp:) || command == @selector(pageUp:)) [_picker moveBy:-8];
    else if (command == @selector(scrollPageDown:) || command == @selector(pageDown:)) [_picker moveBy:8];
    else if (command == @selector(insertNewline:) || command == @selector(insertTab:)) {
        if (_picker.selected >= 0) {
            [self pick:_picker.selected];
        } else if (_typed.kind != Acp::Typed::Kind::File || _files.current) {
            [self dismiss];   // nothing to pick: the next Return sends
        }
    } else if (command == @selector(cancelOperation:)) {
        [self dismiss];
    } else {
        return NO;
    }
    return YES;
}

- (void)dismiss {
    _dismissed = YES;
    _dismissedAt = _typed.start;
    [self closePicker];
}

@end
