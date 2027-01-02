// Made by AI
#pragma once

// Dungeons that are planned from their stairs, as houses are. One floor is joined to the next by a flight along the wall
// of two rooms above each other, and nothing else goes where the way up to the surface is. Some rooms are grand halls,
// four times as large and twice as high. 'makers.hpp' includes this.

namespace accursed {

class Halls {
public:
    Halls(const Maker& kind, const Dice& dice, int ox, int oz, int lowest, const SurfaceAt& surface)
        : kind_(kind), dice_(dice), ox_(ox), oz_(oz), surface_(surface), step_(kind.tall + 3), half_(std::max({kind.most / 2, (step_ + 2) / 2, 4})), pitch_(2 * half_ + 5),
          furthest_(std::max((kind.reach - half_ - 1) / pitch_, 1)), top_(std::max(surface(ox, oz) - kind.depth, lowest + 5 + step_ * (kind.floors - 1))) {}

    Made make() {
        findWayUp();
        plan();
        for (const auto& place : places_) carve(place);
        carveWays();
        for (const auto& flight : flights_) carve(flight);
        carveWayUp();
        close();
        if (out_ && kind_.entrance) makeEntrance(kind_, dice_.other(1), made_, outX_, outZ_, outY_, outAlong_, ways[up_], surface_);
        hangTorches();
        furnish();
        // Nothing hangs in the way of those who climb.
        for (const auto& [x, y, z] : heads_) made_[{x, z}][y] = air;
        return std::move(made_);
    }

private:
    using Cell = std::array<int, 3>; // of the grid: x, z and the floor, from the top
    enum class Side { free, way, stairs };
    struct Place {
        int x = 0, z = 0, level = 0;
        int wide = 0, deep = 0; // from its middle to its sides, when it is not a hall
        int tall = 0;
        bool hall = false; // then it has the next place each way too
        int ends = 0;      // how many ways there are
        std::array<Side, 4> sides{};
        const RoomTheme* theme = nullptr;
    };
    struct Flight {
        std::size_t upper = 0, lower = 0, side = 0;
        int mirror = 1;
    };

    // ---- The plan ----

