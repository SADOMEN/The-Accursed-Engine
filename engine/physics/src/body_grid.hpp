// Made by AI
#pragma once

// Keeps the bodies of a scene in cubes of space, so a body is only compared with those around it.
// Without it, every body would be compared with every other one.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include "accursed/physics/physics.hpp"

namespace accursed {

struct Moving {
    ObjectId id = 0;
    Body body;
    bool onGround = false;
    Vec3 before; // its velocity when the step began
    Vec3 at; // where it is. The scene hears about it at the end of an update

    // Only for the grid.
    std::array<std::int64_t, 3> low{}, high{};
    bool large = false, inGrid = false;
    mutable std::uint64_t seen = 0;
};

class BodyGrid {
public:
    // ---- Numbers worth changing ----
    static constexpr double cellSize = 2;     // meters. About the size of most bodies is best
    static constexpr double mostCells = 64;   // a body in more cells than this, such as a floor, is compared with everything
    static constexpr double mostLooked = 512; // cells to look in one by one. For a larger space, all of them are gone through

    // A direction that does not matter for a hit does not matter here either.
    explicit BodyGrid(const std::array<bool, 3>& collides) : collides_(collides) {}

    // Adds a body, or moves it to where it is now.
    void put(Moving& one) {
        std::array<std::int64_t, 3> low{}, high{};
        const double cells = cellsOf({one.at.x - one.body.size.x / 2, one.at.y - one.body.size.y / 2, one.at.z - one.body.size.z / 2},
                                     {one.at.x + one.body.size.x / 2, one.at.y + one.body.size.y / 2, one.at.z + one.body.size.z / 2}, low, high);
        const bool large = cells > mostCells;
        if (one.inGrid && one.large == large && (large || (one.low == low && one.high == high))) return;
        take(one);
        one.low = low;
        one.high = high;
        one.large = large;
        one.inGrid = true;
        if (large) large_.push_back(&one);
        else eachCell(low, high, [&](const Cell& cell) { cells_[cell].push_back(&one); });
    }

    void take(Moving& one) {
        if (!one.inGrid) return;
        one.inGrid = false;
        if (one.large) {
            std::erase(large_, &one);
            return;
        }
        eachCell(one.low, one.high, [&](const Cell& cell) {
            const auto found = cells_.find(cell);
            std::erase(found->second, &one);
            if (found->second.empty()) cells_.erase(found);
        });
    }

    // Everything that may reach into the space from low to high, and perhaps a little more. The oldest
    // object comes first, so the result is the same every time.
    void find(const Vec3& from, const Vec3& to, std::vector<Moving*>& found) const {
        found.assign(large_.begin(), large_.end());
        ++looks_;
        const auto collect = [&](const std::vector<Moving*>& some) {
            for (Moving* one : some) {
                if (one->seen == looks_) continue;
                one->seen = looks_;
                found.push_back(one);
            }
        };
        std::array<std::int64_t, 3> low{}, high{};
        if (cellsOf(from, to, low, high) > mostLooked) {
            for (const auto& [cell, some] : cells_) collect(some);
        } else {
            eachCell(low, high, [&](const Cell& cell) {
                if (const auto some = cells_.find(cell); some != cells_.end()) collect(some->second);
            });
        }
        std::sort(found.begin(), found.end(), [](const Moving* a, const Moving* b) { return a->id < b->id; });
    }

private:
    using Cell = std::array<std::int64_t, 3>;
    struct CellHash {
        std::size_t operator()(const Cell& cell) const {
            std::uint64_t hash = 0;
            for (const auto part : cell) {
                hash = (hash ^ static_cast<std::uint64_t>(part)) * 0x9E3779B97F4A7C15ull;
                hash ^= hash >> 32;
            }
            return static_cast<std::size_t>(hash);
        }
    };

    // How many cells there are from one corner to the other.
    double cellsOf(const Vec3& from, const Vec3& to, Cell& low, Cell& high) const {
        const std::array<double, 3> a{from.x, from.y, from.z}, b{to.x, to.y, to.z};
        double count = 1;
        for (std::size_t i = 0; i < 3; ++i) {
            if (!collides_.at(i)) continue;
            const double first = std::floor(a.at(i) / cellSize), last = std::floor(b.at(i) / cellSize);
            count *= std::max(last - first + 1, 0.0);
            // Only used when there are few, and larger numbers would not fit.
            low.at(i) = static_cast<std::int64_t>(std::clamp(first, -1e15, 1e15));
            high.at(i) = static_cast<std::int64_t>(std::clamp(last, -1e15, 1e15));
        }
        return count;
    }

    template <typename Do>
    static void eachCell(const Cell& low, const Cell& high, const Do& act) {
        for (auto x = low[0]; x <= high[0]; ++x) {
            for (auto y = low[1]; y <= high[1]; ++y) {
                for (auto z = low[2]; z <= high[2]; ++z) act(Cell{x, y, z});
            }
        }
    }

    std::array<bool, 3> collides_;
    std::unordered_map<Cell, std::vector<Moving*>, CellHash> cells_;
    std::vector<Moving*> large_;
    mutable std::uint64_t looks_ = 0;
};

} // namespace accursed
