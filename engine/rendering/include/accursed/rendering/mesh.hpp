#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include "accursed/world/geometry.hpp"

namespace accursed {

// Each part is from 0 to 1.
struct Color {
    float red = 1, green = 1, blue = 1;
};

// A shape made of flat faces. Each face lists its corners in order around its
// edge, so that faceNormal points out of the shape.
struct Mesh {
    using Face = std::vector<std::uint32_t>; // which points, 3 or more
    std::vector<Vec3> points;
    std::vector<Face> faces;
    // Empty, or a color for each face, which is mixed with the color of the whole shape.
    std::vector<Color> faceColors;
};

// A box from -0.5 to 0.5.
[[nodiscard]] const Mesh& boxMesh();

// The way a face looks, with length 1, or all zeros for a face with no area.
[[nodiscard]] inline Vec3 faceNormal(const Mesh& mesh, const Mesh::Face& face) {
    Vec3 sum;
    for (std::size_t i = 0; i < face.size(); ++i) {
        sum = geometry::plus(sum, geometry::cross(mesh.points.at(face[i]), mesh.points.at(face[(i + 1) % face.size()])));
    }
    const double length = std::sqrt(geometry::dot(sum, sum));
    return length > 0 ? geometry::times(sum, 1 / length) : Vec3{};
}

} // namespace accursed
