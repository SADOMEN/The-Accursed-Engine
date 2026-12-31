// Made by AI
// Trees that come down, the lines around the block that is pointed at, and an empty hand.

#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules = "[item log]\n[item leaf]\n[item grass]\n[block grass]\nitem = grass\n[block log]\nitem = log\ntree = trunk\n[block leaves]\nitem = leaf\ntree = leaves\n[block planks]\n";
std::string land(const std::string& more = "") { return "environment = 3D\n[landscape]\nhills = 0\ndepth = 8\nsurface = grass\nunder = grass\ndeep = grass\nview = 32\n" + more + "[object hero]\ncontrols = player\nposition = 0, 0, 0\n"; }

struct Forest : Playing {
    explicit Forest(const TestFolder& game) : Playing(game.folder) {
        run(0.3);
        const BlockGrid& grid = *blocks().find("a");
        ground = grid.landscape().surface(10, 10);
        log = *grid.kinds().find("log");
        leaves = *grid.kinds().find("leaves");
    }
    Blocks& blocks() { return kernel.get<Blocks>(); }
    BlockId at(int x, int y, int z) { return blocks().find("a")->at({x, ground + y, z}); }
    void put(int x, int y, int z, BlockId block) { blocks().setBlock("a", {x, ground + y, z}, block); }
    // Four pieces of trunk, and leaves around and above the last.
    void tree(int x, int z) {
        for (int y = 0; y < 4; ++y) put(x, y, z, log);
        for (int dx = -2; dx <= 2; ++dx) {
            for (int dz = -2; dz <= 2; ++dz) {
                for (int y = 3; y < 5; ++y) {
                    if (at(x + dx, y, z + dz) == air) put(x + dx, y, z + dz, leaves);
                }
            }
        }
    }
    int count(BlockId block) {
        int all = 0;
        for (const auto& [place, change] : blocks().find("a")->changes()) all += change.block == block;
        return all;
    }
    int has(const std::string& item) { return kernel.get<Gameplay>().count(item); }
    int ground = 0;
    BlockId log = air, leaves = air;
};

} // namespace

