// Made by AI
#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "accursed/blocks/block_grid.hpp"

namespace accursed {

// ---- Numbers worth changing ----
constexpr double coldest = -20, hottest = 40; // degrees Celsius at the usual height of the ground
constexpr double colderPerMeter = 0.5;        // going up from there

// From 0 to 1, always the same for the same place.
inline double chance(std::uint32_t seed, int x, int z, std::uint32_t what) {
    std::uint32_t h = seed * 0x9E3779B1u + what * 0x7F4A7C15u + 0x51ED270Bu;
    for (const int value : {x, z}) {
        h ^= static_cast<std::uint32_t>(value) * 0x85EBCA6Bu;
        h = (h ^ (h >> 15)) * 0xC2B2AE35u;
        h ^= h >> 13;
    }
    return h / 4294967296.0;
}
inline int cellOf(int value, int size) { return value >= 0 ? value / size : (value + 1) / size - 1; }

// A randomized rotation through a pool, for a world without edges. Cells are taken together in
// squares. In each square everything in the pool gets a turn, in a shuffled order, before anything
// gets a second one. It only depends on the place, so it does not matter which part is seen first.
class Rotation {
public:
    Rotation(std::uint32_t seed, std::uint32_t what, std::size_t size, bool flat)
        : seed_(seed), what_(what), size_(size), wide_(std::max(4, static_cast<int>(std::ceil(std::sqrt(static_cast<double>(size)))))), flat_(flat) {}

    // counts says whether a cell takes a turn at all. The cell itself has to.
    template <typename Counts> [[nodiscard]] std::size_t at(int x, int z, const Counts& counts) const {
        if (size_ < 2) return 0;
        const int along = flat_ ? wide_ * wide_ : wide_, squareX = cellOf(x, along), squareZ = flat_ ? 0 : cellOf(z, wide_);
        const int before = (x - squareX * along) + (flat_ ? 0 : (z - squareZ * wide_) * wide_);
        std::size_t turn = 0;
        for (int i = 0; i < before; ++i) turn += counts(squareX * along + i % along, flat_ ? 0 : squareZ * wide_ + i / along) ? 1 : 0;
        const std::size_t round = turn / size_, wanted = turn % size_;
        std::vector<std::size_t> order(size_);
        for (std::size_t i = 0; i < size_; ++i) order[i] = i;
        for (std::size_t i = 0; i <= wanted; ++i) {
            const auto left = static_cast<double>(size_ - i);
            const std::size_t other = i + static_cast<std::size_t>(chance(seed_, squareX, squareZ, what_ + static_cast<std::uint32_t>(round * size_ + i) * 65537u) * left);
            std::swap(order[i], order[std::min(other, size_ - 1)]);
        }
        return order[wanted];
    }
    [[nodiscard]] std::size_t at(int x, int z) const {
        return at(x, z, [](int, int) { return true; });
    }

private:
    std::uint32_t seed_, what_;
    std::size_t size_;
    int wide_;
    bool flat_;
};

// From the coldest to the hottest. Neighbors are never further apart than one step.
inline const std::array<std::string, 4> climateNames{"cold", "cool", "warm", "hot"};

// How warm it is everywhere: smooth from place to place, colder up high and hot at the core.
class Climate {
public:
    Climate(std::shared_ptr<const Landscape> land, const LandscapeSettings& settings, double size, double core)
        : land_(std::move(land)), seed_(settings.seed), ground_(settings.ground), flat_(settings.flat), size_(size), core_(core) {}

    // Which climate a place has does not depend on its height then.
    void useLevel() { level_ = true; }
    // The same everywhere above the ground, and no colder up high.
    void useOnly(double degrees) { only_ = degrees; }
    // The real heights, when they are not those of the landscape.
    void useHeights(std::function<int(int, int)> heights) { heights_ = std::move(heights); }

    // Degrees more in some places, such as around volcanoes. It makes nothing hotter than the hottest climate.
    void useWarmth(std::function<double(int, int)> warmth) { warmth_ = std::move(warmth); }

