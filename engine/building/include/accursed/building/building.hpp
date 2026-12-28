// Made by AI
#pragma once

#include <map>
#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// A small thing made of blocks, such as a house or a tree. Its lowest layer stands on the ground,
// with 0, 0, 0 in the middle.
struct Structure {
    std::string name;
    std::map<BlockPlace, std::string> blocks; // names of blocks. Empty makes a hole
    int reach = 0;             // furthest from the middle, along x or z
    int lowest = 0, highest = 0;
};

// The "world building" contract. It adds biomes, plants and structures to every landscape, with
// [biome], [plant], [structure] and the files in the folder structures.
class WorldBuilding {
public:
    virtual ~WorldBuilding() = default;
    // Everything from the game's files.
    [[nodiscard]] virtual const std::map<std::string, Structure>& structures() const = 0;
    // Puts one in a scene now. Throws a BlocksError when there is no such structure or world.
    virtual void build(const std::string& scene, const std::string& structure, const BlockPlace& at) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeWorldBuilding();

} // namespace accursed
