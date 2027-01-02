// Made by AI
// The bag with its crafting tab and categories, and stations of one block or many.

#include <algorithm>

#include "accursed/blocks/blocks.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/project/project.hpp"
#include "accursed/stations/stations.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules = "[crafting]\ncategories = Weapons, Materials\n"
                          "[item iron]\ncategory = Materials / Metal\nweight = 2\n[item ore]\ncategory = Materials / Rough\n[item log]\n[item brick]\ncategory = Building\n[item core]\ncategory = Building\n"
                          "[item sword]\ncategory = Weapons / Swords\n[item axe]\ncategory = Weapons / Axes\n[item knife]\ncategory = Weapons / Swords\n[item steel]\ncategory = Materials / Metal\n"
                          "[recipe sword]\nneeds = 2 iron\nstation = anvil\n[recipe axe]\nneeds = 1 iron, 1 log\nstation = anvil\n[recipe knife]\nneeds = 1 iron\n[recipe iron]\nneeds = 1 ore\nstation = smelter\n[recipe steel]\nneeds = 2 iron\nstation = furnace\n[recipe core]\nneeds = 1 iron\n"
                          "[block stone]\n[block anvil]\nwhen used = crafting anvil\n[block smelter]\nwhen used = crafting smelter\n[block brick]\nitem = brick\n[block core]\nitem = core\nwhen used = crafting furnace\n"
                          "[station anvil]\n[station smelter]\n[station furnace]\ntitle = Blast furnace\nblock = core\nshape = furnace\nalso = smelter\n";
const std::string ground = "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 8\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";
// Longer to one side, so that the ways to turn it differ.
const std::string shape = "[blocks]\nb = brick\nc = core\n[layer]\n1 = bbb\n2 = bcb\n[layer]\n1 = b_.\n2 = ...\n";

struct Yard {
    TestFolder game;
    std::unique_ptr<Playing> playing;
    Yard() {
        game.write("game.txt", rules).write("scenes/a.txt", ground).write("structures/furnace.txt", shape);
        playing = std::make_unique<Playing>(game.folder);
        playing->run(0.3);
    }
    Interface& interface_() { return playing->kernel.get<Interface>(); }
    std::vector<std::string> texts() {
        std::vector<std::string> all;
        if (const MenuData* menu = interface_().menu()) for (const auto& choice : menu->choices) all.push_back(choice.text);
        return all;
    }
    void put(const std::string& block, int x, int y, int z) { CHECK(playing->say("set block " + block + " at " + std::to_string(x) + ", " + std::to_string(y) + ", " + std::to_string(z))); }
};
using Texts = std::vector<std::string>;

} // namespace

