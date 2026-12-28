// Made by AI
#include "code_window.hpp"

#include <commctrl.h>
#include <commdlg.h>
#include <ole2.h>
#include <richedit.h>
#include <richole.h>
#include <shellapi.h>
#include <tom.h>

#include <algorithm>
#include <array>
#include <cwchar>
#include <fstream>
#include <iterator>
#include <set>
#include <stdexcept>
#include <utility>

#include "accursed/project/game_files.hpp"
#include "wide_text.hpp"

namespace accursed {

namespace fs = std::filesystem;

namespace {

enum Id : int {
    idSearch = 100, idList, idWhere, idCode, idNumbers, idStatus,
    idSave, idBack, idEngine, idOutside, idFolder, idFind, idFindNext,
    idCut = 200, idCopy, idPaste, idUndo, idRedo, idAll
};

constexpr UINT chosenInList = WM_APP + 1; // an item of the list, by number

struct CodeColors {
    COLORREF back, lit, text, note, heading, name, number, wrong;
};
constexpr CodeColors darkCode{RGB(30, 30, 30),    RGB(48, 52, 62),    RGB(222, 222, 222), RGB(115, 160, 100),
                              RGB(120, 180, 235), RGB(225, 180, 130), RGB(120, 120, 125), RGB(255, 130, 120)};
constexpr CodeColors lightCode{RGB(255, 255, 255), RGB(232, 240, 252), RGB(25, 25, 25),    RGB(30, 120, 40),
                               RGB(0, 70, 170),    RGB(150, 70, 0),    RGB(130, 130, 135), RGB(190, 20, 10)};
const CodeColors& codeColors(bool dark) { return dark ? darkCode : lightCode; }

std::string withPlainLines(const std::string& text) {
    std::string result;
    result.reserve(text.size());
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] != '\r') result += text[i];
        else if (i + 1 == text.size() || text[i + 1] != '\n') result += '\n';
    }
    return result;
}

std::string bytesOf(const fs::path& file) { return readTextFile(file, toText(file.filename())); }

} // namespace

CodeWindow::CodeWindow(bool dark) { open(dark); }

CodeWindow::~CodeWindow() {
    if (window_) SetWindowLongPtrW(window_, GWLP_USERDATA, 0);
    if (code_) RemoveWindowSubclass(code_, &CodeWindow::handleCode, 1);
    if (window_) RemoveWindowSubclass(item(idNumbers), &CodeWindow::handleNumbers, 1);
    if (document_) document_->Release();
    if (window_) DestroyWindow(window_);
    for (const HFONT font : {font_, codeFont_}) {
        if (font) DeleteObject(font);
    }
    if (richText_) FreeLibrary(richText_);
}

// ---- Building the window ----

HWND CodeWindow::control(const wchar_t* type, const std::string& text, DWORD style, int id, DWORD more) {
    const HWND made = CreateWindowExW(more, type, wide(text).c_str(), WS_CHILD | WS_VISIBLE | style, 0, 0, 0, 0, window_,
                                      reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), GetModuleHandleW(nullptr), nullptr);
    if (!made) throw std::runtime_error("Windows could not open the Code window");
    return made;
}

void CodeWindow::open(bool dark) {
    richText_ = LoadLibraryExW(L"Msftedit.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!richText_) throw std::runtime_error("Windows has no text box for code (Msftedit.dll)");
    INITCOMMONCONTROLSEX controls{sizeof(controls), ICC_STANDARD_CLASSES | ICC_TREEVIEW_CLASSES};
    InitCommonControlsEx(&controls);

    const HINSTANCE program = GetModuleHandleW(nullptr);
    WNDCLASSEXW description{};
    description.cbSize = sizeof(description);
    description.lpfnWndProc = &CodeWindow::handle;
    description.hInstance = program;
    description.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    description.hbrBackground = GetSysColorBrush(COLOR_BTNFACE);
    description.lpszClassName = L"AccursedCode";
    RegisterClassExW(&description); // fails harmlessly the second time
    window_ = CreateWindowExW(WS_EX_CONTROLPARENT, description.lpszClassName, L"Code", WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT,
                              CW_USEDEFAULT, 1080, 760, nullptr, nullptr, program, this);
    if (!window_) throw std::runtime_error("Windows could not open the Code window");
    const int dpi = static_cast<int>(GetDpiForWindow(window_));
    SetWindowPos(window_, nullptr, 0, 0, MulDiv(1080, dpi, 96), MulDiv(760, dpi, 96), SWP_NOMOVE | SWP_NOZORDER);

    const DWORD stop = WS_GROUP | WS_TABSTOP;
    control(L"EDIT", "", ES_AUTOHSCROLL | stop, idSearch, WS_EX_CLIENTEDGE);
    SendMessageW(item(idSearch), EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Search this game"));
    control(WC_TREEVIEWW, "", TVS_HASBUTTONS | TVS_HASLINES | TVS_LINESATROOT | TVS_SHOWSELALWAYS | stop, idList, WS_EX_CLIENTEDGE);
    control(L"STATIC", "", SS_LEFT | SS_CENTERIMAGE | SS_NOPREFIX | SS_ENDELLIPSIS, idWhere);
    control(L"EDIT", "", ES_AUTOHSCROLL | stop, idFind, WS_EX_CLIENTEDGE);
    SendMessageW(item(idFind), EM_SETCUEBANNER, TRUE, reinterpret_cast<LPARAM>(L"Find in this file"));
    control(L"BUTTON", "Find next", BS_PUSHBUTTON | stop, idFindNext);
    control(L"STATIC", "", 0, idNumbers);
    code_ = control(MSFTEDIT_CLASS, "", ES_MULTILINE | ES_AUTOVSCROLL | ES_AUTOHSCROLL | ES_NOHIDESEL | WS_VSCROLL | WS_HSCROLL | stop, idCode, WS_EX_CLIENTEDGE);
    control(L"STATIC", "", SS_LEFT | SS_NOPREFIX, idStatus);
    control(L"BUTTON", "Save", BS_PUSHBUTTON | stop, idSave);
    control(L"BUTTON", "Back", BS_PUSHBUTTON | stop, idBack);
    control(L"BUTTON", "How the engine does it", BS_PUSHBUTTON | stop, idEngine);
    control(L"BUTTON", "Open in text editor", BS_PUSHBUTTON | stop, idOutside);
    control(L"BUTTON", "Show the file", BS_PUSHBUTTON | stop, idFolder);

    SetWindowSubclass(code_, &CodeWindow::handleCode, 1, reinterpret_cast<DWORD_PTR>(this));
    SetWindowSubclass(item(idNumbers), &CodeWindow::handleNumbers, 1, reinterpret_cast<DWORD_PTR>(this));
    RevokeDragDrop(code_); // only text belongs in here, and no pictures
    SendMessageW(code_, EM_EXLIMITTEXT, 0, 64 * 1024 * 1024);
    IRichEditOle* rich = nullptr;
    if (SendMessageW(code_, EM_GETOLEINTERFACE, 0, reinterpret_cast<LPARAM>(&rich)) && rich) {
        rich->QueryInterface(__uuidof(ITextDocument), reinterpret_cast<void**>(&document_));
        rich->Release();
    }
    makeFont();
    engine_ = [] {
        std::vector<wchar_t> file(32768);
        GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size()));
        return engineNear(fs::path(file.data()).parent_path());
    }();
    useDark(dark);
    layOut();
}

