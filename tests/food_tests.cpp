// Made by AI
#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/food/food.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/growing/growing.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules = "[value hunger]\nstart = 50\nleast = 0\nmost = 100\n[value health]\nstart = 50\n[value might]\n[value guard]\n[value taste]\n[value baking]\n"
                          "[eating]\nfills = hunger\nheals = health\nquality = taste\nharder = 0\nluck = 0\nmost bonuses = 2\n"
                          "[quality bad]\ntitle = Bad\nfrom = -100\ntimes = 0.5\n[quality plain]\nfrom = 0\n[quality fine]\ntitle = Fine\nfrom = 50\ntimes = 2\n"
                          "[meal bonus strong]\ntitle = Strength\nvalue = might\neach = 2\nseconds = 1\n[meal bonus safe]\nvalue = guard\n"
                          "[group vegetable]\n[item carrot]\ncounts as = vegetable\n[item leek]\ncounts as = vegetable\n[item flour]\n[item bread]\n[item soup]\n[item stone]\n"
                          "[food carrot]\nfills = 5\n[food leek]\nfills = 4\n[food flour]\n[food bread]\nfills = 20\nskilled = baking\n[food soup]\nfills = 30\nheals = 10\ngives = strong, safe\n"
                          "[recipe bread]\nneeds = 1 flour\n[recipe soup]\nneeds = 2 vegetable, 1 bread\n[recipe flour]\nneeds = 1 stone\n";
const std::string blocks = "[block grass]\nitem = turf\ntitle = Meadow\n[block dirt]\n[block sprout]\nitem = seed\nsolid = no\n[block ripe]\nsolid = no\n[block log]\nitem = log\n[block sapling]\nitem = sapling\n[block leaves]\n[block birch leaves]\n[item turf]\n[item seed]\n[item log]\n[item sapling]\n[value green]\n";
const std::string land = "environment = 3D\n[landscape]\nhills = 0\ndepth = 8\nsurface = grass\nunder = dirt\ndeep = dirt\nview = 32\n";
const std::string hero = "[object hero]\ncontrols = player\nposition = 0, 0, 0\n";
const std::string tree = "[blocks]\nl = log\ng = leaves\n[layer]\n1 = l\n[layer]\n1 = g\n";

std::string nameAt(Playing& playing, const BlockPlace& at) {
    const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
    return grid.at(at) == air ? "air" : grid.kinds().kind(grid.at(at)).name;
}

} // namespace

