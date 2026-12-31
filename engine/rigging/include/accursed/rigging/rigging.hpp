// Made by AI
#pragma once

#include <memory>
#include <stdexcept>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/kernel/part_shelf.hpp"
#include "accursed/rigging/rig.hpp"
#include "accursed/rigging/soft.hpp"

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

    // Where a joint is now, compared with the object, in the pose of its animation. Nothing without a rig or such a joint.
    [[nodiscard]] virtual std::optional<JointPlace> jointPlace(const std::string& scene, ObjectId object, const std::string& joint) const = 0;

    virtual void setPose(const std::string& scene, ObjectId object, Pose pose) = 0;

    // Draws it as if it was pressed together to this part of its size, with y up. 1, 1, 1 is as it was made.
    virtual void squash(const std::string& scene, ObjectId object, const Vec3& part) = 0;

    // Lets a model fall or be hit, from now on. An empty one ends that. Soft parts and loose joints need no call:
    // they always move by themselves. See soft.hpp.
    virtual void happen(const std::string& scene, ObjectId object, const Happening& happening) = 0;
    // A blow or a bump, in meters a second. Only soft and loose parts feel it. Nothing happens to an object without those.
    virtual void push(const std::string& scene, ObjectId object, const Vec3& speed) = 0;
    // What does the physics of soft parts. "small steps" is there already. The one in use counts for rigs that are set after it.
    [[nodiscard]] virtual PartShelf<SoftSolver>& softSolvers() = 0;
    virtual void useSoftSolver(const std::string& name) = 0;

    // Faces this way at once, or a little further every frame until it does. Both only
    // go in steps of 1.5 degrees, and never look further than straight up or down.
    virtual void face(const std::string& scene, ObjectId object, const Facing& facing) = 0;
    virtual void turnTo(const std::string& scene, ObjectId object, const Facing& facing, double degreesPerSecond = 540) = 0;
    [[nodiscard]] virtual Facing facing(const std::string& scene, ObjectId object) const = 0;
};

// The Rigging module that comes with the engine.
[[nodiscard]] std::unique_ptr<Module> makeRigging();

} // namespace accursed