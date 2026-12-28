// Made by AI
#include "accursed/rendering/mesh.hpp"

#include <algorithm>

namespace accursed {

const Mesh& boxMesh() {
    static const Mesh box = [] {
        Mesh mesh;
        for (int i = 0; i < 8; ++i) mesh.points.push_back({(i & 1 ? 0.5 : -0.5), (i & 2 ? 0.5 : -0.5), (i & 4 ? 0.5 : -0.5)});
        mesh.faces = {{0, 1, 3, 2}, {4, 5, 7, 6}, {0, 1, 5, 4}, {2, 3, 7, 6}, {0, 2, 6, 4}, {1, 3, 7, 5}};
        for (auto& face : mesh.faces) {
            if (geometry::dot(faceNormal(mesh, face), mesh.points[face[0]]) < 0) std::reverse(face.begin(), face.end());
        }
        return mesh;
    }();
    return box;
}

} // namespace accursed
