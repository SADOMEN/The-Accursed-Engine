// Made by AI
// How NPCs think and find their way, and what grows in landscapes.

#include <array>
#include <deque>
#include <map>
#include <set>

#include "accursed/ai/ai.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/building/building.hpp"
#include "accursed/rendering/rendering.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string flatGround = "environment = 3D\n[object floor]\nposition = 0, -1, 0\nsize = 80, 1, 80\nbody = still\n";
const std::string ground = "environment = 3D\n[block grass]\ncolor = green\n[block sand]\ncolor = yellow\n[block wood]\ncolor = brown\n[landscape]\nsurface = grass\nhills = 0\ncaves = no\n[object hero]\ncontrols = player\n";

double apart(Playing& playing, const std::string& a, const std::string& b) {
    const Vec3 x = playing.at(a), y = playing.at(b);
    return std::hypot(x.x - y.x, x.z - y.z);
}

// How many blocks of a kind stand on the ground around the middle.
int counted(Playing& playing, const std::string& name, int y) {
    const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
    const BlockId wanted = *grid.kinds().find(name);
    int count = 0;
    for (int x = -40; x < 40; ++x) {
        for (int z = -40; z < 40; ++z) count += grid.at({x, y, z}) == wanted;
    }
    return count;
}

} // namespace

void startsWell() {
    test("worlds can start in a climate that is good to start in", [] {
        for (int seed = 1; seed <= 12; ++seed) {
            TestFolder game;
            std::string biomes;
            for (const std::string climate : {"cold", "cool", "warm", "hot"}) biomes += "[biome " + climate + " land]\nclimate = " + climate + "\nsurface = stone\n";
            game.write("game.txt", "[block stone]\n").write("scenes/a.txt", "environment = 3D\nstart climate = warm\n[landscape]\nseed = " + std::to_string(seed) + "\nhills = 10\ndepth = 8\nsurface = stone\nunder = stone\ndeep = stone\nview = 16\n" + biomes + "[object hero]\ncontrols = player\nposition = 0, 0, 0\n");
            Playing playing(game.folder);
            playing.run(0.1);
            CHECK(playing.value("biome") == "warm land");
        }
    });
}

// Land of its own for each biome, and what lies on it.
void landOfBiomes() {
    test("biomes have mountains, plains and steps, and go over into each other", [] {
        TestFolder game;
        game.write("game.txt", "[block stone]\n[block grass]\n[block snow]\n[block marsh]\n[fluid water]\n")
            .write("scenes/a.txt", "environment = 3D\nbiome size = 60\nsnow = snow\nsnow below = 0\n[landscape]\nseed = 4\nhills = 12\nhill width = 60\ndepth = 20\nsurface = stone\nunder = stone\ndeep = stone\nview = 16\n"
                "[biome alps]\nheight = 20\npeaks = 60\npeak width = 50\n[biome fen]\nsurface = marsh\nhills = 0\npond = water\npond share = 0.5\ngroups = wet, low\n[biome mesa]\nsurface = grass\nheight = 14\nsteps = 7\n"
                "[plant reeds]\nblock = grass\nevery = 4\nbiomes = wet\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n");
        Playing playing(game.folder);
        playing.run(0.1);
        const auto& building = playing.kernel.get<WorldBuilding>();
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        const Landscape& land = grid.landscape();
        const auto id = [&](const std::string& name) { return *grid.kinds().find(name); };
        std::map<std::string, std::vector<int>> heights;
        int steepest = 0, water = 0, reeds = 0, snow = 0;
        for (int x = -300; x < 300; x += 3) {
            for (int z = -300; z < 300; z += 3) {
                const int top = land.surface(x, z);
                heights[building.biome("a", x, z)].push_back(top);
                steepest = std::max(steepest, std::abs(land.surface(x + 1, z) - top));
                CHECK(top <= land.highest() && top > land.lowest());
                const BlockId soil = building.natural("a", {x, top - 1, z});
                CHECK(soil != air);
                if (soil == id("snow")) {
                    ++snow;
                    CHECK(building.temperature("a", {x, top, z}) < 3);
                }
                if (building.natural("a", {x, top, z}) == id("grass")) {
                    ++reeds;
                    CHECK(building.isIn("a", {x, top, z}, "wet") && soil != id("water 8"));
                }
                if (soil != id("water 8")) continue;
                ++water;
                // It has ground on all sides, and does not run away.
                for (const auto& [dx, dz] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) CHECK(building.natural("a", {x + dx, top - 1, z + dz}) != air);
                CHECK(building.natural("a", {x, top - 2, z}) != air);
            }
        }
        const auto middle = [&](const std::string& name) { auto all = heights[name]; std::nth_element(all.begin(), all.begin() + static_cast<std::ptrdiff_t>(all.size() / 2), all.end()); return all[all.size() / 2]; };
        CHECK(heights.size() == 3 && middle("alps") > 35 && std::abs(middle("fen")) < 8 && middle("mesa") > 8 && middle("mesa") < 22);
        CHECK(steepest < 9 && water > 100 && reeds > 100);
        CHECK(!building.isIn("a", {0, 5, 0}, "nowhere"));
    });
    test("caves have shapes, and parts of their own with a floor, ponds and things that hang", [] {
        TestFolder game;
        const std::string world = "environment = 3D\ncave size = 40\ncave height = 30\ncave share = 1\n[landscape]\nseed = 3\nhills = 4\ndepth = 80\nsurface = grass\nunder = dirt\ndeep = stone\ncore = lava\ncore depth = 3\nview = 16\n";
        const std::string kinds = "[hollow tunnels]\nwide = 6\n[hollow big ones]\nshape = halls\nshare = 0.12\n[hollow gorge]\nshape = cracks\n[hollow holes]\nshape = shafts\nsize = 50\nshare = 0.8\n";
        const std::string inside = "[cave wet]\nto = 45\nfloor = moss\nceiling = roots\npond = water\npond share = 0.5\nhangs = vine\nhangs chance = 0.4\ngroups = green\n[cave glowing]\nfrom = 45\nfloor = crystal\nwalls = crystal\ngrows = shard\ngrows chance = 0.3\nbig = pillar\nbig every = 6\nbig chance = 1\n";
        game.write("game.txt", "[block grass]\n[block dirt]\n[block stone]\n[block lava]\n[block moss]\n[block roots]\n[block vine]\n[block crystal]\n[block shard]\n[block post]\n[fluid water]\n")
            .write("structures/pillar.txt", "[blocks]\np = post\n[layer]\n1 = .p.\n2 = ppp\n3 = .p.\n[layer]\n1 = ...\n2 = .p.\n3 = ...\n")
            .write("scenes/a.txt", world + kinds + inside + "[object hero]\ncontrols = player\nposition = 0, 0, 0\n");
        Playing playing(game.folder);
        playing.run(0.1);
        const auto& building = playing.kernel.get<WorldBuilding>();
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        const Landscape& land = grid.landscape();
        std::map<std::string, int> found;
        int open = 0, all = 0, holes = 0, wrong = 0;
        for (int cx = 3; cx < 9; ++cx) {
            for (int cz = 3; cz < 9; ++cz) {
                for (int i = 0; i < chunkSize * chunkSize; ++i) {
                    const int x = cx * chunkSize + i / chunkSize, z = cz * chunkSize + i % chunkSize, top = land.surface(x, z);
                    std::vector<BlockId> column;
                    for (int y = land.lowest(); y < top; y += chunkSize) {
                        std::array<BlockId, chunkSize> part{};
                        land.column(x, z, y, part);
                        column.insert(column.end(), part.begin(), part.end());
                    }
                    CHECK(column.front() != air);
                    for (int n = 4; n < top - land.lowest(); ++n) {
                        const BlockId block = column[static_cast<std::size_t>(n)], below = column[static_cast<std::size_t>(n - 1)];
                        const std::string name = block == air ? "" : grid.kinds().kind(block).name;
                        ++all;
                        open += block == air;
                        ++found[name];
                        if (name == "water 8") wrong += below == air;
                        // Moss is a floor, so there is never ground on it.
                        if (name == "moss") wrong += column[static_cast<std::size_t>(n + 1)] == *grid.kinds().find("stone");
                        const int y = land.lowest() + n;
                        if (name == "moss" || name == "vine" || name == "shard") wrong += building.cave("a", {x, y, z}) != (name == "shard" ? "glowing" : "wet");
                    }
                    holes += column[static_cast<std::size_t>(top - 1 - land.lowest())] == air;
                }
            }
        }
        CHECK(wrong == 0);
        CHECK(open > all / 40 && open < all / 3 && holes > 30);
        for (const std::string name : {"moss", "roots", "vine", "crystal", "shard", "post", "water 8"}) CHECK(found[name] > 20);
        CHECK(building.isIn("a", {200, -10, 200}, "green") || building.cave("a", {200, -10, 200}) == "glowing");
        CHECK(building.cave("a", {200, 50, 200}).empty());
        CHECK(building.isIn("a", {200, 50, 200}, "green") == false);
        // The same place is the same, whichever part of it is asked for first.
        for (int n = 0; n < 300; ++n) {
            const BlockPlace at{60 + n % 50, land.lowest() + 5 + n % 70, 70 + n / 10};
            CHECK(building.natural("a", at) == grid.at(at));
        }
    });
}

