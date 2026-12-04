// EditorController+MultiSelect.mm — several tree rows or tabs selected at
// once, and Compare Selected.
//
// The tree takes Command-click and Shift-click as Finder and VS Code do
// (ClickOutline keeps the order rows were picked in); a right click acts
// on the whole selection when its row is in it, else on that row alone
// (MultiSelect::actedOn). Move to Trash, a drag, Copy Path, Copy Relative
// Path and Reveal in Finder take every row; Rename takes one.
//
// The tab strips take Command-click: the tab on show and each tab clicked
// are selected (either group's), drawn tinted, until a plain click on a
// tab. Nothing else changes: the tab on show stays on show.
//
// Compare Selected (compareSelected, Option+Shift+Cmd+D, the tree's and
// the tabs' right click) shows two files side by side in a comparison tab
// (CompareView.h), the first picked on the left. A file open in a tab is
// compared as the tab has it, unsaved changes included; any other is read
// from disk, off the main thread.
#import "EditorController+Private.h"
#import "EditorController+MultiSelectIvars.h"
#import "CompareView.h"
#import "EditorTab.h"
#import "FileTree.h"
#import "FileViewers.h"
#import "TabStrip.h"

#include "MultiSelect.h"

// Files larger than this are not read for a comparison (the diff command's limit).
static const unsigned long long kMaxCompareBytes = 16ull * 1024 * 1024;

static std::vector<std::string> MCPathStrings(NSArray<NSString *> *paths) {
    std::vector<std::string> out;
    for (NSString *p in paths) out.push_back(p.UTF8String ?: "");
    return out;
}

// One side of a comparison: a tab's text as it stands, or a file to read.
@interface MCCompareSide : NSObject
@property(nonatomic, copy) NSString *path;    // nil for an untitled tab
@property(nonatomic, copy) NSString *label;
@property(nonatomic, copy) NSString *text;    // nil: read `path` from disk
@end
@implementation MCCompareSide
@end

@implementation EditorController (MultiSelect)

// ------------------------------------------------------------ the tree

- (NSArray<FileItem *> *)treeActedOnItems {
    ClickOutline *tree = self.outline;
    NSArray *picked = [tree orderedSelectedItems];
    const NSInteger clickedRow = tree.clickedRow;
    id clicked = clickedRow >= 0 ? [tree itemAtRow:clickedRow] : nil;
    if (!picked.count) {
        // Nothing selected that has a path: the clicked or selected row, as before.
        const NSInteger row = clickedRow >= 0 ? clickedRow : tree.selectedRow;
        id item = row >= 0 ? [tree itemAtRow:row] : nil;
        return [item isKindOfClass:FileItem.class] ? @[item] : @[];
    }
    NSMutableDictionary<NSString *, FileItem *> *byPath = [NSMutableDictionary dictionary];
    NSMutableArray<NSString *> *paths = [NSMutableArray array];
    for (FileItem *it in picked) {
        byPath[it.path] = it;
        [paths addObject:it.path];
    }
    NSString *clickedPath = [clicked isKindOfClass:FileItem.class] ? [clicked path] : nil;
    if (clicked && !clickedPath) return @[];   // a row with no file (none today)
    if (clickedPath) byPath[clickedPath] = byPath[clickedPath] ?: clicked;
    NSMutableArray<FileItem *> *out = [NSMutableArray array];
    for (const std::string &p : MultiSelect::actedOn(MCPathStrings(paths), clickedPath.UTF8String ?: "")) {
        FileItem *it = byPath[@(p.c_str())];
        if (it) [out addObject:it];
    }
    return out;
}

- (NSArray<NSString *> *)treeActedOnPaths {
    NSMutableArray<NSString *> *paths = [NSMutableArray array];
    for (FileItem *it in [self treeActedOnItems]) [paths addObject:it.path];
    return paths;
}

