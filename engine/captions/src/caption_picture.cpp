// Made by AI
// What captions look like: white text on a dark box, dimmer for quieter sounds.

#include <windows.h>

#include <algorithm>
#include <cmath>
#include <cstdio>

#include "accursed/captions/captions.hpp"

namespace accursed {

namespace {

constexpr double box = 0.72;      // how dark the box is, from 0 to 1
constexpr double dimmest = 0.6;   // how bright the text of the quietest sound is
constexpr double tooFar = 0.4;    // and of one that cannot be heard
constexpr double sideways = 0.33; // how far to one side a sound has to be for an arrow

std::wstring wide(const std::string& text) {
    std::wstring result(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), static_cast<int>(result.size()));
    return result;
}

std::wstring wordsOf(const CaptionLine& line, bool distances) {
    std::wstring words = wide(line.text);
    if (!distances) return words;
    wchar_t more[96];
    if (line.loudness > 0) std::swprintf(more, 96, L"   %.1f of %.4g m   %d%%", line.distance, line.volume, std::max(static_cast<int>(std::lround(line.loudness * 100)), 1));
    else std::swprintf(more, 96, L"   %.1f of %.4g m   too far", line.distance, line.volume);
    return words + more;
}

} // namespace

Image captionPicture(const std::vector<CaptionLine>& lines, int textHeight, bool distances) {
    const HDC to = CreateCompatibleDC(nullptr);
    const HFONT font = CreateFontW(-textHeight, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
    const HGDIOBJ oldFont = SelectObject(to, font);
    std::vector<std::wstring> words;
    LONG widest = 0;
    for (const auto& line : lines) {
        words.push_back(wordsOf(line, distances));
        SIZE size{};
        GetTextExtentPoint32W(to, words.back().c_str(), static_cast<int>(words.back().size()), &size);
        widest = std::max(widest, size.cx);
    }
    const int arrow = textHeight * 3 / 2, row = textHeight * 3 / 2, edge = textHeight / 4;
    Image image{std::min(static_cast<int>(widest), 2000) + 2 * arrow, row * static_cast<int>(lines.size()) + 2 * edge, {}};
    image.pixels.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4);

    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), image.width, -image.height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    const HBITMAP canvas = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (canvas) {
        const HGDIOBJ oldCanvas = SelectObject(to, canvas);
        SetBkMode(to, TRANSPARENT);
        SetTextColor(to, RGB(255, 255, 255));
        for (std::size_t i = 0; i < lines.size(); ++i) {
            const int top = edge + static_cast<int>(i) * row;
            RECT left{0, top, arrow, top + row}, middle{arrow, top, image.width - arrow, top + row}, right{image.width - arrow, top, image.width, top + row};
            constexpr UINT how = DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX;
            DrawTextW(to, words[i].c_str(), -1, &middle, how | DT_CENTER | DT_END_ELLIPSIS);
            if (lines[i].side < -sideways) DrawTextW(to, L"\u25C4", -1, &left, how | DT_CENTER);
            if (lines[i].side > sideways) DrawTextW(to, L"\u25BA", -1, &right, how | DT_CENTER);
        }
        GdiFlush();
        // How white a pixel is says how much text covers the box there.
        const auto* from = static_cast<const std::uint8_t*>(bits);
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            const int line = (static_cast<int>(i / 4) / image.width - edge) / row;
            const double loudness = lines[static_cast<std::size_t>(std::clamp(line, 0, static_cast<int>(lines.size()) - 1))].loudness;
            const double bright = loudness > 0 ? dimmest + (1 - dimmest) * loudness : tooFar;
            const double text = from[i] / 255.0, whole = text + box * (1 - text);
            const auto shade = static_cast<std::uint8_t>(std::lround(255 * bright * text / whole));
            image.pixels[i] = image.pixels[i + 1] = image.pixels[i + 2] = shade;
            image.pixels[i + 3] = static_cast<std::uint8_t>(std::lround(255 * whole));
        }
        SelectObject(to, oldCanvas);
        DeleteObject(canvas);
    }
    SelectObject(to, oldFont);
    DeleteObject(font);
    DeleteDC(to);
    return image;
}

} // namespace accursed
