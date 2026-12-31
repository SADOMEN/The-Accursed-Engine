// Made by AI
#include "accursed/blocks/block_grid.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <tuple>

#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

constexpr double shadeRange = 0.10; // blocks of one kind differ this much in brightness, so they can be told apart

int chunkIndex(int value) { return value >= 0 ? value / chunkSize : (value + 1) / chunkSize - 1; }
int inside(int value) { return value - chunkIndex(value) * chunkSize; }

std::size_t slot(int x, int y, int z) { return static_cast<std::size_t>((z * chunkSize + x) * chunkSize + y); }

float shadeOf(const BlockPlace& p) {
    std::uint32_t h = static_cast<std::uint32_t>(p.x) * 73856093u ^ static_cast<std::uint32_t>(p.y) * 19349663u ^
                      static_cast<std::uint32_t>(p.z) * 83492791u;
    h = (h ^ (h >> 13)) * 0x5BD1E995u;
    return static_cast<float>(1 - shadeRange * ((h >> 16) % 4) / 3);
}

} // namespace

BlockGrid::BlockGrid(std::shared_ptr<const BlockKinds> kinds, std::shared_ptr<const Landscape> landscape, bool flat, double daylightReach)
    : kinds_(std::move(kinds)), landscape_(std::move(landscape)), flat_(flat), daylightReach_(daylightReach), lowest_(landscape_->lowest()),
      highest_(landscape_->highest()) {}

BlockPlace BlockGrid::chunkOf(const BlockPlace& place) { return {chunkIndex(place.x), chunkIndex(place.y), chunkIndex(place.z)}; }

BlockGrid::Chunk& BlockGrid::chunk(const BlockPlace& at) const {
    const auto [found, isNew] = chunks_.try_emplace(at);
    Chunk& made = found->second;
    if (!isNew) return made;
    const int lowY = at.y * chunkSize;
    if (lowY >= landscape_->highest() || lowY + chunkSize <= landscape_->lowest()) return made;
    for (int z = 0; z < (flat_ ? 1 : chunkSize); ++z) {
        for (int x = 0; x < chunkSize; ++x) {
            const std::span<BlockId, chunkSize> column(&made.blocks[slot(x, 0, z)], chunkSize);
            landscape_->column(at.x * chunkSize + x, at.z * chunkSize + z, lowY, column);
        }
    }
    if (landscape_->anyTurned()) {
        std::vector<BlockTurn> turns(made.blocks.size());
        for (int z = 0; z < (flat_ ? 1 : chunkSize); ++z) {
            for (int x = 0; x < chunkSize; ++x) landscape_->turns(at.x * chunkSize + x, at.z * chunkSize + z, lowY, std::span<BlockTurn, chunkSize>(&turns[slot(x, 0, z)], chunkSize));
        }
        if (std::any_of(turns.begin(), turns.end(), [](BlockTurn turn) { return turn != BlockTurn{}; })) made.turns = std::move(turns);
    }
    if (landscape_->anyPanels() && !flat_) {
        std::array<Panels, chunkSize> column;
        for (int z = 0; z < chunkSize; ++z) {
            for (int x = 0; x < chunkSize; ++x) {
                column.fill({});
                landscape_->panels(at.x * chunkSize + x, at.z * chunkSize + z, lowY, column);
                for (int y = 0; y < chunkSize; ++y) {
                    if (const Panels& own = column[static_cast<std::size_t>(y)]; own != Panels{}) made.panels[slot(x, y, z)] = own;
                }
            }
        }
    }
    made.empty = made.panels.empty() && std::all_of(made.blocks.begin(), made.blocks.end(), [](BlockId id) { return id == air; });
    return made;
}

BlockId BlockGrid::at(const BlockPlace& place) const {
    if ((flat_ && place.z != 0) || place.y < lowest_ || place.y >= highest_) return air;
    return chunk(chunkOf(place)).blocks[slot(inside(place.x), inside(place.y), inside(place.z))];
}

BlockTurn BlockGrid::turnAt(const BlockPlace& place) const {
    if (at(place) == air) return {};
    return chunk(chunkOf(place)).turn(slot(inside(place.x), inside(place.y), inside(place.z)));
}

