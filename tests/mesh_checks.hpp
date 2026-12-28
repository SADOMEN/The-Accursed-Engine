// Made by AI
#pragma once

#include <cmath>
#include <map>
#include <utility>

#include "accursed/editor/mesh_tools.hpp"

namespace accursed {

inline bool close(double a, double b) { return std::abs(a - b) < 1e-4; }
inline bool close(Vec3 a, Vec3 b) { return close(a.x, b.x) && close(a.y, b.y) && close(a.z, b.z); }

// No holes: every edge has one face on each side, running opposite ways.
inline bool closed(const Mesh& mesh) {
    std::map<std::pair<PointId, PointId>, int> sides;
    for (const auto& face : mesh.faces) {
        for (std::size_t i = 0; i < face.size(); ++i) ++sides[{face[i], face[(i + 1) % face.size()]}];
    }
    for (const auto& [side, count] : sides) {
        const auto other = sides.find({side.second, side.first});
        if (count != 1 || other == sides.end() || other->second != 1) return false;
    }
    return !mesh.faces.empty();
}

// Less than zero for a shape that is inside out.
inline double volume(const Mesh& mesh) {
    double sum = 0;
    for (const auto& face : mesh.faces) {
        for (std::size_t i = 2; i < face.size(); ++i) {
            sum += geometry::dot(mesh.points.at(face[0]), geometry::cross(mesh.points.at(face[i - 1]), mesh.points.at(face[i]))) / 6;
        }
    }
    return sum;
}

} // namespace accursed
