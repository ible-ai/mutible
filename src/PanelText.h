// PanelText.h — the sizes inside a panel whose text the settings file sets
// (Settings::fontSize, FontElement): pure C++, header only.
//
// A panel is drawn to a design: a main size (its file names, say) with
// smaller and larger text beside it, and heights that fit them. Its
// font-size key sets the main size; everything else in the panel keeps its
// proportion to it, and every box grows by what its text grew, so the space
// around the text stays the design's. With the main size at the design's,
// every number here is exactly the design's, so a panel nobody sized is
// drawn as it always was.
#pragma once

#include <algorithm>
#include <cmath>

namespace PanelText {

// Nothing is drawn smaller than this, unless the design itself is.
constexpr double kSmallest = 7;
// A line's height over its points, for the system's font.
constexpr double kLine = 1.2;

// The points of text designed at `design` beside main text of `base`, now
// that the main text is `size`: in proportion, to the half point.
inline double points(double design, double base, double size) {
    if (!(base > 0) || !(size > 0) || size == base) return design;
    return std::max(std::min(design, kSmallest), std::round(design * size / base * 2) / 2);
}

// The height of a box designed `design` high round text of `textPoints`
// (two lines in one box: the sum of their points). Whole points, rounded up.
inline double height(double design, double textPoints, double base, double size) {
    if (!(base > 0) || !(size > 0) || size == base) return design;
    const double now = points(textPoints, base, size);
    return std::max(1.0, std::ceil(design + kLine * (now - textPoints) - 1e-6));
}

// The width of a column designed `design` wide for text: in proportion,
// rounded up, never below what `least` needs (an icon, a button's hit area).
inline double width(double design, double base, double size, double least = 0) {
    if (!(base > 0) || !(size > 0) || size == base) return design;
    return std::max(least, std::ceil(design * size / base - 1e-6));
}

// A row that also holds something of a fixed size (an icon, a button): as
// height(), and never lower than that thing needs.
inline double rowHeight(double design, double textPoints, double base, double size,
                        double least) {
    return std::max(std::min(design, least), height(design, textPoints, base, size));
}

// How much lower than text of `big` points a smaller text's line starts
// for the two to share a baseline, both drawn from the top.
inline double drop(double big, double small) { return std::round(0.967 * (big - small)); }

}  // namespace PanelText
