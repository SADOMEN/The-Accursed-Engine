// Made by AI
// Machines made of blocks: signals, gates, clocks, and one with a million parts.

#include <algorithm>
#include <chrono>
#include <iostream>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/machines/machines.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string parts = "[value rings]\n[value last]\n"
                          "[block stone]\n[block wire]\n[block hot]\n[block lever]\nwhen used = operate\n[block button]\n[block clock]\n[block and]\n[block or]\n[block not]\n[block xor]\n[block memory]\n[block delay]\n[block lamp]\n[block bright]\n[block bell]\n[block first]\n[block second]\n"
                          "[machine wire]\nis = wire\nlit = hot\n[machine lever]\nis = switch\n[machine button]\nis = button\nwait = 0.5\n[machine clock]\nis = clock\nevery = 0.4\n"
                          "[machine and]\nis = and\n[machine or]\nis = or\n[machine not]\nis = not\n[machine xor]\nis = xor\n[machine memory]\nis = memory\n[machine delay]\nis = delay\nwait = 1\n"
                          "[machine lamp]\nis = device\nlit = bright\n[machine bell]\nis = device\nwhen on = add 1 rings\n[machine first]\nis = device\nwhen on = set last to 1\n[machine second]\nis = device\nwhen on = set last to 2\n";
const std::string ground = "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 8\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";

// Everything is built in the air, so that nothing else is next to it.
struct Workshop {
    TestFolder game;
    std::unique_ptr<Playing> playing;
    Workshop() {
        game.write("game.txt", parts).write("scenes/a.txt", ground);
        playing = std::make_unique<Playing>(game.folder);
    }
    Machines& machines() { return playing->kernel.get<Machines>(); }
    const BlockGrid& grid() { return *playing->kernel.get<Blocks>().find("a"); }
    void put(const BlockPlace& at, const std::string& block, int degrees = 0) {
        playing->kernel.get<Blocks>().setBlock("a", at, block == "air" ? air : *grid().kinds().find(block), blockTurn(Turn{0, static_cast<double>(degrees), 0}));
    }
    void line(BlockPlace from, int count, const std::string& block = "wire") {
        for (int i = 0; i < count; ++i, ++from.x) put(from, block);
    }
    std::string block(const BlockPlace& at) { return grid().at(at) == air ? "air" : grid().kinds().kind(grid().at(at)).name; }
};

} // namespace

