// Made by AI
#include "accursed/editor/sculpt_tools.hpp"

#include <cmath>
#include <map>

namespace accursed {

using namespace geometry;

namespace {

// ---- Numbers worth changing ----
constexpr double pullStep = 0.12;  // how far one touch pulls the middle, as a share of the radius
constexpr double smoothStep = 0.5; // how much of the way to its neighbors a point goes
constexpr double flatStep = 0.4;   // how much of the way to the flat surface

} // namespace

const std::vector<std::string>& sculptNames() {
    static const std::vector<std::string> names{"Pull out", "Push in", "Smooth", "Flatten", "Grab"};
    return names;
}

Mesh dabbed(const Mesh& mesh, SculptTool tool, const std::vector<Dab>& dabs) {
    std::vector<Vec3> normals(mesh.points.size());
    for (const auto& face : mesh.faces) {
        const Vec3 normal = faceNormal(mesh, face);
        for (const auto id : face) normals.at(id) = plus(normals[id], normal);
    }
    std::vector<Vec3> nextTo(tool == SculptTool::smooth ? mesh.points.size() : 0); // the middle of its neighbors
    if (tool == SculptTool::smooth) {
        std::vector<int> count(mesh.points.size());
        for (const auto& [a, b] : edgesOf(mesh)) {
            nextTo[a] = plus(nextTo[a], mesh.points[b]);
            nextTo[b] = plus(nextTo[b], mesh.points[a]);
            ++count[a];
            ++count[b];
        }
        for (std::size_t p = 0; p < count.size(); ++p) nextTo[p] = count[p] > 0 ? times(nextTo[p], 1.0 / count[p]) : mesh.points[p];
    }

    std::vector<Vec3> moved(mesh.points.size());
    for (const auto& dab : dabs) {
        std::map<PointId, double> touched; // and how much: all in the middle, and nothing at the edge
        Vec3 normal, middle;
        double all = 0;
        for (PointId p = 0; p < mesh.points.size(); ++p) {
            const Vec3 away = minus(mesh.points[p], dab.at);
            const double left = 1 - dot(away, away) / (dab.radius * dab.radius);
            // The other side of something thin stays as it is.
            if (left <= 0 || (tool != SculptTool::grab && tool != SculptTool::smooth && dot(normals[p], dab.normal) < 0)) continue;
            const double much = left * left;
            touched[p] = much;
            normal = plus(normal, times(normals[p], much));
            middle = plus(middle, times(mesh.points[p], much));
            all += much;
        }
        if (all <= 0) continue;
        normal = dot(normal, normal) > 1e-12 ? unit(normal) : dab.normal;
        middle = times(middle, 1 / all);
        for (const auto& [p, much] : touched) {
            Vec3 by;
            switch (tool) {
            case SculptTool::pull: by = times(normal, dab.radius * pullStep); break;
            case SculptTool::push: by = times(normal, -dab.radius * pullStep); break;
            case SculptTool::smooth: by = times(minus(nextTo[p], mesh.points[p]), smoothStep); break;
            case SculptTool::flatten: by = times(normal, dot(minus(middle, mesh.points[p]), normal) * flatStep); break;
            case SculptTool::grab: by = dab.by; break;
            }
            moved[p] = plus(moved[p], times(by, much));
        }
    }
    Mesh result = mesh;
    for (std::size_t p = 0; p < moved.size(); ++p) result.points[p] = plus(result.points[p], moved[p]);
    return result;
}

} // namespace accursed
