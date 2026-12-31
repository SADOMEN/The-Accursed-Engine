// Made by AI
#pragma once

// Which biome is where, and how high the ground is there. Biomes can have a land of their own, such as
// mountains or a plain, and neighbors go over into each other. Oceans, beaches and rivers have biomes too.
// Everything only depends on the seed and the place.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "accursed/blocks/block_grid.hpp"
#include "climate.hpp"
#include "rares.hpp"
#include "softly.hpp"
#include "volcano.hpp"
#include "waters.hpp"

namespace accursed {

// ---- Numbers worth changing ----
constexpr int blendStep = 8;      // meters between the places where the biomes around are looked at
constexpr int blendReach = 3;     // in those steps: how far one land goes over into the next
constexpr double raggedFoot = 14; // meters that the foot of a volcano goes in and out
constexpr int waterRoom = 24;     // blocks that the land around water can always go up
constexpr double cliffPart = 0.3; // of a step: how much of it is the cliff, and not the level part

// Above this height of softly is about this share of a world.
inline double softlyAbove(double share) {
    static const auto measured = [] {
        std::vector<double> all;
        for (int i = 0; i < 8192; ++i) all.push_back(softly(77, 3, chance(5, i, 0, 1) * 4096, chance(5, i, 0, 2) * 4096));
        std::sort(all.begin(), all.end(), std::greater<>());
        return all;
    }();
    return share <= 0 ? 2 : share >= 1 ? -1 : measured[static_cast<std::size_t>(share * static_cast<double>(measured.size() - 1))];
}

// How the ground of a biome differs from the hills of the landscape.
struct LandShape {
    double height = 0, hills = 1;         // meters higher, and how much of the usual hills is left
    double bumps = 0, bumpWidth = 24;     // more hills on top, up and down
    double peaks = 0, peakWidth = 80;     // sharp ridges, only up
    double steps = 0;                     // level parts with cliffs of this height between them
    bool operator==(const LandShape&) const = default;
    [[nodiscard]] double highest() const { return std::max(height, 0.0) + std::abs(bumps) + std::max(peaks, 0.0) + std::max(steps, 0.0); }
    [[nodiscard]] double lowest() const { return std::min(height, 0.0) - std::abs(bumps); }
};

// The same, for one landscape, with the numbers of its blocks.
struct Biome {
    std::string name;
    BlockId surface = air, under = air; // or air to leave it
    std::optional<std::size_t> climate; // in climateNames
    LandShape land;
    BlockId pond = air;                 // a fluid that lies in level places, or air
    double pondShare = 0.2;
    int pondDepth = 1;
    std::vector<std::string> groups;
    bool ofWater = false;               // it is only there with an [ocean], [river] or [rare]
};

class Land {
public:
    Land(std::shared_ptr<const Landscape> base, const LandscapeSettings& settings, std::vector<Biome> biomes, double biomeSize, std::shared_ptr<const Climate> climate, std::shared_ptr<const Volcanoes> volcanoes, std::shared_ptr<const Rares> rares, std::shared_ptr<const Waters> waters)
        : base_(std::move(base)), s_(settings), biomes_(std::move(biomes)), biomeSize_(biomeSize), climate_(std::move(climate)), volcanoes_(std::move(volcanoes)), rares_(std::move(rares)), waters_(std::move(waters)) {
        zones_.resize(climateNames.size());
        for (std::size_t i = 0; i < biomes_.size(); ++i) {
            if (biomes_[i].climate && !biomes_[i].ofWater) zones_[*biomes_[i].climate].push_back(i);
            if (!biomes_[i].ofWater) dry_.push_back(i);
            shaped_ = shaped_ || biomes_[i].land != LandShape{};
            above_ = std::max(above_, static_cast<int>(std::ceil(biomes_[i].land.highest())));
        }
        if (!volcanoes_->empty()) {
            shaped_ = true;
            above_ += volcanoes_->highest() + 1;
        }
        if (!rares_->empty()) {
            shaped_ = true;
            above_ += static_cast<int>(std::ceil(rares_->highest()));
        }
        if (!waters_->empty()) {
            shaped_ = true;
            above_ = std::max(above_, waters_->rules().level + waterRoom + waters_->highestIsland() - base_->highest());
            for (const auto& kind : waters_->kinds()) {
                wet_.push_back(byClimate(kind.biomes));
                beaches_.push_back(byClimate(kind.beaches));
            }
        }
        inZones_ = !biomes_.empty() && biomes_.front().climate.has_value();
    }