void rareCaves() {
    test("a cave with a share is rarer, and others take its place", [] {
        const auto count = [](const std::string& share) {
            TestFolder game;
            game.write("game.txt", "[block stone]\n").write("scenes/a.txt", "environment = 3D\ncave size = 20\ncave height = 30\ncave share = 1\n[landscape]\nseed = 3\ndepth = 80\nsurface = stone\nunder = stone\ndeep = stone\nview = 16\n[hollow tunnels]\n[cave usual]\n[cave other]\n[cave odd]\n" + share + "[object hero]\ncontrols = player\nposition = 0, 0, 0\n");
            Playing playing(game.folder);
            const auto& building = playing.kernel.get<WorldBuilding>();
            std::map<std::string, int> found;
            for (int x = 0; x < 1200; x += 20) {
                for (int z = 0; z < 1200; z += 20) ++found[building.cave("a", {x, -40, z})];
            }
            return found;
        };
        auto same = count(""), rare = count("share = 0.25\n"), never = count("share = 0\n");
        std::cout << "    " << same["odd"] << " places, and " << rare["odd"] << " when it is rare\n";
        CHECK(same["odd"] > 1000 && same["odd"] < 1400);
        CHECK(rare["odd"] > 200 && rare["odd"] < 400);
        CHECK(never["odd"] == 0 && never[""] == 0 && never["usual"] + never["other"] == 3600);
    });
}

void waysIn() {
    test("slopes go down from the surface, and can be walked", [] {
        TestFolder game;
        game.write("game.txt", "[block stone]\n").write("scenes/a.txt", "environment = 3D\n[landscape]\nseed = 5\nhills = 8\ndepth = 60\nsurface = stone\nunder = stone\ndeep = stone\nview = 16\n[hollow way in]\nshape = slopes\nsize = 80\nshare = 1\nto = 30\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n");
        Playing playing(game.folder);
        const auto& building = playing.kernel.get<WorldBuilding>();
        const Landscape& land = playing.kernel.get<Blocks>().find("a")->landscape();
        const auto open = [&](int x, int y, int z) { return y >= land.surface(x, z) || building.natural("a", {x, y, z}) == air; };
        const auto stands = [&](int x, int y, int z) { return open(x, y, z) && open(x, y + 1, z) && !open(x, y - 1, z); };
        // From everywhere on the surface where there is a way down, one step at a time.
        std::set<BlockPlace> been;
        std::deque<BlockPlace> next;
        for (int x = 60; x < 380; ++x) {
            for (int z = 60; z < 380; ++z) next.push_back({x, land.surface(x, z), z});
        }
        int deep = 0;
        while (!next.empty()) {
            const BlockPlace at = next.front();
            next.pop_front();
            deep += land.surface(at.x, at.z) - at.y > 22;
            for (const auto& [dx, dz] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                for (const int dy : {0, -1, 1}) {
                    const BlockPlace to{at.x + dx, at.y + dy, at.z + dz};
                    if (to.y < land.surface(to.x, to.z) && stands(to.x, to.y, to.z) && been.insert(to).second) next.push_back(to);
                }
            }
        }
        CHECK(deep > 200);
    });
}

void swimming() {
    test("players and creatures swim in fluids, and get out of them again", [] {
        TestFolder game;
        // A pond of 5 x 5 and 3 deep, with rock around it.
        std::string pond = "[blocks]\nw = water 8\n";
        for (int y = 0; y < 3; ++y) pond += "[layer]\n1 = wwwww\n2 = wwwww\n3 = wwwww\n4 = wwwww\n5 = wwwww\n";
        game.write("game.txt", "[block stone]\n[fluid water]\n").write("structures/pond.txt", pond).write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nhills = 0\ndepth = 20\nsurface = stone\nunder = stone\ndeep = stone\ncaves = no\nview = 32\n[structure pond]\nat = 0, 0, 0\nsink = 3\n[object hero]\ncontrols = player\nposition = 0, 1, 0\njump = 8\n"
                "[object cow]\ncontrols = npc\nmodel = npc/a\nposition = 1, 1, 1\nspeed = 3\njump = 8\n");
        Playing playing(game.folder);
        playing.run(1);
        const double sunk = playing.at("hero").y;
        CHECK(sunk < 0 && sunk > -2.6); // it takes a while to get to the bottom
        playing.run(2);
        CHECK(playing.at("hero").y < -2);
        CHECK(playing.at("cow").y > -1); // it floats
        playing.key("space", true);
        playing.run(1.5);
        CHECK(playing.at("hero").y > -0.8);
        playing.key("d", true);
        playing.run(2.5);
        playing.key("space", false);
        playing.run(1);
        playing.key("d", false);
        CHECK(playing.at("hero").x > 3 && playing.at("hero").y > 0.3);
    });
}

void climbsOut() {
    test("animals get out of water by themselves, also over an edge of a block", [] {
        for (const int edge : {0, 1}) {
            TestFolder game;
            // 7 x 7 and 3 deep, with the ground up to a block higher than the water.
            std::string pond = "[blocks]\nw = water 8\n";
            for (int y = 0; y < 3; ++y) pond += "[layer]\n1 = wwwwwww\n2 = wwwwwww\n3 = wwwwwww\n4 = wwwwwww\n5 = wwwwwww\n6 = wwwwwww\n7 = wwwwwww\n";
            if (edge == 1) pond += "[layer]\n1 = _______\n2 = _______\n3 = _______\n4 = _______\n5 = _______\n6 = _______\n7 = _______\n";
            game.write("game.txt", "[block stone]\n[fluid water]\n").write("structures/pond.txt", pond).write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n").write("models/npc/b.txt", "[part body]\nsize = 1.4, 1.7, 1.4\nposition = 0, 0.85, 0\n")
                .write("scenes/a.txt", "environment = 3D\n[landscape]\nhills = 0\ndepth = 20\nsurface = stone\nunder = stone\ndeep = stone\ncaves = no\nview = 32\n[structure pond]\nat = 0, 0, 0\nsink = " + std::to_string(3 + edge) + "\n[object hero]\ncontrols = player\nposition = 20, 1, 0\n"
                    "[object deer]\ncontrols = npc\nmodel = npc/a\nposition = 1, 1, 1\nspeed = 3\njump = 7\nwanders = 3\n[object horse]\ncontrols = npc\nmodel = npc/b\nposition = -1, 1, -1\nspeed = 4\njump = 9\nwanders = 3\n");
            Playing playing(game.folder);
            playing.run(0.5);
            const auto isOut = [&](const char* name) { const Vec3 at = playing.at(name); return at.y > 0.3 && std::max(std::abs(at.x), std::abs(at.z)) > 3; };
            bool deer = false, horse = false;
            for (int i = 0; i < 40 && !(deer && horse); ++i) {
                playing.run(0.25);
                deer = deer || isOut("deer");
                horse = horse || isOut("horse");
            }
            CHECK(deer);
            CHECK(horse);
        }
    });
}

void darkCaves() {
    test("far below the ground there is another background than the sky", [] {
        TestFolder game;
        game.write("game.txt", "[block stone]\n").write("scenes/a.txt", "environment = 3D\nbackground = #0000FF\ncave background = #00FF00\ngravity = 0, 0, 0\nfall limit = -1000\n[landscape]\nhills = 0\ndepth = 20\nsurface = stone\nunder = stone\ndeep = stone\ncaves = no\nview = 16\n[object hero]\ncontrols = player\nposition = 0, 6, 0\n");
        Playing playing(game.folder, {}, true);
        const auto corner = [&](double y) {
            for (int i = 0; i < 20; ++i) {
                auto place = playing.scene().placement(playing.project().player());
                place.position.y = y;
                playing.scene().place(playing.project().player(), place);
                playing.run(1.0 / 60);
            }
            const Image picture = playing.kernel.get<Rendering>().capture();
            return std::array<int, 3>{picture.pixels[0], picture.pixels[1], picture.pixels[2]};
        };
        CHECK(corner(30) == (std::array<int, 3>{0, 0, 255}));
        CHECK(corner(-200) == (std::array<int, 3>{0, 255, 0}));
    });
}