int main() {
    test("a tree comes down when nothing holds it up any more", [] {
        TestFolder game;
        game.write("game.txt", rules).write("scenes/a.txt", land());
        Forest forest(game);
        forest.tree(10, 10);
        forest.put(11, 0, 10, forest.log); // a second piece on the ground
        CHECK(forest.count(forest.log) == 5 && forest.count(forest.leaves) == 49);
        CHECK(forest.project().digUp({10, forest.ground, 10}));
        forest.run(2);
        CHECK(forest.count(forest.log) == 4); // the other one still holds it
        CHECK(forest.project().digUp({11, forest.ground, 10}));
        forest.run(0.1);
        CHECK(forest.count(forest.log) + forest.count(forest.leaves) > 10); // not all at once
        forest.run(3);
        CHECK(forest.count(forest.log) == 0 && forest.count(forest.leaves) == 0);
        CHECK(forest.has("log") == 5 && forest.has("leaf") == 49);
    });
    test("trees that grow have round trunks, and logs that players place do not", [] {
        TestFolder game;
        std::string own = rules;
        own.replace(own.find("tree = trunk"), 12, "tree = trunk\ngrown = round");
        game.write("game.txt", own + "[block sapling]\n[growing sapling]\nbecomes = tree\nseconds = 1\n");
        game.write("structures/tree.txt", "[blocks]\nw = log\nl = leaves\n[layer]\n1 = w\n[layer]\n1 = w\n[layer]\n1 = w\n[layer]\n1 = w\n[layer]\n1 = l\n");
        game.write("scenes/a.txt", land("[plant trees]\npool = tree\nevery = 12\n[structures huts]\npool = tree\nevery = 40\nchance = 1\n"));
        Forest forest(game);
        const BlockGrid& grid = *forest.blocks().find("a");
        const BlockId grown = grid.kinds().asGrown(forest.log);
        CHECK(grown != forest.log && grid.kinds().kind(grown).round && !grid.kinds().kind(forest.log).round && grid.kinds().asGrown(forest.leaves) == forest.leaves);
        // Those of the land are round, and those that are a part of a building are not.
        int round = 0, square = 0;
        for (int x = -30; x < 30; ++x) {
            for (int z = -30; z < 30; ++z) {
                round += grid.at({x, forest.ground, z}) == grown;
                square += grid.at({x, forest.ground, z}) == forest.log;
            }
        }
        CHECK(round > 5 && square >= 1);
        // A sapling gets a round one.
        BlockPlace free{4, forest.ground, 4};
        while (grid.at(free) != air || grid.at({free.x, free.y + 1, free.z}) != air) ++free.x;
        forest.blocks().setBlock("a", free, *grid.kinds().find("sapling"));
        forest.run(4);
        for (int y = 0; y < 4; ++y) CHECK(grid.at({free.x, free.y + y, free.z}) == grown);
        // It comes down as others do, and gives the usual logs, which build square ones.
        CHECK(forest.project().digUp(free));
        forest.run(3);
        CHECK(grid.at({free.x, free.y + 3, free.z}) == air && forest.has("log") == 4);
        CHECK(forest.say("build with log") && forest.value("next block") == "log");
    });
    test("the tree next to it stays, and what stands below the cut", [] {
        TestFolder game;
        game.write("game.txt", rules).write("scenes/a.txt", land());
        Forest forest(game);
        forest.tree(10, 10);
        forest.tree(14, 10); // they share leaves
        const int before = forest.count(forest.leaves);
        CHECK(forest.project().digUp({10, forest.ground + 1, 10}));
        forest.run(3);
        CHECK(forest.at(10, 0, 10) == forest.log && forest.at(10, 2, 10) == air && forest.at(8, 3, 10) == air);
        for (int y = 0; y < 4; ++y) CHECK(forest.at(14, y, 10) == forest.log);
        CHECK(forest.at(14, 4, 10) == forest.leaves && forest.at(13, 3, 10) == forest.leaves && forest.count(forest.leaves) < before);
    });
    test("an outline shows the block that is pointed at, unless the scene does not want it", [] {
        for (const bool wants : {true, false}) {
            TestFolder game;
            game.write("game.txt", rules).write("scenes/a.txt", land(wants ? "" : "outline = no\n"));
            Forest forest(game);
            forest.key("0", true); // so that there is no sample
            forest.key("0", false);
            forest.kernel.get<Input>().setPointer({160, 170});
            forest.run(0.1);
            const std::size_t with = forest.scene().objectCount();
            forest.kernel.get<Input>().setPointer({160, 1}); // the sky
            forest.run(0.1);
            CHECK(with - forest.scene().objectCount() == (wants ? 1u : 0u));
        }
    });
    test("a hand can be empty", [] {
        TestFolder game;
        game.write("game.txt", rules).write("scenes/a.txt", land("build = carried\n"));
        Forest forest(game);
        const auto press = [&](const std::string& key) {
            forest.key(key, true);
            forest.run(0.05);
            forest.key(key, false);
            forest.run(0.05);
        };
        const auto next = [&] { return forest.value("next block"); };
        CHECK(forest.say("give 2 log; give 2 grass"));
        forest.run(0.3);
        CHECK(next() == "grass");
        press("0");
        const std::string nothing = next();
        CHECK(nothing != "grass" && nothing != "log");
        press("0");
        CHECK(next() == "grass");
        CHECK(forest.say("build with log") && next() == "log");
        forest.kernel.messages().publish(ActionChanged{"next block", true}); // round: nothing comes after the last one
        CHECK(next() == nothing);
        forest.kernel.messages().publish(ActionChanged{"next block", true});
        CHECK(next() == "grass");
    });
    return failures == 0 ? 0 : 1;
}
