// Made by AI
// Blocks that move: pistons, and carriages with everything that is built on them.

#include <array>
#include <cmath>
#include <iostream>

#include "accursed/blocks/blocks.hpp"
#include "accursed/machines/machines.hpp"
#include "accursed/motion/motion.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string parts = "[value rings]\n[block stone]\n[block crate]\n[block flower]\nsolid = no\n[block chest]\n[station chest]\nholds = 5\n[block wire]\n[block lever]\nwhen used = operate\n[block bell]\n"
                          "[machine wire]\nis = wire\n[machine lever]\nis = switch\n[machine bell]\nis = device\nwhen on = add 1 rings\n"
                          "[block piston]\n[block out]\n[machine piston]\nis = device\nlit = out\n[block arm]\n[piston piston]\narm = arm\npushes = 3\nspeed = 5\n"
                          "[block puller]\n[machine puller]\nis = device\n[piston puller]\narm = arm\npulls = yes\n"
                          "[block lift]\nwhen used = go\n[machine lift]\nis = device\n[block rail]\n[block frame]\n[carriage lift]\ntrack = rail\nglue = frame\nspeed = 4\nwaits = 0.5\nmost = 60\n";
const std::string ground = "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 8\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";

struct Workshop {
    TestFolder game;
    std::unique_ptr<Playing> playing;
    Workshop() {
        game.write("game.txt", parts).write("scenes/a.txt", ground);
        playing = std::make_unique<Playing>(game.folder);
        playing->run(0.2);
    }
    Machines& machines() { return playing->kernel.get<Machines>(); }
    Motion& motion() { return playing->kernel.get<Motion>(); }
    const BlockGrid& grid() { return *playing->kernel.get<Blocks>().find("a"); }
    void put(const BlockPlace& at, const std::string& block, int degrees = 0) {
        playing->kernel.get<Blocks>().setBlock("a", at, block == "air" ? air : *grid().kinds().find(block), blockTurn(Turn{0, static_cast<double>(degrees), 0}));
    }
    std::string block(const BlockPlace& at) { return grid().at(at) == air ? "air" : grid().kinds().kind(grid().at(at)).name; }
    Vec3 hero() { return playing->scene().placement(playing->project().player()).position; }
    void stand(const Vec3& feet) {
        const double half = playing->kernel.get<Physics>().body("a", playing->project().player()).size.y / 2;
        playing->scene().place(playing->project().player(), {{feet.x, feet.y + half + 0.01, feet.z}, {}});
    }
    double feet() { return hero().y - playing->kernel.get<Physics>().body("a", playing->project().player()).size.y / 2; }
};

} // namespace

