// Made by AI
#pragma once

#include <memory>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "day" contract: day and night, with the [day] of a game or of a scene.
class Day {
public:
    virtual ~Day() = default;

    // Hours of the game since the midnight before its first day. Each day has 24.
    [[nodiscard]] virtual double hours() const = 0;
    virtual void setHours(double hours) = 0;
    // From 0 at night to 1 during the day. 1 where there is no [day].
    [[nodiscard]] virtual double light() const = 0;
    // Whether there is a [day] here.
    [[nodiscard]] virtual bool here() const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeDay();

} // namespace accursed
