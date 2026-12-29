// Made by AI
#include "accursed/blocks/blocks.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/project/project.hpp"
#include "accursed/skills/skills.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules = "[value strength]\nstart = 100\n[value levels]\n"
                          "[skill mining]\nfirst = 10\ngrowth = 2\nmost = 5\n[skill smithing]\nfirst = 10\ngrowth = 1\nwhen level = add 1 levels\n"
                          "[leveling]\nskill levels = 2\n"
                          "[perk back]\nskill = mining\nlevel = 3\nwhen taken = add 50 strength\n"
                          "[perk giant]\nskill = mining\nlevel = 3\nneeds = back\ncost = 2\nwhen taken = add 100 strength\n";

} // namespace

int main() {
    test("skills grow with use, and each level needs more", [] {
        TestFolder game;
        game.write("game.txt", rules).write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        const auto& skills = playing.kernel.get<Skills>();
        CHECK(playing.value("mining") == "1" && playing.value("level") == "1" && playing.value("perk points") == "0");
        CHECK(playing.say("train 9 mining") && playing.value("mining") == "1" && playing.value("progress of mining") == "90");
        CHECK(playing.say("train 11 mining") && playing.value("mining") == "2" && playing.value("progress of mining") == "50"); // 10 of 20
        CHECK(playing.say("train 1000 mining") && playing.value("mining") == "5" && skills.progress("mining") == 0);         // no further
        CHECK(playing.value("level") == "3" && playing.value("perk points") == "2");
        CHECK(playing.say("train 35 smithing") && playing.value("smithing") == "4" && playing.value("levels") == "3");
        CHECK(!playing.say("train 5 cooking") && !playing.say("train mining"));
    });

    test("perks need a level, points and other perks, and are saved", [] {
        TestFolder game;
        game.write("game.txt", rules).write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        auto& interface_ = playing.kernel.get<Interface>();
        playing.say("take perk back");
        CHECK(playing.value("perk back") == "no" && !interface_.said().empty());
        playing.say("train 70 mining; train 40 smithing"); // levels 4 and 5
        CHECK(playing.value("mining") == "4" && playing.value("perk points") == "3");
        playing.say("take perk giant");
        CHECK(playing.value("strength") == "100");
        playing.say("take perk back; take perk back");
        CHECK(playing.value("strength") == "150" && playing.value("perk points") == "2" && playing.value("perk back") == "yes");
        const SaveData saved = playing.project().save();
        // In the menu.
        playing.say("skills");
        CHECK(interface_.menu() && interface_.menu()->choices.size() == 2);
        interface_.choose();
        CHECK(interface_.menu() && interface_.menu()->choices.size() == 3 && interface_.menu()->choices[0].text.find("Back") == 0);
        interface_.choose(); // it is taken already
        CHECK(interface_.menu() && playing.value("strength") == "150");
        interface_.move(1);
        interface_.choose();
        CHECK(playing.value("strength") == "250" && playing.value("perk points") == "0");
        playing.project().restore(saved);
        playing.run(0.1);
        CHECK(playing.value("perk giant") == "no" && playing.value("perk back") == "yes" && playing.value("strength") == "150" && playing.value("mining") == "4" && playing.value("perk points") == "2");
    });

    test("recipes can need a station and a skill, and train it", [] {
        TestFolder game;
        game.write("game.txt", rules + "[item iron]\n[item sword]\n[item stick]\n[recipe stick]\nneeds = 1 iron\n[recipe sword]\nneeds = 1 iron\nstation = anvil\nwhen = smithing >= 2\nwhen made = train 10 smithing\n").write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        auto& interface_ = playing.kernel.get<Interface>();
        playing.say("give 3 iron; crafting");
        CHECK(interface_.menu() && interface_.menu()->choices.size() == 1 && interface_.menu()->choices[0].text.find("Stick") == 0);
        interface_.close();
        playing.say("crafting anvil");
        CHECK(interface_.menu() && interface_.menu()->choices.size() == 1 && interface_.menu()->choices[0].dim);
        bool told = false;
        for (const auto& detail : interface_.menu()->choices[0].details()) told = told || (detail.text == "Needs smithing at least 2" && detail.look == MenuDetail::Look::bad);
        CHECK(told);
        interface_.choose();
        CHECK(playing.value("sword") == "0" && playing.value("iron") == "3");
        interface_.close();
        playing.say("train 10 smithing; crafting anvil");
        interface_.choose();
        CHECK(playing.value("sword") == "1" && playing.value("iron") == "2" && playing.value("smithing") == "3");
        bool refused = false;
        try {
            playing.kernel.get<Commands>().check("crafting oven");
        } catch (const CommandError&) {
            refused = true;
        }
        CHECK(refused);
    });

    test("blocks can be used, and do something when they are dug up", [] {
        TestFolder game;
        game.write("game.txt", rules + "[value uses]\n[block stone]\nwhen dug = train 10 mining\n[block bench]\nwhen used = add 1 uses\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nhills = 0\ndepth = 8\nsurface = stone\nunder = stone\ndeep = stone\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n");
        Playing playing(game.folder);
        playing.run(0.5);
        playing.press("x");
        CHECK(playing.value("uses") == "0");
        const BlockPlace at = blockAt(playing.at("hero"));
        CHECK(playing.say("set block bench at " + std::to_string(at.x + 2) + ", " + std::to_string(at.y) + ", " + std::to_string(at.z)));
        playing.press("x");
        CHECK(playing.value("uses") == "1");
        playing.say("set block bench at " + std::to_string(at.x + 5) + ", " + std::to_string(at.y) + ", " + std::to_string(at.z));
        playing.say("set block nothing at " + std::to_string(at.x + 2) + ", " + std::to_string(at.y) + ", " + std::to_string(at.z));
        playing.press("x");
        CHECK(playing.value("uses") == "1"); // too far away
        // Dig where the mouse points.
        playing.kernel.get<Input>().setPointer({160, 170});
        playing.press("mouse left");
        CHECK(playing.value("mining") == "2");
        CHECK(playing.say("build with bench") && playing.value("next block") == "bench" && !playing.say("build with milk"));
    });

    test("levels can come from experience, and buy points for perks with ranks", [] {
        TestFolder game;
        const std::string earned = "[value might]\n[value worth]\nstart = 30\n[skill mining]\nstart = 10\nmost = 100\nfirst = 10\ngrowth = 1\n[leveling]\nfirst = 100\ngrowth = 1\nlevels per point = 5\n"
                                   "[perk root]\nskill = mining\nranks = 3\neach rank = 1\nlevel = 10\nwhen taken = add 2 might\n[perk left]\nskill = mining\nneeds = root\n[perk right]\nskill = mining\nneeds = root\n[perk top]\nskill = mining\nneeds = left, right\n";
        game.write("game.txt", earned).write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        auto& skills = playing.kernel.get<Skills>();
        auto& interface_ = playing.kernel.get<Interface>();
        CHECK(playing.value("mining") == "10" && playing.value("level") == "0" && playing.value("perk points") == "0");
        playing.say("gain experience 250");
        CHECK(playing.value("level") == "2" && playing.value("experience") == "50");
        playing.say("gain experience worth");
        CHECK(playing.value("experience") == "80" && !playing.say("gain experience nothing"));
        playing.say("train 20 mining"); // to 11 and 12, which is worth 23
        CHECK(playing.value("level") == "3" && playing.value("experience") == "3" && !skills.buyPoint());
        playing.say("gain experience 1200; buy perk point; buy perk point");
        CHECK(playing.value("level") == "15" && playing.value("levels left") == "5" && playing.value("perk points") == "2");
        playing.say("take perk root; take perk root");
        CHECK(playing.value("might") == "4" && playing.value("rank of root") == "2" && playing.value("perk points") == "0" && !skills.canTake("root"));
        // The menu is a tree, with the way to buy points below it.
        playing.say("skills");
        interface_.choose();
        const auto* menu = interface_.menu();
        CHECK(menu && menu->choices.size() == 6);
        std::map<std::string, MenuSpot> spots;
        for (const auto& choice : menu->choices) {
            if (choice.spot) spots[choice.text] = *choice.spot;
        }
        CHECK(spots.size() == 4 && spots.at("Root 2/3").row == 0 && spots.at("Root 2/3").look == MenuSpot::Look::begun && spots.at("Left").row == 1 && spots.at("Right").row == 1 && spots.at("Top").row == 2 && spots.at("Top").after.size() == 2);
        CHECK(spots.at("Left").column != spots.at("Right").column && spots.at("Top").look == MenuSpot::Look::closed);
        interface_.close();
        interface_.close();
        const SaveData saved = playing.project().save();
        playing.say("buy perk point; take perk root");
        CHECK(playing.value("rank of root") == "3" && playing.value("levels left") == "0");
        playing.project().restore(saved);
        playing.run(0.1);
        CHECK(playing.value("rank of root") == "2" && playing.value("levels left") == "5" && playing.value("level") == "15");
    });

    test("a number can be made of a few values", [] {
        TestFolder game;
        game.write("game.txt", "[value life]\nstart = 100\n[value damage]\nstart = 5\n[value star-power]\nstart = 2\n").write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        CHECK(playing.say("add -damage-star-power life") && playing.value("life") == "93");
        CHECK(playing.say("add damage+2 life") && playing.value("life") == "100");
        CHECK(!playing.say("add -damage- life") && !playing.say("add -nothing life") && playing.value("life") == "100");
    });

    test("mistakes in skills and perks say where they are", [] {
        TestFolder game;
        game.write("scenes/a.txt", flatScene);
        for (const auto& [text, problem] : {std::pair<std::string, std::string>{"[perk a]\nskill = b\n", "'skill' should be"}, {"[skill a]\n[perk b]\nskill = a\nneeds = c\n", "no other [perk c]"}, {"[skill a]\nmost = 5\n[perk b]\nskill = a\nlevel = 9\n", "never gets to level 9"},
                                            {"[value a]\n[skill a]\n", "already a [value a]"}, {"[skill a]\ngrowth = 5\n", "from 1 to 2"}, {"[leveling]\n[leveling]\n", "only be one"}, {"[leveling]\nfirst = 5\nskill levels = 3\n", "leave out one"}, {"[skill a]\n[perk b]\nskill = a\nneeds = c\n[perk c]\nskill = a\nneeds = b\n", "needs this one first"}, {"[block b]\nwhen used = dance\n[skill a]\nwhen level = dance\n", "dance"}}) {
            game.write("game.txt", text);
            CHECK_FAILS(checkGame(game.folder), problem);
        }
    });

    return failures == 0 ? 0 : 1;
}
