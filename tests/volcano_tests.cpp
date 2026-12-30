// Made by AI
// Volcanoes: mountains with lava that make the land around them warm, and what happens when they erupt.

#include <cmath>
#include <map>
#include <set>

#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/disasters/disasters.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

TestFolder& write(TestFolder& files, const std::string& volcano, const std::string& more = "", const std::string& land = "") {
    std::string biomes;
    for (const std::string climate : {"cold", "cool", "warm", "hot"}) biomes += "[biome " + climate + " land]\nclimate = " + climate + "\n";
    return files.write("game.txt", "[block grass]\n[block stone]\n[block ash]\n[block glass]\n[fluid lava]\n[value hits]\n[value begun]\n" + more)
        .write("scenes/a.txt", "environment = 3D\nbiome size = 90\nclimate size = 1500\nstart climate = cold\ncore heat = 1000\n[landscape]\nseed = 5\nhills = 6\ndepth = 40\ncore depth = 3\ncore = lava\nsurface = grass\nunder = grass\ndeep = stone\nview = 24\n" + land + "[hollow]\nshape = tunnels\n" + biomes +
            "[biome fire mountain]\nclimate = hot\nsurface = ash\nunder = ash\n" + volcano + "[object hero]\ncontrols = player\nposition = 0, 0, 0\n");
}
const std::string fire = "[volcano peak]\nbiome = fire mountain\nlava = lava\nwall = glass\nevery = 1000\nchance = 1\n";
const BlockGrid& grid(Playing& playing) { return *playing.kernel.get<Blocks>().find("a"); }

} // namespace