void CodeWindow::makeFont() {
    const UINT dpi = GetDpiForWindow(window_);
    NONCLIENTMETRICSW metrics{};
    metrics.cbSize = sizeof(metrics);
    SystemParametersInfoForDpi(SPI_GETNONCLIENTMETRICS, sizeof(metrics), &metrics, 0, dpi);
    const HFONT old = std::exchange(font_, CreateFontIndirectW(&metrics.lfMessageFont));
    const HFONT oldCode = std::exchange(codeFont_, CreateFontW(-MulDiv(14, static_cast<int>(dpi), 96), 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                                              OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, FIXED_PITCH | FF_MODERN, L"Consolas"));
    for (HWND child = GetWindow(window_, GW_CHILD); child; child = GetWindow(child, GW_HWNDNEXT)) {
        SendMessageW(child, WM_SETFONT, reinterpret_cast<WPARAM>(child == code_ || child == item(idNumbers) ? codeFont_ : font_), TRUE);
    }
    for (const HFONT each : {old, oldCode}) {
        if (each) DeleteObject(each);
    }
}

// Every size here is in pixels on an ordinary screen, and grows on a sharper one.
void CodeWindow::layOut() {
    RECT area{};
    GetClientRect(window_, &area);
    const int dpi = static_cast<int>(GetDpiForWindow(window_));
    const auto put = [&](int id, int x, int y, int width, int height) {
        MoveWindow(item(id), MulDiv(x, dpi, 96), MulDiv(y, dpi, 96), MulDiv(std::max(width, 0), dpi, 96), MulDiv(std::max(height, 0), dpi, 96), TRUE);
    };
    const int width = MulDiv(area.right, 96, dpi), height = MulDiv(area.bottom, 96, dpi);
    constexpr int gap = 8, row = 26, list = 300, numbers = 46;
    const int left = gap + list + gap, right = width - gap, bottom = height - gap - row;
    put(idSearch, gap, gap, list, row);
    put(idList, gap, gap + row + 6, list, height - 2 * gap - row - 6);
    put(idFindNext, right - 74, gap, 74, row);
    put(idFind, right - 74 - 4 - 170, gap, 170, row);
    put(idWhere, left, gap, right - 74 - 4 - 170 - 8 - left, row);
    const int top = gap + row + 6, status = bottom - 6 - 52;
    put(idNumbers, left, top, numbers, status - 6 - top);
    put(idCode, left + numbers, top, right - left - numbers, status - 6 - top);
    put(idStatus, left, status, right - left, 52);
    int at = left;
    for (const auto& [id, size] : {std::pair{idSave, 80}, {idBack, 70}, {idEngine, 160}, {idOutside, 130}, {idFolder, 100}}) {
        put(id, at, bottom, size, row);
        at += size + 4;
    }
    InvalidateRect(window_, nullptr, TRUE);
}

void CodeWindow::bringUp() {
    if (IsIconic(window_)) ShowWindow(window_, SW_RESTORE);
    ShowWindow(window_, SW_SHOW);
    SetForegroundWindow(window_);
}

void CodeWindow::useDark(bool dark) {
    theme_.use(dark, window_);
    const CodeColors& colors = codeColors(dark);
    SendMessageW(code_, EM_SETBKGNDCOLOR, 0, static_cast<LPARAM>(colors.back));
    colorLines(0, lines() - 1);
}

// ---- The list ----

void CodeWindow::useGame(const fs::path& game) {
    game_ = game;
    file_.clear();
    title_.clear();
    before_.clear();
    readOnly_ = true;
    put("");
    say("");
    refresh();
    showWhere();
}

void CodeWindow::refresh() {
    items_ = codeOf(game_, engine_);
    fillList();
    if (!file_.empty()) lookAtDisk();
}

