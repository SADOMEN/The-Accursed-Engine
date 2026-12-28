#pragma once

// Painting on skins. This knows nothing about windows or the mouse.

#include <memory>
#include <vector>

#include "accursed/project/skin.hpp"

namespace accursed {

enum class SkinTool { brush, erase, fill, pick };

struct Brush {
    double size = 1;     // pixels on a cuboid. On other shapes, 1 is 1/32 of a meter
    double strength = 1; // 0 to 1
    bool soft = false;   // fades out towards the edge. Only on other shapes
};

// One stroke of the brush on one part. Going over the same place twice in a
// stroke does not make it any stronger.
class Stroke {
public:
    // Starts a skin for the part when it has none.
    Stroke(const ModelPart& part, const Brush& brush, const Color& color, bool erase, int detail);

    void at(Pixel pixel);                              // on a cuboid
    void at(const Vec3& point, const Vec3& normal);    // on any other shape, at a point of the model
    [[nodiscard]] int detail() const { return detail_; }
    [[nodiscard]] std::shared_ptr<const Image> skin() const { return std::make_shared<const Image>(now_); }

private:
    void cover(std::size_t pixel, double amount);

    Brush brush_;
    Color color_;
    bool erase_;
    int detail_;
    Image before_, now_;
    std::vector<float> covered_;
    std::vector<PixelSpot> spots_; // other shapes only
    // Squares of pixels and the space they take up, to skip those out of reach.
    struct Area {
        int x, y;
        Vec3 low, high;
    };
    std::vector<Area> areas_;
};

// Colors the whole patch of one color around a pixel of a cuboid's side, or all of another shape.
[[nodiscard]] std::shared_ptr<const Image> filled(const ModelPart& part, Pixel pixel, const Color& color, int detail);

// The color that is seen at a pixel, or at a point of another shape.
[[nodiscard]] Color colorAt(const ModelPart& part, Pixel pixel);
[[nodiscard]] Pixel nearestPixel(const ModelPart& part, const Vec3& point, const Vec3& normal);

// Moves a skin to a shape with other faces, so it looks the same where the two
// shapes touch. Both shapes are where they are in the model. mirrored takes it
// from the other side of the model instead, left to right. Null when there is no skin.
[[nodiscard]] std::shared_ptr<const Image> carriedOver(const ModelPart& from, const ModelPart& to, bool mirrored = false);

} // namespace accursed