- (NSArray<NSString *> *)outermostPaths:(NSArray<NSString *> *)paths {
    NSMutableArray<NSString *> *out = [NSMutableArray array];
    for (const std::string &p : MultiSelect::outermost(MCPathStrings(paths)))
        [out addObject:@(p.c_str())];
    return out;
}

- (BOOL)treeItemsCompare:(NSArray<FileItem *> *)items {
    if (items.count != 2) return NO;
    for (FileItem *it in items)
        if (it.isDir || [self isWorktreeRowOrNode:it]) return NO;
    return YES;
}

// Several rows to the Trash: one question naming how many, then each in
// turn (a folder and a file inside it are one). Over SSH the host deletes
// each, asking about each, as one row's Delete does (it has no Trash).
- (void)trashTreeItems:(NSArray<FileItem *> *)items {
    for (FileItem *it in items)
        if ([self isWorktreeRowOrNode:it]) {
            NSBeep();
            [self showStatusNote:@"A worktree is not moved to the Trash here: its agent's uncommitted "
                                 @"work would go with it"];
            return;
        }
    NSMutableArray<NSString *> *all = [NSMutableArray array];
    for (FileItem *it in items) [all addObject:it.path];
    NSArray<NSString *> *paths = [self outermostPaths:all];
    if (paths.count == 1) { [self trashPath:paths.firstObject]; return; }
    if ([self remoteWorkspace]) {
        for (NSString *p in paths) [self trashPath:p];
        return;
    }
    NSAlert *a = [[NSAlert alloc] init];
    a.messageText = [NSString stringWithFormat:@"Move %lu items to the Trash?",
                     (unsigned long)paths.count];
    NSMutableArray<NSString *> *names = [NSMutableArray array];
    for (NSString *p in paths) {
        if (names.count == 8) {
            [names addObject:[NSString stringWithFormat:@"and %lu more",
                              (unsigned long)(paths.count - 8)]];
            break;
        }
        [names addObject:p.lastPathComponent];
    }
    a.informativeText = [names componentsJoinedByString:@"\n"];
    [a addButtonWithTitle:@"Move to Trash"];
    [a addButtonWithTitle:@"Cancel"];
    if ([a runModal] != NSAlertFirstButtonReturn) return;
    NSMutableArray<NSString *> *problems = [NSMutableArray array];
    for (NSString *p in paths) {
        NSString *why = [self moveToTrashNow:p];
        if (why) [problems addObject:[NSString stringWithFormat:@"%@: %@", p.lastPathComponent, why]];
    }
    [self refreshTree:nil];
    if (problems.count) [self warn:[problems componentsJoinedByString:@"\n"]];
}

// ------------------------------------------------------------ the tabs

// The selected tabs still open, in the order picked.
- (NSArray<MCTab *> *)selectedTabs {
    NSMutableArray<MCTab *> *open = [NSMutableArray array];
    for (MCTab *t in _selectedTabs)
        if ([self holdsTab:t] && ![open containsObject:t]) [open addObject:t];
    if (open.count != _selectedTabs.count) _selectedTabs = open;
    return open;
}

- (void)strip:(MCTabStrip *)strip commandClickedTab:(NSInteger)i {
    NSArray<MCTab *> *group = strip == self.tabStrip ? [self groupTabs] : [self parkedTabs];
    if (i < 0 || i >= (NSInteger)group.count) return;
    MCTab *t = group[(NSUInteger)i];
    NSMutableArray<MCTab *> *sel = [[self selectedTabs] mutableCopy];
    // The first Command-click starts from the tab on show.
    if (!sel.count && _activeTab && _activeTab != t) [sel addObject:_activeTab];
    if ([sel containsObject:t]) [sel removeObject:t];
    else [sel addObject:t];
    _selectedTabs = sel;
    [self reloadTabStrip];   // both strips draw it
}

- (void)clearSelectedTabs {
    if (!_selectedTabs.count) return;
    _selectedTabs = nil;
    [self reloadTabStrip];
}

