// The program that plays a game made of text files.
//
//   accursed.exe                    asks for a game.txt
//   accursed.exe <game folder>      plays it (dropping the folder on the program works too)
//   accursed.exe --check <folder>   only looks for mistakes, for tests and tools
//
// A modder with their own C++ modules adds them in run(), next to the others.

#include <windows.h>

#include <commdlg.h>
#include <shellapi.h>

#include <algorithm>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "accursed/animation/animation.hpp"
#include "accursed/audio/audio.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/captions/captions.hpp"
#include "accursed/controls/player_settings.hpp"
#include "accursed/input/input.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/world_module.hpp"

using namespace accursed;

namespace {

// Next to the program, so it counts for every game. The editor uses the same file.
std::filesystem::path settingsFile() {
    std::vector<wchar_t> file(32768);
    GetModuleFileNameW(nullptr, file.data(), static_cast<DWORD>(file.size()));
    return std::filesystem::path(file.data()).parent_path() / "player-settings.txt";
}
void run(const std::filesystem::path& folder, bool onlyCheck) {
    const GameData game = loadGame(folder);
    PlayerSettings settings = loadPlayerSettings(settingsFile());

    Kernel kernel;
    kernel.add(makeWindowsPlatform(
        {.title = game.title, .width = game.width, .height = game.height, .visible = !onlyCheck}));
    kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
    kernel.add(makePhysics());
    kernel.add(makeRendering());
    kernel.add(makeRigging());
    kernel.add(makeAnimation());
    kernel.add(makeBlocks());
    kernel.add(makeAudio());
    kernel.add(makeInput());
    kernel.add(makeControlsMenu());
    kernel.add(makeCaptions(settings.captions));
    kernel.add(makeProject(folder));
    for (const auto& [contract, module] : game.modules) kernel.choose(contract, module);
    kernel.start();
    if (onlyCheck) return;

    auto& input = kernel.get<Input>();
    useSettings(settings, input, kernel.get<ControlsMenu>(), kernel.get<Platform>());
    bool quit = false;
    const auto quits = kernel.messages().subscribe<ActionChanged>(
        [&](const ActionChanged& change) { quit = quit || (change.down && change.action == "quit"); });
    const auto& platform = kernel.get<Platform>();
    const auto& captions = kernel.get<Captions>();
    double before = platform.secondsSinceStart();
    while (!quit && !platform.closeRequested()) {
        const double now = platform.secondsSinceStart();
        kernel.update(std::min(now - before, 0.1));
        before = now;
        if (const PlayerSettings chosen{captions.shown(), input.changes(), input.keyboards()}; chosen != settings) {
            settings = chosen;
            savePlayerSettings(settings, settingsFile());
        }
    }
}

std::wstring wide(const std::string& text) {
    const int length = MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, nullptr, 0);
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.c_str(), -1, result.data(), length);
    return result;
}

// Empty when the person cancels.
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

} // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    int count = 0;
    wchar_t** arguments = CommandLineToArgvW(GetCommandLineW(), &count);
    const std::vector<std::wstring> words(arguments, arguments + count);
    LocalFree(arguments);

    const bool onlyCheck = words.size() > 1 && words[1] == L"--check";
    const std::size_t at = onlyCheck ? 2 : 1;
    std::filesystem::path folder = words.size() > at ? std::filesystem::path(words[at]) : std::filesystem::path();
    if (folder.empty() && !onlyCheck) folder = askForGame();
    if (folder.empty()) return onlyCheck ? 2 : 0;
    if (folder.filename() == L"game.txt") folder = std::filesystem::absolute(folder).parent_path();

    for (;;) {
        try {
            run(folder, onlyCheck);
            return 0;
        } catch (const std::exception& error) {
            if (onlyCheck) {
                std::fprintf(stderr, "%s\n", error.what());
                return 1;
            }
            const std::wstring message = wide(error.what()) + L"\n\nFix it and press Retry, or press Cancel to quit.";
            if (MessageBoxW(nullptr, message.c_str(), L"This game has a problem", MB_RETRYCANCEL | MB_ICONWARNING) != IDRETRY) {
                return 1;
            }
        }
    }
}
