// Made by AI
#include "ask_dialog.hpp"

#include <windows.h>

#include <commctrl.h>
#include <commdlg.h>
#include <shobjidl.h>

#include <algorithm>
#include <stdexcept>

#include "accursed/project/model.hpp"
#include "theme.hpp"
#include "wide_text.hpp"

namespace accursed {

namespace {

constexpr int firstId = 100, buttonId = 300, problemId = 400; // a "Choose" button has the id of its field and 200 more
constexpr int wide_ = 460, gap = 12, row = 26, listTall = 90; // pixels on an ordinary screen

std::wstring textOf(HWND control) {
    std::wstring text(static_cast<std::size_t>(GetWindowTextLengthW(control)) + 1, L'\0');
    text.resize(static_cast<std::size_t>(GetWindowTextW(control, text.data(), static_cast<int>(text.size()))));
    return text;
}

// Empty when the person cancels.
std::wstring chooseFolder(HWND over) {
    std::wstring result;
    IFileOpenDialog* dialog = nullptr;
    const HRESULT started = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dialog)))) {
        FILEOPENDIALOGOPTIONS options = 0;
        dialog->GetOptions(&options);
        dialog->SetOptions(options | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
        IShellItem* item = nullptr;
        if (SUCCEEDED(dialog->Show(over)) && SUCCEEDED(dialog->GetResult(&item))) {
            wchar_t* path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path))) {
                result = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
        dialog->Release();
    }
    if (SUCCEEDED(started)) CoUninitialize();
    return result;
}

std::wstring choosePicture(HWND over) {
    std::vector<wchar_t> file(32768);
    OPENFILENAMEW question{};
    question.lStructSize = sizeof(question);
    question.hwndOwner = over;
    question.lpstrFilter = L"Pictures\0*.png;*.jpg;*.jpeg;*.bmp\0";
    question.lpstrFile = file.data();
    question.nMaxFile = static_cast<DWORD>(file.size());
    question.lpstrTitle = L"Choose a picture";
    question.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&question) ? std::wstring(file.data()) : std::wstring();
}

class AskWindow {
public:
    AskWindow(HWND over, bool dark, const std::string& title, std::vector<AskField>& fields, const std::string& button, const std::function<std::string(const std::vector<AskField>&)>& done)
        : fields_(fields), done_(done) {
        const HINSTANCE program = GetModuleHandleW(nullptr);
        WNDCLASSEXW description{};
        description.cbSize = sizeof(description);
        description.lpfnWndProc = &AskWindow::handle;
        description.hInstance = program;
        description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        description.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
        description.lpszClassName = L"AccursedAsk";
        RegisterClassExW(&description); // fails harmlessly the second time
        dpi_ = static_cast<int>(GetDpiForWindow(over));

        int height = gap;
        for (const auto& field : fields_) height += tall(field) + 8;
        height += 40 + row + gap;
        RECT area{0, 0, size(wide_), size(height)};
        const DWORD style = WS_POPUP | WS_CAPTION | WS_SYSMENU | WS_CLIPCHILDREN;
        AdjustWindowRectExForDpi(&area, style, FALSE, WS_EX_DLGMODALFRAME, static_cast<UINT>(dpi_));
        RECT behind{};
        GetWindowRect(over, &behind);
        const int across = area.right - area.left, down = area.bottom - area.top;
        window_ = CreateWindowExW(WS_EX_DLGMODALFRAME | WS_EX_CONTROLPARENT, description.lpszClassName, wide(title).c_str(), style, (behind.left + behind.right - across) / 2,
                                  std::max<int>((behind.top + behind.bottom - down) / 2, 0), across, down, over, nullptr, program, this);
        if (!window_) throw std::runtime_error("Windows could not open a window");
        NONCLIENTMETRICSW metrics{};
        metrics.cbSize = sizeof(metrics);
        SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, static_cast<UINT>(dpi_));
        font_ = CreateFontIndirectW(&metrics.lfMessageFont);

