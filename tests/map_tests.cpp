// Made by AI
// The map: the average color of the highest blocks, only where the player was.

#include <cmath>

#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/map/map.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/image_file.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string blocks = "[block grass]\nmodel = green\n[block brick]\nmodel = red\n[block water]\nmodel = blue\nsolid = no\n[block flower]\nmodel = blue\nsolid = no\n[block checks]\nmodel = checks\n";
const std::string scene = "environment = 3D\n[landscape]\nsurface = grass\nhills = 0\ncaves = no\ndepth = 20\n[structures all]\npool = hut\nevery = 100\nchance = 1\n[object hero]\ncontrols = player\nposition = 1, 1, 0\n";

TestFolder& write(TestFolder& files, const std::string& more = "[map]\nsight = 40\nsizes = 64, 128\nsmall = 32\n[landmark hut]\ntitle = Hut\ncolor = #FF0000\n") {
    Image checks{48, 32, std::vector<std::uint8_t>(48 * 32 * 4, 255)}; // half black, half white
    for (std::size_t i = 0; i < 48 * 32; ++i) {
        for (std::size_t c = 0; c < 3; ++c) checks.pixels[i * 4 + c] = (i / 48 + i) % 2 == 0 ? 0 : 255;
    }
    std::filesystem::create_directories(files.folder / "models");
    writeImage(checks, files.folder / "models/checks.png");
    const auto box = [](const std::string& look) { return "[part all]\nsize = 1, 1, 1\nposition = 0, 0.5, 0\n" + look; };
    return files.write("game.txt", "start = a\n" + blocks + more).write("scenes/a.txt", scene).write("models/green.txt", box("color = #00FF00\n")).write("models/red.txt", box("color = #FF0000\n"))
        .write("models/blue.txt", box("color = #0000FF\n")).write("models/checks.txt", box("skin = 0, 0, 16\n")).write("structures/hut.txt", "[blocks]\nb = brick\n[layer]\n1 = b\n");
}
bool isColor(const Color& color, double red, double green, double blue) { return std::abs(color.red - red) < 0.03 && std::abs(color.green - green) < 0.03 && std::abs(color.blue - blue) < 0.03; }
WorldMap& map(Playing& game) { return game.kernel.get<WorldMap>(); }
Blocks& world(Playing& game) { return game.kernel.get<Blocks>(); }
int top(Playing& game, int x, int z) { return world(game).find("a")->landscape().surface(x, z); }

} // namespace