void CodeWindow::fillList() {
    // What was open in the list stays open, by its names.
    const HWND list = item(idList);
    const auto nameOf = [&](std::size_t i) {
        std::string name;
        for (int at = static_cast<int>(i); at >= 0; at = items_[static_cast<std::size_t>(at)].parent) name = items_[static_cast<std::size_t>(at)].name + "\n" + name;
        return name;
    };
    static const std::set<std::string> openAtFirst{"Scenes\n"};
    std::set<std::string> open;
    const bool first = !SendMessageW(list, TVM_GETCOUNT, 0, 0);
    const auto textOfNode = [&](HTREEITEM node) {
        wchar_t text[256]{};
        TVITEMW about{};
        about.mask = TVIF_TEXT;
        about.hItem = node;
        about.pszText = text;
        about.cchTextMax = 256;
        SendMessageW(list, TVM_GETITEMW, 0, reinterpret_cast<LPARAM>(&about));
        return narrow(text);
    };
    const auto walk = [&](const auto& self, HTREEITEM node, const std::string& above) -> void {
        for (; node; node = reinterpret_cast<HTREEITEM>(SendMessageW(list, TVM_GETNEXTITEM, TVGN_NEXT, reinterpret_cast<LPARAM>(node)))) {
            const std::string name = above + textOfNode(node) + "\n";
            if (SendMessageW(list, TVM_GETITEMSTATE, reinterpret_cast<WPARAM>(node), TVIS_EXPANDED) & TVIS_EXPANDED) open.insert(name);
            self(self, reinterpret_cast<HTREEITEM>(SendMessageW(list, TVM_GETNEXTITEM, TVGN_CHILD, reinterpret_cast<LPARAM>(node))), name);
        }
    };
    walk(walk, reinterpret_cast<HTREEITEM>(SendMessageW(list, TVM_GETNEXTITEM, TVGN_ROOT, 0)), "");

    // While searching, only what was looked for and what it is listed under.
    std::vector<wchar_t> typedText(256);
    GetWindowTextW(item(idSearch), typedText.data(), 256);
    const std::string wanted = lowercase(narrow(typedText.data()));
    std::vector<bool> shown(items_.size(), wanted.empty());
    for (std::size_t i = 0; i < items_.size(); ++i) {
        if (wanted.empty() || lowercase(items_[i].name).find(wanted) == std::string::npos) continue;
        for (int at = static_cast<int>(i); at >= 0; at = items_[static_cast<std::size_t>(at)].parent) shown[static_cast<std::size_t>(at)] = true;
    }

    filling_ = true;
    SendMessageW(list, WM_SETREDRAW, FALSE, 0);
    SendMessageW(list, TVM_DELETEITEM, 0, reinterpret_cast<LPARAM>(TVI_ROOT));
    nodes_.assign(items_.size(), nullptr);
    for (std::size_t i = 0; i < items_.size(); ++i) {
        if (!shown[i]) continue;
        std::wstring name = wide(items_[i].name);
        TVINSERTSTRUCTW line{};
        line.hParent = items_[i].parent < 0 ? TVI_ROOT : nodes_[static_cast<std::size_t>(items_[i].parent)];
        line.hInsertAfter = TVI_LAST;
        line.item.mask = TVIF_TEXT | TVIF_PARAM;
        line.item.pszText = name.data();
        line.item.lParam = static_cast<LPARAM>(i);
        nodes_[i] = reinterpret_cast<HTREEITEM>(SendMessageW(list, TVM_INSERTITEMW, 0, reinterpret_cast<LPARAM>(&line)));
    }
    for (std::size_t i = 0; i < items_.size(); ++i) {
        if (!nodes_[i]) continue;
        const std::string name = nameOf(i);
        if (!wanted.empty() || open.contains(name) || (first && openAtFirst.contains(name))) SendMessageW(list, TVM_EXPAND, TVE_EXPAND, reinterpret_cast<LPARAM>(nodes_[i]));
    }
    SendMessageW(list, WM_SETREDRAW, TRUE, 0);
    filling_ = false;
    markInList();
}

const CodeItem* CodeWindow::shownItem() const {
    if (file_.empty()) return nullptr;
    const auto at = itemAt(items_, file_, lit_ > 0 ? lit_ : 1);
    return at ? &items_[*at] : nullptr;
}

void CodeWindow::markInList() {
    if (file_.empty()) return;
    const auto at = itemAt(items_, file_, lit_ > 0 ? lit_ : 1);
    if (!at || !nodes_[*at]) return;
    filling_ = true;
    SendMessageW(item(idList), TVM_SELECTITEM, TVGN_CARET, reinterpret_cast<LPARAM>(nodes_[*at]));
    filling_ = false;
}

void CodeWindow::choose(std::size_t line) {
    if (line >= items_.size() || items_[line].kind == CodeKind::group) return;
    const CodeItem wanted = items_[line];
    if (file_ != wanted.file) {

        const Place now{file_, lit_ > 0 ? lit_ : 1};
        if (!load(wanted.file)) {
            markInList();
            return;
        }
        if (!now.file.empty()) before_.push_back(now);
        goTo(wanted.line, wanted.last, false, false);
    } else {
        goTo(wanted.line, wanted.last, true, false); // the list stays where it was clicked, also on a link
    }
}

// ---- The text ----

std::string CodeWindow::text() const {
    GETTEXTLENGTHEX length{GTL_NUMCHARS | GTL_PRECISE, 1200};
    const auto count = static_cast<std::size_t>(std::max<LRESULT>(SendMessageW(code_, EM_GETTEXTLENGTHEX, reinterpret_cast<WPARAM>(&length), 0), 0));
    std::wstring all(count + 1, L'\0');
    GETTEXTEX how{static_cast<DWORD>(all.size() * sizeof(wchar_t)), GT_DEFAULT, 1200, nullptr, nullptr};
    all.resize(static_cast<std::size_t>(SendMessageW(code_, EM_GETTEXTEX, reinterpret_cast<WPARAM>(&how), reinterpret_cast<LPARAM>(all.data()))));
    std::replace(all.begin(), all.end(), L'\r', L'\n');
    std::replace(all.begin(), all.end(), L'\v', L'\n'); // Shift+Enter
    return narrow(all);
}

