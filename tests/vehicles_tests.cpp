// Made by AI
// Vehicles and animals that players ride: on land, on water, in it and in the air.

#include <cmath>
#include <iostream>

#include "accursed/blocks/blocks.hpp"
#include "accursed/fluids/fluids.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/input/input.hpp"
#include "accursed/network/network.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/project.hpp"
#include "accursed/vehicles/vehicles.hpp"
#include "playing.hpp"

#include <chrono>
#include <thread>

using namespace accursed;

namespace {

const std::string rules = "[value tamed]\n[value thrown]\n[item coal]\n[item boat]\n[item car]\n[block stone]\n[block wall]\n[fluid water]\n"
                          "[vehicle boat]\nitem = boat\nmoves = water\nspeed = 6\nseats = 0, 0.2, -0.3 | 0, 0.2, 0.5\n"
                          "[vehicle car]\nitem = car\nspeed = 12\nfuel = 2 coal\nseats = 0, 0.3, 0\n"
                          "[vehicle plane]\nmoves = plane\nspeed = 20\nclimbs = 8\n"
                          "[vehicle balloon]\nmoves = balloon\nspeed = 5\nclimbs = 3\n"
                          "[vehicle diver]\nmoves = under water\nspeed = 5\nclimbs = 3\n"
                          "[vehicle horse]\nmoves = animal\nspeed = 9\njump = 10\nwhen tamed = add 1 tamed\n"
                          "[vehicle bull]\nmoves = animal\nthrows off = 0.95\nwhen thrown = add 1 thrown\n";
const std::string thing = "starts = no\nbody = moving\nwhen used = ride\nwhen hit = pack up\n";
const std::string scene = "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 40\n[object hero]\ncontrols = player\nposition = 0, 0, 0\nspeed = 6\n"
                          "[object boat]\nsize = 1, 0.6, 2\n" + thing + "[object car]\nsize = 1.4, 1, 1.4\n" + thing + "[object plane]\nsize = 1.4, 1, 1.4\n" + thing + "[object balloon]\nsize = 1.4, 2, 1.4\n" + thing + "[object diver]\nsize = 1.4, 1.5, 1.4\n" + thing +
                          "[object horse]\nmodel = beast\ncontrols = npc\nstarts = no\nwanders = 10\nspeed = 5\nwhen used = ride\n[object bull]\nmodel = beast\ncontrols = npc\nstarts = no\nwhen used = ride\n";

const std::string beast = "[part body]\nposition = 0, 1, 0\nsize = 0.5, 0.8, 0.9\n[part front left leg]\nposition = -0.2, 0.3, -0.35\nsize = 0.15, 0.6, 0.15\n[part back right leg]\nposition = 0.2, 0.3, 0.35\nsize = 0.15, 0.6, 0.15\n";

struct Trip {
    TestFolder game;
    std::unique_ptr<Playing> playing;
    explicit Trip(const std::string& more = "") {
        game.write("game.txt", more + rules).write("scenes/a.txt", scene).write("models/beast.txt", beast);
        playing = std::make_unique<Playing>(game.folder);
        playing->run(0.3);
    }
    Vehicles& vehicles() { return playing->kernel.get<Vehicles>(); }
    // Makes one next to the player and gets on.
    void on(const std::string& name, const Vec3& at) {
        (void)playing->project().make(name, &at);
        playing->run(0.1);
        CHECK(vehicles().ride(name) && vehicles().riding() == name);
        playing->run(0.1);
    }
    void hold(const std::string& key, double seconds) {
        playing->key(key, true);
        playing->run(seconds);
        playing->key(key, false);
    }
    // A lake in the ground, deep enough to dive.
    void lake() {
        const BlockGrid& grid = *playing->kernel.get<Blocks>().find("a");
        const BlockId water = *grid.kinds().find("water 8");
        for (int x = -20; x <= 20; ++x) {
            for (int z = -30; z <= 6; ++z) {
                for (int y = -8; y < 0; ++y) playing->kernel.get<Blocks>().setBlock("a", {x, y, z}, water);
            }
        }
    }
    double far(const std::string& name) {
        const Vec3 at = playing->at(name);
        return std::hypot(at.x, at.z);
    }
};

int port() {
    static int last = 47300 + static_cast<int>(std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 8000);
    return ++last;
}

} // namespace

