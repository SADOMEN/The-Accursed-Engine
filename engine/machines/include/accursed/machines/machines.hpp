// Made by AI
#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// Sent when a device gets a signal or loses it.
struct MachineTurned {
    std::string scene;
    BlockPlace place;
    bool on = false;
};

// The "machines" contract: blocks that pass signals on to each other, with [machine].
//
// Nothing looks at every part. A part only does something when a part next to it changed, one after
// the other: first those that lose their signal, then those that get one, nearest to the source
// first, and then the gates that saw a change. So a machine that stands still costs nothing, however
// large it is, and the same machine always does the same.
//
// Each frame has a small amount of time for this. When there is more to do, machines wait for the
// rest before their own clock goes on. A machine that is too large runs slower, and the game does not.
class Machines {
public:
    virtual ~Machines() = default;

    // Whether the part at this place of the current scene has a signal. False when there is no part.
    [[nodiscard]] virtual bool on(const BlockPlace& at) = 0;
    // Turns a switch, or presses a button. False when there is none.
    virtual bool operate(const BlockPlace& at) = 0;

    [[nodiscard]] virtual std::size_t waiting() const = 0;   // parts that still have to do something in this step
    [[nodiscard]] virtual std::uint64_t fired() const = 0;   // parts that had a turn since the scene started
    [[nodiscard]] virtual std::int64_t steps() const = 0;    // of the machines' own clock, 20 in each second when they keep up
    // The seconds that machines may use in each frame.
    virtual void setBudget(double seconds) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeMachines();

} // namespace accursed
