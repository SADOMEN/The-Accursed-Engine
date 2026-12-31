// Made by AI
#include "accursed/ai/ai.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <queue>
#include <tuple>

#include "accursed/kernel/kernel.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double wanderPart = 0.5;                  // of its speed, when an NPC is only walking around
constexpr double shortestRest = 1, longestRest = 4; // seconds between two walks
constexpr double longestWalk = 12;                  // seconds before an NPC picks another place
constexpr double givesUp = 1.5;                     // times how near a player had to come, before an NPC stops chasing
constexpr double followsTo = 2.5;                   // meters between a follower and the player
constexpr std::size_t determinedSteps = 2000;       // the same for those who are determined
constexpr double worthIt = 1.5;                      // meters nearer that they have to get for that
constexpr double hurtCosts = 20;                    // meters around that are better than one through something that hurts
constexpr std::size_t mostSteps = 500;              // places a path looks at before it gives up

// Walks around its home, and comes after a player who is near.
class Roamer : public Mind {
public:
    Thought think(const MindView& view) override {
        left_ -= view.seconds;
        const bool was = std::exchange(hunting_, false);
        if (!view.players.empty() && view.players.front().distance < view.chases * (was ? givesUp : 1)) {
            hunting_ = true;
            goal_ = view.players.front().position;
        } else if (view.called && view.chases > 0) {
            wanders_ = false;
            return {view.called, 1, false};
        }
        if (hunting_) {
            wanders_ = false;
            return {goal_, 1, true};
        }
        if (was) left_ = shortestRest;
        if (wanders_ && (view.arrived || view.stuck || left_ <= 0)) {
            wanders_ = false;
            left_ = view.chance(shortestRest, longestRest);
        }
        if (!wanders_ && left_ <= 0 && view.wanders > 0) {
            goal_ = pick(view);
            wanders_ = true;
            left_ = longestWalk;
        }
        return wanders_ ? Thought{goal_, wanderPart, false} : Thought{};
    }

private:
    static Vec3 pick(const MindView& view) {
        if (!view.deep) return geometry::plus(view.home, {view.chance(-view.wanders, view.wanders), 0, 0});
        const double angle = view.chance(0, 2 * std::numbers::pi), out = view.wanders * std::sqrt(view.chance(0, 1));
        return geometry::plus(view.home, {std::cos(angle) * out, 0, std::sin(angle) * out});
    }

    double left_ = shortestRest;
    bool hunting_ = false, wanders_ = false;
    Vec3 goal_;
};

// Comes after a player who is near, and goes back home afterwards.
class Guard final : public Mind {
public:
    Thought think(const MindView& view) override {
        const double near_ = view.chases > 0 ? view.chases : 8;
        const bool was = std::exchange(hunting_, false);
        if (!view.players.empty() && view.players.front().distance < near_ * (was ? givesUp : 1)) {
            hunting_ = true;
            return {view.players.front().position, 1, true};
        }
        if (view.called) return {view.called, 1, false};
        const Vec3 way = geometry::minus(view.home, view.position);
        return std::hypot(way.x, way.z) > 0.5 ? Thought{view.home, wanderPart, false} : Thought{};
    }

private:
    bool hunting_ = false;
};

// Stays close to the player.
class Follower final : public Mind {
public:
    Thought think(const MindView& view) override {
        if (view.players.empty()) return {};
        const auto& player = view.players.front();
        if (player.distance > followsTo * 1.5) walks_ = true;
        if (player.distance < followsTo) walks_ = false;
        return walks_ ? Thought{player.position, player.distance > 2 * followsTo ? 1 : 0.7, false} : Thought{};
    }

private:
    bool walks_ = false;
};

// Runs away from a player who is near, and walks around when nobody is.
class Coward final : public Roamer {
public:
    Thought think(const MindView& view) override {
        const double near_ = view.chases > 0 ? view.chases : 6;
        if (view.players.empty() || view.players.front().distance >= near_) {
            MindView calm = view;
            calm.players.clear();
            calm.called.reset();
            return Roamer::think(calm);
        }
        Vec3 way = geometry::minus(view.position, view.players.front().position);
        way.y = 0;
        if (!view.deep) way.z = 0;
        const double length = std::hypot(way.x, way.z);
        way = length > 0.01 ? geometry::times(way, 1 / length) : Vec3{1, 0, 0};
        // Along a wall when it cannot go further back.
        if (view.stuck && view.deep) way = {way.z, 0, -way.x};
        return {geometry::plus(view.position, geometry::times(way, 4)), 1, false};
    }
};

class AiModule final : public Module, public Ai {
public:
    AiModule() {
        minds_.add("roamer", [] { return std::make_unique<Roamer>(); });
        minds_.add("guard", [] { return std::make_unique<Guard>(); });
        minds_.add("follower", [] { return std::make_unique<Follower>(); });
        minds_.add("coward", [] { return std::make_unique<Coward>(); });
    }

    ModuleInfo info() const override { return {"AI_accursed-ai", {0, 1}, {{"ai", {1, 1}}}, {}}; }
    void start(Kernel& kernel) override { kernel.provide<Ai>(*this); }
    PartShelf<Mind>& minds() override { return minds_; }

