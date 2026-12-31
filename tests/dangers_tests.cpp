// Made by AI
// Creatures that go around what hurts, ghosts that go through walls and slimes that go through gaps.

#include <algorithm>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/dangers/dangers.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/senses/senses.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules = "[value life]\nstart = 100\nleast = 0\n[value hits]\n[value health]\nstart = 100\nleast = 0\n[block stone]\n[block lava]\nsolid = no\n[block cactus]\n[block lamp]\nsolid = no\nlight = #FFFFFF\n"
                          "[block bars]\nbars = yes\n[danger fire]\nblocks = lava\nhurts = add -5 life to this\nhurts player = add -4 health\nevery = 0.2\n[danger thorns]\nblocks = cactus\nhurts = add -1 life to this\n";
const std::string land = "environment = 3D\n[landscape]\nhills = 0\ncaves = no\ndepth = 12\nsurface = stone\nunder = stone\ndeep = stone\nview = 48\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";
std::string creature(const std::string& name, const std::string& at, const std::string& more = "", int chases = 40) {
    return "[object " + name + "]\ncontrols = npc\nmodel = npc/a\nposition = " + at + "\nspeed = 4\njump = 9\nchases = " + std::to_string(chases) + "\nattack = add 1 hits\nvalues = 100 life\n" + more;
}

struct Place : Playing {
    explicit Place(const TestFolder& game) : Playing(game.folder) { run(0.1); }
    static TestFolder& made(TestFolder& game, const std::string& objects, const std::string& more = "") {
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n").write("game.txt", rules + more).write("scenes/a.txt", land + objects);
        return game;
    }
    const BlockGrid& grid() { return *kernel.get<Blocks>().find("a"); }
    void fill(const BlockPlace& from, const BlockPlace& to, const std::string& block) {
        const BlockId id = block == "nothing" ? air : *grid().kinds().find(block);
        for (int x = from.x; x <= to.x; ++x) {
            for (int y = from.y; y <= to.y; ++y) {
                for (int z = from.z; z <= to.z; ++z) kernel.get<Blocks>().setBlock("a", {x, y, z}, id);
            }
        }
    }
    double life(const std::string& object) { return kernel.get<Gameplay>().value("life", object); }
    double away(const std::string& object) {
        const Vec3 it = at(object), hero = at("hero");
        return std::hypot(it.x - hero.x, it.z - hero.z);
    }
    // Lets them walk until this one is near the player, for so many seconds at most.
    bool arrives(const std::string& object, double seconds) {
        for (double t = 0; t < seconds; t += 0.1) {
            if (away(object) < 2) return true;
            run(0.1);
        }
        return false;
    }
};

} // namespace

