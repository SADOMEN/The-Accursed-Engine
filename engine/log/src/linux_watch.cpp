// Made by AI
#include <execinfo.h>
#include <pthread.h>
#include <signal.h>
#include <sys/utsname.h>
#include <unistd.h>

#include <atomic>
#include <chrono>
#include <cstdlib>
#include <fstream>
#include <thread>

#include "accursed/log/log.hpp"

namespace accursed::detail {

struct Watched {
    pthread_t thread{};
};

namespace {

constexpr int deepest = 48; // functions in each other
constexpr int asks = SIGUSR2;

void* found[deepest];
std::atomic<int> count{-1};

std::vector<std::string> namesOf(void** all, int size) {
    std::vector<std::string> lines;
    char** names = backtrace_symbols(all, size);
    for (int i = 0; names && i < size; ++i) lines.emplace_back(names[i]);
    std::free(names);
    return lines;
}

void asked(int) { count = backtrace(found, deepest); }

void crashed(int number) {
    signal(number, SIG_DFL); // so that it ends as it always does, also when this goes wrong
    void* all[deepest];
    const int size = backtrace(all, deepest);
    logLine("CRASH", "The program crashed with signal " + std::to_string(number) + ". It was here, the innermost first:");
    for (const auto& line : namesOf(all, size)) logLine("", line);
    raise(number);
}

} // namespace

void watchCrashes() {
    void* first[1];
    (void)backtrace(first, 1); // loads what it needs now, and not in a crash
    for (const int number : {SIGSEGV, SIGABRT, SIGFPE, SIGILL, SIGBUS}) signal(number, crashed);
    struct sigaction how {};
    how.sa_handler = asked;
    how.sa_flags = SA_RESTART;
    sigaction(asks, &how, nullptr);
}

std::shared_ptr<Watched> watchThisThread() {
    auto made = std::make_shared<Watched>();
    made->thread = pthread_self();
    return made;
}

std::vector<std::string> whereIs(Watched& thread) {
    count = -1;
    if (pthread_kill(thread.thread, asks) != 0) return {};
    for (int i = 0; i < 100 && count < 0; ++i) std::this_thread::sleep_for(std::chrono::milliseconds(10));
    return count < 0 ? std::vector<std::string>{} : namesOf(found, count);
}

bool looksFrozen(void*) { return true; }
bool seemsHung(void*) { return false; }
bool isRunning(long process) { return kill(static_cast<pid_t>(process), 0) == 0; }
long thisProcess() { return static_cast<long>(getpid()); }

std::vector<std::string> aboutComputer() {
    std::vector<std::string> all;
    utsname system{};
    if (uname(&system) == 0) all.push_back(std::string(system.sysname) + " " + system.release);
    std::ifstream processor("/proc/cpuinfo");
    for (std::string line; std::getline(processor, line);) {
        if (!line.starts_with("model name")) continue;
        all.push_back(line.substr(line.find(':') + 2) + ", " + std::to_string(std::thread::hardware_concurrency()) + " threads");
        break;
    }
    all.push_back(std::to_string(static_cast<long long>(sysconf(_SC_PHYS_PAGES)) * sysconf(_SC_PAGE_SIZE) / 1048576) + " MB of memory");
    return all;
}

std::string homeFolder() {
    const char* home = std::getenv("HOME");
    return home && std::string(home).size() > 1 ? home : "";
}

} // namespace accursed::detail