int CodeWindow::lines() const { return static_cast<int>(SendMessageW(code_, EM_GETLINECOUNT, 0, 0)); }

int CodeWindow::caretLine() const {
    CHARRANGE range{};
    SendMessageW(code_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&range));
    return static_cast<int>(SendMessageW(code_, EM_EXLINEFROMCHAR, 0, range.cpMax)) + 1;
}

void CodeWindow::put(const std::string& text) {
    SendMessageW(code_, EM_SETEVENTMASK, 0, 0);
    SetWindowTextW(code_, L""); // forgets what can be undone
    SETTEXTEX how{ST_DEFAULT, 1200};
    const std::wstring shown = wide(text);
    SendMessageW(code_, EM_SETTEXTEX, reinterpret_cast<WPARAM>(&how), reinterpret_cast<LPARAM>(shown.c_str()));
    SendMessageW(code_, EM_SETREADONLY, readOnly_, 0);
    loaded_ = text;
    lit_ = litLast_ = 0;
    wrong_ = false;
    count_ = lines();
    colorLines(0, count_ - 1);
    SendMessageW(code_, EM_EMPTYUNDOBUFFER, 0, 0);
}

bool CodeWindow::load(const fs::path& file) {
    if (!mayLeave()) return false;
    const std::string bytes = bytesOf(file); // before anything changes, in case it cannot be read
    file_ = file;
    title_.clear();
    mark_ = bytes.starts_with("\xEF\xBB\xBF");
    windowsLines_ = bytes.find("\r\n") != std::string::npos;
    const std::string text = withPlainLines(mark_ ? bytes.substr(3) : bytes);
    const bool engine = !engine_.empty() && lowercase(toText(file.extension())) != ".txt";
    const bool readable = narrow(wide(text)) == text && text.find('\0') == std::string::npos;
    readOnly_ = engine || !readable;
    put(text);
    if (engine) say("This is the engine's own code, to look at here. To change it, open it in a code editor and build the engine again.");
    else if (!readable) say("This file has letters that cannot be kept here, so it can only be looked at. Save it as UTF-8 in a text editor to change it here.");
    else say("Change the text and press Save (Ctrl+S). Lines that start with # are notes.");
    return true;
}

// Colors the words of these lines, counted from 0. This cannot be undone by the person, and does not count as typing.
void CodeWindow::colorLines(int first, int last) {
    const CodeColors& colors = codeColors(theme_.dark());
    const bool cpp = lowercase(toText(file_.extension())) == ".cpp" || lowercase(toText(file_.extension())) == ".hpp";
    if (document_) document_->Undo(tomSuspend, nullptr);
    SendMessageW(code_, EM_SETEVENTMASK, 0, 0);
    SendMessageW(code_, WM_SETREDRAW, FALSE, 0);
    CHARRANGE before{};
    POINT scroll{};
    SendMessageW(code_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&before));
    SendMessageW(code_, EM_GETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
    const auto paint = [&](LONG from, LONG to, COLORREF color, COLORREF back) {
        CHARRANGE range{from, to};
        SendMessageW(code_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&range));
        CHARFORMAT2W format{};
        format.cbSize = sizeof(format);
        format.dwMask = CFM_COLOR | CFM_BACKCOLOR;
        format.crTextColor = color;
        format.crBackColor = back;
        SendMessageW(code_, EM_SETCHARFORMAT, SCF_SELECTION, reinterpret_cast<LPARAM>(&format));
    };
    first = std::max(first, 0);
    last = std::min(last, lines() - 1);
    if (first <= last) {
        const std::wstring all = wide(text());
        const auto startOf = [&](int line) { return static_cast<LONG>(SendMessageW(code_, EM_LINEINDEX, static_cast<WPARAM>(line), 0)); };
        const auto size = static_cast<LONG>(all.size());
        const LONG from = startOf(first), to = last + 1 < lines() ? startOf(last + 1) : size;
        paint(from, to, colors.text, colors.back);
        if (lit_ > 0 && lit_ - 1 <= last && litLast_ - 1 >= first) {
            const int a = std::max(first, lit_ - 1), b = std::min(last, litLast_ - 1);
            paint(startOf(a), b + 1 < lines() ? startOf(b + 1) : size, colors.text, colors.lit);
        }
        for (int line = first; line <= last; ++line) {
            const LONG start = startOf(line), end = line + 1 < lines() ? startOf(line + 1) : size;
            const bool lit = line + 1 >= lit_ && line + 1 <= litLast_;
            if (start >= end) continue;
            for (const auto& piece : colorsOf(all.substr(static_cast<std::size_t>(start), static_cast<std::size_t>(end - start)), cpp)) {
                paint(start + static_cast<LONG>(piece.from), start + static_cast<LONG>(piece.to),
                      piece.color == CodeColor::note ? colors.note : piece.color == CodeColor::heading ? colors.heading : colors.name, lit ? colors.lit : colors.back);
            }
        }
    }
    SendMessageW(code_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&before));
    SendMessageW(code_, EM_SETSCROLLPOS, 0, reinterpret_cast<LPARAM>(&scroll));
    SendMessageW(code_, WM_SETREDRAW, TRUE, 0);
    InvalidateRect(code_, nullptr, TRUE);
    SendMessageW(code_, EM_SETEVENTMASK, 0, ENM_CHANGE | ENM_SELCHANGE);
    if (document_) document_->Undo(tomResume, nullptr);
}

