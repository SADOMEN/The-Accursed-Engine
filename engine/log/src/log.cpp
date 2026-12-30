// Made by AI
#include "accursed/log/log.hpp"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdlib>
#include <ctime>
#include <fstream>
#include <mutex>
#include <thread>

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double frozenAfter = 5;         // seconds without a frame
constexpr int stacksOfFreeze = 3;         // how often to look where it is stuck, with that time in between
constexpr std::size_t longestLine = 2000; // letters
constexpr std::size_t mostLines = 50000;  // so that something that goes wrong all the time does not fill the disk
constexpr const char* endedWell = "Ended normally";

using Clock = std::chrono::steady_clock;

struct State {
    std::mutex lock;
    std::ofstream file;
    std::filesystem::path path, lastBad;
    std::string home;
    std::size_t lines = 0;
    Clock::time_point began;

    std::atomic<long long> beat{0}; // milliseconds since began, or 0 before the first frame
    std::atomic<void*> window{nullptr};
    std::shared_ptr<detail::Watched> watched;
    std::thread watcher;
    std::condition_variable stops;
    bool stopping = false;
};
// Never destroyed, because a crash can come after everything else has ended.
State& state() {
    static State* const all = new State;
    return *all;
}

std::string timeText(const char* format) {
    const std::time_t now = std::time(nullptr);
    std::tm parts{};
#ifdef _WIN32
    localtime_s(&parts, &now);
#else
    localtime_r(&now, &parts);
#endif
    char text[64]{};
    std::strftime(text, sizeof(text), format, &parts);
    return text;
}

long long sinceBegan() { return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - state().began).count(); }

// The lock is held already.
void write(State& now, const std::string& kind, std::string text) {
    if (!now.file.is_open() || now.lines > mostLines) return;
    if (++now.lines > mostLines) text = "This is too much, so the rest is left out";
    if (text.size() > longestLine) text = text.substr(0, longestLine) + "...";
    if (!now.home.empty()) {
        for (std::size_t at = 0; (at = text.find(now.home, at)) != std::string::npos; ++at) text.replace(at, now.home.size(), "~");
    }
    std::string safe;
    for (const char c : text) safe += c == '\n' ? std::string("\n                        ") : c == '\r' ? std::string() : std::string(1, c);
    now.file << timeText("%H:%M:%S") << "  " << kind << std::string(kind.size() < 12 ? 12 - kind.size() : 0, ' ') << "  " << safe << std::endl; // at once, because the program can end any time
}

void watch() {
    State& now = state();
    std::unique_lock lock(now.lock);
    int told = 0;
    bool hungBefore = false;
    while (!now.stops.wait_for(lock, std::chrono::milliseconds(250), [&] { return now.stopping; })) {
        const long long beat = now.beat;
        const double late = beat == 0 ? 0 : static_cast<double>(sinceBegan() - beat) / 1000;
        if (late < frozenAfter) {
            if (told > 0) write(now, "freeze", "It goes on again");
            told = 0;
            // For whoever plays, this is a freeze as well.
            const bool hung = late < 1 && detail::seemsHung(now.window);
            if (hung && !hungBefore) write(now, "FREEZE", "Windows says that the window does not answer, but the frames go on. So it is about how messages are read");
            hungBefore = hung;
            continue;
        }
        if (told >= stacksOfFreeze || late < frozenAfter * (told + 1)) continue;
        const auto thread = now.watched;
        void* window = now.window;
        lock.unlock(); // because looking can take a while
        std::vector<std::string> all;
        const bool frozen = thread && detail::looksFrozen(window);
        if (frozen) all = detail::whereIs(*thread);
        lock.lock();
        if (!frozen) continue;
        ++told;
        write(now, "FREEZE", "Nothing has happened for " + std::to_string(static_cast<int>(late)) + " seconds. It is stuck here, the innermost first:");
        for (const auto& line : all) write(now, "", line);
    }
}

