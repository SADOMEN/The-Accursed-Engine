// Made by AI
// Draws the controls menu.

#include <windows.h>

#include <algorithm>

#include "accursed/controls/controls.hpp"

namespace accursed {

namespace {

// ---- Colors worth changing ----
constexpr COLORREF back = RGB(24, 25, 30), chosenBack = RGB(38, 84, 140), waitingBack = RGB(150, 96, 20);
constexpr COLORREF plain = RGB(232, 232, 236), dim = RGB(160, 162, 172), heading = RGB(255, 214, 110);
constexpr std::uint8_t solid = 238; // of 255. A little of the game shows through

std::wstring wide(const std::string& text) {
    std::wstring result(static_cast<std::size_t>(MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0)), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), static_cast<int>(result.size()));
    return result;
}

} // namespace

int menuLine(int textHeight) { return textHeight * 8 / 5; }
int menuWidth(int textHeight) { return textHeight * 44; }

Image menuPicture(const MenuLook& look, int textHeight) {
    const int line = menuLine(textHeight), edge = textHeight;
    Image image{menuWidth(textHeight), line * (static_cast<int>(look.rows.size()) + 3), {}};
    image.pixels.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) * 4);

    const HDC to = CreateCompatibleDC(nullptr);
    BITMAPINFO info{};
    info.bmiHeader = {sizeof(BITMAPINFOHEADER), image.width, -image.height, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    const HBITMAP canvas = CreateDIBSection(nullptr, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (canvas) {
        const HGDIOBJ oldCanvas = SelectObject(to, canvas);
        const HFONT font = CreateFontW(-textHeight, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, ANTIALIASED_QUALITY, DEFAULT_PITCH, L"Segoe UI");
        const HGDIOBJ oldFont = SelectObject(to, font);
        SetBkMode(to, TRANSPARENT);
        const auto fill = [&](RECT area, COLORREF color) {
            const HBRUSH brush = CreateSolidBrush(color);
            FillRect(to, &area, brush);
            DeleteObject(brush);
        };
        const auto write = [&](const std::string& text, int from, int until, int row, COLORREF color) {
            RECT area{from, row * line, until, (row + 1) * line};
            SetTextColor(to, color);
            DrawTextW(to, wide(text).c_str(), -1, &area, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX | DT_END_ELLIPSIS);
        };
        const int keys = image.width * 34 / 100, pad = image.width * 69 / 100, right = image.width - edge;
        fill({0, 0, image.width, image.height}, back);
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
            if (i == look.chosen) fill({edge / 2, at * line, image.width - edge / 2, (at + 1) * line}, row.waiting ? waitingBack : chosenBack);
            write(row.title, edge, keys - edge / 2, at, plain);
            write(row.waiting ? "Press a key or button" : row.keys, keys, row.waiting ? right : pad - edge / 2, at, plain);
            if (!row.waiting) write(row.pad, pad, right, at, plain);
        }
        const int under = static_cast<int>(look.rows.size()) + 1;
        if (look.below) write("\xE2\x96\xBC", right - textHeight, image.width, under, heading);
        write(look.message, edge, right - textHeight * 3 / 2, under, heading);
        write(look.help, edge, right, under + 1, dim);
        GdiFlush();
        const auto* from = static_cast<const std::uint8_t*>(bits);
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            image.pixels[i] = from[i + 2];
            image.pixels[i + 1] = from[i + 1];
            image.pixels[i + 2] = from[i];
            image.pixels[i + 3] = solid;
        }
        SelectObject(to, oldFont);
        DeleteObject(font);
        SelectObject(to, oldCanvas);
        DeleteObject(canvas);
    }
    DeleteDC(to);
    return image;
}

} // namespace accursed