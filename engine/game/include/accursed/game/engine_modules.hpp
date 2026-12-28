// Made by AI
#pragma once

#include <filesystem>
#include <functional>
#include <string>

#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/project.hpp"

namespace accursed {

struct EngineOptions {
    std::filesystem::path game; // its folder
    WindowSettings window;
    bool captions = true;
    std::string sound = "speakers"; // or "silent"
    std::function<GameExtras()> extras = {};
    bool draws = true; // false to only try things out, without a window
    bool usesMods = true; // from the folder mods of the game
    bool still = false;   // only shows the first scene, without playing it, for the scene editor
    std::function<void(Kernel&)> mods = {}; // adds modules right before the game, so they can use all the others
};

// Adds every module that comes with the engine, for playing a game. The program that plays games,
// the editor's test world and the tests all use this list. To add a module of your own to the
// engine, add it in engine_modules.cpp.
void addEngineModules(Kernel& kernel, const EngineOptions& options);

// Uses the modules that a game chose under [modules].
void chooseModules(Kernel& kernel, const GameInfo& game);

// Starts a game without showing or playing anything, to find mistakes in its files. Throws for the first one.
void checkGame(const std::filesystem::path& folder);

} // namespace accursed
