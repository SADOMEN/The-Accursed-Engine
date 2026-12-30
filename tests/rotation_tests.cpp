// Made by AI
// Shafts, cogwheels and gearboxes that turn together, what turns them, and what they move.

#include <chrono>
#include <cmath>
#include <thread>

#include "accursed/belts/belts.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/processing/processing.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rotation/rotation.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "[item ore]\n[item dust]\n[item log]\n[item axe]\n[item rock]\n[block stone]\nitem = rock\nhardness = 1\n[block chest]\n[station chest]\nholds = 30\n[fluid water]\n"
    "[block shaft]\nmodel = rod\nturns parts = rod\n[turning shaft]\n"
    "[block cog]\n[turning cog]\nis = cogwheel\n[block large]\n[turning large]\nis = large cogwheel\n[block box]\n[turning box]\nis = gearbox\n"
    "[block pulley]\n[turning pulley]\nis = belt wheel\nreaches = 6\n[block clutch]\n[block clutch_on]\n[machine clutch]\nis = device\nlit = clutch_on\n[turning clutch]\nis = clutch\n"
    "[block reverser]\n[block reverser_on]\n[machine reverser]\nis = device\nlit = reverser_on\n[turning reverser]\nis = reverser\n[block lever]\n[machine lever]\nis = switch\n"
    "[block motor]\n[turning motor]\nis = source\nspeed = 32\nstrength = 4\n[block fast]\n[turning fast]\nis = source\nspeed = 64\nstrength = 4\n"
    "[block crank]\nwhen used = crank\n[turning crank]\nis = source\ndriven by = hand\nspeed = 32\nstrength = 2\nseconds = 2\n"
    "[block wheel]\n[turning wheel]\nis = source\ndriven by = water\nspeed = 8\nstrength = 32\n"
    "[block mill]\n[turning mill]\nis = source\ndriven by = wind\nspeed = 8\nstrength = 4\n[block sail]\nmodel = rod\nturns parts = rod\n[turning sail]\nis = sail\n"
    "[block press]\n[station press]\nholds = 20\n[turning press]\nis = user\nload = 2\nleast speed = 10\n[recipe dust]\nneeds = 1 ore\nmakes = 1 dust\nstation = press\nseconds = 1\n"
    "[block generator]\n[station generator]\ngives power = 20\n[turning generator]\nis = user\nload = 1\nruns = make power\n[recipe make power]\nmakes = nothing\nstation = generator\nseconds = 1\n"
    "[block cable]\n[line cable]\ncarries = power\n[block oven]\n[station oven]\nholds = 20\npower = 10\n[recipe rock]\nneeds = 1 ore\nmakes = 1 rock\nstation = oven\nseconds = 1\n"
    "[block drill]\n[turning drill]\nis = drill\nload = 2\ndigs = 4\n[block saw]\n[turning saw]\nis = drill\nload = 1\ndigs = 8\ntool = axe\nfells trees = yes\n"
    "[block trunk]\nitem = log\nhardness = 1\ntool = axe\ntree = trunk\n[block leaf]\ntree = leaves\n[tool axe]\ndigs = axe\n"
    "[block belt]\n[conveyor belt]\nspeed = 2\nturns = yes\n[turning belt]\nis = chain\naround = side\nload = 0.1\n"
    "[block pusher]\n[block pusher_arm]\n[machine pusher]\nis = device\n[piston pusher]\narm = pusher_arm\nturns = yes\n[turning pusher]\nis = user\naround = side\n";
const std::string ground = "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 12\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";
const std::string rod = "[part rod]\nposition = 0, 0.5, 0\nsize = 0.2, 0.2, 1\n";

struct Shop {
    TestFolder game;
    std::unique_ptr<Playing> playing;
    explicit Shop(const std::string& more = "") {
        game.write("game.txt", more + rules).write("scenes/a.txt", ground).write("models/rod.txt", rod);
        playing = std::make_unique<Playing>(game.folder);
        playing->run(0.2);
    }
    Rotation& turning() { return playing->kernel.get<Rotation>(); }
    Processing& work() { return playing->kernel.get<Processing>(); }
    const BlockGrid& grid() { return *playing->kernel.get<Blocks>().find("a"); }
    // Without turning, a shaft goes along z.
    void put(const BlockPlace& at, const std::string& block, const Turn& turn = {}) {
        playing->kernel.get<Blocks>().setBlock("a", at, block == "air" ? air : *grid().kinds().find(block), blockTurn(turn));
    }
    std::string name(const BlockPlace& at) { return grid().at(at) == air ? "air" : grid().kinds().kind(grid().at(at)).name; }
    double speed(const BlockPlace& at) { return turning().speedAt(at); }
    int inside(const BlockPlace& at, const std::string& item) {
        const auto all = work().state(at).inside;
        return all.contains(item) ? all.at(item) : 0;
    }
};
const Turn alongX{0, 90, 0}, alongY{90, 0, 0};
int port() {
    static int last = 38300 + static_cast<int>(std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 8000);
    return ++last;
}

} // namespace

