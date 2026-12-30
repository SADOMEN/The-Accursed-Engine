// Made by AI
#include "accursed/blocks/block_group.hpp"

#include <memory>
#include <set>

#include "accursed/world/geometry.hpp"

namespace accursed {
namespace {

class NoLand final : public Landscape {
public:
    int surface(int, int) const override { return -1000; }
    void column(int, int, int, std::span<BlockId, chunkSize>) const override {}
    int lowest() const override { return -1000; }
    int highest() const override { return -1000; }
};

} // namespace

std::pair<Look, std::vector<Light>> lookOfBlocks(const BlockKinds& kinds, const std::vector<BlockPiece>& pieces, const Vec3& middle, PartsShown shown) {
    BlockGrid own(std::shared_ptr<const BlockKinds>(std::shared_ptr<const BlockKinds>{}, &kinds), std::make_shared<NoLand>(), false);
    own.show(shown);
    std::set<BlockPlace> chunks;
    for (const auto& piece : pieces) {
        own.set(piece.at, piece.block, piece.turn);
        chunks.insert(BlockGrid::chunkOf(piece.at));
    }
    Look look{.parts = {}};
    std::vector<Light> lights;
    constexpr double wide = chunkSize;
    for (const auto& chunk : chunks) {
        const auto shape = own.chunkShape(chunk, false);
        const Vec3 from = geometry::minus(own.chunkMiddle(chunk), middle);
        for (const auto& mesh : {shape.solid, shape.clear}) {
            if (mesh) look.parts.push_back({.position = from, .size = {wide, wide, wide}, .color = {1, 1, 1}, .mesh = mesh, .skin = kinds.picture()});
        }
        if (!kinds.anyLight() || shown == PartsShown::turning) continue;
        for (Light light : own.chunkLights(chunk)) {
            light.position = geometry::plus(light.position, from);
            lights.push_back(light);
        }
    }
    return {std::move(look), std::move(lights)};
}

} // namespace accursed