void CodeWindow::goTo(int line, int last, bool remember, bool mark) {
    if (remember && !file_.empty() && lit_ > 0 && lit_ != line) before_.push_back({file_, lit_});
    const int litBefore = lit_, litLastBefore = litLast_;
    lit_ = std::clamp(line, 1, lines());
    litLast_ = std::clamp(last, lit_, lines());
    if (litBefore > 0) colorLines(litBefore - 1, litLastBefore - 1);
    colorLines(lit_ - 1, litLast_ - 1);
    const auto at = static_cast<LONG>(SendMessageW(code_, EM_LINEINDEX, static_cast<WPARAM>(lit_ - 1), 0));
    CHARRANGE range{at, at};
    SendMessageW(code_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&range));
    SendMessageW(code_, EM_SCROLLCARET, 0, 0);
    // A few lines above it stay in sight, because notes about it are there.
    const auto top = static_cast<int>(SendMessageW(code_, EM_GETFIRSTVISIBLELINE, 0, 0));
    SendMessageW(code_, EM_LINESCROLL, 0, std::max(lit_ - 5, 0) - top);
    if (mark) markInList();
    showWhere();
}

void CodeWindow::goToHeading(const std::string& heading) {
    const std::string all = text(), wanted = lowercase("[" + heading + "]");
    int number = 1, found = 0, last = 1;
    for (std::size_t from = 0; from <= all.size(); ++number) {
        const std::size_t to = std::min(all.find('\n', from), all.size());
        std::string line = all.substr(from, to - from);
        line.erase(0, std::min(line.find_first_not_of(" \t"), line.size()));
        if (!found && !heading.empty() && lowercase(line).starts_with(wanted)) found = last = number;
        else if (found && line.starts_with("[")) break;
        else if (found && !line.empty() && !line.starts_with("#")) last = number;
        from = to + 1;
    }
    if (found) goTo(found, last);
    else goTo(1, 1);
}

void CodeWindow::show(const fs::path& file, const std::string& heading) {
    bringUp();
    if (file_ != file && !load(file)) return;
    if (heading.empty()) {
        const auto at = itemAt(items_, file, 1);
        goTo(1, at ? items_[*at].last : 1);
    } else {
        goToHeading(heading);
    }
}

void CodeWindow::showText(const std::string& title, const std::string& shown, const std::string& heading) {
    bringUp();
    if (!mayLeave()) return;
    file_.clear();
    title_ = title;
    readOnly_ = true;
    put(withPlainLines(shown));
    goToHeading(heading);
    say("This is what the model editor has now. Save the model there first, and then it can be changed here too.");
}

void CodeWindow::back() {
    if (before_.empty()) return;
    const Place place = before_.back();
    if (file_ != place.file && !load(place.file)) return;
    before_.pop_back();
    const auto at = itemAt(items_, place.file, place.line);
    const bool exact = at && items_[*at].line == place.line;
    goTo(place.line, exact ? items_[*at].last : place.line, false);
}

bool CodeWindow::mayLeave() {
    if (file_.empty() || !changed()) return true;
    bringUp();
    const std::wstring question = L"Save the changes to " + file_.filename().wstring() + L"?";
    const int answer = MessageBoxW(window_, question.c_str(), L"Code", MB_YESNOCANCEL | MB_ICONQUESTION);
    if (answer == IDYES) save();
    if (answer == IDNO) { // back to the file, so that it is not asked again
        put(loaded_);
        items_ = codeOf(game_, engine_);
        fillList();
    }
    return answer == IDNO || (answer == IDYES && !changed());
}