Panels BlockGrid::panelsAt(const BlockPlace& place) const {
    if (flat_ || place.y < lowest_ || place.y >= highest_) return {};
    const Chunk& own = chunk(chunkOf(place));
    if (own.panels.empty()) return {};
    const auto found = own.panels.find(slot(inside(place.x), inside(place.y), inside(place.z)));
    return found == own.panels.end() ? Panels{} : found->second;
}

bool BlockGrid::canPanel(const BlockPlace& place, int side, BlockId block) const {
    if (flat_ || side < 0 || side > 5) return false;
    if (block == air) return true;
    const BlockId there = at(place);
    return kinds_->isWhole(block) && (there == air || !kinds_->kind(there).solid || !kinds_->fills(there, side, turnAt(place)));
}

void BlockGrid::setPanel(const BlockPlace& place, int side, BlockId block) {
    if (!canPanel(place, side, block)) return;
    Panels all = panelsAt(place);
    all.at(static_cast<std::size_t>(side)) = block;
    Chunk& changed = chunk(chunkOf(place));
    const std::size_t where = slot(inside(place.x), inside(place.y), inside(place.z));
    if (all == Panels{}) changed.panels.erase(where);
    else changed.panels[where] = all;
    changed.changed = true;
    panelChanges_[place] = all;
    if (block == air) return;
    changed.empty = false;
    lowest_ = std::min(lowest_, place.y);
    highest_ = std::max(highest_, place.y + 1);
}

bool BlockGrid::isWalled(const BlockPlace& place, int side) const { return !flat_ && (panelAt(place, side) != air || panelAt(placeBeside(place, side), side ^ 1) != air); }

bool BlockGrid::isInPanel(const Vec3& point) const {
    const BlockPlace place = blockAt(point);
    const Panels panels = panelsAt(place);
    if (panels == Panels{}) return false;
    const Vec3 in{point.x - place.x + 0.5, point.y - place.y, point.z - place.z + 0.5};
    for (int side = 0; side < 6; ++side) {
        const double far = side % 2 == 0 ? part(in, side / 2) : 1 - part(in, side / 2);
        if (panels[static_cast<std::size_t>(side)] != air && far <= panelThick) return true;
    }
    return false;
}

void BlockGrid::set(const BlockPlace& place, BlockId block, BlockTurn turn) {
    if (flat_ && place.z != 0) return;
    Chunk& changed = chunk(chunkOf(place));
    const std::size_t where = slot(inside(place.x), inside(place.y), inside(place.z));
    changed.blocks[where] = block;
    if (changed.turns.empty() && turn.number != 0) changed.turns.resize(changed.blocks.size());
    if (!changed.turns.empty()) changed.turns[where] = turn;
    changed.changed = true;
    changes_[place] = {block, turn};
    if (block == air) return;
    changed.empty = false;
    // A whole block leaves no room for panels.
    if (const auto own = changed.panels.find(where); own != changed.panels.end() && kinds_->kind(block).solid) {
        const Panels before = own->second;
        for (int side = 0; side < 6; ++side) {
            if (kinds_->fills(block, side, turn)) own->second[static_cast<std::size_t>(side)] = air;
        }
        if (own->second != before) panelChanges_[place] = own->second;
        if (own->second == Panels{}) changed.panels.erase(own);
    }
    lowest_ = std::min(lowest_, place.y);
    highest_ = std::max(highest_, place.y + 1);
}

Vec3 BlockGrid::chunkMiddle(const BlockPlace& at) const {
    constexpr double half = (chunkSize - 1) / 2.0;
    return {at.x * chunkSize + half, at.y * chunkSize + chunkSize / 2.0, flat_ ? 0 : at.z * chunkSize + half};
}

