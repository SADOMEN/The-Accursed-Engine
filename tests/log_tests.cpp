// Made by AI
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>
#include <thread>

#include "accursed/kernel/kernel.hpp"
#include "accursed/log/log.hpp"
#include "accursed/platform/platform.hpp"
#include "check.hpp"

#ifdef _WIN32
#include <windows.h>
#endif

using namespace accursed;

namespace {

std::string read(const std::filesystem::path& file) {
    std::ifstream in(file, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
bool has(const std::filesystem::path& file, const std::string& text) { return read(file).find(text) != std::string::npos; }
void rest(double seconds) { std::this_thread::sleep_for(std::chrono::duration<double>(seconds)); }

// Not made a part of what calls it, so that the log can name it.
#ifdef _MSC_VER
__declspec(noinline)
#else
__attribute__((noinline))
#endif
void theSlowFunction(double seconds) {
    rest(seconds);
    std::cout << "" << std::flush;
}

} // namespace

int main(int count, char** words) {
    const auto folder = std::filesystem::temp_directory_path() / ("accursed log tests " + std::to_string(detail::thisProcess()));
    if (count > 2 && std::string(words[1]) == "crash") {
        startLog({.folder = words[2], .name = "crashing"});
#ifdef _WIN32
        SetErrorMode(SEM_NOGPFAULTERRORBOX); // no window that asks
#endif
        volatile int* nothing = nullptr;
        *nothing = 1;
        return 0;
    }

    // Before it starts, nothing happens.
    logLine("test", "nobody hears this");
    logBeat();
    CHECK(logFile().empty());

    // What is told is there at once, and folders of the person are not.
    startLog({.folder = folder, .name = "A game: with / signs"});
    const auto first = logFile();
    CHECK(std::filesystem::exists(first));
    CHECK(first.filename().string().starts_with("log A game with  signs "));
    logLine("test", "two\nlines");
    CHECK(has(first, "two\n") && has(first, "lines"));
    if (const std::string home = detail::homeFolder(); !home.empty()) {
        logLine("test", "it is in " + home + "/games");
        CHECK(has(first, "it is in ~/games") && !has(first, home));
    }
    CHECK(lastBadLog().empty());
    endLog();
    CHECK(has(first, "Ended normally"));

    // A freeze tells where it is, and that it goes on again.
    startLog({.folder = folder, .name = "freezing"});
    const auto second = logFile();
    logBeat();
    theSlowFunction(7);
    CHECK(has(second, "FREEZE"));
#ifdef _WIN32
    CHECK(has(second, "theSlowFunction")); // Linux only gives places in the program
#endif
    for (int i = 0; i < 10; ++i) {
        logBeat();
        rest(0.1);
    }
    CHECK(has(second, "It goes on again"));

#ifdef _WIN32
    // Windows must not think that a window hangs because nobody types. That closed a game once.
    {
        Kernel kernel;
        kernel.add(makePlatform({.title = "log tests", .place = WindowPlace{-20000, 0, 300, 200}}));
        kernel.start();
        const auto window = static_cast<HWND>(kernel.get<Platform>().nativeWindow());
        bool hung = false;
        const auto began = std::chrono::steady_clock::now();
        while (std::chrono::steady_clock::now() - began < std::chrono::seconds(7)) {
            kernel.update(0.01);
            rest(0.01);
            hung = hung || IsHungAppWindow(window);
        }
        CHECK(!hung);

        // Full screen has no border, and afterwards everything is as it was.
        auto& platform = kernel.get<Platform>();
        const WindowSize before = platform.windowSize();
        platform.setFullScreen(true);
        kernel.update(0.01);
        MONITORINFO screen{};
        screen.cbSize = sizeof(screen);
        GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &screen);
        CHECK(platform.fullScreen());
        CHECK(platform.windowSize().width == screen.rcMonitor.right - screen.rcMonitor.left && platform.windowSize().height == screen.rcMonitor.bottom - screen.rcMonitor.top);
        platform.setFullScreen(false);
        kernel.update(0.01);
        CHECK(!platform.fullScreen() && platform.windowSize().width == before.width && platform.windowSize().height == before.height);
        kernel.stop();
    }
#endif
    endLog();

    // A crash tells where it was, and the next run knows of it.
    const std::string command = "\"" + std::filesystem::absolute(words[0]).string() + "\" crash \"" + folder.string() + "\"";
#ifdef _WIN32
    CHECK(std::system(("\"" + command + "\"").c_str()) != 0);
#else
    CHECK(std::system(command.c_str()) != 0);
#endif
    startLog({.folder = folder, .name = "crashing"});
    CHECK(!lastBadLog().empty() && has(lastBadLog(), "CRASH"));
#ifdef _WIN32
    CHECK(has(lastBadLog(), "log_tests.cpp:"));
#endif
    endLog();

    // Only so many are kept.
    for (int i = 0; i < 3; ++i) {
        startLog({.folder = folder, .name = "many" + std::string(static_cast<std::size_t>(i), 'y'), .keep = 2});
        endLog();
    }
    int files = 0;
    for ([[maybe_unused]] const auto& entry : std::filesystem::directory_iterator(folder)) ++files;
    CHECK(files == 2);
    std::filesystem::remove_all(folder);
    return failures == 0 ? 0 : 1;
}
