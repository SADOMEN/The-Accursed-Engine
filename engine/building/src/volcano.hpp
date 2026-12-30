// Made by AI
#pragma once

// Volcanoes: a mountain with a crater full of lava, which makes the land around it warm. Where they are only depends
// on the seed. Each has a square of the world for itself, so only one of each kind matters to a place.

#include <algorithm>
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

namespace accursed {

// ---- Numbers worth changing ----
constexpr double craterFlat = 0.75;       // the part of a crater that is a lake
constexpr double volcanoCurve = 1.7;      // more is steeper at the top and flatter at the foot
constexpr int farFromStart = 120;         // meters from the middle of the world to where the first one can be felt

struct VolcanoKind {
    std::string name, scene;
    double every = 1600, chance = 0.6;    // meters from one to the next, and how likely each is
    int radius = 80, height = 60;
    int crater = 12, depth = 9;           // how far it is from its middle to its edge, and from there down to the lava
    double heat = 60, warms = 450;        // degrees in the middle, and meters to where nothing is left of it
    std::size_t biome = 0;                // that the mountain is, one of the landscape's
    BlockId lava = air, wall = air;
    int lavaDepth = 5;
    double pipe = 2;                      // meters from the middle that are lava down to the core, or 0 for none
    int since = 0;                        // the version of the landscape that has it. Nothing changes near older parts
};

class Volcanoes {
public:
    Volcanoes(const LandscapeSettings& settings, std::vector<VolcanoKind> kinds, std::shared_ptr<const Landscape> base)
        : s_(settings), kinds_(std::move(kinds)), base_(std::move(base)) {}

    struct One {
        const VolcanoKind* kind = nullptr;
        int x = 0, z = 0;
        int floor = 0; // the height of the lava's top
    };
    struct Here {
        One one;
        double away = 0; // meters from its middle
        [[nodiscard]] bool lake() const { return away <= one.kind->crater * craterFlat; }
        [[nodiscard]] bool inCrater() const { return away <= one.kind->crater + 1.5; }
        [[nodiscard]] bool onMountain() const { return away <= one.kind->radius; }
    };

    [[nodiscard]] bool empty() const { return kinds_.empty(); }
    [[nodiscard]] int highest() const {
        int most = 0;
        for (const auto& kind : kinds_) most = std::max(most, kind.height);
        return most;
    }

    // The nearest one that can be felt here.
    [[nodiscard]] std::optional<Here> at(int x, int z) const {
        std::optional<Here> best;
        for (std::size_t i = 0; i < kinds_.size(); ++i) {
            const One* one = inCell(i, cellOf(x, size(kinds_[i])), s_.flat ? 0 : cellOf(z, size(kinds_[i])));
            if (!one) continue;
            const double away = std::hypot(x - one->x, z - one->z);
            if (away < std::max<double>(kinds_[i].warms, kinds_[i].radius) && (!best || away < best->away)) best = Here{*one, away};
        }
        return best;
    }
    [[nodiscard]] double warmth(int x, int z) const {
        const auto here = at(x, z);
        if (!here || here->away >= here->one.kind->warms) return 0;
        const double part = 1 - here->away / here->one.kind->warms;
        return here->one.kind->heat * part * part * (3 - 2 * part);
    }
    // How high the ground is with it, when it would be at 'usual' without.
    [[nodiscard]] double height(double usual, int x, int z) const {
        const auto here = at(x, z);
        if (!here || !here->onMountain()) return usual;
        const VolcanoKind& kind = *here->one.kind;
        const double edge = here->one.floor + kind.depth, crater = kind.crater;
        if (here->away <= crater) {
            if (here->lake()) return here->one.floor;
            const double part = (here->away / crater - craterFlat) / (1 - craterFlat);
            return here->one.floor + std::max(1.0, kind.depth * part);
        }
        // Ridges and valleys run down its sides, and none of them cuts into the crater.
        const double down = (here->away - crater) / (kind.radius - crater), angle = std::atan2(z - here->one.z, x - here->one.x);
        const double ridges = (std::sin(angle * 5 + here->one.x) + 0.6 * std::sin(angle * 11 + here->one.z)) * 0.06 * std::min(down * 4, 1.0) * (1 - down);
        const double up = std::pow(1 - down, volcanoCurve) + ridges, level = std::min(1.0, 1.5 * (1 - down));
        const double smooth = level * level * (3 - 2 * level), foot = edge - kind.height;
        return usual * (1 - smooth) + foot * smooth + std::max(up, 0.0) * kind.height;
    }

    [[nodiscard]] std::vector<One> near(int x, int z, int within) const {
        std::vector<One> all;
        for (std::size_t i = 0; i < kinds_.size(); ++i) {
            const int wide = size(kinds_[i]);
            for (int cx = cellOf(x - within, wide); cx <= cellOf(x + within, wide); ++cx) {
                for (int cz = s_.flat ? 0 : cellOf(z - within, wide); cz <= (s_.flat ? 0 : cellOf(z + within, wide)); ++cz) {
                    const One* one = inCell(i, cx, cz);
                    if (one && std::hypot(one->x - x, one->z - z) <= within) all.push_back(*one);
                }
            }
        }
        std::sort(all.begin(), all.end(), [&](const One& a, const One& b) { return std::hypot(a.x - x, a.z - z) < std::hypot(b.x - x, b.z - z); });
        return all;
    }

private:
    [[nodiscard]] static int size(const VolcanoKind& kind) { return static_cast<int>(kind.every); }

    // Nothing of it reaches out of its square.
    [[nodiscard]] const One* inCell(std::size_t which, int cx, int cz) const {
        const std::scoped_lock lock(lock_);
        const auto [found, isNew] = known_.try_emplace({which, cx, cz});
        if (isNew) found->second = make(kinds_[which], static_cast<std::uint32_t>(7001 + which * 8), cx, cz);
        return found->second ? &*found->second : nullptr;
    }
    [[nodiscard]] std::optional<One> make(const VolcanoKind& kind, std::uint32_t what, int cx, int cz) const {
        if (chance(s_.seed, cx, cz, what) >= kind.chance) return std::nullopt;
        const double reach = std::max<double>(kind.warms, kind.radius), room = std::max(kind.every - 2 * reach, 0.0);
        One one{.kind = &kind};
        one.x = static_cast<int>(cx * kind.every + reach + chance(s_.seed, cx, cz, what + 1) * room);
        one.z = s_.flat ? 0 : static_cast<int>(cz * kind.every + reach + chance(s_.seed, cx, cz, what + 2) * room);
        if (std::hypot(one.x, one.z) < reach + farFromStart) return std::nullopt;
        const int step = LandscapeSettings::partSize, far_ = static_cast<int>(reach) + step;
        for (int dx = -far_; dx <= far_; dx += step) {
            for (int dz = s_.flat ? 0 : -far_; dz <= (s_.flat ? 0 : far_); dz += step) {
                if (s_.versionAt(one.x + dx, one.z + dz) < kind.since) return std::nullopt;
            }
        }
        one.floor = base_->surface(one.x, one.z) + kind.height - kind.depth;
        return one;
    }

    LandscapeSettings s_;
    std::vector<VolcanoKind> kinds_;
    std::shared_ptr<const Landscape> base_;
    mutable std::mutex lock_;
    mutable std::map<std::tuple<std::size_t, int, int>, std::optional<One>> known_; // never erased, so that pointers stay good
};

} // namespace accursed