void CodeWindow::save() {
    if (file_.empty() || readOnly_) {
        say(title_.empty() ? "There is nothing to save here." : "Save the model in the model editor first.");
        return;
    }
    const std::string now = text();
    std::string onDisk;
    try {
        const std::string bytes = bytesOf(file_);
        onDisk = withPlainLines(bytes.starts_with("\xEF\xBB\xBF") ? bytes.substr(3) : bytes);
    } catch (const std::exception&) {
        onDisk = loaded_; // it is gone, and saving brings it back
    }
    if (onDisk != loaded_ && onDisk != now &&
        MessageBoxW(window_, (file_.filename().wstring() + L" was also changed somewhere else. Replace that with the text in this window?").c_str(), L"Code",
                    MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES) {
        return;
    }
    std::string bytes = mark_ ? "\xEF\xBB\xBF" : "";
    for (const char letter : now) {
        if (letter == '\n' && windowsLines_) bytes += '\r';
        bytes += letter;
    }
    {
        std::ofstream to(file_, std::ios::binary | std::ios::trunc);
        to << bytes;
        to.close();
        if (!to) throw std::runtime_error("Could not save " + toText(file_) + ". The text is still in this window.");
    }
    loaded_ = now;
    const int line = caretLine();
    items_ = codeOf(game_, engine_);
    fillList();
    if (onSaved) onSaved(file_);
    try {
        if (check) check();
        say("Saved. The whole game was checked, and there are no mistakes. A game that is running shows the change by itself.");
    } catch (const std::exception& error) {
        if (const auto wrongLine = lineOfProblem(error.what(), file_)) {
            wrong_ = true;
            goTo(*wrongLine, *wrongLine, false);
        }
        showWhere();
        say(std::string("Saved, but there is a mistake. ") + error.what(), true);
        return;
    }
    // The lines that stand out follow the thing that was changed.
    if (const auto at = itemAt(items_, file_, line)) {
        const int from = lit_, to = litLast_;
        lit_ = items_[*at].line;
        litLast_ = std::min(items_[*at].last, lines());
        if (from != lit_ || to != litLast_ || wrong_) colorLines(0, lines() - 1);
    }
    wrong_ = false;
    markInList();
    showWhere();
}

void CodeWindow::lookAtDisk() {
    if (file_.empty()) return;
    std::string onDisk;
    try {
        const std::string bytes = bytesOf(file_);
        onDisk = withPlainLines(bytes.starts_with("\xEF\xBB\xBF") ? bytes.substr(3) : bytes);
    } catch (const std::exception&) {
        return; // being written, or gone. Saving brings it back
    }
    if (onDisk == loaded_) return;
    if (changed()) {
        say("This file was also changed somewhere else. Saving asks which one to keep.", true);
        return;
    }
    const int line = std::max(lit_, 1);
    const CodeItem* const shown = shownItem();
    const CodeItem before = shown ? *shown : CodeItem{};
    put(onDisk);
    items_ = codeOf(game_, engine_);
    fillList();
    // The same thing as before, which may be on another line now.
    auto at = itemAt(items_, file_, line);
    for (std::size_t i = 0; i < items_.size(); ++i) {
        if (!items_[i].link && items_[i].kind == before.kind && items_[i].name == before.name && items_[i].file == file_) at = i;
    }
    goTo(at ? items_[*at].line : line, at ? items_[*at].last : line, false);
    say("This file was changed somewhere else, and this is the new text.");
}

// After every change made by the person.
void CodeWindow::typed() {
    const int now = lines(), caret = caretLine();
    if (const int more = now - count_; more != 0) {
        // Everything below moves along, so the list still goes to the right place.
        const int start = more > 0 ? caret - more : caret;
        const auto moved = [&](int line, bool end) { return line > start || (end && more > 0 && line == start) ? std::max(line + more, start) : line; };
        for (auto& each : items_) {
            if (each.file != file_) continue;
            each.last = moved(each.last, true);
            each.line = moved(each.line, false);
        }
        if (lit_ > 0) {
            litLast_ = std::min(moved(litLast_, true), now);
            lit_ = std::min(moved(lit_, false), now);
        }
        count_ = now;
        colorLines(0, now - 1);
    } else {
        colorLines(caret - 1, caret - 1);
    }
    showWhere();
}

void CodeWindow::showWhere() {
    std::string where = title_, kind;
    if (!file_.empty()) {
        std::error_code problem;
        const fs::path inside = fs::relative(file_, readOnly_ && !engine_.empty() && lowercase(toText(file_.extension())) != ".txt" ? engine_ : game_, problem);
        where = problem || inside.empty() ? toText(file_) : narrow(inside.generic_wstring());
        if (lit_ > 0) where += lit_ == litLast_ ? ", line " + std::to_string(lit_) : ", lines " + std::to_string(lit_) + " to " + std::to_string(litLast_);
        if (changed()) where += "  (not saved yet)";
    }
    if (where.empty()) where = "Choose something from the list.";
    std::vector<wchar_t> old(1024);
    GetWindowTextW(item(idWhere), old.data(), 1024);
    if (wide(where) != old.data()) SetWindowTextW(item(idWhere), wide(where).c_str());
    const std::wstring title = L"Code" + (game_.empty() ? std::wstring() : L" of " + game_.filename().wstring());
    SetWindowTextW(window_, title.c_str());
    const CodeItem* shown = shownItem();
    std::error_code problem;
    EnableWindow(item(idSave), !file_.empty() && !readOnly_);
    EnableWindow(item(idBack), !before_.empty());
    EnableWindow(item(idEngine), shown && !engine_.empty() && !engineFileFor(shown->kind).empty() && fs::exists(engine_ / engineFileFor(shown->kind), problem));
    EnableWindow(item(idOutside), !file_.empty());
    EnableWindow(item(idFolder), !file_.empty());
}

void CodeWindow::say(const std::string& text, bool wrong) {
    wrong_ = wrong;
    SetWindowTextW(item(idStatus), wide(text).c_str());
    InvalidateRect(item(idStatus), nullptr, TRUE);
}

// ---- What the buttons do ----

void CodeWindow::showEngineCode() {
    const CodeItem* shown = shownItem();
    if (!shown || engine_.empty()) return;
    const fs::path wanted = engine_ / engineFileFor(shown->kind);
    const Place now{file_, std::max(lit_, 1)};
    if (!load(wanted)) return;
    before_.push_back(now);
    goTo(1, 1, false);
}

void CodeWindow::findNext() {
    std::vector<wchar_t> wanted(256);
    GetWindowTextW(item(idFind), wanted.data(), 256);
    if (!wanted[0]) {
        SetFocus(item(idFind));
        return;
    }
    CHARRANGE now{};
    SendMessageW(code_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&now));
    FINDTEXTEXW find{};
    find.lpstrText = wanted.data();
    LRESULT at = -1;
    for (const LONG from : {now.cpMax, 0L}) { // and again from the top
        find.chrg = {from, -1};
        at = SendMessageW(code_, EM_FINDTEXTEXW, FR_DOWN, reinterpret_cast<LPARAM>(&find));
        if (at >= 0) break;
    }
    if (at < 0) {
        say("\"" + narrow(wanted.data()) + "\" is not in this file.");
        return;
    }
    SendMessageW(code_, EM_EXSETSEL, 0, reinterpret_cast<LPARAM>(&find.chrgText));
    SendMessageW(code_, EM_SCROLLCARET, 0, 0);
}

