// Made by AI
#include "accursed/world/scene.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace accursed {

Scene::Scene(std::string name, Environment environment)
    : name_(std::move(name)), environment_(std::move(environment)) {}

Vec3 Scene::limited(Vec3 position) const {
    for (const double value : {position.x, position.y, position.z}) {
        // Written so that "not a number" is refused too.
        if (!(std::abs(value) <= furthest)) throw WorldError("A position is not a number or is too far away");
    }
    return environment_.space->limit(position);
}

Placement Scene::limited(const Placement& placement) const {
    for (const double value : {placement.turn.x, placement.turn.y, placement.turn.z}) {
        if (!std::isfinite(value)) throw WorldError("A turn is not a number");
    }
    const Style* style = environment_.style ? &*environment_.style : nullptr;
    return {limited(placement.position), environment_.space->limit(placement.turn, style)};
}

ObjectId Scene::add(const Placement& placement) {
    const Placement allowed = limited(placement);
    const ObjectId id = nextId_++;
    environment_.lookup->insert(id, allowed.position);
    objects_.emplace(id, allowed);
    ++changes_;
    return id;
}

void Scene::place(ObjectId id, const Placement& placement) {
    const auto found = objects_.find(id);
    if (found == objects_.end()) throw WorldError("Scene '" + name_ + "' has no object " + std::to_string(id));
    const Placement allowed = limited(placement);
    if (!(allowed.position == found->second.position)) {
        ++changes_;
        environment_.lookup->insert(id, allowed.position);
    }
    found->second = allowed;
}

void Scene::remove(ObjectId id) {
    if (objects_.erase(id) == 0) throw WorldError("Scene '" + name_ + "' has no object " + std::to_string(id));
    environment_.lookup->remove(id);
    ++changes_;
}

const Placement& Scene::placement(ObjectId id) const {
    const auto found = objects_.find(id);
    if (found == objects_.end()) throw WorldError("Scene '" + name_ + "' has no object " + std::to_string(id));
    return found->second;
}

Vec3 Scene::snap(Vec3 position) const { return limited(environment_.layout->snap(limited(position))); }

RegionId Scene::regionOf(ObjectId id) const { return environment_.regions->regionAt(placement(id).position); }

std::vector<ObjectId> Scene::nearby(Vec3 position, double radius) const {
    if (!(radius >= 0) || !std::isfinite(radius)) throw WorldError("A search radius must be zero or more");
    auto found = environment_.lookup->nearby(limited(position), radius);
    std::sort(found.begin(), found.end());
    return found;
}

} // namespace accursed
