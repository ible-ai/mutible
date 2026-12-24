// MarkdownGraphviz.mm — see MarkdownGraphviz.h.
#import "MarkdownGraphviz.h"
#import "AppSettings.h"
#import "GraphvizDraw.h"
#import "MarkdownImage.h"  // MCMarkdownImage
#include "GraphvizRender.h"
#include <string>

static NSString *const MCGraphvizPictureNotification = @"MCGraphvizPictureNotification";

static NSString *NSFromStd(const std::string &s) {
    return [[NSString alloc] initWithBytes:s.data() length:s.size() encoding:NSUTF8StringEncoding] ?: @"";
}

// What is known of a picture, by its key: its PDF, or why it could not be
// drawn. In memory only (graphs draw quickly), at most kKept pictures.
static const NSUInteger kKept = 100;
static NSMutableDictionary<NSString *, NSData *> *gPdfs;
static NSMutableArray<NSString *> *gPdfOrder;
static NSMutableDictionary<NSString *, NSString *> *gFailures;
static NSMutableSet<NSString *> *gUnderWay;
static NSMutableArray<NSArray<NSString *> *> *gQueue;   // @[key, source, foreground]
static BOOL gRunning;

static void MCSetUp(void) {
    if (gPdfs) return;
    gPdfs = [NSMutableDictionary dictionary];
    gPdfOrder = [NSMutableArray array];
    gFailures = [NSMutableDictionary dictionary];
    gUnderWay = [NSMutableSet set];
    gQueue = [NSMutableArray array];
}

BOOL MCGraphvizPictureIsReady(NSString *key) {
    MCSetUp();
    return key && gPdfs[key] != nil;
}

static void MCRunNext(void);

static void MCSettle(NSString *key, NSData *pdf, NSString *error) {
    gRunning = NO;
    [gUnderWay removeObject:key];
    if (pdf) {
        gPdfs[key] = pdf;
        [gPdfOrder addObject:key];
        while (gPdfOrder.count > kKept) {
            [gPdfs removeObjectForKey:gPdfOrder.firstObject];
            [gPdfOrder removeObjectAtIndex:0];
        }
    } else {
        gFailures[key] = error ?: @"the graph could not be drawn";
    }
    [[NSNotificationCenter defaultCenter] postNotificationName:MCGraphvizPictureNotification
                                                        object:[NSSet setWithObject:key]];
    MCRunNext();
}

// One graph at a time: drawn as SVG, themed, made a PDF.
static void MCRunNext(void) {
    if (gRunning || gQueue.count == 0) return;
    NSArray<NSString *> *job = gQueue.firstObject;
    [gQueue removeObjectAtIndex:0];
    gRunning = YES;
    MCGraphvizDrawSvg(job[1], ^(NSString *svg, NSString *problem, NSString *drawer) {
        if (!svg) {
            if (!drawer) {   // nothing can draw now: asked again on a later page
                gRunning = NO;
                [gUnderWay removeObject:job[0]];
                MCRunNext();
                return;
            }
            const Graphviz::Problem p = Graphviz::problemFrom(problem.UTF8String ?: "");
            NSString *why = NSFromStd(p.message);
            if (p.line > 0) why = [NSString stringWithFormat:@"line %d: %@", p.line, why];
            MCSettle(job[0], nil, why.length ? why : @"the graph could not be drawn");
            return;
        }
        NSString *themed = NSFromStd(Graphviz::themed(svg.UTF8String ?: "", job[2].UTF8String ?: ""));
        MCGraphvizPdfOfSvg(themed, ^(NSData *pdf, NSString *error) {
            NSImage *image = pdf ? [[NSImage alloc] initWithData:pdf] : nil;
            if (pdf && !(image.size.width > 0)) error = @"the picture could not be shown";
            MCSettle(job[0], image.size.width > 0 ? pdf : nil, error);
        });
    });
}

