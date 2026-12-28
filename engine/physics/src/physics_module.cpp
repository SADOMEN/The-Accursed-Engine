// Made by AI
// Moves bodies one direction at a time and stops them at the first thing in the
// way. This is simple, never lets fast bodies skip through walls, and suits
// box-shaped worlds.

#include <algorithm>
#include <cmath>
#include <limits>
#include <map>
#include <set>
#include <utility>
#include <vector>

#include "accursed/kernel/kernel.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/world/world_module.hpp"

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

struct Moving {
    Body body;
    bool onGround = false;
};

using Pair = std::pair<ObjectId, ObjectId>;

struct SceneBodies {
    PhysicsRules rules;
    std::map<ObjectId, Moving> bodies; // in order, so the result is the same every time
    std::set<Pair> touching;
    std::shared_ptr<const Terrain> terrain;
    bool paused = false;
    double widest = 0; // the reach of the largest body
};

// How far two boxes overlap in one direction. Negative is the gap between them.
double overlap(const Vec3& a, const Vec3& aSize, const Vec3& b, const Vec3& bSize, std::size_t direction) {
    return (part(aSize, direction) + part(bSize, direction)) / 2 -
           std::abs(part(a, direction) - part(b, direction));
}

double reach(const Vec3& size) { return std::sqrt(size.x * size.x + size.y * size.y + size.z * size.z) / 2; }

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
        return {"AI_accursed-physics", {0, 1}, {{"physics", {1, 4}}}, {{"world", {1, 0}}}};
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
                if (scene && !bodies.paused) step(*scene, bodies, touched, parted);
            }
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
        if (!findScene(scene).has(object)) {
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
        bodies.bodies[object] = {body, false};
        bodies.widest = std::max(bodies.widest, reach(body.size));
    }

    void removeBody(const std::string& scene, ObjectId object) override {
        if (bodiesOf(scene).bodies.erase(object) == 0) throw noBody(scene, object);
    }

    const Body& body(const std::string& scene, ObjectId object) const override { return find(scene, object).body; }

    void setVelocity(const std::string& scene, ObjectId object, Vec3 velocity) override {
        if (!isNumber(velocity)) throw PhysicsError("A velocity is not a number");
        const_cast<Moving&>(find(scene, object)).body.velocity = velocity;
    }

    bool onGround(const std::string& scene, ObjectId object) const override { return find(scene, object).onGround; }

    bool solidIn(const std::string& name, const Vec3& low, const Vec3& high) const override {
        const Scene& scene = findScene(name);
        const auto found = scenes_.find(name);
        if (found == scenes_.end()) return false; // nothing in it has a body
        const SceneBodies& state = found->second;
        const Vec3 middle{(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2}, size{high.x - low.x, high.y - low.y, high.z - low.z};
        const auto inside = [&](const Vec3& other, const Vec3& otherSize) {
            for (std::size_t direction = 0; direction < 3; ++direction) {
                if (state.rules.collides.at(direction) && overlap(middle, size, other, otherSize, direction) <= touchGap) return false;
            }
            return true;
        };
        for (const ObjectId other : scene.nearby(middle, reach(size) + state.widest)) {
            const auto body = state.bodies.find(other);
            if (body != state.bodies.end() && body->second.body.kind == BodyKind::still && inside(scene.placement(other).position, body->second.body.size)) return true;
        }
        bool solid = false;
        if (state.terrain) state.terrain->boxes(low, high, [&](const Vec3& other, const Vec3& otherSize) { solid = solid || inside(other, otherSize); });
        return solid;
    }

    std::optional<RayHit> firstHit(const std::string& name, const Vec3& from, const Vec3& direction, double meters, ObjectId skip) const override {
        const Scene& scene = findScene(name);
        const double length = std::sqrt(direction.x * direction.x + direction.y * direction.y + direction.z * direction.z);
        if (!isNumber(from) || !isNumber(direction) || !(length > 1e-12) || !(meters >= 0)) throw PhysicsError("A line needs a direction and a length");
        const auto found = scenes_.find(name);
        if (found == scenes_.end()) return std::nullopt;
        const SceneBodies& state = found->second;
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
            if (enters < 0 || enters > leaves || (best && enters >= nearest)) return;
            nearest = enters;
            RayHit hit{object, along(enters), {}, enters};
            part(hit.facing, side) = part(way, side) > 0 ? -1 : 1;
            best = hit;
        };
        for (const auto& [id, other] : state.bodies) {
            if (id != skip && other.body.kind != BodyKind::sensor && scene.has(id)) meet(id, scene.placement(id).position, other.body.size);
        }
        // The terrain can be endless, so only what is around the line is asked for, a piece at a time.
        for (double start = 0; state.terrain && start < nearest; start += rayPiece) {
            const Vec3 a = along(start), b = along(std::min(start + rayPiece, nearest));
            state.terrain->boxes({std::min(a.x, b.x), std::min(a.y, b.y), std::min(a.z, b.z)}, {std::max(a.x, b.x), std::max(a.y, b.y), std::max(a.z, b.z)},
                                 [&](const Vec3& middle, const Vec3& size) { meet(0, middle, size); });
        }
        return best;
    }

    std::vector<ObjectId> bodiesIn(const std::string& name, const Vec3& low, const Vec3& high) const override {
        const Scene& scene = findScene(name);
        std::vector<ObjectId> all;
        const auto found = scenes_.find(name);
        if (found == scenes_.end()) return all;
        const Vec3 middle{(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2}, size{high.x - low.x, high.y - low.y, high.z - low.z};
        for (const auto& [id, other] : found->second.bodies) {
            bool inside = scene.has(id);
            for (std::size_t i = 0; inside && i < 3; ++i) {
                if (found->second.rules.collides.at(i)) inside = overlap(middle, size, scene.placement(id).position, other.body.size, i) > touchGap;
            }
            if (inside) all.push_back(id);
        }
        return all;
    }

    void setGravity(const std::string& scene, Vec3 gravity) override {
        if (!isNumber(gravity)) throw PhysicsError("Gravity is not a number");
        bodiesOf(scene).rules.gravity = gravity;
    }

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
        SceneBodies made;
        made.rules = rules->second(environment);
        return scenes_.emplace(name, std::move(made)).first->second;
    }

    static void step(Scene& scene, SceneBodies& state, std::vector<Touched>& touched, std::vector<Parted>& parted) {
        std::erase_if(state.bodies, [&](const auto& entry) { return !scene.has(entry.first); });
        double widest = 0;
        for (const auto& [id, moving] : state.bodies) widest = std::max(widest, reach(moving.body.size));

        state.widest = widest;

        for (auto& [id, moving] : state.bodies) {
            if (moving.body.kind == BodyKind::moving) move(scene, state, id, moving, widest);
        }

        std::set<Pair> now;
        for (const auto& [id, moving] : state.bodies) {
            if (moving.body.kind != BodyKind::moving) continue;
            const Vec3 position = scene.placement(id).position;
            for (const ObjectId other : scene.nearby(position, reach(moving.body.size) + widest + 2 * touchGap)) {
                const auto found = state.bodies.find(other);
                if (other == id || found == state.bodies.end()) continue;
                if (touches(state.rules, position, moving.body.size, scene.placement(other).position,
                            found->second.body.size)) {
                    now.insert({std::min(id, other), std::max(id, other)});
                }
            }
        }
        for (const auto& pair : now) {
            if (!state.touching.contains(pair)) touched.push_back({scene.name(), pair.first, pair.second});
        }
        for (const auto& pair : state.touching) {
            if (!now.contains(pair)) parted.push_back({scene.name(), pair.first, pair.second});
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

    static void move(Scene& scene, SceneBodies& state, ObjectId id, Moving& moving, double widest) {
        Body& body = moving.body;
        const PhysicsRules& rules = state.rules;
        const bool wasOnGround = std::exchange(moving.onGround, false);

        for (std::size_t direction = 0; direction < 3; ++direction) {
            double& speed = part(body.velocity, direction);
            if (!rules.moves.at(direction)) {
                speed = 0;
                continue;
            }
            const double pull = part(rules.gravity, direction) * body.gravity;
            speed += pull * stepSeconds;
            // Friction works along the ground, not in the direction things fall.
            if (wasOnGround && pull == 0) {
                const double slowed = std::max(std::abs(speed) - body.friction * stepSeconds, 0.0);
                speed = std::copysign(slowed, speed);
            }
            speed = std::clamp(speed, -fastest, fastest);
            if (speed == 0) continue;

            Placement placement = scene.placement(id);
            const double wanted = speed * stepSeconds;
            const double sign = wanted > 0 ? 1 : -1;
            double allowed = std::abs(wanted);
            Moving* hit = nullptr;
            bool hitTerrain = false;
            // Shortens the move when this box is in the way. True when it is the nearest so far.
            const auto blocks = [&](const Vec3& position, const Vec3& size) {
                for (std::size_t side = 0; side < 3; ++side) {
                    if (side == direction || !rules.collides.at(side)) continue;
                    if (overlap(placement.position, body.size, position, size, side) <= touchGap) return false;
                }
                const double ahead = (part(position, direction) - part(placement.position, direction)) * sign;
                const double gap = ahead - (part(body.size, direction) + part(size, direction)) / 2;
                // Things that already overlap are ignored, so a stuck body can always get out.
                if (gap < -touchGap || gap > allowed) return false;
                allowed = std::max(gap, 0.0);
                return true;
            };
            const double searched = reach(body.size) + widest + allowed + touchGap;
            for (const ObjectId other : scene.nearby(placement.position, searched)) {
                const auto found = state.bodies.find(other);
                if (other == id || found == state.bodies.end()) continue;
                Moving& obstacle = found->second;
                if (obstacle.body.kind == BodyKind::sensor || (obstacle.body.passes && body.passes)) continue;
                if (blocks(scene.placement(other).position, obstacle.body.size)) hit = &obstacle;
            }
            if (state.terrain) {
                Vec3 low = placement.position, high = placement.position;
                for (std::size_t side = 0; side < 3; ++side) {
                    const double wide = part(body.size, side) / 2 + touchGap + (side == direction ? allowed : 0);
                    part(low, side) -= wide;
                    part(high, side) += wide;
                }
                state.terrain->boxes(low, high, [&](const Vec3& middle, const Vec3& size) {
                    if (blocks(middle, size)) hitTerrain = true;
                });
                if (hitTerrain) hit = nullptr; // it is at least as near as any body
            }
            const double target = part(placement.position, direction) + sign * allowed;
            part(placement.position, direction) = target;
            scene.place(id, placement);
            // The environment itself can also stop a body, such as the ground at height 0.
            const bool stopped = part(scene.placement(id).position, direction) != target;
            if (!hit && !hitTerrain && !stopped) continue;

            if (pull * sign > 0) moving.onGround = true;
            collide(body, hit && hit->body.kind == BodyKind::moving ? &hit->body : nullptr, direction);
        }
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
    std::map<std::string, SceneBodies> scenes_;
    double waiting_ = 0;
    Subscription sceneRemoved_;
};

} // namespace

std::unique_ptr<Module> makePhysics() { return std::make_unique<PhysicsModule>(); }

} // namespace accursed
