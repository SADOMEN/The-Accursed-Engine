// Made by AI
#pragma once

// Rare parts of the land with a biome of their own, such as a high plain where the storms never end. Where they are
// only depends on the seed. Each has a square of the world for itself.

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <vector>

#include "accursed/blocks/block_grid.hpp"
#include "softly.hpp"

namespace accursed {

// ---- Numbers worth changing ----
constexpr double rareRagged = 0.22;   // the part of its radius that its edge goes in and out
constexpr double rareWave = 38;       // meters from one bay in the edge to the next
constexpr double rareSlope = 0.35;    // the part of its radius from the edge to where it is as high as it gets
constexpr double rareCrags = 26;      // meters from one of its rocks to the next
constexpr int rareFromStart = 260;    // meters from the middle of the world to the edge of the first one

struct RareKind {
    std::string name, scene;
    double every = 2400, chance = 0.5; // meters from one to the next, and how likely each is
    int radius = 150;
    double height = 0, crags = 0;      // meters that it is higher than the land around it, and how high its rocks are
    std::size_t biome = 0;
    int since = 0;                     // the version of the landscape that has it
};

class Rares {
public:
    Rares(const LandscapeSettings& settings, std::vector<RareKind> kinds) : s_(settings), kinds_(std::move(kinds)) {}

    struct Here {
        const RareKind* kind = nullptr;
        double in = 0; // from 0 at its edge to 1 in the middle
    };
    [[nodiscard]] bool empty() const { return kinds_.empty(); }
    [[nodiscard]] double highest() const {
        double most = 0;
        for (const auto& kind : kinds_) most = std::max(most, std::max(kind.height, 0.0) + kind.crags);
        return most;
    }
    [[nodiscard]] std::optional<Here> at(int x, int z) const {
        for (std::size_t i = 0; i < kinds_.size(); ++i) {
            const RareKind& kind = kinds_[i];
            const int wide = static_cast<int>(kind.every);
            const auto one = inCell(i, cellOf(x, wide), s_.flat ? 0 : cellOf(z, wide));
            if (!one) continue;
            const double away = std::hypot(x - one->first, z - one->second);
            if (away >= kind.radius) continue;
            const double edge = kind.radius * (1 - rareRagged * softly(s_.seed, 4701, x / rareWave, z / rareWave));
            if (away < edge) return Here{&kind, 1 - away / edge};
        }
        return std::nullopt;
    }
    // How high the ground is with it, when it would be at 'usual' without.
    [[nodiscard]] double height(double usual, int x, int z) const {
        const auto here = at(x, z);
        if (!here) return usual;
        const double part = std::min(here->in / rareSlope, 1.0), level = part * part * (3 - 2 * part);
        const double rock = std::max(softly(s_.seed, 4702, x / rareCrags, s_.flat ? 0 : z / rareCrags) - 0.6, 0.0) / 0.4;
        return usual + (here->kind->height + here->kind->crags * rock * rock) * level;
    }

private:
    [[nodiscard]] std::optional<std::pair<int, int>> inCell(std::size_t which, int cx, int cz) const {
        const std::scoped_lock lock(lock_);
        const auto [found, isNew] = known_.try_emplace({which, cx, cz});
        if (isNew) found->second = make(kinds_[which], numberOf(kinds_[which].name), cx, cz);
        return found->second;
    }
    // Follows from its name, so that others can come before it later.
    [[nodiscard]] static std::uint32_t numberOf(const std::string& name) {
        std::uint32_t number = 2166136261u;
        for (const char letter : name) number = (number ^ static_cast<unsigned char>(letter)) * 16777619u;
        return 5000000 + number % 1000000 * 4;
    }
    [[nodiscard]] std::optional<std::pair<int, int>> make(const RareKind& kind, std::uint32_t what, int cx, int cz) const {
        if (chance(s_.seed, cx, cz, what) >= kind.chance) return std::nullopt;
        const double room = kind.every - 2 * kind.radius;
        const int x = static_cast<int>(cx * kind.every + kind.radius + chance(s_.seed, cx, cz, what + 1) * room);
        const int z = s_.flat ? 0 : static_cast<int>(cz * kind.every + kind.radius + chance(s_.seed, cx, cz, what + 2) * room);
        if (std::hypot(x, z) < kind.radius + rareFromStart) return std::nullopt;
        const int step = LandscapeSettings::partSize, far_ = kind.radius + step;
        for (int dx = -far_; dx <= far_; dx += step) {
            for (int dz = s_.flat ? 0 : -far_; dz <= (s_.flat ? 0 : far_); dz += step) {
                if (s_.versionAt(x + dx, z + dz) < kind.since) return std::nullopt;
            }
        }
        return std::pair{x, z};
    }

    LandscapeSettings s_;
    std::vector<RareKind> kinds_;
    mutable std::mutex lock_;
    mutable std::map<std::tuple<std::size_t, int, int>, std::optional<std::pair<int, int>>> known_;
};

} // namespace accursed
