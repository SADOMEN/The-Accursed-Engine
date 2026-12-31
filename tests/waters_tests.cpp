// Made by AI
// Oceans and rivers: where they are, what holds them, and what stays away from them.

#include <cmath>
#include <map>
#include <set>

#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/creatures/creatures.hpp"
#include "accursed/fluids/fluids.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

TestFolder& write(TestFolder& files, const std::string& waters, const std::string& more = "", const std::string& land = "") {
    std::string biomes;
    for (const std::string climate : {"cold", "cool", "warm", "hot"}) biomes += "[biome " + climate + " land]\nclimate = " + climate + "\nhills = 1\nbumps = 5\n";
    return files.write("models/fish.txt", "[part body]\nsize = 0.5, 0.5, 0.5\n").write("game.txt", "[block grass]\n[block stone]\n[block sand]\n[block mud]\n[block ice]\n[block wood]\n[block kelp]\nsolid = no\n[fluid water]\nwait = 0.05\n").write("structures/hut.txt", "[blocks]\nw = wood\n[layer]\n1 = www\n2 = www\n3 = www\n")
        .write("scenes/a.txt", "environment = 3D\nbiome size = 90\nclimate size = 900\n[landscape]\nseed = 5\nhills = 14\nhill width = 200\ndepth = 60\nsurface = grass\nunder = grass\ndeep = stone\nview = 24\n" + land + "[hollow]\nshape = tunnels\n[hollow cracks]\nshape = cracks\n" + biomes +
            waters + more + "[object hero]\ncontrols = player\nposition = 0, 0, 0\n");
}
const std::string seas = "[biome sea]\nclimate = warm\nsurface = sand\n[biome cold sea]\nclimate = cold\nsurface = mud\n[biome stream]\nclimate = warm\nsurface = mud\n[biome beach]\nclimate = warm\nsurface = sand\nunder = sand\n[biome isle]\nclimate = hot\nsurface = grass\n[biome pool]\nclimate = hot\nsurface = mud\n";
const std::string both = seas + "[waters]\nfluid = water\nice = ice\nlevel = -3\nice below = -4\n[ocean blue]\nbiomes = sea, cold sea\nbeaches = beach\nsize = 500\nshare = 0.35\ndepth = 18\n[river long]\nbiomes = stream\nsize = 300\nwidth = 12\n[lake round]\nbiomes = pool\nshare = 0.3\n[island green]\nbiomes = isle\nsize = 200\nshare = 0.3\naway = 15\n";
const BlockGrid& grid(Playing& playing) { return *playing.kernel.get<Blocks>().find("a"); }

// The world as it is made, one column at a time.
struct Column {
    std::array<BlockId, 64> blocks{}; // from 48 below 0 up
    [[nodiscard]] BlockId at(int y) const { return blocks[static_cast<std::size_t>(y + 48)]; }
};
Column columnAt(const Landscape& land, int x, int z) {
    Column made;
    for (int i = 0; i < 4; ++i) land.column(x, z, -48 + i * chunkSize, std::span<BlockId, chunkSize>(made.blocks.data() + i * chunkSize, chunkSize));
    return made;
}

} // namespace

