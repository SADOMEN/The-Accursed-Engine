// Made by AI
// Conveyors that carry people and things, and wires from pole to pole.

#include <cmath>

#include "accursed/belts/belts.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/machines/machines.hpp"
#include "accursed/processing/processing.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules = "[item ore]\n[item dust]\n[item rock]\n[block stone]\n[block chest]\n[station chest]\nholds = 30\n[block crusher]\nwhen used = crafting crusher\n[station crusher]\nholds = 30\npower = 5\n[block wheel]\n[station wheel]\ngives power = 10\n"
                          "[recipe dust]\nneeds = 1 ore\nmakes = 2 dust\nstation = crusher\nseconds = 0.5\n"
                          "[block belt]\n[conveyor belt]\nspeed = 2\n[block slow]\n[conveyor slow]\nspeed = 2\nneeds signal = yes\n[machine slow]\nis = device\n[block lever]\n[machine lever]\nis = switch\n"
                          "[block pole]\n[line pole]\ncarries = power\nreaches = 16\n[block cable]\n[line cable]\ncarries = power\n";
const std::string ground = "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 8\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";

struct Yard {
    TestFolder game;
    std::unique_ptr<Playing> playing;
    Yard() {
        game.write("game.txt", rules).write("scenes/a.txt", ground);
        playing = std::make_unique<Playing>(game.folder);
        playing->run(0.2);
    }
    Processing& work() { return playing->kernel.get<Processing>(); }
    std::size_t carried() { return playing->kernel.get<Belts>().carried(); }
    const BlockGrid& grid() { return *playing->kernel.get<Blocks>().find("a"); }
    // Without turning, a conveyor goes where z gets smaller.
    void put(const BlockPlace& at, const std::string& block, int degrees = 0) {
        playing->kernel.get<Blocks>().setBlock("a", at, block == "air" ? air : *grid().kinds().find(block), blockTurn(Turn{0, static_cast<double>(degrees), 0}));
    }
    int inside(const BlockPlace& at, const std::string& item) {
        const auto all = work().state(at).inside;
        return all.contains(item) ? all.at(item) : 0;
    }
    Vec3 hero() { return playing->scene().placement(playing->project().player()).position; }
};
// The turn that makes a front of -z look this way.
int facing(const BlockPlace& way) {
    for (const int degrees : {0, 90, 180, 270}) {
        const Vec3 front = turned({0, 0.5, -0.5}, blockTurn(Turn{0, static_cast<double>(degrees), 0}));
        if (std::lround(front.x * 2) == way.x && std::lround(front.z * 2) == way.z) return degrees;
    }
    return 0;
}

} // namespace

