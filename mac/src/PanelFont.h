// PanelFont.h — Objective-C++. The panels' text at the size the settings
// file gives it: tree.font-size, git.font-size, and the rest of
// Settings::FontElement, with workbench.font-size under them.
//
// A panel keeps its sizes as it was designed, at MCPanelBase's points for
// its main text, and asks here for each as it is now: MCPanelFont for a
// font, MCPanelHeight for a row or a line's frame, MCPanelWidth for a
// column of text. With no setting each is the design's own number. The
// arithmetic is the core's (PanelText.h). Nothing here is kept: a panel
// asks again when it draws, and on MCSettingsDidChangeNotification for the
// fonts its views hold.
#import <Cocoa/Cocoa.h>
#include "Settings.h"

// The points of an element's main text on the Mac with nothing set.
CGFloat MCPanelBase(FontElement e);
// The points of its main text now.
CGFloat MCPanelSize(FontElement e);
// YES while a setting gives the element another size than the Mac's own.
BOOL MCPanelResized(FontElement e);

// Text designed at `design` points, as it is now.
CGFloat MCPanelPoints(FontElement e, CGFloat design);
NSFont *MCPanelFont(FontElement e, CGFloat design, NSFontWeight weight = NSFontWeightRegular);
// The same with digits of one width (counts, sizes, ages), and the fixed-width font.
NSFont *MCPanelDigitFont(FontElement e, CGFloat design, NSFontWeight weight = NSFontWeightRegular);
NSFont *MCPanelMonoFont(FontElement e, CGFloat design, NSFontWeight weight = NSFontWeightRegular);

// A box designed `design` high round text of `textPoints` (for two lines,
// their points added), as it is now; `least` is what something of a fixed
// size in it needs (an icon).
CGFloat MCPanelHeight(FontElement e, CGFloat design, CGFloat textPoints, CGFloat least = 0);
// How much lower a line designed at `small` starts than one designed at
// `big` beside it, drawn from the top, to share its baseline.
CGFloat MCPanelDrop(FontElement e, CGFloat big, CGFloat small);
// A width designed `design` wide for text, never below `least`.
CGFloat MCPanelWidth(FontElement e, CGFloat design, CGFloat least = 0);

// A button's text at that size. The system's bezels have one height each
// and cut larger text off, so text too tall for `normal`, the bezel the
// button was designed with, takes the bezel that grows.
void MCPanelButton(NSButton *button, FontElement e, CGFloat design,
                   NSBezelStyle normal = NSBezelStyleRounded);
// The height text in `font` takes on one line.
CGFloat MCFontLineHeight(NSFont *font);
