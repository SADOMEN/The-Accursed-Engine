// Made by AI
// Styles, such as bricks, that take the look of any substance, and houses made of what there is around them.

#include <iostream>

#include "accursed/building/building.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/project/model.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rocks = "[block stone]\nmodel = block/stone\nitem = stone\nhardness = 2\ntool = pick\n[item stone]\ntitle = Stone\nweight = 5\n"
                          "[block granite]\nmodel = block/plain\ncolors = main #C08070\nitem = granite\nhardness = 3\ntool = pick\n[item granite]\ntitle = Granite\nweight = 6\ncounts as = stone\n"
                          "[substance stone]\ngroup = rock\nblock bricks = brick\n[substance granite]\ngroup = rock\n"
                          "[style bricks]\ntitle = * bricks\ntakes = rock\nmodel = block/lines\nneeds = 2 block\nmakes = 2\nhardness = 2\nitem counts as = brick\n"
                          "[style brick wall]\ntitle = * brick wall\ntakes = rock\nblock = wall_*\nmodel = block/plain\nneeds = 1 bricks\nmakes = 2\nweight = 0.5\ncounts as = wall\n";

void models(TestFolder& game) {
    game.write("models/block/plain.txt", "[part main]\nposition = 0, 0.5, 0\nsize = 1, 1, 1\ncolor = #FFFFFF\n");
    // A stone with one red pixel in its front, and lines that are black for a half and clear for the rest.
    Model stone{"", {{.name = "main", .position = {0, 0.5, 0}, .color = {0.5f, 0.5f, 0.5f}}}};
    Image skin{48, 32, std::vector<std::uint8_t>(48 * 32 * 4), 16};
    const auto set = [](Image& to, int x, int y, std::array<std::uint8_t, 4> color) { std::copy(color.begin(), color.end(), to.pixels.begin() + (y * 48 + x) * 4); };
    set(skin, 5, 5, {255, 0, 0, 255});
    stone.parts[0].skin = std::make_shared<const Image>(skin);
    saveModel(stone, game.folder / "models/block/stone.txt");
    Model lines{"", {{.name = "main", .position = {0, 0.5, 0}, .color = {1, 1, 1}}}};
    Image over{48, 32, std::vector<std::uint8_t>(48 * 32 * 4), 16};
    set(over, 5, 5, {0, 0, 0, 128});
    set(over, 7, 7, {0, 0, 0, 255});
    lines.parts[0].skin = std::make_shared<const Image>(over);
    saveModel(lines, game.folder / "models/block/lines.txt");
}

} // namespace

