// Made by AI
#pragma once

// A text file that tells what happened, for finding out what went wrong. Each run of a program has one of its own.
// It also notices crashes, and freezes, and writes down where in the code the program was.

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"

namespace accursed {

struct LogSettings {
    std::filesystem::path folder; // made when it is not there
    std::string name;             // of the game or program, for the name of the file
    int keep = 30;                // files in that folder. Older ones are deleted
};

// All of these can be called from any thread, and do nothing before startLog().
// A log that cannot be written never stops the program.
void startLog(const LogSettings& settings);
// Says that everything went well. Without it, the next run knows that something went wrong.
void endLog();
// kind is a short word, such as "scene" or "problem". Folders of the person are written as ~.
void logLine(const std::string& kind, const std::string& text);
[[nodiscard]] std::filesystem::path logFile();
// The log of the run before this one, when that did not end well. Otherwise empty.
[[nodiscard]] std::filesystem::path lastBadLog();

// Call this in every frame, from one thread. When it stays away for some seconds, the log gets where that thread is stuck.
void logBeat();
// A window that Windows can be asked about, because one that is dragged around stops the frames too. An HWND, or null.
void setLogWindow(void* window);

namespace detail {
// One part for each operating system: windows_watch.cpp and linux_watch.cpp.
struct Watched; // a thread
void watchCrashes();
[[nodiscard]] std::shared_ptr<Watched> watchThisThread();
[[nodiscard]] std::vector<std::string> whereIs(Watched& thread); // the functions it is in, the innermost first
[[nodiscard]] bool looksFrozen(void* window);                    // true when it cannot be told
[[nodiscard]] bool seemsHung(void* window);                      // what the system says, also when that is wrong
[[nodiscard]] bool isRunning(long process);
[[nodiscard]] long thisProcess();
[[nodiscard]] std::vector<std::string> aboutComputer();
[[nodiscard]] std::string homeFolder();
} // namespace detail

// Writes down what a game does: scenes, saves, menus, problems, the network and slow moments. Adds the command "log".
[[nodiscard]] std::unique_ptr<Module> makeLog();

} // namespace accursed
