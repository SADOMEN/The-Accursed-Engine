// Made by AI
#pragma once

// Worlds made of blocks or tiles. One block is 1 x 1 x 1 meters, and one tile
// is 1 x 1 meters. A 2D world is a grid that is one block deep.

#include <array>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "accursed/blocks/block_turn.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/environment.hpp"

namespace accursed {

using BlockId = std::uint16_t;
constexpr BlockId air = 0;

// The block at 0, 0, 0 reaches from -0.5 to 0.5 across and from 0 to 1 upwards,
// just like a block model. So heights are always whole numbers.
struct BlockPlace {
    int x = 0, y = 0, z = 0;
    auto operator<=>(const BlockPlace&) const = default;
};
[[nodiscard]] BlockPlace blockAt(const Vec3& position);

// Thin walls. Against each of the six sides of a place can be a panel, on the inside, made of any whole block. What is
// in the middle of that place, such as a wire, stays. The numbers are those of the sides: low x, high x, low y, high y,
// low z and high z. Only worlds that are not flat have them.
using Panels = std::array<BlockId, 6>;
constexpr double panelThick = 0.25; // meters

struct SolidBox {
    Vec3 middle, size;
    int rule = -1; // of BlockKind::rules, or -1 for always
};

// What a part of a block can depend on: what is next to it. Sides are 0 to 5, for -x, x, down, up, -z and z, before
// the block is turned. A block's front is -z.
struct JoinTest {
    enum class What {
        joined, // something there that it joins with, in a row of at least 'many'
        faces,  // it joins with what is there, and that one's front looks to the side 'way'
        is      // the block there is named 'block'
    };
    What what = What::joined;
    int side = 0, many = 1, way = 0;
    std::string block;
    bool no = false; // when it is not so
};
using JoinRule = std::vector<JoinTest>; // all of them have to be so
constexpr std::size_t mostJoinRules = 32;
constexpr int joinReach = 4; // blocks that a row is followed
// Such as "left", "not below and above 2", "front faces left" or "below is lamp". Throws std::invalid_argument.
[[nodiscard]] JoinRule readJoinRule(const std::string& text);

// One kind of block, such as grass. Its parts are placed as in a block model.
constexpr int mostFluid = 8; // how much fits in one block
struct BlockKind {
    std::string name;
    std::vector<LookPart> parts;
    bool solid = true;
    std::optional<Light> light; // shines from the middle, and then the block itself is always bright
    std::vector<Light> glow;    // from glowing pixels in its skin, placed like the parts
    bool bars = false;          // something that oozes gets through it, such as a slime
    bool round = false;         // a trunk or a branch: it is round along the others like it that it touches
    std::string fluid;          // the fluid this is some of, or empty
    int amount = 0;             // of that fluid, up to mostFluid
    std::vector<std::string> countsAs; // names that others can join it by, such as "fence"
    std::vector<std::string> joins; // names of the blocks that it joins with, or what those count as. "solid" is every block with a whole side there
    std::vector<JoinRule> rules;
    // What it is made of, such as rock and granite, and what was made of it, such as bricks. Empty for most.
    std::string materialGroup, material, style;
    std::vector<bool> turning;  // for each part, whether it turns, such as a cogwheel. Can be left out
    std::vector<int> partRules; // for each part, the rule that has to be so for it to be there, or -1. Can be left out
};
[[nodiscard]] BlockKind plainBlock(const std::string& name, const Color& color);
// The same kind, already turned.
[[nodiscard]] BlockKind turned(BlockKind kind, BlockTurn turn);

// Every kind of block in a world. Numbers start at 1, because 0 is air.
class BlockKinds {
public:
    BlockId add(BlockKind kind);
    [[nodiscard]] std::size_t count() const { return kinds_.size(); }
    [[nodiscard]] const BlockKind& kind(BlockId id) const { return kinds_.at(id - 1u).kind; }
    [[nodiscard]] std::optional<BlockId> find(const std::string& name) const;
    // The first one of this style in a material, such as the bricks of granite.
    [[nodiscard]] std::optional<BlockId> styled(const std::string& material, const std::string& style) const;
    [[nodiscard]] bool anyLight() const { return anyLight_; }

