// Made by AI
#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// Sent when something that uses turning gets another speed.
struct SpeedChanged {
    BlockPlace place; // in the current scene
    double speed = 0;
};

// The "rotation" contract: shafts, cogwheels and gearboxes that turn together, with [turning].
//
// What is joined has one speed that all others follow from, so a machine that turns costs nothing until something
// about it changes: a part that is built or taken away, or a source that gets faster or slower. Then only what is
// joined to that is looked at.
class Rotation {
public:
    virtual ~Rotation() = default;
    // Turns each minute at this place of the current scene, and less than 0 for the other way around. 0 when nothing turns there.
    [[nodiscard]] virtual double speedAt(const BlockPlace& at) = 0;

    struct State {
        bool found = false;               // whether there is a part at all
        double speed = 0;                 // as speedAt
        double load = 0, strength = 0;    // of everything that is joined
        bool jammed = false;              // parts want to turn in two ways at once
        [[nodiscard]] bool tooMuch() const { return !jammed && load > strength; }
    };
    [[nodiscard]] virtual State state(const BlockPlace& at) = 0;
    [[nodiscard]] virtual std::size_t parts() const = 0; // in the current scene
};

[[nodiscard]] std::unique_ptr<Module> makeRotation();

} // namespace accursed
