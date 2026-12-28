#pragma once

#include <array>
#include <cstdint>
#include <memory>
#include <stdexcept>
#include <vector>

#include "accursed/rendering/mesh.hpp"

namespace accursed {

class RenderingError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct Image {
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels; // red, green, blue, alpha, from the top left
    // For skins. Pixels only mix with others in the same square of this many,
    // which keeps faces apart when they are far away. 1 never mixes any.
    int square = 1;
    bool smooth = false; // blends from pixel to pixel instead of showing sharp squares
};

// Row by row. Multiplies a column of x, y, z, 1.
using Matrix = std::array<float, 16>;

struct Box {
    Matrix toScreen{}; // from the box's own corners (-0.5 to 0.5) to the screen
    Matrix turn{};     // from the way a side faces to the way it faces in the world, for light
    Color color;
    // Another shape to draw in place of the box. It never changes, so a
    // backend can keep it on the graphics card.
    std::shared_ptr<const Mesh> mesh;
    // Painted over the color, where the mesh says. Never changes either.
    std::shared_ptr<const Image> skin;
    bool onTop = false; // drawn over everything before it, however near that is
};

// Everything a backend needs to draw one picture.
struct Frame {
    int width = 0, height = 0;
    Color background;
    // Flat pictures have no light, and later boxes cover earlier ones.
    // Otherwise nearer boxes cover further ones, and boxes on top come last.
    bool flat = false;
    std::array<float, 3> towardsLight{0, 1, 0};
    std::vector<Box> boxes;
};

// Talks to the graphics card. Swap this to support another graphics system.
class GraphicsBackend {
public:
    virtual ~GraphicsBackend() = default;
    virtual void start(void* nativeWindow) = 0;
    // Also returns the picture when capture is true, which is slow.
    virtual Image draw(const Frame& frame, bool capture) = 0;
};

[[nodiscard]] std::unique_ptr<GraphicsBackend> makeDirect3D11Backend();

} // namespace accursed