    [[nodiscard]] int levelY(int level) const { return top_ - level * step_; }
    [[nodiscard]] Room roomOf(const Place& place) const {
        const int x = ox_ + place.x * pitch_, z = oz_ + place.z * pitch_, more = place.hall ? pitch_ : 0;
        return {x - place.wide, x + place.wide + more, z - place.deep, z + place.deep + more, levelY(place.level), kind_.tall};
    }
    // How high the way up is that far outside of the first room. It has a place to rest after eight steps.
    [[nodiscard]] static int climbed(int away, bool rests) {
        if (away <= 1) return 0; // a free place before the first step
        const int steps = away - 2;
        return rests ? steps / 10 * 8 + std::min(steps % 10 + 1, 8) : steps + 1;
    }
    void findWayUp() {
        // Large enough for a flight down.
        Place first{.wide = std::max(size(), (step_ + 2) / 2), .deep = std::max(size(), (step_ + 2) / 2), .tall = kind_.tall};
        const auto begin = static_cast<std::size_t>(dice_.from(0, 3));
        up_ = begin;
        for (const bool rests : {true, false}) {
            for (std::size_t i = 0; i < 4 && !out_; ++i) {
                up_ = (begin + i) % 4;
                rests_ = rests;
                const auto [dx, dz] = ways[up_];
                flat_ = dx != 0 ? first.wide : first.deep;
                for (int along = flat_; along <= kind_.reach - 9 && !out_; ++along) {
                    outX_ = ox_ + dx * along;
                    outZ_ = oz_ + dz * along;
                    outY_ = top_ + climbed(along - flat_, rests);
                    outAlong_ = along - flat_;
                    out_ = outY_ >= surface_(outX_, outZ_);
                }
            }
        }
        first.sides[up_] = Side::stairs;
        add(first);
    }
    int size() { return dice_.from(kind_.fewest, kind_.most) / 2; }
    std::size_t add(const Place& place) {
        const int more = place.hall ? 1 : 0;
        for (int x = 0; x <= more; ++x) {
            for (int z = 0; z <= more; ++z) {
                at_[{place.x + x, place.z + z, place.level}] = places_.size();
                if (place.hall) filled_.insert({place.x + x, place.z + z, place.level - 1}); // it is that high
            }
        }
        places_.push_back(place);
        return places_.size() - 1;
    }
    [[nodiscard]] bool isFree(int x, int z, int level) const {
        if (std::abs(x) > furthest_ || std::abs(z) > furthest_ || at_.contains({x, z, level}) || filled_.contains({x, z, level})) return false;
        const auto [dx, dz] = ways[up_];
        return level > 0 || x * dz != 0 || z * dx != 0 || x * dx + z * dz < 0; // the way up stays free
    }
    void plan() {
        int halls = 0, deepest = 0;
        ThemeCards grand(kind_.halls);
        for (int i = 0; i < kind_.rooms * 40; ++i) {
            const bool full = static_cast<int>(places_.size()) >= kind_.rooms;
            if (full && halls >= kind_.grand && deepest + 1 >= kind_.floors) break;
            std::size_t from = static_cast<std::size_t>(dice_.from(0, static_cast<int>(places_.size()) - 1));
            const bool deeper = deepest + 1 < kind_.floors && static_cast<int>(places_.size()) * kind_.floors >= kind_.rooms * (deepest + 1);
            if (dice_.roll() < (deeper ? 0.6 : 0.1)) {
                if ((!full || deeper) && goDown(from)) deepest = std::max(deepest, places_.back().level);
                continue;
            }
            int x = places_[from].x, z = places_[from].z;
            const int level = places_[from].level;
            if (places_[from].hall) x += dice_.from(0, 1), z += dice_.from(0, 1);
            const auto side = static_cast<std::size_t>(dice_.from(0, 3));
            const auto [dx, dz] = ways[side];
            const int nextX = x + dx, nextZ = z + dz;
            if (places_[from].sides[side] == Side::stairs) continue;
            std::size_t to = 0;
            if (const auto there = at_.find({nextX, nextZ, level}); there != at_.end()) {
                // Now and then there is another way around.
                to = there->second;
                if (to == from || places_[to].sides[(side + 2) % 4] == Side::stairs || dice_.roll() > 0.1) continue;
            } else if (halls < kind_.grand && !kind_.halls.empty() && (full || (places_.size() > 2 && dice_.roll() < 0.5))) {
                const auto hall = hallAt(nextX, nextZ, level, dx, dz);
                if (!hall) continue;
                to = add(*hall);
                places_[to].theme = grand.next(dice_, RoomTheme::Level::any);
                ++halls;
            } else {
                if (full || !isFree(nextX, nextZ, level)) continue;
                to = add({.x = nextX, .z = nextZ, .level = level, .wide = size(), .deep = size(), .tall = kind_.tall});
            }
            places_[from].sides[side] = places_[to].sides[(side + 2) % 4] = Side::way;
            ++places_[from].ends;
            ++places_[to].ends;
            corridors_.push_back({x, z, level, static_cast<int>(side)});
        }
    }
    // A flight along a wall where no way goes. When there is one from the floor above, this one is across from it.
    bool goDown(std::size_t from) {
        const Place above = places_[from];
        if (above.hall || above.level + 1 >= kind_.floors || !isFree(above.x, above.z, above.level + 1)) return false;
        const auto coming = std::find_if(flights_.begin(), flights_.end(), [&](const Flight& one) { return one.lower == from; });
        const auto begin = static_cast<std::size_t>(dice_.from(0, 3));
        for (std::size_t i = 0; i < 4; ++i) {
            const std::size_t side = (begin + i) % 4;
            if (above.sides[side] != Side::free || (coming != flights_.end() && side != (coming->side + 2) % 4)) continue;
            const bool alongZ = ways[side].first != 0;
            int &along = alongZ ? places_[from].deep : places_[from].wide, &across = alongZ ? places_[from].wide : places_[from].deep;
            along = std::max(along, (step_ + 2) / 2);
            across = std::max(across, 4);
            places_[from].sides[side] = Side::stairs;
            ++places_[from].ends;
            Place below{.x = above.x, .z = above.z, .level = above.level + 1, .wide = places_[from].wide, .deep = places_[from].deep, .tall = kind_.tall, .ends = 1};
            below.sides[side] = Side::stairs;
            const std::size_t lower = add(below);
            flights_.push_back({from, lower, side, dice_.roll() < 0.5 ? -1 : 1});
            return true;
        }
        return false;
    }
    // Where a grand hall fits that one comes into at x, z.
    std::optional<Place> hallAt(int x, int z, int level, int dx, int dz) {
        const int aside = dice_.roll() < 0.5 ? -1 : 1;
        for (const int way : {aside, -aside}) {
            Place hall{.x = std::min(x, x + dx + (dz != 0 ? way : 0)), .z = std::min(z, z + dz + (dx != 0 ? way : 0)), .level = level, .wide = half_, .deep = half_, .tall = 2 * kind_.tall + 2, .hall = true};
            bool fits = true;
            for (int i = 0; i < 4 && fits; ++i) fits = isFree(hall.x + i % 2, hall.z + i / 2, level) && (level == 0 || isFree(hall.x + i % 2, hall.z + i / 2, level - 1));
            if (!fits) continue;
            const Room room = roomOf(hall);
            if (level == 0) {
                // It does not come out of the ground.
                for (int ax = room.fromX - 1; ax <= room.toX + 1; ++ax) {
                    for (int az = room.fromZ - 1; az <= room.toZ + 1; ++az) hall.tall = std::min(hall.tall, surface_(ax, az) - room.y - 3);
                }
            }
            if (hall.tall >= 2 * kind_.tall) return hall;
        }
        return std::nullopt;
    }