    [[nodiscard]] const std::vector<Biome>& biomes() const { return biomes_; }
    [[nodiscard]] bool shaped() const { return shaped_; } // whether the ground is not where the landscape has it
    [[nodiscard]] int highest() const { return base_->highest() + above_; }

    struct Tile {
        static constexpr int wide = chunkSize;
        [[nodiscard]] static std::size_t slot(int x, int z) { return static_cast<std::size_t>((x - cellOf(x, wide) * wide) * wide + (z - cellOf(z, wide) * wide)); }
        std::array<int, wide * wide> tops{};
        std::array<std::size_t, wide * wide> biomes{};
        // How deep the water is there, in blocks. Next to water it is -1, and everywhere else 0.
        std::array<std::int16_t, wide * wide> water{};
    };
    [[nodiscard]] int water(int x, int z) const { return waters_->empty() ? 0 : tileAt(x, z)->water[Tile::slot(x, z)]; }
    [[nodiscard]] const Waters& waters() const { return *waters_; }
    [[nodiscard]] int surface(int x, int z) const { return biomes_.empty() ? base_->surface(x, z) : tileAt(x, z)->tops[Tile::slot(x, z)]; }
    [[nodiscard]] std::size_t biome(int x, int z) const { return biomes_.empty() ? 0 : tileAt(x, z)->biomes[Tile::slot(x, z)]; }

    // Every biome in the tile of a place and in this many tiles on all sides of it.
    [[nodiscard]] std::vector<std::size_t> biomesAround(int x, int z, int tiles) const {
        std::vector<std::size_t> all;
        const int deep = s_.flat ? 0 : tiles;
        for (int i = -tiles; i <= tiles; ++i) {
            for (int j = -deep; j <= deep; ++j) {
                const auto tile = tileAt(x + i * Tile::wide, z + j * Tile::wide);
                for (const std::size_t biome : tile->biomes) {
                    if (std::find(all.begin(), all.end(), biome) == all.end()) all.push_back(biome);
                }
            }
        }
        return all;
    }

    // The last ones are kept, because every place is asked for many times.
    [[nodiscard]] std::shared_ptr<const Tile> tileAt(int x, int z) const {
        const std::pair<int, int> at{cellOf(x, Tile::wide), cellOf(z, Tile::wide)};
        {
            const std::scoped_lock lock(lock_);
            if (last_.second && last_.first == at) return last_.second;
            if (const auto found = tiles_.find(at); found != tiles_.end()) {
                last_ = *found;
                return found->second;
            }
        }
        auto made = make(at.first * Tile::wide, at.second * Tile::wide);
        const std::scoped_lock lock(lock_);
        if (tiles_.size() >= most) tiles_.clear(); // those in use stay until nobody needs them
        return tiles_[at] = std::move(made);
    }

private:
    using Known = std::map<std::tuple<std::size_t, int, int>, std::size_t>; // the biome of a zone and a cell, for each list

