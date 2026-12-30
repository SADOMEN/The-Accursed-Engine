// Made by AI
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

// How a pixel of a skin gives light: not, all around, straight out of its face, or in one direction of the model.
enum class Glow : std::uint8_t { none, around, out, up, down, left, right, front, back };

// How a pixel of a skin looks in the light.
struct Surface {
    std::uint8_t shine = 0; // from dull to like a mirror
    std::uint8_t metal = 0; // the lights in it get its own color, and the rest is darker
    std::int8_t raised = 0; // higher than the pixels around it, or lower when less than 0
    friend bool operator==(const Surface&, const Surface&) = default;
};

struct Image {
    int width = 0, height = 0;
    std::vector<std::uint8_t> pixels; // red, green, blue, alpha, from the top left
    // For skins. Pixels only mix with others in the same square of this many,
    // which keeps faces apart when they are far away. 1 never mixes any.
    int square = 1;
    bool smooth = false; // blends from pixel to pixel instead of showing sharp squares
    std::vector<Glow> glow; // for skins: one for each pixel, or empty when none glows. Those are always fully bright

    std::vector<Surface> surface; // for skins as well: one for each pixel, or empty when all of it is plain. People see these as materials

    [[nodiscard]] Surface surfaceAt(std::size_t pixel) const { return surface.empty() ? Surface{} : surface.at(pixel); }
    void setSurface(std::size_t pixel, const Surface& value) {
        if (surface.empty() && value == Surface{}) return;
        if (surface.empty()) surface.resize(pixels.size() / 4);
        surface.at(pixel) = value;
    }
    [[nodiscard]] Glow glowAt(std::size_t pixel) const { return glow.empty() ? Glow::none : glow.at(pixel); }
    void setGlow(std::size_t pixel, Glow value) {
        if (glow.empty() && value == Glow::none) return;
        if (glow.empty()) glow.resize(pixels.size() / 4);
        glow.at(pixel) = value;
    }
    // Takes over everything about a pixel of another picture.
    void take(std::size_t pixel, const Image& from, std::size_t other) {
        for (std::size_t i = 0; i < 4; ++i) pixels[pixel * 4 + i] = from.pixels[other * 4 + i];
        setGlow(pixel, from.glowAt(other));
        setSurface(pixel, from.surfaceAt(other));
    }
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
    bool bright = false; // always fully bright, and blocks no light
    bool onTop = false; // drawn over everything before it, however near that is
    bool hidden = false; // out of the camera's sight, and only there to cast a shadow
    std::uint64_t owner = 0; // the object it is part of
    std::vector<std::uint32_t> lights; // which of the frame's lights reach it, mostLightsOnBox at most
    Color tint;           // mixed with everything, also with the skin
    float shine = 0;      // how much it mirrors the lights, from 0 to 1
    bool cutout = false;  // clear pixels of the skin are holes, and it blocks no light
    float clear = 0;      // how much one sees through it, from 0 to 1
    // Mixed with what is behind it. It blocks no light either.
    [[nodiscard]] bool seeThrough() const { return clear > 0 || (mesh && !mesh->faceClear.empty()); }
};

// How the finished picture is changed. As it is here, nothing happens. Flat pictures, such as text, stay the same.
struct ScreenLook {
    double brightness = 1, contrast = 1;
    double colorful = 1;  // 0 is only gray
    double darkEdges = 0; // from 0 to 1
    Color tint;
    Color cover{0, 0, 0}; // laid over everything, from not at all with 0 to nothing else with 1
    double covered = 0;
    [[nodiscard]] bool plain() const {
        return brightness == 1 && contrast == 1 && colorful == 1 && darkEdges == 0 && covered == 0 && tint.red == 1 && tint.green == 1 && tint.blue == 1;
    }
};

// A light that fades away until nothing is left at its reach.
struct FrameLight {
    std::array<float, 3> place{}; // measured from the camera's eye
    float reach = 0;
    std::array<float, 3> color{}; // already multiplied by its strength, so it can be more than 1
    std::uint64_t inside = 0; // an object that does not block it, because the light is inside, or 0
    std::array<float, 3> towards{}; // the middle of its beam
    float edge = -2; // the cosine of the angle from there to where the beam ends, or -2 to shine all around
    float clear = 0.05f; // nothing closer than this along x, y or z blocks it
};

// Drawn over everything else, pixel for pixel. It never changes either.
struct FlatPicture {
    std::shared_ptr<const Image> image;
    int left = 0, top = 0;
};

// Everything a backend needs to draw one picture.
struct Frame {
    int width = 0, height = 0;
    Color background;
    // In flat pictures all sides are equally bright, and later boxes cover earlier ones.
    // Otherwise nearer boxes cover further ones. Those one can see through come after the others, the furthest one first,
    // and boxes on top come last.
    bool flat = false;
    static constexpr std::size_t mostLights = 256, mostLightsOnBox = 64;
    static constexpr std::size_t lightsWithShadows = 8; // the first ones, because each is a lot of work
    static constexpr int daylightPixels = 2048, lightPixels = 256; // how sharp the shadows are
    std::array<float, 3> towardsLight{0, 1, 0};
    std::array<float, 3> forward{0, 0, 1}; // the way the camera looks. Flat pictures ignore how deep a light is
    std::array<float, 3> daylight{1, 1, 1}; // shines everywhere. Already multiplied by its strength
    float shade = 0.4f; // the part of the daylight that is left on sides it does not shine on
    // Whether things block the light of others. Bright boxes block nothing.
    bool shadows = false;
    // From a place measured from the eye to the picture of what the daylight can see, from -1 to 1.
    Matrix toDaylight{};
    std::vector<FrameLight> lights; // on top of the daylight
    std::vector<Box> boxes;
    std::vector<FlatPicture> pictures;
    ScreenLook screen;
};

// Talks to the graphics card. Swap this to support another graphics system.
class GraphicsBackend {
public:
    virtual ~GraphicsBackend() = default;
    virtual void start(void* nativeWindow) = 0;
    // Also returns the picture when capture is true, which is slow.
    virtual Image draw(const Frame& frame, bool capture) = 0;
};

// The one for this operating system: direct3d11_backend.cpp on Windows, and opengl_backend.cpp on Linux.
[[nodiscard]] std::unique_ptr<GraphicsBackend> makeGraphics();

} // namespace accursed