int main() {
    test("a volcano has a lake of lava that stays where it is, and the land around it is warmer, one climate after the other", [] {
        TestFolder files, same;
        write(files, fire);
        write(same, "");
        Playing playing(files.folder), without(same.folder);
        playing.run(0.2);
        without.run(0.2);
        const auto& building = playing.kernel.get<WorldBuilding>();
        const auto all = building.volcanoes("a", {0, 0, 0}, 3000);
        CHECK(all.size() > 10 && without.kernel.get<WorldBuilding>().volcanoes("a", {0, 0, 0}, 3000).empty());
        CHECK(all.size() < 45);
        const std::vector<std::string> names{"cold", "cool", "warm", "hot"};
        const auto climate = [&](Playing& in, int x, int z) {
            for (int i = 0; i < 4; ++i) {
                if (in.kernel.get<WorldBuilding>().isIn("a", {x, 0, z}, names[static_cast<std::size_t>(i)])) return i;
            }
            return -1;
        };
        double most = 0;
        for (std::size_t i = 0; i < 6; ++i) {
            const Volcano& one = all[i];
            const Landscape& land = grid(playing).landscape();
            const BlockId lava = grid(playing).at({one.middle.x, one.middle.y - 1, one.middle.z});
            CHECK(!grid(playing).kinds().kind(lava).fluid.empty());
            CHECK(land.surface(one.middle.x, one.middle.z) == one.middle.y);
            // Down to the core, and with solid ground on all sides of the lake.
            for (int y = land.lowest() + 1; y < one.middle.y; ++y) CHECK(grid(playing).at({one.middle.x, y, one.middle.z}) == lava);
            for (int dx = -one.crater - 2; dx <= one.crater + 2; ++dx) {
                for (int dz = -one.crater - 2; dz <= one.crater + 2; ++dz) {
                    for (int y = one.middle.y - 9; y < one.middle.y; ++y) {
                        if (grid(playing).at({one.middle.x + dx, y, one.middle.z + dz}) != lava) continue;
                        for (const auto& [ax, ay, az] : {std::array{1, 0, 0}, {-1, 0, 0}, {0, 0, 1}, {0, 0, -1}, {0, -1, 0}}) CHECK(grid(playing).at({one.middle.x + dx + ax, y + ay, one.middle.z + dz + az}) != air);
                    }
                }
            }
            // High above the land around it, and nowhere steeper than one can see.
            int rim = 0;
            for (int d = -one.crater - 3; d <= one.crater + 3; ++d) rim = std::max(rim, land.surface(one.middle.x + d, one.middle.z));
            CHECK(rim > one.middle.y + 4 && rim > without.kernel.get<Blocks>().find("a")->landscape().surface(one.middle.x, one.middle.z) + 40);
            CHECK(building.biome("a", one.middle.x + one.radius / 2, one.middle.z) == "fire mountain");
            for (int away = one.radius + 20; away < one.warms + 40; away += 5) {
                const BlockPlace at{one.middle.x + away, 200, one.middle.z};
                const double more = building.temperature("a", at) - without.kernel.get<WorldBuilding>().temperature("a", at);
                CHECK(more > -0.01 && building.temperature("a", at) <= 40.01 && (away < one.warms || std::abs(more) < 0.01));
                most = std::max(most, more);
                CHECK(std::abs(climate(playing, at.x, at.z) - climate(playing, at.x + 5, at.z)) <= 1);
            }
            CHECK(land.surface(one.middle.x + one.radius + 1, one.middle.z) == without.kernel.get<Blocks>().find("a")->landscape().surface(one.middle.x + one.radius + 1, one.middle.z));
        }
        CHECK(most > 20);
        // The same seed makes the same ones, and none is where the world starts.
        Playing again(files.folder);
        again.run(0.1);
        const auto twice = again.kernel.get<WorldBuilding>().volcanoes("a", {0, 0, 0}, 3000);
        CHECK(twice.size() == all.size() && twice.front().middle.x == all.front().middle.x && std::hypot(all.front().middle.x, all.front().middle.z) > all.front().warms);
    });

    test("parts of a saved world that are older keep their land, so no volcano comes near them", [] {
        TestFolder old, young;
        write(old, "", "", "version = 1\n");
        std::map<std::string, std::string> saved;
        BlockPlace there;
        {
            TestFolder files;
            write(files, fire + "since version = 2\n", "", "version = 2\n");
            Playing playing(files.folder);
            playing.run(0.1);
            there = playing.kernel.get<WorldBuilding>().volcanoes("a", {0, 0, 0}, 3000).front().middle;
        }
        SaveData state;
        int height = 0;
        {
            Playing playing(old.folder);
            playing.run(0.1);
            playing.scene().place(playing.project().player(), {{there.x + 100.0, 200, static_cast<double>(there.z)}, {}});
            playing.run(0.2);
            playing.kernel.get<Blocks>().setBlock("a", {there.x + 100, 150, there.z}, *grid(playing).kinds().find("stone"));
            height = grid(playing).landscape().surface(there.x, there.z);
            state = playing.project().save();
        }
        write(young, fire + "since version = 2\n", "", "version = 2\n");
        Playing playing(young.folder);
        playing.project().restore(state);
        playing.run(0.2);
        CHECK(grid(playing).landscape().surface(there.x, there.z) == height);
        for (const auto& one : playing.kernel.get<WorldBuilding>().volcanoes("a", {0, 0, 0}, 3000)) CHECK(one.middle.x != there.x || one.middle.z != there.z);
        CHECK(!playing.kernel.get<WorldBuilding>().volcanoes("a", {0, 0, 0}, 3000).empty());
    });

    test("an eruption throws stones that hurt and change nothing, and only where there is a volcano", [] {
        TestFolder files;
        write(files, fire, "[disaster blast]\nkind = eruption\nevery = 0\nlasts = 300\nstones = 20\nstone hits player = add 1 hits\nwhen it starts = add 1 begun\n[disaster short]\nkind = eruption\nevery = 0\nlasts = 1\n");
        Playing playing(files.folder);
        playing.run(0.2);
        const auto near_ = playing.kernel.get<WorldBuilding>().volcanoes("a", {0, 0, 0}, 3000).front();
        const auto stand = [&](int away) {
            const int x = near_.middle.x + away, z = near_.middle.z;
            playing.scene().place(playing.project().player(), {{x + 0.5, grid(playing).landscape().surface(x, z) + 1.0, z + 0.5}, {}});
        };
        stand(1000);
        if (playing.kernel.get<WorldBuilding>().volcanoes("a", {near_.middle.x + 1000, 0, near_.middle.z}, 700).empty()) {
            playing.say("disaster blast");
            CHECK(playing.kernel.get<Disasters>().now().empty() && playing.value("begun") == "0");
        }
        stand(near_.radius / 2);
        playing.run(3); // the land around comes first
        const std::size_t objects = playing.scene().objectCount(), changes = grid(playing).changes().size();
        CHECK(playing.say("disaster blast") && playing.kernel.get<Disasters>().now() == "blast" && playing.value("begun") == "1");
        std::size_t most = 0;
        for (int i = 0; i < 1100 && (i < 40 || playing.value("hits") == "0"); ++i) {
            stand(near_.radius / 2);
            playing.run(0.25);
            most = std::max(most, playing.scene().objectCount());
        }
        CHECK(most > objects + 15);
        CHECK(std::stod(playing.value("hits")) > 0);
        playing.kernel.get<Disasters>().begin("short");
        playing.run(16);
        CHECK(playing.kernel.get<Disasters>().now().empty() && grid(playing).changes().size() == changes);
    });

    return failures == 0 ? 0 : 1;
}
