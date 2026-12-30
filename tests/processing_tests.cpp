// Made by AI
// Stations that work by themselves: time, melted things, power, lines, chests and saving.

#include <chrono>

#include "accursed/blocks/blocks.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/processing/processing.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules = "[item ore]\n[item coal]\n[item iron]\n[item dust]\n[item gear]\n[item rock]\n[item molten iron]\ncarried = no\n[item molten tin]\ncarried = no\n[item molten mix]\ncarried = no\n[value made]\n"
                          "[block stone]\n[block crusher]\nitem = gear\nwhen used = crafting crusher\n[block melter]\nwhen used = crafting melter\n[block caster]\nwhen used = crafting caster\n[block burner]\nwhen used = crafting burner\n[block wheel]\n[block chest]\nwhen used = crafting chest\n[block tank]\n[block cable]\n[block pipe]\n[block drill]\nwhen used = crafting drill\n[block brick]\n"
                          "[station crusher]\npower = 10\n[station melter]\n[station caster]\n[station burner]\ngives power = 20\n[station wheel]\ngives power = 10\n[station chest]\nholds = 50\n[station tank]\nholds melted = 100\n[station drill]\nblock = drill\nshape = drill\nspeed = 2\n"
                          "[line cable]\ncarries = power\n[line pipe]\ncarries = things\n"
                          "[recipe dust]\nneeds = 1 ore\nmakes = 2 dust\nstation = crusher\nseconds = 2\nwhen made = add 1 made\n"
                          "[recipe melt]\nneeds = 1 dust\nmakes = 10 molten iron\nstation = melter\nseconds = 1\n"
                          "[recipe mix]\nneeds = 10 molten iron, 5 molten tin\nmakes = 15 molten mix\nstation = melter\nseconds = 1\n"
                          "[recipe iron]\nneeds = 10 molten iron\nmakes = 1 iron\nstation = caster\nseconds = 1\n"
                          "[recipe burn]\nneeds = 1 coal\nmakes = nothing\nstation = burner\nseconds = 11\n"
                          "[recipe dig]\nmakes = 1 rock\nstation = drill\nseconds = 2\nwhen = temperature < 60\n";
const std::string ground = "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 8\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";

struct Yard {
    TestFolder game;
    std::unique_ptr<Playing> playing;
    explicit Yard(const std::string& more = "") {
        game.write("game.txt", rules + more).write("scenes/a.txt", ground).write("structures/drill.txt", "[blocks]\nb = brick\nd = drill\n[layer]\n1 = bdb\n");
        playing = std::make_unique<Playing>(game.folder);
        playing->run(0.3);
    }
    Processing& work() { return playing->kernel.get<Processing>(); }
    Interface& menus() { return playing->kernel.get<Interface>(); }
    void put(const std::string& block, int x, int y, int z) { CHECK(playing->say("set block " + block + " at " + std::to_string(x) + ", " + std::to_string(y) + ", " + std::to_string(z))); }
    int inside(int x, const std::string& item, int z = 0) {
        const auto all = work().state({x, 0, z}).inside;
        return all.contains(item) ? all.at(item) : 0;
    }
};

} // namespace

