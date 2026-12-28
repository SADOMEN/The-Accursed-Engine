// Made by AI
#include "accursed/blocks/block_turn.hpp"

#include <cmath>

namespace accursed {

using namespace geometry;

namespace {

struct Ways {
    std::array<Rotation, BlockTurn::ways> rotations;
    std::array<Turn, BlockTurn::ways> degrees;
    std::array<std::array<int, 6>, BlockTurn::ways> to, from;
};

int sideTowards(const Vec3& way) {
    for (int d = 0; d < 3; ++d) {
        if (std::abs(part(way, d)) > 0.5) return d * 2 + (part(way, d) > 0 ? 1 : 0);
    }
    return 0;
}

Vec3 wayOf(int side) {
    Vec3 way;
    part(way, side / 2) = side % 2 == 0 ? -1 : 1;
    return way;
}

double alike(const Rotation& a, const Rotation& b) { return dot(a.x, b.x) + dot(a.y, b.y) + dot(a.z, b.z); }

// Every turn in steps of 90 degrees. Several give the same result, so only the first of those is kept.
const Ways& ways() {
    static const Ways made = [] {
        Ways all;
        std::size_t count = 0;
        for (int x = 0; x < 4; ++x) {
            for (int z = 0; z < 4; ++z) {
                for (int y = 0; y < 4; ++y) {
                    const Turn turn{x * 90.0, y * 90.0, z * 90.0};
                    Rotation exact = rotation(turn);
                    for (Vec3* way : {&exact.x, &exact.y, &exact.z}) *way = {std::round(way->x), std::round(way->y), std::round(way->z)};
                    bool known = false;
                    for (std::size_t i = 0; i < count; ++i) known = known || alike(all.rotations[i], exact) > 2.5;
                    if (known) continue;
                    all.rotations.at(count) = exact;
                    all.degrees.at(count) = turn;
                    for (int side = 0; side < 6; ++side) {
                        const int to = sideTowards(apply(exact, wayOf(side)));
                        all.to[count][static_cast<std::size_t>(side)] = to;
                        all.from[count][static_cast<std::size_t>(to)] = side;
                    }
                    ++count;
                }
            }
        }
        return all;
    }();
    return made;
}

} // namespace

BlockTurn blockTurn(const Rotation& wanted) {
    BlockTurn best;
    double most = -4;
    for (std::uint8_t i = 0; i < BlockTurn::ways; ++i) {
        const double same = alike(ways().rotations[i], wanted);
        if (same > most + 1e-9) {
            most = same;
            best.number = i;
        }
    }
    return best;
}

const Rotation& rotationOf(BlockTurn turn) { return ways().rotations.at(turn.number); }
Turn degreesOf(BlockTurn turn) { return ways().degrees.at(turn.number); }
BlockTurn after(BlockTurn first, BlockTurn second) { return blockTurn(combine(rotationOf(second), rotationOf(first))); }

Vec3 turned(const Vec3& inBlock, BlockTurn turn) {
    if (turn.number == 0) return inBlock;
    constexpr Vec3 middle{0, 0.5, 0};
    return plus(middle, apply(rotationOf(turn), minus(inBlock, middle)));
}

Vec3 turnedSize(const Vec3& size, BlockTurn turn) {
    const Vec3 result = apply(rotationOf(turn), size);
    return {std::abs(result.x), std::abs(result.y), std::abs(result.z)};
}

int turnedSide(int side, BlockTurn turn) { return side < 0 ? side : ways().to.at(turn.number).at(static_cast<std::size_t>(side)); }
int sideBefore(int side, BlockTurn turn) { return ways().from.at(turn.number).at(static_cast<std::size_t>(side)); }

} // namespace accursed