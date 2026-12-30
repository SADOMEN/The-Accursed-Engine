// Made by AI
// Checks that the name of a creature is above it while the mouse points at it.

#include <cmath>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/input/input.hpp"
#include "accursed/names/names.hpp"
#include "accursed/rendering/rendering.hpp"
#include "playing.hpp"

using namespace accursed;


namespace {

const std::string world = "environment = 3D\n[object floor]\nsize = 60, 1, 60\nposition = 0, -0.5, 0\nbody = still\n[object hero]\ncontrols = player\nposition = 0, 1, 0\n"
                          "[object AI_web_spider]\ncontrols = npc\nmodel = npc/a\nposition = 0, 1, 5\nwanders = 0\n[object crate]\nposition = 4, 1, 5\nbody = still\n[object sign]\ntitle = To the village\nposition = -4, 1, 5\nbody = still\n";

// Points at the middle of an object.
void point(Playing& playing, const std::string& object) {
    const auto pixel = playing.kernel.get<Rendering>().pixelOf(playing.at(object));
    CHECK(pixel.has_value());
    playing.kernel.get<Input>().setPointer({pixel->first, pixel->second});
    playing.run(0.1);
}

} // namespace

int main() {
    test("a pixel and the place that it shows belong together", [] {
        TestFolder game;
        game.write("game.txt", "").write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n").write("scenes/a.txt", world);
        Playing playing(game.folder);
        playing.run(0.2);
        const auto& rendering = playing.kernel.get<Rendering>();
        const Sight sight = rendering.sightAt(100, 60);
        const auto pixel = rendering.pixelOf({sight.from.x + sight.direction.x * 7, sight.from.y + sight.direction.y * 7, sight.from.z + sight.direction.z * 7});
        CHECK(pixel && std::abs(pixel->first - 100) < 0.01 && std::abs(pixel->second - 60) < 0.01);
        CHECK(!rendering.pixelOf({sight.from.x - sight.direction.x * 7, sight.from.y - sight.direction.y * 7, sight.from.z - sight.direction.z * 7}));
    });

    test("creatures and what has a title show their name, and other things do not", [] {
        TestFolder game;
        game.write("game.txt", "[names]\n").write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n").write("scenes/a.txt", world);
        Playing playing(game.folder);
        playing.run(0.2);
        const ShownName& shown = playing.kernel.get<Names>().shown();
        CHECK(shown.text.empty());
        point(playing, "AI_web_spider");
        CHECK(shown.text == "Web spider");
        point(playing, "sign");
        CHECK(shown.text == "To the village");
        point(playing, "crate");
        playing.run(1);
        CHECK(shown.text.empty());
        point(playing, "AI_web_spider");
        CHECK(!shown.text.empty());
        playing.project().pause(true);
        playing.run(0.1);
        CHECK(shown.text.empty());
    });

    test("the button for building uses what it points at, and the key for that is above it", [] {
        TestFolder game;
        game.write("game.txt", "[names]\n[value uses]\n[value talks]\n[item plank]\ntitle = Oak plank\n[block stone]\n[block bench]\nitem = plank\nwhen used = add 1 uses\n")
            .write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n").write("models/block/stone.txt", "[part cube]\nposition = 0, 0.5, 0\n").write("models/block/bench.txt", "[part cube]\nposition = 0, 0.5, 0\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nhills = 0\ndepth = 8\nsurface = stone\nunder = stone\ndeep = stone\n[object hero]\ncontrols = player\nposition = 0, 3, 0\n"
                                   "[object guard]\ncontrols = npc\nmodel = npc/a\nposition = -2, 3, 2\nwanders = 0\nwhen used = add 1 talks\n");
        Playing playing(game.folder);
        playing.run(2);
        auto& blocks = playing.kernel.get<Blocks>();
        const Names& names = playing.kernel.get<Names>();
        const Vec3 hero = playing.at("hero");
        const BlockPlace under = blockAt({hero.x, hero.y - 1.5, hero.z});
        const BlockPlace place{under.x + 2, under.y + 1, under.z + 2};
        blocks.setBlock("a", place, *blocks.find("a")->kinds().find("bench"));
        const auto aim = [&](const Vec3& at) {
            const auto pixel = playing.kernel.get<Rendering>().pixelOf(at);
            CHECK(pixel.has_value());
            playing.kernel.get<Input>().setPointer({pixel->first, pixel->second});
            playing.run(0.3);
        };
        aim({static_cast<double>(place.x), place.y + 0.6, static_cast<double>(place.z)});
        CHECK(names.usable() == "[X] Oak plank");
        playing.press("mouse right");
        CHECK(playing.value("uses") == "1");
        playing.press("x");
        CHECK(playing.value("uses") == "2");
        // Held down, the key for sprinting builds against it.
        playing.key("shift", true);
        playing.press("mouse right");
        playing.key("shift", false);
        CHECK(playing.value("uses") == "2");
        aim(playing.at("guard"));
        CHECK(playing.value("talks") == "0" && names.usable() == "[X] Guard");
        playing.press("mouse right");
        CHECK(playing.value("talks") == "1" && playing.value("uses") == "2");
    });

    test("a block that faces its builder does so from every side, and joins what counts as the right thing", [] {
        TestFolder game;
        game.write("game.txt", "[block stone]\n[block chair]\ncolor = red\nfaces builder = yes\n[block oak]\ncounts as = fence, wood\nmodel = block/fence\njoins = fence\npart left = left\n[block iron]\ncounts as = fence\n[block brick]\n")
            .write("models/block/fence.txt", "[part post]\nposition = 0, 0.5, 0\nsize = 0.2, 1, 0.2\n[part left]\nposition = -0.3, 0.5, 0\nsize = 0.4, 0.2, 0.2\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nhills = 0\ndepth = 8\nsurface = stone\n[object hero]\ncontrols = player\nposition = 0, 3, 0\n");
        Playing playing(game.folder);
        playing.run(2);
        auto& blocks = playing.kernel.get<Blocks>();
        const BlockGrid& grid = *blocks.find("a");
        const Vec3 hero = playing.at("hero");
        const BlockPlace under = blockAt({hero.x, hero.y - 1.5, hero.z});
        CHECK(playing.say("build with chair"));
        for (const auto& [x, z] : {std::pair{2, 1}, {-2, 1}, {1, 2}, {1, -2}}) {
            const BlockPlace place{under.x + x, under.y + 1, under.z + z};
            const auto pixel = playing.kernel.get<Rendering>().pixelOf({static_cast<double>(place.x), under.y + 0.98, static_cast<double>(place.z)});
            CHECK(pixel.has_value());
            playing.kernel.get<Input>().setPointer({pixel->first, pixel->second});
            playing.run(0.1);
            playing.press("mouse right");
            CHECK(grid.at(place) == *grid.kinds().find("chair"));
            const Vec3 front = turned({0, 0.5, -0.5}, grid.turnAt(place));
            CHECK(std::abs(x) == 2 ? front.x * x < -0.9 : front.z * z < -0.9);
        }
        const BlockPlace high{0, 20, 0};
        blocks.setBlock("a", high, *grid.kinds().find("oak"));
        for (const auto& [name, joined] : {std::pair{"brick", 0u}, {"iron", 1u}, {"oak", 1u}}) {
            blocks.setBlock("a", {-1, 20, 0}, *grid.kinds().find(name));
            CHECK(grid.rulesAt(high) == joined);
        }
    });

    test("nothing shows without [names], or from too far away", [] {
        for (const std::string names : {"", "[names]\nreach = 3\n"}) {
            TestFolder game;
            game.write("game.txt", names).write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n").write("scenes/a.txt", world);
            Playing playing(game.folder);
            playing.run(0.2);
            point(playing, "AI_web_spider");
            CHECK(playing.kernel.get<Names>().shown().text.empty());
        }
    });
    return failures == 0 ? 0 : 1;
}