    // Looks at places one meter apart, the ones that seem shortest first.
    std::vector<Vec3> findPath(const PathAsk& ask) const override {
        const double half = ask.size.y / 2, wide = std::max(ask.size.x, ask.size.z) / 2 - 0.05;
        const auto free = [&](const Vec3& at) { return !ask.solid({at.x - wide, at.y - half + 0.05, at.z - wide}, {at.x + wide, at.y + half - 0.05, at.z + wide}); };
        const auto floor_ = [&](const Vec3& at, double down) { return ask.solid({at.x - wide, at.y - half - down - 0.1, at.z - wide}, {at.x + wide, at.y - half - down, at.z + wide}); };

        const auto bad = [&](const Vec3& at) { return ask.hurts && ask.hurts({at.x - wide, at.y - half, at.z - wide}, {at.x + wide, at.y + half - 0.05, at.z + wide}); };
        const bool begunBadly = bad(ask.from);

        using Key = std::tuple<int, int, int>; // steps from the start. Heights are whole meters as well
        struct Known {
            double cost = 0;
            Key before;
            bool done = false;
        };
        const auto placeOf = [&](const Key& key) { return Vec3{ask.from.x + std::get<0>(key), ask.from.y + std::get<1>(key), ask.from.z + std::get<2>(key)}; };
        const auto guess = [&](const Key& key) {
            const Vec3 way = geometry::minus(ask.to, placeOf(key));
            return std::hypot(way.x, way.z);
        };
        std::map<Key, Known> known{{Key{}, {0, Key{}, false}}};
        using Entry = std::pair<double, Key>;
        std::priority_queue<Entry, std::vector<Entry>, std::greater<>> open;
        open.push({guess(Key{}), Key{}});
        const auto wayTo = [&](const Key& last) {
            std::vector<Vec3> path;
            for (Key at = last; at != Key{}; at = known.at(at).before) path.push_back(placeOf(at));
            std::reverse(path.begin(), path.end());
            return path;
        };
        Key nearest{};
        for (std::size_t looked = 0; !open.empty() && looked < (ask.determined ? determinedSteps : mostSteps);) {
            const Key now = open.top().second;
            open.pop();
            Known& here = known.at(now);
            if (std::exchange(here.done, true)) continue;
            ++looked;
            if (guess(now) < 0.8) {
                std::vector<Vec3> path = wayTo(now);
                if (path.empty() || std::abs(ask.to.y - path.back().y) < 1.5) path.push_back(ask.to);
                return path;
            }
            if (guess(now) < guess(nearest)) nearest = now;
            const Vec3 from = placeOf(now);
            const double cost = here.cost;
            for (int dx = -1; dx <= 1; ++dx) {
                for (int dz = -1; dz <= 1; ++dz) {
                    if (dx == 0 && dz == 0) continue;
                    const Vec3 ahead = geometry::plus(from, {static_cast<double>(dx), 0, static_cast<double>(dz)});
                    std::optional<int> rises;
                    if (free(ahead)) {
                        // Not around the corner of a wall.
                        if (dx != 0 && dz != 0 && (!free({ahead.x, from.y, from.z}) || !free({from.x, from.y, ahead.z}))) continue;
                        for (int down = 0; down <= static_cast<int>(ask.deepestDrop) && !rises; ++down) {
                            if (floor_(ahead, down)) rises = -down;
                        }
                    } else if (ask.jumps && dx * dz == 0 && free({ahead.x, ahead.y + 1, ahead.z}) && free({from.x, from.y + 1, from.z})) rises = 1;
                    if (!rises) continue;
                    // Also on the way down.
                    bool hurt = false;
                    for (int level = std::max(*rises, 0); level >= std::min(*rises, 0) && !hurt; --level) hurt = (*rises <= 0 || level == *rises) && bad({ahead.x, ahead.y + level, ahead.z});
                    // Its sides must not get into anything at a corner either.
                    if (dx != 0 && dz != 0) hurt = hurt || bad({ahead.x, from.y, from.z}) || bad({from.x, from.y, ahead.z});
                    if (hurt && !begunBadly) continue;
                    const Key next{std::get<0>(now) + dx, std::get<1>(now) + *rises, std::get<2>(now) + dz};
                    const double total = cost + std::hypot(dx, dz) + std::abs(*rises) * 0.5 + (hurt ? hurtCosts : 0);
                    const auto [found, isNew] = known.try_emplace(next, Known{total, now, false});
                    if (!isNew) {
                        if (found->second.done || found->second.cost <= total) continue;
                        found->second.cost = total;
                        found->second.before = now;
                    }
                    open.push({total + guess(next), next});
                }
            }
        }
        return ask.determined && guess(nearest) < guess(Key{}) - worthIt ? wayTo(nearest) : std::vector<Vec3>{};
    }

private:
    PartShelf<Mind> minds_{"mind"};
};

} // namespace

std::unique_ptr<Module> makeAi() { return std::make_unique<AiModule>(); }

} // namespace accursed