- (NSIndexSet *)selectedTabIndexesInGroup:(int)group {
    NSArray<MCTab *> *sel = [self selectedTabs];
    if (!sel.count) return nil;
    NSMutableIndexSet *out = [NSMutableIndexSet indexSet];
    const std::vector<Model::DocId> &ids = _win->tabs(group);
    for (size_t k = 0; k < ids.size(); k++) {
        MCTab *t = [self tabWithId:ids[k]];
        if (t && [sel containsObject:t]) [out addIndex:k];
    }
    return out;
}

- (BOOL)tabMenuComparesTab:(MCTab *)t {
    NSArray<MCTab *> *sel = [self selectedTabs];
    return sel.count == 2 && [sel containsObject:t];
}

// ------------------------------------------------------- Compare Selected

// Where the command came from: a right click in the tree, a tab's right
// click, else the tree while it has the keyboard, else the selected tabs
// when there are two or more, else the tree when two rows are selected.
- (void)compareSelected:(id)sender {
    NSMenuItem *item = [sender isKindOfClass:NSMenuItem.class] ? sender : nil;
    BOOL fromTree = NO;
    if (item.menu && item.menu == self.outline.menu) fromTree = YES;
    else if ([item.representedObject isKindOfClass:MCTab.class]) fromTree = NO;
    else {
        NSResponder *fr = self.window.firstResponder;
        NSView *v = [fr isKindOfClass:NSView.class] ? (NSView *)fr : nil;
        if (v && (v == self.outline || [v isDescendantOf:self.outline])) fromTree = YES;
        else if ([self selectedTabs].count >= 2) fromTree = NO;
        else if (self.outline.selectedRowIndexes.count >= 2) fromTree = YES;
    }
    if (fromTree) [self compareTreeSelection];
    else [self compareSelectedTabs];
}

- (void)compareTreeSelection {
    NSArray<FileItem *> *items = [self treeActedOnItems];
    NSMutableArray<NSString *> *paths = [NSMutableArray array];
    for (FileItem *it in items) {
        if (it.isDir || [self isWorktreeRowOrNode:it]) {
            NSBeep();
            [self showStatusNote:@"Compare Selected compares files, not folders."];
            return;
        }
        [paths addObject:it.path];
    }
    const MultiSelect::Pair pair = MultiSelect::comparePair(MCPathStrings(paths));
    if (!pair.ok) {
        NSBeep();
        [self showStatusNote:@(pair.why.c_str())];
        return;
    }
    MCCompareSide *left = [self compareSideForPath:@(pair.left.c_str())];
    MCCompareSide *right = [self compareSideForPath:@(pair.right.c_str())];
    if (!left || !right) return;
    [self compareLeft:left right:right];
}

- (void)compareSelectedTabs {
    NSArray<MCTab *> *sel = [self selectedTabs];
    std::vector<std::string> ids;
    for (MCTab *t in sel) ids.push_back(std::to_string(t.docId));
    const MultiSelect::Pair pair = MultiSelect::comparePair(ids);
    if (!pair.ok) {
        NSBeep();
        [self showStatusNote:@(pair.why.c_str())];
        return;
    }
    MCTab *a = nil, *b = nil;
    for (MCTab *t in sel) {
        const std::string id = std::to_string(t.docId);
        if (id == pair.left) a = t;
        if (id == pair.right) b = t;
    }
    MCCompareSide *left = [self compareSideForTab:a];
    MCCompareSide *right = [self compareSideForTab:b];
    if (!left || !right) return;
    [self compareLeft:left right:right];
}

// A tab that shows its file as text: not a picture, PDF, player, diff,
// page, or a viewer without text.
static BOOL MCTabComparesAsText(MCTab *t) {
    if (!t || t.isImage || t.isPDF || t.isMedia || t.isDiff || t.page) return NO;
    switch (t.viewerKind) {
    case MCViewerQuickLook:
    case MCViewerCsvLarge:
    case MCViewerSqlite:
        return NO;
    default:
        return YES;
    }
}

