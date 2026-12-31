// Made by AI
// Particles, materials, screen looks, pictures with frames, music and ray tests.

#include <array>

#include "accursed/blocks/blocks.hpp"
#include "accursed/audio/audio.hpp"
#include "accursed/effects/effects.hpp"
#include "accursed/music/music.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/rendering/image_file.hpp"
#include "accursed/rendering/rendering.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

using Pixel = std::array<int, 3>;

// The color at a place in the picture, from 0, 0 at the top left to 1, 1.
Pixel at(const Image& image, double x, double y) {
    const auto index = static_cast<std::size_t>(static_cast<int>(y * image.height) * image.width + static_cast<int>(x * image.width)) * 4;
    return {image.pixels.at(index), image.pixels.at(index + 1), image.pixels.at(index + 2)};
}
bool close(const Pixel& a, const Pixel& b, int by = 6) {
    return std::abs(a[0] - b[0]) <= by && std::abs(a[1] - b[1]) <= by && std::abs(a[2] - b[2]) <= by;
}
Image picture(Playing& playing) { return playing.kernel.get<Rendering>().capture(); }

const std::string one = "environment = 2D\nbackground = #000000\n[object thing]\nsize = 4, 4\ncolor = #808080\n";

} // namespace

int main() {
    test("effects appear in bursts, all the time and by a command, and go away", [] {
        TestFolder game;
        game.write("game.txt", "[effect sparks]\ncount = 30\nlife = 0.5\n[effect rain]\neach second = 60\nlife = 1\narea = 10, 0, 0\ndirection = 0, -1\ngravity = 9\n")
            .write("scenes/a.txt", flatScene + "[object torch]\nposition = 4, 2\n[object cloud]\nposition = 0, 5\neffect = rain\nstarts = no\n");
        Playing playing(game.folder);
        auto& effects = playing.kernel.get<Effects>();
        CHECK(effects.count() == 0);
        CHECK(playing.say("effect sparks") && effects.count() == 30);
        playing.run(0.6);
        CHECK(effects.count() == 0);
        playing.say("make cloud");
        playing.run(3);
        CHECK(effects.count() > 50 && effects.count() < 70);
        playing.say("pause");
        const auto before = effects.count();
        playing.run(2);
        CHECK(effects.count() == before);
        playing.say("go on; remove cloud");
        playing.run(1.1);
        CHECK(effects.count() == 0);
        CHECK(!playing.say("effect smoke") && playing.failed.find("no effect named 'smoke'") != std::string::npos);
        for (int i = 0; i < 100; ++i) playing.say("effect sparks");
        CHECK(effects.count() == 2000);
        const auto refused = [&](const std::string& text, const std::string& words) {
            game.write("game.txt", text);
            return failsWith([&] { checkGame(game.folder); }, words);
        };
        CHECK(refused("[effect rain]\nlife = 0\n", "'life' should be"));
        CHECK(refused("[effect other]\n", "There is no [effect rain]"));
        CHECK(refused("[effect rain]\n[effect rain]\n", "already a [effect rain]"));
        CHECK(refused("[effect rain]\n[screen]\ndark edges = 2\n", "'dark edges'"));
    });

    test("specks, materials and the screen's look can be seen", [] {
        TestFolder game;
        game.write("game.txt", "[material red]\ncolor = #FF0000\nglow = yes\n[effect dot]\ncount = 1\nspeed = 0\nsize = 2\nend size = 2\nlife = 5\ncolor = #00FF00\n").write("scenes/a.txt", one);
        Playing playing(game.folder, {}, true);
        playing.run(0.05);
        CHECK(close(at(picture(playing), 0.5, 0.5), {128, 128, 128}));
        const auto id = playing.project().find("thing")->id;
        playing.kernel.get<Rendering>().setMaterial("a", id, {.tint = {1, 0, 0}});
        CHECK(close(at(picture(playing), 0.5, 0.5), {128, 0, 0}));
        playing.kernel.get<Effects>().burst("dot", {0, 0, 0});
        playing.run(0.05);
        CHECK(close(at(picture(playing), 0.5, 0.5), {0, 255, 0}));
        CHECK(playing.say("fade out 0.2"));
        playing.run(0.1);
        CHECK(close(at(picture(playing), 0.5, 0.5), {0, 128, 0}, 24));
        playing.run(0.2);
        CHECK(close(at(picture(playing), 0.5, 0.5), {0, 0, 0}));
        playing.say("fade in 0");
        playing.run(0.05);
        CHECK(close(at(picture(playing), 0.5, 0.5), {0, 255, 0}));

        game.write("scenes/a.txt", one + "material = red\n[screen]\nbrightness = 0.5\ndark edges = 1\n");
        playing.run(0.6);
        CHECK(playing.project().problem().empty());
        CHECK(close(at(picture(playing), 0.5, 0.5), {64, 0, 0}));
        game.write("scenes/a.txt", one + "material = red\n[screen]\ncolorful = 0\n");
        playing.run(0.6);
        const Pixel gray = at(picture(playing), 0.5, 0.5);
        CHECK(gray[0] == gray[1] && gray[1] == gray[2] && gray[0] > 20);
    });

    test("everything has the color of the water that the camera is in", [] {
        TestFolder game;
        game.write("game.txt", "[block stone]\n[fluid water]\n[block water]\ncolor = #0000FF\n");
        game.write("scenes/a.txt", "environment = 3D\nbackground = #C0C0C0\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n");
        Playing playing(game.folder, {}, true);
        playing.run(0.2);
        const Pixel before = at(picture(playing), 0.5, 0.05);
        auto& blocks = playing.kernel.get<Blocks>();
        const BlockPlace eye = blockAt(playing.kernel.get<Rendering>().sightAt(0, 0).from);
        blocks.setBlock("a", eye, *blocks.find("a")->kinds().find("water 8"));
        playing.run(1.0 / 60);
        const Pixel in = at(picture(playing), 0.5, 0.05);
        CHECK(in[0] < before[0] * 3 / 4 && in[1] < before[1] * 3 / 4 && in[2] > in[0] * 3 / 2);
        blocks.setBlock("a", eye, air);
        for (int y = 0; y < 12; ++y) {
            for (int x = -8; x <= 8; ++x) {
                for (int z = -8; z <= 8; ++z) blocks.setBlock("a", {eye.x + x, y, eye.z + z}, air);
            }
        }
        playing.run(1.0 / 60);
        CHECK(close(at(picture(playing), 0.5, 0.05), before));
    });

    test("shiny things mirror the light", [] {
        TestFolder game;
        const std::string scene = "environment = 3D\nbackground = #000000\ndaylight from = 0, 1, 1\nlook at = 0, 1, 0\n[object thing]\nsize = 6, 1, 6\ncolor = #333333\nposition = 0, 0, 0\n";
        game.write("game.txt", "[material wet]\nshine = 1\n").write("scenes/a.txt", scene);
        Playing playing(game.folder, {}, true);
        const auto brightest = [&] {
            const Image image = picture(playing);
            int most = 0;
            for (std::size_t i = 0; i < image.pixels.size(); i += 4) most = std::max<int>(most, image.pixels[i]);
            return most;
        };
        playing.run(0.05);
        const int dull = brightest();
        game.write("scenes/a.txt", scene + "material = wet\n");
        playing.run(0.6);
        CHECK(playing.project().problem().empty());
        CHECK(dull < 80 && brightest() > dull + 60);
    });

    test("pictures have holes, frames, and turn around when they walk back", [] {
        TestFolder game;
        // Two frames of 2 by 2 pixels: red and clear next to each other, then blue and clear.
        Image sheet{4, 2, std::vector<std::uint8_t>(32)};
        for (std::size_t y = 0; y < 2; ++y) {
            sheet.pixels[y * 16] = 255;
            sheet.pixels[y * 16 + 3] = 255;
            sheet.pixels[y * 16 + 10] = 255;
            sheet.pixels[y * 16 + 11] = 255;
        }
        std::filesystem::create_directories(game.folder / "pictures");
        writeImage(sheet, game.folder / "pictures" / "hero.png");
        const std::string scene = "environment = 2D\nbackground = #000000\n[object floor]\nposition = 0, -1\nsize = 60, 1\nbody = still\n[object hero]\ncontrols = player\nposition = 0, 1\nsize = 3, 3\npicture = hero.png\nframes = 2\nstand frames = 1\nwalk frames = 2\n";
        game.write("game.txt", "").write("scenes/a.txt", scene);
        Playing playing(game.folder, {}, true);
        playing.run(0.3);
        // The hero is in the middle of the picture.
        const auto sides = [&] {
            const Image image = picture(playing);
            return std::pair{at(image, 0.47, 0.5), at(image, 0.53, 0.5)};
        };
        CHECK(close(sides().first, {255, 0, 0}) && close(sides().second, {0, 0, 0}));
        playing.key("d", true);
        playing.run(0.2);
        CHECK(close(sides().first, {0, 0, 255}) && close(sides().second, {0, 0, 0}));
        playing.key("d", false);
        playing.key("a", true);
        playing.run(0.2);
        CHECK(close(sides().first, {0, 0, 0}) && close(sides().second, {0, 0, 255}));
        const auto refused = [&](const std::string& line, const std::string& words) {
            game.write("scenes/a.txt", scene + line);
            return failsWith([&] { checkGame(game.folder); }, words);
        };
        CHECK(refused("jump frames = 2 - 5\n", "from 1 to 2"));
        CHECK(refused("[object b]\npicture = none.png\n", "no file named pictures/none.png"));
        CHECK(refused("[object b]\nframes = 2\n", "needs a 'picture'"));
    });

    test("music goes on through scenes, and slowly changes", [] {
        TestFolder game;
        const std::string sounds = "[sound calm]\ngroup = music\n[sound wild]\ngroup = music\nloudness = 0.5\n[sound bell]\neverywhere = yes\n";
        game.write("game.txt", "start = a\n" + sounds).write("scenes/a.txt", "music = calm\n" + flatScene).write("scenes/b.txt", flatScene).write("scenes/c.txt", "music = wild\n" + flatScene);
        Playing playing(game.folder);
        auto& audio = playing.kernel.get<Audio>();
        auto& music = playing.kernel.get<Music>();
        const auto loudness = [&](const std::string& name) {
            for (const auto& heard : audio.heard()) {
                if (heard.sound == name) return heard.loudness;
            }
            return -1.0;
        };
        playing.run(2);
        CHECK(music.playing() == "calm" && loudness("calm") == 1);
        playing.say("go to b");
        playing.run(0.5);
        CHECK(loudness("calm") == 1);
        playing.say("go to c");
        playing.run(0.75);
        CHECK(loudness("calm") > 0.3 && loudness("calm") < 0.7 && loudness("wild") > 0.3 && loudness("wild") < 0.7);
        playing.run(1);
        CHECK(loudness("calm") == -1 && loudness("wild") == 1);
        CHECK(playing.say("loudness music 0.25") && audio.groupLoudness("music") == 0.25 && audio.groupLoudness("sounds") == 1);
        CHECK(!playing.say("loudness music 2") && !playing.say("music nothing"));
        audio.playAt("bell", "c", {150, 0, 0});
        playing.run(0.1);
        CHECK(loudness("bell") == 1);
        playing.say("stop music");
        playing.run(2);
        CHECK(loudness("wild") == -1 && music.playing().empty());
        game.write("scenes/a.txt", "music = loud\n" + flatScene);
        CHECK(failsWith([&] { checkGame(game.folder); }, "no [sound loud]"));
    });

    test("a line finds the first thing in its way", [] {
        TestFolder game;
        game.write("game.txt", "").write("scenes/a.txt", "environment = 3D\n[object floor]\nposition = 0, -1, 0\nsize = 60, 1, 60\nbody = still\n[object wall]\nposition = 5, 1, 0\nsize = 1, 4, 4\nbody = still\n[object pickup]\nposition = 3, 1, 0\nbody = sensor\n[object hero]\ncontrols = player\n");
        Playing playing(game.folder);
        const auto& physics = playing.kernel.get<Physics>();
        const auto id = [&](const std::string& name) { return playing.project().find(name)->id; };
        const auto hit = physics.firstHit("a", {0, 1, 0}, {2, 0, 0}, 100, id("hero"));
        CHECK(hit && hit->object == id("wall") && std::abs(hit->distance - 4.5) < 1e-9 && hit->facing == (Vec3{-1, 0, 0}));
        CHECK(!physics.firstHit("a", {0, 1, 0}, {1, 0, 0}, 4, id("hero")));
        const auto down = physics.firstHit("a", {0, 5, 0}, {0, -1, 0}, 100);
        CHECK(down && down->object == id("hero") && down->facing.y == 1);
        CHECK(!physics.firstHit("a", {0, 5, 0}, {0, 1, 0}, 100));
        const auto inside = physics.bodiesIn("a", {2, 0, -1}, {6, 2, 1});
        CHECK(inside.size() == 2);
        CHECK_FAILS((void)physics.firstHit("a", {}, {}, 1), "needs a direction");

        game.write("scenes/a.txt", "environment = 3D\n[landscape]\nkind = flat\nblocks = stone\n[block stone]\ncolor = gray\n[object hero]\ncontrols = player\n");
        CHECK(playing.project().problem().empty());
    });

    return failures == 0 ? 0 : 1;
}