int main() {
    test("every substance gets every style, with its own look, item and recipe", [] {
        TestFolder game;
        models(game);
        game.write("game.txt", rocks).write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\n[object hero]\ncontrols = player\nposition = 1, 1, 0\n");
        Playing playing(game.folder);
        playing.run(0.1);
        const BlockKinds& kinds = playing.kernel.get<Blocks>().find("a")->kinds();
        for (const char* name : {"brick", "granite_bricks", "wall_stone", "wall_granite"}) CHECK(kinds.find(name));
        CHECK(!kinds.find("stone_bricks") && kinds.styled("stone", "bricks") == kinds.find("brick") && kinds.styled("granite", "block") == kinds.find("granite") && !kinds.styled("granite", "roof"));
        const BlockKind& brick = kinds.kind(*kinds.find("brick"));
        const BlockKind& granite = kinds.kind(*kinds.find("granite_bricks"));
        CHECK(brick.material == "stone" && brick.materialGroup == "rock" && brick.style == "bricks" && kinds.kind(*kinds.find("wall_granite")).countsAs.front() == "wall");
        // The pixels of the stone, with the lines on top.
        const Image& skin = *brick.parts.at(0).skin;
        const auto pixel = [&](int x, int y, std::size_t c) { return static_cast<int>(skin.pixels[static_cast<std::size_t>(y * 48 + x) * 4 + c]); };
        CHECK(std::abs(pixel(5, 5, 0) - 127) <= 1 && pixel(5, 5, 1) == 0 && pixel(5, 5, 3) == 255 && pixel(7, 7, 3) == 255 && pixel(7, 7, 0) == 0 && pixel(1, 1, 3) == 0);
        CHECK(std::abs(brick.parts[0].color.red - 0.5f) < 0.01f && std::abs(granite.parts.at(0).color.red - 0.753f) < 0.01f);
        const auto& gameplay = playing.kernel.get<Gameplay>();
        CHECK(gameplay.items().at("granite_bricks").title == "Granite bricks" && gameplay.items().at("wall_granite").weight == 3 && gameplay.fitting("brick").size() == 2);
        // Granite counts as stone, but it does not become stone bricks.
        playing.say("give 2 granite");
        CHECK(!gameplay.canCraft("brick") && gameplay.canCraft("granite_bricks"));
        CHECK(playing.say("craft granite_bricks") && playing.value("granite") == "0" && gameplay.count("granite_bricks") == 2);
        CHECK(playing.say("craft wall_granite") && gameplay.count("wall_granite") == 2 && gameplay.count("granite_bricks") == 1);
    });

    test("crafting shows a style once, and then what to make it of", [] {
        TestFolder game;
        models(game);
        game.write("game.txt", rocks).write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        playing.say("give 4 granite; crafting");
        playing.run(0.1);
        const Interface& interface_ = playing.kernel.get<Interface>();
        const auto lines = [&] {
            std::vector<std::string> all;
            for (const auto& one : interface_.menu()->choices) all.push_back((one.dim ? "-" : "+") + one.text);
            return all;
        };
        const std::vector<std::string> first{"-Brick wall ...", "+Bricks ..."}, second{"+Granite bricks   x2"};
        CHECK(interface_.menu() && lines() == first);
        CHECK(!interface_.menu()->choices[1].details().empty());
        const auto choose = interface_.menu()->choices[1].chosen;
        choose();
        playing.run(0.1);
        CHECK(interface_.menu()->title == "Bricks" && lines() == second);
    });

    test("a mod adds a substance with one section, and what is there already stays", [] {
        TestFolder game;
        models(game);
        game.write("game.txt", rocks + "[block wall_granite]\nhardness = 9\n").write("add/game.txt", "[block chalk]\nitem = chalk\nmodel = block/plain\n[item chalk]\n[substance chalk]\ngroup = rock\ntitle = White chalk\n").write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        CHECK(playing.kernel.get<Gameplay>().items().at("chalk_bricks").title == "White chalk bricks" && playing.kernel.get<Gameplay>().recipes().contains("wall_chalk"));
        const auto refused = [&](const std::string& text, const std::string& problem) {
            game.write("game.txt", rocks + text);
            CHECK_FAILS(Playing(game.folder), problem);
        };
        refused("[substance mud]\ngroup = rock\n", "no [block mud]");
        refused("[substance x]\nblock = stone\n", "what kind of substance");
        refused("[style tiles]\ntakes = cheese\nmodel = block/plain\n", "no [substance] with 'group = cheese'");
        refused("[style tiles]\nmodel = block/plain\n", "takes = rock");
        refused("[style tiles]\ntakes = rock\n", "needs a 'model'");
        refused("[style tiles]\ntakes = rock\nblock = tiles\nmodel = block/plain\n", "needs a *");
        refused("[style bricks]\ntakes = rock\nmodel = block/plain\n", "already a style");
        refused("[block y]\nmodel = block/plain\nmade of = cheese\n", "no block 'cheese'");
    });

    test("houses are of the rock below them and the wood of the trees around them", [] {
        TestFolder game;
        std::string all;
        for (const char* name : {"stone", "sandstone", "oak", "birch", "log", "birch_log", "leaf", "door"}) all += std::string("[block ") + name + "]\nmodel = block/plain\n";
        all += "[substance stone]\ngroup = rock\n[substance sandstone]\ngroup = rock\n[substance oak]\ngroup = wood\nblock log = log\n[substance birch]\ngroup = wood\nblock log = birch_log\n"
               "[style bricks]\ntakes = rock\nmodel = block/plain\n[style slab]\ntakes = rock, wood\nmodel = block/plain\n"
               "[building house]\nwalls = log, stone_bricks\nfloor = oak\nroof = oak_slab\ncorners = log\nfoundation = stone_bricks\ndoor = door\nlocal = rock, wood\n"
               "[building imported]\nwalls = log\nfloor = oak\n"
               "[village oaks]\nhouses = house\nroad = stone\nmany = 4\nlocal = rock\n";
        models(game);
        game.write("game.txt", all).write("structures/birch.txt", "[blocks]\nl = birch_log\nf = leaf\n[layer]\n1 = l\n[layer]\n1 = l\n[layer]\n1 = l\n[layer]\n1 = f\n");
        const auto look = [&](const std::string& what, const std::string& more) {
            game.write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 40\nversion = 2\n[biome land]\n" + more + "[structures all]\npool = " + what + "\nevery = 200\nchance = 1\n[object hero]\ncontrols = player\nposition = 1, 0, 0\n");
            Playing playing(game.folder);
            playing.run(0.1);
            const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
            std::map<std::string, int> found;
            for (int x = -99; x <= 99; ++x) {
                for (int z = -99; z <= 99; ++z) {
                    for (int y = -1; y < 15; ++y) {
                        if (const BlockId block = grid.at({x, y, z}); block != air) ++found[grid.kinds().kind(block).name];
                    }
                }
            }
            if (what == "house") {
                std::map<std::string, int> planned;
                for (const auto& one : playing.kernel.get<WorldBuilding>().planned("a", "house", {40, 0, 40}, 0)) {
                    if (one.block != air) ++planned[grid.kinds().kind(one.block).name];
                }
                CHECK(planned["stone_bricks"] == 0 && planned["log"] == 0 && planned["sandstone_bricks"] > 10); // builders do the same
            }
            return found;
        };
        const std::string sand = "[rocks all]\npool = sandstone\n", birches = "[plant birches]\nstructure = birch\nevery = 12\nchance = 0.3\n";
        auto here = look("oaks", sand + birches);
        CHECK(here["sandstone_bricks"] > 20 && here["birch"] > 50 && here["birch_slab"] > 50 && here["birch_log"] > 20 && here["door"] == 8);
        CHECK(here["stone_bricks"] == 0 && here["oak"] == 0 && here["log"] == 0 && here["oak_slab"] == 0 && here["sandstone"] > 100); // the road
        // Without trees, whatever can be of rock is.
        auto desert = look("house", sand);
        CHECK(desert["sandstone_bricks"] > 100 && desert["sandstone_slab"] > 20 && desert["log"] == 0 && desert["oak"] == 0 && desert["birch"] == 0);
        CHECK(look("imported", sand + birches)["log"] > 50);
    });

    return failures == 0 ? 0 : 1;
}
