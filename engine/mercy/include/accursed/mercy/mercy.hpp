// Made by AI
#pragma once

// Whom players can hurt: a switch for friendly fire, and a screen with who is spared from weapons, spells and helpers.

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/project/project.hpp"

namespace accursed {

// The "mercy" contract. Project::spares answers for one object.
class Mercies {
public:
    virtual ~Mercies() = default;
    // While it is on, weapons and spells hurt everybody, except what the player rides.
    [[nodiscard]] virtual bool friendlyFire() const = 0;
    virtual void setFriendlyFire(bool on) = 0;
    // Whether a [friends] is spared from that.
    [[nodiscard]] virtual bool spares(const std::string& friends, Harm how) const = 0;
    virtual void setSpares(const std::string& friends, Harm how, bool spared) = 0;
    // The same for all creatures of one [object], which counts more than its [friends]. Empty for what they say.
    virtual void setSparesKind(const std::string& object, Harm how, std::optional<bool> spared) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeMercy();

} // namespace accursed
