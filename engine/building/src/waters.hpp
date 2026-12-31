// Made by AI
#pragma once

// Oceans, the islands in them, lakes and rivers. All of them have the same level, so that rivers run out into the sea. The land goes down to them
// in a valley, and is never lower than the water beside it, so that nothing runs out. Where they are only depends on
// the seed, and the parts of saved worlds where players were stay dry land.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include "accursed/blocks/block_grid.hpp"
#include "climate.hpp"

namespace accursed {

// ---- Numbers worth changing ----
constexpr int shoreStep = 8;           // meters between the places where it is worked out, and even in between
constexpr double shoreRagged = 26;     // meters that shores go in and out
constexpr double dryAround = 130;      // meters around the start and around older parts where land is as it was before
constexpr double beachRises = 0.07;    // meters that a beach goes up with each meter
constexpr std::size_t mostWaters = 8;  // kinds of them in one landscape

struct WaterKind {
    std::string name;
    bool ocean = false;                // or a lake, which is a small one
    bool lake = false, island = false; // an island is land where an ocean would be
    double share = 0.3;                // of the world that is this ocean
    double size = 1800;                // meters from one to the next
    double width = 14;                 // of a river
    int depth = 4;                     // at the deepest
    double slope = 90;                 // meters from the shore of an ocean to where it is that deep
    double valley = 70;                // meters from the shore to where the land is as usual
    double beach = 0;                  // meters of that are a beach
    double away = 40;                  // meters that an island is from other land at least
    double height = 14;                // and how high it gets
    std::vector<std::size_t> biomes, beaches; // for the water and the beach, of any climate
};

struct WaterRules {
    BlockId fluid = air, ice = air;
    int level = 0;                     // the height of the water's top
    double freezes = -2;               // degrees below which there is ice on it
    int since = 0;                     // the version of the landscape that has them
};

class Waters {
public:
    using Noise = double (*)(std::uint32_t seed, std::uint32_t what, double x, double z);

    Waters(const LandscapeSettings& settings, WaterRules rules, std::vector<WaterKind> kinds, Noise noise, double (*above)(double share))
        : s_(settings), rules_(rules), kinds_(std::move(kinds)), noise_(noise) {
        for (const auto& kind : kinds_) {
            from_.push_back(kind.ocean || kind.island ? above(kind.share) : 0.5);
            if (kind.island) continue;
            valley_ = std::max(valley_, kind.valley);
            furthest_ = std::max(furthest_, kind.ocean ? kind.slope : kind.width);
        }
    }

    [[nodiscard]] bool empty() const { return kinds_.empty(); }
    [[nodiscard]] int highestIsland() const {
        double most = 0;
        for (const auto& kind : kinds_) most = std::max(most, kind.island ? kind.height * 1.4 : 0.0);
        return static_cast<int>(std::ceil(most));
    }
    [[nodiscard]] const WaterRules& rules() const { return rules_; }
    [[nodiscard]] const std::vector<WaterKind>& kinds() const { return kinds_; }

    // Every kind in a square of chunkSize meters. Each number is in meters: how far a place is into the water, or
    // below 0 how far it is from it.
    struct Square {
        static constexpr int wide = chunkSize / shoreStep + 3; // one step more on each side
        std::vector<std::array<double, wide * wide>> across; // to the middle of a river, or into an ocean
        std::array<double, wide * wide> most{};              // none is further in than this
        bool reaches = false;                                // whether any changes the land here
    };
    [[nodiscard]] Square square(int fromX, int fromZ) const {
        Square made;
        constexpr int wide = Square::wide, more = wide + 2;
        made.most = allowed(fromX, fromZ);
        made.across.resize(kinds_.size());
        for (std::size_t k = 0; k < kinds_.size(); ++k) {
            std::array<double, more * more> level{};
            for (int i = 0; i < more; ++i) {
                for (int j = 0; j < more; ++j) level[static_cast<std::size_t>(i * more + j)] = here(k, fromX + (i - 2) * shoreStep, fromZ + (j - 2) * shoreStep) - from_[k];
            }
            const auto at = [&](int i, int j) { return level[static_cast<std::size_t>((i + 1) * more + j + 1)]; };
            for (int i = 0; i < wide; ++i) {
                for (int j = 0; j < wide; ++j) {
                    // How far it is to where the number is 0, from how fast it changes.
                    const double steep = std::hypot(at(i + 1, j) - at(i - 1, j), at(i, j + 1) - at(i, j - 1)) / (2 * shoreStep);
                    made.across[k][static_cast<std::size_t>(i * wide + j)] = at(i, j) / std::max(steep, 0.5 / kinds_[k].size);
                    made.reaches = made.reaches || (!kinds_[k].island && into(made, k, static_cast<std::size_t>(i * wide + j)) > -kinds_[k].valley - 2 * shoreStep);
                }
            }
        }
        return made;
    }
    // How far one place of a square is into each kind. It can be a little outside of the square.
    using Into = std::array<double, mostWaters>;
    [[nodiscard]] Into in(const Square& square, int dx, int dz) const {
        dx += shoreStep;
        dz += shoreStep;
        const auto between = [&](const auto& all) {
            const int i = dx / shoreStep, j = dz / shoreStep;
            const double u = static_cast<double>(dx % shoreStep) / shoreStep, v = static_cast<double>(dz % shoreStep) / shoreStep;
            const auto at = [&](int a, int b) { return all[static_cast<std::size_t>(a * Square::wide + b)]; };
            return (at(i, j) * (1 - u) + at(i + 1, j) * u) * (1 - v) + (at(i, j + 1) * (1 - u) + at(i + 1, j + 1) * u) * v;
        };
        Into made;
        made.fill(-1e9);
        const double most = between(square.most);
        for (std::size_t k = 0; k < kinds_.size(); ++k) made[k] = inside(k, between(square.across[k]), most);
        double sea = -1e9, land = -1e9;
        for (std::size_t k = 0; k < kinds_.size(); ++k) {
            if (kinds_[k].ocean && !kinds_[k].lake) sea = std::max(sea, made[k]);
        }
        for (std::size_t k = 0; k < kinds_.size(); ++k) {
            if (kinds_[k].island) land = std::max(land, made[k] = std::min(made[k], sea - kinds_[k].away));
        }
        // The shore of an island is one of the ocean as well.
        for (std::size_t k = 0; k < kinds_.size(); ++k) {
            if (!kinds_[k].island) made[k] = std::min(made[k], -land);
        }
        return made;
    }
    // Whether a place with these numbers is in the water.
    [[nodiscard]] bool wet(const Into& in) const {
        for (std::size_t k = 0; k < kinds_.size(); ++k) {
            if (!kinds_[k].island && in[k] > 0) return true;
        }
        return false;
    }