int main() {
    test("oceans and rivers are full to their level, and nothing around them is open", [] {
        TestFolder files;
        write(files, both);
        Playing playing(files.folder);
        const Landscape& land = grid(playing).landscape();
        const auto& building = playing.kernel.get<WorldBuilding>();
        const BlockKinds& kinds = grid(playing).kinds();
        const auto wet = [&](BlockId id) { return id != air && (!kinds.kind(id).fluid.empty() || kinds.kind(id).name == "ice"); };
        std::map<std::string, int> biomes;
        int isles = 0;
        int frozen = 0, deepest = 0, all = 0;
        for (const auto& [fromX, fromZ] : {std::pair{-900, 300}, {900, 2100}, {-1200, 1500}, {700, -800}, {1500, 1200}, {-2000, -1500}, {300, 2600}}) {
            constexpr int wide = 100;
            std::vector<Column> columns;
            for (int x = -1; x <= wide; ++x) {
                for (int z = -1; z <= wide; ++z) columns.push_back(columnAt(land, fromX + x, fromZ + z));
            }
            const auto column = [&](int x, int z) -> const Column& { return columns[static_cast<std::size_t>((x + 1) * (wide + 2) + z + 1)]; };
            for (int x = 0; x < wide; ++x) {
                for (int z = 0; z < wide; ++z) {
                    const Column& here = column(x, z);
                    const int ground = land.surface(fromX + x, fromZ + z), top = land.top(fromX + x, fromZ + z);
                    ++all;
                    if (top == ground) {
                        CHECK(!wet(here.at(ground)));
                        if (building.biome("a", fromX + x, fromZ + z) == "isle") {
                            ++isles;
                            CHECK(ground > -3);
                        }
                        continue;
                    }
                    CHECK(top == -3 && ground < top);
                    ++biomes[building.biome("a", fromX + x, fromZ + z)];
                    deepest = std::max(deepest, top - ground);
                    frozen += kinds.kind(here.at(top - 1)).name == "ice";
                    for (int y = ground; y < top; ++y) {
                        CHECK(wet(here.at(y)));
                        for (const auto& [dx, dz] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) CHECK(column(x + dx, z + dz).at(y) != air);
                    }
                    CHECK(here.at(ground - 1) != air && here.at(top) == air);
                }
            }
        }
        int water = 0;
        for (const auto& [name, count] : biomes) water += count;
        CHECK(water > all / 10 && water < all * 3 / 4);
        CHECK(biomes.contains("sea") && biomes.contains("cold sea") && biomes.contains("stream") && biomes.contains("pool") && biomes.size() == 4);
        CHECK(isles > 50);
        CHECK(deepest >= 12 && frozen > 0 && frozen < water);
        CHECK(playing.kernel.get<Fluids>().waiting() == 0);
    });

    test("the land is as it was near the start and near older parts of a world", [] {
        TestFolder without;
        write(without, "", "", "version = 1\n");
        const std::string text = "since version = 2\n";
        TestFolder later;
        const std::string first = "[waters]\n";
        write(later, std::string(both).insert(both.find(first) + first.size(), text), "", "version = 2\n");
        BlockPlace sea{0, 0, 0};
        {
            Playing before(without.folder), after(later.folder);
            const Landscape &old = grid(before).landscape(), &now = grid(after).landscape();
            for (int x = -90; x <= 90; x += 9) {
                for (int z = -90; z <= 90; z += 9) CHECK(old.surface(x, z) == now.surface(x, z) && now.top(x, z) == now.surface(x, z));
            }
            for (int x = 400; x < 4000 && sea.x == 0; x += 20) {
                if (now.top(x, 0) - now.surface(x, 0) > 12) sea = {x, 0, 0};
            }
            CHECK(sea.x != 0);
        }
        SaveData state;
        int height = 0;
        {
            Playing playing(without.folder);
            playing.run(0.1);
            playing.scene().place(playing.project().player(), {{static_cast<double>(sea.x), 100, 0}, {}});
            playing.run(0.1);
            height = grid(playing).landscape().surface(sea.x, 0);
            state = playing.project().save();
        }
        Playing playing(later.folder);
        playing.project().restore(state);
        playing.run(0.1);
        const Landscape& land = grid(playing).landscape();
        CHECK(land.surface(sea.x, 0) == height && land.top(sea.x, 0) == height);
        int water = 0;
        for (int x = 0; x < 6000; x += 40) water += land.top(x, 1500) > land.surface(x, 1500);
        CHECK(water > 20);
    });

    test("buildings and trees stay out of the water, and what belongs to its biomes grows in it", [] {
        TestFolder files;
        write(files, both, "[structures huts]\npool = hut\nevery = 40\nchance = 1\n[plant posts]\nblock = wood\nevery = 6\n[plant kelp]\nblock = kelp\nevery = 3\nbiomes = sea, cold sea\nwater from = 5\nwater to = 12\n");
        Playing playing(files.folder);
        const Landscape& land = grid(playing).landscape();
        const auto wood = *grid(playing).kinds().find("wood"), kelp = *grid(playing).kinds().find("kelp");
        int growing = 0, standing = 0;
        for (int x = -1000; x < 1000; x += 5) {
            for (int z = 300; z < 700; z += 5) {
                for (int near = 0; near < 2; ++near) {
                    const Column column = columnAt(land, x + near, z);
                    const int ground = land.surface(x + near, z);
                    const bool under = land.top(x + near, z) > ground;
                    CHECK(!under || column.at(ground) != wood);
                    const int deep = land.top(x + near, z) - ground;
                    CHECK((deep >= 5 && deep <= 12) || column.at(ground) != kelp);
                    growing += column.at(ground) == kelp;
                    standing += column.at(ground) == wood;
                }
            }
        }
        CHECK(growing > 100 && standing > 100);
    });

    test("creatures of the water are in it, and digging at a shore does not wake up the whole sea", [] {
        TestFolder files;
        write(files, both, "[object fish]\nmodel = fish\nstarts = no\nsize = 0.6, 0.6, 0.6\ncontrols = npc\nspeed = 3\nwanders = 15\nswims = yes\n[spawns fish]\npool = fish\nwhere = water\nevery = 0.1\nmost = 5\nnearest = 4\nfurthest = 20\nbiomes = sea, cold sea\n");
        Playing playing(files.folder);
        const Landscape& land = grid(playing).landscape();
        const auto water = *grid(playing).kinds().find("water 8");
        BlockPlace shore{0, 0, 0};
        for (int z = 0; z < 2000 && shore.x == 0; z += 100) {
            for (int x = 300; x < 4000 && shore.x == 0; ++x) {
                if (land.top(x, z) == land.surface(x, z) && land.top(x + 1, z) > land.surface(x + 1, z) && columnAt(land, x + 1, z).at(-4) == water && land.top(x + 60, z) - land.surface(x + 60, z) > 8) shore = {x, land.surface(x, z) - 1, z};
            }
        }
        CHECK(shore.x != 0);
        playing.scene().place(playing.project().player(), {{shore.x + 0.0, shore.y + 2.0, shore.z + 0.0}, {}});
        playing.run(3);
        playing.run(6);
        int fish = 0;
        for (const auto& object : playing.project().objects()) {
            if (object.name.find("fish") == std::string::npos) continue;
            ++fish;
            const Vec3 at = playing.scene().placement(object.id).position;
            CHECK(land.top(blockAt(at).x, blockAt(at).z) > land.surface(blockAt(at).x, blockAt(at).z));
        }
        CHECK(fish > 0);
        playing.kernel.get<Blocks>().setBlock("a", {shore.x, -4, shore.z}, air);
        std::size_t most = 0;
        for (int i = 0; i < 100; ++i) {
            playing.run(0.1);
            most = std::max(most, playing.kernel.get<Fluids>().waiting());
        }
        printf("dug at a shore: %zu waiting at most, %zu at the end, %zu changes\n", most, playing.kernel.get<Fluids>().waiting(), grid(playing).changes().size());
        CHECK(most > 0 && most < 400 && grid(playing).changes().size() < 1500);
    });

    test("mistakes are explained", [] {
        const auto wrong = [](const std::string& waters, const std::string& why) {
            TestFolder files;
            write(files, waters);
            CHECK_FAILS(checkGame(files.folder), why);
        };
        wrong(seas + "[ocean blue]\nbiomes = sea\n", "needs a [waters]");
        wrong(seas + "[waters]\nfluid = water\n[ocean blue]\n", "This needs 'biomes'");
        wrong(seas + "[waters]\nfluid = water\n[ocean blue]\nbiomes = moon\n", "There is no [biome moon]");
        wrong(seas + "[waters]\nlevel = 2\n", "This needs a 'fluid'");
        wrong(seas + "[waters]\nfluid = soup\n[river a]\nbiomes = stream\n", "no block or tile named 'soup'");
        wrong(seas + "[waters]\nfluid = water\n[river a]\nbiomes = stream\nwidth = 1\n", "'width' should be from 3 to 200");
    });

    return failures == 0 ? 0 : 1;
}
