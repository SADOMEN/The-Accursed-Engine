// Made by AI
#pragma once

// The joints of a model. Each part has one: the point it turns around, and the part it belongs to.

#include <string>

#include "accursed/project/model.hpp"
#include "accursed/rigging/rig.hpp"

namespace accursed {

// Gives a joint to every part that has none, going by the names of the parts, such as "left
// upper arm" or "tail joint 2". A part with another name belongs to the part it is closest to.
[[nodiscard]] Model withJoints(Model model);

// Where a part's joint is in the model. In its middle when it has none.
[[nodiscard]] Vec3 jointOf(const ModelPart& part);
// A place in the model as a joint of this part.
[[nodiscard]] Vec3 asJoint(const ModelPart& part, const Vec3& place);

// The place in a part's own box that is closest to somewhere in the model, as a joint of that part.
[[nodiscard]] Vec3 nearestInside(const ModelPart& part, const Vec3& place);

// Which part this one belongs to, by number, or -1.
[[nodiscard]] int parentOf(const Model& model, std::size_t part);
// Whether a part would end up belonging to itself.
[[nodiscard]] bool wouldLoop(const Model& model, std::size_t part, std::size_t parent);

// Ready to be moved, with offset at the object's position, as in lookOf.
[[nodiscard]] Rig rigOf(const Model& model, Vec3 offset);

} // namespace accursed