int main() {
    test("a conveyor carries things from one chest to the next, around a corner, and none get lost", [] {
        Yard yard;
        const int east = facing({1, 0, 0}), north = facing({0, 0, -1});
        yard.put({0, 10, 0}, "chest");
        for (int x = 1; x <= 5; ++x) yard.put({x, 10, 0}, "belt", east);
        for (int z = 0; z >= -3; --z) yard.put({6, 10, z}, "belt", north);
        yard.put({6, 10, -4}, "chest");
        CHECK(yard.work().put({0, 10, 0}, "ore", 12) == 12 && yard.work().put({0, 10, 0}, "rock", 8) == 8);
        yard.playing->run(3);
        const auto all = [&] { return yard.inside({0, 10, 0}, "ore") + yard.inside({0, 10, 0}, "rock") + yard.inside({6, 10, -4}, "ore") + yard.inside({6, 10, -4}, "rock") + static_cast<int>(yard.carried()); };
        CHECK(yard.carried() > 5 && all() == 20 && yard.inside({6, 10, -4}, "ore") == 0);
        const SaveData saved = yard.playing->project().save();
        yard.playing->run(9);
        CHECK(yard.inside({6, 10, -4}, "ore") == 12 && yard.inside({6, 10, -4}, "rock") == 8 && yard.carried() == 0);
        Playing again(yard.game.folder);
        again.project().restore(saved);
        again.run(12);
        const auto inside = again.kernel.get<Processing>().state({6, 10, -4}).inside;
        CHECK(inside.contains("ore") && inside.at("ore") == 12 && inside.contains("rock") && inside.at("rock") == 8);
    });

    test("a station only gets what it has a use for, and gives what it made", [] {
        Yard yard;
        const int east = facing({1, 0, 0});
        yard.put({0, 10, 0}, "chest");
        yard.put({1, 10, 0}, "belt", east);
        yard.put({2, 10, 0}, "belt", east);
        yard.put({3, 10, 0}, "crusher");
        yard.put({3, 11, 0}, "wheel");
        yard.put({4, 10, 0}, "belt", east);
        yard.put({5, 10, 0}, "chest");
        yard.work().put({0, 10, 0}, "ore", 4);
        CHECK(yard.work().keep({3, 10, 0}, "dust"));
        yard.playing->run(8);
        CHECK(yard.inside({5, 10, 0}, "dust") == 8 && yard.inside({5, 10, 0}, "ore") == 0 && yard.inside({3, 10, 0}, "ore") == 0);
        yard.work().put({0, 10, 0}, "rock", 2);
        yard.playing->run(4);
        CHECK(yard.inside({3, 10, 0}, "rock") == 0 && yard.carried() == 2);
    });

    test("one with a signal only runs with it, belts can join, and a circle goes round", [] {
        Yard yard;
        const int east = facing({1, 0, 0}), west = facing({-1, 0, 0}), north = facing({0, 0, -1}), south = facing({0, 0, 1});
        yard.put({0, 10, 0}, "chest");
        yard.put({1, 10, 0}, "slow", east);
        yard.put({2, 10, 0}, "slow", east);
        yard.put({3, 10, 0}, "chest");
        yard.put({1, 11, 0}, "lever");
        yard.work().put({0, 10, 0}, "ore", 3);
        yard.playing->run(3);
        CHECK(yard.inside({3, 10, 0}, "ore") == 0 && yard.carried() == 0);
        yard.put({2, 11, 0}, "lever");
        yard.playing->kernel.get<Machines>().operate({1, 11, 0});
        yard.playing->kernel.get<Machines>().operate({2, 11, 0});
        yard.playing->run(4);
        CHECK(yard.inside({3, 10, 0}, "ore") == 3);
        // From the side onto another belt, which goes round.
        yard.put({20, 10, 0}, "belt", east);
        yard.put({21, 10, 0}, "belt", north);
        yard.put({21, 10, -1}, "belt", west);
        yard.put({20, 10, -1}, "belt", south);
        yard.put({19, 10, 0}, "belt", east);
        yard.put({18, 10, 0}, "chest");
        yard.work().put({18, 10, 0}, "rock", 2);
        yard.playing->run(8);
        CHECK(yard.carried() == 2 && yard.inside({18, 10, 0}, "rock") == 0);
        yard.put({20, 10, -1}, "air");
        yard.playing->run(1);
        CHECK(yard.carried() <= 2);
    });

    test("it carries who stands on it", [] {
        Yard yard;
        for (int x = 0; x <= 8; ++x) yard.put({x, 3, 0}, "belt", facing({1, 0, 0}));
        yard.playing->scene().place(yard.playing->project().player(), {{0, 5.2, 0}, {}});
        yard.playing->run(1);
        const double from = yard.hero().x;
        yard.playing->run(2);
        CHECK(std::abs(yard.hero().x - from - 4) < 0.4);
    });

    test("power goes through the air from pole to pole, one wire from each to the next", [] {
        Yard yard;
        yard.put({0, 10, 0}, "wheel");
        yard.put({1, 10, 0}, "cable");
        yard.put({2, 10, 0}, "pole");
        for (const int x : {14, 26, 38}) yard.put({x, 12, 3}, "pole");
        yard.put({39, 12, 3}, "crusher");
        yard.work().put({39, 12, 3}, "ore", 6);
        CHECK(yard.work().keep({39, 12, 3}, "dust"));
        yard.playing->run(4);
        CHECK(yard.inside({39, 12, 3}, "dust") == 12 && yard.work().wires().size() == 3);
        // Without the one in the middle it is too far.
        yard.put({26, 12, 3}, "air");
        yard.work().put({39, 12, 3}, "ore", 2);
        yard.playing->run(2);
        CHECK(yard.inside({39, 12, 3}, "dust") == 12 && yard.work().state({39, 12, 3}).waits == "power" && yard.work().wires().size() == 1);
        yard.put({25, 12, 0}, "pole");
        yard.playing->run(2);
        CHECK(yard.inside({39, 12, 3}, "dust") == 16);
        const SaveData saved = yard.playing->project().save();
        Playing again(yard.game.folder);
        again.project().restore(saved);
        again.run(0.5);
        CHECK(again.kernel.get<Processing>().wires().size() == 3);
        again.kernel.get<Processing>().put({39, 12, 3}, "ore", 2);
        again.run(2);
        CHECK(again.kernel.get<Processing>().state({39, 12, 3}).inside.at("dust") == 20);
    });

    return failures == 0 ? 0 : 1;
}
