// Made by AI
#pragma once

// Ships that players build: which blocks belong to one, what it can do, and whether something is in its way. They fly,
// sail or roll as one thing, and are blocks again when they stop.

#include <algorithm>
#include <cmath>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <sstream>
#include <string>
#include <vector>

#include "accursed/blocks/block_grid.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed::ships {

// What a [ship] does, by the name of its block.
struct PartKind {
    double lifts = 0, wings = 0; // how many blocks it carries, always or only when the ship is fast
    double pushes = 0;
};
struct Piece {
    BlockPlace at; // from the middle of its lowest layer, with the front at -z
    BlockId block = air;
    BlockTurn turn;
    std::map<std::string, int> inside = {}; // what a chest or another station keeps
    std::string kept = {};                  // the recipe that it goes on with
};
struct Ship {
    std::vector<Piece> pieces;
    double lifts = 0, wings = 0, pushes = 0;
};

inline const std::array<BlockPlace, 6>& ways() {
    static const std::array<BlockPlace, 6> all{BlockPlace{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
    return all;
}
inline BlockPlace sum(const BlockPlace& a, const BlockPlace& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
// Around the middle, by quarters.
inline BlockPlace around(const BlockPlace& at, double degrees) {
    const Vec3 to = geometry::apply(geometry::rotation({0, degrees, 0}), {static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z)});
    return {static_cast<int>(std::lround(to.x)), static_cast<int>(std::lround(to.y)), static_cast<int>(std::lround(to.z))};
}

// The helm, the blocks that join which are connected to it, and what somebody built onto those. Nothing when it is too much.
inline std::optional<std::vector<BlockPlace>> partsOf(const BlockGrid& grid, const BlockPlace& helm, const std::set<BlockId>& joins, const std::set<BlockId>& stays, std::size_t most) {
    std::vector<BlockPlace> all{helm};
    std::set<BlockPlace> seen{helm};
    int lowest = 1 << 30;
    // First everything that joins, and then what was built onto it. What is below all of that is only what it stands on.
    const auto look = [&](const BlockPlace& from, bool joining) {
        for (const auto& way : ways()) {
            const BlockPlace next = sum(from, way);
            const auto change = grid.changes().find(next);
            if (change == grid.changes().end() || change->second.block == air || seen.contains(next)) continue;
            const BlockId block = change->second.block;
            if (joins.contains(block) != joining || (!joining && next.y < lowest) || stays.contains(block) || !grid.kinds().kind(block).fluid.empty()) continue;
            if (all.size() >= most) return false;
            if (joining) lowest = std::min(lowest, next.y);
            seen.insert(next);
            all.push_back(next);
        }
        return true;
    };
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!look(all[i], true)) return std::nullopt;
    }
    for (std::size_t i = 1, joined = all.size(); i < joined; ++i) {
        if (!look(all[i], false)) return std::nullopt;
    }
    return all;
}

inline bool isFree(const BlockGrid& grid, const BlockPlace& at) {
    const BlockId block = grid.at(at);
    return block == air || (!grid.kinds().kind(block).solid && !grid.changes().contains(at)) || !grid.kinds().kind(block).fluid.empty();
}

// Only pieces with nothing on one of their sides can touch anything.
inline std::vector<BlockPlace> outsideOf(const Ship& ship) {
    std::set<BlockPlace> all;
    for (const auto& piece : ship.pieces) all.insert(piece.at);
    std::vector<BlockPlace> outside;
    for (const auto& at : all) {
        if (std::any_of(ways().begin(), ways().end(), [&](const BlockPlace& way) { return !all.contains(sum(at, way)); })) outside.push_back(at);
    }
    return outside;
}
// Places inside its hull, with walls on all four sides and a floor below. Water does not belong there.
inline std::vector<BlockPlace> hullOf(const Ship& ship) {
    // Along each row, the first and the last piece.
    using Ends = std::map<std::pair<int, int>, std::pair<int, int>>;
    Ends alongX, alongZ;
    std::map<std::pair<int, int>, int> lowest;
    std::set<BlockPlace> all;
    const auto add = [](Ends& ends, int a, int b, int at) {
        const auto [found, isNew] = ends.try_emplace({a, b}, at, at);
        if (!isNew) found->second = {std::min(found->second.first, at), std::max(found->second.second, at)};
    };
    for (const auto& piece : ship.pieces) {
        all.insert(piece.at);
        add(alongX, piece.at.y, piece.at.z, piece.at.x);
        add(alongZ, piece.at.y, piece.at.x, piece.at.z);
        const auto [found, isNew] = lowest.try_emplace({piece.at.x, piece.at.z}, piece.at.y);
        if (!isNew) found->second = std::min(found->second, piece.at.y);
    }
    std::vector<BlockPlace> inside;
    for (const auto& [row, ends] : alongX) {
        const auto& [y, z] = row;
        for (int x = ends.first + 1; x < ends.second; ++x) {
            const auto across = alongZ.find({y, x});
            const auto below = lowest.find({x, z});
            if (all.contains({x, y, z}) || across == alongZ.end() || z <= across->second.first || z >= across->second.second) continue;
            if (below != lowest.end() && below->second < y) inside.push_back({x, y, z});
        }
    }
    return inside;
}
// Whether the ground or a building is where these pieces would be. middle is the middle of the lowest layer.
inline bool hits(const BlockGrid& grid, const std::vector<BlockPlace>& pieces, const Vec3& middle, double heading) {
    const geometry::Rotation turn = geometry::rotation({0, heading, 0});
    for (const auto& piece : pieces) {
        const Vec3 at = geometry::plus(middle, geometry::apply(turn, {static_cast<double>(piece.x), static_cast<double>(piece.y), static_cast<double>(piece.z)}));
        for (const double x : {-0.35, 0.35}) {
            for (const double z : {-0.35, 0.35}) {
                for (const double y : {-0.46, 0.46}) {
                    const BlockId block = grid.at(blockAt({at.x + x, at.y + y, at.z + z}));
                    if (block != air && grid.kinds().kind(block).solid) return true;
                }
            }
        }
    }
    return false;
}

