// Made by AI
#pragma once

#include <memory>
#include <stdexcept>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/rigging/rig.hpp"

namespace accursed {

class RiggingError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// The "rigging" contract. Draws objects made of joints, in the pose and the direction they were given.
class Rigging {
public:
    virtual ~Rigging() = default;

    // Gives an object a rig, instead of a look and lights. look only decides its layer, and whether it glows.
    virtual void setRig(const std::string& scene, ObjectId object, Rig rig, const Look& look = {}) = 0;
    // Null when the object has none.
    [[nodiscard]] virtual const Rig* rig(const std::string& scene, ObjectId object) const = 0;

    virtual void setPose(const std::string& scene, ObjectId object, Pose pose) = 0;

    // Faces this way at once, or a little further every frame until it does. Both only
    // go in steps of 1.5 degrees, and never look further than straight up or down.
    virtual void face(const std::string& scene, ObjectId object, const Facing& facing) = 0;
    virtual void turnTo(const std::string& scene, ObjectId object, const Facing& facing, double degreesPerSecond = 540) = 0;
    [[nodiscard]] virtual Facing facing(const std::string& scene, ObjectId object) const = 0;
};

// The Rigging module that comes with the engine.
[[nodiscard]] std::unique_ptr<Module> makeRigging();

} // namespace accursed