    [[nodiscard]] std::shared_ptr<const Tile> make(int fromX, int fromZ) const {
        auto made = std::make_shared<Tile>();
        const int deep = s_.flat ? 1 : Tile::wide;
        Known known;
        for (int dx = 0; dx < Tile::wide; ++dx) {
            for (int dz = 0; dz < deep; ++dz) {
                const std::size_t slot = Tile::slot(fromX + dx, fromZ + dz);
                made->biomes[slot] = onTop(fromX + dx, fromZ + dz).value_or(find(fromX + dx, fromZ + dz, known, dry_, zones_, 0));
                if (!shaped_) made->tops[slot] = base_->surface(fromX + dx, fromZ + dz);
            }
        }
        std::optional<Waters::Square> square;
        if (!waters_->empty()) square = waters_->square(fromX, fromZ);
        if (square && !square->reaches) square.reset();
        if (shaped_) shape(*made, fromX, fromZ, deep, square, known);
        if (square) flood(*made, fromX, fromZ, *square, known);
        return made;
    }

    // Each biome around has a say in the height, and more of it the more there is of that biome.
    void shape(Tile& tile, int fromX, int fromZ, int deep, const std::optional<Waters::Square>& square, Known& known) const {
        constexpr int corners = Tile::wide / blendStep + 1, looks = corners + 2 * blendReach;
        std::vector<std::size_t> kinds; // the different lands around, by a biome that has them
        std::array<std::size_t, looks * looks> seen{};
        for (int i = 0; i < looks; ++i) {
            for (int j = 0; j < (s_.flat ? 1 : looks); ++j) {
                const std::size_t biome = find(fromX + (i - blendReach) * blendStep, s_.flat ? 0 : fromZ + (j - blendReach) * blendStep, known, dry_, zones_, 0);
                const auto same = std::find_if(kinds.begin(), kinds.end(), [&](std::size_t one) { return biomes_[one].land == biomes_[biome].land; });
                seen[static_cast<std::size_t>(i * looks + j)] = static_cast<std::size_t>(same - kinds.begin());
                if (same == kinds.end()) kinds.push_back(biome);
            }
        }
        std::vector<double> parts(kinds.size() * corners * corners, 0.0);
        for (int a = 0; a < corners && kinds.size() > 1; ++a) {
            for (int b = 0; b < (s_.flat ? 1 : corners); ++b) {
                double all = 0;
                double* own = &parts[static_cast<std::size_t>(a * corners + b) * kinds.size()];
                for (int i = -blendReach; i <= blendReach; ++i) {
                    for (int j = s_.flat ? 0 : -blendReach; j <= (s_.flat ? 0 : blendReach); ++j) {
                        const double away = (i * i + j * j) / ((blendReach + 0.5) * (blendReach + 0.5));
                        if (away >= 1) continue;
                        const double part = (1 - away) * (1 - away);
                        own[seen[static_cast<std::size_t>((a + blendReach + i) * looks + (s_.flat ? 0 : b + blendReach + j))]] += part;
                        all += part;
                    }
                }
                for (std::size_t k = 0; k < kinds.size(); ++k) own[k] /= all;
            }
        }
        std::array<double, Tile::wide * Tile::wide> heights{};
        for (int dx = 0; dx < Tile::wide; ++dx) {
            for (int dz = 0; dz < deep; ++dz) {
                const int x = fromX + dx, z = fromZ + dz, usual = base_->surface(x, z);
                double height = 0;
                if (kinds.size() == 1) height = heightOf(biomes_[kinds.front()].land, usual, x, z);
                else {
                    const int a = dx / blendStep, b = dz / blendStep;
                    const double u = static_cast<double>(dx % blendStep) / blendStep, v = static_cast<double>(dz % blendStep) / blendStep;
                    const auto at = [&](int i, int j, std::size_t k) { return parts[static_cast<std::size_t>(i * corners + j) * kinds.size() + k]; };
                    for (std::size_t k = 0; k < kinds.size(); ++k) {
                        const double front = at(a, b, k) * (1 - u) + at(a + 1, b, k) * u;
                        const double part = s_.flat ? front : front * (1 - v) + (at(a, b + 1, k) * (1 - u) + at(a + 1, b + 1, k) * u) * v;
                        if (part > 0) height += part * heightOf(biomes_[kinds[k]].land, usual, x, z);
                    }
                }
                heights[Tile::slot(x, z)] = height;
            }
        }
        for (int dx = 0; dx < Tile::wide; ++dx) {
            for (int dz = 0; dz < deep; ++dz) {
                const int x = fromX + dx, z = fromZ + dz;
                double height = rares_->height(heights[Tile::slot(x, z)], x, z);
                Waters::Into in{};
                if (square) {
                    in = waters_->in(*square, dx, dz);
                    height = waters_->height(height, in, x, z);
                }
                height = volcanoes_->height(height, x, z);
                int top = std::clamp(static_cast<int>(std::lround(height)), base_->lowest() + s_.coreDepth + s_.topsoil + 4, highest());
                if (square) {
                    const int level = waters_->rules().level;
                    std::int16_t& water = tile.water[Tile::slot(x, z)];
                    if (waters_->wet(in)) water = static_cast<std::int16_t>(std::max(level - top, 0));
                    else if (waters_->wet(waters_->in(*square, dx + 1, dz)) || waters_->wet(waters_->in(*square, dx - 1, dz)) || waters_->wet(waters_->in(*square, dx, dz + 1)) || waters_->wet(waters_->in(*square, dx, dz - 1))) {
                        // The bank is never lower than the water, so that it stays where it is.
                        water = -1;
                        top = std::max(top, level);
                    }
                }
                tile.tops[Tile::slot(x, z)] = top;
            }
        }
    }
    // The biomes of oceans, islands, beaches, lakes and rivers.
    void flood(Tile& tile, int fromX, int fromZ, const Waters::Square& square, Known& known) const {
        for (int dx = 0; dx < Tile::wide; ++dx) {
            for (int dz = 0; dz < Tile::wide; ++dz) {
                const int x = fromX + dx, z = fromZ + dz;
                if (onVolcano(x, z)) continue;
                const auto in = waters_->in(square, dx, dz);
                std::optional<std::size_t> of, beside, island;
                for (std::size_t k = 0; k < waters_->kinds().size(); ++k) {
                    const WaterKind& kind = waters_->kinds()[k];
                    if (kind.island) {
                        if (in[k] > 0) island = k;
                    } else if (in[k] > 0 && (!of || kind.ocean)) of = of && waters_->kinds()[*of].ocean ? of : std::optional(k);
                    else if (in[k] > -kind.beach * (0.55 + 0.45 * softly(s_.seed, 4602, x / 7.0, z / 7.0)) && !kind.beaches.empty()) beside = beside.value_or(k);
                }
                std::size_t& biome = tile.biomes[Tile::slot(x, z)];
                if (of) biome = find(x, z, known, waters_->kinds()[*of].biomes, wet_[*of], 1 + 2 * *of);
                else if (beside) biome = find(x, z, known, waters_->kinds()[*beside].beaches, beaches_[*beside], 2 + 2 * *beside);
                else if (island) biome = find(x, z, known, waters_->kinds()[*island].biomes, wet_[*island], 1 + 2 * *island);
            }
        }
    }
    // The ones of each climate, or all of them for a climate that has none.
    [[nodiscard]] std::vector<std::vector<std::size_t>> byClimate(const std::vector<std::size_t>& all) const {
        std::vector<std::vector<std::size_t>> made(climateNames.size());
        for (const std::size_t one : all) {
            if (biomes_[one].climate) made[*biomes_[one].climate].push_back(one);
        }
        for (auto& zone : made) {
            if (zone.empty()) zone = all;
        }
        return made;
    }
    // The biome of the mountain, whatever would be there without it.
    [[nodiscard]] std::optional<std::size_t> onVolcano(int x, int z) const {
        const auto here = volcanoes_->at(x, z);
        if (!here || here->away + raggedFoot * softly(s_.seed, 4501, x / 9.0, z / 9.0) > here->one.kind->radius) return std::nullopt;
        return here->one.kind->biome;
    }
    // The one of a volcano, or of a rare part of the land.
    [[nodiscard]] std::optional<std::size_t> onTop(int x, int z) const {
        if (const auto fire = onVolcano(x, z)) return fire;
        const auto rare = rares_->empty() ? std::nullopt : rares_->at(x, z);
        return rare ? std::optional(rare->kind->biome) : std::nullopt;
    }
    [[nodiscard]] double heightOf(const LandShape& land, int usual, int x, int z) const {
        double height = s_.ground + land.height + (usual - s_.ground) * land.hills;
        if (land.bumps != 0) height += land.bumps * (2 * softly(s_.seed, 4001, x / land.bumpWidth, s_.flat ? 0 : z / land.bumpWidth) - 1);
        if (land.peaks > 0) {
            const auto ridge = [&](std::uint32_t what, double wide) { return 1 - std::abs(2 * softly(s_.seed, what, x / wide, s_.flat ? 0 : z / wide) - 1); };
            const double high = 0.8 * ridge(4002, land.peakWidth) + 0.2 * ridge(4003, land.peakWidth / 3);
            height += land.peaks * high * high;
        }
        if (land.steps > 0) {
            const double step = height / land.steps, level = std::floor(step), rest = std::max((step - level - (1 - cliffPart)) / cliffPart, 0.0);
            height = land.steps * (level + rest * rest * (3 - 2 * rest));
        }
        return height;
    }

