// FontPx.h — a widget's font size in pixels, as its CSS gives it: the
// panel's own size when the settings file sets one (ThemeCss.h,
// fontSizeRules), else the desktop's interface font, both through
// gtk-xft-dpi, which carries the desktop's text scaling. For what is drawn
// by hand or sized in code to follow the font it sits in (GitPanel's rows,
// the palette's list height, the font_sizes checks).
#pragma once

#include <gtk/gtk.h>
#include <pango/pangocairo.h>

inline double fontPx(GtkWidget* w, double fallback = 13) {
    PangoContext* ctx = w ? gtk_widget_get_pango_context(w) : nullptr;
    const PangoFontDescription* fd = ctx ? pango_context_get_font_description(ctx) : nullptr;
    if (!fd || pango_font_description_get_size(fd) <= 0) return fallback;
    double size = pango_font_description_get_size(fd) / (double)PANGO_SCALE;
    if (!pango_font_description_get_size_is_absolute(fd)) {
        const double dpi = pango_cairo_context_get_resolution(ctx);
        size *= (dpi > 0 ? dpi : 96) / 72.0;
    }
    return size;
}
