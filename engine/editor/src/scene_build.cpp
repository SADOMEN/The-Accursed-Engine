// Made by AI
// The part of the scene editor that builds and digs in a landscape, block by block. What was built
// is kept in the [built] of the scene, so it can be undone like every other change.

#include <algorithm>
#include <cmath>
#include <utility>

#include "accursed/editor/scene_view.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

// ---- Numbers worth changing ----
constexpr double furthestBlock = 300;   // meters
constexpr std::size_t mostBlocks = 20000; // in one drag

int& along(BlockPlace& place, int axis) { return axis == 0 ? place.x : axis == 1 ? place.y : place.z; }
int along(const BlockPlace& place, int axis) { return axis == 0 ? place.x : axis == 1 ? place.y : place.z; }
Vec3 middleOf(const BlockPlace& place) { return {static_cast<double>(place.x), place.y + 0.5, static_cast<double>(place.z)}; }

} // namespace

const BlockGrid* SceneView::grid() const { return kernel_.get<Blocks>().find(scene_); }

std::vector<NewThing> SceneView::thingsToBuild() const {
    std::vector<NewThing> all;
    const BlockGrid* blocks = grid();
    if (!blocks) return all;
    all.push_back({"Build by hand", "Dig", "build dig", "", {}});
    for (std::size_t i = 1; i <= blocks->kinds().count(); ++i) {
        const std::string& name = blocks->kinds().kind(static_cast<BlockId>(i)).name;
        all.push_back({"Build by hand", name, "build block", name, {}});
    }
    all.push_back({"Buildings", "Save what I built...", "build take", "", {}});
    for (const auto& [name, structure] : kernel_.get<WorldBuilding>().structures()) all.push_back({"Buildings", name, "build structure", name, {}});
    return all;
}

// The place to build in or dig out, and which side of a block was hit.
std::optional<SceneView::Aim> SceneView::aimAt(int x, int y, bool digs) const {
    const BlockGrid* blocks = grid();
    if (!blocks) return std::nullopt;
    if (kind_ == Kind::flat) {
        const auto at = onPlane(x, y, {}, {0, 0, 1});
        if (!at) return std::nullopt;
        BlockPlace place = blockAt(*at);
        place.z = 0;
        return Aim{place, 2, 1};
    }
    const Sight sight = kernel_.get<Rendering>().sightAt(x + 0.5, y + 0.5);
    const auto found = firstBlock(*blocks, sight.from, sight.direction, furthestBlock);
    if (!found || found->block == found->before) return std::nullopt;
    Aim aim{digs ? found->block : found->before, 1, 1};
    for (int d = 0; d < 3; ++d) {
        const int way = along(found->before, d) - along(found->block, d);
        if (way != 0) aim = {aim.place, d, way};
    }
    return aim;
}

BuiltBlocks SceneView::turnedStructure(const std::string& name) const {
    BuiltBlocks made;
    const auto& all = kernel_.get<WorldBuilding>().structures();
    const auto found = all.find(name);
    if (found == all.end()) return made;
    for (const auto& [at, one] : found->second.blocks) {
        if (kind_ == Kind::flat) {
            if (at.z == 0) made[at] = one;
            continue;
        }
        const Vec3 to = apply(rotationOf(blockTurn_), {static_cast<double>(at.x), 0, static_cast<double>(at.z)});
        made[{static_cast<int>(std::lround(to.x)), at.y, static_cast<int>(std::lround(to.z))}] = {one.block, one.block.empty() ? BlockTurn{} : after(one.turn, blockTurn_)};
    }
    return made;
}

// ---- One drag of the mouse ----

void SceneView::beginStroke(int x, int y) {
    if (next_) return;
    const bool takes = placing_->kind == "build take", digs = digging();
    const auto aim = aimAt(x, y, digs || takes);
    if (!aim) return;
    said_.clear();
    if (placing_->kind == "build structure") {
        BuiltBlocks blocks;
        for (const auto& [at, one] : turnedStructure(placing_->name)) {
            if (!one.block.empty() && !grid()->kinds().find(one.block)) {
                said_ = "This building needs a block named '" + one.block + "', which this scene does not have";
                return tell();
            }
            blocks[{aim->place.x + at.x, aim->place.y + at.y, aim->place.z + at.z}] = one;
        }
        return built(blocks);
    }
    stroke_ = Stroke{.first = aim->place, .last = aim->place, .axis = takes && kind_ != Kind::flat ? 1 : aim->axis, .way = aim->way, .digs = digs};
    stroke_->over.insert(aim->place);
    shapeStroke();
    tell();
}

