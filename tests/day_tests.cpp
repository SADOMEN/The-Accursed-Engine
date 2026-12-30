// Made by AI
// Day and night: the time goes on, the light and the sky follow it, and rules can ask what time it is.

#include <cmath>
#include <set>

#include "accursed/commands/commands.hpp"
#include "accursed/day/day.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

TestFolder& write(TestFolder& files, const std::string& day, const std::string& scene = "") {
    return files.write("game.txt", "start = a\n[value dawns]\n[value dusks]\n" + day)
        .write("scenes/a.txt", "environment = 3D\nbackground = #80C0FF\n" + scene + "[object hero]\ncontrols = player\n[object floor]\nposition = 0, -1, 0\nsize = 30, 1, 30\ncolor = #808080\nbody = still\n")
        .write("scenes/b.txt", "environment = 3D\n[object hero]\ncontrols = player\n");
}
Day& day(Playing& game) { return game.kernel.get<Day>(); }
std::string read(Playing& game, const std::string& what) { return game.kernel.get<Commands>().read(what, {}).value_or("nothing"); }
// How bright the picture is, from 0 to 1.
double bright(Playing& game) {
    const Image picture = game.kernel.get<Rendering>().capture();
    double all = 0;
    for (const auto one : picture.pixels) all += static_cast<double>(one);
    return all / static_cast<double>(picture.pixels.size()) / 255;
}

} // namespace

int main() {
    test("the time goes on by itself, and readers tell it", [] {
        TestFolder files;
        write(files, "[day]\nlength = 240\nstarts = 8\n");
        Playing game(files.folder);
        game.run(5);
        CHECK(std::abs(day(game).hours() - 8.5) < 0.05);
        CHECK(read(game, "hour") == "8");
        CHECK(read(game, "time").starts_with("08:"));
        CHECK(read(game, "part of day") == "morning");
        CHECK(read(game, "night") == "no");
        CHECK(read(game, "day number") == "1");
        CHECK(day(game).light() == 1);
    });

    test("nights are dark, and days are light again", [] {
        TestFolder files;
        write(files, "[day]\nstarts = 12\nsun and stars = no\n");
        Playing game(files.folder, {}, true);
        game.run(0.2);
        const double noon = bright(game);
        game.say("sleep until 1");
        game.run(0.2);
        CHECK(read(game, "night") == "yes" && read(game, "day number") == "2");
        CHECK(day(game).light() == 0);
        CHECK(bright(game) < noon * 0.6);
        game.say("sleep until 12");
        game.run(0.2);
        CHECK(std::abs(bright(game) - noon) < 0.03);
        CHECK(read(game, "day number") == "2");
    });

    test("something can happen each morning and each evening", [] {
        TestFolder files;
        write(files, "[day]\nstarts = 12\nwhen morning = add 1 dawns\nwhen evening = add 1 dusks\n");
        Playing game(files.folder);
        game.say("sleep until 20");
        game.run(0.1);
        CHECK(game.value("dusks") == "1" && game.value("dawns") == "0");
        game.say("sleep until 7");
        game.run(0.1);
        CHECK(game.value("dusks") == "1" && game.value("dawns") == "1");
    });

    test("the moon changes from night to night, but not during one", [] {
        TestFolder files;
        write(files, "[day]\nstarts = 20\nmoon days = 4\n");
        Playing game(files.folder);
        std::vector<std::string> seen;
        for (int i = 0; i < 4; ++i) {
            game.say("sleep until 22");
            seen.push_back(read(game, "moon"));
            game.say("sleep until 4");
            CHECK(read(game, "moon") == seen.back());
        }
        CHECK(std::set<std::string>(seen.begin(), seen.end()).size() == 4);
    });

    test("the time is kept in a saved world and from one scene to the next", [] {
        TestFolder files;
        write(files, "[day]\nstarts = 8\n");
        SaveData kept;
        {
            Playing game(files.folder);
            game.say("sleep until 21");
            game.say("go to b");
            game.run(0.2);
            CHECK(read(game, "hour") == "21");
            kept = game.project().save();
        }
        Playing game(files.folder);
        game.project().restore(kept);
        game.run(0.1);
        CHECK(read(game, "hour") == "21");
    });

    test("a game without days stays as it was, and mistakes are told", [] {
        TestFolder files;
        write(files, "");
        Playing game(files.folder);
        game.run(0.2);
        CHECK(!day(game).here() && day(game).light() == 1);
        CHECK(read(game, "hour") == "nothing");
        for (const char* wrong : {"[day]\nlength = 2\n", "[day]\nnight light = 3\n", "[day]\nwhen morning = nonsense\n", "[day]\nsuns = 2\n"}) {
            TestFolder bad;
            write(bad, wrong);
            CHECK(failsWith([&] { Playing none(bad.folder); }, "game.txt"));
        }
    });

    return failures == 0 ? 0 : 1;
}
