// MarkdownMathSuite.mm — `make guitest SUITES=markdown_math`: a typeset
// formula as the preview draws it, without tectonic. The suite writes a
// batch into the math cache itself (a one-page PDF and the index line
// MarkdownMath.mm reads), opens a Markdown file holding that formula, and
// checks the preview shows an MCMathAttachment of the page's size, drawn in
// the editor's text color and following it when the setting changes, with
// the stand-in tectonic never run. MC_GUI_REAL_TECTONIC=<a tectonic> adds a
// real batch where one formula tries to change the next ($ inside braces
// closes its box early, then \def): it fails, and the formulas after it are
// typeset as they would be alone. A stand-in tectonic printing download
// lines slowly checks that the line at the top of the page counts them on
// a first run.
#import "Harness.h"
#import "AppSettings.h"
#import "EditorController.h"
#import "EditorController+Private.h"   // closeTab:prompt:
#import "MarkdownMath.h"
#include "MathTex.h"
#include <sys/stat.h>

namespace {

NSString *Fixture(NSString *name) {
    return [MCGuiProject() stringByAppendingPathComponent:[@"mdmath" stringByAppendingPathComponent:name]];
}

NSTextView *Text(EditorController *c) { return [c valueForKey:@"textView"]; }

// The math pictures on show, in text order, with where each is.
NSArray<NSArray *> *Pictures(EditorController *c) {
    NSTextStorage *st = Text(c).textStorage;
    NSMutableArray *out = [NSMutableArray array];
    [st enumerateAttribute:NSAttachmentAttributeName inRange:NSMakeRange(0, st.length) options:0
                usingBlock:^(id v, NSRange r, BOOL *stop) {
        (void)stop;
        if ([v isKindOfClass:MCMathAttachment.class]) [out addObject:@[v, @(r.location)]];
    }];
    return out;
}

// A one-page PDF `size` points big, black ink over the middle half of it.
NSData *InkPage(NSSize size) {
    NSMutableData *data = [NSMutableData data];
    CGDataConsumerRef consumer = CGDataConsumerCreateWithCFData((__bridge CFMutableDataRef)data);
    CGRect box = CGRectMake(0, 0, size.width, size.height);
    CGContextRef ctx = CGPDFContextCreate(consumer, &box, NULL);
    CGPDFContextBeginPage(ctx, NULL);
    CGContextSetRGBFillColor(ctx, 0, 0, 0, 1);
    CGContextFillRect(ctx, CGRectInset(box, size.width / 4, size.height / 4));
    CGPDFContextEndPage(ctx);
    CGPDFContextClose(ctx);
    CGContextRelease(ctx);
    CGDataConsumerRelease(consumer);
    return data;
}

// The color, as drawn, at the middle of the character at `index` in the
// text view, or `left` of its width left of the middle.
NSColor *DrawnAt(NSTextView *tv, NSUInteger index, CGFloat left) {
    NSLayoutManager *lm = tv.layoutManager;
    NSRange glyphs = [lm glyphRangeForCharacterRange:NSMakeRange(index, 1) actualCharacterRange:NULL];
    NSRect r = [lm boundingRectForGlyphRange:glyphs inTextContainer:tv.textContainer];
    r = NSOffsetRect(r, tv.textContainerOrigin.x, tv.textContainerOrigin.y);
    NSRect area = NSIntegralRect(NSInsetRect(r, -4, -4));
    NSBitmapImageRep *rep = [tv bitmapImageRepForCachingDisplayInRect:area];
    if (!rep) return nil;
    [tv cacheDisplayInRect:area toBitmapImageRep:rep];
    const CGFloat sx = rep.pixelsWide / area.size.width;
    const CGFloat x = NSMidX(r) - left * r.size.width - area.origin.x, y = NSMidY(r) - area.origin.y;   // flipped
    return [[rep colorAtX:(NSInteger)(x * sx) y:(NSInteger)(y * sx)]
        colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
}

BOOL Near(NSColor *a, NSColor *b, CGFloat tolerance) {
    a = [a colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    b = [b colorUsingColorSpace:NSColorSpace.sRGBColorSpace];
    return a && b && fabs(a.redComponent - b.redComponent) < tolerance &&
           fabs(a.greenComponent - b.greenComponent) < tolerance &&
           fabs(a.blueComponent - b.blueComponent) < tolerance;
}

}  // namespace

MC_GUI_SUITE(markdown_math) {
    __block EditorController *c = nil;
    __block NSString *tectonicBefore = nil;
    NSString *ran = [MCGuiScratch() stringByAppendingPathComponent:@"mdmath-tectonic-ran"];
    NSString *fake = [MCGuiScratch() stringByAppendingPathComponent:@"mdmath-tectonic"];
    NSString *page = Fixture(@"page.md");
    const NSSize size = NSMakeSize(40, 24);
    NSFileManager *fm = [NSFileManager defaultManager];

    MCGuiStep(@"a batch in the cache for $x^2$, a stand-in tectonic, the page open", ^{
        const char *was = getenv("MUTIBLE_TECTONIC");
        tectonicBefore = was ? @(was) : nil;
        MCGuiWriteFile(fake, [NSString stringWithFormat:@"#!/bin/sh\n/usr/bin/touch '%@'\nexit 1\n", ran]);
        chmod(fake.fileSystemRepresentation, 0755);
        MCSetEnv("MUTIBLE_TECTONIC", fake.fileSystemRepresentation);
        MCGuiSetSettings(@"lsp.enabled = false\n");

        NSString *dir = MCMathCacheDirectory();
        GCHECK([dir hasPrefix:MCGuiScratch()]);   // the scratch world's, never the user's
        [fm createDirectoryAtPath:dir withIntermediateDirectories:YES attributes:nil error:nil];
        NSString *batch = [dir stringByAppendingPathComponent:@"000000000000001-mdmath"];
        GCHECK([InkPage(size) writeToFile:[batch stringByAppendingPathExtension:@"pdf"] atomically:YES]);
        NSString *index = [NSString stringWithFormat:@"mutible-math-index 1\n%@ 1 6.0000\n",
                                                     MCMathKey(@"x^2", NO)];
        GCHECK([index writeToFile:[batch stringByAppendingPathExtension:@"idx"] atomically:YES
                         encoding:NSUTF8StringEncoding error:nil]);
        MCMathReloadCache();

        MCGuiWriteFile(page, @"Inline $x^2$ here.\n");
        c = MCGuiController();
        GCHECK([c showFile:page]);
    });
    MCGuiWait(@"the formula is a picture", 10, ^BOOL { return Pictures(c).count == 1; });
    MCGuiStep(@"the cache's page, its size and baseline, drawn in the text color", ^{
        NSArray *pic = Pictures(c).firstObject;
        MCMathAttachment *att = pic[0];
        GCHECK(!att.formula.failed);
        GCHECK(fabs(att.formula.size.width - size.width) < 0.01 &&
               fabs(att.formula.size.height - size.height) < 0.01);
        GCHECK(fabs(att.formula.descent - 6) < 0.001);
        // The text the formula stood for is gone from the page.
        GCHECK(![Text(c).string containsString:@"x^2"]);
        NSTextView *tv = Text(c);
        [tv.layoutManager ensureLayoutForTextContainer:tv.textContainer];
        NSColor *ink = [[AppSettings shared] text:Surface::Editor];
        NSColor *bg = [[AppSettings shared] background:Surface::Editor];
        const NSUInteger at = [pic[1] unsignedIntegerValue];
        NSColor *middle = DrawnAt(tv, at, 0);
        // Outside the inked half, still inside the page: the background.
        NSColor *edge = DrawnAt(tv, at, 0.4);
        MCGuiNote(@"ink %@, drawn %@, beside it %@", ink, middle, edge);
        GCHECK(Near(middle, ink, 0.25));
        // The view paints no background of its own (the scroll view's
        // backdrop does), so beside the ink is clear, or the background.
        GCHECK(edge && (edge.alphaComponent < 0.1 || Near(edge, bg, 0.25)));
        GCHECK(!Near(ink, bg, 0.3) && middle.alphaComponent > 0.9);
        MCGuiSetSettings(@"lsp.enabled = false\neditor.text = #FF8000\n");
    });
    MCGuiWait(@"another text color: the formula follows it", 10, ^BOOL {
        NSArray *pic = Pictures(c).firstObject;
        // cacheDisplayInRect: shifts colors a little (0.19 in blue here).
        return pic && Near(DrawnAt(Text(c), [pic[1] unsignedIntegerValue], 0),
                           [NSColor colorWithSRGBRed:1 green:0.5 blue:0 alpha:1], 0.25);
    });
    MCGuiPause(0.5);   // before a negative check: tectonic must not start
    MCGuiStep(@"nothing was typeset: the stand-in tectonic never ran", ^{
        GCHECK(![fm fileExistsAtPath:ran]);
        MCGuiSetSettings(@"lsp.enabled = false\n");
    });

    // Export as HTML: the cached formula is its picture in the page, the
    // one the stand-in tectonic cannot typeset is its TeX, and the status
    // line says so once.
    NSString *exportMd = Fixture(@"export.md");
    NSString *exported = Fixture(@"export.html");
    NSString *exportSource = @"A $x^2$ and $\\beta_9$ here.\n";
    MCGuiStep(@"Export as HTML… with one formula cached and one tectonic cannot typeset", ^{
        MCGuiWriteFile(exportMd, exportSource);
        GCHECK([c showFile:exportMd]);
        [fm removeItemAtPath:exported error:nil];
        MCHtmlExportPathChooser = ^NSString *(NSString *s) {
            (void)s;
            return exported;
        };
        [c exportMarkdownHtml:nil];
        MCHtmlExportPathChooser = nil;
    });
    MCGuiWait(@"the page is written", 20, ^BOOL {
        NSTextField *note = [c valueForKey:@"settingsLabel"];
        return [fm fileExistsAtPath:exported] && [note.stringValue hasPrefix:@"Exported"];
    });
    MCGuiStep(@"x^2 is the cache's picture, \\beta_9 its TeX, and the status line says why", ^{
        NSString *html = [NSString stringWithContentsOfFile:exported encoding:NSUTF8StringEncoding
                                                      error:nil];
        NSTextField *note = [c valueForKey:@"settingsLabel"];
        MCGuiNote(@"status: %@", note.stringValue);
        GCHECK([note.stringValue hasPrefix:@"Exported export.html, 1 formula as TeX: "]);
        GCHECK(html.length > 0);
        // The page is the core's, with the cache's pictures.
        NSMutableArray<NSString *> *reasons = [NSMutableArray array];
        const std::string want = MarkdownHtml::page(exportSource.UTF8String, "export.md",
                                                    MCMathExportPictures(MCMathScaleFor(1), reasons));
        GCHECK([html isEqualToString:@(want.c_str())]);
        GCHECK(reasons.count == 1);
        // One picture, sized as the preview sizes it, its TeX kept.
        NSString *head = @"<span class=\"math inline\"><img class=\"math-picture\" "
                         @"src=\"data:image/png;base64,";
        GCHECK([html componentsSeparatedByString:head].count == 2);
        NSString *style = [NSString stringWithFormat:@"alt=\"x^2\" style=\"width: %s"
                                                     @"em; vertical-align: -%sem; margin: 0 -%sem\">"
                                                     @"<span class=\"math-tex\" aria-hidden=\"true\">"
                                                     @"\\(x^2\\)</span></span>",
                           MarkdownHtml::decimal(size.width * MCMathScaleFor(1)).c_str(),
                           MarkdownHtml::decimal(6 * MCMathScaleFor(1)).c_str(),
                           MarkdownHtml::decimal(MathTex::kPadPt * 72.0 / 72.27 * MCMathScaleFor(1)).c_str()];
        MCGuiNote(@"want %@", style);
        GCHECK([html containsString:style]);
        GCHECK([html containsString:@"<span class=\"math inline\">\\(\\beta_9\\)</span>"]);
        GCHECK(![html containsString:@"<script"] && ![html containsString:@"<link "]);
        // The picture is the page's ink, black on clear, at 6 pixels a point.
        const NSRange at = [html rangeOfString:head];
        if (at.location == NSNotFound) return;
        NSString *rest = [html substringFromIndex:NSMaxRange(at)];
        NSString *b64 = [rest substringToIndex:[rest rangeOfString:@"\""].location];
        NSData *png = [[NSData alloc] initWithBase64EncodedString:b64 options:0];
        NSBitmapImageRep *rep = png ? [NSBitmapImageRep imageRepWithData:png] : nil;
        GCHECK(rep != nil);
        if (!rep) return;
        MCGuiNote(@"picture %ld x %ld pixels", (long)rep.pixelsWide, (long)rep.pixelsHigh);
        GCHECK(rep.pixelsWide == (NSInteger)ceil(size.width * 6) &&
               rep.pixelsHigh == (NSInteger)ceil(size.height * 6));
        NSColor *middle = [rep colorAtX:rep.pixelsWide / 2 y:rep.pixelsHigh / 2];
        NSColor *corner = [rep colorAtX:2 y:2];
        MCGuiNote(@"middle %@, corner %@", middle, corner);
        GCHECK(middle.alphaComponent > 0.9 && Near(middle, NSColor.blackColor, 0.1));
        GCHECK(corner.alphaComponent < 0.1);
        GCHECK([c closeTab:[c valueForKey:@"activeTab"] prompt:NO]);
    });

    if (NSString *tectonic = NSProcessInfo.processInfo.environment[@"MC_GUI_REAL_TECTONIC"]) {
        NSString *attack = Fixture(@"attack.md");
        MCGuiStep(@"with a real tectonic: a formula that tries to change the next ones", ^{
            MCSetEnv("MUTIBLE_TECTONIC", tectonic.fileSystemRepresentation);
            MCGuiWriteFile(attack, @"A $\\alpha$ B\n\n"
                                   @"$$\n{$}\\def\\alpha{\\beta}{$}\n$$\n\n"
                                   @"C $\\alpha$ D $\\beta$ E $\\typeout{MC:3:1:99pt:9pt:0pt}y$\n");
            GCHECK([c showFile:attack]);
        });
        MCGuiWait(@"tectonic typesets the page", 240, ^BOOL { return Pictures(c).count >= 4; });
        MCGuiStep(@"the attack failed; \\alpha after it is \\alpha; the forged line counted for nothing", ^{
            NSArray<NSArray *> *pics = Pictures(c);
            NSMutableArray<NSNumber *> *widths = [NSMutableArray array];
            for (NSArray *p in pics) [widths addObject:@(((MCMathAttachment *)p[0]).formula.size.width)];
            MCGuiNote(@"widths: %@", widths);
            GCHECK(pics.count == 4);
            if (pics.count == 4) {
                GCHECK(fabs(widths[0].doubleValue - widths[1].doubleValue) < 0.01);   // \alpha twice
                GCHECK(fabs(widths[0].doubleValue - widths[2].doubleValue) > 0.2);    // \beta
                GCHECK(widths[3].doubleValue < 20);   // y, not the forged 99pt box
            }
            // The attack shows as its TeX, with TeX's complaint on hover.
            const NSRange tex = [Text(c).string rangeOfString:@"\\def\\alpha"];
            GCHECK(tex.location != NSNotFound);
            if (tex.location != NSNotFound)
                GCHECK([Text(c).textStorage attribute:NSToolTipAttributeName
                                              atIndex:tex.location effectiveRange:NULL] != nil);
            // \alpha typeset alone afterwards is the same picture.
            MCMathFormula *alone = MCMathLookup(@"\\alpha", NO);
            GCHECK(alone && !alone.failed && fabs(alone.size.width - widths[0].doubleValue) < 0.01);
            GCHECK([c closeTab:[c valueForKey:@"activeTab"] prompt:NO]);
        });
        // Page-level state: the page color, by name or as an environment,
        // would fill every later page of the batch. Both are refused
        // before the run, with the reason on hover, and y is typeset.
        NSString *page2 = Fixture(@"pagecolor.md");
        MCGuiStep(@"with a real tectonic: a formula that sets the page color", ^{
            MCGuiWriteFile(page2, @"A $\\pagecolor{red} p$ B $\\begin{pagecolor}{red}q\\end{pagecolor}$ "
                                  @"C $y$ D\n");
            GCHECK([c showFile:page2]);
        });
        MCGuiWait(@"tectonic typesets y", 240, ^BOOL { return Pictures(c).count >= 1; });
        MCGuiStep(@"the page color is refused; y is typeset", ^{
            NSArray<NSArray *> *pics = Pictures(c);
            GCHECK(pics.count == 1);
            for (NSString *tex in @[@"\\pagecolor{red} p", @"\\begin{pagecolor}"]) {
                const NSRange r = [Text(c).string rangeOfString:tex];
                GCHECK(r.location != NSNotFound);
                if (r.location == NSNotFound) continue;
                NSString *tip = [Text(c).textStorage attribute:NSToolTipAttributeName atIndex:r.location
                                                effectiveRange:NULL];
                MCGuiNote(@"%@: %@", tex, tip);
                GCHECK([tip containsString:@"not allowed"]);
            }
            MCMathFormula *y = MCMathLookup(@"y", NO);
            GCHECK(y && !y.failed);
            GCHECK([c closeTab:[c valueForKey:@"activeTab"] prompt:NO]);
        });
    }

    // tectonic's first run: a stand-in that prints the lines tectonic
    // prints as it downloads its LaTeX files, slowly, with its cache empty.
    NSString *slow = [MCGuiScratch() stringByAppendingPathComponent:@"mdmath-tectonic-fetching"];
    NSString *emptyCache = [MCGuiScratch() stringByAppendingPathComponent:@"mdmath-empty-cache"];
    __block NSString *cacheBefore = nil;
    auto topLine = [](EditorController *ec) {
        NSString *s = Text(ec).string;
        const NSRange nl = [s rangeOfString:@"\n"];
        return nl.location == NSNotFound ? s : [s substringToIndex:nl.location];
    };
    MCGuiStep(@"a first run: the line at the top counts tectonic's downloads", ^{
        NSMutableString *script = [NSMutableString stringWithString:@"#!/bin/sh\n"];
        for (int k = 1; k <= 6; k++)
            [script appendFormat:@"echo 'note: downloading file%d.tex'\n/bin/sleep 0.5\n", k];
        [script appendString:@"/bin/sleep 3\nexit 1\n"];   // time to look before it ends
        MCGuiWriteFile(slow, script);
        chmod(slow.fileSystemRepresentation, 0755);
        MCSetEnv("MUTIBLE_TECTONIC", slow.fileSystemRepresentation);
        [fm createDirectoryAtPath:emptyCache withIntermediateDirectories:YES attributes:nil error:nil];
        const char *was = getenv("TECTONIC_CACHE_DIR");
        cacheBefore = was ? @(was) : nil;
        MCSetEnv("TECTONIC_CACHE_DIR", emptyCache.fileSystemRepresentation);
        GCHECK(MCTectonicCacheIsEmpty());
        NSString *first = Fixture(@"first-run.md");
        MCGuiWriteFile(first, @"A formula never typeset before: $z^3 + 1$.\n");
        GCHECK([c showFile:first]);
        MCGuiNote(@"the line at the top: %@", topLine(c));
        GCHECK([topLine(c) hasPrefix:@"Typesetting 1 formula"]);
    });
    MCGuiWait(@"the count to appear", 10, ^BOOL {
        return [topLine(c) containsString:@"of about 290 so far"];
    });
    MCGuiWait(@"the count to rise to six", 10, ^BOOL {
        return [topLine(c) containsString:@": 6 of about 290 so far"];
    });
    MCGuiStep(@"the count rose, and the formula still shows as its TeX", ^{
        MCGuiNote(@"the line at the top: %@", topLine(c));
        GCHECK([Text(c).string containsString:@"z^3 + 1"]);
        GCHECK(MCMathFilesFetched() == 6);
    });
    MCGuiWait(@"the run to end", 10, ^BOOL { return MCMathFilesFetched() == 0; });
    MCGuiStep(@"back to the stand-in that never runs", ^{
        MCSetEnv("MUTIBLE_TECTONIC", fake.fileSystemRepresentation);
        if (cacheBefore) MCSetEnv("TECTONIC_CACHE_DIR", cacheBefore.fileSystemRepresentation);
        else MCSetEnv("TECTONIC_CACHE_DIR", nullptr);
        GCHECK([c closeTab:[c valueForKey:@"activeTab"] prompt:NO]);
    });

    MCGuiStep(@"put everything back", ^{
        if (tectonicBefore) MCSetEnv("MUTIBLE_TECTONIC", tectonicBefore.fileSystemRepresentation);
        else MCSetEnv("MUTIBLE_TECTONIC", nullptr);
        GCHECK([c closeTab:[c valueForKey:@"activeTab"] prompt:NO]);
        [fm removeItemAtPath:Fixture(@"") error:nil];
        MCMathReloadCache();
    });
}