int main() {
    test("the map has the average color of the highest block, and only where the player was", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(2);
        CHECK(map(game).isKnown(5, 5) && !map(game).isKnown(100, 0));
        CHECK(isColor(map(game).colorAt(5, 5), 0, 1, 0));
        CHECK(isColor(map(game).colorAt(100, 0), 0, 0, 0));
        // What is built and dug is on it soon. A flower does not count.
        const BlockKinds& kinds = world(game).find("a")->kinds();
        world(game).setBlock("a", {8, top(game, 8, 8), 8}, *kinds.find("brick"));
        world(game).setBlock("a", {9, top(game, 9, 8), 8}, *kinds.find("checks"));
        world(game).setBlock("a", {10, top(game, 10, 8), 8}, *kinds.find("flower"));
        game.run(0.2);
        CHECK(isColor(map(game).colorAt(8, 8), 1, 0, 0));
        CHECK(isColor(map(game).colorAt(9, 8), 0.5, 0.5, 0.5));
        CHECK(isColor(map(game).colorAt(10, 8), 0, 1, 0));
        // North, which is +z, is at the top of the picture, and east at the right.
        const Image picture = map(game).picture(0, 0, 32, 32);
        const auto redAt = [&](int x, int y) { return picture.pixels[static_cast<std::size_t>(y * 32 + x) * 4] > 200 && picture.pixels[static_cast<std::size_t>(y * 32 + x) * 4 + 1] < 60; };
        int found = 0;
        for (int y = 0; y < 32; ++y) {
            for (int x = 0; x < 32; ++x) {
                if (!redAt(x, y) || (std::abs(x - 16) < 3 && std::abs(y - 16) < 3)) continue;
                ++found;
                CHECK(std::abs(x - 24) <= 1 && std::abs(y - 8) <= 1);
            }
        }
        CHECK(found == 1);
    });

    test("it opens as a menu that can be moved, with landmarks, and is saved", [] {
        TestFolder files;
        write(files);
        SaveData saved;
        {
            Playing game(files.folder);
            game.run(1);
            CHECK(game.say("map"));
            game.run(0.6);
            const MenuData* menu = game.kernel.get<Interface>().menu();
            CHECK(menu && menu->title == "Map" && menu->image && menu->image() && menu->image()->width > 100);
            CHECK(menu->choices.at(0).value() == "128 m");
            bool hut = false;
            for (const auto& one : menu->choices) hut = hut || one.text == "Hut";
            CHECK(hut);
            menu->choices.at(0).turned(-1);
            CHECK(game.kernel.get<Interface>().menu()->choices.at(0).value() == "64 m");
            game.kernel.get<Interface>().menu()->choices.at(1).turned(1);
            CHECK(game.kernel.get<Interface>().menu()->choices.at(1).value() == "17");
            game.kernel.get<Interface>().closeAll();
            Placement away = game.scene().placement(game.project().player());
            away.position.x += 300;
            game.scene().place(game.project().player(), away);
            game.run(1);
            CHECK(map(game).isKnown(300, 0) && map(game).isKnown(0, 0) && !map(game).isKnown(150, 0));
            saved = game.project().save();
        }
        Playing game(files.folder);
        game.project().restore(saved);
        game.run(2);
        CHECK(map(game).isKnown(300, 0) && map(game).isKnown(0, 0) && !map(game).isKnown(150, 0));
        CHECK(isColor(map(game).colorAt(5, 5), 0, 1, 0)); // read again, far from the player
        CHECK(game.failed.empty());
    });

    test("the map can be pulled along with the mouse, and the wheel changes how much one sees", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(1);
        CHECK(game.say("map"));
        game.run(0.6);
        auto& input = game.kernel.get<Input>();
        const auto value = [&](std::size_t which) { return std::stoi(game.kernel.get<Interface>().menu()->choices.at(which).value()); };
        const auto [width, height] = game.kernel.get<Platform>().windowSize();
        const double x = width * 0.3, y = height * 0.5; // on the picture, which is at the left
        const int east = value(1), north = value(2);
        for (const std::string button : {"mouse left", "mouse right"}) {
            input.setPointer({x, y});
            game.run(0.05);
            game.kernel.messages().publish(InputPress{button, button, true});
            input.setPointer({x + 40, y});
            game.run(0.05);
            CHECK(value(1) < east - 5 && value(2) == north); // the land goes to the right, so one looks further west
            input.setPointer({x + 40, y + 40});
            game.run(0.05);
            CHECK(value(1) < east - 5 && value(2) > north + 5); // and down, further north
            input.setPointer({x, y});
            game.run(0.05);
            CHECK(std::abs(value(1) - east) <= 1 && std::abs(value(2) - north) <= 1);
            game.kernel.messages().publish(InputPress{button, button, false});
            const int before = value(1);
            input.setPointer({x + 40, y});
            game.run(0.05);
            CHECK(value(1) == before);
        }
        input.setPointer({x, y});
        const int wide = value(0);
        game.kernel.messages().publish(InputPress{"wheel up", "wheel up", true});
        CHECK(value(0) < wide);
        game.kernel.messages().publish(InputPress{"wheel down", "wheel down", true});
        CHECK(value(0) == wide);
        input.setPointer({2, 2}); // beside it, the wheel goes through the list
        game.kernel.messages().publish(InputPress{"wheel down", "wheel down", true});
        CHECK(value(0) == wide && game.kernel.get<Interface>().chosen() > 0);
    });

    test("mistakes in the map say where they are", [] {
        const auto problem = [](const std::string& more) {
            TestFolder files;
            write(files, more);
            try {
                Playing game(files.folder);
            } catch (const std::exception& wrong) {
                return std::string(wrong.what());
            }
            return std::string();
        };
        CHECK(problem("[map]\nsight = 1\n").find("'sight'") != std::string::npos);
        CHECK(problem("[map]\nsizes = far\n").find("'sizes'") != std::string::npos);
        CHECK(problem("[map]\n[landmark hut]\nkinds = castle\n").find("castle") != std::string::npos);
        CHECK(problem("[map]\n[map]\n").find("more than one") != std::string::npos);
    });

    return failures == 0 ? 0 : 1;
}
