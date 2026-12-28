// The model editor's window: lists and buttons around the picture.
//
//   accursed_editor.exe                 asks for a game.txt
//   accursed_editor.exe <game folder>   works on that game's models
//
// What the buttons do to a model is in model_editor.cpp, and what the mouse
// does in the picture is in viewport.cpp.

#include <windows.h>

#include <commctrl.h>
#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <cwchar>
#include <exception>
#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "accursed/editor/viewport.hpp"
#include "accursed/physics/physics.hpp"

// Modern-looking buttons and lists.
#pragma comment(linker, "\"/manifestdependency:type='win32' name='Microsoft.Windows.Common-Controls' version='6.0.0.0' processorArchitecture='*' publicKeyToken='6595b64144ccf1df' language='*'\"")

using namespace accursed;
namespace fs = std::filesystem;

namespace {

// The colours offered at first. "More colors" makes any other.
constexpr std::array<COLORREF, 24> palette{
    RGB(255, 255, 255), RGB(201, 209, 220), RGB(139, 144, 156), RGB(74, 79, 92),   RGB(34, 36, 43),    RGB(94, 62, 40),
    RGB(138, 90, 52),   RGB(169, 130, 90),  RGB(216, 164, 127), RGB(240, 205, 175), RGB(219, 64, 64),   RGB(242, 140, 40),
    RGB(226, 179, 60),  RGB(250, 226, 105), RGB(93, 165, 72),   RGB(48, 105, 62),   RGB(88, 198, 217),  RGB(63, 143, 181),
    RGB(59, 74, 122),   RGB(60, 100, 210),  RGB(140, 90, 191),  RGB(194, 75, 110),  RGB(237, 140, 178), RGB(20, 60, 60)};

enum Id : int {
    idKind = 100, // one for each mode
    idBases = 200, idNew, idModels, idOpen,
    idName, idSave, idParts, idAdd, idCopy, idMirror, idDelete, idPartName,
    idMove = 300, idResize, idPaint, idUndo, idRedo, idStep,
    idCorner, idFront, idSide, idTop, idCompare, idPlay,
    idRotate, idGrid, idShape, idEditShape, idPoints, idEdges, idFaces, idExtrude, idInset, idLoopCut, idSubdivide,
    idNumbers = 400, // nine boxes: position, size and turn
    idColors = 500,  // the palette
    idMoreColors = 600
};

constexpr std::array<std::pair<const wchar_t*, double>, 5> steps{
    {{L"1/16 block", 1.0 / 16}, {L"1/8 block", 1.0 / 8}, {L"1/4 block", 1.0 / 4}, {L"1/2 block", 1.0 / 2}, {L"Free", 0}}};

// Keys by the names that Viewport::key knows. Empty for any other.
std::string keyName(WPARAM code) {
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

std::wstring wide(const std::string& text) {
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length);
    return result;
}

std::string narrow(const std::wstring& text) {
    const int length = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0, nullptr, nullptr);
    std::string result(static_cast<std::size_t>(length), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), result.data(), length, nullptr, nullptr);
    return result;
}

std::string trimmed(const std::string& text) {
    const auto first = text.find_first_not_of(" \t");
    return first == std::string::npos ? "" : text.substr(first, text.find_last_not_of(" \t") - first + 1);
}

COLORREF toWindows(const Color& color) {
    const auto part = [](float value) { return static_cast<BYTE>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255)); };
    return RGB(part(color.red), part(color.green), part(color.blue));
}

Color fromWindows(COLORREF color) {
    return {GetRValue(color) / 255.0f, GetGValue(color) / 255.0f, GetBValue(color) / 255.0f};
}

fs::path programFolder() {
    std::vector<wchar_t> file(32768);
    GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size()));
    return fs::path(file.data()).parent_path();
}

class EditorWindow {
public:
    explicit EditorWindow(fs::path game) : game_(std::move(game)) {
        open();
        kernel_.add(makeWindowsPlatform({.width = 400, .height = 300, .inside = window_}));
        kernel_.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel_.add(makePhysics());
        kernel_.add(makeRendering());
        kernel_.start();
        view_ = std::make_unique<Viewport>(kernel_, editor_);
        view_->onChange = [this] { showModel(); };
        layOut();
        chooseKind(0);
        ShowWindow(window_, SW_SHOW);
    }
    ~EditorWindow() {
        view_.reset(); // before the modules it uses stop
        if (window_) SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
    }
    EditorWindow(const EditorWindow&) = delete;
    EditorWindow& operator=(const EditorWindow&) = delete;

