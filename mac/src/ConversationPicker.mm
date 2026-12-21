// ConversationPicker.mm — see ConversationPicker.h.
#import "ConversationPicker.h"
#import "PanelFont.h"

static const FontElement kPanel = FontElement::Agents;
static const NSInteger kMostRows = 8;
static const CGFloat kInset = 4;

@interface MCPickerTable : NSTableView
@property(nonatomic, copy) void (^onPoint)(NSInteger row);
@end
@implementation MCPickerTable {
    NSTrackingArea *_area;
}
- (BOOL)acceptsFirstMouse:(NSEvent *)e { (void)e; return YES; }
- (BOOL)acceptsFirstResponder { return NO; }
- (void)updateTrackingAreas {
    [super updateTrackingAreas];
    if (_area) [self removeTrackingArea:_area];
    _area = [[NSTrackingArea alloc] initWithRect:NSZeroRect
                                         options:NSTrackingMouseMoved | NSTrackingActiveInKeyWindow |
                                                 NSTrackingInVisibleRect
                                           owner:self userInfo:nil];
    [self addTrackingArea:_area];
}
- (void)mouseMoved:(NSEvent *)e {
    const NSInteger row = [self rowAtPoint:[self convertPoint:e.locationInWindow fromView:nil]];
    if (row >= 0 && self.onPoint) self.onPoint(row);
}
@end

// The selected row in the accent, whoever has the keyboard.
@interface MCPickerRow : NSTableRowView
@property(nonatomic, strong) NSColor *tint;
@end
@implementation MCPickerRow
- (void)drawSelectionInRect:(NSRect)r {
    (void)r;
    [self.tint setFill];
    [[NSBezierPath bezierPathWithRoundedRect:NSInsetRect(self.bounds, 3, 0) xRadius:4 yRadius:4] fill];
}
- (BOOL)isEmphasized { return NO; }
@end

@interface MCConversationPicker () <NSTableViewDataSource, NSTableViewDelegate>
@end

@implementation MCConversationPicker {
    NSScrollView *_scroll;
    MCPickerTable *_table;
    NSTextField *_label;
    NSArray<NSAttributedString *> *_rows;
    NSColor *_text;
}

- (BOOL)isFlipped { return YES; }

- (instancetype)initWithFrame:(NSRect)frame {
    if (!(self = [super initWithFrame:frame])) return nil;
    self.wantsLayer = YES;
    self.layer.cornerRadius = 6;
    self.layer.borderWidth = 1;
    self.layer.masksToBounds = YES;
    _rows = @[];
    _message = @"";
    _text = NSColor.textColor;
    _table = [[MCPickerTable alloc] initWithFrame:NSZeroRect];
    [_table addTableColumn:[[NSTableColumn alloc] initWithIdentifier:@"row"]];
    _table.headerView = nil;
    _table.style = NSTableViewStylePlain;
    _table.intercellSpacing = NSZeroSize;
    _table.backgroundColor = NSColor.clearColor;
    _table.columnAutoresizingStyle = NSTableViewUniformColumnAutoresizingStyle;
    _table.allowsEmptySelection = NO;
    _table.dataSource = self;
    _table.delegate = self;
    _table.target = self;
    _table.action = @selector(clicked:);
    __weak MCConversationPicker *weakSelf = self;
    _table.onPoint = ^(NSInteger row) { [weakSelf select:row scroll:NO]; };
    _scroll = [[NSScrollView alloc] initWithFrame:NSZeroRect];
    _scroll.hasVerticalScroller = YES;
    _scroll.autohidesScrollers = YES;
    _scroll.drawsBackground = NO;
    _scroll.borderType = NSNoBorder;
    _scroll.documentView = _table;
    [self addSubview:_scroll];
    _label = [NSTextField labelWithString:@""];
    _label.lineBreakMode = NSLineBreakByTruncatingTail;
    [self addSubview:_label];
    return self;
}