    // Worked out once when a kind is added.
    struct Face {
        std::vector<Vec3> points;
        Color color;
        std::vector<PicturePoint> skin; // in pixels of picture(), or empty for a plain color
        std::vector<Vec3> normals; // which way it looks at each point, or empty when it is flat
        int side = -1; // 0 to 5 when it lies against that side of the block, so a neighbour can hide it
        int rule = -1; // of BlockKind::rules, or -1 for always
        float clear = 0; // how much one sees through it, from 0 to 1
        bool turns = false;
    };
    [[nodiscard]] const std::vector<Face>& faces(BlockId id) const { return kinds_.at(id - 1u).faces; }
    // Whether the block fills this whole side, after turning it. covers is only when one cannot see through it.
    [[nodiscard]] bool fills(BlockId id, int side, BlockTurn turn = {}) const { return (kinds_.at(id - 1u).filled >> sideBefore(side, turn) & 1) != 0; }
    [[nodiscard]] bool covers(BlockId id, int side, BlockTurn turn = {}) const { return (kinds_.at(id - 1u).covered >> sideBefore(side, turn) & 1) != 0; }
    // What a tree has of this when it grows by itself: the round one, where there is one. Its name ends with grownName.
    static constexpr const char* grownName = "_grown";
    [[nodiscard]] BlockId asGrown(BlockId id) const { return id == air ? air : find(kind(id).name + grownName).value_or(id); }
    // One of the pieces that round ones are drawn with: a side of a trunk, the end of one, or a branch to one that only
    // touches at a corner. Its points are around the middle of its block.
    struct RoundPiece {
        int axis = 1;                           // the way it goes along: 0 for x, 1 for y and 2 for z
        int beside = 0;                         // others like it next to it: one bit for each side
        bool endsLow = false, endsHigh = false; // whether one sees its ends
        double low = -0.5, high = 0.5;          // where these are, from the middle
        auto operator<=>(const RoundPiece&) const = default;
    };
    [[nodiscard]] std::vector<Face> roundFaces(BlockId id, const RoundPiece& piece) const;
    [[nodiscard]] std::vector<Face> branchFaces(BlockId id, const Vec3& way, bool begins) const;
    // Whether panels can be made of it: it is solid, and fills its place from side to side.
    [[nodiscard]] bool isWhole(BlockId id) const { return id != air && kinds_.at(id - 1u).kind.solid && kinds_.at(id - 1u).filled == 63; }
    // How a panel of it looks against one side, when there are others too, one bit for each side. The corners belong to
    // the one with the lowest number, so that no two are in the same place.
    [[nodiscard]] std::vector<Face> panelFaces(BlockId id, int side, int others) const;
    // Whether nothing is seen between two of these, such as two blocks of glass or of the same water.
    [[nodiscard]] bool alike(BlockId a, BlockId b) const { return a == b || (!kind(a).fluid.empty() && kind(a).fluid == kind(b).fluid); }
    [[nodiscard]] const std::vector<SolidBox>& boxes(BlockId id) const { return kinds_.at(id - 1u).boxes; }
    // The same around everything there is to see of it, also when it is not solid.
    [[nodiscard]] const std::vector<SolidBox>& looks(BlockId id) const { return kinds_.at(id - 1u).looks; }

    // Whether a block joins with another one that lies at one of its sides, with these sides turned already.
    [[nodiscard]] bool joins(BlockId id, BlockId other, int side, BlockTurn otherTurn) const;

    // The skins of every kind together, or null when none has one.
    [[nodiscard]] const std::shared_ptr<const Image>& picture() const { return picture_; }

private:
    // Adds a skin to the picture, and tells where it went.
    [[nodiscard]] PicturePoint place(const Image& skin);

