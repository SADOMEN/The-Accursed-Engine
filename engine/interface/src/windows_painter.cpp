// Made by AI
#include <windows.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "accursed/interface/painter.hpp"

namespace accursed {

namespace {

std::wstring wide(const std::string& text) {
    std::wstring result(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), static_cast<int>(result.size()));
    return result;
}

class WindowsPainter final : public Painter {
public:
    WindowsPainter() : to_(CreateCompatibleDC(nullptr)), first_(GetCurrentObject(to_, OBJ_FONT)) {}
    ~WindowsPainter() override {
        SelectObject(to_, first_);
        for (const auto& [name, font] : fonts_) DeleteObject(font);
        DeleteDC(to_);
    }
    WindowsPainter(const WindowsPainter&) = delete;
    WindowsPainter& operator=(const WindowsPainter&) = delete;

    std::pair<int, int> measure(const std::string& text, const std::string& font, int size, int widest) override {
        use(font, size);
        RECT area{0, 0, widest > 0 ? widest : 100000, 0};
        DrawTextW(to_, wide(text).c_str(), -1, &area, DT_CALCRECT | DT_NOPREFIX | (widest > 0 ? DT_WORDBREAK : 0u));
        return {area.right, area.bottom};
    }

    Image paint(int width, int height, const std::vector<Paint>& all, const std::string& font) override {
        Image image{width, height, std::vector<std::uint8_t>(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4)};
        // Letters are drawn white on black first, and how white a pixel is says how much of it they cover.
        BITMAPINFO info{};
        info.bmiHeader = {sizeof(BITMAPINFOHEADER), width, -height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
        void* bits = nullptr;
        const HBITMAP canvas = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (!canvas) return image;
        const HGDIOBJ before = SelectObject(to_, canvas);
        SetBkMode(to_, TRANSPARENT);
        SetTextColor(to_, RGB(255, 255, 255));
        for (const auto& one : all) {
            const int left = std::max(one.left, 0), top = std::max(one.top, 0), right = std::min(one.left + one.width, width), bottom = std::min(one.top + one.height, height);
            if (left >= right || top >= bottom) continue;
            const auto each = [&](const auto& cover) {
                for (int y = top; y < bottom; ++y) {
                    for (int x = left; x < right; ++x) cover(x, y, &image.pixels[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4]);
                }
            };
            if (one.kind == Paint::Kind::box) {
                each([&](int, int, std::uint8_t* pixel) { lay(pixel, one.color, one.solid); });
            } else if (one.kind == Paint::Kind::picture) {
                if (!one.image || one.image->width <= 0 || one.image->height <= 0) continue;
                const Image& from = *one.image;
                each([&](int x, int y, std::uint8_t* pixel) {
                    const auto fromX = static_cast<std::size_t>((x - one.left) * static_cast<long long>(from.width) / one.width), fromY = static_cast<std::size_t>((y - one.top) * static_cast<long long>(from.height) / one.height);
                    const std::uint8_t* color = &from.pixels[(fromY * static_cast<std::size_t>(from.width) + fromX) * 4];
                    lay(pixel, {color[0] / 255.0f * one.color.red, color[1] / 255.0f * one.color.green, color[2] / 255.0f * one.color.blue}, color[3] / 255.0 * one.solid);
                });
            } else {
                use(font, one.size);
                PatBlt(to_, left, top, right - left, bottom - top, BLACKNESS);
                RECT area{one.left, one.top, one.left + one.width, one.top + one.height};
                DrawTextW(to_, wide(one.text).c_str(), -1, &area, DT_NOPREFIX | (one.middle ? DT_CENTER : DT_LEFT) | (one.wraps ? DT_WORDBREAK : DT_SINGLELINE | DT_VCENTER | DT_END_ELLIPSIS));
                GdiFlush();
                const auto* letters = static_cast<const std::uint8_t*>(bits);
                each([&](int x, int y, std::uint8_t* pixel) {
                    const std::uint8_t covered = letters[(static_cast<std::size_t>(y) * static_cast<std::size_t>(width) + static_cast<std::size_t>(x)) * 4];
                    if (covered > 0) lay(pixel, one.color, covered / 255.0 * one.solid);
                });
            }
        }
        SelectObject(to_, before);
        DeleteObject(canvas);
        return image;
    }

private:
    // Puts a color over what a pixel already has.
    static void lay(std::uint8_t* pixel, const Color& color, double solid) {
        const double under = pixel[3] / 255.0 * (1 - solid), whole = solid + under;
        if (whole <= 0) return;
        const auto mix = [&](std::uint8_t old, float fresh) { return static_cast<std::uint8_t>(std::lround(std::clamp((fresh * 255.0 * solid + old * under) / whole, 0.0, 255.0))); };
        pixel[0] = mix(pixel[0], color.red);
        pixel[1] = mix(pixel[1], color.green);
        pixel[2] = mix(pixel[2], color.blue);
        pixel[3] = static_cast<std::uint8_t>(std::lround(255 * whole));
    }

    void use(const std::string& name, int size) {
        auto& font = fonts_[{name, size}];
        if (!font) font = CreateFontW(-size, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, wide(name).c_str());
        SelectObject(to_, font);
    }

    HDC to_;
    HGDIOBJ first_;
    std::map<std::pair<std::string, int>, HFONT> fonts_;
};

} // namespace

std::unique_ptr<Painter> makeWindowsPainter() { return std::make_unique<WindowsPainter>(); }

} // namespace accursed
