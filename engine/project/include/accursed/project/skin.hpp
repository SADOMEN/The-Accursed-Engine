// Made by AI
#pragma once

// Skins: the pixels painted on models.
//
// A cuboid (any plain box) has six named sides with the same number of pixels
// each, such as 16 x 16. Its skin shows them like this, each as you would see
// it when looking straight at that side:
//
//     front   back  top
//     bottom  left  right
//
// Any other shape has one square picture, with a small square in it for each
// face. Those are painted with a brush on the shape itself. Chosen faces can
// have a sharp grid of pixels instead, see face_grids.hpp.

#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include "accursed/project/model.hpp"

namespace accursed {

enum class Side { front, back, top, bottom, left, right };
[[nodiscard]] const char* sideName(Side side);

[[nodiscard]] inline bool isCuboid(const ModelPart& part) { return !part.mesh; }

// How many pixels wide each side of a cuboid is, or the whole picture of another shape.
// The usual number when it has no skin yet: 8 for tiles, 16 for cubes, 32 for other cuboids.
[[nodiscard]] int detailOf(const ModelPart& part, bool tile = false);
// The other choices to offer.
[[nodiscard]] std::vector<int> detailChoices(const ModelPart& part);
[[nodiscard]] Image clearSkin(const ModelPart& part, int detail);
// The same skin with more or fewer pixels.
[[nodiscard]] Image withDetail(const ModelPart& part, int detail);

// The shape along with where each corner is in the skin. Empty means a box.
[[nodiscard]] std::shared_ptr<const Mesh> skinMesh(const std::shared_ptr<const Mesh>& mesh);

// The place on a side of a box, which goes from -0.5 to 0.5. across and down
// are from 0 to 1, as seen when looking at that side.
[[nodiscard]] Vec3 onSide(Side side, double across, double down);
// Which side of a box each face of boxMesh() is.
[[nodiscard]] Side sideOfFace(std::size_t face);

struct Pixel {
    int x = 0, y = 0;
    auto operator<=>(const Pixel&) const = default;
};
// The pixel of a cuboid's skin at a point of the model on one of its faces.
[[nodiscard]] Pixel pixelAt(const ModelPart& part, std::size_t face, Vec3 point, int detail);

// Where each pixel of a skin is on the model.
struct PixelSpot {
    Vec3 point, normal;
    bool used = false; // some pixels belong to no face
    int face = -1;
};
[[nodiscard]] std::vector<PixelSpot> spotsOf(const ModelPart& part, int detail);

// Whether any pixel gives light. The other side of the model for one that shines left or right.
[[nodiscard]] bool glows(const std::shared_ptr<const Image>& image);
[[nodiscard]] Glow mirrored(Glow glow);
// The glow of a skin as a picture of its own, for files, and back again. Each kind has its own color.
[[nodiscard]] Image glowPicture(const Image& skin);
void readGlow(Image& skin, const Image& picture, int left, int top);

// The same for its materials: red is the shine, green is the metal, and blue is how high it is, with 128 for level.
[[nodiscard]] bool hasMaterial(const std::shared_ptr<const Image>& image);
[[nodiscard]] Image materialPicture(const Image& skin);
void readMaterial(Image& skin, const Image& picture, int left, int top);

// The picture of a model for an inventory: its front, seen straight on. For a
// block or anything else that is one cuboid, that is exactly its front side.
[[nodiscard]] Image inventoryPicture(const Model& model);

} // namespace accursed