// Deletes the oldest, and finds out how the last one ended.
void lookAtOthers(State& now, const LogSettings& settings) {
    std::vector<std::pair<std::filesystem::file_time_type, std::filesystem::path>> all;
    std::error_code problem;
    for (const auto& entry : std::filesystem::directory_iterator(settings.folder, problem)) {
        const std::string file = entry.path().filename().string();
        if (entry.path().extension() == ".txt" && file.starts_with("log ")) all.emplace_back(entry.last_write_time(problem), entry.path());
    }
    std::sort(all.begin(), all.end(), std::greater<>());
    for (std::size_t i = static_cast<std::size_t>(std::max(settings.keep - 1, 0)); i < all.size(); ++i) std::filesystem::remove(all[i].second, problem);
    for (std::size_t i = 0; i < all.size() && i < static_cast<std::size_t>(std::max(settings.keep - 1, 0)); ++i) {
        // log <name> <day> <time> <process>.txt
        const std::string stem = all[i].second.stem().string();
        if (!stem.starts_with("log " + settings.name + " ")) continue;
        const long process = std::strtol(stem.substr(stem.rfind(' ') + 1).c_str(), nullptr, 10);
        if (process != 0 && detail::isRunning(process)) continue;
        std::ifstream in(all[i].second, std::ios::binary);
        std::string last;
        for (std::string line; std::getline(in, line);) last = line.empty() ? last : line;
        if (last.find(endedWell) == std::string::npos) now.lastBad = all[i].second;
        return;
    }
}

} // namespace

void startLog(const LogSettings& given) {
    State& now = state();
    endLog();
    LogSettings settings = given;
    std::string safe;
    for (const char c : settings.name) {
        if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == ' ' || c == '-' || c == '_') safe += c;
    }
    settings.name = safe.empty() ? "game" : safe.substr(0, 60);
    const std::scoped_lock lock(now.lock);
    try {
        std::filesystem::create_directories(settings.folder);
        now.lastBad.clear();
        lookAtOthers(now, settings);
        now.path = settings.folder / ("log " + settings.name + " " + timeText("%Y-%m-%d %H-%M-%S") + " " + std::to_string(detail::thisProcess()) + ".txt");
        now.file.open(now.path, std::ios::binary | std::ios::trunc);
        if (!now.file) return;
        now.home = detail::homeFolder();
        now.lines = 0;
        now.began = Clock::now();
        now.beat = 0;
        now.stopping = false;
        now.watched.reset();
        write(now, "start", settings.name + ", " + timeText("%Y-%m-%d"));
        for (const auto& line : detail::aboutComputer()) write(now, "computer", line);
        if (!now.lastBad.empty()) write(now, "last time", "It did not end well. See " + now.lastBad.filename().string());
        detail::watchCrashes();
        now.watcher = std::thread(watch);
    } catch (const std::exception&) {
        now.file.close();
    }
}

void endLog() {
    State& now = state();
    std::thread watcher;
    {
        const std::scoped_lock lock(now.lock);
        write(now, "end", endedWell);
        now.stopping = true;
        now.window = nullptr;
        watcher = std::move(now.watcher);
    }
    now.stops.notify_all();
    if (watcher.joinable()) watcher.join();
    const std::scoped_lock lock(now.lock);
    if (now.file.is_open()) now.file.close();
}

void logLine(const std::string& kind, const std::string& text) {
    State& now = state();
    const std::scoped_lock lock(now.lock);
    write(now, kind, text);
}

std::filesystem::path logFile() {
    State& now = state();
    const std::scoped_lock lock(now.lock);
    return now.file.is_open() ? now.path : std::filesystem::path();
}
std::filesystem::path lastBadLog() {
    State& now = state();
    const std::scoped_lock lock(now.lock);
    return now.lastBad;
}

void logBeat() {
    State& now = state();
    if (now.beat == 0) {
        const std::scoped_lock lock(now.lock);
        if (!now.file.is_open()) return;
        now.watched = detail::watchThisThread();
    }
    now.beat = std::max(sinceBegan(), 1LL);
}
void setLogWindow(void* window) { state().window = window; }

} // namespace accursed