void SceneView::strokeTo(int x, int y) {
    Stroke& stroke = *stroke_;
    // It stays in the layer where it began, so that it does not climb onto what was just built.
    const Vec3 normal{stroke.axis == 0 ? 1.0 : 0.0, stroke.axis == 1 ? 1.0 : 0.0, stroke.axis == 2 ? 1.0 : 0.0};
    // Along the side that was clicked, which is where the mouse seems to be.
    const Vec3 side = kind_ == Kind::flat ? Vec3{} : plus(middleOf(stroke.first), times(normal, (stroke.digs || placing_->kind == "build take" ? 0.5 : -0.5) * stroke.way));
    const auto at = onPlane(x, y, side, normal);
    if (!at || dot(minus(*at, side), minus(*at, side)) > furthestBlock * furthestBlock) return;
    BlockPlace to = blockAt(*at);
    along(to, stroke.axis) = along(stroke.first, stroke.axis);
    if (to == stroke.last) return;
    // A quick mouse skips places, so everything in between counts too.
    const Vec3 from = middleOf(stroke.last), way = minus(middleOf(to), from);
    const int steps = std::max({std::abs(to.x - stroke.last.x), std::abs(to.y - stroke.last.y), std::abs(to.z - stroke.last.z)});
    for (int i = 1; i <= steps; ++i) stroke.over.insert(blockAt(plus(from, times(way, static_cast<double>(i) / steps))));
    stroke.last = to;
    shapeStroke();
    tell();
}

// Works out every block of the drag, and shows them.
void SceneView::shapeStroke() {
    Stroke& stroke = *stroke_;
    dirty_ = true;
    if (placing_->kind == "build take") return;
    const bool flat = kind_ == Kind::flat;
    const BuiltBlock one = stroke.digs ? BuiltBlock{} : BuiltBlock{placing_->name, flat ? BlockTurn{} : blockTurn_};
    BuiltBlocks wanted;
    if (buildShape == BuildShape::blocks) {
        for (const auto& at : stroke.over) wanted[at] = one;
    } else if (buildShape == BuildShape::ball) {
        const int half = ballWidth / 2;
        for (const auto& at : stroke.over) {
            for (int x = -half; x <= half; ++x) {
                for (int y = -half; y <= half; ++y) {
                    for (int z = flat ? 0 : -half; z <= (flat ? 0 : half); ++z) {
                        if (x * x + y * y + z * z <= (half + 0.3) * (half + 0.3)) wanted[{at.x + x, at.y + y, at.z + z}] = one;
                    }
                }
            }
            if (wanted.size() > mostBlocks) break;
        }
    } else {
        BlockPlace low{std::min(stroke.first.x, stroke.last.x), std::min(stroke.first.y, stroke.last.y), std::min(stroke.first.z, stroke.last.z)};
        BlockPlace high{std::max(stroke.first.x, stroke.last.x), std::max(stroke.first.y, stroke.last.y), std::max(stroke.first.z, stroke.last.z)};
        // Up from what was clicked, or into it when digging.
        const int more = flat ? 0 : stroke.tall * stroke.way * (stroke.digs ? -1 : 1);
        (more > 0 ? along(high, stroke.axis) : along(low, stroke.axis)) += more;
        if ((high.x - low.x + 1.0) * (high.y - low.y + 1.0) * (high.z - low.z + 1.0) > static_cast<double>(mostBlocks)) {
            said_ = "That is too large for one go";
            return;
        }
        for (int x = low.x; x <= high.x; ++x) {
            for (int y = low.y; y <= high.y; ++y) {
                for (int z = low.z; z <= high.z; ++z) {
                    const BlockPlace at{x, y, z};
                    bool inside = buildShape == BuildShape::walls;
                    for (int d = 0; d < 3; ++d) {
                        if (d != stroke.axis && (along(at, d) == along(low, d) || along(at, d) == along(high, d))) inside = false;
                    }
                    if (!inside) wanted[at] = one;
                }
            }
        }
    }
    said_.clear();
    if (wanted.size() <= mostBlocks) showStroke(std::move(wanted));
}

// Only what is seen changes. The text follows at the end.
void SceneView::showStroke(BuiltBlocks wanted) {
    Stroke& stroke = *stroke_;
    Blocks& blocks = kernel_.get<Blocks>();
    const BlockGrid& there = *grid();
    for (const auto& [at, one] : stroke.now) {
        if (!wanted.contains(at)) blocks.setBlock(scene_, at, stroke.before.at(at).block, stroke.before.at(at).turn);
    }
    for (const auto& [at, one] : wanted) {
        if (stroke.now.contains(at)) continue;
        stroke.before.try_emplace(at, BlockGrid::Change{there.at(at), there.turnAt(at)});
        blocks.setBlock(scene_, at, one.block.empty() ? air : there.kinds().find(one.block).value_or(air), one.turn);
    }
    stroke.now = std::move(wanted);
}