std::uint32_t BlockGrid::rulesAt(const BlockPlace& place) const {
    const BlockId id = at(place);
    if (id == air || kinds_->kind(id).rules.empty()) return 0;
    const auto& rules = kinds_->kind(id).rules;
    const BlockTurn turn = turnAt(place);
    const auto next = [](BlockPlace from, int side) {
        (side / 2 == 0 ? from.x : side / 2 == 1 ? from.y : from.z) += side % 2 == 0 ? -1 : 1;
        return from;
    };
    const auto holds = [&](const JoinTest& test) {
        const int side = turnedSide(test.side, turn);
        BlockPlace there = next(place, side);
        BlockId other = at(there);
        if (test.what == JoinTest::What::is) return other != air && kinds_->kind(other).name == test.block;
        // Glass and the like also stand against panels.
        if (test.what == JoinTest::What::joined && test.many == 1 && isWalled(place, side)) {
            const auto& names = kinds_->kind(id).joins;
            if (std::find(names.begin(), names.end(), "solid") != names.end()) return true;
        }
        if (!kinds_->joins(id, other, side, turnAt(there))) return false;
        constexpr int front = 4;
        if (test.what == JoinTest::What::faces) return turnedSide(front, turnAt(there)) == turnedSide(test.way, turn);
        for (int i = 1; i < test.many; ++i) {
            there = next(there, side);
            other = at(there);
            if (!kinds_->joins(id, other, side, turnAt(there))) return false;
        }
        return true;
    };
    std::uint32_t so = 0;
    for (std::size_t i = 0; i < rules.size() && i < mostJoinRules; ++i) {
        if (std::all_of(rules[i].begin(), rules[i].end(), [&](const JoinTest& test) { return holds(test) != test.no; })) so |= std::uint32_t{1} << i;
    }
    return so;
}

BlockPlace aboveWeeds(const BlockGrid& grid, BlockPlace place) {
    constexpr int tallest = 24; // blocks that something can grow up in the water
    for (int up = 0; up < tallest; ++up, ++place.y) {
        const BlockId id = grid.at(place);
        if (id == air || grid.kinds().kind(id).solid || !grid.kinds().kind(id).fluid.empty()) break;
    }
    return place;
}

int BlockGrid::hiddenSides(const Chunk& own, const BlockPlace& at, int x, int y, int z) const {
    int hidden = 0;
    const BlockId id = own.blocks[slot(x, y, z)];
    const auto panels = own.panels.find(slot(x, y, z));
    const auto isOpaque = [&](BlockId panel) { return panel != air && kinds_->covers(panel, 0); };
    for (int side = 0; side < 6; ++side) {
        const int way = side % 2 == 0 ? -1 : 1;
        const int nx = x + (side / 2 == 0 ? way : 0), ny = y + (side / 2 == 1 ? way : 0), nz = z + (side / 2 == 2 ? way : 0);
        const bool here = nx >= 0 && ny >= 0 && nz >= 0 && nx < chunkSize && ny < chunkSize && nz < chunkSize;
        const BlockPlace there{at.x * chunkSize + nx, at.y * chunkSize + ny, at.z * chunkSize + nz};
        const BlockId other = here ? own.blocks[slot(nx, ny, nz)] : this->at(there);
        if (panels != own.panels.end() && isOpaque(panels->second[static_cast<std::size_t>(side)])) {
            hidden |= 1 << side;
            continue;
        }
        if (here && !own.panels.empty()) {
            const auto its = own.panels.find(slot(nx, ny, nz));
            if (its != own.panels.end() && isOpaque(its->second[static_cast<std::size_t>(side ^ 1)])) hidden |= 1 << side;
        } else if (!here && isOpaque(panelAt(there, side ^ 1))) hidden |= 1 << side;
        if (other == air || (hidden >> side & 1) != 0) continue;
        const BlockTurn turn = here ? own.turn(slot(nx, ny, nz)) : turnAt(there);
        if (kinds_->covers(other, side ^ 1, turn) || (kinds_->alike(id, other) && kinds_->fills(other, side ^ 1, turn))) hidden |= 1 << side;
        else if (!kinds_->kind(id).fluid.empty() && !kinds_->kind(other).solid && kinds_->kind(other).fluid.empty()) {
            // The water goes on around a plant in it, also right below the ice.
            const BlockId above = this->at(aboveWeeds(*this, there));
            if (above != air) hidden |= 1 << side;
        }
    }
    return hidden;
}