int main() {
    test("a car drives, turns, burns fuel, climbs a step and stops at a wall", [] {
        Trip trip;
        trip.on("car", {2, 0.55, 0});
        CHECK(trip.playing->at("car").y < 0.6);
        trip.hold("w", 1);
        CHECK(trip.far("car") < 2.5); // without fuel
        trip.playing->say("give 5 coal");
        for (int x = -3; x < 8; ++x) CHECK(trip.playing->say("set block wall at " + std::to_string(x) + ", 0, -10"));
        for (int x = -3; x < 8; ++x) CHECK(trip.playing->say("set block wall at " + std::to_string(x) + ", 0, -25; set block wall at " + std::to_string(x) + ", 1, -25; set block wall at " + std::to_string(x) + ", 2, -25"));
        trip.hold("w", 3.5);
        const Vec3 at = trip.playing->at("car");
        CHECK(at.z < -20 && at.z > -25 && std::abs(at.x - 2) < 0.1 && at.y < 1.6);
        CHECK(trip.playing->value("coal") == "3" && trip.playing->value("riding") == "car");
        const Vec3 me = trip.playing->at("hero");
        CHECK(std::abs(me.x - at.x) < 0.3 && std::abs(me.z - at.z) < 0.3);
        // Back and around.
        trip.hold("s", 1);
        trip.playing->key("a", true);
        trip.hold("w", 2);
        trip.playing->key("a", false);
        CHECK(std::abs(trip.playing->at("car").x - 2) > 1);
        trip.playing->press("x");
        CHECK(trip.vehicles().riding().empty());
        trip.playing->run(1.5);
        const Vec3 left = trip.playing->at("car"), walked = trip.playing->at("hero");
        CHECK(std::hypot(left.x - walked.x, left.z - walked.z) > 0.8 && walked.y > 0);
        trip.hold("w", 0.5);
        CHECK(std::hypot(trip.playing->at("hero").x - walked.x, trip.playing->at("hero").z - walked.z) > 1);
        CHECK(std::hypot(left.x - trip.playing->at("car").x, left.z - trip.playing->at("car").z) < 0.01);
    });

    test("a boat floats, and is slow on land", [] {
        Trip trip;
        trip.lake();
        trip.on("boat", {0, 0.5, -4});
        trip.playing->run(2);
        const double y = trip.playing->at("boat").y;
        CHECK(y > -0.5 && y < 0.3);
        trip.hold("w", 2);
        CHECK(trip.playing->at("boat").z < -11 && std::abs(trip.playing->at("boat").y - y) < 0.15);
        trip.hold("s", 1);
        trip.playing->key("a", true);
        trip.hold("w", 0.5);
        trip.playing->key("a", false);
        trip.vehicles().getOff();
        trip.playing->run(0.2);
        CHECK(trip.vehicles().riding().empty() && trip.playing->failed.empty());
        Trip dry;
        dry.on("boat", {2, 0.4, 0});
        dry.hold("w", 2);
        CHECK(dry.playing->at("boat").z > -4);
    });

    test("a plane needs speed to fly, a balloon does not, and one under water dives and comes up", [] {
        Trip trip;
        trip.on("plane", {2, 0.55, 0});
        trip.hold("space", 1);
        CHECK(trip.playing->at("plane").y < 1);
        trip.hold("w", 2);
        trip.playing->run(2);
        trip.hold("space", 3);
        trip.playing->run(1);
        const double high = trip.playing->at("plane").y;
        CHECK(high > 10);
        trip.playing->run(2);
        CHECK(std::abs(trip.playing->at("plane").y - high) < 2); // it goes on by itself
        trip.hold("s", 2);
        trip.playing->run(6);
        CHECK(trip.playing->at("plane").y < 1);

        Trip other;
        other.on("balloon", {2, 1.05, 0});
        other.hold("space", 3);
        const double up = other.playing->at("balloon").y;
        CHECK(up > 7);
        other.playing->run(2);
        CHECK(std::abs(other.playing->at("balloon").y - up) < 1);
        other.hold("w", 2);
        CHECK(other.playing->at("balloon").z < -5);
        other.vehicles().getOff();
        other.playing->run(12);
        CHECK(other.playing->at("balloon").y < 1.5);

        Trip wet;
        wet.lake();
        wet.on("diver", {0, 0.8, -4});
        wet.playing->run(1.5);
        CHECK(wet.playing->at("diver").y > -1.5);
        wet.hold("shift", 2);
        const double deep = wet.playing->at("diver").y;
        CHECK(deep < -4);
        wet.playing->run(1);
        CHECK(std::abs(wet.playing->at("diver").y - deep) < 0.6);
        wet.hold("w", 1.5);
        wet.hold("space", 4);
        CHECK(wet.playing->at("diver").y > -1.5 && wet.playing->at("diver").y < 0.6 && wet.playing->at("diver").z < -8);
    });

    test("an animal becomes tame or throws its rider off, jumps, and stays where it is left", [] {
        Trip trip;
        trip.on("horse", {2, 0.75, 0});
        trip.hold("w", 2);
        CHECK(trip.playing->at("horse").z < -9);
        trip.playing->key("space", true);
        trip.playing->run(0.25);
        trip.playing->key("space", false);
        CHECK(trip.playing->at("horse").y > 1.5);
        trip.playing->run(2);
        CHECK(trip.playing->value("tamed") == "1" && trip.vehicles().riding() == "horse");
        const SaveData saved = trip.playing->project().save();
        trip.vehicles().getOff();
        trip.playing->run(0.5);
        const Vec3 left = trip.playing->at("horse");
        trip.playing->run(6);
        CHECK(std::hypot(left.x - trip.playing->at("horse").x, left.z - trip.playing->at("horse").z) < 0.3);
        trip.playing->project().restore(saved);
        trip.playing->run(6);
        CHECK(trip.vehicles().riding().empty() && std::hypot(left.x - trip.playing->at("horse").x, left.z - trip.playing->at("horse").z) < 3);
        CHECK(trip.vehicles().ride("horse"));
        trip.playing->run(4);
        CHECK(trip.playing->value("tamed") == "1"); // it already was

        Trip wild;
        int tries = 0;
        const Vec3 at{2, 0.75, 0};
        (void)wild.playing->project().make("bull", &at);
        wild.playing->run(0.2);
        for (; tries < 4 && wild.playing->value("thrown") == "0"; ++tries) {
            (void)wild.vehicles().ride("bull");
            wild.playing->run(3.5);
        }
        CHECK(wild.playing->value("thrown") == "1" && wild.vehicles().riding().empty());
    });

    test("a vehicle is an item, and is saved with its fuel", [] {
        Trip trip;
        trip.playing->say("give 1 car; give 1 coal");
        const Vec3 at{2, 0.55, 0};
        (void)trip.playing->project().make("car", &at);
        trip.playing->run(0.2);
        CHECK(trip.vehicles().ride("car"));
        trip.playing->run(0.1);
        trip.hold("w", 0.5);
        CHECK(trip.playing->value("ride fuel") == "2");
        const SaveData saved = trip.playing->project().save();
        CHECK(saved.contains("vehicles") && saved.at("vehicles").contains("car"));
        const ObjectId id = trip.playing->project().find("car")->id;
        Commands& commands = trip.playing->kernel.get<Commands>();
        CHECK(commands.run("pack up", {"a", trip.playing->project().player(), id}) && trip.playing->value("car") == "1"); // somebody is in it
        trip.vehicles().getOff();
        CHECK(commands.run("pack up", {"a", trip.playing->project().player(), id}) && trip.playing->value("car") == "2");
        trip.playing->project().restore(saved);
        trip.playing->run(0.3);
        CHECK(trip.vehicles().ride("car") && trip.playing->value("ride fuel") == "2" && trip.playing->value("car") == "1");
    });

    test("a vehicle is put down where the player points, and only for its item", [] {
        Trip trip;
        trip.playing->run(1);
        // Somewhere on the ground that is close enough.
        for (double y = 40; y < 350 && !trip.playing->project().pointed(false); y += 20) {
            trip.playing->kernel.get<Input>().setPointer({250, y});
            trip.playing->run(0.05);
        }
        CHECK(trip.playing->project().pointed(false).has_value());
        trip.playing->say("launch car");
        CHECK(!trip.playing->project().find("car"));
        trip.playing->say("give 2 car; launch car");
        trip.playing->run(0.5);
        CHECK(trip.playing->project().find("car") && trip.playing->value("car") == "1" && trip.playing->failed.empty());
        CHECK(trip.vehicles().ride("car"));
    });

    test("a guest drives, and the host rides along", [] {
        const std::string both = "start = a\n[network]\nport = " + std::to_string(port()) + "\nreach = this computer\n";
        Trip host(both);
        Playing ann(host.game.folder);
        const auto run = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host.playing->run(1.0 / 60);
                ann.run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        CHECK(host.playing->say("host"));
        CHECK(ann.say("nickname Ann; join 127.0.0.1"));
        run(1);
        const Vec3 at{2, 0.5, 0};
        (void)host.playing->project().make("boat", &at);
        run(0.5);
        Vehicles& hers = ann.kernel.get<Vehicles>();
        CHECK(ann.project().find("boat") && hers.ride("boat"));
        run(0.4);
        CHECK(hers.riding() == "boat");
        CHECK(host.vehicles().ride("boat"));
        run(0.2);
        const double from = host.playing->at("boat").z;
        ann.key("w", true);
        run(2);
        ann.key("w", false);
        run(0.5);
        const Vec3 there = host.playing->at("boat"), here = ann.at("boat");
        CHECK(there.z < from - 1 && std::abs(there.z - here.z) < 0.4);
        CHECK(std::abs(ann.at("hero").z - here.z) < 0.6 && std::abs(host.playing->at("hero").z - there.z) < 0.8);
        hers.getOff();
        run(0.4);
        CHECK(hers.riding().empty() && host.vehicles().riding() == "boat");
    });

    test("mistakes in vehicles say where they are", [] {
        for (const std::string wrong : {"[vehicle ghost]\n", "[vehicle hero]\n", "[vehicle boat2]\nmoves = sideways\n"}) {
            TestFolder game;
            game.write("game.txt", wrong).write("scenes/a.txt", "environment = 3D\n[object hero]\ncontrols = player\n[object boat2]\nbody = moving\n");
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
