// Made by AI
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// The "outfits" contract: creatures with the body of the player that each look a bit different and wear things, with the
// 'looks' and 'equips' of an [object]. What the player wears shows too, when the game has a [worn] for it. The command is
// "loot worn".
class Outfits {
public:
    virtual ~Outfits() = default;

    // What one of them looks like, as in Looks::chosen, or empty for one without an outfit. It is the same on each computer.
    [[nodiscard]] virtual std::string of(ObjectId object) const = 0;
    // What it wears and holds, as names of [worn] and [held].
    [[nodiscard]] virtual std::vector<std::string> equipmentOf(ObjectId object) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeOutfits();

} // namespace accursed
