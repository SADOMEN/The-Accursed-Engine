// Made by AI
#pragma once

#include <functional>
#include <memory>
#include <stdexcept>
#include <string>

#include "accursed/blocks/block_grid.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

class BlocksError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Sent when someone digs or builds.
struct BlockChanged {
    std::string scene;
    BlockPlace place;
    BlockId block = air;
    BlockTurn turn;
};

// The same for a panel, against side 0 to 5 of a place.
struct PanelChanged {
    std::string scene;
    BlockPlace place;
    int side = 0;
    BlockId block = air;
};

// The "blocks" contract. Gives a scene a world of blocks or tiles, which is
// drawn near the point of interest and solid everywhere.
class Blocks {
public:
    virtual ~Blocks() = default;

    // view is how far away blocks are drawn, in meters.
    virtual void addWorld(const std::string& scene, std::shared_ptr<const BlockKinds> kinds,
                          const LandscapeSettings& settings, double view) = 0;
    // Null when the scene has no blocks.
    [[nodiscard]] virtual const BlockGrid* find(const std::string& scene) const = 0;
    virtual void setBlock(const std::string& scene, const BlockPlace& place, BlockId block, BlockTurn turn = {}) = 0;
    // Puts a panel against one side of a place, or takes it away with air. Nothing happens where it can not be.
    virtual void setPanel(const std::string& scene, const BlockPlace& place, int side, BlockId block) = 0;
    // Leaves out the parts that turn, for something else that draws them.
    virtual void showParts(const std::string& scene, PartsShown parts) = 0;
    // What to draw around, usually the player.
    virtual void lookAt(const std::string& scene, Vec3 focus) = 0;

    // Mods add their own landscape shapes here.
    using ShapeMaker = std::function<std::shared_ptr<const Landscape>(const LandscapeSettings&)>;
    virtual void addShape(const std::string& name, ShapeMaker maker) = 0;
    // Puts something on top of every landscape, such as plants. One with the same name takes its place.
    using LayerMaker = std::function<std::shared_ptr<const Landscape>(std::shared_ptr<const Landscape> below, const LandscapeSettings&, const BlockKinds&)>;
    virtual void addLayer(const std::string& name, LayerMaker maker) = 0;
};

// The Blocks module that comes with the engine.
[[nodiscard]] std::unique_ptr<Module> makeBlocks();

} // namespace accursed
