// Made by AI
#pragma once

// Blocks that hurt whoever touches them, and creatures that know better than to go there.

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// The "dangers" contract.
class Dangers {
public:
    virtual ~Dangers() = default;
    // The first [danger] with a block that something from low to high would touch, or empty. Blocks next to it count.
    [[nodiscard]] virtual std::string in(const Vec3& low, const Vec3& high) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeDangers();

} // namespace accursed