int main() {
    test("creatures go around lava, deep holes and thorns", [] {
        for (const std::string what : {"lava", "nothing", "cactus"}) {
            TestFolder game;
            Place place(Place::made(game, creature("wolf", "12, 0, 0")));
            // Right across the way, with a way around one end.
            if (what == "nothing") place.fill({5, -7, -14}, {7, -1, 5}, what);
            else place.fill({5, what == "cactus" ? 0 : -1, -14}, {7, what == "cactus" ? 0 : -1, 5}, what);
            double lowest = 100;
            bool here = false;
            for (int i = 0; i < 200 && !here; ++i) {
                here = place.arrives("wolf", 0.05);
                lowest = std::min(lowest, place.at("wolf").y);
            }
            CHECK(here && lowest > 0.3 && place.life("wolf") == 100);
        }
    });
    test("one that cannot get around stays where it is", [] {
        TestFolder game;
        Place place(Place::made(game, creature("wolf", "12, 0, 0")));
        place.fill({5, -1, -30}, {7, -1, 30}, "lava");
        place.run(8);
        CHECK(place.at("wolf").x > 7.8 && place.life("wolf") == 100);
    });
    test("what hurts takes life from creatures and players, unless they are safe from it", [] {
        TestFolder game;
        Place place(Place::made(game, creature("wolf", "20, 0, 0", "", 0) + creature("hound", "20, 0, 10", "safe from = fire\n", 0)));
        for (const int z : {0, 10}) place.fill({17, -1, z - 3}, {23, -1, z + 3}, "lava");
        place.run(1);
        CHECK(place.life("wolf") < 90 && place.life("hound") == 100 && place.kernel.get<Gameplay>().value("health") == 100);
        CHECK(place.kernel.get<Dangers>().in({20, -1, 0}, {20.5, -0.5, 0.5}) == "fire" && place.kernel.get<Dangers>().in({0, 1, 0}, {1, 2, 1}).empty());
        place.fill({-1, -1, -1}, {1, -1, 1}, "lava");
        place.run(0.5);
        const double health = place.kernel.get<Gameplay>().value("health");
        CHECK(health <= 96 && health >= 80);
    });
    test("a fluid can be a danger, whatever the amount", [] {
        TestFolder game;
        Place place(Place::made(game, creature("wolf", "9, 0, 0", "", 0) + creature("hound", "20, 0, 0"), "[fluid magma]\nwait = 60\n[danger heat]\nblocks = magma\nhurts = add -5 life to this\n"));
        BlockId full = air, some = air;
        for (std::size_t id = 1; id <= place.grid().kinds().count(); ++id) {
            const BlockKind& kind = place.grid().kinds().kind(static_cast<BlockId>(id));
            if (kind.fluid != "magma") continue;
            if (full == air || kind.amount > place.grid().kinds().kind(full).amount) full = static_cast<BlockId>(id);
            if (some == air || kind.amount < place.grid().kinds().kind(some).amount) some = static_cast<BlockId>(id);
        }
        CHECK(full != air && some != full);
        auto& blocks = place.kernel.get<Blocks>();
        for (int x = 8; x <= 10; ++x) {
            for (int z = -1; z <= 1; ++z) blocks.setBlock("a", {x, 0, z}, some);
        }
        for (int z = -30; z <= 30; ++z) blocks.setBlock("a", {14, -1, z}, full), blocks.setBlock("a", {15, -1, z}, full);
        place.run(5);
        CHECK(place.life("wolf") < 100 && place.life("hound") == 100 && place.at("hound").x > 15);
    });
    test("creatures get out of what hurts them", [] {
        TestFolder game;
        Place place(Place::made(game, creature("wolf", "20, 0, 0", "wanders = 3\n", 1)));
        place.fill({18, -1, -2}, {22, -1, 2}, "lava");
        place.run(4);
        const double then = place.life("wolf");
        CHECK(then > 0 && then < 100);
        place.run(6);
        CHECK(place.life("wolf") == then);
    });
    test("ethereal ones float through walls and over holes, but not into the light", [] {
        TestFolder game;
        Place place(Place::made(game, creature("ghost", "12, 0, 0", "ethereal = yes\nshuns light = 0.5\n") + creature("wolf", "12, 0, 3"), "[day]\nstarts = 0\n"));
        place.fill({6, -1, -30}, {6, 5, 30}, "stone");
        place.fill({8, -9, -30}, {9, -1, 30}, "nothing");
        const bool dark = place.kernel.get<Senses>().light({12, 1, 0}) < 0.5;
        if (dark) {
            CHECK(place.arrives("ghost", 8) && place.away("wolf") > 6);
            // A lamp between them keeps it away.
            place.fill({0, 1, 0}, {0, 1, 0}, "lamp");
            place.run(4);
            CHECK(place.kernel.get<Senses>().light(place.at("ghost")) < 0.5);
        }
        CHECK(dark);
    });
    test("by day they are only where it is dark", [] {
        TestFolder game;
        Place place(Place::made(game, creature("ghost", "12, 0, 0", "ethereal = yes\nshuns light = 0.5\n"), "[day]\nstarts = 12\n"));
        CHECK(place.kernel.get<Senses>().light({12, 1, 0}) > 0.9);
        place.run(8);
        CHECK(place.kernel.get<Senses>().light(place.at("ghost")) <= 0.5 && place.at("ghost").y < -0.5);
        // It waits below, and does not reach out of the ground.
        CHECK(place.kernel.get<Gameplay>().value("hits") == 0);
        CHECK(place.say("sleep until 0"));
        place.run(8);
        CHECK(place.at("ghost").y > 0 && place.away("ghost") < 2 && place.kernel.get<Gameplay>().value("hits") > 0);
    });
    test("slimes get through bars and small gaps, and others do not", [] {
        for (const bool bars : {true, false}) {
            TestFolder game;
            Place place(Place::made(game, creature("slime", "12, 0, 0", "squeezes = yes\nscale = 1.6\n") + creature("wolf", "13, 0, 2", "scale = 1.6\n")));
            place.fill({5, 0, -30}, {5, 4, 30}, "stone");
            if (bars) place.fill({5, 0, -30}, {5, 4, 30}, "bars");
            else place.fill({5, 0, 2}, {5, 0, 2}, "nothing"); // a hole of one block
            const Vec3 full = place.kernel.get<Physics>().body("a", place.project().find("slime")->id).size;
            CHECK(full.x > 1.2);
            double least = 10;
            bool here = false;
            for (int i = 0; i < 240 && !here; ++i) {
                here = place.arrives("slime", 0.05);
                least = std::min(least, place.kernel.get<Physics>().body("a", place.project().find("slime")->id).size.x);
            }
            CHECK(here && place.at("wolf").x > 5.5);
            CHECK(bars ? least == full.x : least < 0.5);
            place.run(1);
            // It is as large as before on the other side.
            CHECK(place.kernel.get<Physics>().body("a", place.project().find("slime")->id).size == full && place.at("slime").y > full.y / 2 - 0.1);
        }
    });
    test("mistakes in dangers are found", [] {
        const auto fails = [](const std::string& more, const std::string& objects) {
            TestFolder game;
            try {
                Place place(Place::made(game, objects, more));
            } catch (const std::exception&) {
                return true;
            }
            return false;
        };
        CHECK(!fails("", "") && fails("[danger x]\n", "") && fails("[danger x]\nblocks = nowhere\n", "") && fails("[danger x]\nblocks = lava\nhurts = dance wildly\n", ""));
        CHECK(fails("", creature("wolf", "9, 0, 0", "safe from = rain\n")) && fails("", creature("wolf", "9, 0, 0", "shuns light = 3\n")) && fails("", "[object box]\nethereal = yes\n"));
    });
    return failures == 0 ? 0 : 1;
}
