// Made by AI
#include "theme.hpp"

#include <commctrl.h>
#include <dwmapi.h>
#include <richedit.h>
#include <uxtheme.h>
#include <vsstyle.h>

#include <cwchar>
#include <utility>

namespace accursed {

namespace {

constexpr Theme::Colors darkColors{
    .back = RGB(32, 32, 32), .field = RGB(45, 45, 48), .text = RGB(230, 230, 230), .heading = RGB(120, 180, 235), .border = RGB(90, 90, 95)};

Theme::Colors lightColors() {
    return {GetSysColor(COLOR_BTNFACE), GetSysColor(COLOR_WINDOW), GetSysColor(COLOR_WINDOWTEXT), RGB(0, 51, 153), GetSysColor(COLOR_BTNSHADOW)};
}

// Menus only turn dark through two functions that Windows has without a name.
// Where a version of Windows does not have them, menus stay light.
void darkenMenus(bool dark) {
    const HMODULE themes = GetModuleHandleW(L"uxtheme.dll");
    if (!themes) return;
    using SetMode = int(WINAPI*)(int);
    using Flush = void(WINAPI*)();
    const auto setMode = reinterpret_cast<SetMode>(reinterpret_cast<void*>(GetProcAddress(themes, MAKEINTRESOURCEA(135))));
    const auto flush = reinterpret_cast<Flush>(reinterpret_cast<void*>(GetProcAddress(themes, MAKEINTRESOURCEA(136))));
    if (!setMode || !flush) return;
    setMode(dark ? 2 : 3); // always dark, or always light
    flush();
}

// Windows draws a bright border around lists and boxes to type in, also when they are dark.
LRESULT CALLBACK drawBorder(HWND control, UINT message, WPARAM first, LPARAM second, UINT_PTR id, DWORD_PTR given) {
    if (message == WM_NCDESTROY) RemoveWindowSubclass(control, drawBorder, id);
    const LRESULT result = DefSubclassProc(control, message, first, second);
    const auto& theme = *reinterpret_cast<const Theme*>(given);
    if (message == WM_NCPAINT && theme.dark()) {
        RECT area{};
        GetWindowRect(control, &area);
        OffsetRect(&area, -area.left, -area.top);
        const HDC to = GetWindowDC(control);
        FrameRect(to, &area, theme.border());
        InflateRect(&area, -1, -1);
        FrameRect(to, &area, theme.field());
        ReleaseDC(control, to);
    }
    return result;
}

BOOL CALLBACK themeOne(HWND child, LPARAM given) {
    const auto& theme = *reinterpret_cast<const Theme*>(given);
    wchar_t type[32]{};
    GetClassNameW(child, type, 32);
    const auto is = [&](const wchar_t* name) { return _wcsicmp(type, name) == 0; };
    const wchar_t* explorer = theme.dark() ? L"DarkMode_Explorer" : nullptr;
    const wchar_t* fields = theme.dark() ? L"DarkMode_CFD" : nullptr;
    if (is(L"ListBox") || is(L"Edit") || is(WC_LISTVIEWW) || is(WC_TREEVIEWW) || is(MSFTEDIT_CLASS)) SetWindowSubclass(child, drawBorder, 1, static_cast<DWORD_PTR>(given));
    if (is(L"Button") || is(L"ListBox") || is(MSFTEDIT_CLASS)) {
        SetWindowTheme(child, explorer, nullptr);
    } else if (is(L"Edit")) {
        SetWindowTheme(child, fields, nullptr);
    } else if (is(L"ComboBox")) {
        SetWindowTheme(child, fields, nullptr);
        COMBOBOXINFO parts{};
        parts.cbSize = sizeof(parts);
        if (GetComboBoxInfo(child, &parts)) SetWindowTheme(parts.hwndList, explorer, nullptr); // its scroll bar
    } else if (is(WC_TREEVIEWW)) {
        SetWindowTheme(child, explorer, nullptr);
        SendMessageW(child, TVM_SETBKCOLOR, 0, static_cast<LPARAM>(theme.colors().field));
        SendMessageW(child, TVM_SETTEXTCOLOR, 0, static_cast<LPARAM>(theme.colors().text));
        SendMessageW(child, TVM_SETLINECOLOR, 0, static_cast<LPARAM>(theme.colors().border));
    } else if (is(WC_LISTVIEWW)) {
        SetWindowTheme(child, explorer, nullptr);
        SendMessageW(child, LVM_SETBKCOLOR, 0, static_cast<LPARAM>(theme.colors().field));
        SendMessageW(child, LVM_SETTEXTBKCOLOR, 0, static_cast<LPARAM>(theme.colors().field));
        SendMessageW(child, LVM_SETTEXTCOLOR, 0, static_cast<LPARAM>(theme.colors().text));
    }
    return TRUE;
}

} // namespace

Theme::~Theme() {
    for (const HBRUSH brush : {back_, field_, border_}) {
        if (brush) DeleteObject(brush);
    }
}

void Theme::setBrushes() {
    for (const auto& [brush, color] : {std::pair{&back_, colors_.back}, {&field_, colors_.field}, {&border_, colors_.border}}) {
        if (*brush) DeleteObject(*brush);
        *brush = CreateSolidBrush(color);
    }
}

void Theme::use(bool dark, HWND window) {
    dark_ = dark;
    colors_ = dark ? darkColors : lightColors();
    setBrushes();
    darkenMenus(dark);
    const BOOL bar = dark;
    DwmSetWindowAttribute(window, 20, &bar, sizeof(bar)); // the title bar. Older versions of Windows ignore it
    EnumChildWindows(window, themeOne, reinterpret_cast<LPARAM>(this));
    // The title bar only takes its new color when it is drawn as active or not active.
    const bool active = GetActiveWindow() == window;
    SendMessageW(window, WM_NCACTIVATE, !active, 0);
    SendMessageW(window, WM_NCACTIVATE, active, 0);
    RedrawWindow(window, nullptr, nullptr, RDW_INVALIDATE | RDW_ERASE | RDW_FRAME | RDW_ALLCHILDREN);
}

std::optional<LRESULT> Theme::paintHeading(const NMLVCUSTOMDRAW& draw) const {
    if (!dark_ || draw.dwItemType != LVCDI_GROUP || draw.nmcd.dwDrawStage != CDDS_PREPAINT) return std::nullopt;
    const HWND list = draw.nmcd.hdr.hwndFrom;
    const auto id = static_cast<WPARAM>(draw.nmcd.dwItemSpec);
    wchar_t text[64]{};
    LVGROUP group{};
    group.cbSize = sizeof(group);
    group.mask = LVGF_HEADER;
    group.pszHeader = text;
    group.cchHeader = 64;
    SendMessageW(list, LVM_GETGROUPINFO, id, reinterpret_cast<LPARAM>(&group));
    RECT area{};
    area.top = LVGGR_HEADER;
    SendMessageW(list, LVM_GETGROUPRECT, id, reinterpret_cast<LPARAM>(&area));
    const HDC to = draw.nmcd.hdc;
    const HGDIOBJ before = SelectObject(to, reinterpret_cast<HGDIOBJ>(SendMessageW(list, WM_GETFONT, 0, 0)));
    SetBkMode(to, TRANSPARENT);
    SetTextColor(to, colors_.heading);
    SIZE size{};
    GetTextExtentPoint32W(to, text, static_cast<int>(wcslen(text)), &size);
    area.left += size.cy / 2;
    DrawTextW(to, text, -1, &area, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    const LONG middle = (area.top + area.bottom) / 2;
    const RECT line{area.left + size.cx + size.cy / 2, middle, area.right - size.cy / 2, middle + 1};
    if (line.left < line.right) FillRect(to, &line, border_);
    SelectObject(to, before);
    return CDRF_SKIPDEFAULT;
}

std::optional<LRESULT> Theme::paintCheck(const NMHDR& news) const {
    if (!dark_ || news.code != NM_CUSTOMDRAW) return std::nullopt;
    wchar_t type[16]{};
    GetClassNameW(news.hwndFrom, type, 16);
    const LONG_PTR style = GetWindowLongPtrW(news.hwndFrom, GWL_STYLE);
    if (_wcsicmp(type, L"Button") != 0 || (style & BS_TYPEMASK) != BS_AUTOCHECKBOX || (style & BS_PUSHLIKE) != 0) return std::nullopt;
    const auto& draw = reinterpret_cast<const NMCUSTOMDRAW&>(news);
    if (draw.dwDrawStage != CDDS_PREPAINT) return std::nullopt;
    const HTHEME theme = OpenThemeData(news.hwndFrom, L"Button");
    if (!theme) return std::nullopt;
    const bool on = SendMessageW(news.hwndFrom, BM_GETCHECK, 0, 0) == BST_CHECKED, off = (draw.uItemState & CDIS_DISABLED) != 0;
    const int state = (on ? CBS_CHECKEDNORMAL : CBS_UNCHECKEDNORMAL) + (off ? 3 : (draw.uItemState & CDIS_SELECTED) != 0 ? 2 : (draw.uItemState & CDIS_HOT) != 0 ? 1 : 0);
    SIZE box{};
    GetThemePartSize(theme, draw.hdc, BP_CHECKBOX, state, nullptr, TS_DRAW, &box);
    RECT area = draw.rc;
    FillRect(draw.hdc, &area, back_);
    RECT mark{area.left, (area.top + area.bottom - box.cy) / 2, area.left + box.cx, 0};
    mark.bottom = mark.top + box.cy;
    DrawThemeBackground(theme, draw.hdc, BP_CHECKBOX, state, &mark, nullptr);
    CloseThemeData(theme);
    area.left = mark.right + box.cx / 3;
    wchar_t text[200]{};
    GetWindowTextW(news.hwndFrom, text, 200);
    SetBkMode(draw.hdc, TRANSPARENT);
    SetTextColor(draw.hdc, off ? RGB(130, 130, 130) : colors_.text);
    DrawTextW(draw.hdc, text, -1, &area, DT_SINGLELINE | DT_VCENTER | DT_NOPREFIX);
    if ((draw.uItemState & CDIS_FOCUS) != 0 && (SendMessageW(news.hwndFrom, WM_QUERYUISTATE, 0, 0) & UISF_HIDEFOCUS) == 0) {
        DrawTextW(draw.hdc, text, -1, &area, DT_SINGLELINE | DT_CALCRECT | DT_NOPREFIX);
        area.top = mark.top - 1, area.bottom = mark.bottom + 2, area.left -= 2, area.right += 2;
        DrawFocusRect(draw.hdc, &area);
    }
    return CDRF_SKIPDEFAULT;
}

HBRUSH Theme::paint(UINT message, HDC to) const {
    if (!dark_) return nullptr;
    const bool field = message == WM_CTLCOLOREDIT || message == WM_CTLCOLORLISTBOX;
    SetTextColor(to, colors_.text);
    SetBkColor(to, field ? colors_.field : colors_.back);
    return field ? field_ : back_;
}

} // namespace accursed
