// Made by AI
#include <algorithm>
#include <cmath>
#include <filesystem>
#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/ai/ai.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/project.hpp"
#include "accursed/animation/animation.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/saves/saves.hpp"
#include "accursed/work/work.hpp"
#include "accursed/world/world_module.hpp"
#include "check.hpp"

using namespace accursed;
namespace fs = std::filesystem;

namespace {

fs::path root;

std::shared_ptr<BlockKinds> threeKinds() {
    auto kinds = std::make_shared<BlockKinds>();
    kinds->add(plainBlock("grass", {0, 1, 0}));
    kinds->add(plainBlock("dirt", {1, 0, 0}));
    BlockKind slab = plainBlock("slab", {0, 0, 1});
    slab.parts[0].position.y = 0.25;
    slab.parts[0].size.y = 0.5;
    kinds->add(slab);
    return kinds;
}

LandscapeSettings shaped(const std::string& shape, int ground = 0) {
    LandscapeSettings settings;
    settings.shape = shape;
    settings.ground = ground;
    return settings;
}

struct Playing {
    Kernel kernel;
    explicit Playing(const std::string& scene) {
        kernel.add(makePlatform({.width = 480, .height = 360, .visible = false}));
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel.add(makePhysics());
        kernel.add(makeRendering());
        kernel.add(makeBlocks());
        kernel.add(makeRigging());
        kernel.add(makeAnimation());
        kernel.add(makeAudio("silent"));
        kernel.add(makeInput());
        kernel.add(makeAi());
        kernel.add(makeAssets());
        kernel.add(makeCommands());
        kernel.add(makeGameParts());
        kernel.add(makeWork());
        kernel.add(makeSaves());
        kernel.add(makeProject(root / "games/block-worlds"));
        kernel.start();
        kernel.get<Project>().goTo(scene);
        run(0.5);
    }
    void run(double seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60)); ++i) kernel.update(1.0 / 60);
    }
    std::string sceneName() { return kernel.get<Project>().currentScene(); }
    const BlockGrid& grid() { return *kernel.get<Blocks>().find(sceneName()); }
    ObjectId player() { // the last moving body in the sample's scenes
        Scene& scene = *kernel.get<World>().findScene(sceneName());
        ObjectId found = 0;
        for (const auto id : scene.nearby({}, 1e6)) {
            try {
                if (kernel.get<Physics>().body(sceneName(), id).kind == BodyKind::moving) found = std::max(found, id);
            } catch (const PhysicsError&) {
            }
        }
        if (found != 0) return found;
        throw std::runtime_error("no player");
    }
    Vec3 at() { return kernel.get<World>().findScene(sceneName())->placement(player()).position; }
    // Clicks on a place in the world, by trying every tenth pixel for the block wanted.
    bool click(MouseButton button, const BlockPlace& wanted, bool before) {
        for (int y = 5; y < 360; y += 10) {
            for (int x = 5; x < 480; x += 10) {
                const Sight sight = kernel.get<Rendering>().sightAt(x + 0.5, y + 0.5);
                BlockPlace place;
                if (grid().flat()) {
                    place = blockAt({sight.from.x, sight.from.y, 0});
                } else {
                    const auto hit = firstBlock(grid(), sight.from, sight.direction, 100);
                    if (!hit) continue;
                    place = before ? hit->before : hit->block;
                }
                if (place != wanted) continue;
                kernel.messages().publish(MouseButtonChanged{button, true, x, y});
                kernel.messages().publish(MouseButtonChanged{button, false, x, y});
                return true;
            }
        }
        return false;
    }
};

} // namespace