int main() {
    test("a piston pushes what is in front of it, and one that pulls takes it back", [] {
        for (const bool pulls : {false, true}) {
            Workshop shop;
            // Its front is where z gets smaller.
            shop.put({0, 20, 1}, "lever");
            shop.put({0, 20, 0}, pulls ? "puller" : "piston");
            shop.put({0, 20, -1}, "crate");
            shop.put({0, 20, -2}, "stone");
            shop.put({0, 20, -3}, "flower");
            shop.playing->run(0.2);
            CHECK(shop.block({0, 20, -1}) == "crate" && shop.motion().moving() == 0);
            shop.machines().operate({0, 20, 1});
            shop.playing->run(0.1);
            CHECK(shop.motion().moving() == 1 && shop.block({0, 20, -1}) == "air");
            shop.playing->run(0.5);
            CHECK(shop.motion().moving() == 0 && shop.block({0, 20, -1}) == "arm" && shop.block({0, 20, -2}) == "crate");
            // The one with a piston that is lit looks different, and is still the same.
            CHECK(shop.block({0, 20, 0}) == (pulls ? "puller" : "out"));
            shop.machines().operate({0, 20, 1});
            shop.playing->run(0.6);
            CHECK(shop.block({0, 20, -1}) == (pulls ? "crate" : "air") && shop.block({0, 20, -2}) == (pulls ? "air" : "crate") && shop.block({0, 20, -3}) == (pulls ? "stone" : "stone"));
        }
    });

    test("a piston does not push too much, or a chest, and does it when that is gone", [] {
        Workshop shop;
        shop.put({0, 20, 1}, "lever");
        shop.put({0, 20, 0}, "piston");
        for (int z = -1; z >= -4; --z) shop.put({0, 20, z}, "crate");
        shop.put({5, 20, 1}, "lever");
        shop.put({5, 20, 0}, "piston");
        shop.put({5, 20, -1}, "chest");
        shop.machines().operate({0, 20, 1});
        shop.machines().operate({5, 20, 1});
        shop.playing->run(1.5);
        CHECK(shop.block({0, 20, -1}) == "crate" && shop.block({5, 20, -1}) == "chest");
        shop.put({0, 20, -4}, "air");
        shop.put({5, 20, -1}, "air");
        shop.playing->run(2.5);
        CHECK(shop.block({0, 20, -1}) == "arm" && shop.block({0, 20, -4}) == "crate" && shop.block({5, 20, -1}) == "arm");
    });

    test("a lift takes along what is glued to it and who stands on it, and comes back", [] {
        Workshop shop;
        for (int y = 0; y <= 12; ++y) shop.put({3, y, 0}, "rail");
        shop.put({4, 0, 0}, "lift");
        shop.put({5, 0, 0}, "frame");
        shop.put({6, 0, 0}, "crate");
        shop.put({5, 0, 1}, "crate");
        shop.put({5, 0, 2}, "stone"); // only touches a crate, so it stays
        shop.stand({5, 1, 0.8});
        shop.playing->run(0.3);
        CHECK(std::abs(shop.feet() - 1) < 0.05);
        CHECK(shop.playing->say("go at 4, 0, 0") && shop.motion().moving() == 1);
        double most = 0;
        for (int i = 0; i < 60; ++i) {
            const double before = shop.feet();
            shop.playing->run(1.0 / 60);
            most = std::max(most, std::abs(shop.feet() - before));
        }
        CHECK(shop.feet() > 4 && shop.feet() < 6 && most < 0.15);
        CHECK(shop.motion().moving() == 1 && shop.block({6, 0, 0}) == "air" && shop.block({5, 0, 2}) == "stone");
        shop.playing->run(3);
        CHECK(shop.motion().moving() == 0 && shop.block({4, 12, 0}) == "lift" && shop.block({5, 12, 0}) == "frame" && shop.block({6, 12, 0}) == "crate" && shop.block({5, 12, 1}) == "crate");
        CHECK(std::abs(shop.feet() - 13) < 0.05 && std::abs(shop.hero().z - 0.8) < 0.05);
        // A signal at the top sends it down again, after the time that it waits.
        shop.put({4, 12, -1}, "lever");
        shop.machines().operate({4, 12, -1});
        shop.playing->run(0.3);
        CHECK(shop.motion().moving() == 0);
        shop.playing->run(4);
        CHECK(shop.block({4, 0, 0}) == "lift" && shop.block({6, 0, 0}) == "crate" && std::abs(shop.feet() - 1) < 0.05);
        CHECK(shop.block({4, 12, -1}) == "lever"); // the lever is no part of it
    });

    test("a train goes around corners, stops in front of a wall, and goes on in a saved game", [] {
        Workshop shop;
        for (int x = 0; x <= 10; ++x) shop.put({x, 10, 0}, "rail");
        for (int z = 1; z <= 8; ++z) shop.put({10, 10, z}, "rail");
        shop.put({0, 11, 0}, "lift");
        shop.put({0, 12, 0}, "frame");
        CHECK(shop.motion().go({0, 11, 0}));
        shop.playing->run(1.4);
        const SaveData saved = shop.playing->project().save();
        shop.playing->run(4.5);
        CHECK(shop.motion().moving() == 0 && shop.block({10, 11, 8}) == "lift" && shop.block({10, 12, 8}) == "frame" && shop.block({0, 11, 0}) == "air");
        Playing again(shop.game.folder);
        again.project().restore(saved);
        again.run(1.0 / 60);
        const BlockGrid& grid = *again.kernel.get<Blocks>().find("a");
        const auto count = [&](const std::string& name) {
            int all = 0;
            for (const auto& [place, change] : grid.changes()) all += change.block == *grid.kinds().find(name);
            return all;
        };
        CHECK(again.kernel.get<Motion>().moving() == 1 && count("lift") == 0);
        again.run(4.5);
        CHECK(again.kernel.get<Motion>().moving() == 0 && count("lift") == 1 && count("frame") == 1 && grid.at({10, 11, 8}) == *grid.kinds().find("lift"));
        // Something in the way.
        shop.put({5, 12, 0}, "stone");
        CHECK(shop.motion().go({10, 11, 8}));
        shop.playing->run(6);
        CHECK(shop.block({6, 11, 0}) == "lift" && shop.block({6, 12, 0}) == "frame" && shop.block({5, 12, 0}) == "stone");
    });

    test("something that is too large stays, and moving a lot takes little time", [] {
        Workshop shop;
        for (int x = 0; x <= 20; ++x) shop.put({x, 20, 0}, "rail");
        shop.put({0, 21, 0}, "lift");
        for (int i = 1; i <= 30; ++i) shop.put({0, 21 + i, 0}, "frame");
        for (int i = 1; i <= 29; ++i) shop.put({0, 21 + i, 1}, "crate");
        CHECK(shop.motion().go({0, 21, 0}));
        const auto start = std::chrono::steady_clock::now();
        shop.playing->run(2);
        const double each = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count() / 120;
        std::cout << "      " << each << " ms for each frame\n";
        CHECK(each < 8);
        shop.playing->run(4);
        CHECK(shop.block({20, 21, 0}) == "lift" && shop.block({20, 50, 1}) == "crate");
        shop.put({20, 51, 1}, "crate");
        shop.put({20, 52, 0}, "crate");
        CHECK(!shop.motion().go({20, 21, 0}));
    });

    return failures == 0 ? 0 : 1;
}