    struct Known {
        BlockKind kind;
        std::vector<Face> faces;
        std::vector<SolidBox> boxes, looks;
        int covered = 0, filled = 0;
    };
    std::vector<Known> kinds_;
    bool anyLight_ = false;
    std::map<std::string, BlockId> names_;
    std::map<std::pair<std::string, std::string>, BlockId> styled_; // by material and style
    std::shared_ptr<const Image> picture_;
    std::shared_ptr<Image> growing_; // the same picture, for as long as nobody else has a copy of these kinds
    std::vector<std::pair<std::weak_ptr<const Image>, PicturePoint>> placed_;
    int rowX_ = 0, rowY_ = 0, rowHeight_ = 0; // where the next skin goes
};

constexpr int chunkSize = 16; // worlds are made, drawn and forgotten in cubes this wide

// Decides which block is where before anyone changes anything. The same place
// must always give the same answer, because places are forgotten and made again.
class Landscape {
public:
    virtual ~Landscape() = default;
    // The height of the ground's top.
    [[nodiscard]] virtual int surface(int x, int z) const = 0;
    // The same, or the top of the water where an ocean or river covers the ground.
    [[nodiscard]] virtual int top(int x, int z) const { return surface(x, z); }
    // Fills in blocks going up from lowY. They start as air.
    virtual void column(int x, int z, int lowY, std::span<BlockId, chunkSize> blocks) const = 0;
    // Nothing is made below lowest or above highest.
    [[nodiscard]] virtual int lowest() const = 0;
    [[nodiscard]] virtual int highest() const = 0;
    // Whether there is a cave here, when the top of the ground is at this height. For landscapes that move the ground.
    [[nodiscard]] virtual bool hollow(const BlockPlace& /*at*/, int /*top*/) const { return false; }
    // How the blocks of a column are turned, going up from lowY. Only asked when anyTurned.
    [[nodiscard]] virtual bool anyTurned() const { return false; }
    virtual void turns(int /*x*/, int /*z*/, int /*lowY*/, std::span<BlockTurn, chunkSize> /*turns*/) const {}
    // The panels of a column, going up from lowY. Only asked when anyPanels.
    [[nodiscard]] virtual bool anyPanels() const { return false; }
    virtual void panels(int /*x*/, int /*z*/, int /*lowY*/, std::span<Panels, chunkSize> /*panels*/) const {}
    // The landscape that makes this place, when there are others far away, such as other dimensions.
    [[nodiscard]] virtual const Landscape& part(int /*x*/) const { return *this; }
};

// Settings for the landscapes that come with the engine.
struct LandscapeSettings {
    std::string scene; // the one it is for
    std::string shape = "hills";
    std::uint32_t seed = 1;
    int ground = 0;     // the usual height
    int hills = 6;      // how far the ground goes above and below that
    double width = 48;  // from one hill to the next
    int depth = 32;     // how far down the world goes
    int topsoil = 3;    // how many blocks of under there are
    bool caves = true;
    bool flat = false;  // a 2D world
    double daylightReach = 0; // 2D: how many meters into the ground the daylight goes, or 0 for everywhere
    BlockId surface = 1, under = 1, deep = 1;
    BlockId core = 1;   // near the bottom of the world
    int coreDepth = 0;  // how many blocks of it
    // Counts up when a game changes what grows. Parts of a saved world where players were keep what they had.
    int version = 1;
    static constexpr int partSize = 48; // meters
    // Other dimensions are far away in the same world, so that players can be in several of them at once. Number 0 is
    // the world itself, around x = 0, and each other one is this many blocks further along x.
    static constexpr int regionWidth = 1000000;
    [[nodiscard]] static int regionAt(double x) { return static_cast<int>(std::floor(x / regionWidth + 0.5)); }
    int region = 0;
    std::vector<LandscapeSettings> regions; // only of the world itself
    // For a [landscape] below a roof of rock, or of islands in the air. Something else makes them.
    int roof = 0;       // blocks from the usual height of the ground to the roof, or 0 for none
    BlockId roofLight = air; // some places of the roof are made of this
    int islands = 0;    // how wide the islands are, or 0 for solid ground
    BlockId sea = air;  // fills everything below seaLevel that is open to the sky
    int seaLevel = 0;
    std::shared_ptr<const std::map<std::pair<int, int>, int>> older; // the version of such parts, or null
    [[nodiscard]] int versionAt(int x, int z) const {
        if (!older) return version;
        const auto part = [](int at) { return (at >= 0 ? at : at - partSize + 1) / partSize; };
        const auto found = older->find({part(x), part(z)});
        return found == older->end() ? version : found->second;
    }
    bool operator==(const LandscapeSettings&) const = default;
};
// "hills" or "level". Null for any other shape.
// The lowest block is never the core, so that nobody falls out of a world with a molten one.
[[nodiscard]] std::shared_ptr<const Landscape> makeLandscape(const LandscapeSettings& settings);
// One landscape out of several, by the number of their region. There has to be one with number 0, which is also what
// every other place has.
[[nodiscard]] std::shared_ptr<const Landscape> makeRegions(std::map<int, std::shared_ptr<const Landscape>> regions);

// Which parts of blocks a grid draws. Something else can draw the ones that turn, because they move.
enum class PartsShown { all, still, turning };

// All the blocks of one world. It has no edges: each part is made when it is first needed.
class BlockGrid {
public:
    BlockGrid(std::shared_ptr<const BlockKinds> kinds, std::shared_ptr<const Landscape> landscape, bool flat, double daylightReach = 0);

