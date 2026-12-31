// Made by AI
#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// Sent on the computer that moves the creatures, when one attacks anybody. One with a ray is sent on all computers.
struct ObjectAttacks {
    std::string object;
    bool far = false;     // from further away than a hand reaches
    ObjectId target = 0;  // who, when a ray should show between them
    std::string ray = {}; // the [school] that it looks like, or empty for none
};
// Sent when an object attacks the figure of someone who plays on another computer.
struct OtherAttacked {
    ObjectId figure = 0;
    std::string object;
};
// Sent on that computer, so that the attack happens there.
struct AttackArrived {
    std::string object;
};

// The "creatures" contract: objects that appear by themselves around the player, with [spawns],
// and attacks of objects, with 'attack'. The objects of a pool take turns in a shuffled order.
class Creatures {
public:
    virtual ~Creatures() = default;

    // Lets the next one of a [spawns] appear now, whatever its 'every', 'most' and 'when' say. False
    // when no fitting place was found. Throws a ProjectError when there is no such [spawns] here.
    virtual bool spawn(const std::string& spawns) = 0;
    // This one stays, however far away the players are, and no longer counts. Such as a tame one.
    virtual void keep(const std::string& object) = 0;
    // How many of a [spawns] there are now.
    [[nodiscard]] virtual std::size_t count(const std::string& spawns) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeCreatures();

} // namespace accursed
