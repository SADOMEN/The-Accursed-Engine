// Made by AI
#pragma once

// Grids: sharp pixels, such as 16 x 16 or 8 x 24, put on chosen faces of a
// shape that is not a cuboid. They look and are painted like the sides of a
// cuboid. A cuboid never has them, because its sides already are grids.
//
// Several faces can share one grid. That happens when a face with a grid is
// cut into pieces, so cutting never changes how it looks.

#include <memory>
#include <optional>
#include <vector>

#include "accursed/project/skin.hpp"

namespace accursed {

// Some pixels of a picture that belong together.
struct PixelArea {
    int x = 0, y = 0, width = 0, height = 0;
    [[nodiscard]] bool contains(Pixel p) const { return p.x >= x && p.y >= y && p.x < x + width && p.y < y + height; }
};

struct GridSize {
    static constexpr int most = 256; // pixels, each way
    int width = 0, height = 0;
    friend bool operator==(const GridSize&, const GridSize&) = default;
};

struct FaceGrids {
    struct Use {
        int grid = -1; // -1 is no grid
        std::vector<PicturePoint> corners; // where each corner of the face is in the grid, from 0 to 1
    };
    std::vector<PixelArea> grids; // where each one is in ModelPart::gridSkin
    std::vector<Use> faces;    // one for each face of the shape
};

// The grid on a face, or null.
[[nodiscard]] const FaceGrids::Use* gridOn(const ModelPart& part, std::size_t face);

// The pixels of a face with sharp pixels: a side of a cuboid, or a grid. For a
// grid they are in gridSkin, and otherwise in skin. detail is for a cuboid.
[[nodiscard]] std::optional<PixelArea> areaOf(const ModelPart& part, std::size_t face, int detail);
// Which of those pixels is at a point of the model.
[[nodiscard]] Pixel gridPixelAt(const ModelPart& part, std::size_t face, const Vec3& point);

// The same grids, each with a picture of its own, which is easier to change.
struct LooseGrids {
    std::vector<Image> pictures;
    std::vector<FaceGrids::Use> faces;
};
[[nodiscard]] LooseGrids looseGrids(const ModelPart& part); // also works on a cuboid with a skin
// Puts them on the part, without those that no face uses. In the same order.
void setGrids(ModelPart& part, LooseGrids grids);
// Repeats the edge of each grid in the unused pixels beside it, after painting.
// Seen from far away the graphics card mixes pixels in squares, and those
// squares then only have colors of their own grid.
[[nodiscard]] std::shared_ptr<const Image> withEdges(std::shared_ptr<const Image> gridSkin, const FaceGrids& grids);

// The point of a triangle nearest to p, as shares of its second and third corner.
[[nodiscard]] std::pair<double, double> nearestOnTriangle(const Vec3& p, const Vec3& a, const Vec3& b, const Vec3& c);
// The place in a picture that belongs to the point of a face nearest to p.
struct OnFace {
    PicturePoint place;
    double distance2 = 0; // from p, squared
};
[[nodiscard]] OnFace nearestOnFace(const Mesh& mesh, const Mesh::Face& face, const std::vector<PicturePoint>& corners, const Vec3& p);

// What to draw for a part: the faces with a grid and the other faces are separate shapes.
[[nodiscard]] std::vector<LookPart> looksOf(const ModelPart& part, const Vec3& offset = {});

} // namespace accursed
