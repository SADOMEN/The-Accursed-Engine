// Made by AI
#pragma once

// Mods for finished games. A mod is a folder in the folder mods of a game:
//
//   mods/more-wolves/mod.txt          its title, and which other mods it needs
//   mods/more-wolves/models/...       files that are new, or take the place of the game's
//   mods/more-wolves/add/game.txt     sections for game.txt, and add/<scene>.txt for a scene

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"

namespace accursed {

struct ModData {
    std::string name; // of its folder
    std::string title, version, by, text;
    std::vector<std::string> needs; // mods that have to be there, and come before it
    std::vector<std::string> after; // mods that come before it when they are there
    std::string module;             // a program file with C++ modules, or empty. See native.hpp
    std::filesystem::path folder;
    bool on = true;
    std::string problem; // why it cannot be used, or empty
    [[nodiscard]] bool active() const { return on && problem.empty(); }
};

// Reads the mods of a game, in the order that they are used. Later ones win.
[[nodiscard]] std::vector<ModData> readMods(const std::filesystem::path& game);
// What more than one active mod changes, one line each. The last of them wins.
[[nodiscard]] std::vector<std::string> conflictsOf(const std::vector<ModData>& mods);

// The "mods" contract.
class Mods {
public:
    virtual ~Mods() = default;
    [[nodiscard]] virtual const std::vector<ModData>& all() const = 0; // since the game was last loaded
    [[nodiscard]] virtual std::vector<std::string> conflicts() const = 0;
    // Is remembered in mods/mods.txt. The game loads again by itself.
    virtual void setOn(const std::string& mod, bool on) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeMods();

} // namespace accursed
