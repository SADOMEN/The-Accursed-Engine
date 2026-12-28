// Made by AI
#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <vector>

#include "accursed/world/environment.hpp"

namespace accursed {

struct Placement {
    Vec3 position;
    Turn turn;
};

// One place a game happens in. It has exactly one environment, which decides
// where its objects can be.
class Scene {
public:
    // Positions further out than this are refused, because they lose precision.
    static constexpr double furthest = 1e9;

    Scene(std::string name, Environment environment);

    [[nodiscard]] const std::string& name() const { return name_; }
    [[nodiscard]] const Environment& environment() const { return environment_; }
    [[nodiscard]] std::size_t objectCount() const { return objects_.size(); }

    // The environment adjusts the placement first: a 2D scene drops z, for example.
    ObjectId add(const Placement& placement);
    void place(ObjectId id, const Placement& placement);
    void remove(ObjectId id);

    [[nodiscard]] bool has(ObjectId id) const { return objects_.contains(id); }
    [[nodiscard]] const Placement& placement(ObjectId id) const;
    [[nodiscard]] Vec3 snap(Vec3 position) const;
    [[nodiscard]] RegionId regionOf(ObjectId id) const;
    // Sorted by id, so the result is the same every time.
    [[nodiscard]] std::vector<ObjectId> nearby(Vec3 position, double radius) const;

    // Where something would end up when it is placed there.
    [[nodiscard]] Vec3 limited(Vec3 position) const;
    // Goes up when anything is added, moved or taken away, so others know when to look again. Turning does not count.
    [[nodiscard]] std::uint64_t changes() const { return changes_; }

private:
    [[nodiscard]] Placement limited(const Placement& placement) const;

    std::string name_;
    Environment environment_;
    std::unordered_map<ObjectId, Placement> objects_;
    ObjectId nextId_ = 1;
    std::uint64_t changes_ = 1;
};

} // namespace accursed
