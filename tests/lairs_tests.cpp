// Made by AI
// Large creatures who sleep in a lair, and rare parts of the land.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/lairs/lairs.hpp"
#include "accursed/project/project.hpp"
#include "accursed/weather/weather.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value life]\nleast = 0\nwhen least = disappear\n[value health]\nstart = 1000\n[value woke]\n[value slain]\n[value ends]\n[block stone]\n[block gold]\n[effect puff]\ncount = 1\n"
    "[lair dragon]\nin = den\nwakes = 10\nguards = 40\nthere = 60\nreturns after = 5\nflies = 8\non foot = 3\nin the air = 6\nbreath = add -10 health\nbreath effect = puff\nbreath ends = add 1 ends\nbreath every = 1.5\nbreath hurts = 60\n"
    "when it wakes = add 1 woke\nwhen slain = add 1 slain\n";
const std::string dragon = "[object dragon]\ncontrols = npc\nmodel = hero\nsize = 2, 2, 2\nstarts = no\nspeed = 5\njump = 9\nvalues = 200 life\nattack = if lair awake = yes: add -1 health\n";
const std::string den = "[blocks]\ng = gold\n[layer]\n1 = ggggg\n2 = ggggg\n3 = ggggg\n4 = ggggg\n5 = ggggg\n";

struct Game {
    explicit Game(const std::string& more = "", const std::string& scene = "", const std::string& start = "30, 1, 0") {
        files.write("game.txt", rules + more)
            .write("structures/den.txt", den)
            .write("models/hero.txt", "[part head]\nposition = 0, 0.9, 0\nsize = 0.5, 1.8, 0.5\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nseed = 4\nsurface = stone\nhills = 0\ncaves = no\ndepth = 30\nversion = 2\n[structures dens]\npool = den\nevery = 5000\nchance = 1\n[object hero]\ncontrols = player\nmodel = hero\nposition = " + start + "\n" + dragon + scene);
        game = std::make_unique<Playing>(files.folder);
        game->run(0.3);
    }
    Playing* operator->() { return game.get(); }
    const std::vector<Lair>& lairs() { return game->kernel.get<Lairs>().all(); }
    void go(double x, double z) {
        Placement to = game->scene().placement(game->project().player());
        to.position = {x, 1, z};
        game->scene().place(game->project().player(), to);
    }
    [[nodiscard]] bool there(const std::string& name) {
        const PlacedObject* one = game->project().find(name);
        return one && game->scene().has(one->id);
    }
    TestFolder files;
    std::unique_ptr<Playing> game;
};

} // namespace