int main(int count, char** arguments) {
    if (count != 2 && count != 3) return 2;
    root = arguments[1];
    // With the name of a sample world, only that one is played. It takes long, so they can be done side by side.
    const std::string only = count == 3 ? arguments[2] : "";
    const auto played = [&](const std::string& scene) {
        Playing game(scene);
        CHECK(game.sceneName() == scene);
        const Vec3 start = game.at();
        // Players begin at 0, 0 and are 2 meters tall, so the middle is 1 meter above the ground.
        CHECK(std::abs(start.y - 1 - game.grid().landscape().surface(0, 0)) < 1e-3);
        // Most of the picture is not sky.
        const Image image = game.kernel.get<Rendering>().capture();
        int ground = 0;
        for (std::size_t i = 0; i < image.pixels.size(); i += 4) ground += image.pixels[i + 2] < 180;
        CHECK(ground > image.width * image.height / 4);

        const BlockPlace under = blockAt({start.x, start.y - 1.5, 0});
        const BlockPlace beside{under.x - 2, game.grid().landscape().surface(under.x - 2, 0) - 1, 0};
        CHECK(game.click(MouseButton::left, beside, false));
        CHECK(game.grid().at(beside) == air);
        game.run(0.1);
        game.kernel.messages().publish(KeyChanged{"4", true});
        CHECK(game.click(MouseButton::right, beside, true));
        CHECK(game.grid().at(beside) == 4);
        // Not where the player stands, and not from far away.
        const BlockPlace body = blockAt({start.x, start.y - 0.5, 0});
        (void)game.click(MouseButton::right, body, true);
        CHECK(game.grid().at(body) == air);

        // Walking a long way makes new land and forgets the old.
        const std::size_t objects = game.kernel.get<World>().findScene(scene)->objectCount();
        game.kernel.messages().publish(KeyChanged{"right", true});
        for (int i = 0; i < 40; ++i) {
            game.kernel.messages().publish(KeyChanged{"space", i % 2 == 0});
            game.run(0.5);
        }
        CHECK(game.at().x > start.x + 60);
        CHECK(game.at().y > game.grid().landscape().lowest());
        CHECK(game.kernel.get<World>().findScene(scene)->objectCount() < objects * 2 + 50);
    };
    if (!only.empty()) {
        test(("the sample world '" + only + "' can be walked, dug and built in").c_str(), [&] { played(only); });
        return failures == 0 ? 0 : 1;
    }

    test("landscapes are the same every time, and stay in their limits", [] {
        for (const bool flat : {false, true}) {
            LandscapeSettings settings;
            settings.seed = 5;
            settings.hills = 7;
            settings.width = 30;
            settings.depth = 20;
            settings.flat = flat;
            settings.under = 2;
            settings.deep = 3;
            const auto land = makeLandscape(settings);
            BlockGrid grid(threeKinds(), land, flat);
            int low = 100, high = -100, caves = 0;
            for (int x = -200; x < 200; ++x) {
                const int top = land->surface(x, 0);
                low = std::min(low, top);
                high = std::max(high, top);
                CHECK(std::abs(top - land->surface(x + 1, 0)) <= 2);
                CHECK(grid.at({x, top - 1, 0}) == 1 && grid.at({x, top - 2, 0}) == 2 && grid.at({x, top, 0}) == air);
                CHECK(grid.at({x, land->lowest(), 0}) == 3 && grid.at({x, land->lowest() - 1, 0}) == air);
                for (int y = land->lowest(); y < top; ++y) caves += grid.at({x, y, 0}) == air;
            }
            CHECK(low >= -7 && high <= 7 && high - low >= 5);
            CHECK(caves > 100 && caves < 400 * 20 / 2);
            // Forgetting and making it again gives the same world, and changes stay.
            const BlockId before = grid.at({3, -5, 0});
            grid.set({40, 50, 0}, 2);
            grid.forget({1000, 0, 0}, 1);
            CHECK(grid.chunksKept() == 1 && grid.at({3, -5, 0}) == before && grid.at({40, 50, 0}) == 2 && grid.highest() == 51);
        }
        CHECK(makeLandscape(shaped("level", 4))->surface(123, -45) == 4);
        CHECK(!makeLandscape(shaped("cheese")));
    });

    test("only sides that can be seen are drawn", [] {
        LandscapeSettings settings = shaped("level");
        settings.depth = 16;
        settings.caves = false;
        const auto level = makeLandscape(settings);
        BlockGrid grid(threeKinds(), level, false);
        CHECK(grid.chunkMesh({0, -1, 0}, false)->faces.size() == 2 * 16 * 16); // the top and the bottom
        CHECK(!grid.chunkMesh({0, 0, 0}, false));
        grid.set({5, 0, 5}, 1);
        CHECK(grid.chunkMesh({0, 0, 0}, false)->faces.size() == 5);
        CHECK(grid.chunkMesh({0, -1, 0}, false)->faces.size() == 2 * 16 * 16 - 1);
        grid.set({5, 0, 5}, 3); // a slab hides what is under it, but nothing beside it
        grid.set({6, 0, 5}, 1);
        CHECK(grid.chunkMesh({0, 0, 0}, false)->faces.size() == 1 + 3 + 5 + 0);
        // Across the edge between two chunks.
        grid.set({15, 0, 0}, 1);
        grid.set({16, 0, 0}, 1);
        CHECK(grid.chunkMesh({1, 0, 0}, false)->faces.size() == 4);
        BlockGrid tiles(threeKinds(), level, true);
        CHECK(tiles.chunkMesh({-3, -1, 0}, true)->faces.size() == 16 * 16);
        for (const auto& p : tiles.chunkMesh({-3, -1, 0}, true)->points) CHECK(std::abs(p.x) <= 0.5 && std::abs(p.y) <= 0.5);
    });

    test("one sees through clear blocks, but no sides between two of the same", [] {
        auto kinds = threeKinds();
        BlockKind clear = plainBlock("glass", {1, 1, 1});
        clear.parts[0].clear = 0.75f;
        const BlockId glass = kinds->add(clear);
        CHECK(!kinds->covers(glass, 2) && kinds->fills(glass, 2) && kinds->boxes(glass).size() == 1);
        LandscapeSettings settings = shaped("level");
        settings.caves = false;
        BlockGrid grid(kinds, makeLandscape(settings), false);
        const auto ground = grid.chunkMesh({0, -1, 0}, false)->faces.size();
        grid.set({5, 0, 5}, glass);
        CHECK(grid.chunkMesh({0, -1, 0}, false)->faces.size() == ground); // the grass below it is still there
        CHECK(!grid.chunkShape({0, 0, 0}, false).solid);
        const auto one = grid.chunkShape({0, 0, 0}, false).clear;
        CHECK(one && one->faces.size() == 5 && one->faceClear.size() == 5 && one->faceClear[0] == 0.75f);
        grid.set({6, 0, 5}, glass);
        CHECK(grid.chunkShape({0, 0, 0}, false).clear->faces.size() == 8);
        grid.set({7, 0, 5}, 1); // hides one side of the glass, and shows its own through it
        const auto three = grid.chunkShape({0, 0, 0}, false);
        CHECK(three.clear->faces.size() == 7 && three.solid && three.solid->faces.size() == 5);
    });

    test("water goes on around what grows in it", [] {
        auto kinds = threeKinds();
        BlockKind water = plainBlock("water", {0, 0, 1}), weed = plainBlock("weed", {0, 1, 0});
        water.parts[0].clear = 0.5f;
        water.fluid = "water";
        water.amount = mostFluid;
        water.solid = weed.solid = false;
        weed.parts[0].size = {0.2, 1, 0.2};
        const BlockId wet = kinds->add(water), green = kinds->add(weed);
        LandscapeSettings settings = shaped("level");
        settings.caves = false;
        BlockGrid grid(kinds, makeLandscape(settings), false);
        for (int x = 3; x < 6; ++x) {
            for (int y = 0; y < 3; ++y) {
                for (int z = 3; z < 6; ++z) grid.set({x, y, z}, wet);
            }
        }
        const auto sides = [&] { return grid.chunkShape({0, 0, 0}, false).clear->faces.size(); };
        CHECK(sides() == 9 * 5); // the top and four sides, for the ground hides the bottom
        grid.set({4, 0, 4}, green);
        grid.set({4, 1, 4}, green);
        CHECK(sides() == 9 * 5);
        CHECK(aboveWeeds(grid, {4, 0, 4}) == (BlockPlace{4, 2, 4}) && aboveWeeds(grid, {3, 0, 4}) == (BlockPlace{3, 0, 4}));
        grid.set({4, 2, 4}, green); // up to the air: there is no water in it
        CHECK(sides() == 9 * 5 - 1 + 3 * 4);
    });

    test("parts that overlap do not hide what is next to them, unless they cover all of it", [] {
        BlockKinds kinds;
        const auto low = [](double x, double wide, double deep) { return LookPart{.position = {x, 0.05, 0}, .size = {wide, 0.1, deep}, .color = {1, 1, 1}}; };
        const BlockId moss = kinds.add({.name = "moss", .parts = {low(0, 0.9, 0.7), low(0, 0.6, 0.92)}}), slab = kinds.add({.name = "slab", .parts = {low(-0.25, 0.5, 1), low(0.25, 0.5, 1)}});
        CHECK(!kinds.covers(moss, 2) && kinds.covers(slab, 2) && !kinds.covers(slab, 3));
    });

    test("parts of a block can depend on what is next to it", [] {
        const auto refused = [](const std::string& text) {
            try {
                (void)readJoinRule(text);
            } catch (const std::invalid_argument&) {
                return true;
            }
            return false;
        };
        CHECK(refused("") && refused("up") && refused("left 9") && refused("left right") && refused("left and") && refused("left faces") && refused("below is"));
        auto kinds = threeKinds();
        BlockKind fence = plainBlock("fence", {1, 1, 1});
        fence.joins = {"fence", "solid"};
        for (const char* rule : {"left", "not left", "above 2", "right and not left", "front faces left", "below is grass"}) fence.rules.push_back(readJoinRule(rule));
        fence.parts = {{.position = {0, 0.5, 0}, .size = {0.2, 1, 0.2}}, {.position = {-0.3, 0.5, 0}, .size = {0.4, 0.2, 0.2}}};
        fence.partRules = {-1, 0};
        const BlockId id = kinds->add(fence);
        BlockGrid grid(kinds, makeLandscape(shaped("level", -10)), false);
        grid.set({0, 5, 0}, id);
        CHECK(grid.rulesAt({0, 5, 0}) == 0b10);
        const auto faces = [&] { return grid.chunkMesh({0, 0, 0}, false)->faces.size(); };
        CHECK(faces() == 6);
        grid.set({-1, 5, 0}, 3); // a slab has no whole side there
        CHECK(grid.rulesAt({0, 5, 0}) == 0b10);
        grid.set({-1, 5, 0}, 1);
        CHECK(grid.rulesAt({0, 5, 0}) == 0b1 && faces() == 11); // the end that touches the other block is not drawn
        grid.set({-1, 5, 0}, air);
        grid.set({1, 5, 0}, id);
        grid.set({0, 6, 0}, id);
        CHECK(grid.rulesAt({0, 5, 0}) == 0b1010);
        grid.set({0, 7, 0}, id);
        grid.set({0, 4, 0}, 1);
        CHECK(grid.rulesAt({0, 5, 0}) == 0b101110);
        // Turned around, its left is where its right was.
        const BlockTurn around = blockTurn(Turn{0, 180, 0});
        grid.set({0, 5, 0}, id, around);
        CHECK((grid.rulesAt({0, 5, 0}) & 0b1011) == 0b1);
        // The front of the one in front of it looks to its left.
        grid.set({0, 5, 0}, id);
        for (const double degrees : {0.0, 90.0, 180.0, 270.0}) {
            const BlockTurn way = blockTurn(Turn{0, degrees, 0});
            grid.set({0, 5, -1}, id, way);
            CHECK(((grid.rulesAt({0, 5, 0}) & 0b10000) != 0) == (turned({0, 0.5, -0.5}, way).x < -0.4));
        }
    });

    test("a line finds the first block, from any direction", [] {
        BlockGrid grid(threeKinds(), makeLandscape(shaped("level")), false);
        const auto down = firstBlock(grid, {0.3, 9.5, -0.7}, {0, -1, 0}, 50);
        CHECK(down && (down->block == BlockPlace{0, -1, -1}) && (down->before == BlockPlace{0, 0, -1}));
        CHECK(!firstBlock(grid, {0, 5, 0}, {0, 1, 0}, 50) && !firstBlock(grid, {0, 5, 0}, {0, -1, 0}, 4));
        grid.set({-4, 2, 0}, 1);
        const auto side = firstBlock(grid, {0, 2.5, 0}, {-1, 0, 0}, 50);
        CHECK(side && (side->block == BlockPlace{-4, 2, 0}) && (side->before == BlockPlace{-3, 2, 0}));
    });

    test("trunks are round along the others that they touch", [] {
        auto kinds = threeKinds();
        BlockKind trunk = plainBlock("trunk", {1, 1, 0});
        trunk.round = true;
        const BlockId id = kinds->add(trunk);
        CHECK(!kinds->fills(id, 0) && !kinds->isWhole(id) && kinds->boxes(id).size() == 1);
        BlockGrid grid(kinds, makeLandscape(shaped("level", -10)), false);
        const auto mesh = [&] { return grid.chunkMesh({0, 0, 0}, false); };
        // How far the points of the drawing are from a line that goes up.
        const auto furthest = [&](double x, double z) {
            double far = 0;
            const auto all = mesh();
            for (const auto& p : all->points) far = std::max(far, std::hypot(p.x * chunkSize + 7.5 - x, p.z * chunkSize + 7.5 - z));
            return far;
        };
        // Faces look outwards, and what is drawn is closed: seen from its middle, everything looks away.
        const auto outwards = [&](const Vec3& middle) {
            const auto all = mesh();
            return std::all_of(all->faces.begin(), all->faces.end(), [&](const Mesh::Face& face) {
                const Vec3 a = all->points[face[0]], b = all->points[face[1]], c = all->points[face[2]];
                const Vec3 out = geometry::cross(geometry::minus(b, a), geometry::minus(c, a));
                const Vec3 at{a.x * chunkSize + 7.5 - middle.x, a.y * chunkSize + 8 - middle.y, a.z * chunkSize + 7.5 - middle.z};
                return geometry::dot(out, at) > 0;
            });
        };
        grid.set({5, 5, 5}, id);
        CHECK(mesh()->faces.size() == 16 + 2 && std::abs(furthest(5, 5) - 0.5) < 1e-6 && outwards({5, 5.5, 5}));
        grid.set({5, 6, 5}, id);
        CHECK(mesh()->faces.size() == 32 + 2 && std::abs(furthest(5, 5) - 0.5) < 1e-6);
        // Two by two are one thick trunk.
        for (const auto& [x, z] : {std::pair{6, 5}, {5, 6}, {6, 6}}) {
            for (const int y : {5, 6}) grid.set({x, y, z}, id);
        }
        CHECK(std::abs(furthest(5.5, 5.5) - 1) < 1e-6 && mesh()->faces.size() == 8 * 6 + 8 && outwards({5.5, 6, 5.5}));
        // A branch goes on into the middle of the trunk, which stays round there.
        for (const auto& [x, z] : {std::pair{6, 5}, {5, 6}, {6, 6}}) {
            for (const int y : {5, 6}) grid.set({x, y, z}, air);
        }
        grid.set({6, 6, 5}, id);
        CHECK(mesh()->faces.size() == 32 + 2 + 16 + 1 && std::abs(furthest(5, 5) - std::hypot(1.5, 0.5)) < 1e-6);
        grid.set({6, 6, 5}, air);
        // One that only touches at an edge gets a branch to it.
        grid.set({6, 7, 5}, id);
        CHECK(mesh()->faces.size() == 32 + 2 + 8 + 8);
        // What is next to it is not hidden.
        BlockGrid ground(kinds, makeLandscape(shaped("level", -10)), false);
        ground.set({5, 5, 5}, 1);
        const std::size_t before = ground.chunkMesh({0, 0, 0}, false)->faces.size();
        ground.set({5, 6, 5}, id);
        CHECK(ground.chunkMesh({0, 0, 0}, false)->faces.size() == before + 16 + 1); // its lower end is not seen
    });

    test("thin walls stand at the sides of a place, and leave room in the middle", [] {
        BlockGrid grid(threeKinds(), makeLandscape(shaped("level", -10)), false);
        const BlockPlace at{0, 5, 0};
        CHECK(grid.canPanel(at, 0, 1) && !grid.canPanel(at, 0, 3) && !grid.canPanel(at, 6, 1)); // a slab is not whole
        const auto faces = [&] {
            const auto mesh = grid.chunkMesh({0, 0, 0}, false);
            return mesh ? mesh->faces.size() : 0;
        };
        grid.setPanel(at, 4, 1);
        CHECK(grid.panelAt(at, 4) == 1 && grid.at(at) == air && !grid.isFree(at) && faces() == 6);
        CHECK(grid.isWalled(at, 4) && grid.isWalled({0, 5, -1}, 5) && !grid.isWalled(at, 5));
        CHECK(grid.isInPanel({0, 5.5, -0.4}) && !grid.isInPanel({0, 5.5, 0}));
        const auto mesh = grid.chunkMesh({0, 0, 0}, false);
        for (const auto& point : mesh->points) {
            const double z = point.z * chunkSize + chunkSize / 2.0 - 0.5; // chunks begin half a block before 0
            CHECK(z < -0.249 && z > -0.501);
        }
        // A line hits it from both sides, and also what is in the middle when it comes from there.
        const auto front = firstBlock(grid, {0, 5.5, -3}, {0, 0, 1}, 6), back = firstBlock(grid, {0, 5.5, 3}, {0, 0, -1}, 6);
        CHECK(front && front->panel == 4 && front->side == 4 && front->block == at && front->before == BlockPlace(0, 5, -1) && std::abs(front->point.z + 0.5) < 1e-9);
        CHECK(back && back->panel == 4 && back->side == 5 && back->before == at && std::abs(back->point.z + 0.25) < 1e-9);
        CHECK(!firstBlock(grid, {-3, 5.5, 0}, {1, 0, 0}, 6));
        // The other side, with room between, and then the next piece of the same wall.
        grid.setPanel(at, 5, 2);
        CHECK(faces() == 12 && !grid.isWalled(at, 0));
        grid.setPanel({1, 5, 0}, 4, 1);
        CHECK(faces() == 12 + 4);
        // Corners are not in the same place twice.
        grid.setPanel({1, 5, 0}, 4, air);
        grid.setPanel(at, 0, 1);
        CHECK(grid.kinds().panelFaces(1, 4, 0b110001).size() == 6);
        double least = 1;
        for (const auto& face : grid.kinds().panelFaces(1, 4, 0b110001)) {
            for (const auto& point : face.points) least = std::min(least, point.x);
        }
        CHECK(std::abs(least + 0.25) < 1e-9);
        // Small things fit in the middle, a whole block does not leave room.
        grid.set(at, 3);
        CHECK(grid.panelAt(at, 4) == 1);
        grid.set(at, 1);
        CHECK(grid.panelsAt(at) == Panels{} && grid.panelChanges().at(at) == Panels{} && !grid.canPanel(at, 4, 1));
        // Never in a flat world.
        BlockGrid flat(threeKinds(), makeLandscape(shaped("level", -10)), true);
        CHECK(!flat.canPanel(at, 4, 1));
    });
    test("a line hits what one sees of a block, as it is turned", [] {
        BlockKinds kinds = *threeKinds();
        BlockKind shelf{.name = "shelf"}; // at the back, which is +z
        shelf.parts.push_back({.position = {0, 0.5, 0.4}, .size = {1, 1, 0.2}});
        const BlockId id = kinds.add(shelf);
        BlockGrid grid(std::make_shared<BlockKinds>(kinds), makeLandscape(shaped("level")), false);
        grid.set({0, 5, 0}, id);
        CHECK(std::abs(grid.shapeAt({0, 5, 0}).middle.z - 0.4) < 1e-9 && std::abs(grid.shapeAt({0, 5, 0}).size.z - 0.2) < 1e-9);
        // Past its front, and onto its side from the front.
        CHECK(!firstBlock(grid, {-3, 5.5, 0}, {1, 0, 0}, 6));
        const auto front = firstBlock(grid, {0, 5.5, -3}, {0, 0, 1}, 6);
        CHECK(front && front->block == BlockPlace(0, 5, 0) && front->before == BlockPlace(0, 5, -1));
        // A quarter turn puts it at one of the other sides.
        grid.set({0, 5, 0}, id, blockTurn(Turn{0, 90, 0}));
        const SolidBox turned_ = grid.shapeAt({0, 5, 0});
        CHECK(std::abs(std::abs(turned_.middle.x) - 0.4) < 1e-6 && std::abs(turned_.middle.z) < 1e-6 && std::abs(turned_.size.x - 0.2) < 1e-6 && std::abs(turned_.size.z - 1) < 1e-6);
        CHECK(firstBlock(grid, {-3, 5.5, 0}, {1, 0, 0}, 6) && !firstBlock(grid, {0, 5.5, -3}, {0, 0, 1}, 6));
        // Nothing can be built where something else is already.
        grid.set({0, 5, -1}, id, blockTurn(Turn{0, 0, 0}));
        grid.set({0, 5, 0}, 1);
        const auto between = firstBlock(grid, {0, 5.05, -0.7}, {0, 0, 1}, 6);
        CHECK(between && between->block == BlockPlace(0, 5, -1));
    });

    test("bodies stand on blocks, slabs and each other's ground", [] {
        Kernel kernel;
        kernel.add(makePlatform({.width = 320, .height = 240, .visible = false}));
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel.add(makePhysics());
        kernel.add(makeRendering());
        kernel.add(makeBlocks());
        kernel.start();
        auto& physics = kernel.get<Physics>();
        for (const std::string environment : {"2D", "3D"}) {
            Scene& scene = kernel.get<World>().createScene(environment, {.environment = environment});
            auto& blocks = kernel.get<Blocks>();
            blocks.addWorld(environment, threeKinds(), shaped("level", 3), 32);
            blocks.setBlock(environment, {4, 3, 0}, 3);
            blocks.setBlock(environment, {8, 3, 0}, 1);
            blocks.setBlock(environment, {8, 4, 0}, 1);
            const ObjectId a = scene.add({{0, 20, 0}, {}}), b = scene.add({{4, 9, 0}, {}});
            for (const ObjectId id : {a, b}) physics.setBody(environment, id, {.kind = BodyKind::moving, .size = {0.8, 2, 0.8}});
            for (int i = 0; i < 180; ++i) kernel.update(1.0 / 60);
            CHECK(std::abs(scene.placement(a).position.y - 4) < 1e-3 && physics.onGround(environment, a));
            CHECK(std::abs(scene.placement(b).position.y - 4.5) < 1e-3);
            // A wall stops it, and walking over many blocks never gets stuck.
            physics.removeBody(environment, b);
            blocks.setBlock(environment, {4, 3, 0}, air);
            for (int i = 0; i < 180; ++i) {
                physics.setVelocity(environment, a, {6, physics.body(environment, a).velocity.y, 0});
                kernel.update(1.0 / 60);
            }
            CHECK(std::abs(scene.placement(a).position.x - 7.1) < 1e-3);
            blocks.setBlock(environment, {7, 2, 0}, air);
            blocks.setBlock(environment, {7, 1, 0}, air);
            scene.place(a, {{7, 4, 0}, {}});
            for (int i = 0; i < 60; ++i) kernel.update(1.0 / 60);
            CHECK(std::abs(scene.placement(a).position.y - 2) < 1e-3);
        }
        kernel.get<World>().createScene("side", {.environment = "2.5D"});
        CHECK_FAILS(kernel.get<Blocks>().addWorld("side", threeKinds(), {}, 32), "not yet in 2.5D");
        CHECK_FAILS(kernel.get<Blocks>().addWorld("3D", threeKinds(), shaped("cheese"), 32), "no landscape shape named 'cheese'");
        CHECK_FAILS(kernel.get<Blocks>().setBlock("3D", {}, 9), "no block number 9");
    });

    return failures == 0 ? 0 : 1;
}