    // The world is split between places spread around it, each with a biome. When biomes have a
    // climate, the climate of each block decides which of them it can be.
    // It is one of the list 'all', or of the one in 'zones' for the climate. which is another number for each list.
    [[nodiscard]] std::size_t find(int x, int z, Known& known, const std::vector<std::size_t>& all, const std::vector<std::vector<std::size_t>>& zones, std::size_t which) const {
        const int size = static_cast<int>(biomeSize_), cx = cellOf(x, size), cz = cellOf(z, size);
        double nearest = 1e30;
        int bestX = cx, bestZ = cz;
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dz = s_.flat ? 0 : -1; dz <= (s_.flat ? 0 : 1); ++dz) {
                const int ax = cx + dx, az = cz + dz;
                const double px = (ax + chance(s_.seed, ax, az, 1001)) * size - x, pz = s_.flat ? 0 : (az + chance(s_.seed, ax, az, 1002)) * size - z;
                const double away = px * px + pz * pz;
                if (away >= nearest) continue;
                nearest = away;
                bestX = ax;
                bestZ = az;
            }
        }
        if (!inZones_) return all[std::min(static_cast<std::size_t>(chance(s_.seed, bestX, bestZ, 1003) * static_cast<double>(all.size())), all.size() - 1)];
        const std::size_t zone = climate_->zone(x, z);
        const auto [found, isNew] = known.try_emplace({which * climateNames.size() + zone, bestX, bestZ}, 0);
        if (isNew) found->second = zones[zone][Rotation(s_.seed, 3001 + static_cast<std::uint32_t>(which * 16 + zone), zones[zone].size(), s_.flat).at(bestX, bestZ)];
        return found->second;
    }

    std::shared_ptr<const Landscape> base_;
    LandscapeSettings s_;
    std::vector<Biome> biomes_;
    double biomeSize_;
    std::shared_ptr<const Climate> climate_;
    std::shared_ptr<const Volcanoes> volcanoes_;
    std::shared_ptr<const Rares> rares_;
    std::shared_ptr<const Waters> waters_;
    std::vector<std::size_t> dry_;                // the biomes of the land
    std::vector<std::vector<std::size_t>> zones_; // the same, for each climate
    std::vector<std::vector<std::vector<std::size_t>>> wet_, beaches_; // for each ocean or river, by climate
    bool inZones_ = false, shaped_ = false;
    int above_ = 0;
    static constexpr std::size_t most = 6000;
    mutable std::mutex lock_;
    mutable std::map<std::pair<int, int>, std::shared_ptr<const Tile>> tiles_;
    mutable std::pair<std::pair<int, int>, std::shared_ptr<const Tile>> last_;
};

} // namespace accursed