    [[nodiscard]] BlockId at(const BlockPlace& place) const;
    [[nodiscard]] BlockTurn turnAt(const BlockPlace& place) const;
    void set(const BlockPlace& place, BlockId block, BlockTurn turn = {});
    [[nodiscard]] Panels panelsAt(const BlockPlace& place) const;
    [[nodiscard]] BlockId panelAt(const BlockPlace& place, int side) const { return panelsAt(place).at(static_cast<std::size_t>(side)); }
    // False when it can not be there: in a flat world, of something that is not whole, or where a whole block is.
    [[nodiscard]] bool canPanel(const BlockPlace& place, int side, BlockId block) const;
    void setPanel(const BlockPlace& place, int side, BlockId block);
    // Whether nothing is there, no panels either, so that somebody can stand in it.
    [[nodiscard]] bool isFree(const BlockPlace& place) const { return at(place) == air && panelsAt(place) == Panels{}; }
    // Whether this point is in a panel.
    [[nodiscard]] bool isInPanel(const Vec3& point) const;
    // Whether a panel stands between a place and the next one on this side.
    [[nodiscard]] bool isWalled(const BlockPlace& place, int side) const;
    // The rules of the block there that are so now, one bit for each.
    [[nodiscard]] std::uint32_t rulesAt(const BlockPlace& place) const { return rulesAt(place, at(place), turnAt(place)); }
    // The same as if this block was there.
    [[nodiscard]] std::uint32_t rulesAt(const BlockPlace& place, BlockId id, BlockTurn turn) const;
    // The box around what one sees of the block there, as it is turned and joined, and never outside of its own place.
    // Its middle is meters from the middle of the underside, as in SolidBox.
    [[nodiscard]] SolidBox shapeAt(const BlockPlace& place) const;

    // Every place that someone changed, and what is there now. For saved games.
    struct Change {
        BlockId block = air;
        BlockTurn turn;
    };
    [[nodiscard]] const std::map<BlockPlace, Change>& changes() const { return changes_; }

    // The same for panels.
    [[nodiscard]] const std::map<BlockPlace, Panels>& panelChanges() const { return panelChanges_; }

    [[nodiscard]] const BlockKinds& kinds() const { return *kinds_; }
    [[nodiscard]] const Landscape& landscape() const { return *landscape_; }
    [[nodiscard]] bool flat() const { return flat_; }
    void show(PartsShown parts) { shownParts_ = parts; }
    [[nodiscard]] PartsShown shownParts() const { return shownParts_; }
    [[nodiscard]] double daylightReach() const { return flat_ ? daylightReach_ : 0; }
    // The heights that can have blocks in them, including changes.
    [[nodiscard]] int lowest() const { return lowest_; }
    [[nodiscard]] int highest() const { return highest_; }