std::vector<float> BlockGrid::daylightIn(const BlockPlace& at) const {
    constexpr int around = chunkSize + 2; // the chunk and one more tile on every side
    const int spare = static_cast<int>(std::ceil(daylightReach_)) + 1, wide = around + 2 * spare;
    const int left = at.x * chunkSize - 1 - spare, low = at.y * chunkSize - 1 - spare;
    const auto index = [&](int x, int y) { return static_cast<std::size_t>(y) * static_cast<std::size_t>(wide) + static_cast<std::size_t>(x); };
    // How far each tile is from the open sky. Everything above the highest tile is sky.
    std::vector<float> far(static_cast<std::size_t>(wide) * static_cast<std::size_t>(wide), 1e6f);
    for (int x = 0; x < wide; ++x) {
        int top = std::max(highest_, low) - 1;
        while (top >= low && top >= lowest_ && this->at({left + x, top, 0}) == air) --top;
        for (int y = std::max(top + 1 - low, 0); y < wide; ++y) far[index(x, y)] = 0;
    }
    // Once from the bottom left and once from the top right finds the shortest way to every tile.
    const auto shorten = [&](int x, int y, int way) {
        float& own = far[index(x, y)];
        for (const auto& [dx, dy, step] : {std::tuple{-1, 0, 1.0f}, {0, -1, 1.0f}, {-1, -1, 1.414f}, {1, -1, 1.414f}}) {
            const int nx = x + dx * way, ny = y + dy * way;
            if (nx >= 0 && ny >= 0 && nx < wide && ny < wide) own = std::min(own, far[index(nx, ny)] + step);
        }
    };
    for (int y = 0; y < wide; ++y) {
        for (int x = 0; x < wide; ++x) shorten(x, y, 1);
    }
    for (int y = wide - 1; y >= 0; --y) {
        for (int x = wide - 1; x >= 0; --x) shorten(x, y, -1);
    }
    std::vector<float> light;
    for (int y = 0; y < around; ++y) {
        for (int x = 0; x < around; ++x) {
            light.push_back(std::clamp(1 - (far[index(x + spare, y + spare)] - 1) / static_cast<float>(daylightReach_), 0.0f, 1.0f));
        }
    }
    return light;
}

std::vector<Light> BlockGrid::chunkLights(const BlockPlace& at) const {
    std::vector<Light> lights;
    if (!kinds_->anyLight()) return lights;
    const Chunk& own = chunk(at);
    if (own.empty) return lights;
    const Vec3 middle = chunkMiddle(at);
    for (int z = 0; z < (flat_ ? 1 : chunkSize); ++z) {
        for (int x = 0; x < chunkSize; ++x) {
            for (int y = 0; y < chunkSize; ++y) {
                const BlockId id = own.blocks[slot(x, y, z)];
                if (id == air || (!kinds_->kind(id).light && kinds_->kind(id).glow.empty())) continue;
                const int hidden = hiddenSides(own, at, x, y, z);
                if (hidden == 63) continue;
                const Vec3 inWorld{static_cast<double>(at.x * chunkSize + x), static_cast<double>(at.y * chunkSize + y), static_cast<double>(at.z * chunkSize + z)};
                const auto add = [&](Light light, const Vec3& inBlock) {
                    light.insideOwner = false; // its own chunk can block it
                    light.position = plus(inBlock, minus(inWorld, middle));
                    lights.push_back(light);
                };
                const BlockTurn turn = own.turn(slot(x, y, z));
                constexpr Vec3 center{0, 0.5, 0};
                constexpr double wholeBlock = 0.51; // the lamp itself does not block it
                if (kinds_->kind(id).light) {
                    Light light = *kinds_->kind(id).light;
                    light.clear = wholeBlock;
                    add(light, turned(plus(center, light.position), turn));
                }
                for (Light light : kinds_->kind(id).glow) {
                    light.position = turned(light.position, turn);
                    if (light.towards) light.towards = apply(rotationOf(turn), *light.towards);
                    // Whether it comes out of one side, or shines at one, that has another block against it.
                    const Vec3 from = minus(light.position, center), way = light.towards.value_or(Vec3{});
                    const auto covered = [&](double value, int direction, double most) {
                        return std::abs(value) > most && (hidden >> (direction * 2 + (value > 0 ? 1 : 0)) & 1) != 0;
                    };
                    bool outside = false, blocked = false;
                    for (int d = 0; d < 3; ++d) {
                        const double p = d == 0 ? from.x : d == 1 ? from.y : from.z, w = d == 0 ? way.x : d == 1 ? way.y : way.z;
                        outside = outside || std::abs(p) > 0.5;
                        blocked = blocked || covered(p, d, 0.5) || covered(w, d, 0.7);
                    }
                    if (blocked) continue;
                    if (!outside) { // several sides glow, so this is somewhere inside
                        light.clear = wholeBlock;
                        if (!light.towards) light.position = center;
                    }
                    add(light, light.position);
                }
            }
        }
    }
    return lights;
}