static NSString *MCForeground(BOOL dark) {
    if (!dark) return @"";
    NSColor *c = [[[AppSettings shared] text:Surface::Editor] colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    if (!c) return @"#CCCCCC";
    return [NSString stringWithFormat:@"#%02X%02X%02X", (int)lround(c.redComponent * 255),
                                      (int)lround(c.greenComponent * 255), (int)lround(c.blueComponent * 255)];
}

@implementation MCMarkdownGraphviz {
    BOOL _dark, _noted;
    NSString *_drawer, *_foreground;
    NSMutableSet<NSString *> *_awaited;
    BOOL _renderQueued;
    id _observer;
}

- (instancetype)init {
    if ((self = [super init])) {
        __weak MCMarkdownGraphviz *weakSelf = self;
        _observer = [[NSNotificationCenter defaultCenter]
            addObserverForName:MCGraphvizPictureNotification object:nil queue:nil
                    usingBlock:^(NSNotification *n) { [weakSelf drawn:n.object]; }];
    }
    return self;
}

- (void)dealloc {
    [[NSNotificationCenter defaultCenter] removeObserver:_observer];
}

- (void)beginPageDark:(BOOL)dark {
    MCSetUp();
    _dark = dark;
    _drawer = MCGraphvizDrawer();
    _foreground = MCForeground(dark);
    _noted = NO;
    _awaited = [NSMutableSet set];
}

- (NSAttributedString *)pictureForRuns:(const std::vector<MdRun> &)runs
                                    at:(size_t)i
                                   end:(size_t *)end
                               lineKey:(NSAttributedStringKey)lineKey
                             complaint:(NSString **)complaint
                                   key:(NSString **)key {
    *complaint = nil;
    *key = nil;
    if (!_drawer || i >= runs.size() || !Graphviz::isGraphvizRun(runs[i])) return nil;
    if (i > 0 && Graphviz::isGraphvizRun(runs[i - 1])) return nil;   // not the block's first run
    size_t e = i;
    std::string source;
    while (e < runs.size() && Graphviz::isGraphvizRun(runs[e])) source += runs[e++].text;
    NSString *k = NSFromStd(Graphviz::key(source, _drawer.UTF8String, _foreground.UTF8String));
    NSData *pdf = gPdfs[k];
    NSImage *image = pdf ? [[NSImage alloc] initWithData:pdf] : nil;
    if (!(image.size.width > 0)) {
        if (gFailures[k]) {
            *complaint = gFailures[k];
            return nil;
        }
        *key = k;
        [_awaited addObject:k];
        if (![gUnderWay containsObject:k]) {
            [gUnderWay addObject:k];
            [gQueue addObject:@[k, NSFromStd(source), _foreground]];
        }
        return nil;
    }
    *end = e;
    MCMarkdownImage *att = [[MCMarkdownImage alloc] initWithPicture:image];
    NSMutableParagraphStyle *ps = [NSMutableParagraphStyle new];
    ps.alignment = NSTextAlignmentCenter;
    ps.paragraphSpacingBefore = 4;
    ps.paragraphSpacing = 8;
    NSMutableAttributedString *pic = [[NSMutableAttributedString alloc]
        initWithAttributedString:[NSAttributedString attributedStringWithAttachment:att]];
    [pic appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n"]];
    const NSRange all = NSMakeRange(0, pic.length);
    [pic addAttribute:NSParagraphStyleAttributeName value:ps range:all];
    if (runs[i].line >= 0 && lineKey) [pic addAttribute:lineKey value:@(runs[i].line) range:all];
    return pic;
}

- (NSAttributedString *)downloadNoteForRuns:(const std::vector<MdRun> &)runs
                                         at:(size_t)i
                                       font:(NSFont *)font
                                      color:(NSColor *)color
                                  linkColor:(NSColor *)linkColor {
    if (_drawer || _noted || i >= runs.size() || !Graphviz::isGraphvizRun(runs[i])) return nil;
    for (size_t k = 0; k < i; k++)   // the page's first graph only
        if (Graphviz::isGraphvizRun(runs[k])) return nil;
    NSString *link = nil;
    NSString *text = MCGraphvizMissingNote(&link);
    if (!text) return nil;
    _noted = YES;
    NSMutableParagraphStyle *ps = [NSMutableParagraphStyle new];
    ps.paragraphSpacing = 6;
    NSDictionary *muted = @{NSFontAttributeName: font, NSForegroundColorAttributeName: color,
                            NSParagraphStyleAttributeName: ps};
    NSMutableAttributedString *note = [[NSMutableAttributedString alloc] initWithString:text attributes:muted];
    if (link) {
        NSMutableDictionary *a = [muted mutableCopy];
        a[NSLinkAttributeName] = MCGraphvizDownloadLink;
        a[NSForegroundColorAttributeName] = linkColor;
        [note appendAttributedString:[[NSAttributedString alloc] initWithString:link attributes:a]];
    }
    [note appendAttributedString:[[NSAttributedString alloc] initWithString:@"\n" attributes:muted]];
    return note;
}

- (void)endPage {
    MCRunNext();
}

- (void)drawn:(NSSet<NSString *> *)keys {
    if (!_awaited.count || ![_awaited intersectsSet:keys]) return;
    [_awaited minusSet:keys];
    if (_renderQueued) return;
    _renderQueued = YES;
    __weak MCMarkdownGraphviz *weakSelf = self;
    dispatch_after(dispatch_time(DISPATCH_TIME_NOW, (int64_t)(0.05 * NSEC_PER_SEC)),
                   dispatch_get_main_queue(), ^{
        MCMarkdownGraphviz *s = weakSelf;
        if (!s) return;
        s->_renderQueued = NO;
        if (s.onArrived) s.onArrived();
    });
}

- (void)forget {
    _awaited = nil;
}

@end