int main() {
    startsWell();
    rareCaves();
    waysIn();
    swimming();
    climbsOut();
    darkCaves();
    landOfBiomes();
    test("paths go around walls, up steps and never through gaps that are too small", [] {
        Kernel kernel;
        kernel.add(makeAi());
        kernel.start();
        const auto& ai = kernel.get<Ai>();
        // A floor at 0, and a wall along z at x = 3 with a hole at z = 6.
        const auto overlap = [](double a, double b, double c, double d) { return a < d && c < b; };
        bool hole = true;
        PathAsk ask{.from = {0, 1, 0}, .to = {6, 1, 0}, .size = {0.8, 2, 0.8}};
        ask.solid = [&](const Vec3& low, const Vec3& high) {
            if (low.y < 0 && low.x > -20 && high.x < 20 && low.z > -20 && high.z < 20) return true;
            const bool inHole = hole && low.z > 5.4 && high.z < 6.6;
            return overlap(low.x, high.x, 2.5, 3.5) && overlap(low.y, high.y, 0, 3) && !inHole;
        };
        const auto path = ai.findPath(ask);
        CHECK(!path.empty() && path.back() == ask.to);
        double furthest = 0;
        for (const auto& place : path) furthest = std::max(furthest, place.z);
        CHECK(furthest > 5 && furthest < 8);
        hole = false;
        CHECK(ai.findPath(ask).size() < 500 && (ai.findPath(ask).empty() || ai.findPath(ask).back().x == 6));
        // One step of a meter can be jumped on, but only by someone who jumps.
        ask.solid = [](const Vec3& low, const Vec3& high) { return low.y < 0 || (high.x > 2.5 && low.y < 1); };
        ask.to = {6, 2, 0};
        CHECK(!ai.findPath(ask).empty());
        ask.jumps = false;
        CHECK(ai.findPath(ask).empty());
    });

    test("each mind does something else", [] {
        TestFolder game;
        const auto scene = [&](const std::string& settings) {
            game.write("scenes/a.txt", flatGround + "[object hero]\ncontrols = player\n[object npc]\ncontrols = npc\nmodel = npc/a\nposition = 6, 0.6, 0\n" + settings);
        };
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 2, 0.8\nposition = 0, 1, 0\n").write("game.txt", "");
        scene("mind = follower\n");
        {
            Playing playing(game.folder);
            playing.run(4);
            CHECK(apart(playing, "hero", "npc") < 4);
        }
        scene("mind = coward\nchases = 8\n");
        {
            Playing playing(game.folder);
            playing.run(3);
            CHECK(apart(playing, "hero", "npc") > 7.5);
        }
        scene("mind = guard\nchases = 3\n");
        {
            Playing playing(game.folder);
            playing.run(2);
            CHECK(std::abs(playing.at("npc").x - 6) < 0.6);
        }
        scene("mind = wizard\n");
        CHECK(failsWith([&] { checkGame(game.folder); }, "There is no mind named 'wizard'"));
    });

    test("a mind from a mod can be used by its name", [] {
        struct Mod final : Module {
            struct East final : Mind {
                Thought think(const MindView& view) override { return {Vec3{view.position.x + 5, 0, view.position.z}, 1, false}; }
            };
            ModuleInfo info() const override { return {"east", {1, 0}, {}, {{"ai", {1, 0}}}}; }
            void start(Kernel& kernel) override { kernel.get<Ai>().minds().add("east", [] { return std::make_unique<East>(); }); }
        };
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 2, 0.8\nposition = 0, 1, 0\n").write("game.txt", "").write("scenes/a.txt", flatGround + "[object npc]\ncontrols = npc\nmodel = npc/a\nposition = 0, 0.6, 0\nspeed = 4\nmind = east\n");
        Playing playing(game.folder, {}, false, [](Kernel& kernel) { kernel.add(std::make_unique<Mod>()); });
        playing.run(2);
        CHECK(playing.at("npc").x > 6 && std::abs(playing.at("npc").z) < 0.1);
    });

    test("hunters walk around a wall, need to see when told so, and call their group", [] {
        TestFolder game;
        const std::string wall = "[object wall]\nposition = 5, 1, 0\nsize = 1, 5, 12\nbody = still\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 2, 0.8\nposition = 0, 1, 0\n").write("game.txt", "").write("scenes/a.txt", flatGround + wall + "[object npc]\ncontrols = npc\nmodel = npc/a\nposition = 9, 0.6, 0\nchases = 15\nspeed = 5\n");
        {
            Playing playing(game.folder);
            playing.run(8);
            CHECK(apart(playing, "hero", "npc") < 1.6);
        }
        game.write("scenes/a.txt", flatGround + wall + "[object npc]\ncontrols = npc\nmodel = npc/a\nposition = 9, 0.6, 0\nchases = 15\nneeds to see = yes\nspeed = 5\n");
        {
            Playing playing(game.folder);
            playing.run(4);
            CHECK(playing.at("npc").x > 8);
        }
        // The far one only knows about the player because the near one is of its group.
        const auto group = [&](const std::string& second) {
            game.write("scenes/a.txt", flatGround + "[object hero]\ncontrols = player\n[object near one]\ncontrols = npc\nmodel = npc/a\nposition = 6, 0.6, 0\nchases = 8\ngroup = wolves\n[object far one]\ncontrols = npc\nmodel = npc/a\nposition = 16, 0.6, 0\nchases = 8\n" + second);
            Playing playing(game.folder);
            playing.run(4);
            return apart(playing, "hero", "far one");
        };
        CHECK(group("group = wolves\n") < 5);
        CHECK(group("group = sheep\n") > 12);
    });

    test("plants and structures grow at the same places every time", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 2, 0.8\nposition = 0, 1, 0\n").write("game.txt", "").write("structures/tree.txt", "[blocks]\nw = wood\ns = sand\n[layer]\n1 = .w.\n[layer]\n1 = .w.\n[layer]\n1 = sss\n2 = sws\n3 = sss\n")
            .write("scenes/a.txt", ground + "[plant tree]\nevery = 10\nchance = 0.5\n");
        Playing playing(game.folder);
        const int trees = counted(playing, "wood", 0);
        CHECK(trees > 15 && trees < 50);
        CHECK(counted(playing, "wood", 1) == trees && counted(playing, "sand", 2) > trees * 6);
        Playing again(game.folder);
        CHECK(counted(again, "wood", 0) == trees);
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        for (int x = -3; x <= 3; ++x) {
            for (int z = -3; z <= 3; ++z) CHECK(grid.at({x, 1, z}) == air);
        }
    });

    test("plants stand in groups with clearings, and one kind stays together", [] {
        TestFolder game;
        const std::string plants = "[plant wood]\nblock = wood\nevery = 1\nchance = 1\n", groups = "clumps = 20\nclearings = 0.5\n";
        const auto many = [&](const std::string& text, const std::string& what = "wood") {
            game.write("game.txt", "").write("scenes/a.txt", ground + text);
            Playing playing(game.folder);
            return counted(playing, what, 0);
        };
        const int all = many(plants), some = many(plants + groups), rest = many(plants + groups + "in clearings = yes\n");
        CHECK(all > 6200 && some > all / 4 && some < all * 3 / 4);
        // Whatever is not in the groups is in the clearings, apart from the edges.
        CHECK(std::abs(some + rest - all) < all / 6);
        // Next to one kind there is most of the time the same one.
        game.write("scenes/a.txt", ground + "[plant both]\npool = wood, sand\nevery = 1\ntogether = 25\n");
        Playing playing(game.folder);
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        int same = 0, pairs = 0;
        for (int x = -40; x < 40; ++x) {
            for (int z = -40; z < 40; ++z) {
                const BlockId one = grid.at({x, 0, z}), next = grid.at({x + 1, 0, z});
                if (one == air || next == air) continue;
                ++pairs;
                same += one == next;
            }
        }
        CHECK(pairs > 5000 && same > pairs * 6 / 10 && counted(playing, "wood", 0) > 300 && counted(playing, "sand", 0) > 300);
    });

    test("a kind of tree can have several forms, turned around, with room between them", [] {
        TestFolder game;
        const std::string low = "[blocks]\nw = wood\n[layer]\n1 = www\n2 = ...\n3 = ...\n", tall = "[blocks]\nw = sand\n[layer]\n1 = w\n[layer]\n1 = w\n";
        game.write("game.txt", "").write("structures/oak_low.txt", low).write("structures/oak_tall.txt", tall);
        game.write("scenes/a.txt", ground + "[plant oaks]\npool = oak\nforms = _low, _tall\nevery = 6\napart = 4\nturns = yes\n");
        Playing playing(game.folder);
        CHECK(counted(playing, "wood", 0) > 150 && counted(playing, "sand", 0) > 40 && counted(playing, "sand", 1) == counted(playing, "sand", 0));
        // Rows of three lie along both directions, and never touch another one.
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        const BlockId wood = *grid.kinds().find("wood");
        const auto is = [&](int x, int z) { return grid.at({x, 0, z}) == wood; };
        int across = 0, along = 0;
        for (int x = -40; x < 40; ++x) {
            for (int z = -40; z < 40; ++z) {
                if (!is(x, z)) continue;
                across += is(x - 1, z) && is(x + 1, z);
                along += is(x, z - 1) && is(x, z + 1);
                CHECK(!(is(x + 1, z) && is(x, z + 1)));
            }
        }
        CHECK(across > 15 && along > 15);
        // Another kind of tree has all forms at once.
        game.write("scenes/a.txt", ground + "[variant pine]\nof = oak\nforms = _low, _tall\nchange = wood > grass, sand > wood\n[plant pines]\npool = pine\nforms = _low, _tall\nevery = 6\napart = 4\n");
        {
            Playing pines(game.folder);
            CHECK(counted(pines, "grass", 0) > 150 && counted(pines, "wood", 1) > 40 && counted(pines, "sand", 0) == 0);
        }
        game.write("scenes/a.txt", ground + "[variant pine]\nof = oak\nforms = _low, _round\n");
        CHECK_FAILS(checkGame(game.folder), "oak_round");
        game.write("scenes/a.txt", ground + "[plant oaks]\npool = oak\nforms = _low, _wide\n");
        CHECK_FAILS(checkGame(game.folder), "oak_wide");
        game.write("scenes/a.txt", ground + "[plant oaks]\npool = oak\nforms = _low\nevery = 4\napart = 4\n");
        CHECK_FAILS(checkGame(game.folder), "less than");
    });

    test("plants keep away from slopes, and stay near ponds and where it is warm", [] {
        TestFolder game;
        const std::string hills = "environment = 3D\n[block grass]\n[block wood]\n[landscape]\nsurface = grass\nhills = 20\nhill width = 30\ncaves = no\n[object hero]\ncontrols = player\n";
        const auto grown = [&](const std::string& more) {
            game.write("game.txt", "").write("scenes/a.txt", hills + "[plant post]\nblock = wood\nevery = 2\n" + more);
            Playing playing(game.folder);
            const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
            const BlockId wood = *grid.kinds().find("wood");
            std::pair<int, int> found; // all, and those on a slope
            for (int x = -40; x < 40; ++x) {
                for (int z = -40; z < 40; ++z) {
                    const int top = grid.landscape().surface(x, z);
                    if (grid.at({x, top, z}) != wood) continue;
                    ++found.first;
                    found.second += std::abs(grid.landscape().surface(x + 2, z) - top) > 1 || std::abs(grid.landscape().surface(x, z - 2) - top) > 1;
                }
            }
            return found;
        };
        const auto everywhere = grown(""), level = grown("steepest = 1\n");
        CHECK(everywhere.second > 50 && level.first > 50 && level.second == 0 && level.first < everywhere.first);
        CHECK(grown("coldest = 900\n").first == 0 && grown("hottest = 900\n").first == everywhere.first);
        game.write("game.txt", "[fluid water]\n").write("scenes/a.txt", "environment = 3D\n[block grass]\n[block wood]\n[landscape]\nsurface = grass\nhills = 0\ncaves = no\n[biome wet]\npond = water\npond share = 0.2\n[plant reeds]\nblock = wood\nevery = 1\nnear pond = 2\n[object hero]\ncontrols = player\n");
        Playing playing(game.folder);
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        const auto water = [&](int x, int z) { return grid.at({x, -1, z}) != *grid.kinds().find("grass"); };
        int reeds = 0;
        for (int x = -40; x < 40; ++x) {
            for (int z = -40; z < 40; ++z) {
                if (grid.at({x, 0, z}) != *grid.kinds().find("wood")) continue;
                ++reeds;
                bool near = false;
                for (int dx = -2; dx <= 2; ++dx) {
                    for (int dz = -2; dz <= 2; ++dz) near = near || water(x + dx, z + dz);
                }
                CHECK(near);
            }
        }
        CHECK(reeds > 50 && reeds < 4000);
        for (const auto& [text, words] : std::vector<std::pair<std::string, std::string>>{{"in clearings = yes\n", "needs 'clumps'"}, {"clearings = 2\n", "from 0 to 1"}, {"near pond = 1.5\n", "a whole number"}}) {
            game.write("game.txt", "").write("scenes/a.txt", hills + "[plant post]\nblock = wood\n" + text);
            CHECK_FAILS(checkGame(game.folder), words);
        }
    });

    test("a saved world keeps its plants where somebody built, and gets the new ones elsewhere", [] {
        TestFolder game;
        const auto scene = [](const std::string& version, const std::string& more) {
            std::string text = ground;
            text.replace(text.find("surface = grass"), 15, "surface = grass\n" + version);
            return text + "[plant old]\nblock = wood\nevery = 3\nuntil version = 1\n" + more;
        };
        game.write("game.txt", "").write("scenes/a.txt", scene("", ""));
        SaveData saved;
        int before = 0;
        {
            Playing playing(game.folder);
            playing.run(0.1);
            before = counted(playing, "wood", 0);
            CHECK(playing.say("set block sand at 5, 3, 5"));
            saved = playing.project().save();
        }
        // As it was before there were versions.
        saved.erase("land");
        game.write("scenes/a.txt", scene("version = 2\n", "[plant new]\nblock = sand\nevery = 3\nsince version = 2\n"));
        Playing playing(game.folder);
        CHECK(counted(playing, "wood", 0) == 0 && counted(playing, "sand", 0) > 300);
        // What has a version stays where it is when something else comes before it.
        TestFolder later;
        later.write("game.txt", "").write("scenes/a.txt", ground + "[plant new]\nblock = sand\nevery = 3\nsince version = 1\n");
        TestFolder more;
        more.write("game.txt", "").write("scenes/a.txt", ground + "[plant other]\nblock = wood\nevery = 40\nchance = 0\n[plant new]\nblock = sand\nevery = 3\nsince version = 1\n");
        {
            Playing one(later.folder), two(more.folder);
            const BlockGrid &a = *one.kernel.get<Blocks>().find("a"), &b = *two.kernel.get<Blocks>().find("a");
            for (int x = -20; x < 20; ++x) {
                for (int z = -20; z < 20; ++z) CHECK((a.at({x, 0, z}) == air) == (b.at({x, 0, z}) == air));
            }
        }
        const auto check = [&](const SaveData& from) {
            playing.project().restore(from);
            playing.run(0.1);
            CHECK(counted(playing, "wood", 0) == before && counted(playing, "sand", 0) == 0);
            const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
            int sand = 0, wood = 0;
            for (int x = 300; x < 340; ++x) {
                for (int z = 300; z < 340; ++z) {
                    sand += grid.at({x, 0, z}) == *grid.kinds().find("sand");
                    wood += grid.at({x, 0, z}) == *grid.kinds().find("wood");
                }
            }
            CHECK(sand > 80 && wood == 0);
        };
        check(saved);
        // Saved once more, it still knows which parts are old.
        check(playing.project().save());
    });

    test("structures can stand at one place, and be built by a command", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 2, 0.8\nposition = 0, 1, 0\n").write("game.txt", "").write("structures/gate.txt", "[blocks]\nw = wood\n[wall]\n1 = www\n2 = w_w\n3 = w_w\n").write("scenes/a.txt", ground + "[structure gate]\nat = 8, 0, 4\n");
        Playing playing(game.folder);
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        const BlockId wood = *grid.kinds().find("wood");
        CHECK(grid.at({7, 0, 4}) == wood && grid.at({8, 0, 4}) == air && grid.at({9, 2, 4}) == wood && grid.at({8, 2, 4}) == wood && grid.at({8, 3, 4}) == air);
        CHECK(playing.say("build gate at -8, 0, 0") && grid.at({-9, 0, 0}) == wood && grid.at({-8, 2, 0}) == wood);
        CHECK(playing.say("set block sand at 0, 5, 9") && grid.at({0, 5, 9}) == *grid.kinds().find("sand"));
        CHECK(playing.say("set block nothing at 0, 5, 9") && grid.at({0, 5, 9}) == air);
        CHECK(!playing.say("build tower") && !playing.say("set block gold at 0, 0, 0") && !playing.say("build gate at here"));
    });

    test("biomes have their own ground and plants", [] {
        TestFolder game;
        const std::string scene = "biome size = 20\n" + ground + "[biome forest]\n[biome desert]\nsurface = sand\nunder = sand\n[plant post]\nblock = wood\nevery = 4\nbiomes = desert\n";
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 2, 0.8\nposition = 0, 1, 0\n").write("game.txt", "").write("scenes/a.txt", scene);
        Playing playing(game.folder);
        const int grass = counted(playing, "grass", -1), sand = counted(playing, "sand", -1);
        CHECK(grass > 500 && sand > 500 && grass + sand == 6400);
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        const BlockId wood = *grid.kinds().find("wood"), desert = *grid.kinds().find("sand");
        int posts = 0;
        for (int x = -40; x < 40; ++x) {
            for (int z = -40; z < 40; ++z) {
                if (grid.at({x, 0, z}) != wood) continue;
                ++posts;
                CHECK(grid.at({x, -1, z}) == desert);
            }
        }
        CHECK(posts > 30);
        const auto refused = [&](const std::string& text, const std::string& words) {
            game.write("scenes/a.txt", ground + text);
            return failsWith([&] { checkGame(game.folder); }, words);
        };
        CHECK(refused("[plant oak]\n", "structures/oak.txt"));
        CHECK(refused("[plant oak]\nblock = gold\n", "no block or tile named 'gold'"));
        CHECK(refused("[plant oak]\nblock = wood\nbiomes = sea\n", "no [biome sea]"));
        CHECK(refused("[biome x]\nsurface = moon\n", "named 'moon'"));
    });

    test("climates change step by step, and every biome gets its turn", [] {
        TestFolder game;
        const std::string blocks = "environment = 3D\nbiome size = 16\n[block a]\ncolor = green\n[block b]\ncolor = yellow\n[block c]\ncolor = brown\n[block d]\ncolor = white\n[block e]\ncolor = gray\n[block f]\ncolor = blue\n[block g]\ncolor = red\n[block h]\ncolor = pink\n[landscape]\nhills = 0\ncaves = no\nseed = 12\n[object hero]\ncontrols = player\n";
        std::string biomes;
        const char* kinds[] = {"cold", "cool", "warm", "hot"};
        for (int i = 0; i < 8; ++i) biomes += "[biome b" + std::to_string(i) + "]\nclimate = " + kinds[i / 2] + "\nsurface = " + std::string(1, static_cast<char>('a' + i)) + "\n";
        game.write("game.txt", "").write("scenes/a.txt", blocks + biomes);
        Playing playing(game.folder);
        const Landscape& land = playing.kernel.get<Blocks>().find("a")->landscape();
        const auto biomeAt = [&](int x, int z) {
            std::array<BlockId, chunkSize> column{};
            land.column(x, z, -chunkSize, column);
            return static_cast<int>(column[chunkSize - 1]) - 1;
        };
        std::array<int, 8> count{};
        constexpr int far_ = 1200, step = 3;
        for (int x = -far_; x < far_; x += step) {
            for (int z = -far_; z < far_; z += step) {
                const int here = biomeAt(x, z);
                ++count.at(static_cast<std::size_t>(here));
                CHECK(std::abs(here / 2 - biomeAt(x + 1, z) / 2) <= 1 && std::abs(here / 2 - biomeAt(x, z + 1) / 2) <= 1);
            }
        }
        const int all = (2 * far_ / step) * (2 * far_ / step);
        for (const int one : count) CHECK(one > all / 16 && one < all / 4);
        Playing again(game.folder);
        const Landscape& same = again.kernel.get<Blocks>().find("a")->landscape();
        std::array<BlockId, chunkSize> one{}, two{};
        for (int x = 0; x < 300; x += 7) {
            land.column(x, -x, -chunkSize, one);
            same.column(x, -x, -chunkSize, two);
            CHECK(one == two);
        }
        const auto refused = [&](const std::string& text, const std::string& words) {
            game.write("scenes/a.txt", blocks + text);
            CHECK_FAILS(Playing(game.folder), words);
        };
        refused("[biome x]\nclimate = hot\n", "climate = cold");
        refused("[biome x]\nclimate = boiling\n", "cold, cool, warm or hot");
        refused("[biome x]\nclimate = hot\n[biome y]\n", "Give every biome");
    });

    test("it is hot at the core, cold on mountains, and rules can use the temperature", [] {
        TestFolder game;
        game.write("game.txt", "[value heat]\nstart = -999\n[rule feel]\nevery = 0.1\nwhen = temperature > -100\ndo = set heat to 1\n").write("scenes/a.txt", "core heat = 1000\n" + ground);
        Playing playing(game.folder);
        playing.run(0.5);
        const auto& nature = playing.kernel.get<WorldBuilding>();
        const int low = playing.kernel.get<Blocks>().find("a")->landscape().lowest();
        const double top = nature.temperature("a", {5, 0, 5});
        CHECK(top >= -20 && top <= 40);
        CHECK(std::abs(nature.temperature("a", {5, low, 5}) - 1000) < 1);
        CHECK(std::abs(nature.temperature("a", {5, 100, 5}) - (top - 50)) < 0.01);
        double before = top;
        for (int y = -1; y >= low; --y) {
            CHECK(nature.temperature("a", {5, y, 5}) >= before);
            before = nature.temperature("a", {5, y, 5});
        }
        CHECK(playing.kernel.get<Commands>().read("heat", {}) == "1");
    });

    test("structures from a pool stand on the crossings of a grid", [] {
        TestFolder game;
        game.write("game.txt", "").write("structures/post.txt", "[blocks]\nw = wood\n[layer]\n1 = w\n").write("structures/pad.txt", "[blocks]\ns = sand\n[layer]\n1 = sss\n2 = sss\n3 = sss\n");
        const auto scene = [&](const std::string& chance) { game.write("scenes/a.txt", ground + "[structures ruins]\npool = post, pad\nevery = 20\nchance = " + chance + "\n"); };
        // How many there are of each, and whether they are all on the grid.
        const auto look = [&](int& posts, int& pads) {
            Playing playing(game.folder);
            const Landscape& land = playing.kernel.get<Blocks>().find("a")->landscape();
            const BlockKinds& kinds = playing.kernel.get<Blocks>().find("a")->kinds();
            for (int x = -165; x < 155; ++x) {
                for (int z = -165; z < 155; ++z) {
                    std::array<BlockId, chunkSize> column{};
                    land.column(x, z, 0, column);
                    if (column[0] == air) continue;
                    const bool post = column[0] == *kinds.find("wood");
                    const int dx = x - 20 * static_cast<int>(std::lround(x / 20.0)), dz = z - 20 * static_cast<int>(std::lround(z / 20.0));
                    CHECK(std::max(std::abs(dx), std::abs(dz)) <= (post ? 0 : 1));
                    if (dx == 0 && dz == 0) ++(post ? posts : pads);
                }
            }
        };
        int posts = 0, pads = 0;
        scene("1");
        look(posts, pads);
        CHECK(posts == 128 && pads == 128); // 16 x 16 crossings, each kind as often as the other
        posts = pads = 0;
        scene("0.5");
        look(posts, pads);
        CHECK(posts + pads > 100 && posts + pads < 156 && std::abs(posts - pads) <= 16);
        posts = pads = 0;
        scene("0");
        look(posts, pads);
        CHECK(posts + pads == 0);
        game.write("scenes/a.txt", ground + "[structures ruins]\npool = post, tower\n");
        CHECK_FAILS(checkGame(game.folder), "structures/tower.txt");
        game.write("scenes/a.txt", ground + "[structures ruins]\npool = pad\nevery = 2\n");
        CHECK_FAILS(checkGame(game.folder), "wider than the grid");
        game.write("scenes/a.txt", ground + "[structures ruins]\n");
        CHECK_FAILS(checkGame(game.folder), "pool = house, tower");
    });

    test("dungeons have rooms that can all be reached from the surface", [] {
        TestFolder game;
        const std::string crypt = "[block brick]\n[block moss]\n[block tile]\n[block lamp]\n[block gold]\n[dungeon crypt]\nwalls = brick, moss\nfloor = tile\nlamp = lamp\ntreasure = gold\nrooms = 12\nfloors = 2\ndepth = 14\n";
        game.write("game.txt", crypt).write("scenes/a.txt", "core heat = 500\n" + ground + "hills = 4\n" + "[structures below]\npool = crypt\nevery = 200\nchance = 1\n");
        std::string text = ground;
        text.replace(text.find("hills = 0"), 9, "hills = 4\ndepth = 40");
        game.write("scenes/a.txt", text + "[structures below]\npool = crypt\nevery = 200\nchance = 1\n");
        std::vector<int> sizes;
        for (const int middle : {0, 200, 400}) {
            Playing playing(game.folder);
            const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
            const auto& nature = playing.kernel.get<WorldBuilding>();
            const auto is = [&](const BlockPlace& at, const std::string& name) { return grid.at(at) == *grid.kinds().find(name); };
            // Every open place below the ground, one step at a time from the way in.
            std::set<BlockPlace> open, seen;
            int gold = 0, lamps = 0;
            for (int x = middle - 99; x <= middle + 99; ++x) {
                for (int z = -99; z <= 99; ++z) {
                    for (int y = grid.landscape().surface(x, z) - 1; y > grid.landscape().lowest(); --y) {
                        if (grid.at({x, y, z}) == air) open.insert({x, y, z});
                        gold += is({x, y, z}, "gold");
                        lamps += is({x, y, z}, "lamp");
                    }
                }
            }
            CHECK(open.size() > 1000 && gold >= 1 && lamps >= 8);
            std::vector<BlockPlace> next;
            for (const auto& at : open) {
                if (at.y == grid.landscape().surface(at.x, at.z) - 1) next.push_back(at);
            }
            CHECK(!next.empty());
            seen.insert(next.begin(), next.end());
            while (!next.empty()) {
                const BlockPlace at = next.back();
                next.pop_back();
                for (const auto& [dx, dy, dz] : {std::array{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}) {
                    const BlockPlace beside{at.x + dx, at.y + dy, at.z + dz};
                    if (open.contains(beside) && seen.insert(beside).second) next.push_back(beside);
                }
            }
            CHECK(seen.size() == open.size());
            sizes.push_back(static_cast<int>(open.size()));
            const BlockPlace deepest = *std::min_element(open.begin(), open.end(), [](const auto& a, const auto& b) { return a.y < b.y; });
            CHECK(playing.kernel.get<WorldBuilding>().isBuilt("a", {deepest.x, 0, deepest.z}, 0));
            playing.scene().place(playing.project().player(), {{static_cast<double>(deepest.x), deepest.y + 0.5, static_cast<double>(deepest.z)}, {}});
            CHECK(playing.value("inside") == "crypt" && nature.natural("a", deepest) == air);
        }
        CHECK(sizes[0] != sizes[1] && sizes[1] != sizes[2]); // another one everywhere
        game.write("scenes/a.txt", ground + "[structures below]\npool = crypt\nevery = 30\n");
        CHECK_FAILS(checkGame(game.folder), "should be at least");
        game.write("game.txt", "[dungeon crypt]\nrooms = 3\n");
        CHECK_FAILS(checkGame(game.folder), "walls = stone, brick");
    });

    test("ore lies in lumps at its own depth, and nowhere else", [] {
        TestFolder game;
        std::string text = ground;
        text.replace(text.find("hills = 0"), 9, "hills = 6\ndepth = 60\ndeep = rock");
        game.write("game.txt", "[block iron]\n[block rock]\n[ore iron]\nin = rock\nevery = 10\nchance = 0.5\nsize = 2\nfrom = 10\nto = 40\n").write("scenes/a.txt", text);
        Playing playing(game.folder);
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        const BlockId iron = *grid.kinds().find("iron"), rock = *grid.kinds().find("rock");
        int found = 0, all = 0, together = 0;
        for (int x = -40; x < 40; ++x) {
            for (int z = -40; z < 40; ++z) {
                const int top = grid.landscape().surface(x, z);
                for (int y = top - 1; y > grid.landscape().lowest(); --y) {
                    const BlockId here = grid.at({x, y, z});
                    if (here == iron) {
                        CHECK(top - y >= 10 && top - y <= 40);
                        ++found;
                        together += grid.at({x + 1, y, z}) == iron || grid.at({x - 1, y, z}) == iron || grid.at({x, y + 1, z}) == iron || grid.at({x, y - 1, z}) == iron;
                    }
                    all += here == rock && top - y >= 10 && top - y <= 40;
                }
            }
        }
        const double share = static_cast<double>(found) / (found + all);
        CHECK(share > 0.003 && share < 0.02 && together > found * 0.8);
        game.write("game.txt", "[block iron]\n[block rock]\n[ore iron]\n");
        CHECK_FAILS(checkGame(game.folder), "in = stone");
    });

    test("rock lies in layers that differ from region to region", [] {
        TestFolder game;
        std::string text = ground;
        text.replace(text.find("hills = 0"), 9, "hills = 6\ndepth = 60\ncore depth = 4\ncore = magma\ndeep = rock\nunder = sand\nseed = 3");
        const std::string rocks = "[block chalk]\n[block slate]\n[block granite]\n[block marble]\n[block basalt]\n[block rock]\n[block magma]\n[block clay]\n[block tin]\n[block rich tin]\n[block tin stone]\nsolid = no\n";
        const std::string layers = "[rocks upper]\npool = chalk, slate\nthick = 4, 12\nregion = 30\n[rocks middle]\npool = granite, marble\nregion = 40\n[rocks bottom]\npool = basalt\nthick = 6\nfrom core = yes\n";
        const std::string rest = "[deposit clay]\nin = sand\nevery = 16\nchance = 0.8\nsize = 4\nthick = 2\nbelow = 1\nover = chalk\n[ore tin]\nin = chalk, granite\nheart = rich tin\nsign = tin stone\nsign depth = 12\nevery = 8\nchance = 0.6\nsize = 3\nthick = 1\nfrom = 5\nto = 60\n";
        game.write("game.txt", rocks + layers + rest).write("scenes/a.txt", text);
        Playing playing(game.folder);
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        std::map<std::string, int> count;
        int signs = 0, wrongSigns = 0, wide = 0, tall = 0;
        const auto name = [&](int x, int y, int z) { const BlockId id = grid.at({x, y, z}); return id == air ? std::string() : grid.kinds().kind(id).name; };
        const int low = grid.landscape().lowest();
        for (int x = -48; x < 48; ++x) {
            for (int z = -48; z < 48; ++z) {
                const int top = grid.landscape().surface(x, z);
                int last = 0; // each layer comes after the ones above it
                for (int y = top - 1; y >= low; --y) {
                    const std::string here = name(x, y, z);
                    ++count[here];
                    const int layer = here == "chalk" || here == "slate" ? 1 : here == "granite" || here == "marble" ? 2 : here == "basalt" ? 3 : 0;
                    CHECK(layer == 0 || layer >= last);
                    if (layer > 0) last = layer;
                    if (here == "clay") CHECK(y == top - 2 || y == top - 3);
                    if (here == "basalt") CHECK(y == low || (y > low + 4 && y <= low + 10));
                    if (here == "tin") {
                        CHECK(top - y >= 5);
                        wide += name(x + 1, y, z).ends_with("tin");
                        tall += name(x, y + 1, z).ends_with("tin");
                    }
                }
                CHECK(name(x, low, z) == "basalt");
                if (name(x, top, z) != "tin stone") continue;
                ++signs;
                bool below = false;
                for (int dx = -5; dx <= 5; ++dx) {
                    for (int dz = -5; dz <= 5; ++dz) {
                        for (int y = top - 18; y < top; ++y) below = below || name(x + dx, y, z + dz).ends_with("tin");
                    }
                }
                wrongSigns += !below;
            }
        }
        CHECK(count["rock"] == 0 && count["chalk"] > 1000 && count["slate"] > 1000 && count["granite"] > 1000 && count["marble"] > 1000 && count["clay"] > 50);
        CHECK(count["tin"] > count["rich tin"] && count["rich tin"] > 20 && wide > tall * 1.5);
        CHECK(signs > 5 && wrongSigns * 10 <= signs);
        // The same seed gives the same ground, whichever part comes first.
        Playing again(game.folder);
        const BlockGrid& other = *again.kernel.get<Blocks>().find("a");
        for (int x = 47; x > -48; x -= 5) {
            for (int z = 47; z > -48; z -= 3) {
                for (int y = low; y < 10; ++y) CHECK(other.at({x, y, z}) == grid.at({x, y, z}));
            }
        }
        // Prospecting finds it, until it is dug up.
        const auto& building = playing.kernel.get<WorldBuilding>();
        const auto found = building.oreNear("a", {0, 0, 0}, 16, true);
        CHECK(found.size() == 1 && found.contains("tin") && found.at("tin") > 0);
        CHECK(playing.say("prospect below 8") && playing.say("prospect 4") && !playing.say("prospect 99"));
        for (int x = -3; x <= 3; ++x) {
            for (int z = -3; z <= 3; ++z) {
                for (int y = -13; y <= 0; ++y) playing.say("set block nothing at " + std::to_string(x) + ", " + std::to_string(y) + ", " + std::to_string(z));
            }
        }
        CHECK(building.oreNear("a", {0, -5, 0}, 3, false).empty());
        const auto refused = [&](const std::string& extra, const std::string& why) {
            game.write("game.txt", rocks + extra);
            CHECK_FAILS(checkGame(game.folder), why);
        };
        refused("[rocks a]\n", "pool = limestone");
        refused("[rocks a]\npool = moon\n", "named 'moon'");
        refused("[rocks a]\npool = chalk\nthick = 9, 2\n", "thick");
        refused("[deposit clay]\nbiomes = sea\n", "no [biome sea]");
    });

    test("generated houses differ, stand on hills, and have a door", [] {
        TestFolder game;
        std::string text = ground;
        text.replace(text.find("hills = 0"), 9, "hills = 14");
        game.write("game.txt", "[block brick]\n[block roof]\n[block glass]\n[building house]\nwalls = brick\nwindow = glass\nroof = roof\nfloor = wood\nfloors = 3\n").write("structures/post.txt", "[blocks]\nw = wood\n[layer]\n1 = w\n").write("scenes/a.txt", text + "[structures town]\npool = house, post\nevery = 40\nchance = 1\n");
        std::set<int> sizes;
        std::map<BlockPlace, BlockId> first;
        for (int again = 0; again < 2; ++again) {
            Playing playing(game.folder);
            const Landscape& land = playing.kernel.get<Blocks>().find("a")->landscape();
            const BlockKinds& kinds = playing.kernel.get<Blocks>().find("a")->kinds();
            const auto at = [&](int x, int y, int z) {
                std::array<BlockId, chunkSize> column{};
                land.column(x, z, y, column);
                return column[0];
            };
            int houses = 0;
            for (int cx = -2; cx <= 2; ++cx) {
                for (int cz = -2; cz <= 2; ++cz) {
                    int bricks = 0, highest = -1000;
                    for (int x = cx * 40 - 16; x <= cx * 40 + 16; ++x) {
                        for (int z = cz * 40 - 16; z <= cz * 40 + 16; ++z) {
                            std::array<BlockId, chunkSize * 5> all{};
                            const int low = land.surface(x, z) - 16;
                            for (int part = 0; part < 5; ++part) land.column(x, z, low + part * chunkSize, std::span<BlockId, chunkSize>(all.data() + part * chunkSize, chunkSize));
                            for (std::size_t i = 0; i < all.size(); ++i) {
                                bricks += all[i] == *kinds.find("brick");
                                if (all[i] == *kinds.find("roof")) highest = std::max(highest, low + static_cast<int>(i));
                                if (again == 0) first[{x, low + static_cast<int>(i), z}] = all[i];
                                else CHECK((first.at({x, low + static_cast<int>(i), z}) == all[i])); // the same seed, the same house
                            }
                        }
                    }
                    if (bricks == 0) continue;
                    ++houses;
                    sizes.insert(bricks);
                    CHECK(highest > land.surface(cx * 40, cz * 40) && highest < land.highest());
                    if (again == 1) continue;
                    // Out of the house through its door, because the windows have glass.
                    int y = land.surface(cx * 40, cz * 40);
                    while (at(cx * 40, y, cz * 40) != air) ++y;
                    CHECK(y < highest);
                    std::set<BlockPlace> seen{{cx * 40, y, cz * 40}};
                    std::vector<BlockPlace> next(seen.begin(), seen.end());
                    bool out = false;
                    while (!next.empty() && !out) {
                        const BlockPlace from = next.back();
                        next.pop_back();
                        out = std::abs(from.x - cx * 40) == 15 || std::abs(from.z - cz * 40) == 15;
                        for (const auto& [dx, dy, dz] : {std::array{1, 0, 0}, {-1, 0, 0}, {0, 1, 0}, {0, -1, 0}, {0, 0, 1}, {0, 0, -1}}) {
                            const BlockPlace beside{from.x + dx, from.y + dy, from.z + dz};
                            if (beside.y < highest && first.contains(beside) && first.at(beside) == air && seen.insert(beside).second) next.push_back(beside);
                        }
                    }
                    CHECK(out);
                }
            }
            CHECK(houses >= 11 && houses <= 14);
        }
        CHECK(sizes.size() >= 8);
    });

    test("what was built by hand is written shortly, and is there in the game", [] {
        BuiltBlocks blocks;
        for (int x = -3; x <= 3; ++x) {
            for (int y = 0; y < 3; ++y) blocks[{x, y, 4}] = {"wood", {}};
        }
        blocks[{0, 0, 4}] = {"", {}};
        blocks[{5, 0, 5}] = {"wood", blockTurn(Turn{0, 90, 0})};
        Section section{.kind = "built"};
        for (const auto& [key, value] : writeBuilt(blocks)) section.settings.push_back({key, value, "", 0});
        CHECK(section.settings.size() == 3 && readBuilt(section) == blocks);

        TestFolder game;
        const auto scene = [&](const std::string& built) { game.write("scenes/a.txt", ground + built); };
        game.write("game.txt", "");
        scene("[built]\n1 = wood at 6..8 0..2 6\n2 = nothing at 10 -3..-1 10\n3 = wood turned 0, 90, 0 at 12 0 12\n[object box]\nposition = 7, 0, 6\non ground = yes\nbody = still\n[object low]\nposition = 10, 0, 10\non ground = yes\nbody = still\n");
        Playing playing(game.folder);
        playing.run(0.2);
        CHECK(playing.failed.empty());
        const auto& world = playing.kernel.get<Blocks>();
        const BlockGrid* grid = world.find("a");
        const BlockId wood = *grid->kinds().find("wood"), grass = *grid->kinds().find("grass");
        CHECK(grid->at({7, 1, 6}) == wood && grid->at({7, 3, 6}) == air && grid->at({10, -1, 10}) == air && grid->at({10, -4, 10}) == grass);
        CHECK(degreesOf(grid->turnAt({12, 0, 12})).y == 90);
        CHECK(std::abs(playing.at("box").y - 3.5) < 0.01 && std::abs(playing.at("low").y + 2.5) < 0.01);
        CHECK(playing.kernel.get<WorldBuilding>().natural("a", {7, 1, 6}) == air && playing.kernel.get<WorldBuilding>().natural("a", {10, -1, 10}) == grass);
        TestFolder bad;
        bad.write("game.txt", "").write("scenes/a.txt", ground + "[built]\n1 = gold at 0 0 0\n");
        CHECK_FAILS(Playing(bad.folder), "gold");
        bad.write("scenes/a.txt", ground + "[built]\n1 = wood at 0 0\n");
        CHECK_FAILS(Playing(bad.folder), "3 0 5");
    });

    test("something built can be used again as a structure", [] {
        BuiltBlocks blocks{{{10, 5, 20}, {"wood", {}}}, {{11, 5, 20}, {"wall", {}}}, {{12, 6, 21}, {"wood", blockTurn(Turn{0, 90, 0})}}, {{11, 6, 20}, {"", {}}}};
        const std::string text = structureText(blocks);
        CHECK(text.find("w = wall") == std::string::npos && text.find("w = wood\n") != std::string::npos && text.find("wood turned 0, 90, 0") != std::string::npos);
        TestFolder game;
        game.write("game.txt", "").write("structures/thing.txt", text).write("scenes/a.txt", ground + "[block wall]\ncolor = gray\n[structure thing]\nat = 8, 0, 8\n");
        Playing playing(game.folder);
        playing.run(0.2);
        const BlockGrid* grid = playing.kernel.get<Blocks>().find("a");
        const auto& made = playing.kernel.get<WorldBuilding>().structures().at("thing").blocks;
        CHECK(made.size() == 4 && playing.failed.empty());
        for (const auto& [at, one] : made) {
            const BlockPlace there{8 + at.x, at.y, 8 + at.z};
            CHECK(grid->at(there) == (one.block.empty() ? air : *grid->kinds().find(one.block)) && grid->turnAt(there) == one.turn);
        }
        CHECK_FAILS((void)structureText({{{0, 0, 0}, {"a", {}}}, {{70, 0, 0}, {"a", {}}}}), "64");
        CHECK_FAILS((void)structureText({}), "no blocks");
    });

    test("in 2D worlds they grow along the line", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 2, 0.8\nposition = 0, 1, 0\n").write("game.txt", "").write("structures/bush.txt", "[blocks]\nw = wood\n[wall]\n1 = www\n")
            .write("scenes/a.txt", "environment = 2D\n[tile grass]\ncolor = green\n[tile wood]\ncolor = brown\n[landscape]\nhills = 0\ncaves = no\n[plant bush]\nevery = 12\n[object hero]\ncontrols = player\n");
        Playing playing(game.folder);
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        int count = 0;
        for (int x = -120; x < 120; ++x) count += grid.at({x, 0, 0}) == *grid.kinds().find("wood");
        CHECK(count >= 48 && count <= 60);
    });

    test("houses have furniture along their walls, looking into the room", [] {
        TestFolder game;
        game.write("game.txt", "[block stone]\n[block wall]\n[block planks]\n[block shelf]\n[block table]\n[block chest]\n[building house]\nwalls = wall\nfloor = planks\nfloors = 3\nfurniture = shelf, table\ntreasure = chest\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 8\n[structures houses]\npool = house\nevery = 40\nchance = 1\n");
        Playing playing(game.folder);
        playing.run(0.1);
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        const auto name = [&](const BlockPlace& at) { const BlockId block = grid.at(at); return block == air ? std::string() : grid.kinds().kind(block).name; };
        std::map<std::string, int> found;
        int wrong = 0;
        for (int x = -120; x <= 120; ++x) {
            for (int z = -120; z <= 120; ++z) {
                for (int y = 0; y < 20; ++y) {
                    const BlockPlace at{x, y, z};
                    const std::string what = name(at);
                    if (what != "shelf" && what != "table" && what != "chest") continue;
                    ++found[what];
                    // The front is free, and there is a wall at the back.
                    const Vec3 front = turned({0, 0.5, -0.5}, grid.turnAt(at));
                    const int dx = static_cast<int>(std::lround(front.x * 2)), dz = static_cast<int>(std::lround(front.z * 2));
                    wrong += std::abs(dx) + std::abs(dz) != 1 || !name({x + dx, y, z + dz}).empty() || name({x - dx, y, z - dz}).empty() || name({x, y - 1, z}).empty();
                }
            }
        }
        std::cout << "    " << found["shelf"] << " shelves, " << found["table"] << " tables, " << found["chest"] << " chests\n";
        CHECK(wrong == 0 && found["shelf"] > 50 && found["table"] > 50 && found["chest"] >= 25 && found["chest"] <= 49);
    });

    test("a door opens with both of its halves, and closes again", [] {
        TestFolder game;
        game.write("game.txt", "[block stone]\n[block shut]\nwhen used = swap open\n[block open]\nsolid = no\nwhen used = swap shut\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ndepth = 8\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n[built]\n1 = shut turned 0, 90, 0 at 1 0..1 0\n2 = shut at 1 2 0\n");
        Playing playing(game.folder);
        playing.run(1);
        const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
        const auto is = [&](int y, const char* name) { return grid.at({1, y, 0}) == *grid.kinds().find(name); };
        playing.press("x");
        CHECK(is(0, "open") && is(1, "open") && is(2, "shut") && degreesOf(grid.turnAt({1, 1, 0})).y == 90);
        playing.press("x");
        CHECK(is(0, "shut") && is(1, "shut"));
    });

    test("planned dungeons can be walked through, from the gate to each of their halls", [] {
        TestFolder game;
        std::string all;
        for (const char* name : {"stone", "wall", "tile", "lamp", "gold", "step", "rail", "throne", "rug", "shelf", "sign", "chest"}) all += std::string("[block ") + name + "]\n";
        all += "[fluid water]\n[room study]\nfurniture = shelf\nscattered = gold\n";
        std::string names;
        for (const std::string shape : {"columns", "pool", "gallery", "dome"}) {
            all += "[room " + shape + " hall]\nshape = " + shape + "\nthrone = throne\ncarpet = rug\nfurniture = shelf\ntreasure = chest\n" + (shape == "pool" ? "pool = water\n" : "");
            names += (names.empty() ? "" : ", ") + shape + " hall";
        }
        int ways = 0, deepest = 0, thrones = 0, rugs = 0, wet = 0;
        std::size_t walked = 0;
        for (const std::string size : {"", "smallest = 7\nbiggest = 11\nheight = 5\nfloors = 3\ndepth = 26\nrooms = 18\n"}) {
            game.write("game.txt", all + "[dungeon crypt]\nwalls = wall\nfloor = tile\nlamp = lamp\nstairs = step\npillar = rail\ntreasure = chest\nentrance = yes\nsign = sign\nplanned since version = 1\nthemes = study\ngrand halls = " + names + "\nmost grand halls = 2\n" + (size.empty() ? "floors = 2\nrooms = 12\n" : size));
            game.write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 5\ncaves = no\ndepth = 60\n[structures below]\npool = crypt\nevery = 160\nchance = 1\n[object hero]\ncontrols = player\nposition = 1, 0, 0\n");
            Playing playing(game.folder);
            const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
            for (const auto& [middleX, middleZ] : {std::pair{0, 0}, {160, 0}, {0, 160}, {160, 160}, {-160, 0}, {0, -160}}) {
                std::map<BlockPlace, std::string> made;
                int lowest = 1000;
                BlockPlace sign;
                for (int x = middleX - 79; x <= middleX + 79; ++x) {
                    for (int z = middleZ - 79; z <= middleZ + 79; ++z) {
                        for (int y = -50; y < 20; ++y) {
                            const BlockId block = grid.at({x, y, z});
                            const std::string name = block == air ? "" : grid.kinds().kind(block).name;
                            made[{x, y, z}] = name;
                            if (name == "sign") sign = {x, y, z}, ++ways;
                            if (name == "tile" || name == "shelf") lowest = std::min(lowest, y);
                            thrones += name == "throne";
                            rugs += name == "rug";
                            wet += name.starts_with("water");
                        }
                    }
                }
                // As one walks: a step of a whole block only where there are stairs.
                const auto stands = [&](const BlockPlace& at) {
                    const auto name = [&](int up) { const auto found = made.find({at.x, at.y + up, at.z}); return found == made.end() ? std::string("?") : found->second; };
                    return name(0).empty() && name(1).empty() && !name(-1).empty() && !name(-1).starts_with("water");
                };
                std::set<BlockPlace> seen;
                std::vector<BlockPlace> next;
                for (int up = 3; up >= -3 && next.empty(); --up) {
                    if (stands({sign.x + 1, sign.y + up, sign.z})) next.push_back({sign.x + 1, sign.y + up, sign.z});
                }
                seen.insert(next.begin(), next.end());
                while (!next.empty()) {
                    const BlockPlace at = next.back();
                    next.pop_back();
                    for (const auto& [dx, dz] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                        for (int dy = -1; dy <= 1; ++dy) {
                            const BlockPlace to{at.x + dx, at.y + dy, at.z + dz};
                            const BlockPlace& high = dy > 0 ? to : at;
                            const bool below = at.y < grid.landscape().surface(at.x, at.z) - 1;
                            if (dy != 0 && below && made[{high.x, high.y - 1, high.z}] != "step") continue;
                            if (stands(to) && seen.insert(to).second) next.push_back(to);
                        }
                    }
                }
                // Each shelf, throne and chest can be gone to.
                int reached = 0, missed = 0, low = 1000;
                for (const auto& [at, name] : made) {
                    if (name != "shelf" && name != "throne" && name != "chest") continue;
                    bool near_ = false;
                    for (const auto& [dx, dz] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
                        for (int dy = -1; dy <= 0; ++dy) near_ = near_ || seen.contains({at.x + dx, at.y + dy, at.z + dz});
                    }
                    ++(near_ ? reached : missed);
                }
                for (const auto& at : seen) low = std::min(low, at.y);
                std::cout << "    " << seen.size() << " places, " << reached << " things reached and " << missed << " not, down to " << low << " of " << lowest << "\n";
                CHECK(seen.size() > 900 && missed == 0 && reached > 30 && low <= lowest + 1);
                walked += seen.size();
                deepest = std::min(deepest, low);
            }
        }
        std::cout << "    " << ways << " gates, " << thrones << " thrones, " << rugs << " pieces of carpet, " << wet << " of water\n";
        CHECK(ways == 12 && thrones >= 6 && rugs > 50 && wet > 50 && deepest < -35);
    });

    test("rooms have what their theme says, houses real stairs, and a dungeon a gate with its name", [] {
        TestFolder game;
        std::string all;
        for (const char* name : {"stone", "wall", "planks", "shelf", "desk", "chair", "table", "candle", "torch", "web", "rubble", "chest", "step", "tilt", "ridge", "door", "secret", "bars", "pillar", "sign", "lamp", "gravel", "altar"}) all += std::string("[block ") + name + "]\n";
        all += "[room study]\nfurniture = shelf, desk < chair\nmiddle = table ^ candle\naround = chair\non walls = torch\non walls chance = 0.3\nceiling = web\nscattered = rubble\n"
               "[room hoard]\nlevel = hidden\nmiddle = altar\nscattered = rubble\n[room prison]\ncells = bars\npillars = pillar\n"
               "[building house]\nwalls = wall\nfloor = planks\nfloors = 2\nstairs = step\nroof stairs = tilt\nridge = ridge\ndoor = door\nsecret door = secret\nhidden rooms = 1\ntreasure = chest\nthemes = study, hoard\n"
               "[dungeon crypt]\nwalls = wall\nfloor = planks\nrooms = 8\nfloors = 2\nbiggest = 11\nstairs = step\nroof stairs = tilt\ntorch = torch\nsign = sign\nlamp = lamp\nentrance = yes\ntreasure = chest\nthemes = study, prison\ncalled = Tomb of\nafter = Ash, Bone\n"
               "[village oaks]\nhouses = house\nroad = gravel\nmany = 6\nstreets = 2\nmiddle = well\nbeside = post\ncalled = Oak\nafter = -ford\n[value places]\n[places]\nwhen found = add 1 places\n";
        game.write("game.txt", all).write("structures/well.txt", "[blocks]\np = pillar\n[layer]\n1 = p\n").write("structures/post.txt", "[blocks]\nl = lamp\n[layer]\n1 = l\n");
        const auto look = [&](const std::string& what, int every, int reach, int low, int high) {
            game.write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 40\n[structures all]\npool = " + what + "\nevery = " + std::to_string(every) + "\nchance = 1\n[object hero]\ncontrols = player\nposition = 1, 0, 0\n");
            Playing playing(game.folder);
            playing.run(0.1);
            const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
            std::map<std::string, int> found;
            for (int x = -reach; x <= reach; ++x) {
                for (int z = -reach; z <= reach; ++z) {
                    for (int y = low; y < high; ++y) {
                        const BlockId block = grid.at({x, y, z});
                        if (block != air) ++found[grid.kinds().kind(block).name];
                    }
                }
            }
            playing.run(1.5);
            found["places found"] = static_cast<int>(std::stod(playing.value("places")));
            const std::string name = playing.value("place name");
            CHECK(what == "house" || name == (what == "oaks" ? "Oakford" : name.ends_with("Ash") ? "Tomb of Ash" : "Tomb of Bone"));
            return found;
        };
        auto houses = look("house", 40, 100, 0, 20);
        CHECK(houses["door"] == 2 * 25 && houses["step"] >= 25 && houses["tilt"] > 1000 && houses["ridge"] > 100 && houses["torch"] > 50 && houses["candle"] > 5 && houses["places found"] == 0);
        // Only wide ones have a hidden room, with a door of two blocks. Its chest comes on top of the one upstairs.
        std::cout << "    " << houses["secret"] / 2 << " hidden rooms, " << houses["chest"] << " chests\n";
        CHECK(houses["secret"] >= 10 && houses["secret"] % 2 == 0 && houses["chest"] >= houses["secret"] / 2 + 20);
        auto crypts = look("crypt", 200, 99, -38, 12);
        CHECK(crypts["sign"] == 1 && crypts["bars"] > 10 && crypts["pillar"] > 10 && crypts["step"] > 20 && crypts["torch"] > 10 && crypts["tilt"] > 10 && crypts["places found"] == 1);
        auto village = look("oaks", 200, 99, -1, 20);
        CHECK(village["door"] == 12 && village["gravel"] > 200 && village["pillar"] == 1 && village["lamp"] > 5 && village["places found"] == 1);
        const auto refused = [&](const std::string& text, const std::string& problem) {
            game.write("game.txt", all + text);
            CHECK_FAILS(Playing(game.folder), problem);
        };
        refused("[building b]\nwalls = wall\nthemes = kitchen\n", "no [room kitchen]");
        refused("[village b]\nhouses = crypt\nroad = gravel\n", "no [building crypt]");
        refused("[village b]\nhouses = house\n", "what the road is made of");
    });

    test("a world can start near a structure in a certain climate, and players come back there", [] {
        TestFolder files;
        std::string all = "start = a\n[value lives]\nstart = 3\nleast = 0\nwhen least = send back\n";
        for (const char* name : {"stone", "snow", "sand", "wall", "planks", "step", "tilt", "door", "bed", "gravel"}) all += std::string("[block ") + name + "]\n";
        all += "[room home]\nfurniture = bed\n[building house]\nwalls = wall\nfloor = planks\nstairs = step\nroof stairs = tilt\ndoor = door\nthemes = home\n[village oaks]\nhouses = house\nroad = gravel\nmany = 4\nstreets = 2\n";
        files.write("structures/post.txt", "[blocks]\np = wall\n[layer]\n1 = p\n");
        files.write("game.txt", all).write("scenes/a.txt", "environment = 3D\nbiome size = 60\nclimate size = 400\n[landscape]\nsurface = stone\nhills = 4\ncaves = no\ndepth = 40\n"
            "[biome ice]\nclimate = cold\nsurface = snow\n[biome wood]\nclimate = cool\n[biome meadow]\nclimate = warm\n[biome dunes]\nclimate = hot\nsurface = sand\n"
            "[structures all]\npool = oaks, post\nevery = 200\nchance = 1\n[object hero]\ncontrols = player\nposition = 1, 0, 0\nsize = 0.6, 1.8, 0.6\n");
        SaveData saved;
        Vec3 there;
        const auto where = [](Playing& game) { return game.scene().placement(game.project().player()).position; };
        {
            Playing game(files.folder);
            game.run(0.5);
            const auto& building = game.kernel.get<WorldBuilding>();
            for (const char* climate : {"cold", "hot"}) {
                CHECK(game.say("start near oaks in " + std::string(climate)));
                there = where(game);
                const auto near = building.settlements("a", blockAt(there), 70, {"oaks"});
                CHECK(!near.empty() && building.isIn("a", near.front().middle, climate));
                game.run(1);
                CHECK(std::abs(where(game).x - there.x) < 0.1 && std::abs(where(game).y - there.y) < 0.2); // on the ground
            }
            CHECK(game.say("start near post"));
            CHECK(!building.settlements("a", blockAt(where(game)), 5, {"post"}).empty());
            CHECK(!game.say("start near house")); // these are only inside villages
            there = where(game);
            Placement away = game.scene().placement(game.project().player());
            away.position.x += 30;
            game.scene().place(game.project().player(), away);
            saved = game.project().save();
        }
        Playing again(files.folder);
        again.project().restore(saved);
        again.run(0.2);
        CHECK(std::abs(where(again).x - there.x - 30) < 0.5);
        again.say("add -3 lives");
        CHECK(std::abs(where(again).x - there.x) < 0.1 && std::abs(where(again).z - there.z) < 0.1);
        CHECK(!again.say("start near"));
    });

    return failures == 0 ? 0 : 1;
}
