// Made by AI
#include <algorithm>
#include <cmath>

#include "accursed/world/environment.hpp"
#include "lookups.hpp"

namespace accursed {

namespace {

constexpr double regionSize = 32; // how wide one loadable piece of a level is
constexpr double lookupCell = 4;
constexpr double thirdLimit = 16; // 2.5D keeps z between 0 and this

class FlatSpace final : public Space {
public:
    Vec3 limit(Vec3 position) const override { return {position.x, position.y, 0}; }
    Turn limit(Turn turn, const Style*) const override { return {0, 0, turn.z}; }
};

class DepthSpace final : public Space {
public:
    Vec3 limit(Vec3 position) const override {
        return {position.x, position.y, std::clamp(position.z, 0.0, thirdLimit)};
    }
    Turn limit(Turn turn, const Style* style) const override {
        switch (style ? style->turnAxis : Axis::z) {
        case Axis::x: return {turn.x, 0, 0};
        case Axis::y: return {0, turn.y, 0};
        default: return {0, 0, turn.z};
        }
    }
};

class FullSpace final : public Space {
public:
    Vec3 limit(Vec3 position) const override { return position; }
    Turn limit(Turn turn, const Style*) const override { return turn; }
};

// Snaps to the middle of a square tile one unit wide.
class TileGrid final : public Layout {
public:
    explicit TileGrid(bool levels) : levels_(levels) {}
    Vec3 snap(Vec3 position) const override {
        return {std::floor(position.x) + 0.5, std::floor(position.y) + 0.5, levels_ ? std::floor(position.z) : 0};
    }

private:
    bool levels_;
};

class FreePlacement final : public Layout {
public:
    Vec3 snap(Vec3 position) const override { return position; }
};

class BoxRegions final : public Regions {
public:
    // zSize is 0 when z should be ignored.
    explicit BoxRegions(double zSize) : zSize_(zSize) {}
    RegionId regionAt(Vec3 position) const override {
        return {static_cast<std::int64_t>(std::floor(position.x / regionSize)),
                static_cast<std::int64_t>(std::floor(position.y / regionSize)),
                zSize_ > 0 ? static_cast<std::int64_t>(std::floor(position.z / zSize_)) : 0};
    }

private:
    double zSize_;
};

} // namespace

void addDefaultEnvironments(EnvironmentCatalog& catalog) {
    catalog.spaces.add("flat", [] { return std::make_unique<FlatSpace>(); });
    catalog.spaces.add("limited-depth", [] { return std::make_unique<DepthSpace>(); });
    catalog.spaces.add("full", [] { return std::make_unique<FullSpace>(); });

    catalog.layouts.add("tiles", [] { return std::make_unique<TileGrid>(false); });
    catalog.layouts.add("tiles-with-levels", [] { return std::make_unique<TileGrid>(true); });
    catalog.layouts.add("free", [] { return std::make_unique<FreePlacement>(); });

    catalog.regions.add("rectangles", [] { return std::make_unique<BoxRegions>(0); });
    catalog.regions.add("rectangles-with-levels", [] { return std::make_unique<BoxRegions>(1); });
    catalog.regions.add("cubes", [] { return std::make_unique<BoxRegions>(regionSize); });

    catalog.lookups.add("grid", [] { return makeGridLookup(lookupCell, false); });
    catalog.lookups.add("grid-with-levels", [] { return makeGridLookup(lookupCell, true); });
    catalog.lookups.add("tree", [] { return makeTreeLookup(); });

    catalog.addStyle({"side-view", "depth", Axis::y, "side-camera"});
    catalog.addStyle({"angled-view", "height", Axis::z, "angled-camera"});
    catalog.addStyle({"flat-characters", "depth", Axis::y, "perspective-camera"});

    catalog.addEnvironment({"2D", "flat", "tiles", "rectangles", "grid", "", "flat-camera", "flat-shapes"});
    catalog.addEnvironment({"2.5D", "limited-depth", "tiles-with-levels", "rectangles-with-levels",
                            "grid-with-levels", "side-view", "style-camera", "flat-shapes-with-depth"});
    catalog.addEnvironment({"3D", "full", "free", "cubes", "tree", "", "perspective-camera", "solid-shapes"});
}

} // namespace accursed