int main() {
    test("food fills, and its bonuses follow how complex and how good it is", [] {
        TestFolder game;
        game.write("game.txt", rules).write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        const auto& food = playing.kernel.get<Food>();
        // Raw things are 1, bread is one step more, and soup has two kinds of food on top of bread.
        CHECK(food.foods().at("carrot").complexity == 1 && food.foods().at("flour").complexity == 1 && food.foods().at("bread").complexity == 2 && food.foods().at("soup").complexity == 4);
        CHECK(playing.say("give 3 soup; use item soup") && playing.value("hunger") == "80" && playing.value("health") == "60" && playing.value("soup") == "2");
        CHECK(playing.value("might") == "8" && playing.value("guard") == "4" && food.meals().size() == 2);
        CHECK(playing.value("meals").find("Strength +8 0:04") != std::string::npos);
        playing.say("give 1 soup (fine); use item soup (fine)"); // twice as much instead, not on top
        CHECK(playing.value("might") == "16" && playing.value("hunger") == "100");
        playing.say("use item soup"); // a worse one changes nothing
        CHECK(playing.value("might") == "16");
        playing.run(8.1);
        CHECK(playing.value("might") == "0" && playing.value("guard") == "8");
        playing.say("end meals");
        CHECK(playing.value("guard") == "0" && food.meals().empty() && playing.value("meals").empty());
        CHECK(!playing.say("eat flour") && !playing.say("eat stone"));
    });

    test("how well the player cooks decides how good a dish is", [] {
        TestFolder game;
        game.write("game.txt", rules).write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        const auto& food = playing.kernel.get<Food>();
        CHECK(playing.say("give 9 flour; craft bread") && playing.value("bread") == "1");
        playing.say("set taste to 30; craft bread");
        CHECK(playing.kernel.get<Gameplay>().count("bread") == 2 && food.score("bread") == 30);
        playing.say("set baking to 30; craft bread");
        CHECK(playing.kernel.get<Gameplay>().count("bread (fine)") == 1 && playing.value("bread") == "3");
        playing.say("set baking to 0; set taste to -5; craft bread");
        CHECK(playing.kernel.get<Gameplay>().count("bread (bad)") == 1);
        CHECK(food.itemOf("bread", "fine") == "bread (fine)" && food.itemOf("bread", "plain") == "bread");
        // Any vegetable will do, and the worst bread goes first.
        playing.say("set taste to 0; craft soup");
        CHECK(playing.value("soup") == "0");
        playing.say("give 1 carrot; give 1 leek");
        CHECK(playing.value("vegetable") == "2" && playing.say("craft soup") && playing.value("soup") == "1" && playing.value("vegetable") == "0");
        CHECK(playing.kernel.get<Gameplay>().count("bread (bad)") == 0 && playing.value("bread") == "3");
        CHECK(!playing.say("give 1 vegetable") || playing.value("vegetable") == "0");
    });

    test("meals go on after a game was saved", [] {
        TestFolder game;
        game.write("game.txt", rules).write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        playing.say("give 1 soup (fine); give 1 soup; use item soup");
        const SaveData saved = playing.project().save();
        playing.run(5);
        CHECK(playing.value("might") == "0");
        playing.project().restore(saved);
        playing.run(0.1);
        CHECK(playing.value("might") == "8" && playing.kernel.get<Gameplay>().count("soup (fine)") == 1);
        playing.run(5);
        CHECK(playing.value("might") == "0");
    });

    test("mistakes in food are found", [] {
        for (const std::string wrong : {"[food milk]\n", "[food stone]\ngives = joy\n", "[food stone]\ncomplexity = 0\n", "[food stone]\nwhen eaten = fly\n", "[quality plain]\n", "[eating]\nfills = joy\n",
                                       "[recipe vegetable]\nneeds = 1 stone\n", "[item kale]\ncounts as = greens\n", "[meal joy]\n"}) {
            TestFolder game;
            game.write("game.txt", rules + wrong).write("scenes/a.txt", flatScene);
            bool refused = false;
            try {
                Playing playing(game.folder);
            } catch (const std::exception&) {
                refused = true;
            }
            CHECK(refused);
        }
    });

    test("seedlings and saplings grow, on the right ground", [] {
        TestFolder game;
        game.write("game.txt", blocks + "[growing sprout]\nbecomes = ripe\nseconds = 4\non = grass, dirt\nfaster = green\n[soil dirt]\ntimes = 4\n[growing sapling]\nbecomes = tree\nseconds = 2\n[value grown]\n").write("structures/tree.txt", tree).write("scenes/a.txt", land + hero);
        Playing playing(game.folder);
        playing.run(0.2);
        const auto& growing = playing.kernel.get<Growing>();
        const int top = blockAt(playing.at("hero")).y;
        const auto put = [&](const std::string& block, int x) { return playing.say("set block " + block + " at " + std::to_string(x) + ", " + std::to_string(top) + ", 0"); };
        CHECK(put("sprout", 5) && growing.left({5, top, 0}).has_value() && playing.value("growing") == "1");
        playing.run(2);
        const SaveData saved = playing.project().save();
        playing.run(1.5);
        CHECK(nameAt(playing, {5, top, 0}) == "sprout");
        playing.run(1);
        CHECK(nameAt(playing, {5, top, 0}) == "ripe" && playing.value("growing") == "0");
        playing.project().restore(saved);
        playing.run(1);
        CHECK(nameAt(playing, {5, top, 0}) == "sprout");
        playing.run(1.5);
        CHECK(nameAt(playing, {5, top, 0}) == "ripe");
        // Quicker, and not on something else.
        playing.say("set green to 100");
        put("sprout", 6);
        CHECK(growing.left({6, top, 0}).value_or(0) <= 2);
        playing.say("set block sprout at 6, " + std::to_string(top + 1) + ", 0");
        CHECK(!growing.left({6, top + 1, 0}));
        // Better ground is quicker as well.
        playing.say("set green to 0");
        playing.say("set block dirt at 6, " + std::to_string(top - 1) + ", 0");
        put("nothing", 6);
        put("sprout", 6);
        CHECK(growing.left({6, top, 0}).value_or(9) <= 1 + 1e-6);
        // Digging it up ends it.
        put("sprout", 7);
        put("nothing", 7);
        CHECK(!growing.left({7, top, 0}));
        // A tree only takes what is free, and waits for the player to step back.
        put("sapling", 8);
        playing.say("set block dirt at 8, " + std::to_string(top + 1) + ", 0");
        put("sapling", 10);
        put("sapling", 1);
        playing.run(2.2);
        CHECK(nameAt(playing, {8, top, 0}) == "log" && nameAt(playing, {8, top + 1, 0}) == "dirt" && nameAt(playing, {10, top + 1, 0}) == "leaves" && nameAt(playing, {1, top, 0}) == "sapling");
        put("sprout", 2);
        CHECK(playing.say("hurry growing 60"));
        playing.run(0.1);
        CHECK(nameAt(playing, {2, top, 0}) == "ripe");
    });

    test("one pool can have many plants, and a variant is the same shape from other blocks", [] {
        TestFolder game;
        game.write("game.txt", blocks).write("structures/tree.txt", tree).write("scenes/a.txt", land + "[variant birch]\nof = tree\nchange = leaves > birch leaves\n[plant all]\npool = ripe, sprout, tree, birch\nevery = 3\n" + hero);
        Playing playing(game.folder);
        playing.run(0.2);
        const int top = blockAt(playing.at("hero")).y;
        std::map<std::string, int> seen;
        for (int x = -60; x <= 60; ++x) {
            for (int z = -60; z <= 60; ++z) {
                ++seen[nameAt(playing, {x, top, z})];
                ++seen[nameAt(playing, {x, top + 1, z})];
            }
        }
        CHECK(seen["ripe"] > 200 && seen["sprout"] > 200 && seen["log"] > 400 && seen["leaves"] > 200 && seen["birch leaves"] > 200);
    });

    test("one model can be blocks of many colors", [] {
        TestFolder game;
        const std::string model = "[part petal one]\nposition = 0, 0.5, 0\nsize = 0.5, 0.5, 0.5\n";
        game.write("models/flower.txt", model).write("game.txt", blocks + "[block rose]\nmodel = flower\ncolors = petal #FF0000\n[block tulip]\nmodel = flower\n").write("scenes/a.txt", land + hero);
        Playing playing(game.folder);
        const BlockKinds& kinds = playing.kernel.get<Blocks>().find("a")->kinds();
        const auto red = kinds.kind(*kinds.find("rose")).parts.at(0).color, usual = kinds.kind(*kinds.find("tulip")).parts.at(0).color;
        CHECK(red.red == 1 && red.green == 0 && usual.green > 0.5f);
        game.write("game.txt", blocks + "[block rose]\nmodel = flower\ncolors = leaf #FF0000\n");
        bool refused = false;
        try {
            Playing again(game.folder);
        } catch (const std::exception&) {
            refused = true;
        }
        CHECK(refused);
    });

    test("in survival, only what is carried can be built", [] {
        TestFolder game;
        game.write("game.txt", blocks).write("scenes/a.txt", "environment = 3D\n[landscape]\nhills = 0\ndepth = 8\nsurface = grass\nunder = dirt\ndeep = dirt\nview = 32\nbuild = carried\n" + hero);
        Playing playing(game.folder);
        playing.run(0.3);
        playing.kernel.get<Input>().setPointer({160, 170});
        playing.run(0.1);
        CHECK(playing.value("next block") == "nothing" && playing.value("building") == "carried");
        const auto changes = [&] { return playing.kernel.get<Blocks>().find("a")->changes().size(); };
        CHECK(playing.value("pointed title") == "Meadow" && playing.value("gained").empty());
        playing.press("mouse right");
        CHECK(changes() == 0);
        playing.say("give 1 log; give 1 turf");
        playing.run(0.3);
        CHECK(playing.value("next block") == "grass" && playing.value("next block title") == "Turf" && playing.value("gained") == "+1 Log, +1 Turf");
        playing.say("next block");
        playing.press("2");
        CHECK(playing.value("next block") == "log");
        playing.press("mouse right");
        CHECK(changes() == 1 && playing.value("log") == "0" && playing.value("next block") == "grass");
        CHECK(playing.say("building free"));
        playing.say("build with leaves");
        playing.press("mouse right");
        CHECK(playing.value("next block") == "leaves" && playing.value("turf") == "1");
        const SaveData saved = playing.project().save();
        playing.say("building usual");
        playing.project().restore(saved);
        playing.run(0.2);
        CHECK(playing.value("building") == "free" && !playing.say("building castles"));
    });

    return failures == 0 ? 0 : 1;
}
