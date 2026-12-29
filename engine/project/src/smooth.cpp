// Made by AI
#include "accursed/project/smooth.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>

namespace accursed {

using namespace geometry;

std::shared_ptr<const Mesh> smoothMesh(const std::shared_ptr<const Mesh>& mesh, const Vec3& size) {
    if (!mesh) return mesh; // the sides of a box always meet at a sharp edge
    // Made once for each shape and size, so the graphics card gets it only once as well.
    struct Made {
        std::weak_ptr<const Mesh> source;
        std::vector<std::pair<Vec3, std::shared_ptr<const Mesh>>> sizes;
    };
    static std::map<const Mesh*, Made> made;
    std::erase_if(made, [](const auto& entry) { return entry.second.source.expired(); });
    Made& known = made[mesh.get()];
    known.source = mesh;
    for (const auto& [each, result] : known.sizes) {
        if (each == size) return result;
    }
    if (known.sizes.size() >= 8) known.sizes.erase(known.sizes.begin()); // while it is being resized

    Mesh round = *mesh;
    Mesh real = *mesh; // as large as it is in the model
    for (auto& p : real.points) p = {p.x * size.x, p.y * size.y, p.z * size.z};
    struct Corner {
        Vec3 normal;
        double angle = 0; // a wide corner counts for more
    };
    std::vector<std::vector<Corner>> around(real.points.size());
    std::vector<Vec3> normals;
    for (const auto& face : real.faces) {
        normals.push_back(faceNormal(real, face));
        for (std::size_t i = 0; i < face.size(); ++i) {
            const Vec3 &at = real.points.at(face[i]), one = minus(real.points.at(face[(i + 1) % face.size()]), at), two = minus(real.points.at(face[(i + face.size() - 1) % face.size()]), at);
            const double lengths = std::sqrt(dot(one, one) * dot(two, two));
            around.at(face[i]).push_back({normals.back(), lengths > 0 ? std::acos(std::clamp(dot(one, two) / lengths, -1.0, 1.0)) : 0});
        }
    }
    const double least = std::cos(smoothUpTo * std::numbers::pi / 180);
    round.cornerNormals.clear();
    for (std::size_t f = 0; f < real.faces.size(); ++f) {
        std::vector<Vec3> corners;
        for (const auto id : real.faces[f]) {
            Vec3 sum;
            for (const auto& corner : around[id]) {
                if (dot(corner.normal, normals[f]) >= least) sum = plus(sum, times(corner.normal, corner.angle));
            }
            if (dot(sum, sum) < 1e-12) sum = normals[f];
            corners.push_back({sum.x * size.x, sum.y * size.y, sum.z * size.z}); // stretching a shape turns this the other way
        }
        round.cornerNormals.push_back(std::move(corners));
    }
    known.sizes.emplace_back(size, std::make_shared<const Mesh>(std::move(round)));
    return known.sizes.back().second;
}

} // namespace accursed