int main() {
    test("a signal goes through wires, and is gone when its source is", [] {
        Workshop shop;
        shop.put({0, 20, 0}, "lever");
        shop.line({1, 20, 0}, 10);
        shop.put({11, 20, 0}, "lamp");
        shop.playing->run(0.2);
        CHECK(!shop.machines().on({5, 20, 0}) && !shop.machines().operate({5, 20, 0}));
        CHECK(shop.machines().operate({0, 20, 0}));
        shop.playing->run(0.1);
        CHECK(shop.machines().on({10, 20, 0}) && shop.block({10, 20, 0}) == "hot" && shop.block({11, 20, 0}) == "bright");
        // Cut in the middle, and put back.
        shop.put({5, 20, 0}, "air");
        shop.playing->run(0.1);
        CHECK(shop.machines().on({4, 20, 0}) && !shop.machines().on({6, 20, 0}) && shop.block({11, 20, 0}) == "lamp");
        shop.put({5, 20, 0}, "wire");
        shop.playing->run(0.1);
        CHECK(shop.block({11, 20, 0}) == "bright");
        CHECK(shop.playing->say("operate at 0, 20, 0") && !shop.playing->say("operate at 3, 20, 0"));
        shop.playing->run(0.1);
        CHECK(shop.block({1, 20, 0}) == "wire" && shop.block({11, 20, 0}) == "lamp" && shop.machines().waiting() == 0);
        // Nothing is done when nothing changes.
        const auto fired = shop.machines().fired();
        shop.playing->run(2);
        CHECK(shop.machines().fired() == fired);
    });

    test("a ring of wire does not keep itself on, and another way takes over", [] {
        Workshop shop;
        for (int x = 0; x < 6; ++x) {
            for (int z = 0; z < 6; ++z) {
                if (x == 0 || z == 0 || x == 5 || z == 5) shop.put({x, 20, z}, "wire");
            }
        }
        shop.put({-1, 20, 0}, "lever");
        shop.put({6, 20, 5}, "lever");
        shop.machines().operate({-1, 20, 0});
        shop.playing->run(0.1);
        CHECK(shop.machines().on({5, 20, 5}));
        shop.machines().operate({6, 20, 5});
        shop.playing->run(0.1);
        shop.put({-1, 20, 0}, "air"); // the first source goes, and the second is still there
        shop.playing->run(0.1);
        CHECK(shop.machines().on({0, 20, 0}) && shop.machines().on({0, 20, 5}));
        shop.machines().operate({6, 20, 5});
        shop.playing->run(0.1);
        for (int i = 0; i < 6; ++i) CHECK(!shop.machines().on({i, 20, 0}) && !shop.machines().on({5, 20, i}));
    });

    test("gates look at their sides and give at the front", [] {
        const auto result = [](const std::string& gate, bool left, bool right) {
            Workshop shop;
            shop.put({0, 20, 0}, gate);
            shop.put({-1, 20, 0}, "lever");
            shop.put({1, 20, 0}, "lever");
            shop.put({0, 20, -1}, "lamp"); // in front
            shop.put({0, 20, 1}, "lamp");  // behind
            if (left) shop.machines().operate({-1, 20, 0});
            if (right) shop.machines().operate({1, 20, 0});
            shop.playing->run(0.3);
            CHECK(shop.block({0, 20, 1}) == "lamp");
            return shop.block({0, 20, -1}) == "bright";
        };
        for (const auto& [gate, none, one, both] : {std::tuple{"and", false, false, true}, {"or", false, true, true}, {"not", true, false, false}, {"xor", false, true, false}}) {
            CHECK(result(gate, false, false) == none && result(gate, true, false) == one && result(gate, false, true) == one && result(gate, true, true) == both);
        }
        // Turned around, the signal comes out at the other end.
        Workshop shop;
        shop.put({0, 20, 0}, "not", 180);
        shop.put({0, 20, 1}, "lamp");
        shop.put({0, 20, -1}, "lamp");
        shop.playing->run(0.3);
        CHECK(shop.block({0, 20, 1}) == "bright" && shop.block({0, 20, -1}) == "lamp");
    });

    test("clocks, buttons, delays and memory keep time", [] {
        Workshop shop;
        shop.put({0, 20, 0}, "clock");
        shop.put({1, 20, 0}, "bell");
        shop.playing->run(4.1);
        CHECK(shop.playing->value("rings") == "10");
        shop.put({0, 20, 0}, "air");
        shop.put({0, 20, 0}, "clock"); // and not twice as fast
        shop.playing->run(4);
        CHECK(std::abs(std::stoi(shop.playing->value("rings")) - 20) <= 1);
        shop.put({0, 20, 0}, "air");
        // A button, a delay behind it, and a memory behind that.
        shop.put({10, 20, 3}, "button");
        shop.put({10, 20, 2}, "delay");
        shop.put({10, 20, 1}, "memory");
        shop.put({10, 20, 0}, "lamp");
        shop.machines().operate({10, 20, 3});
        shop.playing->run(0.3);
        CHECK(shop.machines().on({10, 20, 3}) && !shop.machines().on({10, 20, 2}));
        shop.playing->run(0.4);
        CHECK(!shop.machines().on({10, 20, 3}));
        shop.playing->run(0.6);
        CHECK(shop.machines().on({10, 20, 2}) && shop.block({10, 20, 0}) == "bright");
        shop.playing->run(1);
        CHECK(!shop.machines().on({10, 20, 2}) && shop.block({10, 20, 0}) == "bright");
        shop.machines().operate({10, 20, 3});
        shop.playing->run(2);
        CHECK(shop.block({10, 20, 0}) == "lamp");
    });

    test("parts have their turn in order from the source, whichever was built first", [] {
        for (const bool nearFirst : {true, false}) {
            Workshop shop;
            shop.line({1, 20, 0}, 8);
            const auto near_ = [&] { shop.put({3, 21, 0}, "first"); };
            if (nearFirst) near_();
            shop.put({9, 20, 0}, "second");
            if (!nearFirst) near_();
            shop.put({0, 20, 0}, "lever");
            shop.playing->run(0.1);
            shop.machines().operate({0, 20, 0});
            shop.playing->run(0.1);
            CHECK(shop.playing->value("last") == "2");
        }
    });

    // A few hundred gates and clocks that all depend on each other.
    const auto tangle = [](Workshop& shop) {
        const std::vector<std::string> kinds{"wire", "wire", "wire", "and", "or", "not", "xor", "memory", "clock", "bell", "wire", "not"};
        unsigned number = 7;
        for (int x = 0; x < 14; ++x) {
            for (int z = 0; z < 14; ++z) {
                for (int y = 20; y < 23; ++y) {
                    number = number * 1103515245u + 12345u;
                    shop.put({x, y, z}, kinds[(number >> 16) % kinds.size()], static_cast<int>((number >> 8) % 4) * 90);
                }
            }
        }
    };
    const auto stateOf = [](Workshop& shop) {
        std::string all;
        for (int x = 0; x < 14; ++x) {
            for (int z = 0; z < 14; ++z) {
                for (int y = 20; y < 23; ++y) all += shop.machines().on({x, y, z}) ? '1' : '0';
            }
        }
        return all + " " + shop.playing->value("rings");
    };
    const auto runTo = [](Workshop& shop, std::int64_t step) {
        for (int i = 0; i < 100000 && (shop.machines().steps() < step || shop.machines().waiting() > 0); ++i) {
            // No time goes by while it is still busy, so that it stops at exactly this step.
            shop.playing->kernel.update(shop.machines().waiting() > 0 ? 1e-9 : 1.0 / 60);
        }
    };

    test("a slow computer gets the same result, only later", [&] {
        std::vector<std::string> results;
        for (const double budget : {0.0, 1.0}) {
            Workshop shop;
            shop.machines().setBudget(budget);
            tangle(shop);
            runTo(shop, 80);
            CHECK(shop.machines().steps() == 80 && shop.machines().fired() > 1000);
            results.push_back(stateOf(shop));
        }
        CHECK(results[0] == results[1] && results[0].find('1') != std::string::npos);
    });

    test("a saved machine goes on where it was", [&] {
        Workshop shop;
        shop.machines().setBudget(1);
        tangle(shop);
        shop.put({30, 20, 0}, "lever");
        shop.line({31, 20, 0}, 20);
        shop.machines().operate({30, 20, 0});
        runTo(shop, 40);
        const SaveData saved = shop.playing->project().save();
        const std::string then = stateOf(shop);
        runTo(shop, 70);
        const std::string after = stateOf(shop);
        shop.playing->project().restore(saved);
        shop.playing->kernel.update(0.001);
        CHECK(stateOf(shop) == then && shop.machines().on({50, 20, 0}));
        runTo(shop, 30); // its own clock starts again
        CHECK(stateOf(shop) == after);
    });

    test("a million parts do not slow the game down", [] {
        Workshop shop;
        // Far away from the player, a field of 1000 by 1000 wires, and at its side a row of gates and clocks.
        constexpr int wide = 1000, left = 2000;
        const auto seconds = [](const auto& work) {
            const auto began = std::chrono::steady_clock::now();
            work();
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
        };
        const double building = seconds([&] {
            for (int z = 0; z < wide; ++z) shop.line({left, 40, z}, wide);
            for (int z = 0; z < wide; ++z) shop.put({left - 1, 40, z}, z % 2 == 0 ? "not" : "stone", 90);
            shop.put({left + wide, 40, wide / 2}, "lever");
        });
        int frames = 0;
        double slowest = 0, all = 0;
        const auto settle = [&](bool on) {
            frames = 0;
            slowest = all = 0;
            for (; frames < 200000; ++frames) {
                const double took = seconds([&] { shop.playing->kernel.update(1.0 / 60); });
                slowest = std::max(slowest, took);
                all += took;
                if (shop.machines().waiting() == 0 && shop.machines().on({left, 40, 0}) == on && shop.machines().on({left + wide - 1, 40, wide - 1}) == on) return true;
            }
            return false;
        };
        const auto tell = [&](const std::string& what) { std::cout << "      " << what << ": " << frames << " frames, " << all / frames * 1000 << " ms each, " << slowest * 1000 << " ms the slowest\n"; };
        std::cout << "      building a million: " << building << " s\n";
        (void)settle(false);
        for (int i = 0; i < 100000 && shop.machines().waiting() > 0; ++i) shop.playing->kernel.update(1.0 / 60);
        const auto before = shop.machines().fired();
        shop.machines().operate({left + wide, 40, wide / 2});
        CHECK(settle(true));
        tell("a signal through all of them");
        CHECK(shop.machines().fired() - before >= 1000000 && all / frames < 0.012);
        shop.machines().operate({left + wide, 40, wide / 2});
        CHECK(settle(false));
        tell("and gone again");
        CHECK(all / frames < 0.012);
        const double still = seconds([&] { shop.playing->run(1); });
        std::cout << "      standing still: " << still / 60 * 1000 << " ms each frame\n";
    });

    test("many blinking lights near the player are drawn a few at a time", [] {
        TestFolder game;
        game.write("game.txt", parts + "[block tick]\n[block tock]\n[machine tick]\nis = clock\nevery = 0.2\nlit = tock\n").write("scenes/a.txt", ground);
        Playing playing(game.folder);
        auto& blocks = playing.kernel.get<Blocks>();
        const BlockId tick = *blocks.find("a")->kinds().find("tick");
        for (int x = -50; x < 50; ++x) {
            for (int z = -50; z < 50; ++z) blocks.setBlock("a", {x, 6, z}, tick);
        }
        playing.run(1);
        double slowest = 0, all = 0;
        for (int i = 0; i < 180; ++i) {
            const auto began = std::chrono::steady_clock::now();
            playing.kernel.update(1.0 / 60);
            const double took = std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
            slowest = std::max(slowest, took);
            all += took;
        }
        std::cout << "      10000 clocks: " << all / 180 * 1000 << " ms each frame, " << slowest * 1000 << " ms the slowest\n";
        CHECK(all / 180 < 0.016);
    });

    test("mistakes in machines say where they are", [] {
        TestFolder game;
        game.write("scenes/a.txt", ground);
        for (const auto& [text, problem] : {std::pair<std::string, std::string>{"[machine stone]\n", "'is' should be"}, {"[machine wood]\nis = wire\n", "no [block wood]"}, {"[machine stone]\nis = wire\nlit = stone\n", "already part"},
                                            {"[machine stone]\nis = delay\nwait = 0\n", "'wait' should be"}, {"[machine stone]\nis = device\nwhen on = dance\n", "dance"}}) {
            game.write("game.txt", "[block stone]\n" + text);
            CHECK_FAILS(checkGame(game.folder), problem);
        }
    });

    return failures == 0 ? 0 : 1;
}