int main() {
    test("shafts pass turning on, cogwheels turn the other way, and a large one makes it faster", [] {
        Shop shop;
        shop.put({0, 20, 0}, "motor");
        for (int z = 1; z <= 40; ++z) shop.put({0, 20, z}, "shaft");
        shop.playing->run(1);
        CHECK(shop.speed({0, 20, 40}) == 32 && shop.turning().parts() == 41);
        shop.put({0, 20, 41}, "cog");
        shop.put({1, 20, 41}, "cog");
        shop.put({0, 20, 42}, "large");
        shop.put({1, 21, 42}, "cog");
        shop.put({5, 20, 41}, "shaft"); // not joined
        CHECK(shop.speed({0, 20, 41}) == 32 && shop.speed({1, 20, 41}) == -32 && shop.speed({1, 21, 42}) == -64 && shop.speed({5, 20, 41}) == 0);
        shop.put({0, 20, 20}, "shaft", alongX); // across, so it joins nothing
        CHECK(shop.speed({0, 20, 40}) == 0 && shop.speed({0, 20, 19}) == 32);
        shop.put({0, 20, 20}, "shaft");
        CHECK(shop.speed({0, 20, 40}) == 32);
        shop.put({0, 20, 0}, "air");
        CHECK(shop.speed({0, 20, 40}) == 0);
    });

    test("a gearbox, a belt, a clutch and a reverser", [] {
        Shop shop;
        shop.put({0, 20, 0}, "motor");
        shop.put({0, 20, 1}, "box"); // flat, around y
        shop.put({0, 20, 1}, "box", alongY);
        shop.put({1, 20, 1}, "shaft", alongX);
        shop.put({-1, 20, 1}, "shaft", alongX);
        shop.put({0, 20, 2}, "shaft");
        shop.playing->run(0.1);
        const double right = shop.speed({1, 20, 1}), left = shop.speed({-1, 20, 1}), on = shop.speed({0, 20, 2});
        CHECK(std::abs(right) == 32 && left == -right && on == -32);
        // From there around the corner to another box and back is one way only.
        shop.put({2, 20, 1}, "pulley", alongX);
        shop.put({2, 25, 1}, "pulley", alongX);
        shop.put({2, 25, 8}, "pulley", alongX); // too far
        CHECK(shop.speed({2, 25, 1}) == right && shop.speed({2, 25, 8}) == 0);
        shop.put({2, 23, 1}, "pulley", alongX);
        CHECK(shop.speed({2, 25, 1}) == right && shop.speed({2, 23, 1}) == right);

        for (const std::string part : {"clutch", "reverser"}) {
            Shop other;
            other.put({0, 20, 0}, "motor");
            other.put({0, 20, 1}, part, {0, 180, 0}); // its back is towards the motor
            other.put({0, 20, 2}, "shaft");
            other.playing->run(0.1);
            CHECK(other.speed({0, 20, 2}) == 32);
            other.put({0, 21, 1}, "lever");
            CHECK(other.playing->say("operate at 0, 21, 1"));
            other.playing->run(0.5);
            CHECK(other.name({0, 20, 1}) == part + "_on" && other.speed({0, 20, 2}) == (part == "clutch" ? 0 : -32));
            CHECK(other.playing->say("operate at 0, 21, 1"));
            other.playing->run(0.5);
            CHECK(other.speed({0, 20, 2}) == 32);
        }
    });

    test("too much load stops everything, and parts that go against each other are jammed", [] {
        Shop shop;
        shop.put({0, 20, 0}, "motor"); // 128 strong
        shop.put({0, 20, 1}, "press");
        shop.put({0, 20, 2}, "press");
        CHECK(shop.speed({0, 20, 2}) == 0 || shop.turning().state({0, 20, 2}).load == 128);
        shop.playing->run(1);
        CHECK(shop.speed({0, 20, 2}) == 32 && shop.turning().state({0, 20, 2}).strength == 128);
        shop.put({0, 20, 3}, "press");
        CHECK(shop.speed({0, 20, 2}) == 0 && shop.turning().state({0, 20, 0}).tooMuch());
        shop.put({0, 20, 4}, "motor");
        shop.playing->run(1);
        CHECK(shop.speed({0, 20, 2}) == 32 && !shop.turning().state({0, 20, 0}).tooMuch());
        // The faster one is what counts, and all of them help.
        shop.put({0, 20, 4}, "fast");
        shop.playing->run(1);
        CHECK(shop.speed({0, 20, 2}) == 64);
        shop.put({0, 20, 3}, "air");

        // Three cogwheels in a circle cannot turn. Here two on one shaft, with two others beside them that are one shaft too.
        Shop other;
        other.put({0, 20, 0}, "motor");
        other.put({0, 20, 1}, "cog");
        other.put({1, 20, 1}, "cog");
        other.put({0, 20, 2}, "pulley");
        other.playing->run(1);
        CHECK(other.speed({1, 20, 1}) == -32);
        other.put({1, 20, 2}, "pulley");
        CHECK(other.speed({1, 20, 1}) == 0 && other.turning().state({0, 20, 0}).jammed);
        other.put({1, 20, 2}, "air");
        CHECK(other.speed({1, 20, 1}) == -32 && !other.turning().state({0, 20, 0}).jammed);
    });

    test("a crank, a water wheel and a windmill", [] {
        Shop shop;
        shop.put({0, 20, 0}, "crank");
        shop.put({0, 20, 1}, "shaft");
        CHECK(shop.speed({0, 20, 1}) == 0);
        CHECK(shop.playing->kernel.get<Commands>().run("crank", {.scene = "a", .player = shop.playing->project().player(), .at = Vec3{0, 20.5, 0}}));
        shop.playing->run(1);
        CHECK(shop.speed({0, 20, 1}) == 32);
        shop.playing->run(1.5);
        CHECK(shop.speed({0, 20, 1}) == 0);

        shop.put({5, 20, 0}, "wheel");
        shop.playing->run(1);
        CHECK(shop.speed({5, 20, 0}) == 0);
        shop.put({5, 18, 0}, "stone");
        shop.put({5, 19, 0}, "water 8");
        shop.playing->run(0.6);
        CHECK(shop.speed({5, 20, 0}) == 8);

        shop.put({10, 20, 0}, "mill"); // its front is at -z
        shop.playing->run(1);
        CHECK(shop.speed({10, 20, 0}) == 0);
        for (int x = 7; x <= 13; ++x) shop.put({x, 20, -1}, "sail");
        for (int y = 17; y <= 23; ++y) shop.put({10, y, -1}, "sail");
        shop.playing->run(1.2);
        CHECK(shop.speed({10, 20, 0}) == 8 && shop.turning().state({10, 20, 0}).strength == 8 * 4 * 13);
        shop.put({10, 20, -1}, "air");
        shop.playing->run(1.2);
        CHECK(shop.speed({10, 20, 0}) == 0);
    });

    test("a press works as fast as it is turned, and a generator makes power out of it", [] {
        Shop shop;
        shop.put({0, 20, 1}, "press");
        CHECK(shop.work().put({0, 20, 1}, "ore", 12) == 12 && shop.work().keep({0, 20, 1}, "dust"));
        shop.playing->run(2);
        CHECK(shop.inside({0, 20, 1}, "dust") == 0 && shop.work().state({0, 20, 1}).waits == "turning");
        shop.put({0, 20, 0}, "motor");
        shop.playing->run(6.5); // at half speed
        const int slow = shop.inside({0, 20, 1}, "dust");
        CHECK(slow == 3);
        shop.put({0, 20, 0}, "fast");
        shop.playing->run(4.2);
        CHECK(shop.inside({0, 20, 1}, "dust") >= slow + 4);
        shop.put({0, 20, 0}, "air");
        shop.playing->run(1);
        const int now = shop.inside({0, 20, 1}, "dust");
        shop.playing->run(3);
        CHECK(shop.inside({0, 20, 1}, "dust") == now);

        Shop other;
        other.put({0, 20, 1}, "generator");
        other.put({1, 20, 1}, "cable");
        other.put({2, 20, 1}, "oven");
        CHECK(other.work().put({2, 20, 1}, "ore", 5) == 5 && other.work().keep({2, 20, 1}, "rock"));
        other.playing->run(1.5);
        CHECK(other.work().state({2, 20, 1}).waits == "power");
        other.put({0, 20, 0}, "motor");
        other.playing->run(4);
        CHECK(other.inside({2, 20, 1}, "rock") >= 2);
        const SaveData saved = other.playing->project().save();
        other.playing->project().restore(saved);
        other.playing->run(3.5);
        CHECK(other.inside({2, 20, 1}, "rock") == 5);
    });

    test("a drill digs into a chest, and a saw takes a whole tree", [] {
        Shop shop;
        shop.put({0, 20, 2}, "motor");
        shop.put({0, 20, 1}, "drill"); // its front is at -z
        shop.put({0, 20, 0}, "stone");
        shop.playing->run(3);
        CHECK(shop.name({0, 20, 0}) == "stone"); // nowhere to put it
        shop.put({1, 20, 1}, "chest");
        shop.playing->run(2);
        CHECK(shop.name({0, 20, 0}) == "air" && shop.inside({1, 20, 1}, "rock") == 1);

        shop.put({10, 20, 2}, "motor");
        shop.put({10, 20, 1}, "saw");
        shop.put({11, 20, 1}, "chest");
        shop.put({10, 20, 0}, "stone");
        shop.playing->run(2);
        CHECK(shop.name({10, 20, 0}) == "stone"); // not with a saw
        for (int y = 20; y < 25; ++y) shop.put({10, y, 0}, "trunk");
        for (int x = 9; x <= 11; ++x) shop.put({x, 25, 0}, "leaf");
        shop.playing->run(2);
        CHECK(shop.inside({11, 20, 1}, "log") == 5 && shop.name({10, 24, 0}) == "air" && shop.name({9, 25, 0}) == "air" && shop.name({10, 25, 0}) == "air");
    });

    test("conveyors and pistons that need turning", [] {
        Shop shop;
        shop.put({0, 20, 0}, "chest");
        for (int z = -1; z >= -4; --z) shop.put({0, 20, z}, "belt");
        shop.put({0, 20, -5}, "chest");
        CHECK(shop.work().put({0, 20, 0}, "ore", 4) == 4);
        shop.playing->run(3);
        CHECK(shop.inside({0, 20, -5}, "ore") == 0);
        shop.put({1, 20, -2}, "fast", alongX); // turns one of them, and they turn each other
        CHECK(shop.speed({0, 20, -4}) == 0 || std::abs(shop.speed({0, 20, -4})) == 64);
        shop.playing->run(6);
        CHECK(shop.inside({0, 20, -5}, "ore") == 4);

        shop.put({8, 20, 0}, "pusher");
        shop.put({8, 21, 0}, "lever");
        CHECK(shop.playing->say("operate at 8, 21, 0"));
        shop.playing->run(1);
        CHECK(shop.name({8, 20, -1}) == "air");
        shop.put({9, 20, 0}, "motor", alongX);
        shop.playing->run(1.5);
        CHECK(shop.name({8, 20, -1}) == "pusher_arm");
    });

    test("a thousand cogwheels are quick, also when one is taken away", [] {
        Shop shop;
        shop.put({0, 20, -1}, "motor");
        for (int x = 0; x < 40; ++x) {
            for (int y = 20; y < 60; ++y) shop.put({x, y, 0}, "cog");
        }
        shop.playing->run(0.6);
        CHECK(std::abs(shop.speed({39, 59, 0})) == 32);
        const auto began = std::chrono::steady_clock::now();
        shop.put({20, 40, 0}, "air");
        CHECK(std::abs(shop.speed({39, 59, 0})) == 32);
        const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        std::cout << "one of 1600 changed: " << took * 1000 << " ms\n";
        CHECK(took < 0.1);
    });

    test("a guest sees it turn, and can use the crank", [] {
        Shop host("start = a\n[network]\nport = " + std::to_string(port()) + "\nreach = this computer\n");
        Playing ann(host.game.folder);
        const auto run = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host.playing->run(1.0 / 60);
                ann.run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        host.put({0, 0, 3}, "motor");
        host.put({0, 0, 4}, "shaft");
        host.put({2, 0, 3}, "crank");
        CHECK(host.playing->say("host") && ann.say("nickname Ann; join 127.0.0.1"));
        run(1.5);
        Rotation& hers = ann.kernel.get<Rotation>();
        CHECK(hers.speedAt({0, 0, 4}) == 32 && hers.speedAt({2, 0, 3}) == 0);
        CHECK(ann.kernel.get<Commands>().run("crank", {.scene = "a", .player = ann.project().player(), .at = Vec3{2, 0.5, 3}}));
        run(0.6);
        CHECK(hers.speedAt({2, 0, 3}) == 32 && host.speed({2, 0, 3}) == 32);
        run(2.5);
        CHECK(hers.speedAt({2, 0, 3}) == 0);
    });

    test("mistakes in turning parts say where they are", [] {
        for (const std::string wrong : {"[turning ghost]\n", "[block a]\n[turning a]\nis = round\n", "[block a]\n[turning a]\nis = source\ndriven by = station\n", "[block a]\n[turning a]\nis = user\nruns = nothing much\n", "[block a]\n[conveyor a]\nturns = yes\n", "[block a]\nmodel = rod\nturns parts = wheel\n"}) {
            TestFolder game;
            game.write("game.txt", "[block stone]\n" + wrong).write("scenes/a.txt", ground).write("models/rod.txt", rod);
            std::string problem;
            try {
                Playing playing(game.folder);
                playing.run(0.1);
                problem = playing.project().problem();
            } catch (const std::exception& error) {
                problem = error.what();
            }
            CHECK(problem.find("game.txt, line") != std::string::npos);
        }
    });

    return failures == 0 ? 0 : 1;
}
