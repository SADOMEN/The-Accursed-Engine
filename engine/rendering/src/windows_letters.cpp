// Made by AI
#include <windows.h>

#include <algorithm>
#include <map>
#include <tuple>

#include "accursed/rendering/letters.hpp"

namespace accursed {

namespace {

std::wstring wide(const std::string& text) {
    std::wstring result(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), static_cast<int>(result.size()));
    return result;
}

// Fonts and a place to draw are slow to make, so they are kept.
class Pen {
public:
    Pen() : to_(CreateCompatibleDC(nullptr)), firstFont_(GetCurrentObject(to_, OBJ_FONT)), firstCanvas_(GetCurrentObject(to_, OBJ_BITMAP)) {
        SetBkMode(to_, TRANSPARENT);
        SetTextColor(to_, RGB(255, 255, 255));
    }
    ~Pen() {
        SelectObject(to_, firstFont_);
        SelectObject(to_, firstCanvas_);
        for (const auto& [name, font] : fonts_) DeleteObject(font);
        if (canvas_) DeleteObject(canvas_);
        DeleteDC(to_);
    }
    Pen(const Pen&) = delete;
    Pen& operator=(const Pen&) = delete;

    HDC with(const LetterStyle& style) {
        auto& font = fonts_[{style.font, style.size, style.heavy}];
        if (!font) font = CreateFontW(-style.size, 0, 0, 0, style.heavy ? FW_SEMIBOLD : FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, wide(style.font).c_str());
        SelectObject(to_, font);
        return to_;
    }

    // At least this large. Null when Windows cannot make it.
    const std::uint8_t* canvas(int width, int height) {
        if (canvas_ && width <= width_ && height <= height_) return static_cast<const std::uint8_t*>(bits_);
        width_ = std::max(width, width_);
        height_ = std::max(height, height_);
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width_, -height_, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        const HBITMAP made = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits_, nullptr, 0);
        SelectObject(to_, made ? static_cast<HGDIOBJ>(made) : firstCanvas_);
        if (canvas_) DeleteObject(canvas_);
        canvas_ = made;
        if (!made) width_ = height_ = 0;
        return made ? static_cast<const std::uint8_t*>(bits_) : nullptr;
    }
    [[nodiscard]] int rowWidth() const { return width_; }

private:
    HDC to_;
    HGDIOBJ firstFont_, firstCanvas_;
    std::map<std::tuple<std::string, int, bool>, HFONT> fonts_;
    HBITMAP canvas_ = nullptr;
    void* bits_ = nullptr;
    int width_ = 0, height_ = 0;
};

Pen& pen() {
    thread_local Pen one;
    return one;
}

} // namespace

std::pair<int, int> measureLetters(const std::string& text, const LetterStyle& style, int widest) {
    RECT area{0, 0, widest > 0 ? widest : 100000, 0};
    DrawTextW(pen().with(style), wide(text).c_str(), -1, &area, DT_CALCRECT | DT_NOPREFIX | (widest > 0 ? DT_WORDBREAK : 0u));
    return {area.right, area.bottom};
}

std::vector<std::uint8_t> drawLetters(const std::string& text, const LetterStyle& style, const LetterPlace& place) {
    const int width = std::max(place.width, 0), height = std::max(place.height, 0);
    std::vector<std::uint8_t> covered(static_cast<std::size_t>(width) * static_cast<std::size_t>(height));
    if (covered.empty() || text.empty()) return covered;
    const std::uint8_t* bits = pen().canvas(width, height);
    if (!bits) return covered;
    const HDC to = pen().with(style);
    PatBlt(to, 0, 0, width, height, BLACKNESS);
    RECT area{0, 0, width, height};
    DrawTextW(to, wide(text).c_str(), -1, &area, DT_NOPREFIX | (place.middle ? DT_CENTER : DT_LEFT) | (place.wraps ? DT_WORDBREAK : DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS));
    GdiFlush();
    // They are white on black, and how white a pixel is says how much of it they cover.
    for (int y = 0; y < height; ++y) {
        for (int x = 0; x < width; ++x) {
            covered[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)] = bits[(static_cast<std::size_t>(y) * static_cast<std::size_t>(pen().rowWidth()) + static_cast<std::size_t>(x)) * 4];
        }
    }
    return covered;
}

} // namespace accursed
