// Made by AI
#pragma once

#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/project/text_file.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/rigging/rig.hpp"

namespace accursed {

struct FaceGrids;

// One of the layers that a part is painted in. See paint_layers.hpp.
struct PaintLayer {
    std::string name;
    bool shown = true;
    double strength = 1; // from 0 to 1
    // Its own pixels, laid out as those of the part. Empty when there is no paint on it yet.
    std::shared_ptr<const Image> skin = {}, gridSkin = {};
};

// One piece of a model, such as an arm.
struct ModelPart {
    std::string name;
    Vec3 position; // of its middle
    Vec3 size{1, 1, 1};
    Turn turn;
    Color color{0.8f, 0.8f, 0.8f};
    double transparency = 0; // how much one sees through it, from 0 to 100
    // Empty for a plain box. Its points go from -0.5 to 0.5, and size stretches them.
    std::shared_ptr<const Mesh> mesh;
    bool smooth = false; // looks round where faces meet at a wide angle. See smooth.hpp
    // Pixels painted over the color, or empty. See skin.hpp for how they are laid out.
    std::shared_ptr<const Image> skin;
    // Grids of pixels on some faces of a shape, and their pixels. Both or neither. See face_grids.hpp.
    std::shared_ptr<const FaceGrids> grids;
    std::shared_ptr<const Image> gridSkin;
    // Layers of paint, from the bottom to the top, or none. The skin and the grids are what they look like together.
    std::vector<PaintLayer> layers = {};
    // For pixels that glow: how bright their light is, and how many meters it goes. See glow.cpp.
    double glowStrength = 1, glowReach = 8;
    // The point it turns around when it is animated, compared with its middle and turned along with
    // it, and the part it goes along with. Worked out from the names when left empty. See joints.hpp.
    std::optional<Vec3> joint;
    std::string attachedTo;
    // The part whose bending this one copies on top of its own, or empty when it only bends by itself. In a
    // wave it does so a little later, as in the tail of a fish. Otherwise at the same time, as in a fist.
    std::string bendsWith;
    bool wave = false;
    Substance substance = {}; // what it is made of, for physics
    // Kept by the model editor while the part is changed. Its left and right half stay alike, or it stays
    // the mirror image of the part with this name.
    bool symmetric = false;
    std::string mirrorOf;
};

// Something built from parts: a player, an enemy, an item, a block or a tile.
// 1 unit is 1 meter, as long as one block. y is up, and the front faces towards -z.
struct Model {
    std::string base; // the base model it started from, if any
    std::vector<ModelPart> parts;
};

// Whether any part moves by physics, so that it needs a rig.
[[nodiscard]] bool hasPhysics(const Model& model);

// The smallest box that fits the whole model.
struct Bounds {
    Vec3 low, high;
    [[nodiscard]] Vec3 size() const { return {high.x - low.x, high.y - low.y, high.z - low.z}; }
    [[nodiscard]] Vec3 middle() const { return {(low.x + high.x) / 2, (low.y + high.y) / 2, (low.z + high.z) / 2}; }
};
[[nodiscard]] Bounds boundsOf(const Model& model);
// Larger or smaller in every direction, measured from the middle of its bottom.
[[nodiscard]] Model scaled(Model model, double times);

// Models are text files, with one [part name] for each piece. Their skins are
// together in one picture with the same name, ending in .png.
[[nodiscard]] Model parseModel(const std::string& text, const std::string& file, const Image* skins = nullptr);
[[nodiscard]] std::string writeModel(const Model& model);

// The picture with the skins of every part, one below the other, and their layers of paint under
// those. Empty when there are none.
[[nodiscard]] Image skinsOf(const Model& model);

[[nodiscard]] Model loadModel(const std::filesystem::path& path, const std::string& file);
// The picture with the skins of a model, next to its file. There may be none.
[[nodiscard]] std::filesystem::path pictureOf(const std::filesystem::path& model);
// Replaces the file in one go, so a running game never reads half of it.
void saveModel(const Model& model, const std::filesystem::path& path);

// How to draw a model so that offset, measured in the model, sits at the object's position.
[[nodiscard]] Look lookOf(const Model& model, Vec3 offset);
// The light that comes from its glowing pixels, placed in the same way.
[[nodiscard]] std::vector<Light> lightsOf(const Model& model, Vec3 offset);

// Text from a file name and back, whatever language it is in.
[[nodiscard]] std::string toText(const std::filesystem::path& path);
[[nodiscard]] std::filesystem::path toPath(const std::string& text);

} // namespace accursed
