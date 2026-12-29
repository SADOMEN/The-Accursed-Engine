// Made by AI
#pragma once

#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "accursed/rendering/backend.hpp"

namespace accursed {

// A rectangle, a picture or a text, in pixels from the top left of the whole.
struct Paint {
    enum class Kind { box, picture, text } kind = Kind::box;
    int left = 0, top = 0, width = 0, height = 0;
    Color color;
    double solid = 1; // from 0 for clear to 1
    std::shared_ptr<const Image> image = nullptr; // stretched over the rectangle
    std::string text = {};
    int size = 16;       // of the letters, in pixels
    bool middle = false; // instead of from the left
    bool wraps = false;  // goes on at the next line when it is too long
};

// Turns those into a picture. Swap this to draw letters another way.
class Painter {
public:
    virtual ~Painter() = default;
    // How wide and high a text is. With widest more than 0, it wraps there.
    [[nodiscard]] virtual std::pair<int, int> measure(const std::string& text, const std::string& font, int size, int widest = 0) = 0;
    [[nodiscard]] virtual Image paint(int width, int height, const std::vector<Paint>& all, const std::string& font) = 0;
};

// Uses the letters that come with the operating system.
[[nodiscard]] std::unique_ptr<Painter> makeLetterPainter();

} // namespace accursed
