// Made by AI
// Moves bodies one direction at a time and stops them at the first thing in the
// way. This is simple, never lets fast bodies skip through walls, and suits
// box-shaped worlds.

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <utility>
#include <vector>

#include "accursed/kernel/kernel.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/world/world_module.hpp"
#include "body_grid.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double stepSeconds = 1.0 / 120; // physics always moves in equal steps, so it behaves the same on any computer
constexpr double longestUpdate = 0.25;    // after a long pause, skip ahead no further than this
constexpr double fastest = 200;           // units per second
constexpr double slowestBounce = 1;       // slower hits do not bounce, so things come to rest
constexpr double touchGap = 1e-4;         // closer than this counts as touching
constexpr double longestRay = 1000;       // meters
constexpr double rayPiece = 4;            // meters of a line that are compared with the terrain at once

double& part(Vec3& v, std::size_t direction) { return direction == 0 ? v.x : direction == 1 ? v.y : v.z; }
double part(const Vec3& v, std::size_t direction) { return direction == 0 ? v.x : direction == 1 ? v.y : v.z; }

bool isNumber(const Vec3& v) { return std::isfinite(v.x) && std::isfinite(v.y) && std::isfinite(v.z); }

using Pair = std::pair<ObjectId, ObjectId>;

struct SceneBodies {
    explicit SceneBodies(const PhysicsRules& given) : rules(given), grid(given.collides) {}
    PhysicsRules rules;
    std::function<double(const Vec3&)> pull; // a part of the gravity, or empty
    std::map<ObjectId, Moving> bodies; // in order, so the result is the same every time
    std::vector<Moving*> movers;       // those that can move, also in order
    std::vector<Pair> touching;        // sorted
    std::shared_ptr<const Terrain> terrain;
    bool paused = false;
    BodyGrid grid; // where they all are
    std::uint64_t changes = 0; // of the scene, when the bodies were last put where their objects are
    bool ordered = false;      // whether movers is right
    std::vector<Moving*> found, near; // kept to save time
};

// How far two boxes overlap in one direction. Negative is the gap between them.
double overlap(const Vec3& a, const Vec3& aSize, const Vec3& b, const Vec3& bSize, std::size_t direction) {
    return (part(aSize, direction) + part(bSize, direction)) / 2 -
           std::abs(part(a, direction) - part(b, direction));
}

class PhysicsModule final : public Module, public Physics {
public:
    PhysicsModule() {
        addRules("flat-shapes", [](const Environment&) {
            return PhysicsRules{{true, true, false}, {true, true, false}, {0, -25, 0}};
        });
        addRules("flat-shapes-with-depth", [](const Environment& environment) {
            // When z is height, things fall along z. Otherwise they keep their depth.
            const bool height = environment.style && environment.style->thirdDirection == "height";
            return height ? PhysicsRules{{true, true, true}, {true, true, true}, {0, 0, -25}}
                          : PhysicsRules{{true, true, true}, {true, true, false}, {0, -25, 0}};
        });
        addRules("solid-shapes", [](const Environment&) { return PhysicsRules{}; });
    }

