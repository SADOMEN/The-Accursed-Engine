// Made by AI
// Fluids that flow and mix, a molten core, and what falls out of the sky.

#include <map>

#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/fluids/fluids.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/map/map.hpp"
#include "accursed/sky/sky.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string fluids = "[fluid water]\nwait = 0.05\nfrozen = ice\n[fluid lava]\nwait = 0.1\n[fluid acid]\nwait = 0.05\n[fluid sludge]\nwait = 0.05\n"
                           "[mix obsidian]\nof = water, lava\n[mix sludge]\nof = water, acid\n[block ice]\n[block obsidian]\n[block stone]\n";
const std::string ground = "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 20\n[object hero]\ncontrols = player\nposition = 30, 0, 30\n";

const BlockGrid& grid(Playing& playing) { return *playing.kernel.get<Blocks>().find("a"); }
std::string blockAtPlace(Playing& playing, const BlockPlace& at) {
    const BlockId id = grid(playing).at(at);
    return id == air ? "air" : grid(playing).kinds().kind(id).name;
}
void set(Playing& playing, const BlockPlace& at, const std::string& block) {
    playing.kernel.get<Blocks>().setBlock("a", at, block == "air" ? air : *grid(playing).kinds().find(block));
}
// How much there is of every fluid among the changed blocks.
std::map<std::string, int> amounts(Playing& playing) {
    std::map<std::string, int> all;
    for (const auto& [place, change] : grid(playing).changes()) {
        if (change.block == air) continue;
        const BlockKind& kind = grid(playing).kinds().kind(change.block);
        if (!kind.fluid.empty()) all[kind.fluid] += kind.amount;
    }
    return all;
}
// A basin in the ground, open at the top.
void basin(Playing& playing, int wide, int deep) {
    for (int x = 0; x < wide; ++x) {
        for (int z = 0; z < wide; ++z) {
            for (int y = 1; y <= deep; ++y) set(playing, {x, -y, z}, "air");
        }
    }
}

} // namespace

