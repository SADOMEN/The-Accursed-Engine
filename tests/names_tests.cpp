// Made by AI
// Checks that the name of a creature is above it while the mouse points at it.

#include <cmath>
#include <string>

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
