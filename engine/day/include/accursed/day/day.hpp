// Made by AI
#pragma once

#include <memory>

#include "accursed/kernel/module.hpp"
#include "accursed/rendering/rendering.hpp"

namespace accursed {

// What is in front of the sky, such as rain clouds. It also counts in scenes without a [day].
struct Clouds {
    Color color;
    double cover = 0; // how much of the sky has that color, from 0 to 1
    double dark = 0;  // how much of the daylight is gone, from 0 to 1
    double flash = 0; // of lightning, from 0 to 1
};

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
    // Until it is called again, or the scene ends.
    virtual void setClouds(const Clouds& clouds) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeDay();

} // namespace accursed
