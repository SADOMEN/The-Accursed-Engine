// Made by AI
#include <windows.h>

#include <commdlg.h>
#include <shellapi.h>

#include "accursed/project/model.hpp"
#include "desktop.hpp"

namespace {

std::wstring wide(const std::string& text) {
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, result.data(), length);
    return result;
}

} // namespace

std::filesystem::path thisProgram() {
    std::vector<wchar_t> file(32768);
    GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size()));
    return file.data();
}

bool askYesNo(const std::string& title, const std::string& question) {
    return MessageBoxW(nullptr, wide(question).c_str(), wide(title).c_str(), MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) == IDYES;
}

bool askRetry(const std::string& title, const std::string& problem) {
    return MessageBoxW(nullptr, wide(problem + "\n\nFix it and press Retry, or press Cancel to quit.").c_str(), wide(title).c_str(), MB_RETRYCANCEL | MB_ICONWARNING) == IDRETRY;
}

bool startAnother(const std::vector<std::string>& words) {
    // As CommandLineToArgvW reads it: quotes around each, and a \ before quotes and before the \ in front of them.
    const auto quoted = [](const std::wstring& word) {
        std::wstring text = L"\"";
        std::size_t slashes = 0;
        for (const wchar_t c : word) {
            if (c == L'"') text.append(slashes + 1, L'\\');
            slashes = c == L'\\' ? slashes + 1 : 0;
            text += c;
        }
        return text.append(slashes, L'\\') + L"\"";
    };
    const std::wstring program = thisProgram().wstring();
    std::wstring line = quoted(program);
    for (const auto& word : words) {
        std::wstring one = wide(word);
        one.pop_back(); // wide() keeps the zero at the end
        line += L" " + quoted(one);
    }
    STARTUPINFOW how{};
    how.cb = sizeof(how);
    PROCESS_INFORMATION made{};
    if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &how, &made)) return false;
    CloseHandle(made.hThread);
    CloseHandle(made.hProcess);
    return true;
}

accursed::WindowPlace screenPlace() {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2); // for real pixels
    RECT area{};
    if (!SystemParametersInfoW(SPI_GETWORKAREA, 0, &area, 0)) return {0, 0, 1280, 720};
    return {area.left, area.top, area.right - area.left, area.bottom - area.top};
}

std::filesystem::path askForGame() {
    std::vector<wchar_t> file(32768);
    OPENFILENAMEW question{};
    question.lStructSize = sizeof(question);
    question.lpstrFilter = L"Game (game.txt)\0game.txt\0";
    question.lpstrFile = file.data();
    question.nMaxFile = static_cast<DWORD>(file.size());
    question.lpstrTitle = L"Choose a game.txt to play";
    question.Flags = OFN_FILEMUSTEXIST | OFN_HIDEREADONLY | OFN_NOCHANGEDIR;
    return GetOpenFileNameW(&question) ? std::filesystem::path(file.data()) : std::filesystem::path();
}

bool openEngine() {
    const std::filesystem::path engine = thisProgram().parent_path() / "accursed_engine.exe";
    std::error_code none;
    return std::filesystem::is_regular_file(engine, none) && reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, nullptr, engine.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
}

void showIcon(const accursed::Platform&) {} // it is in the program, and Windows shows it by itself

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int count = 0;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    std::vector<std::string> words;
    for (int i = 0; i < count; ++i) words.push_back(accursed::toText(std::filesystem::path(arguments[i])));
    LocalFree(arguments);
    return launch(words);
}
