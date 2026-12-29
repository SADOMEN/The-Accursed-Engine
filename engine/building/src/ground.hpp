// Made by AI
#pragma once

// What the ground is made of below the grass: layers of rock that differ from region to region, patches of
// loose ground such as clay and gravel, and ore that belongs to certain rocks. Everything only depends on
// the seed and the place.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "accursed/blocks/block_grid.hpp"
#include "climate.hpp"

namespace accursed {

// ---- Numbers worth changing ----
constexpr double raggedBorders = 0.35; // of the size of a region: how far its border bends
constexpr double seamWidth = 0.12;     // of the size of a region: how far one rock reaches over the next at a border
constexpr int widestSeam = 14;         // blocks
constexpr double heartOfLump = 0.45;   // of the size of a lump: where its best ore is

// A [rocks]: one layer, with another rock from its pool in each region.
struct Rocks {
    std::string name;
    std::vector<BlockId> pool;
    double thinnest = 0, thickest = 0; // or 0 and 0 for all that is left
    int region = 256;
    bool fromCore = false;             // measured up from the core instead of down from the surface
    std::vector<std::size_t> biomes;   // empty for all of them
};
// A [deposit]: a flat patch of something along the ground.
struct Deposit {
    BlockId block = air;
    std::vector<BlockId> in, over; // what it takes the place of, and the rock that has to be below it. Empty for any
    int every = 48;
    double chance = 0.5, size = 5, thick = 2;
    int below = 0;                 // blocks of ground on top of it
    std::vector<std::size_t> biomes;
};
// An [ore]: lumps inside other blocks.
struct Ore {
    std::string name;
    BlockId block = air;
    std::vector<BlockId> in;
    int every = 12;
    double chance = 0.5, size = 2, thick = 2, from = 0, to = 10000;
    BlockId heart = air;                 // in the middle of a lump, or air for the same
    BlockId sign = air;                  // lies on the ground above a lump, or air
    double signDepth = 20;
    [[nodiscard]] bool isIn(BlockId block_) const { return std::find(in.begin(), in.end(), block_) != in.end(); }
};

class Ground {
public:
    Ground(const LandscapeSettings& settings, int lowest, std::vector<Rocks> rocks, std::vector<Deposit> deposits, std::vector<Ore> ores)
        : s_(settings), lowest_(lowest), rocks_(std::move(rocks)), deposits_(std::move(deposits)), ores_(std::move(ores)) {}

    [[nodiscard]] bool empty() const { return rocks_.empty() && deposits_.empty() && ores_.empty(); }
    [[nodiscard]] const std::vector<Ore>& ores() const { return ores_; }
    [[nodiscard]] bool anySign() const {
        return std::any_of(ores_.begin(), ores_.end(), [](const Ore& ore) { return ore.sign != air; });
    }

    // The rocks of one column, from the top down. Each goes down to and with its height.
    struct Layer {
        int low = 0;
        BlockId block = air;
    };
    // Which region a place is in is looked up often, and costs more than remembering it.
    using Regions = std::map<std::tuple<std::size_t, int, int>, BlockId>;
    // What a layer is in one column. Near a border part of it is the rock from the other side, so that seams slope.
    struct Mix {
        BlockId upper = air, lower = air;
        double share = 1; // of the upper one
    };
    [[nodiscard]] std::vector<Layer> layers(int x, int z, int top, std::size_t biome, Regions& known) const {
        std::vector<Layer> made;
        if (rocks_.empty()) return made;
        const int bottom = lowest_;
        std::vector<Layer> upwards; // from the core
        int floor = lowest_ + s_.coreDepth, now = top - 1 - s_.topsoil;
        for (std::size_t i = rocks_.size(); i-- > 0;) {
            const Rocks& one = rocks_[i];
            if (!one.fromCore || !isHere(one, biome)) continue;
            const int thick = thickness(one, i, x, z);
            if (thick < 1) continue;
            const Mix mix = rockOf(one, i, x, z, known);
            const int low = upwards.empty() ? bottom : floor + 1, split = floor + thick - static_cast<int>(std::lround(thick * mix.share)) + 1;
            if (split > low) upwards.push_back({low, mix.lower});
            if (split <= floor + thick) upwards.push_back({std::max(split, low), mix.upper});
            floor += thick;
        }
        for (std::size_t i = 0; i < rocks_.size() && now > floor; ++i) {
            const Rocks& one = rocks_[i];
            if (one.fromCore || !isHere(one, biome)) continue;
            const int thick = one.thickest <= 0 ? now - floor : thickness(one, i, x, z);
            if (thick < 1) continue;
            const Mix mix = rockOf(one, i, x, z, known);
            const int next = std::max(now - thick, floor), split = now - static_cast<int>(std::lround((now - next) * mix.share)) + 1;
            if (split <= now) made.push_back({split, mix.upper});
            if (split > next + 1) made.push_back({next + 1, mix.lower});
            now = next;
        }
        // Without a layer that takes the rest, the usual deep block does.
        if (now > floor) made.push_back({floor + 1, s_.deep});
        made.insert(made.end(), upwards.rbegin(), upwards.rend());
        if (!made.empty()) made.back().low = bottom;
        return made;
    }
    [[nodiscard]] static BlockId rockAt(const std::vector<Layer>& layers, int y, BlockId otherwise) {
        for (const auto& layer : layers) {
            if (y >= layer.low) return layer.block;
        }
        return otherwise;
    }

