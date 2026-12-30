// Made by AI
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>

#include "accursed/interface/painter.hpp"
#include "accursed/rendering/letters.hpp"

namespace accursed {

namespace {

// Puts a color over what a pixel already has.
void lay(std::uint8_t* pixel, const Color& color, double solid) {
    const double under = pixel[3] / 255.0 * (1 - solid), whole = solid + under;
    if (whole <= 0) return;
    const auto mix = [&](std::uint8_t old, float fresh) { return static_cast<std::uint8_t>(std::lround(std::clamp((fresh * 255.0 * solid + old * under) / whole, 0.0, 255.0))); };
    pixel[0] = mix(pixel[0], color.red);
    pixel[1] = mix(pixel[1], color.green);
    pixel[2] = mix(pixel[2], color.blue);
    pixel[3] = static_cast<std::uint8_t>(std::lround(255 * whole));
}

class LetterPainter final : public Painter {
public:
    std::pair<int, int> measure(const std::string& text, const std::string& font, int size, int widest) override {
        return measureLetters(text, {.font = font, .size = size}, widest);
    }

    Image paint(int width, int height, const std::vector<Paint>& all, const std::string& font) override {
        Image image{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)};
        for (const auto& one : all) {
            const int left = std::max(one.left, 0), top = std::max(one.top, 0), right = std::min(one.left + one.width, width), bottom = std::min(one.top + one.height, height);
            if (left >= right || top >= bottom) continue;
            const auto each = [&](const auto& cover) {
                for (int y = top; y < bottom; ++y) {
                    for (int x = left; x < right; ++x) cover(x, y, &image.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4]);
                }
            };
            if (one.kind == Paint::Kind::box) {
                // Pixels next to each other are nearly always the same, so most are only copied.
                std::uint32_t before = 0, after = 0;
                lay(reinterpret_cast<std::uint8_t*>(&after), one.color, one.solid);
                each([&](int, int, std::uint8_t* pixel) {
                    std::uint32_t now;
                    std::memcpy(&now, pixel, 4);
                    if (now != before) {
                        before = after = now;
                        lay(reinterpret_cast<std::uint8_t*>(&after), one.color, one.solid);
                    }
                    std::memcpy(pixel, &after, 4);
                });
            } else if (one.kind == Paint::Kind::picture) {
                if (!one.image || one.image->width <= 0 || one.image->height <= 0) continue;
                const Image& from = *one.image;
                each([&](int x, int y, std::uint8_t* pixel) {
                    const auto fromX = static_cast<std::size_t>((x - one.left) * static_cast<long long>(from.width) / one.width), fromY = static_cast<std::size_t>((y - one.top) * static_cast<long long>(from.height) / one.height);
                    const std::uint8_t* color = &from.pixels[(fromY * static_cast<std::size_t>(from.width) + fromX) * 4];
                    lay(pixel, {color[0] / 255.0f * one.color.red, color[1] / 255.0f * one.color.green, color[2] / 255.0f * one.color.blue}, color[3] / 255.0 * one.solid);
                });
            } else {
                const auto letters = drawLetters(one.text, {.font = font, .size = one.size}, {.width = one.width, .height = one.height, .middle = one.middle, .wraps = one.wraps});
                each([&](int x, int y, std::uint8_t* pixel) {
                    const std::uint8_t covered = letters[static_cast<std::size_t>(y - one.top) * static_cast<std::size_t>(one.width) + static_cast<std::size_t>(x - one.left)];
                    if (covered > 0) lay(pixel, one.color, covered / 255.0 * one.solid);
                });
            }
        }
        return image;
    }
};

} // namespace

std::unique_ptr<Painter> makeLetterPainter() { return std::make_unique<LetterPainter>(); }

} // namespace accursed
