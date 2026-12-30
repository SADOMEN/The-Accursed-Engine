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
//   accursed.exe --windows <2 to 8> <folder>   that many players on this computer, each in a window of their own.
//                                   They join a server without a window, which saves the world and ends after them
//   accursed.exe --server <folder>  only that server. With --only-here nobody on another computer can join
//
// After the game folder there can be --no-mods, --host, or --join <address>. --world <name> and --seed <text> are
// for the world of a server, --name <name> is what others see, and --place <x,y,width,height> is for the window.
// A game in a folder named game next to the program is played at once.
//
// To add C++ modules of your own, put them in chooseMods(), or make a mod with a DLL. See native.hpp.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <fstream>
#include <memory>
#include <optional>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "accursed/captions/captions.hpp"
#include "accursed/console/console.hpp"
#include "accursed/controls/player_settings.hpp"
#include "accursed/game/engine_modules.hpp"
#include "accursed/game/packing.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/input/input.hpp"
#include "accursed/mainmenu/main_menu.hpp"
#include "accursed/saves/saves.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/log/log.hpp"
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

constexpr double joinsFor = 90, triesEvery = 2;     // seconds, because the server may still be starting
constexpr double emptyFor = 5, waitsForFirst = 180; // seconds until a server without players ends
constexpr int mostWindows = 8;

// Next to the program, so they count for every game. The editor uses the same settings.
std::filesystem::path settingsFile() { return thisProgram().parent_path() / "player-settings.txt"; }
// Each run of a game writes what happened to a file there.
void openLog(const std::filesystem::path& folder, const std::string& more) {
    std::string title = "game";
    try {
        title = readGameInfo(folder).title;
    } catch (const std::exception&) {
        // Its mistake is told, and logged, when it starts.
    }
    startLog({.folder = thisProgram().parent_path() / "logs", .name = title + more});
    logLine("folder", toText(folder));
}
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
    bool serves = false, onlyHere = false;
    int windows = 0;
    std::string world, seed, name;
    std::optional<WindowPlace> place = {};
};

// The words that start this game again in another window or as a server.
std::vector<std::string> again(const Choice& choice, std::vector<std::string> words) {
    if (!choice.usesMods) words.push_back("--no-mods");
    words.push_back(toText(std::filesystem::absolute(choice.folder)));
    return words;
}

// Next to each other, and in more rows when there are more than two.
WindowPlace placeOf(int number, int count) {
    const WindowPlace all = screenPlace();
    const int rows = count <= 2 ? 1 : count <= 6 ? 2 : 3, across = (count + rows - 1) / rows;
    const int wide = all.width / across, high = count == 2 ? std::min(all.height, wide * 3 / 4) : all.height / rows;
    return {all.x + number % across * wide, all.y + number / across * high, wide, high};
}

std::string textOfPlace(const WindowPlace& place) { return std::to_string(place.x) + "," + std::to_string(place.y) + "," + std::to_string(place.width) + "," + std::to_string(place.height); }

// A server, and all windows but the first, which is this one.
void openWindows(Choice& choice) {
    std::vector<std::string> server{"--server", "--only-here"};
    if (!choice.world.empty()) server.insert(server.end(), {"--world", choice.world});
    if (!choice.seed.empty()) server.insert(server.end(), {"--seed", choice.seed});
    if (!startAnother(again(choice, server))) throw std::runtime_error("The server could not be started");
    for (int i = 0; i < choice.windows; ++i) {
        const WindowPlace place = placeOf(i, choice.windows);
        const std::string name = "Player " + std::to_string(i + 1);
        if (i == 0) {
            choice.place = place;
            choice.name = name;
        } else if (!startAnother(again(choice, {"--join", "127.0.0.1", "--name", name, "--place", textOfPlace(place)}))) throw std::runtime_error("Another window could not be opened");
    }
    choice.joins = "127.0.0.1";
    choice.windows = 0; // so that trying again does not open more
}

// Runs a world for others, without a window. It ends when everybody has left.
void serve(const Choice& choice) {
    const GameInfo game = readGameInfo(choice.folder);
    Kernel kernel;
    addEngineModules(kernel, {.game = choice.folder, .sound = "silent", .draws = false, .usesMods = choice.usesMods, .mods = [&](Kernel& more) { if (choice.usesMods) chooseMods(more, choice.folder); }});
    chooseModules(kernel, game);
    kernel.start();
    kernel.update(1.0 / 60);
    auto& menu = kernel.get<MainMenu>();
    if (menu.isOpen()) {
        const std::string name = choice.world.empty() ? "Shared world" : choice.world;
        const auto saved = kernel.get<Saves>().list();
        if (std::any_of(saved.begin(), saved.end(), [&](const SavedGame& one) { return one.name == name; })) menu.play(name);
        else menu.make({.name = name, .type = "", .seed = choice.seed, .choices = {}});
        for (int i = 0; i < 3; ++i) kernel.update(1.0 / 60); // until the world is there
    }
    auto& network = kernel.get<Network>();
    network.serve(choice.onlyHere);
    using Clock = std::chrono::steady_clock;
    const auto step = std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double>(1.0 / 60));
    auto before = Clock::now();
    double alone = 0;
    for (bool anyone = false; alone < (anyone ? emptyFor : waitsForFirst);) {
        std::this_thread::sleep_until(before + step);
        const auto now = Clock::now();
        const double seconds = std::chrono::duration<double>(now - before).count();
        before = now;
        kernel.update(std::min(seconds, 0.1));
        const bool empty = network.players().empty();
        anyone = anyone || !empty;
        alone = empty ? alone + seconds : 0;
    }
    kernel.messages().publish(GameEnds{});
    kernel.stop();
}

