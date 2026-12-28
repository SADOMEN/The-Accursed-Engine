// Made by AI
#pragma once

// Blocks turn in steps of 90 degrees, around any direction. That gives 24 ways to put one down.

#include <array>
#include <cstdint>

#include "accursed/world/environment.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

struct BlockTurn {
    static constexpr int ways = 24;
    std::uint8_t number = 0; // 0 is not turned
    auto operator<=>(const BlockTurn&) const = default;
};

// The nearest of the 24 ways.
[[nodiscard]] BlockTurn blockTurn(const geometry::Rotation& rotation);
[[nodiscard]] inline BlockTurn blockTurn(const Turn& turn) { return blockTurn(geometry::rotation(turn)); }

[[nodiscard]] const geometry::Rotation& rotationOf(BlockTurn turn);
[[nodiscard]] Turn degreesOf(BlockTurn turn); // each 0, 90, 180 or 270
// Turned by first, and then by second.
[[nodiscard]] BlockTurn after(BlockTurn first, BlockTurn second);

// A place inside a block, after turning the block around its middle.
[[nodiscard]] Vec3 turned(const Vec3& inBlock, BlockTurn turn);
// A size along x, y and z after turning.
[[nodiscard]] Vec3 turnedSize(const Vec3& size, BlockTurn turn);
// Where side 0 to 5 ends up, and which side ended up there. Sides are low x, high x, low y, high y, low z and high z.
[[nodiscard]] int turnedSide(int side, BlockTurn turn);
[[nodiscard]] int sideBefore(int side, BlockTurn turn);

} // namespace accursed