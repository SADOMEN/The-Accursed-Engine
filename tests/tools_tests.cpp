// Made by AI
// Digging that takes time, and the tools for it.

#include <algorithm>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/growing/growing.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/tools/tools.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string blocks = "[block grass]\nhardness = 0.5\ntool = shovel\nitem = turf\n[block stone]\nhardness = 2\ntool = pick\ntool level = 1\nitem = rock\nwhen dug = add 1 luck\n[block ore]\nhardness = 2\ntool = pick\ntool level = 2\nitem = gem\n[block flower]\nitem = turf\nsolid = no\n"
                           "[item turf]\n[item rock]\n[item gem]\n[item wood pick]\n[item iron pick]\n[item spade]\n[value luck]\n[value quick]\n[value care]\n"
                           "[tool wood pick]\ndigs = pick\ntimes = 2\nlasts = 3\n[tool iron pick]\ndigs = pick, shovel\nlevel = 2\ntimes = 4\n[tool spade]\ndigs = shovel\ntimes = 5\n[digging]\nfaster = quick\nlasts longer = care\nwithout the tool = 3\nwhen broken = add 100 luck\n";
std::string land(const std::string& top) { return "environment = 3D\n[landscape]\nhills = 0\ndepth = 8\nsurface = " + top + "\nunder = " + top + "\ndeep = " + top + "\nview = 32\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n"; }

struct Digger3D : Playing {
    explicit Digger3D(const TestFolder& game) : Playing(game.folder) {
        run(0.3);
        kernel.get<Input>().setPointer({160, 170});
        run(0.1);
    }
    std::size_t gone() { return kernel.get<Blocks>().find("a")->changes().size(); }
    // Seconds until the next block is gone, while the button is down.
    double dig(double most = 20) {
        const std::size_t before = gone();
        key("mouse left", true);
        int updates = 0;
        while (gone() == before && updates < most * 60) {
            run(1.0 / 60);
            ++updates;
        }
        key("mouse left", false);
        run(0.05);
        return updates / 60.0;
    }
};
bool about(double a, double b) { return std::abs(a - b) < 0.06; }

} // namespace

