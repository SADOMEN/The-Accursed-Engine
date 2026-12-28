// Made by AI
#pragma once

// Tools that change a shape. They work on a mesh measured in the model's own
// space, know nothing about windows or mice, and never change their input.

#include <cstdint>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "accursed/project/model.hpp"

namespace accursed {

using PointId = std::uint32_t;
using FaceId = std::uint32_t;
using Edge = std::pair<PointId, PointId>; // smaller number first
[[nodiscard]] inline Edge edgeOf(PointId a, PointId b) { return a < b ? Edge{a, b} : Edge{b, a}; }

// ---- Shapes to add. Each fits in a box from -0.5 to 0.5. ----
struct ShapeKind {
    std::string name;
    std::shared_ptr<const Mesh> mesh; // empty for a plain box
};
[[nodiscard]] const std::vector<ShapeKind>& shapeKinds();

// ---- Between a part and a mesh in the model's space ----
[[nodiscard]] Mesh meshOf(const ModelPart& part);
// The same part with a new shape. Its size and position are measured again to
// fit, and its skin moves along. During a drag, the skin is only worked out again
// when the faces change. finished works it out once more, for the final shape.
[[nodiscard]] ModelPart withMesh(ModelPart part, const Mesh& mesh, bool finished = false);

[[nodiscard]] std::set<Edge> edgesOf(const Mesh& mesh);

// ---- The tools. Each returns the new mesh and what should be selected in it. ----
struct Changed {
    Mesh mesh;
    std::set<FaceId> faces;
    std::set<Edge> edges;
};

// Pulls out new sides around the chosen faces. The new faces start exactly
// where the old ones were, ready to be moved.
[[nodiscard]] Changed extrudeFaces(const Mesh& mesh, const std::set<FaceId>& faces);
// Makes a new face from each edge, ready to be moved.
[[nodiscard]] Changed extrudeEdges(const Mesh& mesh, const std::set<Edge>& edges);
// Makes a smaller copy of each chosen face inside it.
[[nodiscard]] Changed insetFaces(const Mesh& mesh, const std::set<FaceId>& faces, double amount);
// Cuts all the way around the shape, through the four-sided faces next to the edge.
[[nodiscard]] Changed loopCut(const Mesh& mesh, Edge edge, int cuts);
// Cuts each chosen face into smaller four-sided ones.
[[nodiscard]] Changed subdivide(const Mesh& mesh, const std::set<FaceId>& faces);
[[nodiscard]] Changed removeFaces(const Mesh& mesh, const std::set<FaceId>& faces);

} // namespace accursed