    // Something in a column between two heights, that takes the place of other blocks.
    struct Patch {
        std::size_t deposit = 0;
        int low = 0, high = 0;
    };
    // Calls add with x, z and the patch for each column of a square that has one. here tells the biome and the
    // first rock at a place.
    template <typename Here, typename Top, typename Add> void patches(int fromX, int fromZ, int toX, int toZ, const Here& here, const Top& top, const Add& add) const {
        for (std::size_t i = 0; i < deposits_.size(); ++i) {
            const Deposit& one = deposits_[i];
            const auto what = 1100001 + 7 * static_cast<std::uint32_t>(i);
            const int reach = static_cast<int>(std::ceil(one.size));
            for (int cx = cellOf(fromX - reach, one.every); cx <= cellOf(toX + reach, one.every); ++cx) {
                for (int cz = s_.flat ? 0 : cellOf(fromZ - reach, one.every); cz <= (s_.flat ? 0 : cellOf(toZ + reach, one.every)); ++cz) {
                    if (chance(s_.seed, cx, cz, what) >= one.chance) continue;
                    const int mx = cx * one.every + static_cast<int>(chance(s_.seed, cx, cz, what + 1) * one.every);
                    const int mz = s_.flat ? 0 : cz * one.every + static_cast<int>(chance(s_.seed, cx, cz, what + 2) * one.every);
                    if (mx < fromX - reach || mx > toX + reach || mz < fromZ - reach || mz > toZ + reach) continue;
                    const auto [biome, rock] = here(mx, mz);
                    if (!one.biomes.empty() && std::find(one.biomes.begin(), one.biomes.end(), biome) == one.biomes.end()) continue;
                    if (!one.over.empty() && std::find(one.over.begin(), one.over.end(), rock) == one.over.end()) continue;
                    const double wide = one.size * (0.6 + 0.4 * chance(s_.seed, cx, cz, what + 3));
                    for (int x = std::max(fromX, mx - reach); x <= std::min(toX, mx + reach); ++x) {
                        for (int z = std::max(fromZ, mz - reach); z <= std::min(toZ, mz + reach); ++z) {
                            const double away = std::hypot(x - mx, z - mz) / (wide * (0.75 + 0.25 * wave(what + 4, x / 3.0, z / 3.0)));
                            if (away >= 1) continue;
                            const int thick = std::max(static_cast<int>(std::lround(one.thick * std::sqrt(1 - away * away))), 1), high = top(x, z) - 1 - one.below;
                            add(x, z, Patch{i, high - thick + 1, high});
                        }
                    }
                }
            }
        }
    }
    void put(const Patch& patch, int lowY, std::span<BlockId, chunkSize> blocks) const {
        const Deposit& one = deposits_[patch.deposit];
        for (int y = std::max(patch.low, lowY); y <= std::min(patch.high, lowY + chunkSize - 1); ++y) {
            BlockId& block = blocks[static_cast<std::size_t>(y - lowY)];
            if (block != air && block != s_.core && (one.in.empty() || std::find(one.in.begin(), one.in.end(), block) != one.in.end())) block = one.block;
        }
    }

