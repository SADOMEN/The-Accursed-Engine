// Made by AI
// Draws the controls menu.

#include <algorithm>
#include <array>

#include "accursed/controls/controls.hpp"
#include "accursed/rendering/letters.hpp"

namespace accursed {

namespace {

// ---- Colors worth changing ----
using Shade = std::array<int, 3>;
constexpr Shade back{24, 25, 30}, chosenBack{38, 84, 140}, waitingBack{150, 96, 20};
constexpr Shade plain{232, 232, 236}, dim{160, 162, 172}, heading{255, 214, 110};
constexpr std::uint8_t solid = 238; // of 255. A little of the game shows through

} // namespace

int menuLine(int textHeight) { return textHeight * 8 / 5; }
int menuWidth(int textHeight) { return textHeight * 44; }

Image menuPicture(const MenuLook& look, int textHeight) {
    const int line = menuLine(textHeight), edge = textHeight;
    Image image{menuWidth(textHeight), line * (static_cast<int>(look.rows.size()) + 3), {}};
    image.pixels.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4, solid);
    const auto pixelAt = [&](int x, int y) { return &image.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) + static_cast<std::size_t>(x)) * 4]; };
    const auto fill = [&](int left, int top, int right, int bottom, const Shade& color) {
        for (int y = top; y < bottom; ++y) {
            for (int x = left; x < right; ++x) {
                for (std::size_t c = 0; c < 3; ++c) pixelAt(x, y)[c] = static_cast<std::uint8_t>(color[c]);
            }
        }
    };
    const auto write = [&](const std::string& text, int from, int until, int row, const Shade& color) {
        const int width = until - from;
        const auto letters = drawLetters(text, {.size = textHeight, .heavy = false}, {.width = width, .height = line});
        for (int y = 0; y < line; ++y) {
            for (int x = 0; x < width; ++x) {
                const int covered = letters[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)];
                std::uint8_t* to = pixelAt(from + x, row * line + y);
                for (std::size_t c = 0; covered > 0 && c < 3; ++c) to[c] = static_cast<std::uint8_t>((color[c] * covered + to[c] * (255 - covered) + 127) / 255);
            }
        }
    };
    const int keys = image.width * 34 / 100, pad = image.width * 69 / 100, right = image.width - edge;
    fill(0, 0, image.width, image.height, back);
    write(look.title, edge, look.columns ? keys : right, 0, heading);
    if (look.columns) {
        write("Keyboard and mouse", keys, pad, 0, dim);
        write("Controller", pad, right, 0, dim);
    }
    if (look.above) write("\xE2\x96\xB2", right - textHeight, image.width, 0, heading);
    for (std::size_t i = 0; i < look.rows.size(); ++i) {
        const auto& row = look.rows[i];
        const int at = static_cast<int>(i) + 1;
        if (!look.columns) {
            write(row.title, edge, right, at, plain);
            continue;
        }
        if (i == look.chosen) fill(edge / 2, at * line, image.width - edge / 2, (at + 1) * line, row.waiting ? waitingBack : chosenBack);
        write(row.title, edge, keys - edge / 2, at, plain);
        write(row.waiting ? "Press a key or button" : row.keys, keys, row.waiting ? right : pad - edge / 2, at, plain);
        if (!row.waiting) write(row.pad, pad, right, at, plain);
    }
    const int under = static_cast<int>(look.rows.size()) + 1;
    if (look.below) write("\xE2\x96\xBC", right - textHeight, image.width, under, heading);
    write(look.message, edge, right - textHeight * 3 / 2, under, heading);
    write(look.help, edge, right, under + 1, dim);
    return image;
}

} // namespace accursed
