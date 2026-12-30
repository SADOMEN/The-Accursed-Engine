// Made by AI
#include <windows.h>

#include <dbghelp.h>

#include <cstdio>
#include <exception>
#include <mutex>

#include "accursed/log/log.hpp"

namespace accursed::detail {

struct Watched {
    HANDLE thread = nullptr;
    Watched() = default;
    Watched(const Watched&) = delete;
    Watched& operator=(const Watched&) = delete;
    ~Watched() {
        if (thread) CloseHandle(thread);
    }
};

namespace {

constexpr int deepest = 48; // functions in each other
constexpr DWORD ownError = 0xE06D7363; // an exception of C++ that nobody caught

// dbghelp can only do one thing at a time.
std::mutex& helping() {
    static std::mutex* const lock = new std::mutex;
    return *lock;
}

std::string nameOf(DWORD64 address) {
    const HANDLE process = GetCurrentProcess();
    std::string text;
    HMODULE module = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, reinterpret_cast<LPCWSTR>(address), &module)) {
        char file[MAX_PATH]{};
        GetModuleFileNameA(module, file, MAX_PATH);
        const std::string path = file;
        char offset[32]{};
        std::snprintf(offset, sizeof(offset), "+%llX", static_cast<unsigned long long>(address - reinterpret_cast<DWORD64>(module)));
        text = path.substr(path.find_last_of('\\') + 1) + offset;
    }
    alignas(SYMBOL_INFO) char room[sizeof(SYMBOL_INFO) + 512]{};
    auto* symbol = reinterpret_cast<SYMBOL_INFO*>(room);
    symbol->SizeOfStruct = sizeof(SYMBOL_INFO);
    symbol->MaxNameLen = 511;
    DWORD64 inside = 0;
    if (SymFromAddr(process, address, &inside, symbol)) text += "  " + std::string(symbol->Name).substr(0, 200);
    IMAGEHLP_LINE64 line{};
    line.SizeOfStruct = sizeof(line);
    DWORD column = 0;
    if (SymGetLineFromAddr64(process, address, &column, &line)) {
        const std::string path = line.FileName;
        text += "  " + path.substr(path.find_last_of("\\/") + 1) + ":" + std::to_string(line.LineNumber);
    }
    return text;
}

std::vector<std::string> walk(HANDLE thread, CONTEXT at) {
    const HANDLE process = GetCurrentProcess();
    static const bool ready = [&] {
        SymSetOptions(SYMOPT_UNDNAME | SYMOPT_LOAD_LINES | SYMOPT_DEFERRED_LOADS | SYMOPT_FAIL_CRITICAL_ERRORS);
        return SymInitialize(process, nullptr, TRUE) != FALSE;
    }();
    if (!ready) return {"(Windows cannot tell)"};
    STACKFRAME64 frame{};
    frame.AddrPC = {at.Rip, 0, AddrModeFlat};
    frame.AddrFrame = {at.Rbp, 0, AddrModeFlat};
    frame.AddrStack = {at.Rsp, 0, AddrModeFlat};
    std::vector<DWORD64> all;
    while (static_cast<int>(all.size()) < deepest && StackWalk64(IMAGE_FILE_MACHINE_AMD64, process, thread, &frame, &at, nullptr, SymFunctionTableAccess64, SymGetModuleBase64, nullptr) && frame.AddrPC.Offset != 0) all.push_back(frame.AddrPC.Offset);
    std::vector<std::string> lines;
    // All but the first are where a function goes on, so the call is just before.
    for (std::size_t i = 0; i < all.size(); ++i) lines.push_back(nameOf(all[i] - (i == 0 ? 0 : 1)));
    return lines;
}

