// Made by AI
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"

namespace accursed {

// Some who walk through the land together.
struct Band {
    enum class Is { roaming, hunting, demanding, hostile, hired, leaving };
    std::string kind;                 // the name of a [band]
    Is is = Is::roaming;
    std::vector<std::string> members; // objects
    std::string target;               // the object that they are paid to kill, or empty
    std::string whom;                 // the player who hired them, or whom they came for. Empty is the one who owns the world
    double left = 0;                  // seconds that they are still hired
};

// The "bands" contract: groups who roam the land, with [band]. Some can be hired, some have to kill a creature, and
// some want something from a player. The commands are "talk to band" and "anger band".
class Bands {
public:
    virtual ~Bands() = default;
    [[nodiscard]] virtual const std::vector<Band>& all() const = 0;
    // One comes now, whatever its 'every', 'most' and 'when' say. False when there is no place for them.
    virtual bool come(const std::string& kind) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeBands();

} // namespace accursed
