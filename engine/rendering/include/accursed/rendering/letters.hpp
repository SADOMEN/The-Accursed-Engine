// Made by AI
#pragma once

// Draws text with the letters that come with the operating system.
// windows_letters.cpp does it on Windows, and linux_letters.cpp on Linux.

#include <cstdint>
#include <string>
#include <utility>
#include <vector>

namespace accursed {

struct LetterStyle {
    std::string font = "Segoe UI"; // something like it, when the computer does not have it
    int size = 16;                 // pixels
    bool heavy = true;             // a little bolder than usual
};

struct LetterPlace {
    int width = 0, height = 0; // pixels
    bool middle = false;       // instead of from the left
    // Goes on at the next line when it is too long, from the top. Otherwise it is one line halfway down,
    // that ends in dots when it is too long.
    bool wraps = false;
};

// How wide and high a text is. With widest more than 0, it wraps there.
[[nodiscard]] std::pair<int, int> measureLetters(const std::string& text, const LetterStyle& style, int widest = 0);
// How much the letters cover each pixel, from 0 to 255, row by row from the top left.
[[nodiscard]] std::vector<std::uint8_t> drawLetters(const std::string& text, const LetterStyle& style, const LetterPlace& place);

} // namespace accursed