    void run() {
        const std::array<ACCEL, 6> keys{{{FVIRTKEY | FCONTROL, 'S', idSave},
                                         {FVIRTKEY | FCONTROL, 'Z', idUndo},
                                         {FVIRTKEY | FCONTROL, 'Y', idRedo},
                                         {FVIRTKEY | FCONTROL, 'D', idCopy},
                                         {FVIRTKEY | FCONTROL, 'M', idMirror},
                                         {FVIRTKEY, VK_DELETE, idDelete}}};
        const HACCEL shortcuts = CreateAcceleratorTableW(const_cast<ACCEL*>(keys.data()), static_cast<int>(keys.size()));
        while (!done_) {
            MSG message;
            while (!done_ && PeekMessageW(&message, nullptr, 0, 0, PM_REMOVE)) {
                // While typing, Delete and Ctrl+Z belong to the text box.
                const bool typing = typingIn(GetFocus());
                if (!typing && pictureKey(message)) continue;
                const bool saving = message.message == WM_KEYDOWN && message.wParam == 'S';
                if ((!typing || saving) && TranslateAcceleratorW(window_, shortcuts, &message)) continue;
                if (IsDialogMessageW(window_, &message)) continue;
                TranslateMessage(&message);
                DispatchMessageW(&message);
            }
            if (IsIconic(window_)) Sleep(20);
            else kernel_.update(1.0 / 60);
        }
        DestroyAcceleratorTable(shortcuts);
    }

private:
    // Gives a key to the picture. True when it was used there.
    bool pictureKey(const MSG& message) {
        const bool alt = message.message == WM_SYSKEYDOWN;
        if (message.message != WM_KEYDOWN && !alt) return false;
        if (SendMessageW(GetFocus(), CB_GETDROPPEDSTATE, 0, 0)) return false; // choosing from an open list
        const std::string name = keyName(message.wParam);
        const bool busy = view_->busy(), held = (message.lParam & (1 << 30)) != 0;
        if (name.empty()) return busy && !alt;
        if (held && name != "backspace") return busy;
        const auto down = [](int key) { return GetKeyState(key) < 0; };
        return view_->key(name, down(VK_SHIFT), down(VK_CONTROL), alt);
    }

    // ---- Building the window ----

    void open() {
        SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
        INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES};
        InitCommonControlsEx(&controls);

        const HINSTANCE program = GetModuleHandleW(nullptr);
        WNDCLASSEXW description{};
        description.cbSize = sizeof(description);
        description.lpfnWndProc = &EditorWindow::handle;
        description.hInstance = program;
        description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        description.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        description.lpszClassName = L"AccursedModelEditor";
        RegisterClassExW(&description);
        window_ = CreateWindowExW(WS_EX_CONTROLPARENT, description.lpszClassName, L"Model Editor",
                                  WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT, 1280, 860, nullptr,
                                  nullptr, program, this);
        if (!window_) throw std::runtime_error("Windows could not open the editor");
        const int dpi = static_cast<int>(GetDpiForWindow(window_));
        SetWindowPos(window_, nullptr, 0, 0, MulDiv(1280, dpi, 96), MulDiv(860, dpi, 96), SWP_NOMOVE | SWP_NOZORDER);
        makeFont();

        const DWORD group = WS_GROUP | WS_TABSTOP;
        label("Make a");
        for (int i = 0; i < static_cast<int>(modelKinds().size()); ++i) {
            control(L"BUTTON", modelKinds()[static_cast<std::size_t>(i)].title, BS_AUTORADIOBUTTON | BS_PUSHLIKE | (i == 0 ? group : 0), idKind + i);
        }
        label("Start from");
        list(idBases);
        button("New from this", idNew);
        label("Your models");
        list(idModels);
        button("Open", idOpen);

