// Made by AI
// The landscapes that come with the engine. To add one, write another Landscape
// and add it in makeLandscape, or from a mod with Blocks::addShape.

#include <algorithm>
#include <cmath>

#include "accursed/blocks/block_grid.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double caveSize = 18;       // meters from one tunnel to the next
constexpr double tunnelWidth = 0.055; // more makes wider tunnels
constexpr int caveCover = 4;          // blocks left whole under the surface

// An even spread of values from 0 to 1 that is always the same for the same place.
double chance(std::uint32_t seed, int x, int y, int z) {
    std::uint32_t h = seed * 0x9E3779B1u + 0x7F4A7C15u;
    for (const int value : {x, y, z}) {
        h ^= static_cast<std::uint32_t>(value) * 0x85EBCA6Bu;
        h = (h ^ (h >> 15)) * 0xC2B2AE35u;
        h ^= h >> 13;
    }
    return h / 4294967295.0;
}

// Smooth hills and valleys from 0 to 1, about 1 unit wide.
double smooth(std::uint32_t seed, double x, double y, double z) {
    const int ix = static_cast<int>(std::floor(x)), iy = static_cast<int>(std::floor(y)), iz = static_cast<int>(std::floor(z));
    const auto ease = [](double t) { return t * t * (3 - 2 * t); };
    const double tx = ease(x - ix), ty = ease(y - iy), tz = ease(z - iz);
    const auto mix = [](double a, double b, double t) { return a + (b - a) * t; };
    const auto along = [&](int dy, int dz) { return mix(chance(seed, ix, iy + dy, iz + dz), chance(seed, ix + 1, iy + dy, iz + dz), tx); };
    const double front = mix(along(0, 0), along(1, 0), ty);
    return tz == 0 ? front : mix(front, mix(along(0, 1), along(1, 1), ty), tz);
}

class Hills final : public Landscape {
public:
    explicit Hills(const LandscapeSettings& settings) : s_(settings) {}

    int surface(int x, int z) const override {
        if (s_.hills == 0) return s_.ground;
        double sum = 0, most = 0, scale = 2 / s_.width, strength = 1;
        for (std::uint32_t layer = 0; layer < 3; ++layer) {
            sum += strength * smooth(s_.seed + layer, x * scale, 0, z * scale);
            most += strength;
            scale *= 2;
            strength /= 3;
        }
        return s_.ground + static_cast<int>(std::lround((sum / most * 2 - 1) * s_.hills));
    }

    void column(int x, int z, int lowY, std::span<BlockId, chunkSize> blocks) const override {
        const int top = surface(x, z);
        for (int i = 0; i < chunkSize; ++i) {
            const int y = lowY + i;
            if (y < lowest() || y >= top) continue;
            if (y > lowest() && y <= lowest() + s_.coreDepth) {
                blocks[static_cast<std::size_t>(i)] = s_.core;
                continue;
            }
            if (cave(x, y, z, top)) continue;
            blocks[static_cast<std::size_t>(i)] = y == top - 1 ? s_.surface : y >= top - 1 - s_.topsoil ? s_.under : s_.deep;
        }
    }

    int lowest() const override { return s_.ground - s_.hills - s_.depth; }
    int highest() const override { return s_.ground + s_.hills; }
    bool hollow(const BlockPlace& at, int top) const override { return cave(at.x, at.y, at.z, top); }

private:
    // Tunnels follow the places where smooth noise is close to a half.
    [[nodiscard]] bool cave(int x, int y, int z, int top) const {
        if (!s_.caves || y >= top - caveCover || y == lowest()) return false;
        const double scale = 1 / caveSize;
        const auto middling = [&](std::uint32_t layer, double width) {
            return std::abs(smooth(s_.seed + layer, x * scale, y * scale * 1.5, z * scale) - 0.5) < width;
        };
        if (s_.flat) return middling(100, tunnelWidth);
        return middling(100, tunnelWidth * 1.5) && middling(101, tunnelWidth * 1.5);
    }

    LandscapeSettings s_;
};

} // namespace

std::shared_ptr<const Landscape> makeLandscape(const LandscapeSettings& settings) {
    if (settings.shape == "hills") return std::make_shared<const Hills>(settings);
    if (settings.shape == "level") {
        LandscapeSettings level = settings;
        level.hills = 0;
        return std::make_shared<const Hills>(level);
    }
    return nullptr;
}

} // namespace accursed