- (NSString *)compareLabelForPath:(NSString *)path {
    NSString *rel = [self pathFromRoot:path];
    return rel && ![rel isEqualToString:@"."] ? rel : path.lastPathComponent;
}

- (MCCompareSide *)compareSideForTab:(MCTab *)t {
    if (!MCTabComparesAsText(t)) {
        NSBeep();
        [self showStatusNote:@"Compare Selected compares text files."];
        return nil;
    }
    MCCompareSide *side = [MCCompareSide new];
    side.path = t.untitled ? nil : t.currentPath;
    side.label = side.path ? [self compareLabelForPath:side.path] : @"Untitled";
    if (t.loaded && t.hasSourceText) side.text = t.sourceText;   // unsaved changes included
    else if (!side.path) side.text = @"";
    else if ([self refuseOverSsh:@"Comparing a tab not read yet"]) return nil;
    return side;
}

- (MCCompareSide *)compareSideForPath:(NSString *)path {
    for (MCTab *t in [self tabs])
        if (t.currentPath && [t.currentPath isEqualToString:path] && MCTabComparesAsText(t) &&
            t.loaded && t.hasSourceText) {
            MCCompareSide *side = [MCCompareSide new];
            side.path = path;
            side.label = [self compareLabelForPath:path];
            side.text = t.sourceText;   // as the tab has it
            return side;
        }
    // Read from disk: this Mac's, so not in a window over SSH.
    if ([self refuseOverSsh:@"Comparing files that are not open in a tab"]) return nil;
    MCCompareSide *side = [MCCompareSide new];
    side.path = path;
    side.label = [self compareLabelForPath:path];
    return side;
}

// Reads what is still to read and lines the texts up off the main thread,
// then shows the comparison in a tab of its own.
- (void)compareLeft:(MCCompareSide *)left right:(MCCompareSide *)right {
    __weak EditorController *weakSelf = self;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        NSString *failure = nil;
        for (MCCompareSide *s in @[left, right]) {
            if (s.text) continue;
            MCDiskText *d = MCReadDiskText(s.path, kMaxCompareBytes);
            if (d.text) s.text = d.text;
            else if (!failure)
                failure = d.tooLarge
                    ? [NSString stringWithFormat:@"%@ is larger than 16 MB.", s.path.lastPathComponent]
                    : [NSString stringWithFormat:@"%@ could not be read as text.",
                                                 s.path.lastPathComponent];
        }
        MCComparison *cmp = nil;
        if (!failure) {
            cmp = [MCComparison new];
            cmp.leftText = left.text;
            cmp.rightText = right.text;
            cmp.leftLabel = left.label;
            cmp.rightLabel = right.label;
            cmp.path = right.path;
            cmp.fileName = (right.path ?: left.path).lastPathComponent;
            if (left.path && right.path) {   // both files again when the tab comes back
                cmp.leftPath = left.path;
                cmp.leftRev = @"";
                cmp.rightPath = right.path;
                cmp.rightRev = @"";
            }
            NSString *l = left.path.lastPathComponent ?: left.label;
            NSString *r = right.path.lastPathComponent ?: right.label;
            cmp.title = [NSString stringWithFormat:@"%@ ↔ %@", l, r];
            [cmp prepare];
        }
        dispatch_async(dispatch_get_main_queue(), ^{
            EditorController *me = weakSelf;
            if (!me) return;
            if (failure) {
                NSBeep();
                [me showStatusNote:failure];
                return;
            }
            [me showComparison:cmp preview:NO];
        });
    });
}

// The menu bar's item: enabled when two tree rows or two tabs are selected.
- (BOOL)validateMultiSelectItem:(NSMenuItem *)item enabled:(BOOL *)enabled {
    if (item.action != @selector(compareSelected:)) return NO;
    *enabled = [self selectedTabs].count == 2 || self.outline.selectedRowIndexes.count == 2;
    return YES;
}

@end