    // ---- Digging ----

    void open(int x, int y, int z) { open_.insert({x, y, z}); }
    // How high a hall is there: higher towards its middle.
    [[nodiscard]] int heightAt(const Place& place, const Room& room, int x, int z) const {
        if (!place.hall || shapeOf(place) == RoomTheme::Shape::gallery) return place.tall;
        const int in = std::min({x - room.fromX, room.toX - x, z - room.fromZ, room.toZ - z});
        if (shapeOf(place) != RoomTheme::Shape::dome) return std::min(kind_.tall + in, place.tall);
        const double radius = (room.toX - room.fromX + 1) / 2.0, ax = (x - (room.fromX + room.toX) / 2.0) / radius, az = (z - (room.fromZ + room.toZ) / 2.0) / radius;
        return kind_.tall + static_cast<int>(std::lround((place.tall - kind_.tall) * std::sqrt(std::max(1 - ax * ax - az * az, 0.0))));
    }
    [[nodiscard]] static RoomTheme::Shape shapeOf(const Place& place) { return place.theme ? place.theme->shape : RoomTheme::Shape::columns; }
    void carve(const Place& place) {
        const Room room = roomOf(place);
        for (int x = room.fromX; x <= room.toX; ++x) {
            for (int z = room.fromZ; z <= room.toZ; ++z) {
                // The corners of a dome are cut off.
                if (place.hall && shapeOf(place) == RoomTheme::Shape::dome && std::min(x - room.fromX, room.toX - x) + std::min(z - room.fromZ, room.toZ - z) < 3) continue;
                for (int y = 0; y < heightAt(place, room, x, z); ++y) open(x, room.y + y, z);
            }
        }
    }
    void carveWays() {
        for (const auto& [x, z, level, side] : corridors_) {
            const auto [dx, dz] = ways[static_cast<std::size_t>(side)];
            for (int along = 0; along <= pitch_; ++along) {
                for (int aside = 0; aside <= 1; ++aside) {
                    const int laneX = ox_ + x * pitch_ + dx * along + (dz != 0 ? aside : 0), laneZ = oz_ + z * pitch_ + dz * along + (dx != 0 ? aside : 0);
                    lanes_.insert({laneX, levelY(level), laneZ});
                    for (int y = 0; y < 3; ++y) open(laneX, levelY(level) + y, laneZ);
                    if (aside == 1 && along == pitch_ / 2) torches_.push_back({{laneX, levelY(level) + 1, laneZ}, looking(dz != 0 ? -1 : 0, dx != 0 ? -1 : 0)});
                }
            }
        }
    }
    void carve(const Flight& flight) {
        const Place& upper = places_[flight.upper];
        const auto [wx, wz] = ways[flight.side];
        const int ux = -wz * flight.mirror, uz = wx * flight.mirror, along = ux != 0 ? upper.wide : upper.deep, across = ux != 0 ? upper.deep : upper.wide;
        const int low = levelY(upper.level + 1), high = levelY(upper.level);
        const auto place = [&, wx = wx, wz = wz](int u, int v) { return std::pair{ox_ + upper.x * pitch_ + ux * u + wx * v, oz_ + upper.z * pitch_ + uz * u + wz * v}; };
        for (int i = 0; i < step_; ++i) {
            for (const int v : {across - 1, across}) {
                const auto [x, z] = place(-along + 1 + i, v);
                for (int y = low; y <= low + i; ++y) open_.erase({x, y, z});
                steps_[{x, low + i, z}] = looking(-ux, -uz);
                for (int y = low + i + 1; y <= low + i + 4; ++y) {
                    open(x, y, z);
                    heads_.insert({x, y, z});
                }
            }
        }
        // One can walk on from both of its ends.
        for (int v = across - 2; v <= across; ++v) {
            keep_[flight.lower].insert(place(-along, v));
            for (int u = step_ + 1 - along; u <= std::min(step_ + 2 - along, along); ++u) keep_[flight.upper].insert(place(u, v));
        }
        keep_[flight.lower].insert(place(-along + 1, across - 2));
        // A rail around the opening.
        for (int i = step_ - 6; i <= step_ - 2; ++i) {
            for (int v = across - 2; v <= across; ++v) {
                if (v > across - 2 && i != step_ - 6) continue;
                const auto [x, z] = place(-along + 1 + i, v);
                rails_.insert({x, high, z});
            }
        }
    }
    void carveWayUp() {
        if (!out_) return;
        const auto [dx, dz] = ways[up_];
        for (int along = 0; along <= flat_ + outAlong_; ++along) {
            const int y = top_ + climbed(along - flat_, rests_);
            for (int aside = 0; aside <= 1; ++aside) {
                const int x = ox_ + dx * along + (dz != 0 ? aside : 0), z = oz_ + dz * along + (dx != 0 ? aside : 0);
                lanes_.insert({x, y, z});
                for (int i = 0; i < 4; ++i) open(x, y + i, z);
                if (y > top_ + climbed(along - flat_ - 1, rests_)) steps_[{x, y - 1, z}] = looking(-dx, -dz);
                if (aside == 1 && along > flat_ && (along - flat_) % 8 == 4) torches_.push_back({{x, y + 2, z}, looking(dz != 0 ? -1 : 0, dx != 0 ? -1 : 0)});
            }
        }
    }
    // Walls and floors around all that is open.
    void close() {
        for (const auto& [x, y, z] : open_) made_[{x, z}][y] = air;
        for (const auto& [x, y, z] : open_) {
            for (int dx = -1; dx <= 1; ++dx) {
                for (int dy = -1; dy <= 1; ++dy) {
                    for (int dz = -1; dz <= 1; ++dz) {
                        if (y + dy >= surface_(x + dx, z + dz) || open_.contains({x + dx, y + dy, z + dz})) continue;
                        const bool under = dx == 0 && dz == 0 && dy == -1;
                        auto& column = made_[{x + dx, z + dz}];
                        if (const auto stair = steps_.find({x + dx, y + dy, z + dz}); under && kind_.stairs != air && stair != steps_.end()) column[y + dy] = {kind_.stairs, stair->second};
                        else if (under && kind_.floor != air) column[y + dy] = kind_.floor;
                        else if (!column.contains(y + dy)) column[y + dy] = dice_.oneOf(kind_.walls);
                    }
                }
            }
        }
        if (kind_.pillar == air) return;
        for (const auto& [x, y, z] : rails_) {
            if (isAir(x, y, z) && !isAir(x, y - 1, z)) made_[{x, z}][y] = kind_.pillar;
        }
    }
    void hangTorches() {
        if (kind_.torch == air) return;
        for (const auto& [place, turn] : torches_) {
            const auto& [x, y, z] = place;
            const int back = turned({0, 0.5, -0.5}, turn).x < -0.4 ? 1 : 0;
            // Only where there is a wall behind it.
            if (isAir(x, y, z) && !isAir(x + back, y, z + 1 - back)) made_[{x, z}][y] = {kind_.torch, turn};
        }
    }