class Nothing final : public Landscape {
public:
    int surface(int, int) const override { return -1000; }
    void column(int, int, int, std::span<BlockId, chunkSize>) const override {}
    int lowest() const override { return -1000; }
    int highest() const override { return -1000; }
};
// All of it as one look, and its lamps.
inline std::pair<Look, std::vector<Light>> lookOf(const BlockGrid& grid, const Ship& ship) {
    BlockGrid own(std::shared_ptr<const BlockKinds>(std::shared_ptr<const BlockKinds>{}, &grid.kinds()), std::make_shared<Nothing>(), false);
    std::set<BlockPlace> chunks;
    for (const auto& piece : ship.pieces) {
        own.set(piece.at, piece.block, piece.turn);
        chunks.insert(BlockGrid::chunkOf(piece.at));
    }
    Look look{.parts = {}};
    std::vector<Light> lights;
    constexpr double wide = chunkSize;
    for (const auto& chunk : chunks) {
        const auto shape = own.chunkShape(chunk, false);
        Vec3 from = own.chunkMiddle(chunk);
        from.y -= 0.5; // the object is in the middle of the lowest layer
        for (const auto& mesh : {shape.solid, shape.clear}) {
            if (mesh) look.parts.push_back({.position = from, .size = {wide, wide, wide}, .color = {1, 1, 1}, .mesh = mesh, .skin = grid.kinds().picture()});
        }
        if (!grid.kinds().anyLight()) continue;
        for (Light light : own.chunkLights(chunk)) {
            light.position = geometry::plus(light.position, from);
            lights.push_back(light);
        }
    }
    return {std::move(look), std::move(lights)};
}

// "name,name;x y z turn number,..." with the number of a name.
inline std::string textOfShip(const BlockGrid& grid, const Ship& ship) {
    std::vector<BlockId> kinds;
    std::string names, places;
    for (const auto& piece : ship.pieces) {
        auto found = std::find(kinds.begin(), kinds.end(), piece.block);
        if (found == kinds.end()) {
            names += (kinds.empty() ? "" : ",") + grid.kinds().kind(piece.block).name;
            kinds.push_back(piece.block);
            found = kinds.end() - 1;
        }
        places += (places.empty() ? "" : ",") + std::to_string(piece.at.x) + " " + std::to_string(piece.at.y) + " " + std::to_string(piece.at.z) + " " + std::to_string(piece.turn.number) + " " + std::to_string(found - kinds.begin());
    }
    return names + ";" + places;
}
// Blocks that the game no longer has are left out.
inline Ship shipOf(const BlockGrid& grid, const std::string& text) {
    std::istringstream both(text);
    std::string names, places, one;
    std::getline(both, names, ';');
    std::getline(both, places);
    std::vector<std::optional<BlockId>> kinds;
    std::istringstream allNames(names), allPlaces(places);
    while (std::getline(allNames, one, ',')) kinds.push_back(grid.kinds().find(one));
    Ship ship;
    while (std::getline(allPlaces, one, ',') && ship.pieces.size() < 5000) {
        std::istringstream words(one);
        Piece piece;
        int turn = 0;
        std::size_t kind = 0;
        if (!(words >> piece.at.x >> piece.at.y >> piece.at.z >> turn >> kind) || turn < 0 || turn >= BlockTurn::ways || kind >= kinds.size() || !kinds[kind]) continue;
        if (std::max({std::abs(piece.at.x), std::abs(piece.at.y), std::abs(piece.at.z)}) > 5000) continue;
        piece.block = *kinds[kind];
        piece.turn = {static_cast<std::uint8_t>(turn)};
        ship.pieces.push_back(piece);
    }
    return ship;
}

// "number count item,..." and then "|number recipe,...", with the number of the piece.
inline std::string cargoOf(const Ship& ship) {
    std::string things, kept;
    for (std::size_t i = 0; i < ship.pieces.size(); ++i) {
        for (const auto& [item, count] : ship.pieces[i].inside) things += std::to_string(i) + " " + std::to_string(count) + " " + item + ",";
        if (!ship.pieces[i].kept.empty()) kept += std::to_string(i) + " " + ship.pieces[i].kept + ",";
    }
    return things + "|" + kept;
}
inline void load(Ship& ship, const std::string& text) {
    std::istringstream both(text);
    std::string things, kept, one;
    std::getline(both, things, '|');
    std::getline(both, kept);
    std::istringstream allThings(things), allKept(kept);
    while (std::getline(allThings, one, ',')) {
        std::istringstream words(one);
        std::size_t piece = 0;
        int count = 0;
        std::string item;
        if (words >> piece >> count && std::getline(words >> std::ws, item) && piece < ship.pieces.size() && count > 0) ship.pieces[piece].inside[item] = count;
    }
    while (std::getline(allKept, one, ',')) {
        std::istringstream words(one);
        std::size_t piece = 0;
        std::string recipe;
        if (words >> piece && std::getline(words >> std::ws, recipe) && piece < ship.pieces.size()) ship.pieces[piece].kept = recipe;
    }
}

} // namespace accursed::ships
