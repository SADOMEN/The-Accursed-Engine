// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// The "bosses" contract: creatures with moves of their own, which come in a shuffled order, and rites that need
// certain blocks around a place, with [boss] and [rite]. The commands are "rite" and "blink".
class Bosses {
public:
    virtual ~Bosses() = default;

    // The boss that the player of this computer is close to, or 0.
    [[nodiscard]] virtual ObjectId near() const = 0;
    // What a rite still needs at this place, in words for the player, or empty when it can be done.
    [[nodiscard]] virtual std::string missing(const std::string& rite, const Vec3& at) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeBosses();

} // namespace accursed
