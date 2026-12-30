// Made by AI
#pragma once

// The numbers that say what a player can do, such as how much health they can have or how strong their spells
// are. Each one is a value of the game, so that gear, perks, food and spells can all change it with "add".

#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"

namespace accursed {

// One [attribute], with the name of its value.
struct AttributeKind {
    std::string name, title, text;
    std::string group; // where it stands in the menu
    std::string unit;  // after the number, such as %
    std::string shows; // a text such as "{most health}", for a number that is more than a value. Empty for the value
    bool adds = false; // it starts at 0, so what players see is how much more or less it is
};

// The "attributes" contract. Games use [attribute] and [movement], and the command "attributes".
class Attributes {
public:
    virtual ~Attributes() = default;

    [[nodiscard]] virtual const std::vector<AttributeKind>& all() const = 0; // in the order of the files
    // What it is now, as players see it, such as "+15%".
    [[nodiscard]] virtual std::string shown(const AttributeKind& kind) const = 0;
    // The menu with all of them.
    virtual void open() = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeAttributes();

} // namespace accursed