void BlockGrid::showPanels(const BlockPlace& place, const Panels& panels, const std::function<void(const BlockKinds::Face& face, BlockId of)>& show) const {
    int present = 0;
    for (int side = 0; side < 6; ++side) present |= (panels[static_cast<std::size_t>(side)] != air ? 1 : 0) << side;
    // What is behind each side of this place.
    std::array<BlockId, 6> blocks{};
    std::array<bool, 6> covered{};
    std::array<Panels, 6> others{};
    for (int side = 0; side < 6; ++side) {
        const auto i = static_cast<std::size_t>(side);
        const BlockPlace there = placeBeside(place, side);
        blocks[i] = at(there);
        covered[i] = blocks[i] != air && kinds_->covers(blocks[i], side ^ 1, turnAt(there));
        others[i] = panelsAt(there);
    }
    const auto hides = [&](BlockId other, BlockId own) { return other != air && (kinds_->covers(other, 0) || other == own); };
    for (int side = 0; side < 6; ++side) {
        const BlockId own = panels[static_cast<std::size_t>(side)];
        if (own == air) continue;
        const auto [found, isNew] = panelFaces_.try_emplace({own, side, present & ((1 << side) - 1)});
        if (isNew) found->second = kinds_->panelFaces(own, side, present);
        for (const auto& face : found->second) {
            if (face.side >= 0) {
                const auto i = static_cast<std::size_t>(face.side);
                if (covered[i] || (blocks[i] == own && kinds_->fills(blocks[i], face.side ^ 1)) || hides(others[i][static_cast<std::size_t>(face.side ^ 1)], own)) continue;
                // The wall goes on there.
                if (face.side != side && hides(others[i][static_cast<std::size_t>(side)], own)) continue;
            }
            show(face, own);
        }
    }
}

bool BlockGrid::isRound(const BlockPlace& place) const {
    const BlockId id = at(place);
    return id != air && kinds_->kind(id).round;
}

int BlockGrid::axisOf(const BlockPlace& place) const {
    for (const int axis : {1, 0, 2}) {
        if (isRound(placeBeside(place, 2 * axis)) || isRound(placeBeside(place, 2 * axis + 1))) return axis;
    }
    return 1;
}