void CodeWindow::codeMenu(POINT at) {
    CHARRANGE range{};
    SendMessageW(code_, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&range));
    const bool some = range.cpMin != range.cpMax;
    const HMENU menu = CreatePopupMenu();
    const auto line = [&](int id, const wchar_t* text, bool on) { AppendMenuW(menu, MF_STRING | (on ? 0u : MF_GRAYED), static_cast<UINT_PTR>(id), text); };
    line(idUndo, L"&Undo\tCtrl+Z", SendMessageW(code_, EM_CANUNDO, 0, 0) != 0);
    line(idRedo, L"&Redo\tCtrl+Y", SendMessageW(code_, EM_CANREDO, 0, 0) != 0);
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    line(idCut, L"Cu&t\tCtrl+X", some && !readOnly_);
    line(idCopy, L"&Copy\tCtrl+C", some);
    line(idPaste, L"&Paste\tCtrl+V", !readOnly_ && IsClipboardFormatAvailable(CF_UNICODETEXT));
    AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
    line(idAll, L"Select &all\tCtrl+A", true);
    const int id = TrackPopupMenu(menu, TPM_RETURNCMD | TPM_RIGHTBUTTON, at.x, at.y, 0, window_, nullptr);
    DestroyMenu(menu);
    if (id) command(id, 0);
}