        label("Model name");
        edit(idName);
        button("Save", idSave);
        label("Parts");
        control(L"LISTBOX", "", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | LBS_EXTENDEDSEL | WS_VSCROLL | WS_GROUP | WS_TABSTOP, idParts);
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idShape);
        button("Add", idAdd);
        button("Copy", idCopy);
        button("Mirror", idMirror);
        button("Delete", idDelete);
        label("Part name");
        edit(idPartName);
        for (const char* text : {"Position", "Size", "Turn"}) label(text);
        for (int i = 0; i < 9; ++i) edit(idNumbers + i);
        for (const char* text : {"left / right", "up / down", "front / back"}) label(text);
        label("Color");
        for (int i = 0; i < static_cast<int>(palette.size()); ++i) control(L"BUTTON", "", BS_OWNERDRAW, idColors + i);
        button("More colors...", idMoreColors);

        control(L"BUTTON", "Move", BS_AUTORADIOBUTTON | BS_PUSHLIKE | group, idMove);
        control(L"BUTTON", "Rotate", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idRotate);
        control(L"BUTTON", "Resize", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idResize);
        control(L"BUTTON", "Paint", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idPaint);
        button("Undo", idUndo);
        button("Redo", idRedo);
        label("Step");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idStep);
        control(L"BUTTON", "Grid", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idGrid);
        control(L"BUTTON", "Edit shape", BS_AUTOCHECKBOX | BS_PUSHLIKE | group, idEditShape);
        control(L"BUTTON", "Points", BS_AUTORADIOBUTTON | BS_PUSHLIKE | group, idPoints);
        control(L"BUTTON", "Edges", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idEdges);
        control(L"BUTTON", "Faces", BS_AUTORADIOBUTTON | BS_PUSHLIKE, idFaces);
        button("Extrude", idExtrude);
        button("Inset", idInset);
        button("Loop cut", idLoopCut);
        button("Subdivide", idSubdivide);
        label("View");
        button("Corner", idCorner);
        button("Front", idFront);
        button("Side", idSide);
        button("Top", idTop);
        label("Next to");
        control(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, idCompare);
        button("Play game", idPlay);
        status_ = CreateWindowExW(0, L"STATIC", L"", WS_CHILD | WS_VISIBLE | SS_LEFTNOWORDWRAP | SS_NOPREFIX, 0, 0, 0, 0, window_, nullptr, program, nullptr);
        SendMessageW(status_, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);

        for (const auto& [text, step] : steps) SendMessageW(item(idStep), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(text));
        SendMessageW(item(idStep), CB_SETCURSEL, 0, 0);
        for (const auto& shape : shapeKinds()) SendMessageW(item(idShape), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(shape.name).c_str()));
        SendMessageW(item(idShape), CB_SETCURSEL, 0, 0);
        SendMessageW(item(idMove), BM_SETCHECK, BST_CHECKED, 0);
        SendMessageW(item(idKind), BM_SETCHECK, BST_CHECKED, 0);
    }

    void makeFont() {
        const UINT dpi = GetDpiForWindow(window_);
        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
        const HFONT old = std::exchange(font_, CreateFontIndirectW(&metrics.lfMessageFont));
        EnumChildWindows(window_, [](HWND child, LPARAM font) -> BOOL {
            SendMessageW(child, WM_SETFONT, static_cast<WPARAM>(font), TRUE);
            return TRUE;
        }, reinterpret_cast<LPARAM>(font_));
        if (old) DeleteObject(old);
    }

    HWND control(const wchar_t* type, const std::string& text, DWORD style, int id) {
        const bool boxed = std::wcscmp(type, L"EDIT") == 0 || std::wcscmp(type, L"LISTBOX") == 0;
        const HWND made = CreateWindowExW(boxed ? WS_EX_CLIENTEDGE : 0, type, wide(text).c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0,
                                          0, window_, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(made, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
        return made;
    }
    void button(const char* text, int id) { control(L"BUTTON", text, BS_PUSHBUTTON | WS_GROUP | WS_TABSTOP, id); }
    void list(int id) { control(L"LISTBOX", "", LBS_NOTIFY | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_GROUP | WS_TABSTOP, id); }
    void edit(int id) { control(L"EDIT", "", ES_AUTOHSCROLL | WS_GROUP | WS_TABSTOP, id); }
    void label(const char* text) { labels_[text] = control(L"STATIC", text, SS_LEFT | SS_CENTERIMAGE | WS_GROUP, 0); }
    [[nodiscard]] HWND item(int id) const { return GetDlgItem(window_, id); }

    // Every size here is in pixels on an ordinary screen, and grows on a sharper one.
    void layOut() {
        RECT area{};
        GetClientRect(window_, &area);
        const int dpi = static_cast<int>(GetDpiForWindow(window_));
        const auto put = [&](HWND child, int x, int y, int width, int height) {
            MoveWindow(child, MulDiv(x, dpi, 96), MulDiv(y, dpi, 96), MulDiv(std::max(width, 0), dpi, 96),
                       MulDiv(std::max(height, 0), dpi, 96), TRUE);
        };
        const int width = MulDiv(area.right, 96, dpi), height = MulDiv(area.bottom, 96, dpi);
        constexpr int left = 230, right = 250, gap = 8, row = 26;

        // Left: modes, base models and saved models.
        int y = gap;
        put(labels_["Make a"], gap, y, 200, 20);
        y += 22;
        const int third = (left - 2 * gap - 2 * 4) / 3;
        for (int i = 0; i < static_cast<int>(modelKinds().size()); ++i) {
            put(item(idKind + i), gap + (i % 3) * (third + 4), y + (i / 3) * (row + 4), third, row);
        }
        y += (static_cast<int>(modelKinds().size() + 2) / 3) * (row + 4) + 6;
        const int lists = (height - y - 2 * (22 + row + 14)) / 2;
        for (const auto& [name, listId, buttonId] : {std::tuple{"Start from", idBases, idNew}, {"Your models", idModels, idOpen}}) {
            put(labels_[name], gap, y, 200, 20);
            put(item(listId), gap, y + 22, left - 2 * gap, lists);
            put(item(buttonId), gap, y + 22 + lists + 4, left - 2 * gap, row);
            y += 22 + lists + row + 14;
        }

        // Right: the model's name, its parts, and the chosen part.
        const int x = width - right + gap, across = right - 2 * gap;
        y = gap;
        put(labels_["Model name"], x, y, across, 20);
        put(item(idName), x, y + 22, across - 64, row);
        put(item(idSave), x + across - 60, y + 22, 60, row);
        y += 22 + row + 8;
        const int below = 22 + 3 * (row + 4) + 4 + 22 + row + 8 + 3 * (22 + row + 2) + 20 + 22 + 3 * 28 + row + 12;
        const int partsHeight = std::max(height - y - below, 60);
        put(labels_["Parts"], x, y, across, 20);
        put(item(idParts), x, y + 22, across, partsHeight);
        y += 22 + partsHeight + 4;
        const int half = (across - 4) / 2;
        put(item(idShape), x, y, half, 300);
        put(item(idAdd), x + half + 4, y, half, row);
        put(item(idCopy), x, y + row + 4, half, row);
        put(item(idMirror), x + half + 4, y + row + 4, half, row);
        put(item(idDelete), x, y + 2 * (row + 4), across, row);
        y += 3 * (row + 4) + 4;
        put(labels_["Part name"], x, y, across, 20);
        put(item(idPartName), x, y + 22, across, row);
        y += 22 + row + 8;
        const int cell = (across - 8) / 3;
        int column = 0;
        for (const char* text : {"left / right", "up / down", "front / back"}) put(labels_[text], x + column++ * (cell + 4), y, cell, 18);
        y += 18;
        int number = 0;
        for (const char* text : {"Position", "Size", "Turn"}) {
            put(labels_[text], x, y, across, 20);
            for (int i = 0; i < 3; ++i) put(item(idNumbers + number++), x + i * (cell + 4), y + 22, cell, row);
            y += 22 + row + 2;
        }
        y += 4;
        put(labels_["Color"], x, y, across, 20);
        y += 22;
        const int swatch = (across - 7 * 4) / 8;
        for (int i = 0; i < static_cast<int>(palette.size()); ++i) {
            put(item(idColors + i), x + (i % 8) * (swatch + 4), y + (i / 8) * 28, swatch, 24);
        }
        put(item(idMoreColors), x, y + 3 * 28 + 2, across, row);

        // Middle: three rows of buttons, the picture, and a line of help.
        int at = left;
        const auto next = [&](HWND child, int size, int top, int tall = 26) {
            put(child, at, top, size, tall);
            at += size + 4;
        };
        for (const int id : {idMove, idRotate, idResize, idPaint}) next(item(id), 56, gap);
        at += 12;
        for (const int id : {idUndo, idRedo}) next(item(id), 50, gap);
        at += 12;
        next(labels_["Step"], 34, gap);
        next(item(idStep), 100, gap, 300);
        at += 8;
        next(item(idGrid), 50, gap);
        at = left;
        next(labels_["View"], 34, gap + row + 6);
        for (const int id : {idCorner, idFront, idSide, idTop}) next(item(id), 54, gap + row + 6);
        at += 12;
        next(labels_["Next to"], 48, gap + row + 6);
        next(item(idCompare), 200, gap + row + 6, 400);
        at += 8;
        next(item(idPlay), 84, gap + row + 6);
        const int third_ = gap + 2 * (row + 6);
        at = left;
        next(item(idEditShape), 84, third_);
        at += 12;
        for (const int id : {idPoints, idEdges, idFaces}) next(item(id), 54, third_);
        at += 12;
        for (const auto& [id, size] : {std::pair{idExtrude, 62}, {idInset, 50}, {idLoopCut, 66}, {idSubdivide, 72}}) next(item(id), size, third_);
        const int top = third_ + row + 8;
        const HWND picture = view_ ? static_cast<HWND>(kernel_.get<Platform>().nativeWindow()) : nullptr;
        if (picture) put(picture, left, top, width - left - right, height - top - 30);
        put(status_, left, height - 24, width - left - right, 20);
        InvalidateRect(window_, nullptr, TRUE);
    }

    // ---- Showing what is being worked on ----

    void say(const std::string& text) { SetWindowTextW(status_, wide(text).c_str()); }

    void sayHelp() {
        if (view_->editingShape()) {
            say("Click points, edges or faces, with Shift for more. G moves, R rotates, S scales, E extrudes, I insets, Ctrl+R cuts. Tab goes back.");
            return;
        }
        const char* tools[] = {"Drag a part, or a colored handle, to move it.", "Drag a part, or a colored ring, to turn it.",
                               "Drag a side of a part to stretch it.", "Click a part to color it."};
        say(std::string(tools[static_cast<int>(view_->tool())]) + " Drag the background to turn the view, or hold Shift to slide it. The wheel zooms.");
    }

    [[nodiscard]] std::string textOf(HWND box) const {
        std::wstring text(static_cast<std::size_t>(GetWindowTextLengthW(box)) + 1, L'\0');
        text.resize(static_cast<std::size_t>(GetWindowTextW(box, text.data(), static_cast<int>(text.size()))));
        return trimmed(narrow(text));
    }

    void setText(int id, const std::string& text) {
        if (textOf(item(id)) != text) SetWindowTextW(item(id), wide(text).c_str());
        SendMessageW(item(id), EM_SETMODIFY, FALSE, 0);
    }

    static std::string number(double value) {
        char text[32];
        std::snprintf(text, sizeof(text), "%.4f", value);
        std::string result = text;
        result.erase(result.find_last_not_of('0') + 1);
        if (result.back() == '.') result.pop_back();
        return result == "-0" ? "0" : result;
    }

    // Brings every list, box and button up to date.
    void showModel() {
        const auto& parts = editor_.model().parts;
        std::vector<std::string> names;
        for (const auto& part : parts) names.push_back(part.name);
        if (names != shownParts_) {
            fill(idParts, names);
            shownParts_ = names;
        }
        for (std::size_t i = 0; i < parts.size(); ++i) {
            const bool shown = SendMessageW(item(idParts), LB_GETSEL, i, 0) > 0;
            if (shown != editor_.isSelected(i)) SendMessageW(item(idParts), LB_SETSEL, !shown, static_cast<LPARAM>(i));
        }

        const auto* part = editor_.selectedPart();
        setText(idPartName, part ? part->name : "");
        const std::array<double, 9> values = part ? std::array<double, 9>{part->position.x, part->position.y, part->position.z,
                                                                         part->size.x, part->size.y, part->size.z,
                                                                         part->turn.x, part->turn.y, part->turn.z}
                                                  : std::array<double, 9>{};
        for (int i = 0; i < 9; ++i) {
            setText(idNumbers + i, part ? number(values[static_cast<std::size_t>(i)]) : "");
            enable(idNumbers + i, part);
        }
        for (const int id : {idPartName, idCopy, idMirror}) enable(id, part);
        const bool shaping = view_->editingShape(), chosen = view_->elementsSelected() > 0;
        enable(idDelete, shaping ? chosen : part && editor_.selection().size() < parts.size());
        enable(idEditShape, part || parts.size() == 1);
        for (const int id : {idPoints, idEdges, idFaces, idLoopCut}) enable(id, shaping);
        for (const int id : {idExtrude, idInset, idSubdivide}) enable(id, shaping && chosen);
        check(idEditShape, shaping);
        const int element = idPoints + static_cast<int>(view_->element());
        for (const int id : {idPoints, idEdges, idFaces}) check(id, shaping && id == element);

        // While something follows the mouse, the line below tells what it is doing.
        const std::string doing = view_->status();
        if (!doing.empty()) say(doing);
        else if (!shownDoing_.empty() || shaping != shownShaping_) sayHelp();
        shownDoing_ = doing;
        shownShaping_ = shaping;
        enable(idUndo, editor_.canUndo());
        enable(idRedo, editor_.canRedo());

        const std::string title = (name_.empty() ? "New model" : name_) + (editor_.changed() ? " (not saved)" : "") + " - Model Editor";
        if (title != shownTitle_) SetWindowTextW(window_, wide(shownTitle_ = title).c_str());
    }

    void check(int id, bool on) {
        if ((SendMessageW(item(id), BM_GETCHECK, 0, 0) == BST_CHECKED) != on) SendMessageW(item(id), BM_SETCHECK, on ? BST_CHECKED : BST_UNCHECKED, 0);
    }

    void enable(int id, bool on) {
        if ((IsWindowEnabled(item(id)) != FALSE) == on) return;
        // A switched-off button would keep the keyboard to itself.
        if (!on && GetFocus() == item(id)) SetFocus(window_);
        EnableWindow(item(id), on);
    }

    void fill(int id, const std::vector<std::string>& lines) {
        SendMessageW(item(id), LB_RESETCONTENT, 0, 0);
        for (const auto& line : lines) SendMessageW(item(id), LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(line).c_str()));
    }

    [[nodiscard]] const ModelKind& kind() const { return modelKinds().at(static_cast<std::size_t>(kind_)); }
    [[nodiscard]] fs::path savedFolder(const ModelKind& of) const { return game_ / "models" / of.folder; }

    void showFiles() {
        // A game can bring its own base models as well.
        bases_.clear();
        std::vector<std::string> names;
        for (const auto& folder : {programFolder() / "base-models" / kind().folder, game_ / "base-models" / kind().folder}) {
            for (const auto& name : modelNames(folder)) {
                bases_.push_back(folder / toPath(name + ".txt"));
                names.push_back(name);
            }
        }
        fill(idBases, names);
        models_ = modelNames(savedFolder(kind()));
        fill(idModels, models_);
        const auto open = std::find(models_.begin(), models_.end(), name_);
        if (open != models_.end()) SendMessageW(item(idModels), LB_SETCURSEL, static_cast<WPARAM>(open - models_.begin()), 0);
        showComparisons();
    }

    // The choices for "Next to". Keeps the current one if it still exists.
    void showComparisons() {
        const std::string before = comparisonName();
        comparisons_ = {{"Nothing", [this] { view_->showAlone(); }}};
        const auto plain = [this](double depth) {
            return [this, depth] { view_->showBeside({"", {{"plain", {0, 0.5, 0}, {1, 1, depth}, {}, {0.55f, 0.57f, 0.62f}}}}); };
        };
        comparisons_.push_back({"Plain block", plain(1)});
        comparisons_.push_back({"Plain tile", plain(0.05)});
        for (const char* folder : {"block", "tile", "player", "enemy", "item"}) {
            const auto of = std::find_if(modelKinds().begin(), modelKinds().end(), [&](const ModelKind& k) { return k.folder == folder; });
            for (const auto& name : modelNames(savedFolder(*of))) {
                const fs::path path = savedFolder(*of) / toPath(name + ".txt");
                comparisons_.push_back({of->title + ": " + name, [this, path, name] { view_->showBeside(loadModel(path, name)); }});
            }
        }
        try {
            auto game = std::make_shared<GameData>(loadGame(game_));
            for (const auto& [name, scene] : game->scenes) {
                comparisons_.push_back({"Terrain: " + name, [this, game, &data = scene] { view_->showIn(data); }});
            }
        } catch (const std::exception& error) {
            say(std::string("The terrain cannot be shown. ") + error.what());
        }
        SendMessageW(item(idCompare), CB_RESETCONTENT, 0, 0);
        int chosen = 0;
        for (std::size_t i = 0; i < comparisons_.size(); ++i) {
            SendMessageW(item(idCompare), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(comparisons_[i].first).c_str()));
            if (comparisons_[i].first == before) chosen = static_cast<int>(i);
        }
        SendMessageW(item(idCompare), CB_SETCURSEL, static_cast<WPARAM>(chosen), 0);
        // After a file was removed, there may be nothing left to compare with.
        if (comparisonName() != before) view_->showAlone();
    }

    [[nodiscard]] std::string comparisonName() const {
        const auto at = SendMessageW(item(idCompare), CB_GETCURSEL, 0, 0);
        return at >= 0 && static_cast<std::size_t>(at) < comparisons_.size() ? comparisons_[static_cast<std::size_t>(at)].first : "";
    }

    // ---- What the buttons do ----

    // False when the person wants to stay with the current model.
    bool mayLeave() {
        if (view_->busy()) view_->cancel();
        applyBoxes();
        if (!editor_.changed()) return true;
        const std::wstring question = L"Save the changes to " + (name_.empty() ? std::wstring(L"this new model") : L"\"" + wide(name_) + L"\"") + L"?";
        const int answer = MessageBoxW(window_, question.c_str(), L"Model Editor", MB_YESNOCANCEL | MB_ICONQUESTION);
        return answer == IDNO || (answer == IDYES && save());
    }

    void chooseKind(int kind) {
        kind_ = kind;
        for (int i = 0; i < static_cast<int>(modelKinds().size()); ++i) {
            SendMessageW(item(idKind + i), BM_SETCHECK, i == kind_ ? BST_CHECKED : BST_UNCHECKED, 0);
        }
        name_.clear();
        showFiles();
        // The simplest useful start: the usual six-part model for players, or the first in the list.
        std::size_t first = 0;
        for (std::size_t i = 0; i < bases_.size(); ++i) {
            if (toText(bases_[i].stem()) == "Block_Base_Model_6") first = i;
        }
        if (!bases_.empty()) {
            SendMessageW(item(idBases), LB_SETCURSEL, first, 0);
            startNew(first);
        } else {
            editor_.start({"", {{"part", {0, 0.5, 0}}}});
            showNewModel();
        }
    }

    void startNew(std::size_t base) {
        editor_.start(loadModel(bases_.at(base), toText(bases_.at(base).filename())));
        name_.clear();
        SendMessageW(item(idModels), LB_SETCURSEL, static_cast<WPARAM>(-1), 0);
        showNewModel();
    }

    void openSaved(std::size_t index) {
        const std::string name = models_.at(index);
        editor_.start(loadModel(savedFolder(kind()) / toPath(name + ".txt"), name + ".txt"));
        name_ = name;
        showNewModel();
    }

    void showNewModel() {
        setText(idName, name_);
        view_->refresh();
        view_->frame();
        showModel();
        sayHelp();
    }

    bool save() {
        applyBoxes();
        const std::string name = textOf(item(idName));
        if (const std::string problem = nameProblem(name); !problem.empty()) {
            MessageBoxW(window_, wide(problem).c_str(), L"Model Editor", MB_OK | MB_ICONINFORMATION);
            SetFocus(item(idName));
            return false;
        }
        const fs::path path = savedFolder(kind()) / toPath(name + ".txt");
        if (name != name_ && fs::exists(path) &&
            MessageBoxW(window_, (L"There is already a model named \"" + wide(name) + L"\". Replace it?").c_str(), L"Model Editor",
                        MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
            return false;
        }
        saveModel(editor_.model(), path);
        name_ = name;
        editor_.markSaved();
        showFiles();
        showModel();
        say("Saved. Use it in a scene with: model = " + kind().folder + "/" + name_);
        return true;
    }

    // Takes in anything typed into the boxes about the chosen part.
    void applyBoxes() {
        const auto* chosen = editor_.selectedPart();
        if (!chosen) return;
        ModelPart part = *chosen;
        const auto typed = [&](int id) { return SendMessageW(item(id), EM_GETMODIFY, 0, 0) != 0; };
        bool any = false;
        std::string problem;
        if (typed(idPartName)) {
            any = true;
            const std::string name = textOf(item(idPartName));
            if (name.empty() || name.find_first_of("[]") != std::string::npos) problem = "A part needs a name without [ or ].";
            else part.name = name;
        }
        const std::array<double*, 9> values{&part.position.x, &part.position.y, &part.position.z, &part.size.x, &part.size.y,
                                            &part.size.z, &part.turn.x, &part.turn.y, &part.turn.z};
        for (int i = 0; i < 9; ++i) {
            if (!typed(idNumbers + i)) continue;
            any = true;
            const std::string text = textOf(item(idNumbers + i));
            double value = 0;
            const auto result = std::from_chars(text.data(), text.data() + text.size(), value);
            const bool good = result.ec == std::errc{} && result.ptr == text.data() + text.size() && std::isfinite(value) && std::abs(value) <= 1000;
            if (!good) problem = "\"" + text + "\" is not a number that can be used here.";
            else if (i >= 3 && i < 6 && value < 0.001) problem = "A size must be more than zero.";
            else *values[static_cast<std::size_t>(i)] = value;
        }
        if (!any) return;
        if (view_->busy()) { // something else is happening to the part, so put the boxes back
            view_->cancel();
            return;
        }
        if (problem.empty()) editor_.change(part);
        view_->refresh();
        showModel(); // also puts back the old value after a mistake
        if (!problem.empty()) say(problem);
    }

    // Zooms out when a new part would be outside the picture.
    void showSelected() {
        const Vec3 at = view_->onScreen(editor_.selectedPart()->position);
        const WindowSize size = kernel_.get<Platform>().windowSize();
        if (at.z <= 0 || at.x < 0 || at.y < 0 || at.x > size.width || at.y > size.height) view_->frame();
    }

    void useColor(COLORREF color) {
        view_->paint = fromWindows(color);
        Model model = editor_.model();
        for (const auto i : editor_.selection()) model.parts.at(i).color = view_->paint;
        editor_.change(std::move(model));
        view_->refresh();
        showModel();
    }

    void moreColors() {
        CHOOSECOLORW question{};
        question.lStructSize = sizeof(question);
        question.hwndOwner = window_;
        question.rgbResult = toWindows(editor_.selectedPart() ? editor_.selectedPart()->color : view_->paint);
        question.lpCustColors = customColors_.data();
        question.Flags = CC_FULLOPEN | CC_RGBINIT;
        if (ChooseColorW(&question)) useColor(question.rgbResult);
    }

    void play() {
        if (!mayLeave()) return;
        const fs::path program = programFolder() / "accursed.exe";
        const std::wstring argument = L"\"" + game_.wstring() + L"\"";
        if (reinterpret_cast<INT_PTR>(ShellExecuteW(window_, nullptr, program.c_str(), argument.c_str(), nullptr, SW_SHOWNORMAL)) <= 32) {
            throw std::runtime_error("Could not start accursed.exe. It should be in the same folder as the editor.");
        }
    }

    void command(int id, int notice) {
        if (!view_) return;
        const auto chosenIn = [&](int listId) { return SendMessageW(item(listId), LB_GETCURSEL, 0, 0); };
        const bool isBox = id == idPartName || (id >= idNumbers && id < idNumbers + 9);
        if (isBox) {
            if (notice == EN_KILLFOCUS) applyBoxes();
            return;
        }
        // Pressing something else ends whatever follows the mouse. Higher notices only tell about the keyboard.
        if (notice <= 2 && view_->busy()) view_->cancel();
        if (id >= idColors && id < idColors + static_cast<int>(palette.size())) {
            useColor(palette[static_cast<std::size_t>(id - idColors)]);
            return;
        }
        if (id >= idKind && id < idKind + static_cast<int>(modelKinds().size())) {
            if (id - idKind == kind_) return;
            if (mayLeave()) chooseKind(id - idKind);
            else for (int i = 0; i < static_cast<int>(modelKinds().size()); ++i) SendMessageW(item(idKind + i), BM_SETCHECK, i == kind_ ? BST_CHECKED : BST_UNCHECKED, 0);
            return;
        }
        const auto edited = [&] { view_->refresh(); showModel(); };
        switch (id) {
        case IDOK: // Enter was pressed
            if (GetFocus() == item(idName)) save();
            else applyBoxes();
            break;
        case idBases:
            if (notice != LBN_DBLCLK) break;
            [[fallthrough]];
        case idNew:
            if (chosenIn(idBases) >= 0) {
                const auto at = static_cast<std::size_t>(chosenIn(idBases));
                if (mayLeave()) startNew(at);
            }
            break;
        case idModels:
            if (notice != LBN_DBLCLK) break;
            [[fallthrough]];
        case idOpen:
            if (chosenIn(idModels) >= 0) {
                const std::string wanted = models_.at(static_cast<std::size_t>(chosenIn(idModels)));
                if (!mayLeave()) break;
                const auto at = std::find(models_.begin(), models_.end(), wanted); // saving may have changed the list
                if (at != models_.end()) openSaved(static_cast<std::size_t>(at - models_.begin()));
            }
            break;
        case idSave: save(); break;
        case idParts:
            if (notice == LBN_SELCHANGE) {
                // Keep the order in which they were chosen, because the last one is the active part.
                std::vector<int> lines(editor_.model().parts.size());
                lines.resize(static_cast<std::size_t>(std::max<LRESULT>(SendMessageW(item(idParts), LB_GETSELITEMS, lines.size(), reinterpret_cast<LPARAM>(lines.data())), 0)));
                auto selection = editor_.selection();
                std::erase_if(selection, [&](std::size_t i) { return std::find(lines.begin(), lines.end(), static_cast<int>(i)) == lines.end(); });
                for (const int line : lines) {
                    if (std::find(selection.begin(), selection.end(), static_cast<std::size_t>(line)) == selection.end()) selection.push_back(static_cast<std::size_t>(line));
                }
                editor_.select(std::move(selection));
                edited();
            }
            break;
        case idAdd: editor_.add(shapeKinds().at(static_cast<std::size_t>(SendMessageW(item(idShape), CB_GETCURSEL, 0, 0)))); edited(); showSelected(); break;
        case idCopy: editor_.copy(); edited(); break;
        case idMirror: editor_.mirror(); edited(); break;
        case idDelete: view_->removeSelected(); break;
        case idUndo: editor_.undo(); edited(); break;
        case idRedo: editor_.redo(); edited(); break;
        case idMove: view_->setTool(Tool::move); sayHelp(); break;
        case idRotate: view_->setTool(Tool::rotate); sayHelp(); break;
        case idResize: view_->setTool(Tool::resize); sayHelp(); break;
        case idPaint: view_->setTool(Tool::paint); sayHelp(); break;
        case idStep:
            if (notice == CBN_SELCHANGE) editor_.step = steps.at(static_cast<std::size_t>(SendMessageW(item(idStep), CB_GETCURSEL, 0, 0))).second;
            break;
        case idGrid: view_->showGrid(!view_->gridShown()); break;
        case idEditShape: view_->editShape(!view_->editingShape()); break;
        case idPoints: view_->setElement(Element::point); break;
        case idEdges: view_->setElement(Element::edge); break;
        case idFaces: view_->setElement(Element::face); break;
        case idExtrude: view_->begin(Action::extrude, true); break;
        case idInset: view_->begin(Action::inset, true); break;
        case idLoopCut: view_->begin(Action::loopCut, true); break;
        case idSubdivide: view_->subdivideSelected(); break;
        case idCorner: view_->turnTo(30, 20); view_->frame(); break;
        case idFront: view_->turnTo(0, 0); view_->frame(); break;
        case idSide: view_->turnTo(-90, 0); view_->frame(); break;
        case idTop: view_->turnTo(0, 89); view_->frame(); break;
        case idCompare:
            if (notice == CBN_SELCHANGE) comparisons_.at(static_cast<std::size_t>(SendMessageW(item(idCompare), CB_GETCURSEL, 0, 0))).second();
            break;
        case idMoreColors: moreColors(); break;
        case idPlay: play(); break;
        default: break;
        }
    }

    static bool typingIn(HWND box) {
        wchar_t type[16]{};
        return box && GetClassNameW(box, type, 16) && std::wcscmp(type, L"Edit") == 0;
    }

    LRESULT receive(UINT message, WPARAM first, LPARAM second) {
        switch (message) {
        case WM_COMMAND: command(LOWORD(first), HIWORD(first)); return 0;
        case WM_CLOSE:
            if (mayLeave()) done_ = true;
            return 0;
        case WM_SIZE:
            if (view_ && first != SIZE_MINIMIZED) layOut();
            return 0;
        case WM_GETMINMAXINFO: {
            const int dpi = static_cast<int>(GetDpiForWindow(window_));
            reinterpret_cast<MINMAXINFO*>(second)->ptMinTrackSize = {MulDiv(1100, dpi, 96), MulDiv(760, dpi, 96)};
            return 0;
        }
        case WM_DPICHANGED: {
            const auto* area = reinterpret_cast<const RECT*>(second);
            makeFont();
            SetWindowPos(window_, nullptr, area->left, area->top, area->right - area->left, area->bottom - area->top, SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_MOUSEWHEEL: // the wheel zooms even while a list or button has the keyboard
            if (view_) kernel_.messages().publish(MouseWheelTurned{GET_WHEEL_DELTA_WPARAM(first) / double{WHEEL_DELTA}});
            return 0;
        case WM_DRAWITEM: {
            const auto* draw = reinterpret_cast<const DRAWITEMSTRUCT*>(second);
            const HBRUSH brush = CreateSolidBrush(palette.at(draw->CtlID - idColors));
            FillRect(draw->hDC, &draw->rcItem, brush);
            DeleteObject(brush);
            FrameRect(draw->hDC, &draw->rcItem, GetSysColorBrush(COLOR_BTNSHADOW));
            return TRUE;
        }
        default: return DefWindowProcW(window_, message, first, second);
        }
    }

    static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM first, LPARAM second) {
        if (message == WM_NCCREATE) {
            auto* self = static_cast<EditorWindow*>(reinterpret_cast<const CREATESTRUCTW*>(second)->lpCreateParams);
            self->window_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(self));
        }
        auto* self = reinterpret_cast<EditorWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        if (!self) return DefWindowProcW(window, message, first, second);
        // Errors must not travel through Windows' own code, so they are shown here.
        try {
            return self->receive(message, first, second);
        } catch (const std::exception& error) {
            MessageBoxW(window, wide(error.what()).c_str(), L"Something went wrong", MB_OK | MB_ICONWARNING);
            return 0;
        }
    }

    fs::path game_;
    HWND window_ = nullptr, status_ = nullptr;
    HFONT font_ = nullptr;
    std::map<std::string, HWND> labels_;
    bool done_ = false;

    ModelEditor editor_;
    Kernel kernel_;
    std::unique_ptr<Viewport> view_;

    int kind_ = 0;
    std::string name_; // of the open model, or empty while it has never been saved
    std::vector<fs::path> bases_;
    std::vector<std::string> models_, shownParts_;
    std::string shownTitle_, shownDoing_;
    bool shownShaping_ = false;
    std::vector<std::pair<std::string, std::function<void()>>> comparisons_;
    std::array<COLORREF, 16> customColors_{};
};

// Empty when the person cancels.
fs::path askForGame() {
    std::vector<wchar_t> file(32768);
    OPENFILENAMEW question{};
    question.lStructSize = sizeof(question);
    question.lpstrFilter = L"Game (game.txt)\0game.txt\0";
    question.lpstrFile = file.data();
    question.nMaxFile = static_cast<DWORD>(file.size());
    question.lpstrTitle = L"Choose the game.txt of the game to make models for";
    question.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&question) ? fs::path(file.data()) : fs::path();
}

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int count = 0;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    fs::path folder = count > 1 ? fs::path(arguments[1]) : fs::path();
    LocalFree(arguments);
    if (folder.empty()) folder = askForGame();
    if (folder.empty()) return 0;
    folder = fs::absolute(folder);
    if (folder.filename() == L"game.txt") folder = folder.parent_path();
    try {
        if (!fs::exists(folder / "game.txt")) throw std::runtime_error("There is no game.txt in " + toText(folder));
        EditorWindow(folder).run();
        return 0;
    } catch (const std::exception& error) {
        MessageBoxW(nullptr, wide(error.what()).c_str(), L"The editor has to close", MB_OK | MB_ICONERROR);
        return 1;
    }
}