void BlockGrid::showRound(const BlockPlace& place, BlockId id, const std::function<void(const BlockKinds::Face& face)>& show) const {
    BlockKinds::RoundPiece piece{.axis = axisOf(place)};
    bool touches = false;
    for (int side = 0; side < 6; ++side) {
        const BlockPlace next = placeBeside(place, side);
        const bool one = isRound(next);
        touches = touches || one;
        if (side / 2 != piece.axis) {
            if (one && axisOf(next) == piece.axis) piece.beside |= 1 << side;
            continue;
        }
        const bool upper = side % 2 != 0;
        // Into the middle of one that goes another way.
        if (one && axisOf(next) != piece.axis) (upper ? piece.high : piece.low) *= 2;
        else if (const BlockId other = at(next); !one && (other == air || !kinds_->covers(other, side ^ 1, turnAt(next)))) (upper ? piece.endsHigh : piece.endsLow) = true;
    }
    // Those that only touch at an edge or a corner, with nothing between them that they both touch.
    std::vector<int> branches;
    for (int number = 0; number < 27; ++number) {
        const int x = number % 3 - 1, y = number / 3 % 3 - 1, z = number / 9 - 1;
        if (std::abs(x) + std::abs(y) + std::abs(z) < 2 || !isRound({place.x + x, place.y + y, place.z + z})) continue;
        bool joined = false;
        for (int part_ = 1; part_ < 7 && !joined; ++part_) {
            const BlockPlace between{(part_ & 1) != 0 ? x : 0, (part_ & 2) != 0 ? y : 0, (part_ & 4) != 0 ? z : 0};
            if (between == BlockPlace{} || between == BlockPlace{x, y, z}) continue;
            joined = isRound({place.x + between.x, place.y + between.y, place.z + between.z});
        }
        if (!joined) branches.push_back(number);
    }
    if (touches || branches.empty()) {
        const auto [found, isNew] = roundFaces_.try_emplace({id, piece});
        if (isNew) found->second = kinds_->roundFaces(id, piece);
        for (const auto& face : found->second) show(face);
    }
    for (const int number : branches) {
        const auto [found, isNew] = branchFaces_.try_emplace({id, number});
        if (isNew) found->second = kinds_->branchFaces(id, {(number % 3 - 1) / 2.0, (number / 3 % 3 - 1) / 2.0, (number / 9 - 1) / 2.0}, true);
        for (const auto& face : found->second) show(face);
    }
}

BlockGrid::ChunkShape BlockGrid::chunkShape(const BlockPlace& at, bool onlyFronts) const {
    const Chunk& own = chunk(at); // stays where it is, even if a neighbour is made
    if (own.empty) return {};
    const Vec3 middle = chunkMiddle(at);
    const std::vector<float> daylight = daylightReach() > 0 ? daylightIn(at) : std::vector<float>{};
    // Blends between the middles of the four tiles around a place, so the ground gets darker smoothly.
    const auto daylightAt = [&](const Vec3& inWorld) {
        const double x = std::clamp(inWorld.x - (at.x * chunkSize - 1), 0.0, chunkSize + 0.999), y = std::clamp(inWorld.y - 0.5 - (at.y * chunkSize - 1), 0.0, chunkSize + 0.999);
        const auto column = static_cast<std::size_t>(x), row = static_cast<std::size_t>(y);
        const auto right = static_cast<float>(x - static_cast<double>(column)), up = static_cast<float>(y - static_cast<double>(row));
        const auto one = [&](std::size_t dx, std::size_t dy) { return daylight.at((row + dy) * (chunkSize + 2) + column + dx); };
        return (one(0, 0) * (1 - right) + one(1, 0) * right) * (1 - up) + (one(0, 1) * (1 - right) + one(1, 1) * right) * up;
    };
    Mesh solid, clear;
    for (int z = 0; z < (flat_ ? 1 : chunkSize); ++z) {
        for (int x = 0; x < chunkSize; ++x) {
            for (int y = 0; y < chunkSize; ++y) {
                const BlockId id = own.blocks[slot(x, y, z)];
                const BlockPlace place{at.x * chunkSize + x, at.y * chunkSize + y, at.z * chunkSize + z};
                const auto show = [&](const BlockKinds::Face& face, BlockId of, BlockTurn turn) {
                    Mesh& mesh = face.clear > 0 ? clear : solid;
                    if (face.clear > 0) mesh.faceClear.push_back(face.clear);
                    Mesh::Face corners;
                    for (const auto& own_ : face.points) {
                        const Vec3 point = turned(own_, turn);
                        corners.push_back(static_cast<std::uint32_t>(mesh.points.size()));
                        const Vec3 inWorld{place.x + point.x, place.y + point.y, place.z + point.z};
                        mesh.points.push_back(times(minus(inWorld, middle), 1.0 / chunkSize));
                        if (!daylight.empty()) mesh.pointDaylight.push_back(daylightAt(inWorld));
                    }
                    mesh.faces.push_back(std::move(corners));
                    if (!face.normals.empty()) {
                        mesh.cornerNormals.resize(mesh.faces.size());
                        for (const auto& normal : face.normals) mesh.cornerNormals.back().push_back(apply(rotationOf(turn), normal));
                    }
                    const float shade = face.skin.empty() ? shadeOf(place) : 1; // a skin has its own shades
                    if (const auto& picture = kinds_->picture()) {
                        std::vector<PicturePoint> inSkin(face.points.size());
                        for (std::size_t i = 0; i < face.skin.size(); ++i) {
                            inSkin[i] = {face.skin[i].x / static_cast<float>(picture->width), face.skin[i].y / static_cast<float>(picture->height)};
                        }
                        mesh.facePicture.push_back(std::move(inSkin));
                    }
                    if (kinds_->anyLight()) mesh.faceGlows.push_back(kinds_->kind(of).light.has_value());
                    mesh.faceColors.push_back({face.color.red * shade, face.color.green * shade, face.color.blue * shade});
                };
                if (const auto panels = own.panels.find(slot(x, y, z)); panels != own.panels.end() && shownParts_ != PartsShown::turning) {
                    showPanels(place, panels->second, [&](const BlockKinds::Face& face, BlockId of) { show(face, of, {}); });
                }
                if (id == air) continue;
                if (!flat_ && kinds_->kind(id).round && shownParts_ != PartsShown::turning) {
                    showRound(place, id, [&](const BlockKinds::Face& face) { show(face, id, {}); });
                    continue;
                }
                const int hidden = hiddenSides(own, at, x, y, z);
                if (hidden == 63) continue;
                const BlockTurn turn = own.turn(slot(x, y, z));
                const std::uint32_t rules = rulesAt(place);
                for (const auto& face : kinds_->faces(id)) {
                    if (!isShown(face.rule, rules) || (shownParts_ != PartsShown::all && face.turns != (shownParts_ == PartsShown::turning))) continue;
                    if (face.side >= 0 && (hidden >> turnedSide(face.side, turn) & 1) != 0) continue;
                    if (onlyFronts && !(apply(rotationOf(turn), cross(minus(face.points[1], face.points[0]), minus(face.points[2], face.points[0]))).z < 0)) continue;
                    show(face, id, turn);
                }
            }
        }
    }
    const auto shared = [](Mesh& mesh) { return mesh.faces.empty() ? nullptr : std::make_shared<const Mesh>(std::move(mesh)); };
    return {shared(solid), shared(clear)};
}