    // Each cube of 'every' blocks can have one lump, with its middle anywhere inside.
    struct Lump {
        std::size_t ore = 0;
        int x = 0, y = 0, z = 0;
    };
    // Calls each for all lumps that can reach into a square, between the heights where they can be.
    template <typename Each> void lumps(int fromX, int fromZ, int toX, int toZ, int lowTop, int highTop, const Each& each) const {
        for (std::size_t i = 0; i < ores_.size(); ++i) {
            const Ore& ore = ores_[i];
            const auto what = whatOf(i);
            const int wide = std::max(static_cast<int>(std::ceil(ore.size)), ore.sign == air ? 0 : signReach), tall = static_cast<int>(std::ceil(ore.thick));
            const int low = std::max(lowest_, static_cast<int>(std::floor(lowTop - std::min(ore.to, 1e6)))) - tall, high = static_cast<int>(std::ceil(highTop - ore.from)) + tall;
            for (int cy = cellOf(low, ore.every); cy <= cellOf(high, ore.every); ++cy) {
                const std::uint32_t seed = s_.seed + 2654435761u * static_cast<std::uint32_t>(cy);
                for (int cx = cellOf(fromX - wide, ore.every); cx <= cellOf(toX + wide, ore.every); ++cx) {
                    for (int cz = s_.flat ? 0 : cellOf(fromZ - wide, ore.every); cz <= (s_.flat ? 0 : cellOf(toZ + wide, ore.every)); ++cz) {
                        if (chance(seed, cx, cz, what) >= ore.chance) continue;
                        const auto along = [&](int cell, std::uint32_t way) { return cell * ore.every + static_cast<int>(chance(seed, cx, cz, what + way) * ore.every); };
                        const Lump lump{i, along(cx, 1), along(cy, 2), s_.flat ? 0 : along(cz, 3)};
                        if (lump.x < fromX - wide || lump.x > toX + wide || lump.z < fromZ - wide || lump.z > toZ + wide) continue;
                        each(lump);
                    }
                }
            }
        }
    }
    [[nodiscard]] bool reaches(const Lump& lump, int x, int z) const {
        const double size = ores_[lump.ore].size;
        return (x - lump.x) * (x - lump.x) + (z - lump.z) * (z - lump.z) <= size * size;
    }
    void put(const Lump& lump, int x, int z, int top, int lowY, std::span<BlockId, chunkSize> blocks) const {
        const Ore& ore = ores_[lump.ore];
        const int tall = static_cast<int>(std::ceil(ore.thick)), flat = (x - lump.x) * (x - lump.x) + (z - lump.z) * (z - lump.z);
        for (int y = std::max(lump.y - tall, lowY); y <= std::min(lump.y + tall, lowY + chunkSize - 1); ++y) {
            BlockId& block = blocks[static_cast<std::size_t>(y - lowY)];
            if (block == air || !ore.isIn(block) || top - y < ore.from || top - y > ore.to) continue;
            // Rough at the outside, and always there in the middle.
            const double up = (y - lump.y) * ore.size / ore.thick, away = std::sqrt(flat + up * up);
            if (away <= ore.size * (0.5 + 0.5 * chance(s_.seed + static_cast<std::uint32_t>(y), x, z, whatOf(lump.ore) + 4))) block = ore.heart != air && away <= ore.size * heartOfLump ? ore.heart : ore.block;
        }
    }
    // Where the sign of a lump lies: near it, but not always right above.
    [[nodiscard]] std::pair<int, int> signOf(const Lump& lump) const {
        const auto off = [&](std::uint32_t way) { return static_cast<int>(chance(s_.seed + static_cast<std::uint32_t>(lump.y), lump.x, lump.z, whatOf(lump.ore) + way) * (2 * signReach + 1)) - signReach; };
        return {lump.x + off(7), s_.flat ? 0 : lump.z + off(8)};
    }

private:
    static constexpr int signReach = 2;

