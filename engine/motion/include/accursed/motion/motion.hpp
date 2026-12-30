// Made by AI
#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// The "motion" contract: blocks that move together, with [piston] and [carriage].
//
// While blocks move they are not in the grid. They are one object that glides, and takes along who stands on it.
// When it stops, they are blocks again. So something that stands still costs nothing, and machines on it work
// like all others whenever it has stopped.
class Motion {
public:
    virtual ~Motion() = default;
    // Sends the carriage at this place of the current scene to the other end of its track. False when there is
    // none, or it cannot go. A guest's computer never moves anything by itself.
    virtual bool go(const BlockPlace& carriage) = 0;
    [[nodiscard]] virtual std::size_t moving() const = 0; // groups of blocks that move now
};

[[nodiscard]] std::unique_ptr<Module> makeMotion();

} // namespace accursed