LONG WINAPI crashed(EXCEPTION_POINTERS* about) {
    static bool once = false;
    if (std::exchange(once, true)) return EXCEPTION_CONTINUE_SEARCH;
    char code[64]{};
    std::snprintf(code, sizeof(code), "The program crashed with code %08lX", about->ExceptionRecord->ExceptionCode);
    std::string text = code;
    if (about->ExceptionRecord->ExceptionCode == ownError) text += ", an exception that nobody caught";
    else if (about->ExceptionRecord->ExceptionCode == EXCEPTION_ACCESS_VIOLATION) text += ", because it used memory that is not its own";
    else if (about->ExceptionRecord->ExceptionCode == EXCEPTION_STACK_OVERFLOW) text += ", because functions called each other without end";
    logLine("CRASH", text + ". It was here, the innermost first:");
    const std::unique_lock lock(helping(), std::try_to_lock);
    if (lock) {
        for (const auto& line : walk(GetCurrentThread(), *about->ContextRecord)) logLine("", line);
    }
    return EXCEPTION_CONTINUE_SEARCH; // Windows does what it always does
}

} // namespace

void watchCrashes() { SetUnhandledExceptionFilter(crashed); }

std::shared_ptr<Watched> watchThisThread() {
    auto made = std::make_shared<Watched>();
    if (!DuplicateHandle(GetCurrentProcess(), GetCurrentThread(), GetCurrentProcess(), &made->thread, 0, FALSE, DUPLICATE_SAME_ACCESS)) return nullptr;
    return made;
}

std::vector<std::string> whereIs(Watched& thread) {
    const std::scoped_lock lock(helping());
    CONTEXT at{};
    at.ContextFlags = CONTEXT_FULL;
    // Only stopped for a moment, and nothing here asks for memory then: the thread might hold the lock for that.
    if (SuspendThread(thread.thread) == static_cast<DWORD>(-1)) return {};
    const bool known = GetThreadContext(thread.thread, &at) != FALSE;
    ResumeThread(thread.thread);
    return known ? walk(thread.thread, at) : std::vector<std::string>{};
}

bool looksFrozen(void* window) { return !IsDebuggerPresent() && (!window || IsHungAppWindow(static_cast<HWND>(window))); }

bool seemsHung(void* window) { return window && IsHungAppWindow(static_cast<HWND>(window)); }

bool isRunning(long process) {
    const HANDLE found = OpenProcess(SYNCHRONIZE, FALSE, static_cast<DWORD>(process));
    if (!found) return false;
    const bool runs = WaitForSingleObject(found, 0) == WAIT_TIMEOUT;
    CloseHandle(found);
    return runs;
}
long thisProcess() { return static_cast<long>(GetCurrentProcessId()); }

std::vector<std::string> aboutComputer() {
    const auto value = [](const wchar_t* folder, const wchar_t* name) {
        wchar_t text[256]{};
        DWORD size = sizeof(text);
        std::string plain;
        if (RegGetValueW(HKEY_LOCAL_MACHINE, folder, name, RRF_RT_REG_SZ, nullptr, text, &size) == ERROR_SUCCESS) {
            for (const wchar_t* c = text; *c; ++c) plain += *c < 128 ? static_cast<char>(*c) : '?';
        }
        return plain;
    };
    const wchar_t* windows = L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";
    MEMORYSTATUSEX memory{};
    memory.dwLength = sizeof(memory);
    GlobalMemoryStatusEx(&memory);
    SYSTEM_INFO system{};
    GetSystemInfo(&system);
    std::vector<std::string> all{
        value(windows, L"ProductName") + ", build " + value(windows, L"CurrentBuildNumber"),
        value(L"HARDWARE\\DESCRIPTION\\System\\CentralProcessor\\0", L"ProcessorNameString") + ", " + std::to_string(system.dwNumberOfProcessors) + " threads",
        std::to_string(memory.ullTotalPhys >> 20) + " MB of memory, " + std::to_string(memory.ullAvailPhys >> 20) + " MB free"};
    DISPLAY_DEVICEA screen{};
    screen.cb = sizeof(screen);
    for (DWORD i = 0; EnumDisplayDevicesA(nullptr, i, &screen, 0); ++i) {
        if (screen.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) all.push_back(std::string("Pictures by ") + screen.DeviceString);
    }
    return all;
}

std::string homeFolder() {
    char text[MAX_PATH]{};
    const DWORD size = GetEnvironmentVariableA("USERPROFILE", text, MAX_PATH);
    return size > 3 && size < MAX_PATH ? text : "";
}

} // namespace accursed::detail
