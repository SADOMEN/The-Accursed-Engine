// Made by AI
// The program that plays a game made of text files.
//
//   accursed.exe                    opens the engine when that is next to it, and otherwise asks for a game.txt
//   accursed.exe <game folder>      plays it (dropping the folder on the program works too)
//   accursed.exe --check <folder>   only looks for mistakes, for tests and tools
//   accursed.exe --pack <folder> <new folder> [program]   makes a folder to give to players. The program can
//                                   be another one than this, such as the one for Linux
//
//   accursed.exe --picture <folder> <new .png> [seconds] [commands]   plays unseen, and then takes a picture
//
// After the game folder there can be --no-mods, --host, or --join <address>.
// A game in a folder named game next to the program is played at once.
//
// To add C++ modules of your own, put them in chooseMods(), or make a mod with a DLL. See native.hpp.

#include <algorithm>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <vector>

#include "accursed/captions/captions.hpp"
#include "accursed/console/console.hpp"
#include "accursed/controls/player_settings.hpp"
#include "accursed/game/engine_modules.hpp"
#include "accursed/game/packing.hpp"
#include "accursed/input/input.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/modding/modding.hpp"
#include "accursed/modding/native.hpp"
#include "accursed/network/network.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/image_file.hpp"
#include "accursed/rendering/rendering.hpp"
#include "desktop.hpp"

using namespace accursed;

namespace {

// Next to the program, so they count for every game. The editor uses the same settings.
std::filesystem::path settingsFile() { return thisProgram().parent_path() / "player-settings.txt"; }
// It is not in the folder of a game, because then a game could say yes for you.
std::filesystem::path allowedFile() { return thisProgram().parent_path() / "allowed-modules.txt"; }

// Whether the player trusts exactly this file. Asks once for each.
bool allowed(const ModData& mod, const std::string& print) {
    std::ifstream known(allowedFile());
    for (std::string line; std::getline(known, line);) {
        if (line.starts_with(print)) return true;
    }
    known.close();
    const std::string question = "The mod '" + mod.title + "' wants to run a program of its own: " + mod.module +
                                 "\n\nA program like that can do anything on this computer that you can do. Only allow it when you know and trust who made it.\n\nAllow it? The game also starts without it.";
    if (!askYesNo("Allow a program from a mod?", question)) return false;
    std::ofstream(allowedFile(), std::ios::app) << print << " " << mod.module << "\n";
    return true;
}

// Modules that are not part of the engine.
void chooseMods(Kernel& kernel, const std::filesystem::path& folder) {
    for (const auto& mod : readMods(folder)) {
        if (!mod.active() || mod.module.empty()) continue;
        const std::filesystem::path file = mod.folder / toPath(mod.module);
        const std::string print = fingerprint(file);
        if (allowed(mod, print)) addNativeModules(kernel, file, print);
    }
}

struct Choice {
    std::filesystem::path folder;
    bool usesMods = true, hosts = false;
    std::string joins; // an address, or empty
};

void run(const Choice& choice) {
    const std::filesystem::path& folder = choice.folder;
    const GameInfo game = readGameInfo(folder);
    PlayerSettings settings = loadPlayerSettings(settingsFile());
    Kernel kernel;
    addEngineModules(kernel, {.game = folder,
                              .window = {.title = game.title, .width = game.width, .height = game.height},
                              .captions = settings.captions,
                              .usesMods = choice.usesMods,
                              .mods = [&](Kernel& more) { if (choice.usesMods) chooseMods(more, folder); }});
    chooseModules(kernel, game);
    kernel.start();
    showIcon(kernel.get<Platform>());

    auto& input = kernel.get<Input>();
    useSettings(settings, input, kernel.get<ControlsMenu>(), kernel.get<Platform>());
    if (choice.hosts) kernel.get<Network>().host();
    if (!choice.joins.empty()) kernel.get<Network>().join(choice.joins);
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
    kernel.messages().publish(GameEnds{});
}

// The commands are done halfway, so that their effects can be seen.
void takePicture(const std::filesystem::path& folder, const std::filesystem::path& to, double seconds, const std::string& commands) {
    const GameInfo game = readGameInfo(folder);
    Kernel kernel;
    addEngineModules(kernel, {.game = folder, .window = {.title = game.title, .width = game.width, .height = game.height, .visible = false}, .sound = "silent"});
    chooseModules(kernel, game);
    kernel.start();
    const int count = static_cast<int>(std::clamp(seconds, 0.1, 600.0) * 60);
    for (int i = 0; i < count; ++i) {
        if (i == count / 2 && !commands.empty()) kernel.get<Console>().enter(commands);
        kernel.update(1.0 / 60);
    }
    writeImage(kernel.get<Rendering>().capture(), to);
}

} // namespace

int launch(const std::vector<std::string>& words) {
    const std::string first = words.size() > 1 ? words[1] : "";
    if (first == "--check" || first == "--pack") {
        const bool packs = first == "--pack";
        if (words.size() < (packs ? 4u : 3u) || words.size() > (packs ? 5u : 3u)) return 2;
        try {
            const std::filesystem::path folder = toPath(words[2]);
            if (packs) std::printf("%s\n", toText(packGame(folder, words.size() > 4 ? toPath(words[4]) : thisProgram(), toPath(words[3]))).c_str());
            else checkGame(folder);
            return 0;
        } catch (const std::exception& error) {
            std::fprintf(stderr, "%s\n", error.what());
            return 1;
        }
    }

    if (first == "--picture") {
        if (words.size() < 4) return 2;
        try {
            takePicture(toPath(words[2]), toPath(words[3]), words.size() > 4 ? std::strtod(words[4].c_str(), nullptr) : 1, words.size() > 5 ? words[5] : std::string());
            return 0;
        } catch (const std::exception& error) {
            std::fprintf(stderr, "%s\n", error.what());
            return 1;
        }
    }

    Choice choice;
    for (std::size_t i = 1; i < words.size(); ++i) {
        if (words[i] == "--no-mods") choice.usesMods = false;
        else if (words[i] == "--host") choice.hosts = true;
        else if (words[i] == "--join" && i + 1 < words.size()) choice.joins = words[++i];
        else choice.folder = toPath(words[i]);
    }
    if (choice.folder.empty()) choice.folder = packedGame(thisProgram());
    if (choice.folder.empty() && openEngine()) return 0;
    if (choice.folder.empty()) choice.folder = askForGame();
    if (choice.folder.empty()) return 0;
    if (choice.folder.filename() == "game.txt") choice.folder = std::filesystem::absolute(choice.folder).parent_path();
    for (;;) {
        try {
            run(choice);
            return 0;
        } catch (const std::exception& error) {
            if (!askRetry("This game has a problem", error.what())) return 1;
        }
    }
}
