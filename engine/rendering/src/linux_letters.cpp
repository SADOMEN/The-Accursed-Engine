// Made by AI
// Text on Linux, with Pango and Cairo, which nearly every desktop has.

#include <pango/pangocairo.h>

#include <algorithm>
#include <memory>

#include "accursed/rendering/letters.hpp"

namespace accursed {

namespace {

struct Free {
    void operator()(cairo_surface_t* one) const { cairo_surface_destroy(one); }
    void operator()(cairo_t* one) const { cairo_destroy(one); }
    void operator()(PangoLayout* one) const { g_object_unref(one); }
    void operator()(PangoFontDescription* one) const { pango_font_description_free(one); }
};
template <typename Thing>
using Held = std::unique_ptr<Thing, Free>;

Held<PangoLayout> layoutOf(cairo_t* to, const std::string& text, const LetterStyle& style) {
    Held<PangoLayout> layout(pango_cairo_create_layout(to));
    const Held<PangoFontDescription> font(pango_font_description_new());
    pango_font_description_set_family(font.get(), (style.font + ", Open Sans, Noto Sans, DejaVu Sans, sans-serif").c_str());
    pango_font_description_set_weight(font.get(), style.heavy ? PANGO_WEIGHT_SEMIBOLD : PANGO_WEIGHT_NORMAL);
    pango_font_description_set_absolute_size(font.get(), static_cast<double>(style.size) * PANGO_SCALE);
    pango_layout_set_font_description(layout.get(), font.get());
    pango_layout_set_text(layout.get(), text.data(), static_cast<int>(text.size()));
    return layout;
}

} // namespace

std::pair<int, int> measureLetters(const std::string& text, const LetterStyle& style, int widest) {
    const Held<cairo_surface_t> surface(cairo_image_surface_create(CAIRO_FORMAT_A8, 1, 1));
    const Held<cairo_t> to(cairo_create(surface.get()));
    const auto layout = layoutOf(to.get(), text, style);
    if (widest > 0) {
        pango_layout_set_width(layout.get(), widest * PANGO_SCALE);
        pango_layout_set_wrap(layout.get(), PANGO_WRAP_WORD);
    }
    int width = 0, height = 0;
    pango_layout_get_pixel_size(layout.get(), &width, &height);
    return {width, height};
}

std::vector<std::uint8_t> drawLetters(const std::string& text, const LetterStyle& style, const LetterPlace& place) {
    const int width = std::max(place.width, 0), height = std::max(place.height, 0);
    std::vector<std::uint8_t> covered(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    if (covered.empty() || text.empty()) return covered;
    const Held<cairo_surface_t> surface(cairo_image_surface_create(CAIRO_FORMAT_A8, width, height));
    if (cairo_surface_status(surface.get()) != CAIRO_STATUS_SUCCESS) return covered; // far too large
    {
        const Held<cairo_t> to(cairo_create(surface.get()));
        const auto layout = layoutOf(to.get(), text, style);
        pango_layout_set_width(layout.get(), width * PANGO_SCALE);
        pango_layout_set_alignment(layout.get(), place.middle ? PANGO_ALIGN_CENTER : PANGO_ALIGN_LEFT);
        int down = 0;
        if (place.wraps) {
            pango_layout_set_wrap(layout.get(), PANGO_WRAP_WORD);
        } else {
            pango_layout_set_single_paragraph_mode(layout.get(), TRUE);
            pango_layout_set_ellipsize(layout.get(), PANGO_ELLIPSIZE_END);
            int high = 0;
            pango_layout_get_pixel_size(layout.get(), nullptr, &high);
            down = (height - high) / 2;
        }
        cairo_move_to(to.get(), 0, down);
        pango_cairo_show_layout(to.get(), layout.get());
    }
    cairo_surface_flush(surface.get());
    const std::uint8_t* from = cairo_image_surface_get_data(surface.get());
    const int row = cairo_image_surface_get_stride(surface.get());
    for (int y = 0; y < height; ++y) std::copy_n(from + static_cast<std::ptrdiff_t>(y) * row, width, covered.begin() + static_cast<std::ptrdiff_t>(y) * width);
    return covered;
}

} // namespace accursed
