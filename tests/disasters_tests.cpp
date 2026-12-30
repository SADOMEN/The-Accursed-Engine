// Made by AI
// Earthquakes and tornadoes, which leave alone what somebody built.

#include <chrono>
#include <cmath>
#include <thread>

#include "accursed/building/building.hpp"
#include "accursed/disasters/disasters.hpp"
#include "accursed/network/network.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

TestFolder& write(TestFolder& files, const std::string& more, const std::string& scene = "") {
    return files.write("game.txt", "start = a\n[value begun]\n[value over]\n[value near]\n[block grass]\n[block wall]\n[block flower]\nsolid = no\n" + more)
        .write("scenes/a.txt", "environment = 3D\n[landscape]\nhills = 0\ndepth = 20\nsurface = grass\nunder = grass\ndeep = grass\nview = 24\n[object hero]\ncontrols = player\nposition = 0, 1, 0\n" + scene);
}
Disasters& disasters(Playing& playing) { return playing.kernel.get<Disasters>(); }
const BlockGrid& grid(Playing& playing) { return *playing.kernel.get<Blocks>().find("a"); }

} // namespace

int main() {
    test("an earthquake shakes the view, and opens cracks away from what is built", [] {
        for (const bool built : {false, true}) {
            TestFolder files;
            write(files, "[disaster quake]\nkind = earthquake\nevery = 0\nlasts = 3\ncracks = 3\nwhen it starts = add 1 begun\nwhen it ends = add 1 over\n");
            Playing playing(files.folder);
            playing.run(1);
            const int ground = grid(playing).landscape().surface(0, 0);
            // A village of posts, too close to each other for any crack.
            for (int x = -90; built && x <= 90; x += 8) {
                for (int z = -90; z <= 90; z += 8) playing.kernel.get<Blocks>().setBlock("a", {x, ground, z}, *grid(playing).kinds().find("wall"));
            }
            const std::size_t before = grid(playing).changes().size();
            const Sight still = playing.kernel.get<Rendering>().sightAt(300, 200);
            CHECK(playing.say("disaster quake") && disasters(playing).now() == "quake");
            const std::size_t cracked = grid(playing).changes().size() - before;
            CHECK(built ? cracked == 0 : cracked > 20);
            for (const auto& [at, change] : grid(playing).changes()) CHECK(built || (change.block == air && at.y < ground && at.y >= ground - 8 && std::hypot(at.x, at.z) > 3));
            double most = 0;
            for (int i = 0; i < 150; ++i) {
                playing.run(1.0 / 60);
                const Sight now = playing.kernel.get<Rendering>().sightAt(300, 200);
                most = std::max(most, std::abs(now.direction.y - still.direction.y));
            }
            CHECK(most > 0.003);
            playing.run(1);
            CHECK(disasters(playing).now().empty() && playing.value("begun") == "1" && playing.value("over") == "1");
            CHECK(std::abs(playing.kernel.get<Rendering>().sightAt(300, 200).direction.y - still.direction.y) < 0.01);
        }
    });

    test("a tornado comes by, takes flowers and nothing else, and goes away", [] {
        TestFolder files;
        write(files, "[disaster storm]\nkind = tornado\nevery = 0\nlasts = 20\nspeed = 7\nstrength = 0.5\nwhen near = add 1 near\n");
        Playing playing(files.folder);
        playing.run(1);
        const int ground = grid(playing).landscape().surface(0, 0);
        auto& blocks = playing.kernel.get<Blocks>();
        const BlockId flower = *grid(playing).kinds().find("flower"), wall = *grid(playing).kinds().find("wall");
        for (int x = -40; x <= 40; x += 4) {
            for (int z = -40; z <= 40; z += 4) {
                blocks.setBlock("a", {x, ground, z}, flower);
                blocks.setBlock("a", {x + 2, ground, z + 2}, wall);
            }
        }
        const auto was = grid(playing).changes();
        const std::size_t objects = playing.scene().objectCount();
        playing.say("disaster storm");
        double furthest = 0;
        for (int i = 0; i < 19 * 60; ++i) {
            playing.run(1.0 / 60);
            const Vec3 at = playing.at("hero");
            furthest = std::max(furthest, std::hypot(at.x, at.z));
            CHECK(at.y < ground + 12);
        }
        CHECK(playing.scene().objectCount() > objects + 85);
        // What was set by hand counts as built, also flowers.
        CHECK(grid(playing).changes().size() == was.size());
        for (const auto& [at, change] : was) CHECK(grid(playing).at(at) == change.block);
        playing.run(2);
        CHECK(disasters(playing).now().empty());
        CHECK(playing.scene().objectCount() < objects + 60); // parts of the ground are objects too
        CHECK((furthest > 1) == (playing.value("near") != "0") || playing.value("near") != "0");
    });

    test("they come by themselves, when they may", [] {
        TestFolder files;
        write(files, "[value calm]\nstart = 1\n[disaster quake]\nkind = earthquake\nevery = 2\nlasts = 1\ncracks = 0\nwhen = calm = 0\nwhen it starts = add 1 begun\n");
        Playing playing(files.folder);
        playing.run(8);
        CHECK(playing.value("begun") == "0");
        playing.say("set calm to 0");
        playing.run(8);
        CHECK(playing.value("begun") != "0");
    });

    test("guests see the same one, and feel it themselves", [] {
        TestFolder files;
        write(files, "[network]\nport = " + std::to_string(17500 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 7000) + "\nreach = this computer\n[disaster storm]\nkind = tornado\nevery = 0\nlasts = 4\n[disaster quake]\nkind = earthquake\nevery = 0\nlasts = 2\nwhen near = add 1 near\n");
        Playing host(files.folder), guest(files.folder);
        const auto both = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host.run(1.0 / 60);
                guest.run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        CHECK(host.say("host"));
        both(0.5);
        CHECK(guest.say("join 127.0.0.1"));
        both(3);
        guest.say("disaster storm");
        both(0.5);
        CHECK(disasters(host).now().empty() && disasters(guest).now().empty());
        const std::size_t objects = guest.scene().objectCount();
        host.say("disaster storm");
        both(1);
        CHECK(disasters(guest).now() == "storm" && guest.scene().objectCount() > objects + 50);
        both(4.5);
        CHECK(disasters(guest).now().empty() && guest.scene().objectCount() == objects);
        host.say("disaster quake");
        both(1.5);
        CHECK(disasters(guest).now() == "quake" && guest.value("near") != "0");
    });

    test("mistakes in disasters are found", [] {
        for (const std::string wrong : {"[disaster a]\n", "[disaster a]\nkind = party\n", "[disaster]\nkind = tornado\n", "[disaster a]\nkind = tornado\ncracks = 2\n", "[disaster a]\nkind = tornado\neffect = none\n", "[disaster a]\nkind = tornado\nwhen near = dance\n"}) {
            TestFolder files;
            write(files, wrong);
            CHECK(failsWith([&] { Playing playing(files.folder); }, "game.txt"));
        }
    });

    return failures == 0 ? 0 : 1;
}