int main() {
    test("a station takes what it needs, and is done after a while", [] {
        Yard yard;
        yard.put("melter", 2, 0, 0);
        yard.playing->say("give 3 dust; craft melt; craft melt");
        CHECK(yard.playing->value("dust") == "1" && yard.playing->failed.empty());
        yard.playing->run(0.5);
        CHECK(yard.work().state({2, 0, 0}).running == "melt" && yard.work().state({2, 0, 0}).orders == 1 && yard.inside(2, "molten iron") == 0);
        CHECK(std::abs(yard.work().state({2, 0, 0}).part - 0.5) < 0.05);
        yard.playing->run(1.7);
        CHECK(yard.inside(2, "molten iron") == 20 && yard.work().state({2, 0, 0}).running.empty() && yard.work().working() == 0);
        // Nobody can carry it.
        yard.playing->say("give 5 molten iron");
        CHECK(yard.playing->value("molten iron") == "0");
    });

    test("what is melted goes to the station next to it, and can be mixed", [] {
        Yard yard;
        yard.put("melter", 2, 0, 0);
        yard.put("caster", 3, 0, 0);
        CHECK(yard.work().put({2, 0, 0}, "molten iron", 20) == 20 && yard.work().put({2, 0, 0}, "molten tin", 5) == 5);
        yard.playing->say("craft iron; craft mix");
        CHECK(yard.inside(2, "molten iron") == 0);
        yard.playing->run(1.2);
        CHECK(yard.inside(3, "iron") == 1 && yard.inside(2, "molten mix") == 15);
        yard.playing->say("craft iron");
        CHECK(yard.work().state({3, 0, 0}).orders == 0);
    });

    test("power comes over a cable, and only for as many as there is", [] {
        Yard yard;
        for (int x = 3; x < 8; ++x) yard.put("cable", x, 0, 0);
        yard.put("crusher", 2, 0, 0);
        yard.put("crusher", 5, 0, 1);
        yard.work().put({2, 0, 0}, "ore", 9);
        yard.work().put({5, 0, 1}, "ore", 9);
        CHECK(yard.work().keep({2, 0, 0}, "dust") && yard.work().keep({5, 0, 1}, "dust"));
        yard.playing->run(3);
        CHECK(yard.work().working() == 0 && yard.work().state({2, 0, 0}).waits == "power");
        yard.put("wheel", 8, 0, 0);
        yard.playing->run(1);
        CHECK(yard.work().working() == 1);
        yard.playing->run(8);
        // They take turns.
        CHECK(yard.inside(2, "dust") >= 4 && yard.inside(5, "dust", 1) >= 4);
        yard.put("wheel", 7, 1, 0);
        yard.playing->run(0.1);
        CHECK(yard.work().working() == 2);
        yard.put("nothing", 4, 0, 0);
        yard.playing->run(0.1);
        CHECK(yard.work().working() == 1 && yard.work().state({2, 0, 0}).waits == "power" && yard.work().state({2, 0, 0}).running == "dust");
        yard.put("cable", 4, 0, 0);
        yard.playing->run(0.1);
        CHECK(yard.work().working() == 2);
    });

    test("a burner gives power for as long as it burns", [] {
        Yard yard;
        yard.put("crusher", 2, 0, 0);
        yard.put("burner", 3, 0, 0);
        yard.playing->say("give 1 coal; give 9 ore; craft burn");
        for (int i = 0; i < 9; ++i) yard.playing->say("craft dust");
        yard.playing->run(11.5);
        CHECK(yard.inside(2, "dust") == 10 && yard.work().working() == 0 && yard.work().state({2, 0, 0}).waits == "power" && yard.playing->value("made") == "5");
        yard.playing->say("give 1 coal; craft burn");
        yard.playing->run(8.5);
        CHECK(yard.inside(2, "dust") == 18);
    });

    test("a line of stations feeds itself from one chest to another", [] {
        Yard yard;
        // chest, pipe, crusher, pipe, melter, caster, pipe, chest
        yard.put("chest", 2, 0, 0);
        yard.put("pipe", 3, 0, 0);
        yard.put("crusher", 4, 0, 0);
        yard.put("wheel", 4, 0, 1);
        yard.put("pipe", 5, 0, 0);
        yard.put("melter", 6, 0, 0);
        yard.put("caster", 7, 0, 0);
        yard.put("pipe", 8, 0, 0);
        yard.put("chest", 9, 0, 0);
        CHECK(yard.work().keep({4, 0, 0}, "dust") && yard.work().keep({6, 0, 0}, "melt") && yard.work().keep({7, 0, 0}, "iron"));
        CHECK(!yard.work().keep({4, 0, 0}, "melt"));
        yard.playing->run(0.2);
        CHECK(yard.work().put({2, 0, 0}, "ore", 60) == 50);
        yard.playing->run(20);
        CHECK(yard.inside(9, "iron") >= 14 && yard.inside(2, "ore") <= 41);
        yard.playing->run(100);
        CHECK(yard.inside(9, "iron") == 50 || yard.inside(9, "iron") + yard.inside(7, "iron") + yard.inside(2, "iron") > 90);
        CHECK(yard.inside(2, "ore") == 0);
    });

    test("one of many blocks works when it is finished, and a condition is about its place", [] {
        Yard yard;
        yard.put("drill", 2, 0, 0);
        CHECK(yard.work().keep({2, 0, 0}, "dig"));
        yard.playing->run(2);
        CHECK(yard.work().state({2, 0, 0}).waits == "blocks");
        yard.put("brick", 1, 0, 0);
        yard.put("brick", 3, 0, 0);
        yard.put("chest", 4, 0, 0); // touches the brick
        yard.playing->run(5.5);
        CHECK(yard.inside(4, "rock") == 5); // twice as fast
        yard.put("nothing", 3, 0, 0);
        yard.playing->run(3);
        CHECK(yard.inside(4, "rock") <= 6 && yard.work().state({2, 0, 0}).waits == "blocks");
    });

    test("its menu shows it, a chest has a menu of its own, and digging gives back what is inside", [] {
        Yard yard;
        yard.put("melter", 2, 0, 0);
        yard.playing->say("give 4 dust");
        yard.playing->press("x");
        CHECK(yard.menus().menu() && yard.menus().menu()->title == "Melter" && yard.menus().menu()->choices.size() == 2);
        yard.menus().choose();
        yard.playing->run(0.6); // the game goes on
        CHECK(yard.menus().menu()->text.starts_with("Melt   "));
        CHECK(yard.menus().menu()->choices[0].text == "Go on by itself: Melt" && yard.menus().menu()->choices[0].value() == "Off");
        yard.menus().move(-1);
        while (yard.menus().chosen() != 0) yard.menus().move(-1);
        yard.menus().choose();
        CHECK(yard.work().state({2, 0, 0}).kept == "melt");
        yard.playing->run(1);
        CHECK(yard.menus().menu()->text.find("Melted: 10 Molten iron") != std::string::npos);
        yard.menus().closeAll();
        yard.playing->say("craft melt; craft melt");
        CHECK(yard.playing->value("dust") == "1");
        yard.put("chest", 2, 0, 0);
        CHECK(yard.playing->value("dust") == "3" || yard.playing->value("dust") == "2");
        yard.playing->press("x");
        CHECK(yard.menus().menu() && yard.menus().menu()->tabs.size() == 2 && yard.menus().menu()->choices.empty());
        yard.menus().openTab(1);
        yard.menus().choose();
        CHECK(yard.playing->value("dust") == "0" && yard.inside(2, "dust") >= 2);
        yard.menus().openTab(0);
        yard.menus().choose();
        CHECK(yard.inside(2, "dust") == 0);
    });

    test("chests of the land have something in them, once", [] {
        TestFolder game;
        // The whole surface is made of old chests, because that is the easiest land to have them.
        game.write("game.txt", rules + "[block old]\nitem = gear\nwhen used = crafting old\n[station old]\nholds = 40\n[loot common]\nstation = old\npicks = 2 to 3\none of = 2 ore | 3 coal, 1 dust | 5 rock\n[loot rare]\nstation = old\nchance = 0.5\none of = 1 iron\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = old\nunder = stone\ndeep = stone\nhills = 0\ncaves = no\ndepth = 8\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n").write("structures/drill.txt", "[blocks]\nb = brick\nd = drill\n[layer]\n1 = bdb\n");
        const auto inside = [](Playing& one, int x) { return one.kernel.get<Processing>().state({x, one.kernel.get<Blocks>().find("a")->landscape().surface(x, 0) - 1, 0}).inside; };
        const auto open = [](Playing& one, int x) { (void)one.kernel.get<Processing>().put({x, one.kernel.get<Blocks>().find("a")->landscape().surface(x, 0) - 1, 0}, "ore", 0); };
        Playing playing(game.folder), again(game.folder);
        playing.run(0.3);
        again.run(0.3);
        int iron = 0;
        bool different = false;
        for (int x = 3; x < 43; ++x) {
            open(playing, x);
            open(again, x);
            const auto all = inside(playing, x);
            CHECK(all.size() >= 2 && all == inside(again, x)); // two picks are never the same one
            iron += all.contains("iron");
            different = different || all != inside(playing, 3);
        }
        CHECK(iron > 8 && iron < 32 && different);
        // Taking it out empties it for good, also after saving.
        const int y = playing.kernel.get<Blocks>().find("a")->landscape().surface(3, 0) - 1;
        CHECK(!playing.kernel.get<Processing>().emptied({3, y, 0}).empty());
        const SaveData saved = playing.project().save();
        again.project().restore(saved);
        again.run(0.3);
        open(again, 3);
        CHECK(inside(again, 3).empty() && !inside(again, 4).empty());
        // Digging up one that nobody opened gives what was in it. A new one in its place is empty.
        CHECK(playing.value("ore") == "0" && playing.value("coal") == "0" && playing.value("rock") == "0");
        CHECK(playing.project().digUp({60, y, 0}));
        CHECK(playing.value("ore") != "0" || playing.value("coal") != "0" || playing.value("rock") != "0");
        CHECK(playing.say("set block old at 60, " + std::to_string(y) + ", 0"));
        open(playing, 60);
        CHECK(inside(playing, 60).empty());
    });

    test("each guest finds their own things in a chest of the land", [] {
        TestFolder game;
        game.write("game.txt", rules + "[block old]\nitem = gear\nwhen used = crafting old\n[station old]\nholds = 40\n[loot common]\nstation = old\neach player = yes\npicks = 1 to 3\none of = 2 ore | 3 coal, 1 dust | 5 rock | 1 iron\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = old\nunder = stone\ndeep = stone\nhills = 0\ncaves = no\ndepth = 8\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n").write("structures/drill.txt", "[blocks]\nb = brick\nd = drill\n[layer]\n1 = bdb\n");
        Playing playing(game.folder), again(game.folder);
        playing.run(0.3);
        again.run(0.3);
        auto& work = playing.kernel.get<Processing>();
        const int y = playing.kernel.get<Blocks>().find("a")->landscape().surface(3, 0) - 1;
        bool different = false;
        for (int x = 3; x < 20; ++x) {
            const auto ann = work.insideFor("Ann Oak", {x, y, 0});
            CHECK(!ann.empty() && ann == again.kernel.get<Processing>().insideFor("Ann Oak", {x, y, 0}) && !work.state({x, y, 0}).inside.empty());
            different = different || (ann != work.insideFor("Ben", {x, y, 0}) && ann != work.state({x, y, 0}).inside);
        }
        CHECK(different);
        // One takes everything, and the others still have theirs.
        const BlockPlace at{3, y, 0};
        const auto host = work.state(at).inside, ben = work.insideFor("Ben", at);
        for (const auto& [item, count] : work.insideFor("Ann Oak", at)) CHECK(work.putFor("Ann Oak", at, item, -99) == -count);
        CHECK(work.insideFor("Ann Oak", at).empty() && work.insideFor("Ben", at) == ben && work.state(at).inside == host);
        CHECK(work.putFor("Ann Oak", at, "rock", 99) == 40 && work.putFor("Ann Oak", at, "nonsense", 1) == 0);
        const SaveData saved = playing.project().save();
        again.project().restore(saved);
        again.run(0.3);
        auto& later = again.kernel.get<Processing>();
        CHECK(later.insideFor("Ann Oak", at).at("rock") == 40 && later.insideFor("Ben", at) == ben);
        CHECK(later.emptiedFor("Ben", at) == ben && later.insideFor("Ben", at).empty() && later.state(at).inside == host);
        // One that somebody built is for everyone.
        CHECK(playing.say("set block chest at 30, " + std::to_string(y + 1) + ", 0"));
        CHECK(work.putFor("Ann Oak", {30, y + 1, 0}, "rock", 4) == 4 && work.insideFor("Ben", {30, y + 1, 0}).at("rock") == 4);
    });

    test("a saved game goes on in the middle of the work", [] {
        Yard yard;
        yard.put("melter", 2, 0, 0);
        yard.playing->say("give 5 dust; craft melt; craft melt");
        yard.work().put({2, 0, 0}, "molten tin", 7);
        yard.playing->run(0.5);
        const SaveData saved = yard.playing->project().save();
        yard.playing->run(3);
        yard.playing->project().restore(saved);
        yard.playing->run(0.2);
        const WorkState now = yard.work().state({2, 0, 0});
        CHECK(now.running == "melt" && now.orders == 1 && now.part > 0.4 && now.part < 0.9 && now.inside.at("molten tin") == 7);
        yard.playing->run(2);
        CHECK(yard.inside(2, "molten iron") == 20);
    });

    test("something can happen by chance", [] {
        Yard yard;
        CHECK(yard.playing->say("by chance give 1 ore | give 1 ore"));
        CHECK(yard.playing->value("ore") == "1");
        for (int i = 0; i < 400; ++i) yard.playing->say("by chance give 1 coal | | | ");
        const double coal = std::stod(yard.playing->value("coal"));
        CHECK(coal > 60 && coal < 140);
        yard.playing->say("by chance give 1 unknown | give 1 unknown");
        CHECK(!yard.playing->failed.empty());
    });

    test("mistakes in the files are found", [] {
        const auto problem = [](const std::string& more) {
            try {
                Yard yard(more);
                return yard.playing->project().problem();
            } catch (const std::exception& error) {
                return std::string(error.what());
            }
        };
        CHECK(problem("").empty());
        CHECK(problem("[line brick]\ncarries = water\n").find("power or things") != std::string::npos);
        CHECK(problem("[line rope]\ncarries = power\n").find("no [block rope]") != std::string::npos);
        CHECK(problem("[recipe gear]\nneeds = 1 iron\nseconds = 2\n").find("needs a 'station'") != std::string::npos);
        CHECK(problem("[recipe gear]\nneeds = 1 molten iron\n").find("Nobody can carry") != std::string::npos);
    });

    test("a large factory does not hold up the game", [] {
        Yard yard;
        for (int x = 0; x < 40; ++x) {
            for (int z = 0; z < 40; ++z) yard.playing->say("set block " + std::string(z % 2 == 0 ? "melter" : "pipe") + " at " + std::to_string(x + 10) + ", 0, " + std::to_string(z));
        }
        for (int x = 0; x < 40; ++x) {
            for (int z = 0; z < 40; z += 2) CHECK(yard.work().keep({x + 10, 0, z}, "melt") && yard.work().put({x + 10, 0, z}, "dust", 6) == 6);
        }
        double worst = 0;
        const auto all = std::chrono::steady_clock::now();
        for (int i = 0; i < 600; ++i) {
            const auto began = std::chrono::steady_clock::now();
            yard.playing->run(1.0 / 60);
            worst = std::max(worst, std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count());
        }
        std::printf("    800 stations on 20 pipes: %.2f ms a frame, %.1f ms at worst\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - all).count() / 600 * 1000, worst * 1000);
        int made = 0;
        for (int x = 0; x < 40; ++x) {
            for (int z = 0; z < 40; z += 2) made += yard.inside(x + 10, "molten iron", z);
        }
        CHECK(made > 30000);
    });

    return failures == 0 ? 0 : 1;
}
