// Made by AI
#pragma once

#include <optional>

#include "accursed/blocks/block_grid.hpp"

namespace accursed {

// The highest ground at a place, with room for somebody to stand on it: the place of their feet. It looks this many
// blocks up and down from 'near'. Nothing where there is a fluid, or something else in the way.
[[nodiscard]] inline std::optional<Vec3> openGround(const BlockGrid& grid, double x, double z, int near_, int within = 24) {
    const BlockPlace at = blockAt({x, static_cast<double>(near_), z});
    const auto isAir = [&](int y) { return grid.isFree({at.x, y, at.z}); };
    // From above, so that nobody comes out of a cave.
    for (int y = near_ + within; y > near_ - within; --y) {
        const BlockId below = grid.at({at.x, y - 1, at.z});
        if (below == air) continue;
        const BlockKind& kind = grid.kinds().kind(below);
        if (!kind.fluid.empty()) return std::nullopt;
        if (!kind.solid) continue;
        if (isAir(y + 1) && isAir(y + 2) && (isAir(y) || (grid.at({at.x, y, at.z}) != air && !grid.kinds().kind(grid.at({at.x, y, at.z})).solid))) return Vec3{static_cast<double>(at.x), static_cast<double>(y), static_cast<double>(at.z)};
        return std::nullopt;
    }
    return std::nullopt;
}

} // namespace accursed
