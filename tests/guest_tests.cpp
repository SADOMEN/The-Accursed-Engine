// Made by AI
// What guests carry stays with the host, under their names. Everything stays inside this computer.

#include <chrono>
#include <thread>

#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/network/network.hpp"
#include "accursed/processing/processing.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

// Another one for each test, so that they do not wait for each other.
int port() {
    static int last = 57300 + static_cast<int>(std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 8000);
    return ++last;
}
std::string settings(const std::string& more = "") { return "start = a\n[network]\nport = " + std::to_string(port()) + "\nreach = this computer\n" + more; }

void run(double seconds, std::initializer_list<Playing*> all) {
    for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
        for (auto* one : all) one->run(1.0 / 60);
        std::this_thread::sleep_for(std::chrono::milliseconds(1)); // for the messages to get there
    }
}

Network& network(Playing& playing) { return playing.kernel.get<Network>(); }

} // namespace

int main() {
    test("guests with a name get their things back", [] {
        TestFolder game;
        game.write("game.txt", settings("shared = team\n[value team]\n[value coins]\n[item gem]\n[item sword]\n[slot hand]\n[gear sword]\nslot = hand\ngives = 5 coins\n")).write("scenes/a.txt", flatScene).write("scenes/b.txt", flatScene);
        Playing host(game.folder);
        const auto items = [](Playing& one, const std::string& item) { return one.kernel.get<Gameplay>().count(item); };
        const auto joins = [&](Playing& guest, const std::string& name) {
            if (!name.empty()) CHECK(guest.say("nickname " + name));
    CHECK(guest.say("join 127.0.0.1"));
            run(0.8, {&host, &guest});
            CHECK(network(guest).role() == NetworkRole::guest);
        };
        CHECK(host.say("host; add 7 team"));
        {
            Playing ann(game.folder);
            joins(ann, "Ann/[x]"); // signs that cannot be in a saved game are left out
            CHECK(network(host).players().at(1).name == "Annx");
            CHECK(ann.say("give 3 gem; give 1 sword; equip sword; add 2 coins"));
            ann.key("d", true);
            run(1, {&host, &ann});
            ann.key("d", false);
            run(0.3, {&host, &ann});
            CHECK(ann.at("hero").x > 3);
            ann.kernel.messages().publish(GameEnds{}); // she closes her window
            run(0.3, {&host});
            CHECK(host.value("players") == "1" && items(host, "gem") == 0);
        }
        CHECK(host.say("add 1 team"));
        {
            Playing ann(game.folder);
            joins(ann, "Annx");
            CHECK(items(ann, "gem") == 3 && ann.value("coins") == "7" && ann.value("team") == "8" && ann.value("worn hand") == "Sword");
            CHECK(ann.at("hero").x > 3);
            CHECK(ann.say("take off hand") && ann.value("coins") == "2"); // nothing counted twice
            CHECK(ann.say("take 1 gem; leave game"));
            run(0.3, {&host, &ann});
        }
        // Everything is in the saved game of the host, and only there.
        const SaveData saved = host.project().save();
        CHECK(saved.contains("character Annx/items") && saved.at("character Annx/items").at("gem") == "2" && !saved.at("character Annx/values").contains("team"));
        {
            // Somebody without a name is asked, and can be who they were.
            Playing guest(game.folder);
            joins(guest, "");
            const MenuData* menu = guest.kernel.get<Interface>().menu();
            CHECK(menu && menu->choices.size() == 2 && menu->choices.at(0).text == "Annx");
            CHECK(items(guest, "gem") == 0);
            guest.kernel.get<Interface>().choose();
            run(0.8, {&host, &guest});
            CHECK(items(guest, "gem") == 2 && network(host).players().at(1).name == "Annx");
            // Nobody else can be her now.
            Playing other(game.folder);
            CHECK(other.say("nickname Annx; join 127.0.0.1"));
            run(0.8, {&host, &guest, &other});
            CHECK(items(other, "gem") == 0 && other.kernel.get<Interface>().menu() && other.kernel.get<Interface>().menu()->choices.size() == 1);
            CHECK(other.say("nickname Bob; give 1 gem"));
            run(0.3, {&host, &guest, &other});
            // A new name takes everything along.
            CHECK(guest.say("give 5 gem"));
            run(5.5, {&host, &guest, &other});
            CHECK(guest.say("nickname Eve"));
            run(0.3, {&host, &guest, &other});
            const SaveData now = host.project().save();
            CHECK(now.contains("character Eve/items") && !now.contains("character Annx/items") && now.at("character Eve/items").at("gem") == "7" && now.at("character Bob/items").at("gem") == "1");
            // The host opens another world, where she has other things. What she had here does not go there.
            host.project().restore(saved);
            run(1, {&host, &guest, &other});
            CHECK(items(guest, "gem") == 0 && network(guest).role() == NetworkRole::guest);
            CHECK(guest.say("nickname Annx"));
            run(0.8, {&host, &guest, &other});
            CHECK(items(guest, "gem") == 2);
            CHECK(host.say("go to b"));
            run(0.6, {&host, &guest, &other});
            CHECK(guest.project().currentScene() == "b" && items(guest, "gem") == 2);
        }
    });
    test("guests use the chests of the host", [] {
        TestFolder game;
        game.write("game.txt", settings("[item gem]\n[item chest]\n[block stone]\n[block chest]\nitem = chest\nwhen used = crafting chest\n[station chest]\nholds = 15\n")).write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ndepth = 8\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n");
        Playing host(game.folder), ann(game.folder);
        CHECK(host.say("host") && ann.say("nickname Ann; join 127.0.0.1"));
        run(0.8, {&host, &ann});
        const int y = host.kernel.get<Blocks>().find("a")->landscape().surface(1, 0);
        const BlockPlace at{1, y, 0};
        CHECK(host.say("set block chest at 1, " + std::to_string(y) + ", 0"));
        auto& chest = host.kernel.get<Processing>();
        const auto items = [](Playing& one, const std::string& item) { return one.kernel.get<Gameplay>().count(item); };
        CHECK(chest.put(at, "gem", 12) == 12);
        run(0.4, {&host, &ann});
        ann.press("x");
        run(0.8, {&host, &ann});
        auto& menus = ann.kernel.get<Interface>();
        CHECK(menus.menu() && menus.menu()->choices.size() == 2); // all of it, and the gems
        menus.choose();
        run(0.3, {&host, &ann});
        CHECK(items(ann, "gem") == 12 && chest.state(at).inside.empty() && items(host, "gem") == 0);
        CHECK(ann.say("give 8 gem"));
        menus.openTab(1);
        menus.choose();
        menus.choose(); // the second time there is only room for five
        run(0.4, {&host, &ann});
        CHECK(chest.state(at).inside.at("gem") == 15 && items(ann, "gem") == 5);
        menus.closeAll();
        CHECK(ann.project().digUp(at));
        run(0.4, {&host, &ann});
        CHECK(items(ann, "gem") == 20 && items(ann, "chest") == 1 && items(host, "gem") == 0 && items(host, "chest") == 0);
    });
    return failures == 0 ? 0 : 1;
}
