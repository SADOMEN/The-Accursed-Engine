// Made by AI
#pragma once

// Creatures and golems that belong to somebody: tamed or built ones of players, and those that look after villages.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

struct Companion {
    std::string object, kind;       // its name in the scene, and the [object] it is
    std::string owner;              // the name of a player, empty for the one who owns the world
    std::string village;            // the id of the one it looks after, and then it has no owner
    std::string order = "follow";   // or "stay", "guard" and "wander", which are about its place
    Vec3 place;
    std::string name;               // that a player gave it, or empty
    std::vector<std::string> parts; // items of [limb]
    double life = 0;                // the most it can have, without its parts
    double age = 0, rests = 0, gives = 0; // seconds since it was born, and until it can have young ones and give something again
};

// The "companions" contract.
class Companions {
public:
    virtual ~Companions() = default;
    // A guest knows only what the host told.
    [[nodiscard]] virtual const std::vector<Companion>& all() const = 0;
    [[nodiscard]] virtual const Companion* of(ObjectId object) const = 0;
    // For the host: one more of this [companion], at this place. Null when there is no room or they have enough.
    virtual const Companion* join(const std::string& kind, const Vec3& near_, const std::string& owner) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeCompanions();

} // namespace accursed
