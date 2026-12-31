// Made by AI
#pragma once

#include <cmath>
#include <cstdint>

#include "accursed/blocks/block_grid.hpp"
#include "climate.hpp"

namespace accursed {

// Smooth from 0 to 1, about 1 unit wide.
inline double softly(std::uint32_t seed, std::uint32_t what, double x, double z) {
    const int ix = static_cast<int>(std::floor(x)), iz = static_cast<int>(std::floor(z));
    const auto ease = [](double t) { return t * t * (3 - 2 * t); };
    const double tx = ease(x - ix), tz = ease(z - iz);
    const auto along = [&](int dz) {
        const double a = chance(seed, ix, iz + dz, what), b = chance(seed, ix + 1, iz + dz, what);
        return a + (b - a) * tx;
    };
    const double front = along(0);
    return tz == 0 ? front : front + (along(1) - front) * tz;
}

} // namespace accursed
