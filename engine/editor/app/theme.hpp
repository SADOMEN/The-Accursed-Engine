// Made by AI
#pragma once

// The colors of the editor's window: light, as Windows draws it, or dark.
// To change how dark mode looks, change the colors in theme.cpp.

#include <windows.h>
// After windows.h, which it needs.
#include <commctrl.h>

#include <optional>

namespace accursed {

class Theme {
public:
    struct Colors {
        COLORREF back = 0, field = 0; // the window, and what can be typed or chosen in
        COLORREF text = 0, heading = 0, border = 0;
    };

    Theme() = default;
    ~Theme();
    Theme(const Theme&) = delete;
    Theme& operator=(const Theme&) = delete;

    // Call again after making new controls.
    void use(bool dark, HWND window);
    [[nodiscard]] bool dark() const { return dark_; }
    [[nodiscard]] const Colors& colors() const { return colors_; }
    [[nodiscard]] HBRUSH back() const { return back_; }
    [[nodiscard]] HBRUSH field() const { return field_; }
    [[nodiscard]] HBRUSH border() const { return border_; }

    // The answer to WM_CTLCOLOREDIT and the messages like it, or null to leave it to Windows.
    [[nodiscard]] HBRUSH paint(UINT message, HDC to) const;
    // Draws the name of a group in a list, and gives the answer to its NM_CUSTOMDRAW. Empty leaves it to Windows.
    [[nodiscard]] std::optional<LRESULT> paintHeading(const NMLVCUSTOMDRAW& draw) const;
    // The same for a box to check, whose words Windows would draw in black.
    [[nodiscard]] std::optional<LRESULT> paintCheck(const NMHDR& news) const;

private:
    void setBrushes();

    bool dark_ = false;
    Colors colors_;
    HBRUSH back_ = nullptr, field_ = nullptr, border_ = nullptr;
};

} // namespace accursed