    // Chunks are counted in steps of chunkSize blocks.
    [[nodiscard]] static BlockPlace chunkOf(const BlockPlace& place);
    // The middle of a chunk, and its shape as one mesh around that middle, with
    // points from -0.5 to 0.5. Null when there is nothing to see. Flat cameras
    // only need the fronts.
    [[nodiscard]] Vec3 chunkMiddle(const BlockPlace& chunk) const;
    [[nodiscard]] std::shared_ptr<const Mesh> chunkMesh(const BlockPlace& chunk, bool onlyFronts) const { return chunkShape(chunk, onlyFronts).solid; }
    // The same, with the faces that one can see through apart.
    struct ChunkShape {
        std::shared_ptr<const Mesh> solid, clear; // null when there are none
    };
    [[nodiscard]] ChunkShape chunkShape(const BlockPlace& chunk, bool onlyFronts) const;
    // The lights of the blocks in a chunk, compared with its middle. Buried blocks give none.
    [[nodiscard]] std::vector<Light> chunkLights(const BlockPlace& chunk) const;
    // Frees chunks further than this many chunks away. Changed ones are kept.
    void forget(const BlockPlace& chunk, int further);
    [[nodiscard]] std::size_t chunksKept() const { return chunks_.size(); }

private:
    struct Chunk {
        std::array<BlockId, chunkSize * chunkSize * chunkSize> blocks{};
        std::vector<BlockTurn> turns; // empty while no block here is turned
        std::map<std::size_t, Panels> panels; // only of places that have some
        bool empty = true, changed = false;
        [[nodiscard]] BlockTurn turn(std::size_t slot) const { return turns.empty() ? BlockTurn{} : turns[slot]; }
    };
    struct Hash {
        std::size_t operator()(const BlockPlace& p) const {
            return static_cast<std::size_t>(p.x) * 73856093u ^ static_cast<std::size_t>(p.y) * 19349663u ^
                   static_cast<std::size_t>(p.z) * 83492791u;
        }
    };
    [[nodiscard]] Chunk& chunk(const BlockPlace& chunk) const;
    // 2D: how much daylight reaches each tile of a chunk and the ones right around it, row by row.
    [[nodiscard]] std::vector<float> daylightIn(const BlockPlace& chunk) const;
    // Which sides of a block in this chunk are hidden behind a neighbour, one bit for each.
    [[nodiscard]] int hiddenSides(const Chunk& own, const BlockPlace& at, int x, int y, int z) const;

    [[nodiscard]] bool isRound(const BlockPlace& place) const;
    [[nodiscard]] int axisOf(const BlockPlace& place) const; // of a round one
    void showRound(const BlockPlace& place, BlockId id, const std::function<void(const BlockKinds::Face& face)>& show) const;
    void showPanels(const BlockPlace& place, const Panels& panels, const std::function<void(const BlockKinds::Face& face, BlockId of)>& show) const;

    std::shared_ptr<const BlockKinds> kinds_;
    std::shared_ptr<const Landscape> landscape_;
    bool flat_;
    double daylightReach_;
    PartsShown shownParts_ = PartsShown::all;
    int lowest_, highest_;
    std::map<BlockPlace, Change> changes_;
    std::map<BlockPlace, Panels> panelChanges_;
    mutable std::map<std::tuple<BlockId, int, int>, std::vector<BlockKinds::Face>> panelFaces_; // cut before
    mutable std::map<std::pair<BlockId, BlockKinds::RoundPiece>, std::vector<BlockKinds::Face>> roundFaces_;
    mutable std::map<std::pair<BlockId, int>, std::vector<BlockKinds::Face>> branchFaces_;
    mutable std::unordered_map<BlockPlace, Chunk, Hash> chunks_;
};

[[nodiscard]] inline bool isShown(int rule, std::uint32_t rules) { return rule < 0 || (rules >> rule & 1) != 0; }

// The first block along a line, and the empty place at the side that it hits. Only what one sees of a block is hit, but
// thin ones count as a little thicker. before is the block itself when there is no empty place.
struct BlockHit {
    BlockPlace block, before;
    int panel = -1; // the side of the panel that is hit, or -1 when it is the block itself
    int side = -1;  // which side of it is hit
    Vec3 point;     // where, in the world
};
// The next place on this side.
[[nodiscard]] inline BlockPlace placeBeside(BlockPlace place, int side) {
    (side / 2 == 0 ? place.x : side / 2 == 1 ? place.y : place.z) += side % 2 == 0 ? -1 : 1;
    return place;
}
// Where a panel is in its place.
[[nodiscard]] SolidBox panelBox(int side);
// The average color of what one sees of a block from above, or of all its sides when it has none there. Before any light.
[[nodiscard]] Color colorFromAbove(const BlockKinds& kinds, BlockId id);
// What grows in the water has none in its own block, but there is some above it. The first place from this one up that has
// something else than a plant or the like.
[[nodiscard]] BlockPlace aboveWeeds(const BlockGrid& grid, BlockPlace place);
[[nodiscard]] std::optional<BlockHit> firstBlock(const BlockGrid& grid, Vec3 from, Vec3 direction, double furthest, bool fluidsToo = false);

} // namespace accursed