void BlockGrid::forget(const BlockPlace& near_, int further) {
    std::erase_if(chunks_, [&](const auto& entry) {
        const BlockPlace& p = entry.first;
        return !entry.second.changed &&
               std::max({std::abs(p.x - near_.x), std::abs(p.y - near_.y), std::abs(p.z - near_.z)}) > further;
    });
}

SolidBox BlockGrid::shapeAt(const BlockPlace& place) const {
    constexpr SolidBox whole{{0, 0.5, 0}, {1, 1, 1}};
    const BlockId id = at(place);
    if (id == air || flat() || !kinds_->kind(id).fluid.empty()) return whole;
    const BlockTurn turn = turnAt(place);
    const std::uint32_t rules = rulesAt(place);
    Vec3 low{1e9, 1e9, 1e9}, high{-1e9, -1e9, -1e9};
    for (const auto& box : kinds_->looks(id)) {
        if (!isShown(box.rule, rules)) continue;
        const Vec3 middle = turned(box.middle, turn), half = times(turnedSize(box.size, turn), 0.5);
        for (int d = 0; d < 3; ++d) {
            const double least = d == 1 ? 0 : -0.5;
            part(low, d) = std::clamp(std::min(part(low, d), part(middle, d) - part(half, d)), least, least + 1);
            part(high, d) = std::clamp(std::max(part(high, d), part(middle, d) + part(half, d)), least, least + 1);
        }
    }
    return low.x > high.x || low.y > high.y || low.z > high.z ? whole : SolidBox{times(plus(low, high), 0.5), minus(high, low)};
}

