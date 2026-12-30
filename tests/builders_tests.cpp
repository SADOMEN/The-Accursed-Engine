// Made by AI
// Buildings that are put up block by block.

#include <chrono>
#include <cmath>
#include <set>
#include <thread>

#include "accursed/blocks/blocks.hpp"
#include "accursed/builders/builders.hpp"
#include "accursed/building/building.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value built]\n[block stone]\n[block wall]\n[block planks]\n[block step]\n[block tilt]\n[block door]\n[block bed]\n[item deed]\nused up = no\nwhen used = raise hut\n"
    "[room home]\nfurniture = bed, bed\n[building house]\nwalls = wall\nfloor = planks\nstairs = step\nroof stairs = tilt\ndoor = door\nthemes = home\nsmallest = 7\nbiggest = 7\nfloors = 1\n"
    "[builders]\nspeed = 400\nmarker = flag\n[plan hut]\ntitle = Small hut\nbuilding = house\ntakes = deed\nwhen done = add 1 built\n[plan post]\n";
const std::string scene =
    "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 40\n[object hero]\ncontrols = player\nmodel = hero\nposition = 1, 0, 0\n[object flag]\nstarts = no\nsize = 0.2, 1, 0.2\n";

TestFolder& write(TestFolder& files, const std::string& more = "") {
    return files.write("game.txt", rules + more).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n").write("structures/post.txt", "[blocks]\np = wall\n[layer]\n1 = p\n[layer]\n1 = p\n");
}
Builders& builders(Playing& game) { return game.kernel.get<Builders>(); }
std::map<std::string, int> around(Playing& game, const BlockPlace& at, int reach = 8) {
    std::map<std::string, int> found;
    const BlockGrid& grid = *game.kernel.get<Blocks>().find("a");
    for (int x = -reach; x <= reach; ++x) {
        for (int z = -reach; z <= reach; ++z) {
            for (int y = 0; y < 16; ++y) {
                const BlockId block = grid.at({at.x + x, at.y + y, at.z + z});
                if (block != air) ++found[grid.kinds().kind(block).name];
            }
        }
    }
    return found;
}

} // namespace

int main() {
    test("a house is built from the ground up, also after loading a saved game", [] {
        TestFolder files;
        write(files);
        SaveData saved;
        const BlockPlace at{30, 0, 30};
        std::size_t done = 0;
        {
            Playing game(files.folder);
            game.run(0.3);
            CHECK(builders(game).problem("hut", at, 0).empty() && builders(game).begin("hut", at, 0));
            CHECK(builders(game).problem("hut", {33, 0, 30}, 0) == "Something else is being built here" && !builders(game).begin("hut", at, 0));
            game.run(0.25);
            const auto now = builders(game).sites();
            CHECK(now.size() == 1 && now.front().done > 30 && now.front().done < now.front().all);
            auto half = around(game, at);
            CHECK(half["wall"] > 0 && half["tilt"] == 0); // no roof yet
            CHECK(game.value("building site").empty()); // too far to see
            done = now.front().done;
            saved = game.project().save();
        }
        Playing game(files.folder);
        game.project().restore(saved);
        game.run(0.1);
        CHECK(builders(game).sites().size() == 1 && builders(game).sites().front().done >= done);
        game.run(6);
        auto house = around(game, at);
        CHECK(builders(game).sites().empty() && game.value("built") == "1");
        CHECK(house["door"] == 2 && house["bed"] >= 1 && house["wall"] > 60 && house["tilt"] > 30);
        CHECK(builders(game).problem("hut", at, 0) == "Something is in the way here");
        // Its door is to the east.
        const BlockGrid& grid = *game.kernel.get<Blocks>().find("a");
        CHECK(grid.kinds().kind(grid.at({33, 0, 30})).name == "door");
    });

    test("it is in front of the player, costs what the plan takes, and waits for who stands there", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(0.3);
        auto& screen = game.kernel.get<Interface>();
        auto& gameplay = game.kernel.get<Gameplay>();
        game.say("raise hut");
        CHECK(!screen.menu()); // without the deed
        game.say("give 1 deed");
        game.say("use item deed");
        CHECK(screen.menu() && screen.menu()->text.starts_with("9 x ") && gameplay.count("deed") == 1);
        const auto flags = [&] {
            int count = 0;
            for (const auto& one : game.project().objects()) count += one.data->name == "flag" && game.scene().has(one.id);
            return count;
        };
        game.run(0.1);
        CHECK(flags() == 4);
        screen.closeAll();
        game.run(0.2);
        CHECK(flags() == 0 && builders(game).sites().empty() && gameplay.count("deed") == 1);
        game.say("use item deed");
        screen.choose();
        game.run(0.1);
        CHECK(flags() == 0 && builders(game).sites().size() == 1 && gameplay.count("deed") == 0);
        CHECK(game.value("building site").starts_with("Small hut: "));
        // In the way of a wall
        const BlockPlace at = builders(game).sites().front().at;
        const auto stand = [&] {
            Placement here = game.scene().placement(game.project().player());
            here.position = {at.x + 3.0, 1.0, at.z + 2.0};
            game.scene().place(game.project().player(), here);
        };
        for (int i = 0; i < 180; ++i) {
            stand();
            game.run(1.0 / 60);
        }
        CHECK(builders(game).sites().size() == 1 && around(game, at)["tilt"] == 0);
        Placement away = game.scene().placement(game.project().player());
        away.position = {at.x + 25.0, 1.0, static_cast<double>(at.z)};
        game.scene().place(game.project().player(), away);
        game.run(5);
        CHECK(builders(game).sites().empty() && around(game, at)["tilt"] > 30);
        CHECK(builders(game).begin("post", {-30, 0, -30}, 0));
        game.run(0.3);
        CHECK(around(game, {-30, 0, -30})["wall"] == 2);
    });

    test("a guest can have something built, and pays for it", [] {
        TestFolder files;
        write(files, "[network]\nport = " + std::to_string(33500 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 7000) + "\nreach = this computer\n");
        Playing host(files.folder), guest(files.folder);
        const auto run = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host.run(1.0 / 60);
                guest.run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        host.run(0.5);
        CHECK(host.say("host") && guest.say("nickname Ann") && guest.say("join 127.0.0.1"));
        run(3);
        guest.say("give 1 deed");
        guest.say("use item deed");
        guest.kernel.get<Interface>().choose();
        run(0.4);
        CHECK(builders(host).sites().size() == 1 && guest.kernel.get<Gameplay>().count("deed") == 0);
        CHECK(guest.value("building site").starts_with("Small hut: "));
        const BlockPlace at = builders(host).sites().front().at;
        run(6);
        CHECK(builders(host).sites().empty() && guest.value("building site").empty());
        CHECK(around(guest, at)["door"] == 2 && around(guest, at) == around(host, at));
    });

    test("mistakes in the files are named", [] {
        const auto problem = [](const std::string& more) {
            TestFolder files;
            try {
                write(files, more);
                Playing game(files.folder);
            } catch (const std::exception& wrong) {
                return std::string(wrong.what());
            }
            return std::string();
        };
        CHECK(problem("[plan castle]\n").find("no [building castle]") != std::string::npos);
        CHECK(problem("[plan big]\nbuilding = house\ntakes = 5 gold\n").find("There is no [item gold]") != std::string::npos);
        CHECK(problem("[item x]\nwhen used = raise castle\n").find("There is no [plan castle]") != std::string::npos);
        CHECK(problem("[builders]\n").find("more than one [builders]") != std::string::npos);
    });
    return failures == 0 ? 0 : 1;
}
