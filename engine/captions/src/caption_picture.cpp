// Made by AI
// What captions look like: white text on a dark box, dimmer for quieter sounds.

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "accursed/captions/captions.hpp"
#include "accursed/rendering/letters.hpp"

namespace accursed {

namespace {

constexpr double box = 0.72;      // how dark the box is, from 0 to 1
constexpr double dimmest = 0.6;   // how bright the text of the quietest sound is
constexpr double tooFar = 0.4;    // and of one that cannot be heard
constexpr double sideways = 0.33; // how far to one side a sound has to be for an arrow

std::string wordsOf(const CaptionLine& line, bool distances) {
    if (!distances) return line.text;
    char more[96];
    if (line.loudness > 0) std::snprintf(more, sizeof(more), "   %.1f of %.4g m   %d%%", line.distance, line.volume, std::max(static_cast<int>(std::lround(line.loudness * 100)), 1));
    else std::snprintf(more, sizeof(more), "   %.1f of %.4g m   too far", line.distance, line.volume);
    return line.text + more;
}

} // namespace

Image captionPicture(const std::vector<CaptionLine>& lines, int textHeight, bool distances) {
    const LetterStyle style{.size = textHeight};
    std::vector<std::string> words;
    int widest = 0;
    for (const auto& line : lines) {
        words.push_back(wordsOf(line, distances));
        widest = std::max(widest, measureLetters(words.back(), style).first);
    }
    const int arrow = textHeight * 3 / 2, row = textHeight * 3 / 2, edge = textHeight / 4;
    Image image{std::min(widest, 2000) + 2 * arrow, row * static_cast<int>(lines.size()) + 2 * edge, {}};
    const auto across = static_cast<std::size_t>(image.width);
    std::vector<std::uint8_t> covered(across * static_cast<std::size_t>(image.height)); // by letters
    const auto write = [&](const std::string& text, int left, int width, int top) {
        const auto letters = drawLetters(text, style, {.width = width, .height = row, .middle = true});
        for (int y = 0; y < row; ++y) {
            for (int x = 0; x < width; ++x) {
                auto& to = covered[static_cast<std::size_t>(top + y) * across + static_cast<std::size_t>(left + x)];
                to = std::max(to, letters[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)]);
            }
        }
    };
    for (std::size_t i = 0; i < lines.size(); ++i) {
        const int top = edge + static_cast<int>(i) * row;
        write(words[i], arrow, image.width - 2 * arrow, top);
        if (lines[i].side < -sideways) write("\xE2\x97\x84", 0, arrow, top);
        if (lines[i].side > sideways) write("\xE2\x96\xBA", image.width - arrow, arrow, top);
    }
    image.pixels.resize(covered.size() * 4);
    for (std::size_t i = 0; i < covered.size(); ++i) {
        const int line = (static_cast<int>(i) / image.width - edge) / row;
        const double loudness = lines[static_cast<std::size_t>(std::clamp(line, 0, static_cast<int>(lines.size()) - 1))].loudness;
        const double bright = loudness > 0 ? dimmest + (1 - dimmest) * loudness : tooFar;
        const double text = covered[i] / 255.0, whole = text + box * (1 - text);
        std::uint8_t* pixel = &image.pixels[i * 4];
        pixel[0] = pixel[1] = pixel[2] = static_cast<std::uint8_t>(std::lround(255 * bright * text / whole));
        pixel[3] = static_cast<std::uint8_t>(std::lround(255 * whole));
    }
    return image;
}

} // namespace accursed
