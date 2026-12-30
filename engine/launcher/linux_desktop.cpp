// Made by AI
// Questions are asked with zenity or kdialog, one of which comes with most desktops. Without them,
// they are written to the terminal.

#include <X11/Xatom.h>
#include <X11/Xlib.h>
#include <spawn.h>
#include <sys/wait.h>
#include <unistd.h>

#include <cstdio>
#include <optional>

#include "accursed/platform/linux_window.hpp"
#include "accursed/rendering/image_file.hpp"
#include "desktop.hpp"

extern char** environ;

namespace {

struct Answer {
    bool yes = false;
    std::string text;
};

// Runs a program and waits for it. Nothing when the computer does not have it.
std::optional<Answer> run(std::vector<std::string> words) {
    int ends[2]{};
    if (pipe(ends) != 0) return std::nullopt;
    posix_spawn_file_actions_t how;
    posix_spawn_file_actions_init(&how);
    posix_spawn_file_actions_adddup2(&how, ends[1], 1);
    posix_spawn_file_actions_addclose(&how, ends[0]);
    posix_spawn_file_actions_addclose(&how, ends[1]);
    std::vector<char*> all;
    for (auto& word : words) all.push_back(word.data());
    all.push_back(nullptr);
    pid_t id = 0;
    const bool started = posix_spawnp(&id, all[0], &how, nullptr, all.data(), environ) == 0;
    posix_spawn_file_actions_destroy(&how);
    close(ends[1]);
    Answer answer;
    char piece[512];
    for (ssize_t count = 0; started && (count = read(ends[0], piece, sizeof(piece))) > 0;) answer.text.append(piece, static_cast<std::size_t>(count));
    close(ends[0]);
    int result = 0;
    if (!started || waitpid(id, &result, 0) != id || !WIFEXITED(result) || WEXITSTATUS(result) == 127) return std::nullopt;
    answer.yes = WEXITSTATUS(result) == 0;
    while (!answer.text.empty() && answer.text.back() == '\n') answer.text.pop_back();
    return answer;
}

bool ask(const std::string& title, const std::string& text, const std::string& yes, const std::string& no) {
    std::fprintf(stderr, "%s\n%s\n", title.c_str(), text.c_str());
    if (const auto answer = run({"zenity", "--question", "--no-markup", "--default-cancel", "--title=" + title, "--text=" + text, "--ok-label=" + yes, "--cancel-label=" + no})) return answer->yes;
    if (const auto answer = run({"kdialog", "--title", title, "--warningyesno", text, "--yes-label", yes, "--no-label", no})) return answer->yes;
    return false;
}

} // namespace

std::filesystem::path thisProgram() { return std::filesystem::read_symlink("/proc/self/exe"); }

bool askYesNo(const std::string& title, const std::string& question) { return ask(title, question, "Yes", "No"); }
bool askRetry(const std::string& title, const std::string& problem) { return ask(title, problem + "\n\nFix it and press Retry, or press Cancel to quit.", "Retry", "Cancel"); }

bool startAnother(const std::vector<std::string>& words) {
    std::vector<std::string> own{thisProgram().string()};
    own.insert(own.end(), words.begin(), words.end());
    std::vector<char*> all;
    for (auto& word : own) all.push_back(word.data());
    all.push_back(nullptr);
    pid_t id = 0;
    return posix_spawn(&id, all[0], nullptr, nullptr, all.data(), environ) == 0;
}

accursed::WindowPlace screenPlace() {
    accursed::WindowPlace place{0, 0, 1280, 720};
    if (Display* display = XOpenDisplay(nullptr)) {
        place.width = DisplayWidth(display, DefaultScreen(display));
        place.height = DisplayHeight(display, DefaultScreen(display));
        XCloseDisplay(display);
    }
    return place;
}

std::filesystem::path askForGame() {
    if (const auto answer = run({"zenity", "--file-selection", "--title=Choose a game.txt to play", "--file-filter=game.txt"})) return answer->yes ? answer->text : "";
    if (const auto answer = run({"kdialog", "--title", "Choose a game.txt to play", "--getopenfilename", ".", "game.txt"})) return answer->yes ? answer->text : "";
    std::fprintf(stderr, "Start this program with the folder of a game behind its name.\n");
    return {};
}

bool openEngine() { return false; } // it only runs on Windows

void showIcon(const accursed::Platform& platform) {
    const std::filesystem::path file = thisProgram().parent_path() / "icon.png";
    std::error_code none;
    if (!std::filesystem::is_regular_file(file, none)) return;
    try {
        const accursed::Image image = accursed::readImage(file);
        std::vector<unsigned long> all{static_cast<unsigned long>(image.width), static_cast<unsigned long>(image.height)};
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
            const auto* p = &image.pixels[i];
            all.push_back(static_cast<unsigned long>(p[3]) << 24 | static_cast<unsigned long>(p[0]) << 16 | static_cast<unsigned long>(p[1]) << 8 | p[2]);
        }
        const auto& window = *static_cast<const accursed::LinuxWindow*>(platform.nativeWindow());
        XChangeProperty(window.display.get(), window.window, XInternAtom(window.display.get(), "_NET_WM_ICON", False), XA_CARDINAL, 32, PropModeReplace, reinterpret_cast<const unsigned char*>(all.data()), static_cast<int>(all.size()));
    } catch (const std::exception&) {
        // A game can do without an icon.
    }
}

int main(int count, char** arguments) { return launch({arguments, arguments + count}); }
