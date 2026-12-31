// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// The "travel" contract: brings the player to other dimensions, which are scenes with 'region of', and back. They are
// far away in the same world, so friends can be in different ones.
class Travel {
public:
    virtual ~Travel() = default;
    // To the matching place in that dimension, or back to the world itself for its own name. Somewhere near it when
    // there is no room. With a gate, a block of that name stands beside the player then: one that is there already, or
    // a new one. Throws a BlocksError when there is no such dimension or block.
    virtual void go(const std::string& dimension, const std::string& gate) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeTravel();

} // namespace accursed
