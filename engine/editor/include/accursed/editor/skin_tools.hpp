// Made by AI
#pragma once

// Painting on skins. This knows nothing about windows or the mouse.

#include <memory>
#include <vector>

#include "accursed/project/face_grids.hpp"

namespace accursed {

// Such as "Directional light, up".
[[nodiscard]] const char* glowName(Glow glow);

enum class SkinTool { brush, erase, fill, pick, grid };

// What the brush and the eraser draw while the mouse is dragged, on faces with sharp pixels.
enum class PaintShape { free, line, box, filledBox };
[[nodiscard]] std::vector<Pixel> pixelsOf(PaintShape shape, Pixel from, Pixel to);

struct Brush {
    double size = 1;     // pixels on a cuboid or a grid. On other shapes, 1 is 1/32 of a meter
    double strength = 1; // 0 to 1
    bool soft = false;   // fades out towards the edge. Only on other shapes
};

// One stroke of the brush on one part, either on its grids or on the rest. Going over the same place twice in a
// stroke does not make it any stronger.
class Stroke {
public:
    // Starts a skin for the part when it has none.
    Stroke(const ModelPart& part, const Brush& brush, const Color& color, bool erase, int detail, bool onGrids = false);

    Glow glow = Glow::none; // for what is painted from now on
    void at(Pixel pixel, const PixelArea& within);        // on a cuboid or a grid, staying inside within
    void at(const Vec3& point, const Vec3& normal);    // on any other shape, at a point of the model
    [[nodiscard]] std::shared_ptr<const Image> skin() const { return std::make_shared<const Image>(now_); }

private:
    void cover(std::size_t pixel, double amount);

    Brush brush_;
    Color color_;
    bool erase_;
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

// Colors the whole patch of one color and glow around a pixel, inside within, or all of a picture.
[[nodiscard]] std::shared_ptr<const Image> filled(Image picture, const PixelArea& within, Pixel pixel, const Color& color, Glow glow = Glow::none);
[[nodiscard]] std::shared_ptr<const Image> filled(Image picture, const Color& color, Glow glow = Glow::none);

// A face with sharp pixels: a side of a cuboid, or a grid.
struct SharpFace {
    std::size_t part = 0;
    std::size_t face = 0;             // one of those that show it
    bool onGrid = false;
    PixelArea area;                   // in the skin, or in the grids
    double width = 0, height = 0;     // meters
};
// Which faces are painted together.
enum class Together { no, part, model };
// The face itself, and the others with as many pixels and about the same size. Empty when it has no sharp pixels.
[[nodiscard]] std::vector<SharpFace> facesLike(const Model& model, std::size_t part, std::size_t face, Together together, bool tiles = false);
[[nodiscard]] Image cutOut(const Image& picture, const PixelArea& area);
// Stretched to fit, when it is not the same size. Each pixel stays sharp.
void putOver(Image& picture, const PixelArea& area, const Image& paint);
[[nodiscard]] Image quarterTurned(const Image& picture); // clockwise
[[nodiscard]] Image flipped(const Image& picture, bool upsideDown); // or left to right

// The color that is seen at a pixel of the skin, or of the grids.
[[nodiscard]] Color colorAt(const ModelPart& part, Pixel pixel, bool onGrids = false);
[[nodiscard]] Glow glowAt(const ModelPart& part, Pixel pixel, bool onGrids = false);
[[nodiscard]] Pixel nearestPixel(const ModelPart& part, const Vec3& point, const Vec3& normal);

// Moves a skin to a shape with other faces, so it looks the same where the two
// shapes touch. Both shapes are where they are in the model. mirrored takes it
// from the other side of the model instead, left to right. Null when there is no skin.
[[nodiscard]] std::shared_ptr<const Image> carriedOver(const ModelPart& from, const ModelPart& to, bool mirrored = false);

} // namespace accursed