int main() {
    test("digging takes time, and a tool makes it quicker", [] {
        TestFolder game;
        game.write("game.txt", blocks).write("scenes/a.txt", land("stone"));
        Digger3D playing(game);
        CHECK(playing.value("pointed tool") == "Needs Wood pick");
        CHECK(about(playing.dig(), 6) && playing.value("rock") == "0" && playing.value("luck") == "0");
        playing.say("give 1 wood pick");
        CHECK(playing.value("pointed tool") == "Wood pick (3)");
        CHECK(about(playing.dig(), 1) && playing.value("rock") == "1" && playing.value("luck") == "1");
        playing.say("set quick to 100");
        CHECK(about(playing.dig(), 0.5) && playing.value("pointed tool") == "Wood pick (1)");
        playing.say("mend tools");
        CHECK(playing.kernel.get<Tools>().left("wood pick") == 3);
        playing.say("give 1 iron pick");
        CHECK(playing.value("pointed tool") == "Iron pick" && about(playing.dig(), 0.25));
    });

    test("tools wear out, also after a game was saved", [] {
        TestFolder game;
        game.write("game.txt", blocks).write("scenes/a.txt", land("stone"));
        Digger3D playing(game);
        playing.say("give 2 wood pick");
        (void)playing.dig();
        (void)playing.dig();
        const SaveData saved = playing.project().save();
        (void)playing.dig();
        CHECK(playing.value("wood pick") == "1" && playing.value("luck") == "103" && playing.kernel.get<Tools>().left("wood pick") == 3);
        playing.project().restore(saved);
        playing.run(0.2);
        CHECK(playing.value("wood pick") == "2" && playing.kernel.get<Tools>().left("wood pick") == 1);
        playing.say("set care to 100");
        CHECK(playing.kernel.get<Tools>().left("wood pick") == 4);
    });

    test("letting go starts again, and a better block needs a better tool", [] {
        TestFolder game;
        game.write("game.txt", blocks).write("scenes/a.txt", land("ore"));
        Digger3D playing(game);
        playing.say("give 1 wood pick");
        CHECK(playing.value("pointed tool") == "Needs Iron pick");
        CHECK(playing.dig(1) >= 1 && playing.gone() == 0 && playing.value("digging") == "0");
        playing.key("mouse left", true);
        playing.run(1.5);
        CHECK(playing.value("digging") == "50" || playing.value("digging") == "49");
        playing.key("mouse left", false);
        playing.run(0.1);
        CHECK(about(playing.dig(), 3) && playing.value("gem") == "0");
        playing.say("give 1 iron pick");
        CHECK(about(playing.dig(), 0.5) && playing.value("gem") == "1");
        // Something else that digs, such as a spell, always gets it all.
        CHECK(playing.project().digUp({3, -1, 3}) && playing.value("gem") == "2");
    });

    test("holding the button digs on, and what has no hardness is dug at once", [] {
        TestFolder game;
        game.write("game.txt", blocks).write("scenes/a.txt", land("grass"));
        Digger3D playing(game);
        playing.key("mouse left", true);
        playing.run(1.2);
        playing.key("mouse left", false);
        CHECK(playing.gone() == 2 && playing.value("turf") == "2");
        TestFolder other;
        other.write("game.txt", "[block mud]\n").write("scenes/a.txt", land("mud"));
        Digger3D soft(other);
        soft.key("mouse left", true);
        soft.run(1);
        CHECK(soft.gone() == 1);
        soft.key("mouse left", false);
        // Whoever builds without items digs without waiting too.
        TestFolder third;
        third.write("game.txt", blocks).write("scenes/a.txt", land("stone"));
        Digger3D free(third);
        free.say("building free");
        CHECK(free.dig() < 0.1 && free.value("rock") == "1");
    });

    test("building counts once for each place, and the player can reach further", [] {
        TestFolder game;
        game.write("scenes/a.txt", land("stone"));
        std::string all = blocks + "[value built]\n[value arm]\n";
        all.replace(all.find("[digging]\n"), 10, "[digging]\nwhen built = add 1 built\nreaches further = arm\n");
        game.write("game.txt", all);
        Digger3D playing(game);
        playing.say("give 3 iron pick");
        playing.say("give 5 rock");
        playing.say("build with stone");
        const auto build = [&] {
            playing.press("mouse right");
            playing.run(0.1);
        };
        build();
        CHECK(playing.value("rock") == "4" && playing.value("built") == "1");
        playing.key("mouse left", true);
        playing.run(0.6); // long enough for one
        playing.key("mouse left", false);
        playing.run(0.1);
        CHECK(playing.value("rock") == "5");
        build();
        CHECK(playing.value("rock") == "4" && playing.value("built") == "1"); // the same place again
        playing.say("building free");
        // Further than the usual 6 blocks, and less than 14.
        const Vec3 feet = playing.at("hero");
        for (double y = 170; y > 0; y -= 2) {
            const Sight sight = playing.kernel.get<Rendering>().sightAt(160, y);
            const auto hit = firstBlock(*playing.kernel.get<Blocks>().find("a"), sight.from, sight.direction, 100);
            if (!hit || std::hypot(hit->block.x - feet.x, hit->block.z - feet.z) < 9) continue;
            playing.kernel.get<Input>().setPointer({160, y});
            break;
        }
        playing.run(0.1);
        build();
        const auto before = playing.gone();
        playing.say("set arm to 10");
        build();
        CHECK(playing.gone() == before + 1 && playing.value("built") == "1"); // and what costs nothing does not count
    });

    test("seedlings go into farmland, which a hoe makes", [] {
        const std::string farm = "[block farmland]\nitem = turf\n[block sprout]\nitem = grain\nsolid = no\n[block ripe]\nsolid = no\n[item grain]\n[item hoe]\n[tool hoe]\ndigs = hoe\nlasts = 20\n[value tilled]\n"
                                 "[growing sprout]\nbecomes = ripe\nseconds = 5\non = farmland\n[soil grass]\ntilled = farmland\n[soil farmland]\ntimes = 2\n[tilling]\ntool = hoe\nwhen tilled = add 1 tilled\n";
        TestFolder game;
        game.write("game.txt", blocks + farm).write("scenes/a.txt", land("grass"));
        Digger3D playing(game);
        const auto count = [&](const std::string& name) {
            const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
            return std::count_if(grid.changes().begin(), grid.changes().end(), [&](const auto& one) { return one.second.block != air && grid.kinds().kind(one.second.block).name == name; });
        };
        const auto click = [&] {
            playing.press("mouse right");
            playing.run(0.1);
        };
        playing.say("give 9 grain");
        playing.say("build with sprout");
        click();
        CHECK(playing.gone() == 0 && playing.value("grain") == "9"); // no hoe
        playing.say("give 1 hoe");
        click();
        CHECK(count("farmland") == 1 && count("sprout") == 0 && playing.value("grain") == "9" && playing.value("tilled") == "1" && playing.kernel.get<Tools>().left("hoe") == 19);
        click();
        CHECK(count("sprout") == 1 && playing.value("grain") == "8");
        playing.run(2.7);
        CHECK(count("ripe") == 1 && count("farmland") == 1);
        // More at once, and what was planted stays.
        CHECK(playing.say("till 3") && count("farmland") == 9 && count("ripe") == 1 && playing.value("tilled") == "9");
        // What was planted before a game had farmland still grows there.
        playing.say("set block sprout at 5, 0, 5");
        CHECK(!playing.kernel.get<Growing>().left({5, 0, 5}));
        SaveData saved = playing.project().save();
        saved["growing a"]["5 0 5"] = "sprout|1";
        playing.project().restore(saved);
        playing.run(1.5);
        CHECK(count("ripe") == 2);
    });

    test("mistakes in tools are found", [] {
        const auto refused = [](const std::string& more) {
            TestFolder game;
            game.write("game.txt", blocks + more).write("scenes/a.txt", land("stone"));
            try {
                Playing playing(game.folder);
            } catch (const std::exception&) {
                return true;
            }
            return false;
        };
        CHECK(!refused("") && refused("[tool hammer]\ndigs = pick\n") && refused("[tool turf]\n") && refused("[block wall]\nhardness = 2\ntool = saw\n"));
        CHECK(refused("[block wall]\ntool = pick\n") && refused("[block wall]\nhardness = 2\ntool = pick\ntool level = 9\n") && refused("[tool gem]\ndigs = pick\ntimes = 0\n") && refused("[digging]\n"));
    });

    return failures == 0 ? 0 : 1;
}