namespace {

constexpr double leastToHit = 0.25; // meters. Thinner ones would be hard to point at

// Which side of a box in this place a line hits first, 0 to 5 as elsewhere, or -1 when it begins inside. from is moved
// by half a block, as in firstBlock.
struct Touch {
    int side = -1;
    double distance = 0;
};
std::optional<Touch> sideHit(const SolidBox& box, const BlockPlace& at, const Vec3& from, const Vec3& direction, double furthest) {
    double first = 0, last = furthest;
    int side = -1;
    for (int d = 0; d < 3; ++d) {
        const double start = d == 0 ? at.x : d == 1 ? at.y : at.z, wide = std::max(part(box.size, d), leastToHit);
        const double low = start + std::clamp(part(box.middle, d) + (d == 1 ? 0 : 0.5) - wide / 2, 0.0, 1 - wide), high = low + wide;
        const double here = part(from, d), speed = part(direction, d);
        if (speed == 0) {
            if (here < low || here > high) return std::nullopt;
            continue;
        }
        const double in = ((speed > 0 ? low : high) - here) / speed, out = ((speed > 0 ? high : low) - here) / speed;
        if (in > first) {
            first = in;
            side = 2 * d + (speed > 0 ? 0 : 1);
        }
        last = std::min(last, out);
    }
    return first > last ? std::nullopt : std::optional(Touch{side, first});
}

} // namespace

std::optional<BlockHit> firstBlock(const BlockGrid& grid, Vec3 from, Vec3 direction, double furthest, bool fluidsToo) {
    const auto isEmpty = [&](const BlockPlace& place) {
        const BlockId id = grid.at(place);
        return id == air || !grid.kinds().kind(id).fluid.empty();
    };
    // Moves from one block's edge to the next, so none can be skipped.
    from.x += 0.5; // now every block starts at a whole number
    from.z += 0.5;
    BlockPlace at{static_cast<int>(std::floor(from.x)), static_cast<int>(std::floor(from.y)), static_cast<int>(std::floor(from.z))};
    BlockPlace before = at;
    std::array<int*, 3> index{&at.x, &at.y, &at.z};
    std::array<double, 3> next{}, step{};
    for (int d = 0; d < 3; ++d) {
        const auto i = static_cast<std::size_t>(d);
        const double speed = part(direction, d);
        constexpr double never = std::numeric_limits<double>::infinity();
        step[i] = speed == 0 ? never : 1 / std::abs(speed);
        const double whole = std::floor(part(from, d));
        next[i] = speed == 0 ? never : (speed > 0 ? whole + 1 - part(from, d) : part(from, d) - whole) * step[i];
    }
    for (double distance = 0; distance <= furthest;) {
        std::optional<Touch> best;
        if (const BlockId id = grid.at(at); id != air && (fluidsToo || grid.kinds().kind(id).fluid.empty())) {
            best = sideHit(grid.shapeAt(at), at, from, direction, furthest);
        }
        int panel = -1;
        const Panels panels = grid.panelsAt(at);
        for (int side = 0; side < 6 && panels != Panels{}; ++side) {
            if (panels[static_cast<std::size_t>(side)] == air) continue;
            const auto touch = sideHit(panelBox(side), at, from, direction, furthest);
            if (!touch || (best && best->distance <= touch->distance)) continue;
            best = touch;
            panel = side;
        }
        if (best) {
            const Vec3 point = plus(from, times(direction, best->distance)), inWorld{point.x - 0.5, point.y, point.z - 0.5};
            if (best->side < 0) return BlockHit{at, at, panel, -1, inWorld}; // it begins inside
            // From the other side of its own place, a panel is hit where there is still room.
            if (panel >= 0 && best->side == (panel ^ 1) && isEmpty(at)) return BlockHit{at, at, panel, best->side, inWorld};
            const BlockPlace next_ = placeBeside(at, best->side);
            return BlockHit{at, isEmpty(next_) ? next_ : isEmpty(before) ? before : at, panel, best->side, inWorld};
        }
        before = at;
        const auto d = static_cast<std::size_t>(std::min_element(next.begin(), next.end()) - next.begin());
        distance = next[d];
        next[d] += step[d];
        *index[d] += part(direction, static_cast<int>(d)) > 0 ? 1 : -1;
    }
    return std::nullopt;
}

} // namespace accursed
