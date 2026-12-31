// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// The "outfits" contract: creatures with the body of the player that each look a bit different, with the 'looks' of an
// [object].
class Outfits {
public:
    virtual ~Outfits() = default;

    // What one of them looks like, as in Looks::chosen, or empty for one without an outfit. It is the same on each computer.
    [[nodiscard]] virtual std::string of(ObjectId object) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeOutfits();

} // namespace accursed
