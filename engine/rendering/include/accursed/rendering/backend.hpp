#pragma once

#include <array>
#include <cstddef>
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
    Matrix place{};    // from the box's own corners to the world, measured from the camera's eye
    Color color;
    // Another shape to draw in place of the box. It never changes, so a
    // backend can keep it on the graphics card.
    std::shared_ptr<const Mesh> mesh;
    // Painted over the color, where the mesh says. Never changes either.
    std::shared_ptr<const Image> skin;
    bool onTop = false; // drawn over everything before it, however near that is
    bool hidden = false; // out of the camera's sight, and only there to cast a shadow
    std::uint64_t owner = 0; // the object it is part of
    std::vector<std::uint32_t> lights; // which of the frame's lights reach it, mostLightsOnBox at most
};

// A light that shines in every direction, and fades away until nothing is left at its reach.
struct FrameLight {
    std::array<float, 3> place{}; // measured from the camera's eye
    float reach = 0;
    std::array<float, 3> color{}; // already multiplied by its strength, so it can be more than 1
    std::uint64_t inside = 0; // an object that does not block it, because the light is inside, or 0
};

// Everything a backend needs to draw one picture.
struct Frame {
    int width = 0, height = 0;
    Color background;
    // In flat pictures all sides are equally bright, and later boxes cover earlier ones.
    // Otherwise nearer boxes cover further ones, and boxes on top come last.
    bool flat = false;
    static constexpr std::size_t mostLights = 256, mostLightsOnBox = 64;
    static constexpr std::size_t lightsWithShadows = 8; // the first ones, because each is a lot of work
    static constexpr int daylightPixels = 2048, lightPixels = 256; // how sharp the shadows are
    std::array<float, 3> towardsLight{0, 1, 0};
    std::array<float, 3> forward{0, 0, 1}; // the way the camera looks. Flat pictures ignore how deep a light is
    std::array<float, 3> daylight{1, 1, 1}; // shines everywhere. Already multiplied by its strength
    float shade = 0.4f; // the part of the daylight that is left on sides it does not shine on
    // Whether things block the light of others. Boxes that glow, whose turn is all zeros, block nothing.
    bool shadows = false;
    // From a place measured from the eye to the picture of what the daylight can see, from -1 to 1.
    Matrix toDaylight{};
    std::vector<FrameLight> lights; // on top of the daylight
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