void SceneView::finishStroke() {
    const Stroke stroke = *std::exchange(stroke_, std::nullopt);
    dirty_ = true;
    if (placing_->kind == "build take") takeBuilding(stroke.first, stroke.last);
    else built(stroke.now);
    tell();
}

void SceneView::cancelStroke() {
    showStroke({});
    stroke_.reset();
    dirty_ = true;
    tell();
}

// ---- Keeping it ----

namespace {

BuiltBlocks builtIn(const SceneText& text) {
    for (const auto& section : text.sections()) {
        if (section.kind == "built") return readBuilt(section);
    }
    return {};
}

} // namespace

void SceneView::built(const BuiltBlocks& changes) {
    SceneText text = now_.text;
    BuiltBlocks all = builtIn(text);
    const auto& landscape = kernel_.get<WorldBuilding>();
    const auto& kinds = grid()->kinds();
    for (const auto& [at, one] : changes) {
        // Filling up a hole again leaves nothing to remember.
        const BlockId natural = landscape.natural(scene_, at);
        if (one.turn == BlockTurn{} && natural == (one.block.empty() ? air : kinds.find(one.block).value_or(air))) all.erase(at);
        else all[at] = one;
    }
    int heading = text.find("built", "");
    if (all.empty()) {
        if (heading > 0) text.remove(heading);
    } else {
        if (heading < 0) heading = text.add("built", "", {});
        text.fill(heading, writeBuilt(all));
    }
    if (text == now_.text) again_ = true;
    else changeTo(std::move(text), {});
}

void SceneView::takeBuilding(const BlockPlace& a, const BlockPlace& b) {
    BuiltBlocks taken;
    const bool flat = kind_ == Kind::flat;
    std::optional<int> lowest;
    const auto inside = [](int value, int one, int two) { return value >= std::min(one, two) && value <= std::max(one, two); };
    for (const auto& [at, one] : builtIn(now_.text)) {
        if (!inside(at.x, a.x, b.x) || !(flat ? inside(at.y, a.y, b.y) : inside(at.z, a.z, b.z))) continue;
        taken[at] = one;
        if (!one.block.empty()) lowest = std::min(lowest.value_or(at.y), at.y);
    }
    if (!lowest) {
        said_ = "Nothing was built by hand there";
        return;
    }
    // Holes below it belong to the ground, and not to the building.
    std::erase_if(taken, [&](const auto& each) { return each.first.y < *lowest; });
    if (onTake) onTake(taken);
}

// ---- What is drawn around it ----

std::optional<std::pair<SceneView::Box, bool>> SceneView::buildMark() const {
    const auto around = [](const BlockPlace& a, const BlockPlace& b) {
        const Vec3 low = middleOf({std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}), high = middleOf({std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)});
        return Box{times(plus(low, high), 0.5), plus(minus(high, low), {1.02, 1.02, 1.02}), {}};
    };
    if (stroke_) return std::pair{around(stroke_->first, placing_->kind == "build take" || buildShape == BuildShape::box || buildShape == BuildShape::walls ? stroke_->last : stroke_->first), stroke_->digs};
    const bool digs = digging();
    const auto aim = aimAt(x_, y_, digs || placing_->kind == "build take");
    if (!aim) return std::nullopt;
    if (placing_->kind == "build structure") {
        const BuiltBlocks blocks = turnedStructure(placing_->name);
        if (blocks.empty()) return std::nullopt;
        BlockPlace low = blocks.begin()->first, high = low;
        for (const auto& [at, one] : blocks) {
            low = {std::min(low.x, at.x), std::min(low.y, at.y), std::min(low.z, at.z)};
            high = {std::max(high.x, at.x), std::max(high.y, at.y), std::max(high.z, at.z)};
        }
        Box box = around(low, high);
        box.middle = plus(box.middle, minus(middleOf(aim->place), {0, 0.5, 0}));
        return std::pair{box, false};
    }
    const int half = buildShape == BuildShape::ball && placing_->kind != "build take" ? ballWidth / 2 : 0;
    return std::pair{around({aim->place.x - half, aim->place.y - half, aim->place.z - (kind_ == Kind::flat ? 0 : half)}, {aim->place.x + half, aim->place.y + half, aim->place.z + (kind_ == Kind::flat ? 0 : half)}), digs};
}

} // namespace accursed