    [[nodiscard]] static std::uint32_t whatOf(std::size_t ore) { return 700001 + 5 * static_cast<std::uint32_t>(ore); }
    [[nodiscard]] static bool isHere(const Rocks& one, std::size_t biome) {
        return one.biomes.empty() || std::find(one.biomes.begin(), one.biomes.end(), biome) != one.biomes.end();
    }
    [[nodiscard]] int thickness(const Rocks& one, std::size_t number, int x, int z) const {
        if (one.thickest <= one.thinnest) return static_cast<int>(std::lround(one.thickest));
        const auto what = 1000001 + 11 * static_cast<std::uint32_t>(number);
        // Wide waves with small ones on top. Stretched, because waves are seldom at their ends.
        const double size = std::max(one.region / 3.0, 8.0), high = 0.8 * wave(what, x / size, z / size) + 0.2 * wave(what + 1, x * 5 / size, z * 5 / size);
        return static_cast<int>(std::lround(one.thinnest + (one.thickest - one.thinnest) * std::clamp((high - 0.2) / 0.6, 0.0, 1.0)));
    }
    [[nodiscard]] Mix rockOf(const Rocks& one, std::size_t number, int x, int z, Regions& known) const {
        if (one.pool.size() == 1) return {one.pool.front(), one.pool.front()};
        const auto what = 1000001 + 11 * static_cast<std::uint32_t>(number);
        const double size = one.region, bend = size * raggedBorders;
        const double wx = x + bend * (wave(what + 2, x * 4 / size, z * 4 / size) - 0.5) + 4 * (wave(what + 3, x / 5.0, z / 5.0) - 0.5);
        const double wz = s_.flat ? 0 : z + bend * (wave(what + 4, x * 4 / size, z * 4 / size) - 0.5) + 4 * (wave(what + 5, x / 5.0, z / 5.0) - 0.5);
        const int cx = static_cast<int>(std::floor(wx / size)), cz = s_.flat ? 0 : static_cast<int>(std::floor(wz / size));
        double nearest = 1e30, second = 1e30;
        std::pair<int, int> best{cx, cz}, other = best;
        for (int ax = cx - 1; ax <= cx + 1; ++ax) {
            for (int az = s_.flat ? 0 : cz - 1; az <= (s_.flat ? 0 : cz + 1); ++az) {
                const double px = (ax + chance(s_.seed, ax, az, what + 6)) * size - wx, pz = s_.flat ? 0 : (az + chance(s_.seed, ax, az, what + 7)) * size - wz;
                const double away = std::hypot(px, pz);
                if (away < nearest) {
                    second = std::exchange(nearest, away);
                    other = std::exchange(best, {ax, az});
                } else if (away < second) {
                    second = away;
                    other = {ax, az};
                }
            }
        }
        const auto rock = [&](const std::pair<int, int>& cell) {
            const auto [found, isNew] = known.try_emplace({number, cell.first, cell.second}, air);
            if (isNew) found->second = one.pool[Rotation(s_.seed, what + 8, one.pool.size(), s_.flat).at(cell.first, cell.second)];
            return found->second;
        };
        const BlockId own = rock(best);
        const double seam = std::min(size * seamWidth, static_cast<double>(widestSeam)), toBorder = (second - nearest) / 2;
        if (toBorder >= seam) return {own, own};
        // Half and half at the border itself, on both sides of it.
        const double share = 0.5 + 0.5 * toBorder / seam;
        return best < other ? Mix{own, rock(other), share} : Mix{rock(other), own, 1 - share};
    }
    // Smooth from 0 to 1.
    [[nodiscard]] double wave(std::uint32_t what, double x, double z) const {
        if (s_.flat) z = 0;
        const int ix = static_cast<int>(std::floor(x)), iz = static_cast<int>(std::floor(z));
        const auto ease = [](double t) { return t * t * (3 - 2 * t); };
        const double tx = ease(x - ix), tz = ease(z - iz);
        const auto along = [&](int dz) {
            const double a = chance(s_.seed, ix, iz + dz, what), b = chance(s_.seed, ix + 1, iz + dz, what);
            return a + (b - a) * tx;
        };
        return along(0) * (1 - tz) + along(1) * tz;
    }

    LandscapeSettings s_;
    int lowest_;
    std::vector<Rocks> rocks_;
    std::vector<Deposit> deposits_;
    std::vector<Ore> ores_;
};

} // namespace accursed
