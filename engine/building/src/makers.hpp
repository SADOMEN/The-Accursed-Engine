// Made by AI
#pragma once

// Buildings and dungeons that are made from rooms, another one at every place. The same seed and
// place always give the same one.

#include <algorithm>
#include <array>
#include <functional>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "climate.hpp"

namespace accursed {

// What a [building] or a [dungeon] is made of.
struct Maker {
    bool dungeon = false;
    std::vector<BlockId> walls;    // one is picked for each block
    BlockId floor = air, roof = air, lamp = air, window = air; // window and lamp can be left out
    std::vector<BlockId> treasure; // blocks in rooms at the end of a way
    int fewest = 5, most = 9;      // of the inside of a room, or of the outside of a building
    int rooms = 10, floors = 1;
    int tall = 4;                  // inside
    int depth = 16;                // from the surface to the floor of the highest rooms
    int reach = 0;                 // furthest from its middle

    // One room with its walls, and then the way to the next one.
    [[nodiscard]] int pitch() const { return most + tall + 3; }
};

// Every block of one of them, by x and z, with the real height. Holes are air.
using Made = std::map<std::pair<int, int>, std::map<int, BlockId>>;
using SurfaceAt = std::function<int(int x, int z)>;

// The next number from 0 to 1 each time, for one place.
class Dice {
public:
    Dice(std::uint32_t seed, std::uint32_t what, int x, int z) : seed_(seed), what_(what), x_(x), z_(z) {}
    double roll() { return chance(seed_ + 977u * ++count_, x_, z_, what_); }
    int from(int low, int high) { return std::min(low + static_cast<int>(roll() * (high - low + 1)), high); }
    BlockId oneOf(const std::vector<BlockId>& all) { return all[static_cast<std::size_t>(from(0, static_cast<int>(all.size()) - 1))]; }

private:
    std::uint32_t seed_, what_, count_ = 0;
    int x_, z_;
};

constexpr std::array<std::pair<int, int>, 4> ways{std::pair{1, 0}, {0, 1}, {-1, 0}, {0, -1}};

// Rooms on a grid below the ground, joined by corridors. Another floor is reached by stairs, and
// one long flight of stairs leads up to the surface.
inline Made makeDungeon(const Maker& kind, Dice dice, int ox, int oz, int lowest, const SurfaceAt& surface) {
    struct Room {
        int x = 0, z = 0, level = 0; // on the grid of rooms
        int wide = 0, deep = 0;      // from its middle to its sides
        int ways = 0;
    };
    const int pitch = kind.pitch(), step = kind.tall + 3;
    const int top = std::max(surface(ox, oz) - kind.depth, lowest + 2 + step * (kind.floors - 1));
    const int furthest = std::max((kind.reach - pitch / 2 - 1) / pitch, 1);
    const auto up = ways[static_cast<std::size_t>(dice.from(0, 3))];
    std::set<std::array<int, 3>> open;
    const auto carve = [&](int x, int y, int z) { open.insert({x, y, z}); };

    std::map<std::array<int, 3>, std::size_t> at;
    std::vector<Room> rooms;
    const auto add = [&](int x, int z, int level) {
        at[{x, z, level}] = rooms.size();
        rooms.push_back({x, z, level, dice.from(kind.fewest, kind.most) / 2, dice.from(kind.fewest, kind.most) / 2});
    };
    add(0, 0, 0);
    for (int i = 0; i < kind.rooms * 20 && static_cast<int>(rooms.size()) < kind.rooms; ++i) {
        const std::size_t from = static_cast<std::size_t>(dice.from(0, static_cast<int>(rooms.size()) - 1));
        const Room room = rooms[from];
        const auto [dx, dz] = ways[static_cast<std::size_t>(dice.from(0, 3))];
        const int x = room.x + dx, z = room.z + dz;
        const bool down = room.level + 1 < kind.floors && dice.roll() < 0.3;
        const int level = room.level + (down ? 1 : 0);
        if (std::abs(x) > furthest || std::abs(z) > furthest || at.contains({x, z, level})) continue;
        // Stairs go through the space of the floors that they join.
        if (down && (at.contains({x, z, room.level}) || at.contains({room.x, room.z, level}))) continue;
        // The way up to the surface stays free.
        if (level == 0 && x * up.first >= 0 && z * up.second >= 0 && (up.first != 0 ? z == 0 : x == 0)) continue;
        if (down) at[{x, z, room.level}] = at[{room.x, room.z, level}] = rooms.size(); // nothing else fits there now
        add(x, z, level);
        ++rooms[from].ways;
        ++rooms.back().ways;
        const int startX = ox + room.x * pitch, startZ = oz + room.z * pitch, startY = top - room.level * step;
        // Down in the middle of the way, one block at a time.
        for (int along = 0; along <= pitch; ++along) {
            const int fallen = down ? std::clamp(along - (pitch - step) / 2, 0, step) : 0;
            for (int side = 0; side <= 1; ++side) {
                for (int y = 0; y < 3 + (down ? 1 : 0); ++y) carve(startX + dx * along + (dz != 0 ? side : 0), startY - fallen + y, startZ + dz * along + (dx != 0 ? side : 0));
            }
        }
    }
    for (const auto& room : rooms) {
        for (int x = -room.wide; x <= room.wide; ++x) {
            for (int z = -room.deep; z <= room.deep; ++z) {
                for (int y = 0; y < kind.tall; ++y) carve(ox + room.x * pitch + x, top - room.level * step + y, oz + room.z * pitch + z);
            }
        }
    }
    // Up to the surface, when it is near enough.
    std::set<std::array<int, 3>> stairs;
    bool out = false;
    for (int along = 0; along <= kind.reach - 2 && !out; ++along) {
        const int flat = up.first != 0 ? rooms[0].wide : rooms[0].deep, y = top + std::max(along - flat, 0);
        const int x = ox + up.first * along, z = oz + up.second * along;
        for (int side = 0; side <= 1; ++side) {
            for (int i = 0; i < 4; ++i) stairs.insert({x + (up.second != 0 ? side : 0), y + i, z + (up.first != 0 ? side : 0)});
        }
        out = y >= surface(x, z);
    }
    if (out) open.insert(stairs.begin(), stairs.end());

    Made made;
    for (const auto& [x, y, z] : open) made[{x, z}][y] = air;
    for (const auto& [x, y, z] : open) {
        for (int dx = -1; dx <= 1; ++dx) {
            for (int dy = -1; dy <= 1; ++dy) {
                for (int dz = -1; dz <= 1; ++dz) {
                    if (y + dy >= surface(x + dx, z + dz) || open.contains({x + dx, y + dy, z + dz})) continue;
                    const bool under = dx == 0 && dz == 0 && dy == -1;
                    auto& column = made[{x + dx, z + dz}];
                    if (under && kind.floor != air) column[y + dy] = kind.floor;
                    else if (!column.contains(y + dy)) column[y + dy] = dice.oneOf(kind.walls);
                }
            }
        }
    }
    for (std::size_t i = 0; i < rooms.size(); ++i) {
        const Room& room = rooms[i];
        const int x = ox + room.x * pitch, z = oz + room.z * pitch, y = top - room.level * step;
        if (kind.lamp != air) made[{x, z}][y + kind.tall] = kind.lamp;
        // Rooms at the end of a way are worth the walk.
        if (i > 0 && room.ways == 1 && !kind.treasure.empty()) {
            const int sx = dice.roll() < 0.5 ? -1 : 1, sz = dice.roll() < 0.5 ? -1 : 1;
            for (int n = dice.from(1, 3); n > 0; --n) made[{x + sx * (room.wide - n + 1), z + sz * room.deep}][y] = dice.oneOf(kind.treasure);
        }
    }
    return made;
}

// A house with a door, windows, floors with stairs between them, and a wall inside when it is wide
// enough. It stands on the highest ground below it, with walls down to the lowest.
inline Made makeBuilding(const Maker& kind, Dice dice, int ox, int oz, int lowest, const SurfaceAt& surface) {
    const int wide = dice.from(kind.fewest, kind.most) / 2, deep = dice.from(kind.fewest, kind.most) / 2, floors = dice.from(1, kind.floors), step = kind.tall + 1;
    const BlockId wall = dice.oneOf(kind.walls);
    int base = surface(ox, oz);
    for (int x = -wide; x <= wide; ++x) {
        for (int z = -deep; z <= deep; ++z) base = std::max(base, surface(ox + x, oz + z));
    }
    Made made;
    const auto set = [&](int x, int y, int z, BlockId block) { made[{ox + x, oz + z}][base + y] = block; };
    const auto edge = [&](int x, int z) { return std::abs(x) == wide || std::abs(z) == deep; };
    const int top = floors * step;
    for (int x = -wide; x <= wide; ++x) {
        for (int z = -deep; z <= deep; ++z) {
            for (int y = std::max(surface(ox + x, oz + z), lowest + 1) - base; y < 0; ++y) set(x, y, z, wall);
            set(x, -1, z, edge(x, z) ? wall : kind.floor);
            for (int y = 0; y < top; ++y) set(x, y, z, edge(x, z) ? wall : y % step == kind.tall && y != top - 1 ? kind.floor : air);
            // The roof gets higher towards the middle, along the longer way.
            const int in = wide < deep ? wide - std::abs(x) : deep - std::abs(z);
            for (int y = 0; y <= in / 2; ++y) set(x, top - 1 + y, z, kind.roof);
        }
    }
    for (int floor = 0; floor < floors; ++floor) {
        for (int x = -wide; x <= wide; ++x) {
            for (int z = -deep; z <= deep; ++z) {
                const bool corner = std::abs(x) == wide && std::abs(z) == deep;
                const int along = std::abs(x) == wide ? z : x;
                if (!edge(x, z) || corner || (along & 1) != 0 || std::max(std::abs(x) - wide, std::abs(z) - deep) != 0 || std::abs(along) == (std::abs(x) == wide ? deep : wide) - 1) continue;
                if (dice.roll() < 0.75) set(x, floor * step + 1, z, kind.window);
            }
        }
        if (kind.lamp != air) set(0, floor * step + kind.tall, 0, kind.lamp);
        // A wall inside, with an opening.
        if (wide >= 5) {
            const int at = dice.from(0, 1) * 2 + 1, gap = dice.from(-deep + 2, deep - 3);
            for (int z = -deep + 1; z < deep; ++z) {
                for (int y = 0; y < kind.tall; ++y) {
                    if ((z != gap && z != gap + 1) || y > 2) set(at, floor * step + y, z, wall);
                }
            }
        }
    }
    // Stairs along the wall, from the other end on each floor.
    for (int floor = 0; floor + 1 < floors; ++floor) {
        const int way = floor % 2 == 0 ? 1 : -1, z = floor % 2 == 0 ? deep - 1 : -deep + 1;
        const int start = -way * (wide - 1);
        for (int i = 0; i < step && std::abs(start + way * i) < wide; ++i) {
            const int x = start + way * i;
            for (int y = 0; y < step + 2 && floor * step + y < top - 1; ++y) set(x, floor * step + y, z, y == i ? kind.floor : air);
        }
    }
    // The door, with steps down to the ground.
    const auto [dx, dz] = ways[static_cast<std::size_t>(dice.from(0, 3))];
    const int doorX = dx * wide, doorZ = dz * deep;
    for (int y = 0; y < 3; ++y) set(doorX, y, doorZ, air);
    for (int i = 1; i <= kind.reach - std::max(wide, deep); ++i) {
        const int x = doorX + dx * i, z = doorZ + dz * i, ground = surface(ox + x, oz + z) - base;
        if (ground > 0 && i <= 2) {
            for (int y = 0; y < 4; ++y) set(x, y, z, air); // out of the hill
            continue;
        }
        if (ground >= 1 - i) break;
        for (int y = 1 - i; y < 4; ++y) set(x, y, z, air);
        for (int y = ground; y <= -i; ++y) set(x, y, z, wall);
    }
    return made;
}

} // namespace accursed