    ModuleInfo info() const override {
        return {"AI_accursed-physics", {0, 1}, {{"physics", {1, 7}}}, {{"world", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        kernel_ = &kernel;
        world_ = &kernel.get<World>();
        sceneRemoved_ = kernel.messages().subscribe<SceneRemoved>(
            [this](const SceneRemoved& message) { scenes_.erase(message.scene); });
        kernel.provide<Physics>(*this);
    }

    void update(double seconds) override {
        waiting_ += std::clamp(seconds, 0.0, longestUpdate);
        std::vector<Touched> touched;
        std::vector<Parted> parted;
        while (waiting_ >= stepSeconds) {
            waiting_ -= stepSeconds;
            for (auto& [name, bodies] : scenes_) {
                Scene* scene = world_->findScene(name);
                if (!scene || bodies.paused) continue;
                follow(*scene, bodies);
                step(*scene, bodies, touched, parted);
            }
        }
        for (auto& [name, bodies] : scenes_) {
            if (Scene* scene = world_->findScene(name)) tell(*scene, bodies);
        }
        // Sent last, so a listener may freely change bodies and scenes.
        for (const auto& message : touched) kernel_->messages().publish(message);
        for (const auto& message : parted) kernel_->messages().publish(message);
    }

    void stop() noexcept override {
        sceneRemoved_.reset();
        scenes_.clear();
        waiting_ = 0;
        world_ = nullptr;
        kernel_ = nullptr;
    }

    void setBody(const std::string& scene, ObjectId object, const Body& body) override {
        const Scene& found = findScene(scene);
        if (!found.has(object)) {
            throw PhysicsError("Scene '" + scene + "' has no object " + std::to_string(object));
        }
        if (!isNumber(body.size) || body.size.x <= 0 || body.size.y <= 0 || body.size.z <= 0) {
            throw PhysicsError("A body's size must be more than zero in every direction");
        }
        if (!(body.bounce >= 0 && body.bounce <= 1)) throw PhysicsError("Bounce must be from 0 to 1");
        if (!(body.friction >= 0) || !std::isfinite(body.gravity) || !isNumber(body.velocity)) {
            throw PhysicsError("A body's friction, gravity or velocity is not usable");
        }
        SceneBodies& bodies = bodiesOf(scene);
        Moving& one = bodies.bodies[object];
        one.id = object;
        one.body = body;
        one.onGround = false;
        one.at = found.placement(object).position;
        bodies.grid.put(one);
        bodies.ordered = false;
    }

    void removeBody(const std::string& scene, ObjectId object) override {
        SceneBodies& bodies = bodiesOf(scene);
        const auto found = bodies.bodies.find(object);
        if (found == bodies.bodies.end()) throw noBody(scene, object);
        bodies.grid.take(found->second);
        bodies.bodies.erase(found);
        bodies.ordered = false;
    }

    const Body& body(const std::string& scene, ObjectId object) const override { return find(scene, object).body; }

    void setVelocity(const std::string& scene, ObjectId object, Vec3 velocity) override {
        if (!isNumber(velocity)) throw PhysicsError("A velocity is not a number");
        const_cast<Moving&>(find(scene, object)).body.velocity = velocity;
    }

    bool onGround(const std::string& scene, ObjectId object) const override { return find(scene, object).onGround; }

    bool solidIn(const std::string& name, const Vec3& low, const Vec3& high, bool oozes) const override {
        const Scene& scene = findScene(name);
        const auto found = scenes_.find(name);
        if (found == scenes_.end()) return false; // nothing in it has a body
        SceneBodies& state = found->second;
        follow(scene, state);
        const Vec3 middle{(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2}, size{high.x - low.x, high.y - low.y, high.z - low.z};
        const auto inside = [&](const Vec3& other, const Vec3& otherSize) {
            for (std::size_t direction = 0; direction < 3; ++direction) {
                if (state.rules.collides.at(direction) && overlap(middle, size, other, otherSize, direction) <= touchGap) return false;
            }
            return true;
        };
        state.grid.find(low, high, state.found);
        for (const Moving* other : state.found) {
            if (other->body.kind == BodyKind::still && inside(other->at, other->body.size)) return true;
        }
        bool solid = false;
        if (state.terrain) state.terrain->boxes(low, high, [&](const Vec3& other, const Vec3& otherSize) { solid = solid || inside(other, otherSize); }, oozes);
        return solid;
    }

    std::optional<RayHit> firstHit(const std::string& name, const Vec3& from, const Vec3& direction, double meters, ObjectId skip) const override {
        const Scene& scene = findScene(name);
        const double length = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
        if (!isNumber(from) || !isNumber(direction) || !(length > 1e-12) || !(meters >= 0)) throw PhysicsError("A line needs a direction and a length");
        const auto found = scenes_.find(name);
        if (found == scenes_.end()) return std::nullopt;
        SceneBodies& state = found->second;
        follow(scene, state);
        const Vec3 way{direction.x / length, direction.y / length, direction.z / length};
        const auto along = [&](double far_) { return Vec3{from.x + way.x * far_, from.y + way.y * far_, from.z + way.z * far_}; };
        std::optional<RayHit> best;
        double nearest = std::min(meters, longestRay);
        const auto meet = [&](ObjectId object, const Vec3& middle, const Vec3& size) {
            double enters = -1, leaves = nearest;
            std::size_t side = 0;
            for (std::size_t i = 0; i < 3; ++i) {
                if (!state.rules.collides.at(i)) continue;
                const double speed = part(way, i), low = part(middle, i) - part(size, i) / 2 - part(from, i), high = low + part(size, i);
                if (std::abs(speed) < 1e-12) {
                    if (low > 0 || high < 0) return;
                    continue;
                }
                const double first = std::min(low / speed, high / speed), last = std::max(low / speed, high / speed);
                if (first > enters) {
                    enters = first;
                    side = i;
                }
                leaves = std::min(leaves, last);
            }
            if (enters < 0 || enters > leaves || (best && (enters > nearest || (enters == nearest && (object == 0 || best->object <= object))))) return;
            nearest = enters;
            RayHit hit{object, along(enters), {}, enters};
            part(hit.facing, side) = part(way, side) > 0 ? -1 : 1;
            best = hit;
        };
        // Only what is around the line is asked for, a piece at a time. The terrain can be endless.
        for (double start = 0; start < nearest; start += rayPiece) {
            const Vec3 a = along(start), b = along(std::min(start + rayPiece, nearest));
            const Vec3 low{std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}, high{std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)};
            state.grid.find(low, high, state.found);
            for (const Moving* other : state.found) {
                if (other->id != skip && other->body.kind != BodyKind::sensor) meet(other->id, other->at, other->body.size);
            }
            if (state.terrain) state.terrain->boxes(low, high, [&](const Vec3& middle, const Vec3& size) { meet(0, middle, size); });
        }
        return best;
    }

    std::vector<ObjectId> bodiesIn(const std::string& name, const Vec3& low, const Vec3& high) const override {
        const Scene& scene = findScene(name);
        std::vector<ObjectId> all;
        const auto found = scenes_.find(name);
        if (found == scenes_.end()) return all;
        SceneBodies& state = found->second;
        follow(scene, state);
        const Vec3 middle{(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2}, size{high.x - low.x, high.y - low.y, high.z - low.z};
        state.grid.find(low, high, state.found);
        for (const Moving* other : state.found) {
            bool inside = true;
            for (std::size_t i = 0; inside && i < 3; ++i) {
                if (state.rules.collides.at(i)) inside = overlap(middle, size, other->at, other->body.size, i) > touchGap;
            }
            if (inside) all.push_back(other->id);
        }
        return all;
    }

    void setGravity(const std::string& scene, Vec3 gravity) override {
        if (!isNumber(gravity)) throw PhysicsError("Gravity is not a number");
        bodiesOf(scene).rules.gravity = gravity;
    }
    void setPull(const std::string& scene, std::function<double(const Vec3&)> pull) override { bodiesOf(scene).pull = std::move(pull); }

    void setTerrain(const std::string& scene, std::shared_ptr<const Terrain> terrain) override {
        bodiesOf(scene).terrain = std::move(terrain);
    }

    void setPaused(const std::string& scene, bool paused) override { bodiesOf(scene).paused = paused; }

    void addRules(const std::string& name, RulesMaker maker) override {
        if (name.empty() || !maker) throw PhysicsError("Physics rules need a name and a way to make them");
        if (!rules_.emplace(name, std::move(maker)).second) {
            throw PhysicsError("There are already physics rules named '" + name + "'");
        }
    }

    bool hasBody(const std::string& scene, ObjectId object) const override {
        const auto bodies = scenes_.find(scene);
        return bodies != scenes_.end() && bodies->second.bodies.contains(object);
    }

private:
    static PhysicsError noBody(const std::string& scene, ObjectId object) {
        return PhysicsError("Object " + std::to_string(object) + " in scene '" + scene + "' has no body");
    }

    [[nodiscard]] Scene& findScene(const std::string& name) const {
        if (auto* scene = world_->findScene(name)) return *scene;
        throw PhysicsError("There is no scene named '" + name + "'");
    }

    [[nodiscard]] const Moving& find(const std::string& scene, ObjectId object) const {
        if (const auto bodies = scenes_.find(scene); bodies != scenes_.end()) {
            if (const auto body = bodies->second.bodies.find(object); body != bodies->second.bodies.end()) {
                return body->second;
            }
        }
        throw noBody(scene, object);
    }

    SceneBodies& bodiesOf(const std::string& name) {
        const Environment& environment = findScene(name).environment();
        if (const auto found = scenes_.find(name); found != scenes_.end()) return found->second;
        const auto rules = rules_.find(environment.names.physics);
        if (rules == rules_.end()) {
            throw PhysicsError("Environment '" + environment.names.name + "' asks for physics rules named '" +
                               environment.names.physics + "', which have not been added");
        }
        return scenes_.try_emplace(name, rules->second(environment)).first->second;
    }

    // Puts bodies where their objects are, when anything in the scene was moved, added or taken away since.
    static void follow(const Scene& scene, SceneBodies& state) {
        if (state.changes == scene.changes()) return;
        state.changes = scene.changes();
        for (auto entry = state.bodies.begin(); entry != state.bodies.end();) {
            Moving& one = entry->second;
            if (!scene.has(one.id)) {
                state.grid.take(one);
                state.ordered = false;
                entry = state.bodies.erase(entry);
                continue;
            }
            one.at = scene.placement(one.id).position;
            state.grid.put(one);
            ++entry;
        }
    }

    // Puts the objects where their bodies are now.
    static void tell(Scene& scene, SceneBodies& state) {
        if (!state.ordered || state.changes != scene.changes()) return; // nothing moved since something else changed
        for (const Moving* one : state.movers) {
            Placement placement = scene.placement(one->id);
            if (placement.position == one->at) continue;
            placement.position = one->at;
            scene.place(one->id, placement);
        }
        state.changes = scene.changes();
    }

    static void step(const Scene& scene, SceneBodies& state, std::vector<Touched>& touched, std::vector<Parted>& parted) {
        if (!state.ordered) {
            state.ordered = true;
            state.movers.clear();
            for (auto& [id, one] : state.bodies) {
                if (one.body.kind == BodyKind::moving) state.movers.push_back(&one);
            }
        }
        for (Moving* one : state.movers) one->before = one->body.velocity;
        for (Moving* one : state.movers) move(scene, state, *one);

        std::vector<Pair> now;
        for (const Moving* one : state.movers) {
            const Vec3 half{one->body.size.x / 2 + 2 * touchGap, one->body.size.y / 2 + 2 * touchGap, one->body.size.z / 2 + 2 * touchGap};
            state.grid.find({one->at.x - half.x, one->at.y - half.y, one->at.z - half.z}, {one->at.x + half.x, one->at.y + half.y, one->at.z + half.z}, state.found);
            for (const Moving* other : state.found) {
                if (other != one && touches(state.rules, one->at, one->body.size, other->at, other->body.size)) now.push_back(std::minmax(one->id, other->id));
            }
        }
        std::sort(now.begin(), now.end());
        now.erase(std::unique(now.begin(), now.end()), now.end());
        const auto in = [](const std::vector<Pair>& all, const Pair& pair) { return std::binary_search(all.begin(), all.end(), pair); };
        for (const auto& pair : now) {
            const auto speed = [&](ObjectId id) {
                const Moving& one = state.bodies.at(id);
                return one.body.kind == BodyKind::moving ? one.before : Vec3{};
            };
            if (!in(state.touching, pair)) touched.push_back({scene.name(), pair.first, pair.second, speed(pair.first), speed(pair.second)});
        }
        for (const auto& pair : state.touching) {
            if (!in(now, pair)) parted.push_back({scene.name(), pair.first, pair.second});
        }
        state.touching = std::move(now);
    }

    // Touching means side against side, or overlapping. Meeting only at an edge does not count.
    static bool touches(const PhysicsRules& rules, const Vec3& a, const Vec3& aSize, const Vec3& b, const Vec3& bSize) {
        int barely = 0;
        for (std::size_t direction = 0; direction < 3; ++direction) {
            if (!rules.collides.at(direction)) continue;
            const double shared = overlap(a, aSize, b, bSize, direction);
            if (shared < -2 * touchGap) return false;
            if (shared <= 2 * touchGap) ++barely;
        }
        return barely <= 1;
    }

    static void move(const Scene& scene, SceneBodies& state, Moving& moving) {
        Body& body = moving.body;
        const PhysicsRules& rules = state.rules;
        const bool wasOnGround = std::exchange(moving.onGround, false);
        const double heavy = state.pull ? body.gravity * state.pull(moving.at) : body.gravity;

        // Everything it could meet during this step, so it only has to be looked up once.
        Vec3 from = moving.at, to = moving.at;
        for (std::size_t i = 0; i < 3; ++i) {
            const double furthest = rules.moves.at(i) ? std::min(std::abs(part(body.velocity, i)) + std::abs(part(rules.gravity, i) * heavy) * stepSeconds, fastest) * stepSeconds : 0;
            const double wide = part(body.size, i) / 2 + furthest + 2 * touchGap;
            part(from, i) -= wide;
            part(to, i) += wide;
        }
        state.grid.find(from, to, state.found);

        for (std::size_t direction = 0; direction < 3; ++direction) {
            double& speed = part(body.velocity, direction);
            if (!rules.moves.at(direction)) {
                speed = 0;
                continue;
            }
            const double pull = part(rules.gravity, direction) * heavy;
            speed += pull * stepSeconds;
            // Friction works along the ground, not in the direction things fall.
            if (wasOnGround && pull == 0) {
                const double slowed = std::max(std::abs(speed) - body.friction * stepSeconds, 0.0);
                speed = std::copysign(slowed, speed);
            }
            speed = std::clamp(speed, -fastest, fastest);
            if (speed == 0) continue;

            const double wanted = speed * stepSeconds;
            const double sign = wanted > 0 ? 1 : -1;
            double allowed = std::abs(wanted);
            Moving* hit = nullptr;
            bool hitTerrain = false;
            // Shortens the move when this box is in the way. True when it is the nearest so far.
            const auto blocks = [&](const Vec3& position, const Vec3& size) {
                for (std::size_t side = 0; side < 3; ++side) {
                    if (side == direction || !rules.collides.at(side)) continue;
                    if (overlap(moving.at, body.size, position, size, side) <= touchGap) return false;
                }
                const double ahead = (part(position, direction) - part(moving.at, direction)) * sign;
                const double gap = ahead - (part(body.size, direction) + part(size, direction)) / 2;
                // Things that already overlap are ignored, so a stuck body can always get out.
                if (gap < -touchGap || gap > allowed) return false;
                allowed = std::max(gap, 0.0);
                return true;
            };
            for (Moving* other : state.found) {
                if (other == &moving) continue;
                Moving& obstacle = *other;
                if (body.ghostly || obstacle.body.ghostly || obstacle.body.kind == BodyKind::sensor || (obstacle.body.passes && body.passes)) continue;
                if (blocks(obstacle.at, obstacle.body.size)) hit = &obstacle;
            }
            if (state.terrain && !body.ghostly) {
                Vec3 low = moving.at, high = moving.at;
                for (std::size_t side = 0; side < 3; ++side) {
                    const double wide = part(body.size, side) / 2 + touchGap + (side == direction ? allowed : 0);
                    part(low, side) -= wide;
                    part(high, side) += wide;
                }
                state.terrain->boxes(low, high, [&](const Vec3& middle, const Vec3& size) {
                    if (blocks(middle, size)) hitTerrain = true;
                }, body.oozes);
                if (hitTerrain) hit = nullptr; // it is at least as near as any body
            }
            if ((hit || hitTerrain) && wasOnGround && pull == 0 && body.climbs > 0 && climb(scene, state, moving, direction, speed * stepSeconds)) continue;
            const double target = part(moving.at, direction) + sign * allowed;
            Vec3 next = moving.at;
            part(next, direction) = target;
            moving.at = scene.limited(next);
            // The environment itself can also stop a body, such as the ground at height 0.
            const bool stopped = part(moving.at, direction) != target;
            if (!hit && !hitTerrain && !stopped) continue;

            if (pull * sign > 0) moving.onGround = true;
            collide(body, hit && hit->body.kind == BodyKind::moving ? &hit->body : nullptr, direction);
        }
        state.grid.put(moving);
    }

    // Up a low step that is in the way. False when it is too high, or there is no room on it.
    static bool climb(const Scene& scene, SceneBodies& state, Moving& moving, std::size_t direction, double wanted) {
        const Body& body = moving.body;
        std::size_t up = 3;
        for (std::size_t i = 0; i < 3; ++i) {
            if (part(state.rules.gravity, i) != 0 && state.rules.moves.at(i)) up = i;
        }
        if (up == 3 || body.gravity <= 0) return false;
        const double over = part(state.rules.gravity, up) > 0 ? -1 : 1;
        // Everything that a body of this size there would be in.
        const auto inTheWay = [&](const Vec3& at, const auto& each) {
            Vec3 low = at, high = at;
            for (std::size_t i = 0; i < 3; ++i) {
                part(low, i) -= part(body.size, i) / 2;
                part(high, i) += part(body.size, i) / 2;
            }
            const auto look = [&](const Vec3& position, const Vec3& size) {
                for (std::size_t i = 0; i < 3; ++i) {
                    if (state.rules.collides.at(i) && overlap(at, body.size, position, size, i) <= touchGap) return;
                }
                each(position, size);
            };
            state.grid.find(low, high, state.near);
            for (const Moving* other : state.near) {
                if (other != &moving && !other->body.ghostly && other->body.kind != BodyKind::sensor && !(other->body.passes && body.passes)) look(other->at, other->body.size);
            }
            if (state.terrain) state.terrain->boxes(low, high, look, body.oozes);
        };
        Vec3 there = moving.at;
        part(there, direction) += wanted;
        double high = 0; // of the step
        inTheWay(there, [&](const Vec3& position, const Vec3& size) {
            high = std::max(high, (part(position, up) - part(there, up)) * over + (part(size, up) + part(body.size, up)) / 2);
        });
        if (high <= 0 || high > body.climbs + touchGap) return false;
        part(there, up) += over * (high + touchGap);
        bool free = scene.limited(there) == there;
        Vec3 above = moving.at;
        part(above, up) = part(there, up);
        for (const Vec3& place : {above, there}) inTheWay(place, [&](const Vec3&, const Vec3&) { free = false; });
        if (free) moving.at = there;
        return free;
    }

    // Bodies all weigh the same, so two that meet share their speed.
    static void collide(Body& body, Body* other, std::size_t direction) {
        double& speed = part(body.velocity, direction);
        const double otherSpeed = other ? part(other->velocity, direction) : 0;
        const double meeting = speed - otherSpeed;
        const double bounce = std::abs(meeting) < slowestBounce ? 0
                              : other                           ? std::max(body.bounce, other->bounce)
                                                                : body.bounce;
        if (!other) {
            speed = -speed * bounce;
            return;
        }
        const double shared = (speed + otherSpeed) / 2;
        speed = shared - bounce * meeting / 2;
        part(other->velocity, direction) = shared + bounce * meeting / 2;
    }

    Kernel* kernel_ = nullptr;
    World* world_ = nullptr;
    std::map<std::string, RulesMaker> rules_;
    mutable std::map<std::string, SceneBodies> scenes_; // questions about a scene first follow its objects
    double waiting_ = 0;
    Subscription sceneRemoved_;
};

} // namespace

std::unique_ptr<Module> makePhysics() { return std::make_unique<PhysicsModule>(); }

} // namespace accursed
