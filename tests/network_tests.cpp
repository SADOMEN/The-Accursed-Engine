// Made by AI
// Two and three games that play together. Everything stays inside this computer.

#include <chrono>
#include <thread>

#include "accursed/animation/animation.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/creatures/creatures.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/holding/holding.hpp"
#include "accursed/looks/looks.hpp"
#include "accursed/mainmenu/main_menu.hpp"
#include "accursed/network/network.hpp"
#include "accursed/rigging/rigging.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

// Another one for each test, so that they do not wait for each other.
int port() {
    static int last = 49200 + static_cast<int>(std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 8000);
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

void together(Playing& host, Playing& guest) {
    CHECK(host.say("host"));
    if (guest.kernel.get<Network>().players().empty()) CHECK(guest.say("nickname Guest"));
    CHECK(guest.say("join 127.0.0.1"));
    run(0.7, {&host, &guest});
    CHECK(network(host).role() == NetworkRole::host && network(guest).role() == NetworkRole::guest);
}

} // namespace

int main() {
    test("players see each other move, and see when someone leaves", [] {
        TestFolder game;
        game.write("game.txt", settings()).write("scenes/a.txt", flatScene);
        Playing host(game.folder), guest(game.folder);
        together(host, guest);
        CHECK(host.value("network") == "host" && guest.value("network") == "guest" && host.value("players") == "2" && network(guest).number() == 2);
        host.key("d", true);
        run(1, {&host, &guest});
        host.key("d", false);
        run(0.6, {&host, &guest});
        const ObjectId figure = network(guest).figure(1);
        CHECK(figure != 0 && host.at("hero").x > 2);
        CHECK(std::abs(guest.scene().placement(figure).position.x - host.at("hero").x) < 0.1 && std::abs(guest.at("hero").x) < 0.1);
        CHECK(network(host).figure(2) != 0);
        guest.say("nickname Ann; chat hi {scene}");
        run(0.3, {&host, &guest});
        CHECK(network(host).players().size() == 2 && network(host).players()[1].name == "Ann");
        guest.say("leave game");
        run(0.3, {&host, &guest});
        CHECK(host.value("players") == "1" && guest.value("network") == "alone" && !guest.scene().has(figure));
        if (guest.kernel.get<Network>().players().empty()) CHECK(guest.say("nickname Guest"));
    CHECK(guest.say("join 127.0.0.1"));
        run(0.5, {&host, &guest});
        CHECK(host.value("players") == "2");
        host.say("leave game");
        run(0.3, {&host, &guest});
        CHECK(guest.value("network") == "alone" && guest.kernel.get<Interface>().said().size() > 3);
    });

    test("players see what the others look like", [] {
        TestFolder game;
        game.write("game.txt", settings("[looks]\nstarts open = no\n[look hat]\nchoice 1 = None\nchoice 2 = Tall: hat\n"))
            .write("models/hero.txt", "[part head]\nposition = 0, 0.5, 0\n").write("models/hat.txt", "[part head]\n[part hat]\nposition = 0, 1.5, 0\nattached to = head\n")
            .write("scenes/a.txt", "environment = 3D\n[object floor]\nposition = 0, -1, 0\nsize = 60, 1, 60\nbody = still\n[object hero]\ncontrols = player\nmodel = hero\n");
        Playing host(game.folder), guest(game.folder), late(game.folder);
        const auto pieces = [](Playing& at, int number) {
            const Rig* rig = at.kernel.get<Rigging>().rig("a", network(at).figure(number));
            return rig ? rig->pieces.size() : 0;
        };
        CHECK(host.say("wear hat: Tall"));
        together(host, guest);
        CHECK(pieces(guest, 1) == 2 && pieces(host, 2) == 1);
        CHECK(guest.say("wear hat: Tall") && host.say("wear hat: None"));
        run(0.4, {&host, &guest});
        CHECK(pieces(guest, 1) == 1 && pieces(host, 2) == 2);
        CHECK(late.say("join 127.0.0.1"));
        run(0.7, {&host, &guest, &late});
        CHECK(pieces(late, 1) == 1 && pieces(late, 2) == 2);
    });

    test("players see what the others hold", [] {
        TestFolder game;
        game.write("game.txt", settings("[item sword]\n[slot right]\nattack = left\n[gear sword]\nslot = right\n[spell spark]\nknown = yes\n[holding]\nmain hand = head\n[held blade]\nmodel = hero\nitems = sword\n"))
            .write("models/hero.txt", "[part head]\nposition = 0, 0.5, 0\n")
            .write("scenes/a.txt", "environment = 3D\n[object floor]\nposition = 0, -1, 0\nsize = 60, 1, 60\nbody = still\n[object hero]\ncontrols = player\nmodel = hero\n");
        Playing host(game.folder), guest(game.folder), late(game.folder);
        const auto shown = [](Playing& at) { return at.kernel.get<Holding>().shown(); };
        host.run(0.1);
        CHECK(shown(host) == 1); // the spell
        CHECK(host.say("give 1 sword; equip sword"));
        together(host, guest);
        CHECK(shown(host) == 3 && shown(guest) == 3);
        CHECK(guest.say("give 1 sword; equip sword"));
        run(0.4, {&host, &guest});
        CHECK(shown(host) == 4 && shown(guest) == 4);
        CHECK(late.say("join 127.0.0.1"));
        run(0.7, {&host, &guest, &late});
        CHECK(shown(late) == 5 && shown(host) == 5);
    });

    test("players see how the others and the creatures attack", [] {
        TestFolder game;
        game.write("game.txt", settings("[value health]\nstart = 100\n[spell spark]\nshape = beam\nknown = yes\n[spell ember]\nshape = beam\nknown = yes\n"))
            .write("models/hero.txt", "[part left arm]\nposition = -0.4, 0.5, 0\nsize = 0.2, 0.8, 0.2\n[part right arm]\nposition = 0.4, 0.5, 0\nsize = 0.2, 0.8, 0.2\n")
            .write("scenes/a.txt", "environment = 3D\n[object floor]\nposition = 0, -1, 0\nsize = 60, 1, 60\nbody = still\n[object hero]\ncontrols = player\nmodel = hero\n[object foe]\ncontrols = npc\nmodel = hero\nposition = 3, 0, 0\nattack = add -1 health\nattack reach = 20\nattack every = 0.6\n");
        Playing host(game.folder), guest(game.folder), late(game.folder);
        const auto sees = [](Playing& at, const std::string& clip, bool mirrored, ObjectId but) { // on anyone else
            const Scene& scene = at.scene();
            for (ObjectId id = 1; id < 200; ++id) {
                if (!scene.has(id)) continue;
                const Act* act = id == but ? nullptr : at.kernel.get<Animation>().acting("a", id);
                if (act && act->clip == clip && act->mirrored == mirrored && id != at.project().player()) return true;
            }
            return false;
        };
        together(host, guest);
        CHECK(late.say("join 127.0.0.1"));
        run(0.7, {&host, &guest, &late});
        CHECK(guest.say("ready spark; ready off hand ember; cast off hand"));
        bool atHost = false, atLate = false, foe = false;
        for (int i = 0; i < 60; ++i) {
            run(1.0 / 60 + 1e-6, {&host, &guest, &late});
            atHost = atHost || sees(host, "swipe", true, host.project().find("foe")->id);
            atLate = atLate || sees(late, "swipe", true, late.project().find("foe")->id);
            const Act* act = late.kernel.get<Animation>().acting("a", late.project().find("foe")->id);
            foe = foe || (act && act->clip == "swipe"); // from afar
        }
        CHECK(atHost && atLate && foe);
    });

    test("objects, values and blocks are the same for everybody", [] {
        TestFolder game;
        game.write("game.txt", settings("shared = coins\n[value coins]\n[value health]\nstart = 5\n"))
            .write("scenes/a.txt", "environment = 3D\n[block stone]\ncolor = gray\n[landscape]\nhills = 0\ncaves = no\n[object hero]\ncontrols = player\n[object coin]\nposition = 5, 1, 0\ncopies = 3, 1\nspacing = 2, 1\n[object star]\nstarts = no\nposition = 0, 4, 0\n");
        Playing host(game.folder), guest(game.folder), late(game.folder);
        host.run(0.2);
        // This happened before anyone came.
        host.say("add 2 coins; set block stone at 3, 4, 5; remove coin 2; make star");
        together(host, guest);
        const auto block = [](Playing& playing, int x, int y, int z) { return playing.kernel.get<Blocks>().find("a")->at({x, y, z}); };
        CHECK(guest.value("coins") == "2" && block(guest, 3, 4, 5) != air && guest.project().find("star"));
        CHECK(!guest.project().find("coin 2") && guest.project().find("coin") && guest.project().find("coin 3"));
        // And this after, on both sides.
        guest.say("add 3 coins; add -1 health; add -2 health to coin; set block stone at 9, 9, 9; set block nothing at 3, 4, 5; remove coin 3");
        host.say("add 1 coins");
        run(0.4, {&host, &guest});
        CHECK(host.value("coins") == "6" && guest.value("coins") == "6");
        CHECK(host.value("health") == "5" && guest.value("health") == "4" && host.value("health of coin") == "3");
        CHECK(block(host, 9, 9, 9) != air && block(host, 3, 4, 5) == air && !host.project().find("coin 3") && host.project().find("coin"));
        late.say("join 127.0.0.1");
        run(0.6, {&host, &guest, &late});
        CHECK(late.value("coins") == "6" && late.value("health of coin") == "3" && block(late, 9, 9, 9) != air && !late.project().find("coin 3"));
        CHECK(network(guest).figure(3) != 0 && network(late).figure(1) != 0 && network(late).figure(2) != 0);
        // Made at the same moment, so each side gives it a name of its own at first.
        guest.say("make star");
        host.say("make star");
        run(0.4, {&host, &guest, &late});
        CHECK(host.value("left star") == "3" && guest.value("left star") == "3" && late.value("left star") == "3");
    });

    test("the host moves the npcs, and they come after guests too", [] {
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 2, 0.8\nposition = 0, 1, 0\n").write("game.txt", settings())
            .write("scenes/a.txt", flatScene + "[object wolf]\ncontrols = npc\nmodel = npc/a\nposition = 14, 0.6\nchases = 8\nspeed = 3\n");
        Playing host(game.folder), guest(game.folder);
        together(host, guest);
        CHECK(host.at("wolf").x > 13.5);
        guest.key("d", true);
        run(1.6, {&host, &guest});
        guest.key("d", false);
        run(1, {&host, &guest});
        CHECK(host.at("wolf").x < 13);
        CHECK(std::abs(host.at("wolf").x - guest.at("wolf").x) < 0.6);
    });

    test("everybody goes to another scene together", [] {
        TestFolder game;
        game.write("game.txt", settings()).write("scenes/a.txt", flatScene).write("scenes/b.txt", flatScene);
        Playing host(game.folder), guest(game.folder);
        together(host, guest);
        guest.say("go to b");
        run(0.5, {&host, &guest});
        CHECK(host.value("scene") == "b" && guest.value("scene") == "b" && network(host).figure(2) != 0);
        host.say("go to a");
        run(0.5, {&host, &guest});
        CHECK(host.value("scene") == "a" && guest.value("scene") == "a" && network(guest).figure(1) != 0);
    });

    test("another game cannot join, and neither can more than there is room for", [] {
        TestFolder game, other;
        const std::string text = settings("players = 2\n");
        game.write("game.txt", text).write("scenes/a.txt", flatScene);
        other.write("game.txt", text).write("scenes/a.txt", flatScene + "[object box]\n");
        Playing host(game.folder), guest(game.folder), third(game.folder), wrong(other.folder);
        together(host, guest);
        wrong.say("join 127.0.0.1");
        third.say("join 127.0.0.1");
        run(0.6, {&host, &guest, &third, &wrong});
        CHECK(wrong.value("network") == "alone" && wrong.kernel.get<Interface>().said().find("another version of this game") != std::string::npos);
        CHECK(third.value("network") == "alone" && third.kernel.get<Interface>().said().find("full") != std::string::npos);
        CHECK(host.value("players") == "2");
        CHECK(!third.say("host") && third.value("network") == "alone"); // the port is taken
    });

    test("nonsense only ends the connection of the one who sent it", [] {
        TestFolder game;
        const std::string text = settings();
        game.write("game.txt", text).write("scenes/a.txt", flatScene);
        Playing host(game.folder), guest(game.folder);
        together(host, guest);
        const int door = std::stoi(text.substr(text.find("port = ") + 7));
        for (const std::string& words : {std::string("make\na\nhero|1 2 3|x"), std::string("hello"), std::string("hello\n1\n0\n"), std::string(1000, '\n'), std::string()}) {
            const auto stranger = makeTcpTransport();
            stranger->join("127.0.0.1", door);
            bool closed = false;
            for (int i = 0; i < 60 && !closed; ++i) {
                for (const auto& arrival : stranger->take()) {
                    if (arrival.kind == Arrival::Kind::opened) stranger->send(arrival.from, words);
                    closed = closed || arrival.kind == Arrival::Kind::closed;
                }
                run(0.02, {&host, &guest});
            }
            CHECK(closed);
        }
        CHECK(host.value("players") == "2" && guest.value("network") == "guest");
    });

    test("games nearby can be found", [] {
        TestFolder game;
        game.write("game.txt", "title = Cave trip\n" + settings()).write("scenes/a.txt", flatScene);
        Playing host(game.folder), guest(game.folder);
        host.say("host");
        guest.say("play together");
        auto& interface_ = guest.kernel.get<Interface>();
        CHECK(interface_.menu() && interface_.menu()->choices.size() == 2);
        interface_.move(1);
        interface_.choose();
        run(1.2, {&host, &guest});
        CHECK(interface_.menu() && interface_.menu()->choices.size() == 1 && interface_.menu()->choices[0].text.starts_with("Cave trip"));
        interface_.choose();
        run(0.5, {&host, &guest});
        CHECK(guest.value("network") == "guest");
    });

    // A world of hills, where a wolf looks for players.
    const std::string wild = "[block stone]\n[block grass]\n[value health]\nstart = 100\nleast = 0\n";
    const std::string hills = "environment = 3D\n[landscape]\nsurface = grass\nunder = stone\nhills = 20\ncaves = no\ndepth = 20\n[object hero]\ncontrols = player\nposition = 0, 0, 0\n";
    const auto land = [](Playing& one) {
        std::string all;
        const auto& landscape = one.kernel.get<Blocks>().find(one.project().currentScene())->landscape();
        for (int x = -200; x <= 200; x += 25) all += std::to_string(static_cast<int>(landscape.surface(x, x / 2))) + " ";
        return all;
    };

    test("a server has no player, and everybody who joins gets its land", [&] {
        TestFolder game;
        game.write("game.txt", settings() + wild).write("scenes/a.txt", hills);
        Playing server(game.folder), one(game.folder), two(game.folder);
        server.project().restore({{"game", {{"scene", "a"}, {"seed", "77"}}}});
        server.run(0.1);
        one.project().restore({{"game", {{"scene", "a"}, {"seed", "5"}}}});
        one.run(0.1);
        CHECK(land(one) != land(server));
        network(server).serve(true);
        CHECK(server.value("network") == "host" && server.value("players") == "0" && server.project().everyone().empty());
        for (auto* guest : {&one, &two}) CHECK(guest->say("join 127.0.0.1"));
        run(1, {&server, &one, &two});
        CHECK(network(one).role() == NetworkRole::guest && network(two).role() == NetworkRole::guest);
        CHECK(land(one) == land(server) && land(two) == land(server));
        CHECK(server.value("players") == "2" && one.value("players") == "2" && two.value("players") == "2");
        CHECK(server.project().everyone().size() == 2 && one.project().everyone().size() == 2);
        // Next to each other, and not in each other.
        const Vec3 a = one.at("hero"), b = two.at("hero");
        CHECK(std::abs(a.x - b.x) > 0.9);
        // What one does, the other sees, through the server.
        one.kernel.get<Blocks>().setBlock("a", {4, 60, 4}, *one.kernel.get<Blocks>().find("a")->kinds().find("stone"));
        run(0.4, {&server, &one, &two});
        CHECK(two.kernel.get<Blocks>().find("a")->at({4, 60, 4}) != air && server.kernel.get<Blocks>().find("a")->at({4, 60, 4}) != air);
        // Everybody leaves, and the server says that it is empty.
        for (auto* guest : {&one, &two}) CHECK(guest->say("leave game"));
        run(0.4, {&server, &one, &two});
        CHECK(network(server).players().empty());
    });

    test("what the player of a server had is saved as it was", [&] {
        TestFolder game;
        game.write("game.txt", settings() + wild).write("scenes/a.txt", hills);
        Playing server(game.folder);
        server.run(1);
        CHECK(server.say("set health to 42"));
        const SaveData before = server.project().save();
        network(server).serve(true);
        server.run(0.5);
        CHECK(server.say("set health to 7"));
        server.kernel.get<Blocks>().setBlock("a", {4, 60, 4}, *server.kernel.get<Blocks>().find("a")->kinds().find("stone"));
        const SaveData after = server.project().save();
        CHECK(after.at("values") == before.at("values"));
        CHECK(after.at("places").at("hero") == before.at("places").at("hero"));
        CHECK(after.at("blocks").size() == 1);
        CHECK(server.say("leave game"));
        server.run(0.1);
        CHECK(server.project().everyone().size() == 1);
    });

    test("creatures appear around guests and attack them", [&] {
        std::string level = hills; // because attacks from afar do not go through a hill
        const auto line = level.find("hills = ");
        CHECK(line != std::string::npos);
        level.replace(line, level.find('\n', line) - line, "hills = 0");
        TestFolder game;
        game.write("models/npc/a.txt", "[part body]\nsize = 0.8, 0.9, 0.8\nposition = 0, 0.45, 0\n");
        game.write("game.txt", settings() + wild).write("scenes/a.txt", level + "[object wolf]\ncontrols = npc\nmodel = npc/a\nstarts = no\nattack = add -10 health\nattack every = 0.5\nattack reach = 40\n[spawns wild]\npool = wolf\nevery = 0.2\nmost = 1\nnearest = 10\nfurthest = 20\nleaves = 60\n");
        Playing server(game.folder), one(game.folder), two(game.folder);
        network(server).serve(true);
        run(0.6, {&server});
        CHECK(server.kernel.get<Creatures>().count("wild") == 0); // for nobody
        CHECK(one.say("join 127.0.0.1"));
        run(4, {&server, &one});
        CHECK(server.kernel.get<Creatures>().count("wild") == 1);
        const double hurt = std::stod(one.value("health"));
        CHECK(hurt < 100);
        CHECK(server.value("health") == "100"); // it is the guest who is hurt
        CHECK(two.say("join 127.0.0.1"));
        run(3, {&server, &one, &two});
        CHECK(server.kernel.get<Creatures>().count("wild") == 2); // as many for each
    });

    test("a guest sees the old plants where the host built, and the new ones elsewhere", [&] {
        TestFolder game;
        const std::string scene = "environment = 3D\n[block grass]\n[block stone]\n[block old]\n[block new]\n[landscape]\nsurface = grass\nhills = 0\ncaves = no\nversion = 2\n[plant old]\nevery = 3\nblock = old\nuntil version = 1\n[plant new]\nevery = 3\nblock = new\nsince version = 2\n[object hero]\ncontrols = player\n";
        game.write("game.txt", settings()).write("scenes/a.txt", scene);
        Playing server(game.folder), guest(game.folder);
        // A world from before there were versions, with one block in it.
        server.project().restore({{"game", {{"scene", "a"}, {"seed", "77"}}}, {"blocks", {{"500 3 500", "0 0 0|stone"}}}});
        run(0.1, {&server, &guest});
        const auto counted = [](Playing& playing, const std::string& name, int from) {
            const BlockGrid& grid = *playing.kernel.get<Blocks>().find("a");
            int count = 0;
            for (int x = from; x < from + 30; ++x) {
                for (int z = from; z < from + 30; ++z) count += grid.at({x, 0, z}) == *grid.kinds().find(name);
            }
            return count;
        };
        network(server).serve(true);
        CHECK(guest.say("join 127.0.0.1"));
        run(1, {&server, &guest});
        CHECK(network(guest).role() == NetworkRole::guest);
        for (auto* one : {&server, &guest}) {
            CHECK(counted(*one, "old", 485) > 50 && counted(*one, "new", 485) == 0);
            CHECK(counted(*one, "old", 5000) == 0 && counted(*one, "new", 5000) > 50);
        }
    });

    test("a world that is joined gets its choices, and the own world stays as it is", [&] {
        TestFolder game;
        game.write("game.txt", "title = Caves\nstart = a\n[main menu]\ntext = Dig.\n[world choice mode]\ntitle = Mode\nchoice 1 = Survival: set health to 50\nchoice 2 = Creative: set health to 900\n" + settings().substr(10) + wild + "").write("scenes/a.txt", hills);
        Playing server(game.folder), guest(game.folder);
        run(0.1, {&server, &guest});
        server.kernel.get<MainMenu>().make({.name = "Theirs", .type = "", .seed = "123", .choices = {{"mode", "Creative"}}});
        guest.kernel.get<MainMenu>().make({.name = "Mine", .type = "", .seed = "9", .choices = {{"mode", "Survival"}}});
        run(0.3, {&server, &guest});
        CHECK(guest.value("health") == "50");
        network(server).serve(true);
        if (guest.kernel.get<Network>().players().empty()) CHECK(guest.say("nickname Guest"));
    CHECK(guest.say("join 127.0.0.1"));
        run(1, {&server, &guest});
        CHECK(network(guest).role() == NetworkRole::guest && land(guest) == land(server));
        CHECK(guest.value("health") == "900");
        guest.kernel.messages().publish(GameEnds{});
        CHECK(guest.say("leave game"));
        run(0.2, {&guest});
        guest.kernel.get<MainMenu>().play("Mine");
        run(0.3, {&guest});
        CHECK(guest.value("health") == "50" && land(guest) != land(server));
    });

    test("the chat has a box to type in, and everybody hears it", [&] {
        TestFolder game;
        game.write("game.txt", settings() + "[ability chat]\ntitle = Chat\nkey = y\ndo = chat\n").write("scenes/a.txt", flatScene);
        Playing host(game.folder), guest(game.folder);
        std::string heard, own;
        const auto hears = host.kernel.messages().subscribe<ChatSaid>([&](const ChatSaid& now) { heard = now.name + "|" + now.text; });
        const auto ownHears = guest.kernel.messages().subscribe<ChatSaid>([&](const ChatSaid& now) { own += now.text; });
        CHECK(host.say("chat a note"));
        CHECK(heard.ends_with("|a note")); // alone as well, for the log
        together(host, guest);
        CHECK(host.say("chat " + std::string(480, 'a')));
        run(0.3, {&host, &guest});
        CHECK(own == std::string(480, 'a')); // a long one arrives whole
        own.clear();
        CHECK(guest.say("nickname Ann"));
        auto& interface_ = guest.kernel.get<Interface>();
        const double before = guest.at("hero").x;
        // Windows sends the letter of the key that opens it too.
        guest.key("y", true);
        guest.kernel.messages().publish(TextTyped{"y"});
        run(0.1, {&host, &guest});
        guest.key("y", false);
        CHECK(interface_.menu() && interface_.menu()->choices.size() == 1);
        guest.key("d", true);
        for (const char* letter : {"d", "i", "g", " ", "y"}) guest.kernel.messages().publish(TextTyped{letter});
        run(0.7, {&host, &guest});
        guest.key("d", false);
        CHECK(std::abs(guest.at("hero").x - before) < 0.01); // writing does not walk
        guest.press("enter");
        run(0.3, {&host, &guest});
        CHECK(!interface_.menu() && heard == "Ann|dig y" && own == "dig y");
        CHECK(guest.say("chat"));
        CHECK(interface_.menu() && interface_.menu()->text.find("Ann: dig y") != std::string::npos);
    });

    test("another window joins this one, or the same host", [&] {
        TestFolder game;
        game.write("game.txt", settings()).write("scenes/a.txt", flatScene);
        Playing host(game.folder), guest(game.folder);
        CHECK(!host.say("open window") && host.failed.find("no other window") != std::string::npos);
        std::string opened;
        network(host).setOpenWindow([&](const std::string& address) { opened = address; });
        CHECK(host.say("open window") && opened == "127.0.0.1" && network(host).role() == NetworkRole::host);
        CHECK(guest.say("join " + opened));
        run(0.7, {&host, &guest});
        CHECK(network(guest).role() == NetworkRole::guest);
    });

    test("mistakes in [network] say where they are", [] {
        TestFolder game;
        game.write("scenes/a.txt", flatScene);
        const auto refused = [&](const std::string& text, const std::string& words) {
            game.write("game.txt", text);
            return failsWith([&] { checkGame(game.folder); }, words);
        };
        CHECK(refused("[network]\nshared = gold\n", "no [value gold]"));
        CHECK(refused("[value air]\neach second = 1\n[network]\nshared = air\n", "cannot be shared"));
        CHECK(refused("[network]\nport = 80\n", "from 1024"));
        CHECK(refused("[network]\ntransport = pigeon\n", "no transport named 'pigeon'"));
    });

    return failures == 0 ? 0 : 1;
}