    // Moves the climate, always the same for the same seed, until the middle of the world has one of these.
    void startIn(const std::vector<std::size_t>& zones) {
        constexpr int tries = 500, around = 24;
        constexpr double step = 0.31; // of the size of a climate
        for (int i = 0; i < tries && !zones.empty(); ++i, shift_ += step) {
            bool good = true;
            for (const auto& [x, z] : {std::pair{0, 0}, {around, 0}, {-around, 0}, {0, around}, {0, -around}}) {
                good = good && std::find(zones.begin(), zones.end(), zone(x, flat_ ? 0 : z)) != zones.end();
            }
            if (good) return;
        }
    }

    // Which of climateNames the ground at a place has. Each covers about a quarter of a level world.
    [[nodiscard]] std::size_t zone(int x, int z) const {
        const double part = (warmed(atHeight(x, level_ ? ground_ : land_->surface(x, z), z), x, z) - coldest) / (hottest - coldest);
        return static_cast<std::size_t>(std::clamp(static_cast<int>(std::floor(part * 4)), 0, 3));
    }
    // In degrees Celsius.
    [[nodiscard]] double temperature(const BlockPlace& at) const {
        const int top = heights_ ? heights_(at.x, at.z) : land_->surface(at.x, at.z), low = land_->lowest();
        const double outside = only_ ? *only_ : warmed(atHeight(at.x, std::max(at.y, top), at.z), at.x, at.z);
        if (at.y >= top || top <= low) return outside;
        // Most of the heat is close to the core, so that mines near the surface stay cool.
        const double deep = std::clamp(static_cast<double>(top - at.y) / (top - low), 0.0, 1.0);
        return outside + (core_ - outside) * deep * deep * deep * deep;
    }

private:
    [[nodiscard]] double warmed(double degrees, int x, int z) const {
        return warmth_ && degrees < hottest ? std::min(degrees + warmth_(x, z), hottest) : degrees;
    }
    [[nodiscard]] double atHeight(int x, int y, int z) const {
        return coldest + (hottest - coldest) * share(wave(seed_, x / size_ + shift_, flat_ ? 0 : z / size_)) - colderPerMeter * std::max(y - ground_, 0);
    }
    // Smooth from 0 to 1.
    static double wave(std::uint32_t seed, double x, double z) {
        const int ix = static_cast<int>(std::floor(x)), iz = static_cast<int>(std::floor(z));
        const auto ease = [](double t) { return t * t * (3 - 2 * t); };
        const double tx = ease(x - ix), tz = ease(z - iz);
        const auto along = [&](int dz) {
            const double a = chance(seed, ix, iz + dz, 2001), b = chance(seed, ix + 1, iz + dz, 2001);
            return a + (b - a) * tx;
        };
        const double front = along(0);
        return tz == 0 ? front : front + (along(1) - front) * tz;
    }
    // Waves are in the middle more often than at their ends. This is how much of a world is below a
    // height of the wave, which makes every temperature as common as any other.
    [[nodiscard]] double share(double height) const {
        static const auto measured = [](bool flat) {
            std::array<double, 65> table{};
            std::vector<double> all;
            for (int i = 0; i < 16384; ++i) all.push_back(wave(77, chance(5, i, 0, 1) * 4096, flat ? 0 : chance(5, i, 0, 2) * 4096));
            std::sort(all.begin(), all.end());
            for (std::size_t i = 0; i < table.size(); ++i) table[i] = all[std::min(i * 256, all.size() - 1)];
            table.front() = 0;
            table.back() = 1;
            return table;
        };
        static const std::array<double, 65> line = measured(true), land = measured(false);
        const auto& table = flat_ ? line : land;
        const auto above = std::clamp<std::ptrdiff_t>(std::upper_bound(table.begin(), table.end(), height) - table.begin(), 1, 64);
        const double low = table[static_cast<std::size_t>(above - 1)], high = table[static_cast<std::size_t>(above)];
        return (static_cast<double>(above - 1) + (high > low ? std::clamp((height - low) / (high - low), 0.0, 1.0) : 0)) / 64;
    }

    std::shared_ptr<const Landscape> land_;
    std::uint32_t seed_;
    int ground_;
    bool flat_, level_ = false;
    std::optional<double> only_;
    double size_, core_, shift_ = 0;
    std::function<int(int, int)> heights_;
    std::function<double(int, int)> warmth_;
};

} // namespace accursed
