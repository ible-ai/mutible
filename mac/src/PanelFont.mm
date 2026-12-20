// PanelFont.mm — see PanelFont.h.
#import "PanelFont.h"
#import "AppSettings.h"
#import "EditorFont.h"

#include "PanelText.h"

CGFloat MCPanelBase(FontElement e) {
    switch (e) {
    case FontElement::Tree: return 13;
    case FontElement::Git: return 12.5;
    case FontElement::Search: return 13;
    case FontElement::Agents: return 13;
    case FontElement::Processes: return 12.5;
    case FontElement::Problems: return 12;
    case FontElement::Palette: return 13;
    case FontElement::Hints: return 12;
    case FontElement::Statusbar: return 11;
    case FontElement::Tabs: return 12;
    }
    return 12;
}

CGFloat MCPanelSize(FontElement e) {
    return (CGFloat)[AppSettings shared].settings.fontSize(e, MCPanelBase(e));
}

BOOL MCPanelResized(FontElement e) { return MCPanelSize(e) != MCPanelBase(e); }

CGFloat MCPanelPoints(FontElement e, CGFloat design) {
    return (CGFloat)PanelText::points(design, MCPanelBase(e), MCPanelSize(e));
}

NSFont *MCPanelFont(FontElement e, CGFloat design, NSFontWeight weight) {
    return [NSFont systemFontOfSize:MCPanelPoints(e, design) weight:weight];
}

NSFont *MCPanelDigitFont(FontElement e, CGFloat design, NSFontWeight weight) {
    return [NSFont monospacedDigitSystemFontOfSize:MCPanelPoints(e, design) weight:weight];
}

NSFont *MCPanelMonoFont(FontElement e, CGFloat design, NSFontWeight weight) {
    return MCMonoFont(MCPanelPoints(e, design), weight);
}

CGFloat MCPanelHeight(FontElement e, CGFloat design, CGFloat textPoints, CGFloat least) {
    return (CGFloat)PanelText::rowHeight(design, textPoints, MCPanelBase(e), MCPanelSize(e), least);
}

CGFloat MCPanelDrop(FontElement e, CGFloat big, CGFloat small) {
    return (CGFloat)PanelText::drop(MCPanelPoints(e, big), MCPanelPoints(e, small));
}

CGFloat MCPanelWidth(FontElement e, CGFloat design, CGFloat least) {
    return (CGFloat)PanelText::width(design, MCPanelBase(e), MCPanelSize(e), least);
}

void MCPanelButton(NSButton *button, FontElement e, CGFloat design, NSBezelStyle normal) {
    NSFont *font = MCPanelFont(e, design);
    button.font = font;
    if (button.bezelStyle != normal) button.bezelStyle = normal;
    if (font.pointSize > design && MCFontLineHeight(font) + 3 > button.fittingSize.height)
        button.bezelStyle = NSBezelStyleRegularSquare;
}

CGFloat MCFontLineHeight(NSFont *font) {
    return ceil(font.ascender - font.descender + font.leading);
}
