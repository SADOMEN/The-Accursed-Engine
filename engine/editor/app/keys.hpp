// Made by AI
#pragma once

#include <windows.h>

#include <string>

namespace accursed {

// Keys by the names that Viewport::key and SceneView::key know. Empty for any other.
inline std::string keyName(WPARAM code) {
    if (code >= 'A' && code <= 'Z') return std::string(1, static_cast<char>(code - 'A' + 'a'));
    if (code >= '0' && code <= '9') return std::string(1, static_cast<char>(code));
    if (code >= VK_NUMPAD0 && code <= VK_NUMPAD9) return "num" + std::to_string(code - VK_NUMPAD0);
    switch (code) {
    case VK_TAB: return "tab";
    case VK_ESCAPE: return "escape";
    case VK_RETURN: return "enter";
    case VK_SPACE: return "space";
    case VK_BACK: return "backspace";
    case VK_DELETE: return "delete";
    case VK_HOME: return "home";
    case VK_OEM_MINUS:
    case VK_SUBTRACT: return "minus";
    case VK_OEM_PERIOD: return "period";
    case VK_DECIMAL: return "numperiod";
    default: return "";
    }
}

// Whether the keys belong to a text box now.
inline bool isTextBox(HWND window) {
    wchar_t name[32]{};
    return window && GetClassNameW(window, name, 32) > 0 && (_wcsicmp(name, L"Edit") == 0 || _wcsicmp(name, L"RICHEDIT50W") == 0);
}

} // namespace accursed
