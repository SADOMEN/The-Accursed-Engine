// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

struct ShownName {
    ObjectId object = 0;
    std::string text;
};

// The "names" contract: the name of a creature or a player is above it while the mouse points at it,
// and the key for using things is above what it would use.
// Games turn it on with [names].
class Names {
public:
    virtual ~Names() = default;
    [[nodiscard]] virtual const ShownName& shown() const = 0; // now, or 0 and empty
    // Gives an object of the current scene a name of its own, such as that of a villager. Empty for the usual one.
    virtual void setName(ObjectId object, const std::string& name) = 0;
    // What an [object] of the current scene is called.
    [[nodiscard]] virtual std::string titleOf(const std::string& object) const = 0;
    // The key and the name above what the player can use now, such as "[X] Chest". Empty when there is nothing.
    [[nodiscard]] virtual const std::string& usable() const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeNames();

} // namespace accursed