        int y = gap;
        constexpr int names = 130, left = gap + names, room = wide_ - 2 * gap - names;
        for (std::size_t i = 0; i < fields_.size(); ++i) {
            const AskField& field = fields_[i];
            const int id = firstId + static_cast<int>(i);
            using Kind = AskField::Kind;
            if (field.kind == Kind::note) add(L"STATIC", field.label, SS_LEFT | SS_NOPREFIX, id, gap, y, wide_ - 2 * gap, tall(field));
            else if (field.kind == Kind::check) {
                add(L"BUTTON", field.label, BS_AUTOCHECKBOX | WS_TABSTOP, id, left, y, room, row);
                SendMessageW(item(id), BM_SETCHECK, field.value == "yes" ? BST_CHECKED : BST_UNCHECKED, 0);
            } else {
                add(L"STATIC", field.label, SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX, -1, gap, y, names - 6, row);
                if (field.kind == Kind::choice) {
                    add(L"COMBOBOX", "", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP, id, left, y, room, 300);
                    for (const auto& choice : field.choices) SendMessageW(item(id), CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(choice).c_str()));
                    const auto now = std::find(field.choices.begin(), field.choices.end(), field.value);
                    SendMessageW(item(id), CB_SETCURSEL, static_cast<WPARAM>(now == field.choices.end() ? 0 : now - field.choices.begin()), 0);
                } else if (field.kind == Kind::list) {
                    add(L"LISTBOX", "", LBS_MULTIPLESEL | LBS_NOINTEGRALHEIGHT | WS_VSCROLL | WS_TABSTOP, id, left, y, room, listTall, WS_EX_CLIENTEDGE);
                    for (std::size_t k = 0; k < field.choices.size(); ++k) {
                        SendMessageW(item(id), LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(wide(field.choices[k]).c_str()));
                        if (std::find(field.chosen.begin(), field.chosen.end(), field.choices[k]) != field.chosen.end()) SendMessageW(item(id), LB_SETSEL, TRUE, static_cast<LPARAM>(k));
                    }
                } else {
                    const bool chooses = field.kind == Kind::folder || field.kind == Kind::picture;
                    add(L"EDIT", field.value, ES_AUTOHSCROLL | WS_TABSTOP, id, left, y, room - (chooses ? 84 : 0), row, WS_EX_CLIENTEDGE);
                    if (chooses) add(L"BUTTON", "Choose...", BS_PUSHBUTTON | WS_TABSTOP, id + buttonId - firstId, left + room - 80, y, 80, row);
                }
            }
            y += tall(field) + 8;
        }
        add(L"STATIC", "", SS_LEFT | SS_NOPREFIX, problemId, gap, y, wide_ - 2 * gap, 36);
        y += 40;
        add(L"BUTTON", button, BS_DEFPUSHBUTTON | WS_TABSTOP, IDOK, wide_ - gap - 90 - 8 - 130, y, 130, row);
        add(L"BUTTON", "Cancel", BS_PUSHBUTTON | WS_TABSTOP, IDCANCEL, wide_ - gap - 90, y, 90, row);
        theme_.use(dark, window_);
    }
    ~AskWindow() {
        SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
        DestroyWindow(window_);
        if (font_) DeleteObject(font_);
    }
    AskWindow(const AskWindow&) = delete;
    AskWindow& operator=(const AskWindow&) = delete;

    bool wait(HWND over) {
        EnableWindow(over, FALSE);
        ShowWindow(window_, SW_SHOW);
        for (std::size_t i = 0; i < fields_.size(); ++i) {
            if (fields_[i].kind == AskField::Kind::note) continue;
            SetFocus(item(firstId + static_cast<int>(i)));
            SendMessageW(GetFocus(), EM_SETSEL, 0, -1);
            break;
        }
        while (!over_) {
            MSG message;
            const BOOL more = GetMessageW(&message, nullptr, 0, 0);
            if (more <= 0) {
                if (more == 0) PostQuitMessage(static_cast<int>(message.wParam)); // for the loop outside
                break;
            }
            if (IsDialogMessageW(window_, &message)) continue;
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
        EnableWindow(over, TRUE); // before this window goes, or another program comes to the front
        SetForegroundWindow(over);
        return worked_;
    }

private:
    [[nodiscard]] int size(int pixels) const { return MulDiv(pixels, dpi_, 96); }
    [[nodiscard]] HWND item(int id) const { return GetDlgItem(window_, id); }
    [[nodiscard]] static int tall(const AskField& field) {
        if (field.kind == AskField::Kind::list) return listTall;
        return field.kind == AskField::Kind::note ? 18 * (1 + static_cast<int>(field.label.size()) / 70) : row;
    }

    void add(const wchar_t* type, const std::string& text, DWORD style, int id, int x, int y, int width, int height, DWORD more = 0) {
        const HWND made = CreateWindowExW(more, type, wide(text).c_str(), WS_CHILD | WS_VISIBLE | style, size(x), size(y), size(width), size(height), window_,
                                          reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
        SendMessageW(made, WM_SETFONT, reinterpret_cast<WPARAM>(font_), TRUE);
    }

    void read() {
        for (std::size_t i = 0; i < fields_.size(); ++i) {
            AskField& field = fields_[i];
            const HWND from = item(firstId + static_cast<int>(i));
            if (field.kind == AskField::Kind::note) continue;
            if (field.kind == AskField::Kind::check) field.value = SendMessageW(from, BM_GETCHECK, 0, 0) == BST_CHECKED ? "yes" : "no";
            else if (field.kind == AskField::Kind::choice) {
                const LRESULT line = SendMessageW(from, CB_GETCURSEL, 0, 0);
                field.value = line < 0 ? "" : field.choices.at(static_cast<std::size_t>(line));
            } else if (field.kind == AskField::Kind::list) {
                field.chosen.clear();
                for (std::size_t k = 0; k < field.choices.size(); ++k) {
                    if (SendMessageW(from, LB_GETSEL, k, 0) > 0) field.chosen.push_back(field.choices[k]);
                }
            } else {
                field.value = narrow(textOf(from));
                field.value.erase(0, field.value.find_first_not_of(" \t"));
                field.value.erase(field.value.find_last_not_of(" \t") + 1);
            }
        }
    }

    LRESULT receive(UINT message, WPARAM first, LPARAM second) {
        switch (message) {
        case WM_COMMAND: {
            const int id = LOWORD(first);
            if (id == IDCANCEL) over_ = true;
            else if (id == IDOK) {
                read();
                std::string problem;
                const HCURSOR before = SetCursor(LoadCursorW(nullptr, IDC_WAIT));
                try {
                    problem = done_(fields_);
                } catch (const std::exception& error) {
                    problem = error.what();
                }
                SetCursor(before);
                SetWindowTextW(item(problemId), wide(problem).c_str());
                if (problem.empty()) worked_ = over_ = true;
            } else if (id >= buttonId && id < buttonId + static_cast<int>(fields_.size())) {
                const AskField& field = fields_[static_cast<std::size_t>(id - buttonId)];
                const std::wstring chosen = field.kind == AskField::Kind::folder ? chooseFolder(window_) : choosePicture(window_);
                if (!chosen.empty()) SetWindowTextW(item(id - buttonId + firstId), chosen.c_str());
            }
            return 0;
        }
        case WM_CLOSE: over_ = true; return 0;
        case WM_NOTIFY: return theme_.paintCheck(*reinterpret_cast<const NMHDR*>(second)).value_or(0);
        case WM_ERASEBKGND: {
            RECT area{};
            GetClientRect(window_, &area);
            FillRect(reinterpret_cast<HDC>(first), &area, theme_.back() ? theme_.back() : GetSysColorBrush(COLOR_BTNFACE));
            return 1;
        }
        case WM_CTLCOLORSTATIC:
        case WM_CTLCOLORBTN:
        case WM_CTLCOLOREDIT:
        case WM_CTLCOLORLISTBOX: {
            const HDC to = reinterpret_cast<HDC>(first);
            const HBRUSH brush = theme_.paint(message, to);
            const LRESULT usual = brush ? reinterpret_cast<LRESULT>(brush) : DefWindowProcW(window_, message, first, second);
            if (GetDlgCtrlID(reinterpret_cast<HWND>(second)) == problemId) SetTextColor(to, theme_.dark() ? RGB(255, 130, 120) : RGB(190, 20, 10));
            return usual;
        }
        default: return DefWindowProcW(window_, message, first, second);
        }
    }

    static LRESULT CALLBACK handle(HWND window, UINT message, WPARAM first, LPARAM second) {
        if (message == WM_NCCREATE) {
            auto* made = static_cast<AskWindow*>(reinterpret_cast<const CREATESTRUCTW*>(second)->lpCreateParams);
            made->window_ = window;
            SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(made));
        }
        auto* self = reinterpret_cast<AskWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
        return self ? self->receive(message, first, second) : DefWindowProcW(window, message, first, second);
    }

    std::vector<AskField>& fields_;
    const std::function<std::string(const std::vector<AskField>&)>& done_;
    HWND window_ = nullptr;
    HFONT font_ = nullptr;
    Theme theme_;
    int dpi_ = 96;
    bool over_ = false, worked_ = false;
};

} // namespace

bool ask(HWND over, bool dark, const std::string& title, std::vector<AskField>& fields, const std::string& button, const std::function<std::string(const std::vector<AskField>&)>& done) {
    return AskWindow(over, dark, title, fields, button, done).wait(over);
}

} // namespace accursed