void run(const Choice& choice) {
    const std::filesystem::path& folder = choice.folder;
    const GameInfo game = readGameInfo(folder);
    const std::string title = choice.name.empty() ? game.title : game.title + " - " + choice.name;
    PlayerSettings settings = loadPlayerSettings(settingsFile());
    Kernel kernel;
    addEngineModules(kernel, {.game = folder,
                              .window = {.title = title, .width = game.width, .height = game.height, .place = choice.place},
                              .captions = settings.captions,
                              .usesMods = choice.usesMods,
                              .mods = [&](Kernel& more) { if (choice.usesMods) chooseMods(more, folder); }});
    chooseModules(kernel, game);
    kernel.start();
    showIcon(kernel.get<Platform>());

    auto& input = kernel.get<Input>();
    useSettings(settings, input, kernel.get<ControlsMenu>(), kernel.get<Platform>());
    auto& network = kernel.get<Network>();
    int opened = 1;
    network.setOpenWindow([&](const std::string& address) {
        if (!startAnother(again(choice, {"--join", address, "--name", "Player " + std::to_string(++opened)}))) throw std::runtime_error("Another window could not be opened");
    });
    if (!choice.name.empty()) (void)kernel.get<Commands>().run("nickname " + choice.name, {});
    if (choice.hosts) network.host();
    if (!choice.joins.empty()) network.join(choice.joins);
    double joinsLeft = choice.joins.empty() ? 0 : joinsFor, untilJoin = triesEvery;
    bool quit = false;
    const auto quits = kernel.messages().subscribe<ActionChanged>(
        [&](const ActionChanged& change) { quit = quit || (change.down && change.action == "quit"); });
    const auto& platform = kernel.get<Platform>();
    // Windows next to each other stay that way.
    if (settings.fullScreen && !choice.place) kernel.get<Platform>().setFullScreen(true);
    const auto& captions = kernel.get<Captions>();
    double before = platform.secondsSinceStart();
    while (!quit && !platform.closeRequested()) {
        const double now = platform.secondsSinceStart();
        kernel.update(std::min(now - before, 0.1));
        if (joinsLeft > 0) {
            const NetworkRole role = network.role();
            joinsLeft = role == NetworkRole::guest ? 0 : joinsLeft - (now - before);
            if (role != NetworkRole::alone) untilJoin = triesEvery;
            else if ((untilJoin -= now - before) <= 0) network.join(choice.joins);
        }
        before = now;
        if (const PlayerSettings chosen{captions.shown(), choice.place ? settings.fullScreen : platform.fullScreen(), input.changes(), input.keyboards()}; chosen != settings) {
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
        else if (words[i] == "--server") choice.serves = true;
        else if (words[i] == "--only-here") choice.onlyHere = true;
        else if (words[i] == "--join" && i + 1 < words.size()) choice.joins = words[++i];
        else if (words[i] == "--world" && i + 1 < words.size()) choice.world = words[++i];
        else if (words[i] == "--seed" && i + 1 < words.size()) choice.seed = words[++i];
        else if (words[i] == "--name" && i + 1 < words.size()) choice.name = words[++i];
        else if (words[i] == "--windows" && i + 1 < words.size()) choice.windows = std::clamp(std::atoi(words[++i].c_str()), 1, mostWindows);
        else if (words[i] == "--place" && i + 1 < words.size()) {
            std::istringstream text(words[++i]);
            WindowPlace place;
            char comma = 0;
            if (text >> place.x >> comma >> place.y >> comma >> place.width >> comma >> place.height) choice.place = place;
        }
        else choice.folder = toPath(words[i]);
    }
    if (choice.folder.empty()) choice.folder = packedGame(thisProgram());
    if (choice.folder.empty() && openEngine()) return 0;
    if (choice.folder.empty()) choice.folder = askForGame();
    if (choice.folder.empty()) return 0;
    if (choice.folder.filename() == "game.txt") choice.folder = std::filesystem::absolute(choice.folder).parent_path();
    if (choice.serves) {
        // Nobody would see a question.
        openLog(choice.folder, " server");
        try {
            serve(choice);
            endLog();
            return 0;
        } catch (const std::exception& error) {
            logLine("problem", error.what());
            endLog();
            std::fprintf(stderr, "%s\n", error.what());
            return 1;
        }
    }
    openLog(choice.folder, choice.name.empty() ? "" : " " + choice.name);
    for (;;) {
        try {
            if (choice.windows > 0) openWindows(choice);
            run(choice);
            endLog();
            return 0;
        } catch (const std::exception& error) {
            logLine("problem", error.what());
            if (!askRetry("This game has a problem", error.what())) {
                endLog();
                return 1;
            }
        }
    }
}
