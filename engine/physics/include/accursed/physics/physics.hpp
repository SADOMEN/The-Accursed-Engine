// Made by AI
#pragma once

#include <array>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

class PhysicsError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

enum class BodyKind {
    still,  // blocks others and never moves by itself: floors and walls
    moving, // falls, lands and bumps into things
    sensor  // blocks nothing, but reports what touches it: pickups and doorways
};

// How an object takes up space. Every body is a box that does not turn, for now.
struct Body {
    BodyKind kind = BodyKind::still;
    Vec3 size{1, 1, 1};
    Vec3 velocity;         // units per second
    double bounce = 0;     // 0 stops dead, 1 bounces back just as fast
    double friction = 10;  // how quickly it stops sliding on the ground
    double gravity = 1;    // 0 floats, 1 is normal
    double climbs = 0;     // how high a step can be that it walks up without a jump
    bool passes = false;   // two bodies that both have this walk through each other, and still report touching
    bool ghostly = false;  // nothing stops it, and it stops nothing, but touching is still reported
    bool oozes = false;    // gets through bars, see Terrain
};

// Sent when two bodies start or stop touching. first is always the older object.
struct Touched {
    std::string scene;
    ObjectId first = 0, second = 0;
    Vec3 firstSpeed = {}, secondSpeed = {}; // how fast each one went, just before they met
};
struct Parted {
    std::string scene;
    ObjectId first = 0, second = 0;
};

// What a straight line runs into.
struct RayHit {
    ObjectId object = 0; // or 0 for the terrain
    Vec3 position;
    Vec3 facing;         // straight out of the side that was hit
    double distance = 0;
};

// What an environment allows, as x, y and z.
struct PhysicsRules {
    std::array<bool, 3> collides{true, true, true}; // directions that matter when checking for a hit
    std::array<bool, 3> moves{true, true, true};    // directions bodies may move in
    Vec3 gravity{0, -25, 0};
};

// Solid ground that is not made of objects, such as a world of blocks.
class Terrain {
public:
    using Visit = std::function<void(const Vec3& middle, const Vec3& size)>;
    virtual ~Terrain() = default;
    // Calls visit for every solid box that may reach into the space from low to high.
    // Without those that something which oozes gets through, such as bars.
    virtual void boxes(const Vec3& low, const Vec3& high, const Visit& visit, bool oozes = false) const = 0;
};

// The "physics" contract. Objects pass through each other until they are given a body.
class Physics {
public:
    virtual ~Physics() = default;

    virtual void setBody(const std::string& scene, ObjectId object, const Body& body) = 0;
    virtual void removeBody(const std::string& scene, ObjectId object) = 0;
    [[nodiscard]] virtual const Body& body(const std::string& scene, ObjectId object) const = 0;
    [[nodiscard]] virtual bool hasBody(const std::string& scene, ObjectId object) const = 0;
    virtual void setVelocity(const std::string& scene, ObjectId object, Vec3 velocity) = 0;
    // True when the body is resting on something, so it may jump.
    [[nodiscard]] virtual bool onGround(const std::string& scene, ObjectId object) const = 0;

    // Whether anything that never moves, such as a wall or the ground, reaches into the space from low to high.
    [[nodiscard]] virtual bool solidIn(const std::string& scene, const Vec3& low, const Vec3& high, bool oozes = false) const = 0;

    // The first thing in a direction, up to so many meters away. Sensors and one object can be skipped.
    // Something that the line starts inside of does not count.
    [[nodiscard]] virtual std::optional<RayHit> firstHit(const std::string& scene, const Vec3& from, const Vec3& direction, double meters, ObjectId skip = 0) const = 0;
    // Every object with a body that reaches into the space from low to high.
    [[nodiscard]] virtual std::vector<ObjectId> bodiesIn(const std::string& scene, const Vec3& low, const Vec3& high) const = 0;

    virtual void setGravity(const std::string& scene, Vec3 gravity) = 0;
    // How strong gravity is at a place, as a part of that. Null is the same everywhere.
    virtual void setPull(const std::string& scene, std::function<double(const Vec3&)> pull) = 0;
    // Moving bodies land on it and bump into it. Null takes it away.
    virtual void setTerrain(const std::string& scene, std::shared_ptr<const Terrain> terrain) = 0;
    virtual void setPaused(const std::string& scene, bool paused) = 0;

    // Mods add rules for their own environments here. An environment names the rules it wants.
    using RulesMaker = std::function<PhysicsRules(const Environment&)>;
    virtual void addRules(const std::string& name, RulesMaker maker) = 0;
};

// The Physics module that comes with the engine.
[[nodiscard]] std::unique_ptr<Module> makePhysics();

} // namespace accursed
