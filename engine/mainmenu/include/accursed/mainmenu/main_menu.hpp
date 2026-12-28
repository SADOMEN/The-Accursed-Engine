// Made by AI
#pragma once

#include <map>
#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

// What a player chose for a new world.
struct NewWorld {
    std::string name;                           // changed when there is already one, or when a letter cannot be used
    std::string type;                           // the name of a [world type], or empty for the first
    std::string seed;                           // a number or any words. Empty for a surprise
    std::map<std::string, std::string> choices; // [world choice] to the text of one of its choices
};

// The "main menu" contract: the main menu of a game, then making or choosing a world, then playing it.
// Each world is a saved game with its own name. Games use [main menu], [world type] and [world choice]
// in game.txt, and the command "main menu". A game without [main menu] starts right away.
// Every [button] with 'menu = main menu' is in it too.
class MainMenu {
public:
    virtual ~MainMenu() = default;

    // Saves the world that is played, if any, and goes to the main menu.
    virtual void open() = 0;
    [[nodiscard]] virtual bool isOpen() const = 0;
    // Both start playing at the next update.
    virtual void make(const NewWorld& world) = 0;
    virtual void play(const std::string& world) = 0;
    [[nodiscard]] virtual const std::string& world() const = 0; // that is played, or empty
};

[[nodiscard]] std::unique_ptr<Module> makeMainMenu();

} // namespace accursed
