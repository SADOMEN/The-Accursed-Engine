// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// Sent when something from the sky has hit the ground.
struct MeteorLanded {
    std::string scene, meteor;
    BlockPlace place;
};

// The "sky" contract: meteorites and comets that fall now and then, with [meteor] and [meteors].
// They only land where nothing was built, dug or placed as a structure.
class Sky {
public:
    virtual ~Sky() = default;

    // Lets one fall near the player. False when there is no free place, and then nothing falls.
    // Throws a BlocksError when there is no such meteor.
    virtual bool drop(const std::string& meteor) = 0;
    // The same, onto one place.
    virtual bool drop(const std::string& meteor, const BlockPlace& at) = 0;
    [[nodiscard]] virtual std::size_t falling() const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeSky();

} // namespace accursed
