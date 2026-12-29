// Made by AI
#pragma once

// Physics for the parts of a rig: soft parts that stretch and squash, dents that stay,
// joints that swing, and a model that falls or is hit. rig.hpp says what each part is made of.

#include <memory>
#include <string>
#include <vector>

#include "accursed/rigging/rig.hpp"

namespace accursed {

// What parts can be made of, to start from.
struct NamedSubstance {
    std::string name;
    Substance substance;
};
[[nodiscard]] const std::vector<NamedSubstance>& usualSubstances();

// Whether any part moves by itself, so that the rig needs physics.
[[nodiscard]] bool hasPhysics(const Rig& rig);

// Moves one rig by physics. Hand-made ones go on the shelf of the Rigging module.
class SoftSolver {
public:
    virtual ~SoftSolver() = default;

    // Begins in this pose, without moving. at is where the object is, with y up.
    virtual void start(std::shared_ptr<const Rig> rig, const Happening& happening, const Pose& pose, const Facing& facing, const Vec3& at) = 0;
    // Some time later. The pose is what its animation and its joints want now.
    virtual void step(const Pose& pose, const Facing& facing, const Vec3& at, double seconds) = 0;
    // Everything that can move by itself gets this much faster at once, in meters a second, as from a blow.
    virtual void push(const Vec3& speed) = 0;
    // How to draw it, compared with the object. The thing that hits it is one more part at the end.
    [[nodiscard]] virtual Posed shown() const = 0;
    // Whether nothing moves any more, so that steps can be left out until the pose or the place changes.
    [[nodiscard]] virtual bool resting() const = 0;
    // The same moment again, to go back to later.
    [[nodiscard]] virtual std::unique_ptr<SoftSolver> copy() const = 0;
};

// The one that comes with the engine.
[[nodiscard]] std::unique_ptr<SoftSolver> makeSoftSolver();

} // namespace accursed