int main() {
    test("fluids fall, lie level and are never made or lost", [] {
        TestFolder game;
        game.write("game.txt", fluids).write("scenes/a.txt", ground);
        Playing playing(game.folder);
        auto& flowing = playing.kernel.get<Fluids>();
        basin(playing, 4, 3);
        for (int i = 0; i < 6; ++i) CHECK(flowing.pour("water", {0, i, 0}, mostFluid) == mostFluid);
        playing.run(20);
        CHECK(amounts(playing)["water"] == 48 && flowing.waiting() == 0);
        int lowest = mostFluid, highest = 0;
        for (int x = 0; x < 4; ++x) {
            for (int z = 0; z < 4; ++z) {
                const BlockId id = grid(playing).at({x, -3, z});
                const int amount = id == air ? 0 : grid(playing).kinds().kind(id).amount;
                lowest = std::min(lowest, amount);
                highest = std::max(highest, amount);
            }
        }
        CHECK(lowest >= 1 && highest - lowest <= 1);
        // Out through a hole in the floor.
        set(playing, {0, -4, 0}, "air");
        playing.run(20);
        CHECK(amounts(playing)["water"] == 48 && blockAtPlace(playing, {0, -4, 0}) == "water 8");
        CHECK(flowing.pour("water", {10, -2, 10}, 3) == 0); // inside stone
        CHECK_FAILS(flowing.pour("milk", {0, 0, 0}, 1), "no [fluid milk]");
        CHECK(playing.say("pour lava at 20, 5, 20") && !playing.say("pour milk") && !playing.say("pour lava at home"));
    });

    test("a flood waits for its turn instead of being done at once", [] {
        TestFolder game;
        game.write("game.txt", fluids).write("scenes/a.txt", ground);
        Playing playing(game.folder);
        auto& flowing = playing.kernel.get<Fluids>();
        for (int x = 0; x < 30; ++x) {
            for (int z = 0; z < 30; ++z) CHECK(flowing.pour("water", {x - 50, 10, z - 50}, mostFluid) == mostFluid);
        }
        CHECK(flowing.waiting() == 900);
        playing.run(0.1);
        CHECK(flowing.waiting() > 300 && amounts(playing)["water"] == 7200);
        playing.run(5);
        CHECK(amounts(playing)["water"] == 7200);
    });

    test("fluids mix into a block or into another fluid", [] {
        TestFolder game;
        game.write("game.txt", fluids).write("scenes/a.txt", ground);
        Playing playing(game.folder);
        auto& flowing = playing.kernel.get<Fluids>();
        basin(playing, 1, 2);
        flowing.pour("lava", {0, -2, 0}, mostFluid);
        flowing.pour("water", {0, -1, 0}, mostFluid);
        playing.run(2);
        CHECK(blockAtPlace(playing, {0, -2, 0}) == "obsidian" && blockAtPlace(playing, {0, -1, 0}) == "air");
        set(playing, {5, -1, 5}, "air");
        set(playing, {5, -2, 5}, "air");
        flowing.pour("acid", {5, -2, 5}, 4);
        flowing.pour("water", {5, -1, 5}, 3);
        playing.run(2);
        CHECK(blockAtPlace(playing, {5, -2, 5}) == "sludge 7" && blockAtPlace(playing, {5, -1, 5}) == "air");
        game.write("game.txt", fluids + "[mix steam]\nof = lava, acid\n");
        CHECK_FAILS(checkGame(game.folder), "no fluid or block named 'steam'");
        game.write("game.txt", fluids + "[mix sludge]\nof = lava, milk\n");
        CHECK_FAILS(checkGame(game.folder), "no [fluid milk]");
    });

    test("a fluid that swallows another one is used up, so that a bucket does not eat a sea", [] {
        TestFolder game;
        game.write("game.txt", "[fluid water]\nwait = 0.05\n[fluid acid]\nwait = 0.05\n[mix acid]\nof = water, acid\n[block stone]\n").write("scenes/a.txt", ground);
        Playing playing(game.folder);
        playing.run(0.2);
        basin(playing, 5, 1);
        auto& flowing = playing.kernel.get<Fluids>();
        for (int x = 0; x < 5; ++x) {
            for (int z = 0; z < 5; ++z) (void)flowing.pour("water", {x, -1, z}, 8);
        }
        (void)flowing.pour("acid", {2, 0, 2}, 8);
        playing.run(20);
        const auto all = amounts(playing);
        CHECK(all.contains("water") && all.at("water") == 200 - 16 && !all.contains("acid"));
    });

    test("a bucket is filled and emptied where the player points", [] {
        TestFolder game;
        game.write("game.txt", "[item bucket]\n[item full]\n[fluid water]\nwait = 0.05\nfilled = full\nempty = bucket\n[fluid oil]\n[block stone]\n").write("scenes/a.txt", ground);
        Playing playing(game.folder);
        playing.run(1);
        const BlockPlace feet = blockAt(playing.at("hero"));
        const BlockPlace pool{feet.x + 2, feet.y - 1, feet.z + 2};
        CHECK(playing.kernel.get<Blocks>().find("a")->at(pool) != air);
        set(playing, pool, "air");
        (void)playing.kernel.get<Fluids>().pour("water", pool, 8);
        const auto aim = [&] {
            const auto pixel = playing.kernel.get<Rendering>().pixelOf({static_cast<double>(pool.x), pool.y + 0.95, static_cast<double>(pool.z)});
            CHECK(pixel.has_value());
            playing.kernel.get<Input>().setPointer({pixel->first, pixel->second});
            playing.run(0.1);
        };
        aim();
        CHECK(playing.say("scoop") && playing.value("full") == "0"); // without a bucket
        playing.say("give 1 bucket");
        CHECK(playing.say("scoop") && playing.value("full") == "1" && playing.value("bucket") == "0" && blockAtPlace(playing, pool) == "air");
        aim();
        CHECK(!playing.say("pour out oil") && playing.say("pour out water") && playing.value("full") == "0" && playing.value("bucket") == "1");
        CHECK(amounts(playing).at("water") == 8);
    });

    test("what is frozen melts where it is warm, and fluid freezes where it is cold", [] {
        for (const bool warm : {true, false}) {
            TestFolder game;
            game.write("game.txt", fluids + "[biome only]\nclimate = " + (warm ? "hot" : "cold") + "\n[biome b]\nclimate = " + (warm ? "warm" : "cool") + "\n[biome c]\nclimate = " + (warm ? "cool" : "warm") + "\n[biome d]\nclimate = " + (warm ? "cold" : "hot") + "\n")
                .write("scenes/a.txt", ground);
            Playing playing(game.folder);
            // Any place that is surely warm or cold.
            const auto& nature = playing.kernel.get<WorldBuilding>();
            BlockPlace at{0, -1, 0};
            for (int x = -3000; x < 3000; x += 16) {
                const double degrees = nature.temperature("a", {x, -1, 0});
                if (warm ? degrees > 10 : degrees < -5) {
                    at.x = x;
                    break;
                }
            }
            CHECK(at.x != 0);
            set(playing, at, warm ? "ice" : "water 8");
            playing.run(1);
            CHECK(blockAtPlace(playing, at) == (warm ? "ice" : "ice"));
            playing.run(20);
            CHECK(blockAtPlace(playing, at) == (warm ? "water 8" : "ice"));
        }
    });

    test("the core is molten, and never runs out where it is endless", [] {
        TestFolder game;
        game.write("game.txt", "[fluid lava]\nwait = 0.05\nendless = yes\n[block stone]\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 20\ncore = lava\ncore depth = 3\n[object hero]\ncontrols = player\nposition = 30, 0, 30\n");
        Playing playing(game.folder);
        const int low = grid(playing).landscape().lowest();
        CHECK(blockAtPlace(playing, {0, low, 0}) == "stone" && blockAtPlace(playing, {0, low + 1, 0}) == "lava 8" && blockAtPlace(playing, {0, low + 3, 0}) == "lava 8" && blockAtPlace(playing, {0, low + 4, 0}) == "stone");
        // Next to it, because it does not flow upwards.
        set(playing, {0, low + 3, 0}, "air");
        playing.run(5);
        CHECK(blockAtPlace(playing, {0, low + 3, 0}).starts_with("lava") && blockAtPlace(playing, {1, low + 3, 0}) == "lava 8");
        CHECK(playing.kernel.get<Fluids>().waiting() == 0);
    });

    test("meteorites leave a crater, a core and a frozen puddle", [] {
        TestFolder game;
        const std::string sky = "[block iron]\n[block ice]\n[meteor comet]\ncore = iron\npuddle = ice\nsize = 1\ncrater = 4\nspeed = 100\nwhen landed = say boom\n";
        game.write("game.txt", "[block stone]\n[block wood]\n" + sky).write("scenes/a.txt", ground);
        Playing playing(game.folder);
        auto& above = playing.kernel.get<Sky>();
        CHECK(above.drop("comet", {0, 0, 0}) && above.falling() == 1 && grid(playing).changes().empty());
        playing.run(3);
        CHECK(above.falling() == 0 && blockAtPlace(playing, {0, -2, 0}) == "iron" && blockAtPlace(playing, {0, -3, 0}) == "iron");
        int puddle = 0;
        for (const auto& [place, change] : grid(playing).changes()) {
            CHECK(std::hypot(place.x, place.z) <= 4.5);
            if (change.block == *grid(playing).kinds().find("ice")) {
                ++puddle;
                // Nothing is open next to it, so that it stays there when it melts.
                for (const auto& [dx, dz] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) CHECK(blockAtPlace(playing, {place.x + dx, place.y, place.z + dz}) != "air");
            }
        }
        CHECK(puddle >= 4);
        CHECK(playing.say("meteor comet") && above.falling() == 1);
        CHECK_FAILS(above.drop("moon"), "no [meteor moon]");
        game.write("game.txt", "[block stone]\n[meteor a]\ncore = gold\n");
        CHECK_FAILS(checkGame(game.folder), "no block named 'gold'");
    });

    test("where one came down is on the map until its core is dug up, also after a save", [] {
        TestFolder game;
        game.write("game.txt", "[block stone]\n[block iron]\n[block ice]\n[meteor rock]\ntitle = Star iron\ncore = iron\nsize = 1\ncrater = 4\nspeed = 200\ncolor = #FF00FF\n[meteor quiet]\ncore = iron\ncrater = 4\nspeed = 200\non map = no\n[map]\nsizes = 256\nsmall = 64\n").write("scenes/a.txt", ground);
        const auto marks = [](Playing& playing, int within) { // how much of the map around the player has the color
            playing.kernel.get<WorldMap>().open();
            playing.run(0.6);
            const auto image = playing.kernel.get<Interface>().menu()->image();
            int count = 0;
            for (int y = 256 - within; y < 256 + within; ++y) {
                for (int x = 256 - within; x < 256 + within; ++x) {
                    const std::uint8_t* pixel = &image->pixels[static_cast<std::size_t>(y * image->width + x) * 4];
                    count += pixel[0] == 255 && pixel[1] == 0 && pixel[2] == 255;
                }
            }
            return count;
        };
        SaveData saved;
        {
            Playing playing(game.folder);
            playing.run(0.2);
            CHECK(marks(playing, 250) == 0);
            CHECK(playing.kernel.get<Sky>().drop("rock", {60, 0, 20}) && playing.kernel.get<Sky>().drop("quiet", {-60, 0, 20}));
            playing.run(2);
            CHECK(marks(playing, 250) > 20 && marks(playing, 250) < 200);
            const auto& choices = playing.kernel.get<Interface>().menu()->choices;
            CHECK(std::count_if(choices.begin(), choices.end(), [](const MenuChoice& one) { return one.text == "Star iron"; }) == 1);
            saved = playing.project().save();
        }
        Playing playing(game.folder);
        playing.project().restore(saved);
        playing.run(0.2);
        CHECK(marks(playing, 250) > 20);
        // All but one block of it, and then that one.
        std::vector<BlockPlace> core;
        for (const auto& [place, change] : grid(playing).changes()) {
            if (place.x > 0 && change.block == *grid(playing).kinds().find("iron")) core.push_back(place);
        }
        CHECK(core.size() > 3);
        for (std::size_t i = 0; i + 1 < core.size(); ++i) set(playing, core[i], "air");
        CHECK(marks(playing, 250) > 20);
        set(playing, core.back(), "air");
        CHECK(marks(playing, 250) == 0);
        CHECK(!playing.project().save().contains("meteors") || playing.project().save().at("meteors").size() == 1); // the quiet one is still known
    });

    test("a puddle stays where it is when it melts, also on a slope", [] {
        TestFolder game;
        game.write("game.txt", "[block stone]\n[block ice]\n[fluid water]\nwait = 0.05\nfrozen = ice\nfreezes at = -100\n[meteor comet]\npuddle = ice\ncrater = 5\nspeed = 200\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 40\nhill width = 60\ncaves = no\ndepth = 30\n[object hero]\ncontrols = player\n");
        Playing playing(game.folder);
        const Landscape& land = grid(playing).landscape();
        for (int i = 0; i < 6; ++i) {
            const int x = 40 * i, z = 25 * i;
            CHECK(playing.kernel.get<Sky>().drop("comet", {x, land.surface(x, z), z}));
        }
        playing.run(1);
        int blocks = 0;
        for (const auto& [place, change] : grid(playing).changes()) blocks += change.block == *grid(playing).kinds().find("ice");
        CHECK(blocks > 6 * 20);
        playing.run(20);
        CHECK(amounts(playing)["water"] == blocks * mostFluid);
        for (const auto& [place, change] : grid(playing).changes()) {
            if (change.block != air) CHECK(grid(playing).kinds().kind(change.block).amount == mostFluid); // none of it ran anywhere
        }
    });

    test("they never touch what was built, not even what is built while they fall", [] {
        TestFolder game;
        const std::string all = "[block stone]\n[block wood]\n[block iron]\n[meteor rock]\ncore = iron\ncrater = 4\nspeed = 100\n[meteors]\npool = rock\nevery = 1\nnearest = 0\nfurthest = 60\n";
        game.write("game.txt", all).write("structures/hut.txt", "[blocks]\nw = wood\n[layer]\n1 = www\n2 = www\n3 = www\n")
            .write("scenes/a.txt", ground + "[structures huts]\npool = hut\nevery = 40\nchance = 1\n");
        Playing playing(game.folder);
        auto& above = playing.kernel.get<Sky>();
        const auto& nature = playing.kernel.get<WorldBuilding>();
        CHECK(!above.drop("rock", {40, 0, 0}) && !above.drop("rock", {46, 0, 3}) && above.drop("rock", {60, 0, 20}));
        set(playing, {61, 0, 20}, "wood");
        playing.run(3);
        CHECK(blockAtPlace(playing, {61, 0, 20}) == "wood" && blockAtPlace(playing, {60, -1, 20}) == "stone");
        const auto before = grid(playing).changes().size();
        playing.run(40);
        CHECK(grid(playing).changes().size() > before); // some came down by themselves
        for (int x = -80; x <= 120; x += 40) {
            for (int z = -80; z <= 120; z += 40) {
                for (int dx = -1; dx <= 1; ++dx) {
                    for (int dz = -1; dz <= 1; ++dz) CHECK(blockAtPlace(playing, {x + dx, 0, z + dz}) == "wood");
                }
            }
        }
        CHECK(nature.isBuilt("a", {61, 0, 22}, 2) && nature.isBuilt("a", {40, 0, 3}, 2) && !nature.isBuilt("a", {20, 0, 1020}, 5));
    });

    test("a block can be an item that is dug up and built again", [] {
        TestFolder game;
        game.write("game.txt", "[item rock]\nweight = 5\n[block stone]\nitem = rock\n[fluid aaa]\n").write("scenes/a.txt", ground);
        Playing playing(game.folder);
        CHECK(playing.value("next block") == "stone"); // never a fluid
        playing.run(0.5);
        const auto click = [&](const char* button) {
            playing.kernel.get<Input>().setPointer({200, 160});
            playing.press(button);
        };
        click("mouse right"); // nothing to build with yet
        CHECK(grid(playing).changes().empty());
        click("mouse left");
        CHECK(playing.value("rock") == "1" && grid(playing).changes().size() == 1);
        const BlockPlace dug = grid(playing).changes().begin()->first;
        CHECK(blockAtPlace(playing, dug) == "air");
        click("mouse right");
        CHECK(playing.value("rock") == "0" && blockAtPlace(playing, dug) == "stone");
        game.write("game.txt", "[item rock]\n[block stone]\nitem = pebble\n");
        CHECK_FAILS(checkGame(game.folder), "[block stone]");
    });

    return failures == 0 ? 0 : 1;
}
