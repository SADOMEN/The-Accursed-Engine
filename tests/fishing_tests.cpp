// Made by AI
// Throwing a line into water, bites, and what comes out.

#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/fishing/fishing.hpp"
#include "accursed/rendering/rendering.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string things = "[block stone]\n[fluid water]\n[fluid lava]\n[item carp]\n[item pearl]\n[item boot]\n[item worm]\n[item twig]\n[item good rod]\n[value luck]\n[value bites]\n[value caught]\n[value misses]\n[value keen]\n[value calm]\n"
                           "[rod twig]\nlasts = 2\n[rod good rod]\nlevel = 2\n";
const std::string how = "[fishing]\nshortest wait = 1\nlongest wait = 1\nbite = 0.5\nbait = worm\nluck = luck\nfaster = keen\nlonger bites = calm\nwhen bites = add 1 bites\nwhen caught = add 1 caught\nwhen missed = add 1 misses\n";
const std::string land = "environment = 3D\n[landscape]\nhills = 0\ndepth = 8\nsurface = stone\nunder = stone\ndeep = stone\nview = 32\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";

struct Fisher : Playing {
    // A pond of 9 by 9 next to the player, or a smaller one.
    explicit Fisher(const TestFolder& game, const std::string& fluid = "water", int size = 4) : Playing(game.folder) {
        run(0.3);
        auto& blocks = kernel.get<Blocks>();
        const BlockGrid& grid = *blocks.find("a");
        // A little to the side, away from the feet of the player.
        kernel.get<Input>().setPointer({200, 150});
        run(0.1);
        const Sight sight = kernel.get<Rendering>().sightAt(200, 150);
        const auto hit = firstBlock(grid, sight.from, sight.direction, 100);
        if (!hit) throw std::runtime_error("The picture shows no ground");
        const BlockPlace middle = hit->block;
        for (int x = -size; x <= size; ++x) {
            for (int z = -size; z <= size; ++z) blocks.setBlock("a", {middle.x + x, middle.y, middle.z + z}, *grid.kinds().find(fluid + " 8"));
        }
        run(0.2);
    }
    Fishing& fishing() { return kernel.get<Fishing>(); }
};
TestFolder& pond(TestFolder& game, const std::string& more) { return game.write("game.txt", things + how + more).write("scenes/a.txt", land); }

} // namespace

int main() {
    test("a line waits for a bite, and only the right moment catches something", [] {
        TestFolder game;
        Fisher playing(pond(game, "[catch carp]\namount = 2\nwhen caught = add 10 luck\n"));
        playing.say("fish");
        CHECK(playing.value("fishing") == "no"); // no rod
        playing.say("give 1 twig");
        playing.say("fish");
        CHECK(playing.value("fishing") == "waiting" && playing.value("fishing rod") == "twig");
        playing.run(0.5);
        playing.say("fish"); // too early
        CHECK(playing.value("fishing") == "no" && playing.value("carp") == "0" && playing.value("bites") == "0");
        playing.say("fish");
        playing.run(1.2);
        CHECK(playing.value("fishing") == "bite" && playing.value("bites") == "1");
        playing.run(0.5); // too late, but the line stays
        CHECK(playing.value("fishing") == "waiting" && playing.value("misses") == "1");
        playing.run(0.9);
        CHECK(playing.value("fishing") == "bite");
        playing.say("fish");
        CHECK(playing.value("fishing") == "no" && playing.value("carp") == "2" && playing.value("caught") == "1" && playing.value("luck") == "10");
        CHECK(playing.failed.empty());
    });

    test("bait and perks make it quicker, and rods wear out, also after a game was saved", [] {
        TestFolder game;
        Fisher playing(pond(game, "[catch carp]\n"));
        playing.say("give 1 twig");
        playing.say("give 2 worm");
        playing.say("fish");
        playing.run(0.6);
        CHECK(playing.value("fishing") == "bite" && playing.value("worm") == "1");
        playing.say("fish");
        CHECK(playing.fishing().left("twig") == 1);
        const SaveData saved = playing.project().save();
        playing.say("set keen to 200");
        playing.say("set calm to 900");
        playing.say("fish");
        playing.run(0.3); // four times as quick, with the bait
        CHECK(playing.value("fishing") == "bite");
        playing.run(3);
        CHECK(playing.value("fishing") == "bite" && playing.value("misses") == "0");
        playing.say("fish");
        CHECK(playing.value("twig") == "0" && playing.value("carp") == "2");
        playing.project().restore(saved);
        playing.run(0.2);
        CHECK(playing.value("twig") == "1" && playing.fishing().left("twig") == 1 && playing.value("carp") == "1");
    });

    test("what comes out depends on the rod, the fluid and conditions", [] {
        TestFolder game;
        const std::string all = "[catch carp]\nfluids = water\n[catch pearl]\nshare = 1000000\nrod level = 2\nrare = yes\n[catch boot]\nshare = 1000000\nwhen = luck > 5\n";
        const auto one = [](Fisher& playing) {
            playing.say("fish");
            playing.run(1.2);
            playing.say("fish");
        };
        Fisher playing(pond(game, all));
        playing.say("give 1 twig");
        one(playing);
        CHECK(playing.value("carp") == "1");
        playing.say("give 1 good rod");
        one(playing);
        CHECK(playing.value("pearl") == "1");
        Fisher hot(game, "lava");
        hot.say("give 1 twig");
        hot.say("set luck to 6");
        one(hot);
        CHECK(hot.value("boot") == "1" && hot.value("carp") == "0");
        TestFolder other;
        Fisher empty(pond(other, "[catch carp]\nfluids = water\n"), "lava");
        empty.say("give 1 twig");
        empty.say("fish");
        CHECK(empty.value("fishing") == "no"); // nothing lives in there
        Fisher puddle(other, "water", 0);
        puddle.say("give 1 twig");
        puddle.say("fish");
        CHECK(puddle.value("fishing") == "no");
    });

    test("the line comes back when the player walks off, or the water is gone", [] {
        TestFolder game;
        Fisher playing(pond(game, "[catch carp]\n"));
        playing.say("give 1 twig");
        const auto before = playing.scene().objectCount();
        playing.say("fish");
        playing.run(0.2);
        CHECK(playing.scene().objectCount() == before + 2);
        playing.say("fish");
        CHECK(playing.scene().objectCount() == before);
        playing.say("fish");
        Placement far = playing.scene().placement(playing.project().player());
        far.position.x += 25;
        playing.scene().place(playing.project().player(), far);
        playing.run(0.1);
        CHECK(playing.value("fishing") == "no");
    });

    test("mistakes in fishing are found", [] {
        const auto refused = [](const std::string& text) {
            TestFolder game;
            game.write("game.txt", text).write("scenes/a.txt", land);
            try {
                Playing playing(game.folder);
            } catch (const std::exception&) {
                return true;
            }
            return false;
        };
        CHECK(!refused(things + how + "[catch carp]\nfluids = water\n"));
        CHECK(refused(things) && refused(things + how + "[catch shark]\n") && refused(things + how + "[catch carp]\nfluids = milk\n") && refused(things + how + "[catch carp]\nwhen = luck >\n"));
        CHECK(refused(things + "[fishing]\nshortest wait = 9\nlongest wait = 3\n") && refused(things + "[fishing]\nluck = joy\n") && refused(things + "[fishing]\nbait = snail\n") && refused(things + how + how));
    });

    return failures == 0 ? 0 : 1;
}
