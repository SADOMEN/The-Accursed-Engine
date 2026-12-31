// Made by AI
// Creatures that appear by themselves, attack, are hit and are forgotten again.

#include <map>
#include <set>

#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/creatures/creatures.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string blocks = "[block stone]\n[block grass]\n[block snow]\n";
const std::string ground = "environment = 3D\n[landscape]\nsurface = grass\nunder = stone\nhills = 6\ncaves = no\ndepth = 20\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";
std::string creature(const std::string& name, const std::string& more = "") {
    return "[object " + name + "]\ncontrols = npc\nmodel = npc/a\nstarts = no\n" + more;
}

// How many of each object there are now.
std::map<std::string, int> counted(Playing& playing) {
    std::map<std::string, int> all;
    for (const auto& object : playing.project().objects()) all[object.data->name] += playing.scene().has(object.id);
    return all;
}

} // namespace

int main() {
    test("creatures of a pool take turns, stand on the ground and stop at the most", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n");
        game.write("game.txt", blocks).write("scenes/a.txt", ground + creature("hare") + creature("wolf") + creature("deer") + "[spawns wild]\npool = hare, wolf, deer\nevery = 0.2\nmost = 9\nnearest = 10\nfurthest = 30\n");
        Playing playing(game.folder);
        playing.run(0.05);
        CHECK(playing.kernel.get<Creatures>().count("wild") == 0);
        // Three of each after nine, whatever the order.
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        std::set<ObjectId> seen;
        for (int i = 0; i < 400; ++i) {
            playing.run(1.0 / 60);
            for (const auto& object : playing.project().objects()) {
                if (object.data->player || !seen.insert(object.id).second) continue;
                const Vec3 at = playing.scene().placement(object.id).position, hero = playing.at("hero");
                const double away = std::hypot(at.x - hero.x, at.z - hero.z);
                CHECK(away > 8 && away < 32);
                const BlockPlace feet = blockAt({at.x, at.y - 0.45 + 0.05, at.z});
                CHECK(grid.at(feet) == air && grid.at({feet.x, feet.y - 1, feet.z}) != air);
            }
        }
        auto all = counted(playing);
        CHECK(all["hare"] == 3 && all["wolf"] == 3 && all["deer"] == 3 && playing.kernel.get<Creatures>().count("wild") == 9);
        CHECK(playing.say("spawn wild") && playing.kernel.get<Creatures>().count("wild") == 10 && !playing.say("spawn sea"));
    });

    test("they keep to their biomes and conditions, and to caves", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n");
        game.write("game.txt", blocks + "[value night]\n[biome field]\nsurface = grass\n[biome peak]\nsurface = snow\n")
            .write("scenes/a.txt", "biome size = 20\n" + ground + creature("goat") + creature("bat") + creature("owl") +
                                       "[spawns cold]\npool = goat\nbiomes = peak\nevery = 0.1\nmost = 20\nnearest = 5\nfurthest = 60\n[spawns dark]\npool = bat\nwhere = caves\nevery = 0.1\nmost = 3\nnearest = 5\nfurthest = 6\n[spawns late]\npool = owl\nwhen = night = 1\nevery = 0.1\n");
        Playing playing(game.folder);
        const auto& nature = playing.kernel.get<WorldBuilding>();
        std::set<ObjectId> seen;
        for (int i = 0; i < 300; ++i) {
            playing.run(1.0 / 60);
            for (const auto& object : playing.project().objects()) {
                if (object.data->name != "goat" || !seen.insert(object.id).second) continue;
                const BlockPlace at = blockAt(playing.scene().placement(object.id).position);
                CHECK(nature.biome("a", at.x, at.z) == "peak");
            }
        }
        CHECK(counted(playing)["goat"] >= 15 && counted(playing)["bat"] == 0 && counted(playing)["owl"] == 0);
        playing.say("set night to 1");
        // A cave all around, a few blocks down.
        const Landscape& land = playing.kernel.get<Blocks>().find("a")->landscape();
        for (int x = -8; x <= 8; ++x) {
            for (int z = -8; z <= 8; ++z) {
                for (int y = -12; y <= -10; ++y) playing.kernel.get<Blocks>().setBlock("a", {x, y, z}, air);
            }
        }
        playing.run(2);
        CHECK(counted(playing)["bat"] == 3 && counted(playing)["owl"] >= 1);
        for (const auto& object : playing.project().objects()) {
            if (object.data->name == "bat") CHECK(playing.scene().placement(object.id).position.y < land.surface(0, 0) - 4);
        }
    });

    test("some do something each second, each for itself", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n");
        game.write("game.txt", blocks + "[value life]\nleast = 0\nwhen least = disappear\n[value sun]\n").write("scenes/a.txt", ground + "[object ghost]\ncontrols = npc\nmodel = npc/a\nposition = 6, 9, 0\nvalues = 10 life\nevery second = if sun = 1: add -4 life to this\n");
        Playing playing(game.folder);
        playing.run(2.5);
        CHECK(counted(playing)["ghost"] == 1 && playing.say("set sun to 1"));
        playing.run(1.6);
        CHECK(counted(playing)["ghost"] == 1);
        playing.run(3);
        CHECK(counted(playing)["ghost"] == 0);
    });

    test("some live in water", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n");
        game.write("game.txt", blocks + "[fluid water]\n").write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nunder = stone\nground = -10\nhills = 0\nsea = water\nsea level = 0\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n" + creature("eel") + creature("hare") + "[spawns wet]\npool = eel\nwhere = water\nevery = 0.1\nmost = 3\nnearest = 5\nfurthest = 20\n[spawns dry]\npool = hare\nevery = 0.1\nnearest = 5\nfurthest = 20\n");
        Playing playing(game.folder);
        playing.run(1.5);
        auto all = counted(playing);
        CHECK(all["eel"] == 3 && all["hare"] == 0);
        for (const auto& object : playing.project().objects()) {
            if (object.data->name != "eel") continue;
            const double y = playing.scene().placement(object.id).position.y;
            CHECK(y > -9 && y < 2);
        }
    });

    test("those left behind leave, and are forgotten", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n");
        game.write("game.txt", blocks + "[value life]\nstart = 5\nleast = 0\nwhen least = disappear\n").write("scenes/a.txt", ground + creature("hare", "values = 12 life\n") + "[object rock]\nposition = 9, 0, 9\n[spawns wild]\npool = hare\nevery = 1000\nnearest = 10\nfurthest = 20\nleaves = 40\n");
        Playing playing(game.folder);
        for (int i = 0; i < 5; ++i) playing.say("spawn wild");
        CHECK(playing.value("life of hare") == "12" && playing.value("life of rock") == "5");
        playing.say("add -2 life to hare 2; add -99 life to hare");
        CHECK(playing.value("life of hare 2") == "10" && counted(playing)["hare"] == 4);
        const SaveData saved = playing.project().save();
        playing.run(11);
        CHECK(playing.project().objects().size() == 6 && !playing.project().save().at("gone").contains("hare"));
        playing.scene().place(playing.project().player(), {{200, 30, 200}, {}});
        playing.run(13);
        CHECK(playing.project().objects().size() == 2 && playing.kernel.get<Creatures>().count("wild") == 0);
        // A saved game still knows them, and how much life they had.
        playing.project().restore(saved);
        playing.run(0.1);
        CHECK(playing.kernel.get<Creatures>().count("wild") == 4 && playing.value("life of hare 2") == "10" && !playing.project().find("hare"));
    });

    test("attacks from afar do not go through walls", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n")
            .write("game.txt", "[block stone]\n[value health]\nstart = 100\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\n[object hero]\ncontrols = player\nposition = 30, 0, 30\n[object mage]\ncontrols = npc\nmodel = npc/a\nposition = 38, 0, 30\nattack = add -10 health\nattack reach = 12\n[built]\n1 = stone at 34 0..3 27..33\n");
        Playing playing(game.folder);
        playing.run(2);
        CHECK(playing.value("health") == "100");
        for (int y = 0; y < 4; ++y) CHECK(playing.say("set block nothing at 34, " + std::to_string(y) + ", 30"));
        playing.run(2);
        CHECK(playing.value("health") != "100");
    });

    test("attacks need to be near and take a rest, and hitting needs the mouse", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n");
        const auto scene = [](const std::string& x) { return "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\n[object hero]\ncontrols = player\nposition = 30, 0, 30\n[object wolf]\ncontrols = npc\nmodel = npc/a\nposition = " + x + "\nvalues = 3 life\ndrops = 2 hide, meat\nattack = add -10 health\nattack every = 1\nattack reach = 1.5\nwhen hit = add -damage life to this\n"; };
        game.write("game.txt", "[block stone]\n[value health]\nstart = 100\n[value life]\nleast = 0\nwhen least = add 1 kills; loot; disappear\n[value kills]\n[value damage]\nstart = 1\n[item hide]\n[item meat]\n").write("scenes/a.txt", scene("40, 0, 30"));
        Playing playing(game.folder);
        playing.run(2);
        CHECK(playing.value("health") == "100");
        playing.scene().place(playing.project().find("wolf")->id, {{31.2, 0.6, 30}, {}});
        playing.run(2.5);
        CHECK(playing.value("health") == "70");
        // Looks for it on the screen, as someone who plays would.
        const auto aim = [&]() -> std::optional<Pointer> {
            for (int y = 60; y < 200; y += 4) {
                for (int x = 60; x < 280; x += 4) {
                    const Sight sight = playing.kernel.get<Rendering>().sightAt(x, y);
                    const auto hit = playing.kernel.get<Physics>().firstHit("a", sight.from, sight.direction, 200, playing.project().player());
                    if (hit && playing.project().find("wolf") && hit->object == playing.project().find("wolf")->id) return Pointer{static_cast<double>(x), static_cast<double>(y)};
                }
            }
            return std::nullopt;
        };
        const auto at = aim();
        CHECK(at.has_value());
        playing.kernel.get<Input>().setPointer(*at);
        playing.press("mouse left");
        CHECK(playing.value("life of wolf") == "2" && playing.kernel.get<Blocks>().find("a")->changes().empty());
        CHECK(playing.value("hide") == "0");
        playing.say("set damage to 2");
        playing.press("mouse left");
        CHECK(playing.value("hide") == "2" && playing.value("meat") == "1");
        CHECK(playing.value("kills") == "1" && !playing.project().find("wolf"));
    });

    test("mistakes say where they are", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n");
        game.write("game.txt", blocks);
        const auto refused = [&](const std::string& more, const std::string& words) {
            game.write("scenes/a.txt", ground + creature("hare") + more);
            return failsWith([&] { checkGame(game.folder); }, words);
        };
        CHECK(refused("[spawns a]\n", "pool = hare, wolf"));
        CHECK(refused("[spawns a]\npool = bear\n", "no [object bear]"));
        CHECK(refused("[spawns a]\npool = hero\n", "is a player"));
        CHECK(refused("[spawns a]\npool = hare\nwhere = sky\n", "surface, caves or water"));
        CHECK(refused("[spawns a]\npool = hare\nbiomes = sea\n", "no [biome sea]"));
        CHECK(refused("[spawns a]\npool = hare\nwhen = moon ~ 3\n", "a.txt"));
        CHECK(refused(creature("wolf", "attack = bite\n"), "bite"));
        CHECK(refused(creature("wolf", "values = 3 life\n"), "no [value life]"));
        CHECK(refused(creature("wolf", "drops = 3 fur\n"), "no [item fur]"));
    });

    return failures == 0 ? 0 : 1;
}