    // ---- What is in the rooms ----

    [[nodiscard]] bool isAir(int x, int y, int z) const {
        const auto column = made_.find({x, z});
        if (column == made_.end()) return false;
        const auto found = column->second.find(y);
        return found != column->second.end() && found->second.block == air;
    }
    void furnish() {
        Dice more = dice_.other(2);
        ThemeCards themes(kind_.themes);
        for (std::size_t i = 0; i < places_.size(); ++i) {
            const Place& place = places_[i];
            const Room room = roomOf(place);
            // The ways in stay free.
            auto& keep = keep_[i];
            for (const auto& [x, y, z] : lanes_) {
                if (y == room.y && room.has(x, z) && std::min({x - room.fromX, room.toX - x, z - room.fromZ, room.toZ - z}) < 2) keep.insert({x, z});
            }
            if (place.hall) {
                if (place.theme) furnishHall(place, room, keep, more);
                continue;
            }
            if (kind_.lamp != air) made_[{ox_ + place.x * pitch_, oz_ + place.z * pitch_}][room.y + kind_.tall] = kind_.lamp;
            const RoomTheme* theme = themes.next(more, RoomTheme::Level::any);
            Decorator decorator(made_, more, room, keep, air);
            decorator.leaveWays(true);
            // Rooms at the end of a way are worth the walk.
            if (i > 0 && place.ends == 1) {
                for (int n = kind_.treasure.empty() ? 0 : more.from(1, 3); n > 0; --n) decorator.stand({more.oneOf(kind_.treasure), {}});
                if (theme && !theme->treasure.empty()) decorator.stand({more.oneOf(theme->treasure), {}});
            }
            if (theme) decorator.fill(*theme);
        }
    }
    void furnishHall(const Place& place, const Room& room, std::set<std::pair<int, int>>& keep, Dice& more) {
        using Shape = RoomTheme::Shape;
        RoomTheme theme = *place.theme;
        const int size = room.toX - room.fromX + 1, middle = size / 2, y = room.y;
        // From here on a goes away from the wall that has no way in, if there is one, and b along that.
        const auto quiet = static_cast<std::size_t>(std::find(place.sides.begin(), place.sides.end(), Side::free) - place.sides.begin());
        const auto [dx, dz] = ways[quiet < 4 ? (quiet + 2) % 4 : 0];
        const auto at = [&, dx = dx, dz = dz](int a, int b) {
            return dx != 0 ? std::pair{dx > 0 ? room.fromX + a : room.toX - a, room.fromZ + b} : std::pair{room.fromX + b, dz > 0 ? room.fromZ + a : room.toZ - a};
        };
        const auto set = [&](int a, int b, int up, MadeBlock block) { made_[at(a, b)][y + up] = block; };
        const auto clear = [&](int a, int b, int up) {
            const auto [x, z] = at(a, b);
            return isAir(x, y + up, z);
        };
        const auto kept = [&](int a, int b) { return keep.contains(at(a, b)); };
        const BlockId pillar = theme.pillar != air ? theme.pillar : kind_.walls.front(), floor = kind_.floor != air ? kind_.floor : kind_.walls.front();
        const auto column = [&](int a, int b, int to) {
            if (kept(a, b)) return;
            for (int up = 0; up < to && clear(a, b, up); ++up) set(a, b, up, up == 3 && kind_.lamp != air ? kind_.lamp : pillar);
        };
        // Lamps in the ceiling, and what hangs there.
        for (int a = 3; a < size - 1; a += 5) {
            for (int b = 3; b < size - 1; b += 5) {
                const auto [x, z] = at(a, b);
                const int high = heightAt(place, room, x, z);
                if (!clear(a, b, high - 1)) continue;
                if (kind_.lamp != air) set(a, b, high, kind_.lamp);
                if (!theme.ceiling.empty() && more.roll() < 0.5) set(a, b, high - 1, {more.oneOf(theme.ceiling), looking(0, -1)});
            }
        }
        if (theme.floor != air) {
            for (int a = 0; a < size; ++a) {
                for (int b = 0; b < size; ++b) {
                    if (clear(a, b, 0)) set(a, b, -1, theme.floor);
                }
            }
        }
        if (theme.shape == Shape::columns || theme.shape == Shape::dome) {
            for (int a = 6; a <= size - 6; a += 4) {
                for (const int b : {theme.shape == Shape::dome ? 5 : 4, theme.shape == Shape::dome ? size - 6 : size - 5}) column(a, b, place.tall);
            }
            for (int a = 0; a < size - 1 && theme.carpet != air; ++a) {
                for (const int b : {middle - 1, middle}) set(a, b, -1, theme.carpet);
            }
            if (quiet < 4) {
                // A stage at the end, with steps in front of it.
                for (int a = 0; a <= 4; ++a) {
                    for (int b = middle - 4; b <= middle + 3; ++b) {
                        const bool step = b >= middle - 2 && b <= middle + 1;
                        if (a < 4) set(a, b, 0, step && theme.carpet != air && (b == middle - 1 || b == middle) ? theme.carpet : floor);
                        else if (step) set(a, b, 0, kind_.stairs != air ? MadeBlock{kind_.stairs, looking(dx, dz)} : MadeBlock{floor});
                    }
                }
                for (int b = middle - 2; b <= middle + 1; ++b) keep.insert(at(5, b));
                prize(theme, [&](int i, MadeBlock block) { set(i == 0 ? 1 : 0, std::array{middle - 1, middle - 3, middle + 2}[static_cast<std::size_t>(i)], 1, block); }, looking(dx, dz), more);
            }
        } else if (theme.shape == Shape::pool) {
            // A basin with a bridge over it, and an island in the middle.
            const int from = 6, to = size - 7;
            for (int a = from - 1; a <= to + 1; ++a) {
                for (int b = from - 1; b <= to + 1; ++b) {
                    const bool rim = a < from || a > to || b < from || b > to, island = a >= middle - 2 && a <= middle + 1 && b >= middle - 2 && b <= middle + 1, bridge = b == middle - 1 || b == middle;
                    set(a, b, -3, kind_.walls.front());
                    for (const int up : {-2, -1}) {
                        if (rim || island || bridge || theme.pool == air) {
                            if (up == -2) set(a, b, up, kind_.walls.front());
                        } else {
                            set(a, b, up, theme.pool);
                            keep.insert(at(a, b));
                        }
                    }
                }
            }
            for (const int a : {from - 1, to + 1}) {
                for (const int b : {from - 1, to + 1}) column(a, b, place.tall);
            }
            for (const int a : {from - 1, to + 1}) {
                for (const int b : {middle - 1, middle}) keep.insert(at(a, b));
            }
            prize(theme, [&](int i, MadeBlock block) { set(std::array{middle, middle - 2, middle + 1}[static_cast<std::size_t>(i)], std::array{middle - 2, middle + 1, middle + 1}[static_cast<std::size_t>(i)], 0, block); }, looking(dx, dz), more);
        } else {
            gallery(place, room, keep, theme, set, at, column, floor, size, more);
        }
        // The furniture suits its walls and not its floor, which is too large to fill.
        theme.pieces = theme.pieces > 0 ? theme.pieces : size;
        theme.pillar = theme.floor = air;
        theme.ceilingChance = 0;
        if (theme.shape != Shape::gallery) theme.middle.clear();
        Decorator decorator(made_, more, room, keep, air);
        decorator.leaveWays(true);
        for (int n = kind_.treasure.empty() ? 0 : 2; n > 0; --n) decorator.stand({more.oneOf(kind_.treasure), {}});
        decorator.fill(theme);
    }
    // What a hall is there for, with treasure on both sides.
    template <typename Put> void prize(const RoomTheme& theme, const Put& put, BlockTurn turn, Dice& more) const {
        if (theme.throne != air) put(0, {theme.throne, turn});
        const auto& treasure = theme.treasure.empty() ? kind_.treasure : theme.treasure;
        for (int i = 1; i <= 2 && !treasure.empty(); ++i) put(i, {more.oneOf(treasure), turn});
    }
    // A floor halfway up along all walls, with a flight to it along one of them.
    template <typename Set, typename At, typename Column>
    void gallery(const Place& place, const Room& room, std::set<std::pair<int, int>>& keep, const RoomTheme& theme, const Set& set, const At& at, const Column& column, BlockId floor, int size, Dice& more) {
        const int wide = 4, tall = kind_.tall, steps = tall + 1, begin = size / 2 - steps / 2 - 1;
        const auto inward = [&](int a, int b) { return std::min({a, size - 1 - a, b, size - 1 - b}); };
        std::set<std::pair<int, int>> above; // what stays free there
        for (int a = 0; a < size; ++a) {
            for (int b = 0; b < size; ++b) {
                if (inward(a, b) >= wide) continue;
                set(a, b, tall, floor);
                if (inward(a, b) == wide - 1 && kind_.pillar != air) set(a, b, tall + 1, kind_.pillar);
                if (inward(a, b) == wide - 1 && (a % 5 == 3 || a == size - wide) && (b % 5 == 3 || b == size - wide)) column(a, b, tall);
            }
        }
        const auto [nearX, nearZ] = at(0, begin);
        const auto [nextX, nextZ] = at(0, begin + 1);
        const BlockTurn turn = looking(nearX - nextX, nearZ - nextZ);
        for (int i = 0; i < steps; ++i) {
            for (const int a : {0, 1}) {
                for (int up = 0; up < i; ++up) set(a, begin + i, up, kind_.walls.front());
                set(a, begin + i, i, kind_.stairs != air ? MadeBlock{kind_.stairs, turn} : MadeBlock{floor});
                const auto [x, z] = at(a, begin + i);
                for (int up = i + 1; up <= i + 4 && up < place.tall; ++up) {
                    set(a, begin + i, up, air);
                    heads_.insert({x, room.y + up, z});
                }
            }
        }
        for (int a = 0; a <= 2; ++a) {
            keep.insert(at(a, begin - 1));
            above.insert(at(a, begin + steps));
        }
        for (int i = -1; i <= steps; ++i) above.insert(at(2, begin + i)); // the passage next to the opening
        RoomTheme upstairs = theme;
        upstairs.pieces = size;
        upstairs.middle.clear();
        upstairs.pillar = upstairs.bars = upstairs.floor = air;
        upstairs.scatteredChance = 0;
        Room balcony = room;
        balcony.y = room.y + tall + 1;
        balcony.tall = place.tall - tall - 1;
        Decorator decorator(made_, more, balcony, above, air);
        decorator.leaveWays(true);
        const auto& treasure = theme.treasure.empty() ? kind_.treasure : theme.treasure;
        for (int i = 0; i < 2 && !treasure.empty(); ++i) decorator.stand({more.oneOf(treasure), {}});
        decorator.fill(upstairs);
    }

    const Maker& kind_;
    Dice dice_;
    int ox_, oz_;
    const SurfaceAt& surface_;
    int step_, half_, pitch_, furthest_, top_;
    std::size_t up_ = 0;
    bool out_ = false, rests_ = true;
    int outX_ = 0, outZ_ = 0, outY_ = 0, outAlong_ = 0, flat_ = 0;
    std::vector<Place> places_;
    std::vector<Flight> flights_;
    std::vector<std::array<int, 4>> corridors_; // from x, z of a level to this side
    std::map<Cell, std::size_t> at_;
    std::set<Cell> filled_; // by halls below
    std::set<std::array<int, 3>> open_, lanes_, rails_, heads_;
    std::map<std::array<int, 3>, BlockTurn> steps_;
    std::vector<std::pair<std::array<int, 3>, BlockTurn>> torches_;
    std::map<std::size_t, std::set<std::pair<int, int>>> keep_; // places that stay free in each room
    Made made_;
};

} // namespace accursed