- (CGFloat)rowHeight { return MCPanelHeight(kPanel, 22, 12); }
- (CGFloat)wantedHeight {
    return MAX(1, MIN((NSInteger)_rows.count, kMostRows)) * [self rowHeight] + 2 * kInset;
}

- (void)setBackground:(NSColor *)background text:(NSColor *)text {
    _text = text;
    self.layer.backgroundColor = background.CGColor;
    self.layer.borderColor = [text colorWithAlphaComponent:0.25].CGColor;
    _label.textColor = [text colorWithAlphaComponent:0.62];
    _label.font = MCPanelFont(kPanel, 12);
    _table.rowHeight = [self rowHeight];
    [_table reloadData];
}

- (void)showRows:(NSArray<NSAttributedString *> *)rows
        selected:(NSInteger)selected
         message:(NSString *)message {
    _rows = [rows copy];
    _message = rows.count ? @"" : [message copy];
    _label.stringValue = _message;
    _label.hidden = rows.count > 0;
    _scroll.hidden = rows.count == 0;
    [_table reloadData];
    if (rows.count) [self select:MIN(MAX(selected, 0), (NSInteger)rows.count - 1) scroll:YES];
    self.needsLayout = YES;
}

- (NSInteger)selected { return _rows.count ? _table.selectedRow : -1; }

- (void)select:(NSInteger)row scroll:(BOOL)scroll {
    if (row < 0 || row >= (NSInteger)_rows.count) return;
    if (row != _table.selectedRow)
        [_table selectRowIndexes:[NSIndexSet indexSetWithIndex:(NSUInteger)row] byExtendingSelection:NO];
    if (scroll) [_table scrollRowToVisible:row];
}

- (void)moveBy:(NSInteger)rows {
    if (!_rows.count) return;
    [self select:MIN(MAX(_table.selectedRow + rows, 0), (NSInteger)_rows.count - 1) scroll:YES];
}

- (void)clicked:(id)sender {
    (void)sender;
    const NSInteger row = _table.clickedRow;
    if (row >= 0 && row < (NSInteger)_rows.count && self.onPick) self.onPick(row);
}

- (void)layout {
    [super layout];
    const NSRect inside = NSInsetRect(self.bounds, 0, kInset);
    _scroll.frame = inside;
    _table.tableColumns[0].width = NSWidth(inside);
    [_label sizeToFit];
    const CGFloat h = NSHeight(_label.frame);
    _label.frame = NSMakeRect(8, round((NSHeight(self.bounds) - h) / 2), MAX(0, NSWidth(inside) - 16), h);
    if (_rows.count) [_table scrollRowToVisible:_table.selectedRow];
}

- (NSInteger)numberOfRowsInTableView:(NSTableView *)t {
    (void)t;
    return (NSInteger)_rows.count;
}
- (NSTableRowView *)tableView:(NSTableView *)t rowViewForRow:(NSInteger)row {
    (void)t;
    (void)row;
    MCPickerRow *r = [MCPickerRow new];
    r.tint = [NSColor colorWithSRGBRed:0x4E / 255.0 green:0xA1 / 255.0 blue:0xF7 / 255.0 alpha:0.28];
    return r;
}
- (NSView *)tableView:(NSTableView *)t viewForTableColumn:(NSTableColumn *)column row:(NSInteger)row {
    (void)t;
    (void)column;
    NSTableCellView *cell = [NSTableCellView new];
    NSTextField *f = [NSTextField labelWithAttributedString:_rows[(NSUInteger)row]];
    f.lineBreakMode = NSLineBreakByTruncatingTail;
    f.autoresizingMask = NSViewWidthSizable;
    const CGFloat h = NSHeight(f.frame), rowH = [self rowHeight];
    cell.frame = NSMakeRect(0, 0, 200, rowH);
    f.frame = NSMakeRect(8, round((rowH - h) / 2), 184, h);
    [cell addSubview:f];
    cell.textField = f;
    return cell;
}

- (NSArray<NSString *> *)rows { return [_rows valueForKey:@"string"]; }
- (NSTableView *)table { return _table; }

@end
