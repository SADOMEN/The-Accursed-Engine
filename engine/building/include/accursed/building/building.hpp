// Made by AI
#pragma once

#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"
#include "accursed/project/text_file.hpp"

namespace accursed {

// One block that someone put down. Written as "stone", or "stairs turned 0, 90, 0".
struct BuiltBlock {
    std::string block; // empty makes a hole
    BlockTurn turn;
    auto operator<=>(const BuiltBlock&) const = default;
};
using BuiltBlocks = std::map<BlockPlace, BuiltBlock>;
[[nodiscard]] std::string wordsOf(const BuiltBlock& block);

// Everything that was built and dug by hand in a scene. Each line of its [built] says what goes
// where, such as: 1 = stone at 3 0 5, 3..7 1 5
[[nodiscard]] BuiltBlocks readBuilt(const Section& section);
[[nodiscard]] std::vector<std::pair<std::string, std::string>> writeBuilt(const BuiltBlocks& blocks);

// A small thing made of blocks, such as a house or a tree. Its lowest layer stands on the ground,
// with 0, 0, 0 in the middle.
struct Structure {
    std::string name;
    BuiltBlocks blocks;
    int reach = 0;             // furthest from the middle, along x or z
    int lowest = 0, highest = 0;
};

// The text of a file in the folder structures. The blocks can come from anywhere in a world.
// Throws a BlocksError when they are too far apart, or are more kinds than there are letters.
[[nodiscard]] std::string structureText(const BuiltBlocks& blocks);

// A building, village or dungeon that the world made by itself.
struct Settlement {
    std::string kind, name; // such as "village", and what this one is called, or empty
    BlockPlace middle;
    std::uint32_t seed = 0; // a number of its own, the same each time in the same world
    int version = 1;        // of the land there, see LandscapeSettings::version
    int low = 0;            // the height of its lowest layer, for one from a drawing
};

// A mountain with lava in it.
struct Volcano {
    std::string kind;
    BlockPlace middle;    // right above the lava in its crater
    int crater = 0, radius = 0;
    double warms = 0;     // meters from its middle that are warmer because of it
};

// One block of something that is not there yet.
struct PlannedBlock {
    BlockPlace place;
    BlockId block = air;
    BlockTurn turn;
    Panels panels{}; // thin walls in the same place
};

// The "world building" contract. It adds biomes, plants and structures to every landscape, with
// [biome], [plant], [structure], [structures], [rocks], [deposit], [ore], [hollow], [cave] and the files in the folder structures.
class WorldBuilding {
public:
    virtual ~WorldBuilding() = default;
    // Everything from the game's files.
    [[nodiscard]] virtual const std::map<std::string, Structure>& structures() const = 0;
    // Whether something with this name can be in a pool: a drawn structure, a [building], a [dungeon] or a [village].
    [[nodiscard]] virtual bool isStructure(const std::string& name) const = 0;
    // Every block that a [building], with its rooms and what stands in them, or a drawn structure would have with its
    // middle here, also those that make room. The same place always gives the same. The door of a [building] is at the
    // side of 'way': 0 for east, 1 for north, 2 for west and 3 for south. Empty when it can not be there.
    [[nodiscard]] virtual std::vector<PlannedBlock> planned(const std::string& scene, const std::string& name, const BlockPlace& at, int way) const = 0;
    [[nodiscard]] virtual bool canPlan(const std::string& name) const = 0;
    // Puts one in a scene now. Throws a BlocksError when there is no such structure or world.
    virtual void build(const std::string& scene, const std::string& structure, const BlockPlace& at) = 0;
    // What is at a place without anything that was built by hand.
    [[nodiscard]] virtual BlockId natural(const std::string& scene, const BlockPlace& at) const = 0;
    // Whether a structure, or anything that was built or dug, is within so many blocks along x or z.
    // Plants do not count.
    [[nodiscard]] virtual bool isBuilt(const std::string& scene, const BlockPlace& at, int reach) const = 0;
    // The name of the biome there, or empty when the scene has none.
    [[nodiscard]] virtual std::string biome(const std::string& scene, int x, int z) const = 0;
    // The name of the [cave] that a place under the ground belongs to, or empty.
    [[nodiscard]] virtual std::string cave(const std::string& scene, const BlockPlace& at) const = 0;
    // Whether a place has this name: of its biome, its climate or its cave, or of a group that they are in.
    [[nodiscard]] virtual bool isIn(const std::string& scene, const BlockPlace& at, const std::string& name) const = 0;
    // How much of the ground is ore that nobody dug up yet, from 0 to 1 for the name of each [ore] that is there.
    // Looks this many blocks around a place, or with down at everything below it.
    [[nodiscard]] virtual std::map<std::string, double> oreNear(const std::string& scene, const BlockPlace& at, int reach, bool down) const = 0;
    // Those with their middle within so many blocks along x or z, the nearest first. Without kinds it is all of them.
    [[nodiscard]] virtual std::vector<Settlement> settlements(const std::string& scene, const BlockPlace& at, int within, const std::vector<std::string>& kinds) const = 0;
    // Those with their middle within so many blocks, the nearest first.
    [[nodiscard]] virtual std::vector<Volcano> volcanoes(const std::string& scene, const BlockPlace& at, int within) const = 0;
    // Where one of them has these blocks, as it was made.
    [[nodiscard]] virtual std::vector<std::pair<std::string, BlockPlace>> furniture(const std::string& scene, const Settlement& of, const std::vector<std::string>& blocks) const = 0;
    // In degrees Celsius: the climate at the surface, colder up high, and hot near the bottom.
    [[nodiscard]] virtual double temperature(const std::string& scene, const BlockPlace& at) const = 0;
    // How much warmer it feels above the ground for now, such as in a heat wave. Only the value 'temperature' has it.
    virtual void setWarmer(double degrees) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeWorldBuilding();

} // namespace accursed
