// Made by AI
#pragma once

// Small sums about positions and turning, shared by the modules that need them.

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

#include "accursed/world/environment.hpp"

namespace accursed::geometry {

inline Vec3 plus(const Vec3& a, const Vec3& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
inline Vec3 minus(const Vec3& a, const Vec3& b) { return {a.x - b.x, a.y - b.y, a.z - b.z}; }
inline Vec3 times(const Vec3& a, double amount) { return {a.x * amount, a.y * amount, a.z * amount}; }
inline double dot(const Vec3& a, const Vec3& b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
inline Vec3 cross(const Vec3& a, const Vec3& b) {
    return {a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x};
}
inline Vec3 unit(const Vec3& v) { return times(v, 1 / std::sqrt(dot(v, v))); }

// The x, y or z of a position, as 0, 1 or 2.
inline double part(const Vec3& v, int direction) { return direction == 0 ? v.x : direction == 1 ? v.y : v.z; }
inline double& part(Vec3& v, int direction) { return direction == 0 ? v.x : direction == 1 ? v.y : v.z; }

// Where a thing's own x, y and z directions point after turning.
struct Rotation {
    Vec3 x{1, 0, 0}, y{0, 1, 0}, z{0, 0, 1};
};

inline Vec3 apply(const Rotation& r, const Vec3& v) {
    return plus(plus(times(r.x, v.x), times(r.y, v.y)), times(r.z, v.z));
}
// The opposite of apply.
inline Vec3 undo(const Rotation& r, const Vec3& v) { return {dot(r.x, v), dot(r.y, v), dot(r.z, v)}; }
// Turns by second, then by first.
inline Rotation combine(const Rotation& first, const Rotation& second) {
    return {apply(first, second.x), apply(first, second.y), apply(first, second.z)};
}

// Turns around x first, then y, then z.
inline Rotation rotation(const Turn& turn) {
    const auto radians = [](double degrees) { return degrees * std::numbers::pi / 180; };
    const double cx = std::cos(radians(turn.x)), sx = std::sin(radians(turn.x));
    const double cy = std::cos(radians(turn.y)), sy = std::sin(radians(turn.y));
    const double cz = std::cos(radians(turn.z)), sz = std::sin(radians(turn.z));
    return {{cz * cy, sz * cy, -sy},
            {cz * sy * sx - sz * cx, sz * sy * sx + cz * cx, cy * sx},
            {cz * sy * cx + sz * sx, sz * sy * cx - cz * sx, cy * cx}};
}

inline Turn turnOf(const Rotation& r) {
    const auto degrees = [](double radians) { return radians * 180 / std::numbers::pi; };
    const double y = std::asin(std::clamp(-r.x.z, -1.0, 1.0));
    // Pointing straight up or down, turning around x and around z are the same thing.
    if (std::abs(r.x.z) > 1 - 1e-9) return {degrees(std::atan2(-r.z.y, r.y.y)), degrees(y), 0};
    return {degrees(std::atan2(r.y.z, r.z.z)), degrees(y), degrees(std::atan2(r.x.y, r.x.x))};
}

// Swaps y and z, for worlds where z is height.
inline Vec3 swapUp(const Vec3& v) { return {v.x, v.z, v.y}; }
inline Turn swapUp(const Turn& turn) {
    const Rotation r = rotation(turn);
    return turnOf({swapUp(r.x), swapUp(r.z), swapUp(r.y)});
}

} // namespace accursed::geometry
