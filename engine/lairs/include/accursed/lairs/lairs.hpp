// Made by AI
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// One lair that a player came close to.
struct Lair {
    enum class Is { empty, asleep, walking, flying, diving, returning };
    std::string kind;     // the name of a [lair]
    std::string object;   // who lives there now, or empty
    Vec3 home;            // where it sleeps
    Is is = Is::empty;
    double returns = 0;   // seconds until another one is there, after it was slain
};

// The "lairs" contract: large creatures who sleep in a structure of the world, with [lair]. They wake up when somebody
// comes close, fight on foot and in the air, breathe at whoever is there, and go back to sleep when nobody is left.
class Lairs {
public:
    virtual ~Lairs() = default;
    // Empty for guests, who only know who is awake.
    [[nodiscard]] virtual const std::vector<Lair>& all() const = 0;
    [[nodiscard]] virtual bool awake(ObjectId object) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeLairs();

} // namespace accursed
