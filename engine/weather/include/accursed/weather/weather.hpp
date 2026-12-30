// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// Sent on every computer when lightning strikes. The place is the free one on top of what it hit.
struct LightningStruck {
    std::string scene;
    BlockPlace place;
};

// The "weather" contract: one weather after the other, with [weather]. The whole world has the same one, and each
// place shows what fits its climate, such as snow instead of rain.
class Weather {
public:
    virtual ~Weather() = default;

    // What the world has now, and what of it is seen where the player is. Empty for none.
    [[nodiscard]] virtual const std::string& front() const = 0;
    [[nodiscard]] virtual const std::string& here() const = 0;
    // How much of it there is where the player is, from 0 to 1. It comes and goes slowly.
    [[nodiscard]] virtual double strength() const = 0;
    // What a place would show now, or empty.
    [[nodiscard]] virtual std::string at(const BlockPlace& place) const = 0;
    // Another weather, for so many seconds or as long as usual. On a guest it does nothing.
    // Throws a BlocksError when there is no such [weather].
    virtual void change(const std::string& weather, double seconds = 0) = 0;
    // Lightning, onto the highest thing close to a place. On a guest it does nothing.
    virtual void strike(int x, int z) = 0;

    // The first free height above everything at a place, such as on a roof.
    [[nodiscard]] virtual int top(int x, int z) const = 0;
    // Whether nothing is above a place.
    [[nodiscard]] virtual bool outside(const BlockPlace& place) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeWeather();

} // namespace accursed