int main() {
    test("the bag has categories, and a tab for crafting", [] {
        Yard yard;
        auto& menus = yard.interface_();
        yard.playing->say("give 5 iron; give 1 log; give 1 sword; give 1 knife; inventory");
        CHECK(menus.menu()->tabs.size() == 2 && (yard.texts() == Texts{"Weapons", "Materials", "Other"}));
        menus.choose();
        CHECK(yard.texts() == Texts{"Swords"} && menus.path() == Texts{"Weapons"});
        yard.playing->press("d");
        CHECK((yard.texts() == Texts{"Knife   x1", "Sword   x1"}));
        yard.playing->press("a");
        yard.playing->press("a");
        CHECK(menus.path().empty() && !menus.back() && menus.menu());
        menus.move(1);
        menus.choose();
        CHECK(menus.back() && menus.chosen() == 1);
        yard.playing->press("tab");
        CHECK(menus.menu()->tab == 1 && (yard.texts() == Texts{"Weapons", "Materials", "Building"}));
        yard.playing->press("escape");
        CHECK(!menus.menu());
    });

    test("some things need a station, and the tab uses one that is near", [] {
        Yard yard;
        auto& menus = yard.interface_();
        yard.playing->say("give 5 iron; crafting");
        menus.choose();                 // weapons
        CHECK((yard.texts() == Texts{"Axes", "Swords"}) || (yard.texts() == Texts{"Swords", "Axes"}));
        while (yard.texts()[menus.chosen()] != "Swords") menus.move(1);
        menus.choose();
        CHECK((yard.texts() == Texts{"Knife", "Sword"}) && !menus.menu()->choices[0].dim && menus.menu()->choices[1].dim);
        menus.choose(); // the menu stays, for another one
        menus.choose();
        CHECK(yard.playing->value("knife") == "2" && yard.playing->value("iron") == "3" && (menus.path() == Texts{"Weapons", "Swords"}));
        menus.move(1);
        menus.choose();
        CHECK(yard.playing->value("sword") == "0");
        menus.close();
        yard.put("anvil", 2, 0, 0);
        yard.playing->say("crafting");
        menus.choose();
        while (yard.texts()[menus.chosen()] != "Swords") menus.move(1);
        menus.choose();
        menus.move(1);
        menus.choose();
        CHECK(yard.playing->value("sword") == "1" && yard.playing->value("iron") == "1" && menus.menu()->choices[1].dim);
        menus.close();
        // At the anvil itself is only what it makes.
        yard.playing->press("x");
        CHECK(menus.menu() && menus.menu()->title == "Anvil" && (yard.texts() == Texts{"Swords", "Axes"}) && menus.menu()->tabs.empty());
    });

    test("a station of many blocks is built from the bag, and makes what others can too", [] {
        Yard yard;
        auto& menus = yard.interface_();
        const auto& stations = yard.playing->kernel.get<Stations>();
        yard.put("core", 2, 0, 0);
        CHECK(!stations.state("furnace", {2, 0, 0}).finished() && stations.state("furnace", {2, 0, 0}).parts == 7);
        yard.playing->press("x");
        CHECK(menus.menu() && menus.menu()->title == "Blast furnace" && menus.menu()->choices[0].dim && menus.menu()->text == "1 / 7 blocks");
        menus.close();
        yard.playing->say("give 4 brick");
        yard.playing->press("x");
        menus.choose();
        CHECK(yard.playing->value("brick") == "0" && menus.menu() && menus.menu()->text == "5 / 7 blocks");
        menus.close();
        yard.playing->say("give 5 brick");
        yard.playing->press("x");
        menus.choose();
        CHECK(!menus.menu() && yard.playing->value("brick") == "3" && stations.state("furnace", {2, 0, 0}).finished());
        yard.playing->say("give 1 ore; give 2 iron");
        yard.playing->press("x");
        CHECK((yard.texts() == Texts{"Iron", "Steel"})); // iron is from the smelter
        menus.choose();
        menus.move(1);
        menus.choose();
        CHECK(yard.playing->value("steel") == "1" && yard.playing->value("iron") == "1" && yard.playing->value("ore") == "0");
    });

    test("a shape can be built by hand in any direction", [] {
        for (int quarter = 0; quarter < 4; ++quarter) {
            Yard yard;
            const auto& stations = yard.playing->kernel.get<Stations>();
            const auto put = [&](const std::string& block, int x, int y, int z) {
                for (int i = 0; i < quarter; ++i) {
                    const int was = x;
                    x = z;
                    z = -was;
                }
                yard.put(block, 20 + x, y, 20 + z);
            };
            put("core", 0, 0, 0);
            for (const int side : {-1, 1}) put("brick", side, 0, 0);
            for (const int side : {-1, 0, 1}) put("brick", side, 0, 1);
            CHECK(stations.state("furnace", {20, 0, 20}).missing.size() == 1);
            put("stone", -1, 1, 1);
            CHECK(stations.state("furnace", {20, 0, 20}).inTheWay == 1);
            put("brick", -1, 1, 1);
            CHECK(stations.state("furnace", {20, 0, 20}).finished());
            put("nothing", 1, 0, 1);
            CHECK(!stations.state("furnace", {20, 0, 20}).finished());
        }
    });

    test("long lists can be searched", [] {
        Yard yard;
        auto& menus = yard.interface_();
        const auto type = [&](const std::string& text) {
            for (const char letter : text) yard.playing->kernel.messages().publish(TextTyped{std::string(1, letter)});
        };
        yard.playing->say("give 5 iron; give 1 log; give 1 sword; give 1 knife; inventory");
        type("kn"); // not before the box is used
        CHECK((yard.texts() == Texts{"Weapons", "Materials", "Other"}));
        type("/kn");
        CHECK(yard.texts() == Texts{"Knife   x1"} && menus.menu()->sought == "kn");
        // Letters that usually move through a menu are for writing now.
        for (const char* key : {"s", "e", "w", "space", "a", "q"}) yard.playing->press(key);
        CHECK(yard.texts() == Texts{"Knife   x1"} && menus.menu()->tab == 0);
        yard.playing->press("backspace");
        yard.playing->press("backspace");
        CHECK(menus.menu()->sought.empty() && yard.texts().size() == 3);
        type("swords"); // a category
        CHECK((yard.texts() == Texts{"Knife   x1", "Sword   x1"}));
        yard.playing->press("down");
        CHECK(menus.chosen() == 1);
        type(" kn"); // any order
        CHECK(yard.texts() == Texts{"Knife   x1"});
        menus.openTab(1);
        yard.playing->run(0.1);
        CHECK(yard.texts() == Texts{"Knife"});
        yard.playing->press("enter");
        CHECK(yard.playing->kernel.get<Gameplay>().count("knife") == 2);
        yard.playing->press("escape");
        CHECK(menus.menu() && menus.menu()->sought.empty() && yard.texts().size() > 1);
        yard.playing->press("escape");
        CHECK(!menus.menu());
        // A click on it does the same as /.
        yard.playing->say("inventory");
        yard.playing->run(0.1);
        for (int x = 100; x < 500 && yard.texts().size() == 3; x += 10) {
            yard.playing->kernel.get<Input>().setPointer({static_cast<double>(x), 38});
            yard.playing->press("mouse left");
            if (menus.menu()->tab == 1) menus.openTab(0);
            yard.playing->run(0.05);
            type("log");
        }
        CHECK(yard.texts() == Texts{"Log   x1"});
    });
    test("the mouse works in tabs, categories and things", [] {
        Yard yard;
        auto& menus = yard.interface_();
        yard.playing->say("give 5 iron; inventory");
        yard.playing->run(0.1);
        // The second tab is right of the first one, at the top.
        for (int x = 20; x < 300 && menus.menu()->tab == 0; x += 6) {
            yard.playing->kernel.get<Input>().setPointer({static_cast<double>(x), 38});
            yard.playing->press("mouse left");
        }
        CHECK(menus.menu() && menus.menu()->tab == 1);
        yard.playing->run(0.1);
        yard.playing->press("mouse right");
        CHECK(menus.menu() && menus.path().empty());
    });

    test("mistakes in stations say where they are", [] {
        TestFolder game;
        game.write("scenes/a.txt", ground).write("structures/furnace.txt", "[blocks]\ns = stone\n[layer]\n1 = s\n");
        for (const auto& [text, problem] : {std::pair<std::string, std::string>{"[station wood]\n", "no [block wood]"}, {"[station a]\nblock = stone\nalso = b\n", "no [station b]"}, {"[station a]\nblock = stone\nshape = b\n", "no structures/b.txt"},
                                            {"[block top]\n[station a]\nblock = top\nshape = furnace\n", "needs the block 'top'"}, {"[crafting]\n[crafting]\n", "only be one"}}) {
            game.write("game.txt", "[block stone]\n" + text);
            CHECK_FAILS(checkGame(game.folder), problem);
        }
    });

    return failures == 0 ? 0 : 1;
}
