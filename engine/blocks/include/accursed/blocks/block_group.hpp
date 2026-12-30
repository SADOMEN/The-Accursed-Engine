// Made by AI
#pragma once

// Some blocks as the look of one object, such as a ship or a row of shafts.

#include <utility>
#include <vector>

#include "accursed/blocks/block_grid.hpp"
#include "accursed/rendering/rendering.hpp"

namespace accursed {

struct BlockPiece {
    BlockPlace at;
    BlockId block = air;
    BlockTurn turn;
};
// middle is the place of the object among the pieces, where the block at 0, 0, 0 reaches from 0 to 1 upwards.
[[nodiscard]] std::pair<Look, std::vector<Light>> lookOfBlocks(const BlockKinds& kinds, const std::vector<BlockPiece>& pieces, const Vec3& middle, PartsShown shown = PartsShown::all);

} // namespace accursed