    // How high the ground is, when it would be at 'usual' without them. in has a number for each kind.
    [[nodiscard]] double height(double usual, const Into& in, int x, int z) const {
        const auto ease = [](double t) {
            t = std::clamp(t, 0.0, 1.0);
            return t * t * (3 - 2 * t);
        };
        for (std::size_t k = 0; k < kinds_.size(); ++k) {
            // What the ground would be without the ocean does not matter on an island.
            if (kinds_[k].island && in[k] > 0) usual = rules_.level + 2 + kinds_[k].height * ease(in[k] / 60) * (0.35 + noise_(s_.seed, 4603, x / 38.0, z / 38.0));
        }
        double floor = std::numeric_limits<double>::infinity(), land = usual;
        for (std::size_t k = 0; k < kinds_.size(); ++k) {
            const WaterKind& kind = kinds_[k];
            if (kind.island) continue;
            if (in[k] > 0) {
                const double part = ease(kind.ocean ? in[k] / kind.slope : in[k] / (kind.width / 2) * 1.5);
                const double bumps = kind.ocean ? part * kind.depth * 0.3 * (2 * noise_(s_.seed, 4601, x / 34.0, z / 34.0) - 1) : 0;
                floor = std::min(floor, rules_.level - 1 - (kind.depth - 1) * part + bumps);
            } else if (-in[k] < kind.valley) {
                const double bank = rules_.level + 1 + std::min(-in[k], kind.beach) * beachRises;
                const double part = ease((-in[k] - kind.beach) / (kind.valley - kind.beach));
                land = bank * (1 - part) + land * part;
            }
        }
        return floor < 1e9 ? std::min(floor, rules_.level - 1.0) : land;
    }

private:
    [[nodiscard]] double inside(std::size_t kind, double across, double most) const { return std::min(kinds_[kind].ocean || kinds_[kind].island ? across : kinds_[kind].width / 2 - std::abs(across), most); }
    [[nodiscard]] double into(const Square& square, std::size_t kind, std::size_t at) const { return inside(kind, square.across[kind][at], square.most[at]); }

    // The number that makes the shapes, from 0 to 1.
    [[nodiscard]] double here(std::size_t which, double x, double z) const {
        const auto what = static_cast<std::uint32_t>(4610 + which * 8);
        const double aside = noise_(s_.seed, what, x / 70, z / 70) - 0.5, along = noise_(s_.seed, what + 1, x / 70, z / 70) - 0.5;
        const double size = kinds_[which].size, px = (x + aside * 2 * shoreRagged) / size, pz = (z + along * 2 * shoreRagged) / size;
        return 0.85 * noise_(s_.seed, what + 2, px, pz) + 0.15 * noise_(s_.seed, what + 3, px * 3.1, pz * 3.1);
    }
    [[nodiscard]] std::array<double, Square::wide * Square::wide> allowed(int fromX, int fromZ) const {
        std::array<double, Square::wide * Square::wide> all{};
        const double dry = valley_ + dryAround, enough = dry + furthest_;
        const int step = LandscapeSettings::partSize, reach = static_cast<int>(std::ceil(enough / step)), px = cellOf(fromX, step), pz = cellOf(fromZ, step);
        std::vector<std::pair<int, int>> old;
        for (int i = -reach; s_.older && i <= reach + 1; ++i) {
            for (int j = -reach; j <= reach + 1; ++j) {
                if (s_.versionAt((px + i) * step, (pz + j) * step) < rules_.since) old.emplace_back((px + i) * step, (pz + j) * step);
            }
        }
        for (int i = 0; i < Square::wide; ++i) {
            for (int j = 0; j < Square::wide; ++j) {
                const double x = fromX + (i - 1) * shoreStep, z = fromZ + (j - 1) * shoreStep;
                double nearest = std::hypot(x, z);
                for (const auto& [ox, oz] : old) nearest = std::min(nearest, std::hypot(std::max({ox - x, 0.0, x - ox - step}), std::max({oz - z, 0.0, z - oz - step})));
                all[static_cast<std::size_t>(i * Square::wide + j)] = nearest - dry;
            }
        }
        return all;
    }

    LandscapeSettings s_;
    WaterRules rules_;
    std::vector<WaterKind> kinds_;
    Noise noise_;
    std::vector<double> from_;
    double valley_ = 0, furthest_ = 0;
};

} // namespace accursed
