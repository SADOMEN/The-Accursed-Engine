// Made by AI
#pragma once

// Putting grids of pixels on the faces of a shape. See face_grids.hpp for what a grid is.

#include <set>
#include <vector>

#include "accursed/editor/mesh_tools.hpp"
#include "accursed/project/face_grids.hpp"

namespace accursed {

// Puts one grid across the given faces, which should lie flat next to each
// other. It starts with what is painted there now. A cuboid stays as it is.
[[nodiscard]] ModelPart withGrid(ModelPart part, const std::set<FaceId>& faces, GridSize size);
// One grid on each flat area, for example on six areas of a box that has been cut into many faces.
[[nodiscard]] ModelPart withGrids(ModelPart part, const std::set<FaceId>& faces, GridSize size);
// Splits faces into groups that touch and lie flat next to each other.
[[nodiscard]] std::vector<std::set<FaceId>> flatAreas(const Mesh& mesh, const std::set<FaceId>& faces);

[[nodiscard]] ModelPart withoutGrid(ModelPart part, int grid);
[[nodiscard]] ModelPart withGridSize(ModelPart part, int grid, GridSize size);
// Turns a cuboid into a shape with a grid of any size on each of its six sides, keeping what is
// painted there. The sides of a cuboid itself are always square.
[[nodiscard]] ModelPart withSideGrids(ModelPart part, GridSize size);

// Makes one part of several. It keeps the name, the color and the joint of the last one. What is painted
// comes along, with its layers merged, and other colors turn into grids of that color.
[[nodiscard]] ModelPart joined(const std::vector<ModelPart>& parts);

// Gives a changed shape all the paint of the one it was, in every layer. mirrored takes it from the
// other side of the model, left to right.
void carryPaint(const ModelPart& from, ModelPart& to, bool mirrored = false);

// Gives a changed shape the grids of the faces its own faces came from. A
// cuboid's painted sides become grids. mirrored takes them from the other side
// of the model, left to right.
void carryGrids(const ModelPart& from, ModelPart& to, bool mirrored = false);

} // namespace accursed
