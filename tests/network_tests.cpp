// Made by AI
// Two and three games that play together. Everything stays inside this computer.

#include <chrono>
#include <thread>

#include "accursed/blocks/blocks.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/looks/looks.hpp"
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