void CodeWindow::command(int id, int notice) {
    switch (id) {
    case idSearch:
        if (notice == EN_CHANGE) fillList();
        break;
    case idCode:
        if (notice == EN_CHANGE) typed();
        break;
    case idSave: save(); break;
    case idBack: back(); break;
    case idEngine: showEngineCode(); break;
    case idFindNext: findNext(); break;
    case idOutside:
        // Whatever the person chose in Windows for this kind of file, such as Notepad++.
        if (mayLeave() && reinterpret_cast<INT_PTR>(ShellExecuteW(window_, nullptr, file_.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) <= 32) {
            ShellExecuteW(window_, nullptr, L"notepad.exe", (L"\"" + file_.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL);
        }
        break;
    case idFolder: ShellExecuteW(window_, nullptr, L"explorer.exe", (L"/select,\"" + file_.wstring() + L"\"").c_str(), nullptr, SW_SHOWNORMAL); break;
    case idCut: SendMessageW(code_, WM_CUT, 0, 0); break;
    case idCopy: SendMessageW(code_, WM_COPY, 0, 0); break;
    case idPaste: // without the colors and sizes it may have
        if (!readOnly_) SendMessageW(code_, EM_PASTESPECIAL, CF_UNICODETEXT, 0);
        break;
    case idUndo: SendMessageW(code_, EM_UNDO, 0, 0); break;
    case idRedo: SendMessageW(code_, EM_REDO, 0, 0); break;
    case idAll: SendMessageW(code_, EM_SETSEL, 0, -1); break;
    default: break;
    }
}

bool CodeWindow::handles(MSG& message) {
    if (message.hwnd != window_ && !IsChild(window_, message.hwnd)) return false;
    const auto post = [&](int id) { PostMessageW(window_, WM_COMMAND, static_cast<WPARAM>(id), 0); };
    if (message.message == WM_KEYDOWN) {
        const bool control = GetKeyState(VK_CONTROL) < 0 && GetKeyState(VK_MENU) >= 0, shift = GetKeyState(VK_SHIFT) < 0;
        const bool inCode = message.hwnd == code_;
        const WPARAM key = message.wParam;
        if (control && key == 'S') return post(idSave), true;
        if (control && key == 'F') {
            SetFocus(item(idFind));
            SendMessageW(item(idFind), EM_SETSEL, 0, -1);
            return true;
        }
        if (key == VK_F3 || (key == VK_RETURN && message.hwnd == item(idFind))) return post(idFindNext), true;
        if (inCode && ((control && key == 'V') || (shift && key == VK_INSERT))) return post(idPaste), true;
        // The other letters with Ctrl would change how the text looks, such as putting it in the middle.
        if (inCode && control && ((key >= 'A' && key <= 'Z') || (key >= '0' && key <= '9') || (key >= VK_OEM_1 && key <= VK_OEM_102)) && !std::wcschr(L"ACXZY", static_cast<wchar_t>(key))) return true;
    }
    if (message.hwnd == code_ || !IsDialogMessageW(window_, &message)) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    return true;
}

// The numbers next to the lines, because a mistake is told by its line.
void CodeWindow::drawNumbers(HDC to, const RECT& area) const {
    const CodeColors& colors = codeColors(theme_.dark());
    FillRect(to, &area, theme_.dark() ? theme_.back() : GetSysColorBrush(COLOR_BTNFACE));
    if (file_.empty() && title_.empty()) return;
    const HGDIOBJ font = SelectObject(to, codeFont_);
    SetBkMode(to, TRANSPARENT);
    TEXTMETRICW size{};
    GetTextMetricsW(to, &size);
    for (int line = static_cast<int>(SendMessageW(code_, EM_GETFIRSTVISIBLELINE, 0, 0)), count = lines(); line < count; ++line) {
        const LRESULT start = SendMessageW(code_, EM_LINEINDEX, static_cast<WPARAM>(line), 0);
        POINTL at{};
        SendMessageW(code_, EM_POSFROMCHAR, reinterpret_cast<WPARAM>(&at), start);
        POINT place{0, at.y};
        MapWindowPoints(code_, item(idNumbers), &place, 1);
        if (place.y >= area.bottom) break;
        const bool lit = line + 1 >= lit_ && line + 1 <= litLast_;
        SetTextColor(to, lit ? wrong_ ? colors.wrong : colors.heading : colors.number);
        RECT box{0, place.y, area.right - size.tmAveCharWidth, place.y + size.tmHeight};
        DrawTextW(to, std::to_wstring(line + 1).c_str(), -1, &box, DT_RIGHT | DT_SINGLELINE | DT_NOPREFIX);
    }
    SelectObject(to, font);
}

LRESULT CALLBACK CodeWindow::handleNumbers(HWND window, UINT message, WPARAM first, LPARAM second, UINT_PTR, DWORD_PTR given) {
    if (message == WM_ERASEBKGND) return 1;
    if (message != WM_PAINT) return DefSubclassProc(window, message, first, second);
    PAINTSTRUCT paint{};
    const HDC screen = BeginPaint(window, &paint);
    RECT area{};
    GetClientRect(window, &area);
    // Drawn aside first, so it does not flicker.
    const HDC aside = CreateCompatibleDC(screen);
    const HBITMAP bitmap = CreateCompatibleBitmap(screen, std::max(area.right, 1L), std::max(area.bottom, 1L));
    const HGDIOBJ old = SelectObject(aside, bitmap);
    reinterpret_cast<const CodeWindow*>(given)->drawNumbers(aside, area);
    BitBlt(screen, 0, 0, area.right, area.bottom, aside, 0, 0, SRCCOPY);
    SelectObject(aside, old);
    DeleteObject(bitmap);
    DeleteDC(aside);
    EndPaint(window, &paint);
    return 0;
}

LRESULT CALLBACK CodeWindow::handleCode(HWND window, UINT message, WPARAM first, LPARAM second, UINT_PTR, DWORD_PTR given) {
    const LRESULT result = DefSubclassProc(window, message, first, second);
    // The text was drawn, perhaps because it scrolled. The numbers follow.
    if (message == WM_PAINT) InvalidateRect(reinterpret_cast<const CodeWindow*>(given)->item(idNumbers), nullptr, FALSE);
    return result;
}

LRESULT CodeWindow::receive(UINT message, WPARAM first, LPARAM second) {
    switch (message) {
    case WM_COMMAND: command(LOWORD(first), HIWORD(first)); return 0;
    case WM_NOTIFY: {
        const auto* news = reinterpret_cast<const NMHDR*>(second);
        if (news->idFrom == idList && news->code == TVN_SELCHANGEDW && !filling_) {
            const auto* change = reinterpret_cast<const NMTREEVIEWW*>(second);
            // Once the list is done with the click, because a question may come up.
            if (change->action != TVC_UNKNOWN) PostMessageW(window_, chosenInList, static_cast<WPARAM>(change->itemNew.lParam), 0);
        }
        return 0;
    }
    case chosenInList: choose(first); return 0;
    case WM_ERASEBKGND: {
        RECT area{};
        GetClientRect(window_, &area);
        FillRect(reinterpret_cast<HDC>(first), &area, theme_.back());
        return 1;
    }
    case WM_CTLCOLORSTATIC:
    case WM_CTLCOLORBTN:
    case WM_CTLCOLOREDIT: {
        const HDC to = reinterpret_cast<HDC>(first);
        const HBRUSH brush = theme_.paint(message, to);
        const LRESULT usual = brush ? reinterpret_cast<LRESULT>(brush) : DefWindowProcW(window_, message, first, second);
        if (reinterpret_cast<HWND>(second) == item(idStatus) && wrong_) SetTextColor(to, codeColors(theme_.dark()).wrong);
        return usual;
    }
    case WM_CONTEXTMENU:
        if (reinterpret_cast<HWND>(first) == code_) {
            POINT at{static_cast<short>(LOWORD(second)), static_cast<short>(HIWORD(second))};
            if (at.x == -1 && at.y == -1) {
                at = {8, 8};
                ClientToScreen(code_, &at);
            }
            codeMenu(at);
            return 0;
        }
        return DefWindowProcW(window_, message, first, second);
    case WM_ACTIVATE:
        if (LOWORD(first) != WA_INACTIVE) lookAtDisk();
        return DefWindowProcW(window_, message, first, second);
    case WM_CLOSE: // it is kept, so that it opens again in the same place
        if (mayLeave()) ShowWindow(window_, SW_HIDE);
        return 0;
    case WM_SIZE:
        if (code_ && first != SIZE_MINIMIZED) layOut();
        return 0;
    case WM_GETMINMAXINFO: {
        const int dpi = static_cast<int>(GetDpiForWindow(window_));
        reinterpret_cast<MINMAXINFO*>(second)->ptMinTrackSize = {MulDiv(920, dpi, 96), MulDiv(420, dpi, 96)};
        return 0;
    }
    case WM_DPICHANGED: {
        const auto* area = reinterpret_cast<const RECT*>(second);
        makeFont();
        colorLines(0, lines() - 1);
        SetWindowPos(window_, nullptr, area->left, area->top, area->right - area->left, area->bottom - area->top, SWP_NOZORDER | SWP_NOACTIVATE);
        return 0;
    }
    default: return DefWindowProcW(window_, message, first, second);
    }
}

LRESULT CALLBACK CodeWindow::handle(HWND window, UINT message, WPARAM first, LPARAM second) {
    if (message == WM_NCCREATE) {
        auto* made = static_cast<CodeWindow*>(reinterpret_cast<const CREATESTRUCTW*>(second)->lpCreateParams);
        made->window_ = window;
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(made));
    }
    auto* self = reinterpret_cast<CodeWindow*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!self) return DefWindowProcW(window, message, first, second);
    // Errors must not travel through Windows' own code, so they are shown here.
    try {
        return self->receive(message, first, second);
    } catch (const std::exception& error) {
        MessageBoxW(window, wide(error.what()).c_str(), L"Something went wrong", MB_OK | MB_ICONWARNING);
        return 0;
    }
}

} // namespace accursed