int main() {
    test("it sleeps in its lair until somebody comes close, and then fights on foot, in the air and with its breath", [] {
        Game game;
        game->run(2);
        CHECK(game.lairs().size() == 1 && game.lairs()[0].is == Lair::Is::asleep && game.there("dragon"));
        const Vec3 bed = game->at("dragon");
        CHECK(std::hypot(bed.x, bed.z) < 1 && bed.y > 1 && bed.y < 3.2);
        game->run(2);
        CHECK(game->value("woke") == "0" && game->value("health") == "1000");
        game.go(8, 0);
        double highest = 0;
        std::set<Lair::Is> seen;
        for (int i = 0; i < 100; ++i) {
            game->run(0.2);
            highest = std::max(highest, game->at("dragon").y);
            seen.insert(game.lairs()[0].is);
        }
        CHECK(game->value("woke") == "1" && highest > 6 && highest < 16);
        CHECK(seen.contains(Lair::Is::walking) && seen.contains(Lair::Is::flying) && seen.contains(Lair::Is::diving));
        CHECK(std::stod(game->value("health")) < 970 && std::stod(game->value("ends")) >= 3);
        // Nobody left, so it goes home, and is well again.
        game->kernel.get<Gameplay>().setValue("life", 50, "dragon");
        game.go(58, 0);
        for (int i = 0; i < 80 && game.lairs()[0].is != Lair::Is::asleep; ++i) game->run(0.5);
        CHECK(game.lairs()[0].is == Lair::Is::asleep);
        game->run(1);
        CHECK(std::hypot(game->at("dragon").x, game->at("dragon").z) < 1.5 && game->at("dragon").y < 3.2);
        CHECK(game->kernel.get<Gameplay>().value("life", "dragon") == 200 && game->failed.empty());
    });
    test("a slain one is gone for a while, and a saved game remembers that", [] {
        Game game;
        game->run(1);
        game->kernel.get<Gameplay>().setValue("life", 0, "dragon");
        game->run(1);
        CHECK(game.lairs()[0].is == Lair::Is::empty && game->value("slain") == "1" && game.lairs()[0].returns > 3);
        game->project().restore(game->project().save());
        game->run(1);
        CHECK(game.lairs().size() == 1 && game.lairs()[0].is == Lair::Is::empty);
        game->run(7);
        CHECK(game.lairs()[0].is == Lair::Is::asleep && game->value("slain") == "1");
        // Far from everybody it is not there at all, and nobody counts that as slain.
        game.go(200, 0);
        game->run(4);
        CHECK(game.lairs()[0].object.empty() && game->value("slain") == "1");
        game.go(30, 0);
        game->run(4);
        CHECK(game.lairs()[0].is == Lair::Is::asleep && game->failed.empty());
    });
    test("its breath also hurts other creatures", [] {
        Game game("", "[object sheep]\ncontrols = npc\nmodel = hero\nposition = 7, 1, 0\nvalues = 30 life\nspeed = 0\n", "9, 1, 0");
        for (int i = 0; i < 40 && game.there("sheep"); ++i) game->run(0.5);
        CHECK(!game.there("sheep"));
    });
    test("a guest sees it, and is hurt by its breath on their own computer", [] {
        const std::string net = "[network]\nport = " + std::to_string(49200 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 8000) + "\nreach = this computer\n";
        Game host(net), guest(net);
        const auto run = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host->run(1.0 / 60);
                guest->run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        CHECK(host->say("host") && guest->say("join 127.0.0.1"));
        run(3);
        guest.go(8, 0);
        run(10);
        CHECK(guest->value("woke") == "1" && std::stod(guest->value("health")) < 1000 && host->value("health") == "1000");
        const PlacedObject* one = host->project().find(host.lairs()[0].object);
        CHECK(one && host->kernel.get<Lairs>().awake(one->id));
    });
    test("a rare part of the land has its own biome and weather, and only what belongs there", [] {
        Game game("[weather clear]\n[weather endless storm]\nturns = 0\nalways in = storm lands\n",
                  "[biome meadow]\nsurface = stone\n[biome storm lands]\nsurface = gold\n[rare storm lands]\nevery = 700\nchance = 1\nradius = 120\nheight = 20\nsince version = 2\n"
                  "[structures nests]\npool = den\nevery = 60\nchance = 1\nbiomes = storm lands\nsince version = 2\n[structures deep]\npool = den\nevery = 90\nchance = 1\nheight = -20\n");
        const WorldBuilding& building = game->kernel.get<WorldBuilding>();
        std::optional<std::pair<int, int>> found;
        int inside = 0, all = 0;
        for (int x = -1400; x <= 1400; x += 20) {
            for (int z = -1400; z <= 1400; z += 20) {
                ++all;
                if (building.biome("a", x, z) != "storm lands") continue;
                ++inside;
                bool middle = true;
                for (const auto& [dx, dz] : {std::pair{60, 0}, {-60, 0}, {0, 60}, {0, -60}}) middle = middle && building.biome("a", x + dx, z + dz) == "storm lands";
                if (middle) found = {x, z};
            }
        }
        CHECK(inside > all / 60 && inside < all / 8 && found);
        CHECK(building.biome("a", 0, 0) == "meadow");
        if (!found) return;
        const auto nests = building.settlements("a", {found->first, 0, found->second}, 60, {"den"});
        CHECK(std::any_of(nests.begin(), nests.end(), [](const Settlement& one) { return one.low > 10; }));
        CHECK(std::any_of(nests.begin(), nests.end(), [](const Settlement& one) { return one.low == -20; }));
        const auto deep = std::find_if(nests.begin(), nests.end(), [](const Settlement& one) { return one.low == -20; });
        CHECK(game->kernel.get<Blocks>().find("a")->kinds().kind(building.natural("a", {deep->middle.x, -20, deep->middle.z})).name == "gold");
        CHECK(game->kernel.get<Weather>().at({found->first, 30, found->second}) == "endless storm" && game->kernel.get<Weather>().at({0, 1, 0}) != "endless storm");
    });
    test("mistakes about lairs say where they are", [] {
        const auto fails = [](const std::string& more, const std::string& scene, const std::string& problem) {
            try {
                Game game(more, scene);
            } catch (const std::exception& error) {
                CHECK(std::string(error.what()).find(problem) != std::string::npos);
                return;
            }
            CHECK(false);
        };
        fails("[lair x]\nobject = dragon\n", "", "Say where it lives");
        fails("[lair x]\nobject = dragon\nin = castle\n", "", "no structure named 'castle'");
        fails("[lair x]\nobject = griffin\nin = den\n", "", "There is no [object griffin]");
        fails("[lair x]\nobject = dragon\nin = den\nbreath = sing loudly\n", "", "sing");
        fails("", "[rare x]\nbiome = nowhere\n", "should be the name of a [biome]");
        fails("", "[structures y]\npool = den\nheight = 3\nsink = 2\n", "not both");
    });
    return failures == 0 ? 0 : 1;
}
