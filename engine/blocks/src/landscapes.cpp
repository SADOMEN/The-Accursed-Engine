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

class ManyLands final : public Landscape {
public:
    explicit ManyLands(std::map<int, std::shared_ptr<const Landscape>> all) : all_(std::move(all)), first_(all_.at(0).get()) {
        for (const auto& [number, one] : all_) {
            lowest_ = std::min(lowest_, one->lowest());
            highest_ = std::max(highest_, one->highest());
            turned_ = turned_ || one->anyTurned();
            panels_ = panels_ || one->anyPanels();
        }
    }
    const Landscape& part(int x) const override {
        const int number = LandscapeSettings::regionAt(x);
        if (number == 0) return *first_;
        const auto found = all_.find(number);
        return found == all_.end() ? *first_ : *found->second;
    }
    int surface(int x, int z) const override { return part(x).surface(x, z); }
    int top(int x, int z) const override { return part(x).top(x, z); }
    void column(int x, int z, int lowY, std::span<BlockId, chunkSize> blocks) const override { part(x).column(x, z, lowY, blocks); }
    int lowest() const override { return lowest_; }
    int highest() const override { return highest_; }
    bool hollow(const BlockPlace& at, int top) const override { return part(at.x).hollow(at, top); }
    bool anyPanels() const override { return panels_; }
    void panels(int x, int z, int lowY, std::span<Panels, chunkSize> panels) const override {
        if (const Landscape& one = part(x); one.anyPanels()) one.panels(x, z, lowY, panels);
    }
    bool anyTurned() const override { return turned_; }
    void turns(int x, int z, int lowY, std::span<BlockTurn, chunkSize> turns) const override {
        if (const Landscape& one = part(x); one.anyTurned()) one.turns(x, z, lowY, turns);
    }

private:
    std::map<int, std::shared_ptr<const Landscape>> all_;
    const Landscape* first_;
    int lowest_ = std::numeric_limits<int>::max(), highest_ = std::numeric_limits<int>::min();
    bool turned_ = false, panels_ = false;
};

} // namespace

std::shared_ptr<const Landscape> makeRegions(std::map<int, std::shared_ptr<const Landscape>> regions) { return std::make_shared<const ManyLands>(std::move(regions)); }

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
