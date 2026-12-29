// Made by AI
#pragma once

// Shaping a surface with a round brush, as if it were clay. This only moves
// points, so a shape needs enough of them. It knows nothing about windows or mice.

#include <string>
#include <vector>

#include "accursed/editor/mesh_tools.hpp"

namespace accursed {

// To add a brush, add it here, give it a name in sculptNames() and say what it does in dabbed().
enum class SculptTool { pull, push, smooth, flatten, grab };
[[nodiscard]] const std::vector<std::string>& sculptNames(); // in the same order

// One touch of the brush.
struct Dab {
    Vec3 at, normal;   // a place on the surface, and which way it looks there
    double radius = 0; // meters
    Vec3 by;           // for grab: how far it is moved
};
// All of them at once, so that touches on both sides of a shape stay alike.
[[nodiscard]] Mesh dabbed(const Mesh& mesh, SculptTool tool, const std::vector<Dab>& dabs);

} // namespace accursed
