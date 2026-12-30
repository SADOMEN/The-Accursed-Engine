// Made by AI
// Villages with buildings that players add, ranks, laws, a treasury and newcomers.

#include <chrono>
#include <cmath>
#include <thread>

#include "accursed/blocks/blocks.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/project.hpp"
#include "accursed/towns/towns.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value coins]\n[value slain]\n[block stone]\n[block wall]\n[block planks]\n[block step]\n[block tilt]\n[block door]\n[block bed]\n[block oven]\n[block chair]\n[block stool]\n[block gravel]\n[block glass]\n"
    "[room home]\nfurniture = bed, bed\n[building house]\nwalls = wall\nfloor = planks\nstairs = step\nroof stairs = tilt\ndoor = door\nwindow = glass\nthemes = home\n"
    "[village oaks]\nhouses = house\nroad = gravel\nmany = 5\nstreets = 2\ncalled = Oak\nafter = -ford\n"
    "[names]\n[day]\nstarts = 12\n[people]\nobjects = villager\nlive in = oaks\nbeds = bed\nleast = 5\nmost = 5\nwomen = Ada, Mara, Ines\nmen = Tom, Bran, Olaf\n";
const std::string towns =
    "[towns]\ndoors = door\nbeds = bed\ngroups = seats: chair/stool\noutlaw = Outlaw\ntreasury for = mayor\ntreasury needs = inn\ntreasury gives = add <coins> coins\n"
    "[housing inn]\ntitle = Inn\nneeds = 1 bed, 2 seats, 1 oven\nmood = 5\ncoins = 2\n[housing home]\nneeds = 1 bed\n"
    "[rank guest]\n[rank mayor]\nhearts = 50\npeople = 5\nneeds = inn\nwhen = slain >= 1\nwhen reached = add 7 coins\n"
    "[law taxes]\nrank = mayor\nchoice 1 = None\nchoice 2 = Low: coins 1\nchoice 3 = High: coins 3, mood -10, newcomers 0\nusual = 2\n[law gates]\nchoice 1 = Open: newcomers 2\nchoice 2 = Closed: newcomers 0\n";
const std::string scene =
    "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 40\n[structures all]\npool = oaks\nevery = 200\nchance = 1\n[object hero]\ncontrols = player\nmodel = hero\nposition = 1, 0, 0\n"
    "[object villager]\ncontrols = npc\nmodel = hero\nstarts = no\nwanders = 6\nspeed = 3\nwhen used = meet\n";

TestFolder& write(TestFolder& files, const std::string& more = towns) {
    return files.write("game.txt", rules + more).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n");
}

// Some free ground at the edge of the village, high enough above it that nothing is there.
BlockPlace plot(Playing& game, const Town& town) { return {town.middle.x + 4, game.kernel.get<Blocks>().find("a")->landscape().highest() + 12, town.middle.z + 4}; }
void put(Playing& game, const BlockPlace& at, const std::string& block) {
    Blocks& blocks = game.kernel.get<Blocks>();
    blocks.setBlock("a", at, block.empty() ? air : *blocks.find("a")->kinds().find(block));
}
// A room of 5 by 5 and 3 high, with a door.
void room(Playing& game, const BlockPlace& at) {
    for (int x = -3; x <= 3; ++x) {
        for (int z = -3; z <= 3; ++z) {
            for (int y = -1; y <= 3; ++y) {
                const bool edge = std::abs(x) == 3 || std::abs(z) == 3 || y == -1 || y == 3;
                put(game, {at.x + x, at.y + y, at.z + z}, edge ? "wall" : "");
            }
        }
    }
    put(game, {at.x, at.y, at.z + 3}, "door");
    put(game, {at.x, at.y + 1, at.z + 3}, "door");
}
void furnish(Playing& game, const BlockPlace& at) {
    put(game, {at.x - 2, at.y, at.z - 2}, "bed");
    put(game, {at.x + 2, at.y, at.z - 2}, "oven");
    put(game, {at.x + 2, at.y, at.z}, "chair");
    put(game, {at.x + 2, at.y, at.z + 2}, "stool");
}
void stand(Playing& game, const BlockPlace& at) {
    Placement place = game.scene().placement(game.project().player());
    place.position = {static_cast<double>(at.x), at.y + 1.0, static_cast<double>(at.z)};
    game.scene().place(game.project().player(), place);
}
Town town(Playing& game) {
    const auto found = game.kernel.get<Towns>().at(game.at("hero"));
    if (!found) throw std::runtime_error("there is no village");
    return *found;
}
std::vector<Person> living(Playing& game) { return game.kernel.get<People>().villageAt(game.at("hero"), 90).value().people; }
int count(const Town& town, const std::string& kind, bool added) {
    int all = 0;
    for (const auto& one : town.buildings) all += one.kind == kind && one.added == added;
    return all;
}
// Opens the blueprint, goes to a tab, and chooses the line that begins with a text.
bool choose(Playing& game, std::size_t tab, const std::string& begins, int turn = 0) {
    Interface& screen = game.kernel.get<Interface>();
    screen.closeAll();
    game.kernel.get<Towns>().blueprint();
    if (!screen.menu()) return false;
    screen.openTab(tab);
    const auto choices = screen.menu()->choices;
    bool done = false;
    for (const auto& one : choices) {
        if (!one.text.starts_with(begins)) continue;
        if (turn != 0 && one.turned) {
            one.turned(turn);
            done = true;
        } else if (turn == 0 && one.chosen) {
            one.chosen();
            done = true;
        }
        break;
    }
    screen.closeAll();
    game.run(0.5);
    return done;
}

} // namespace

int main() {
    test("a village knows the houses that the world made", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(8);
        CHECK(!town(game).name.empty());
        CHECK(count(town(game), "home", false) >= 2);
        CHECK(game.value("village has home") != "0");
        CHECK(game.value("village") == town(game).name);
    });

    test("a room counts by what stands in it, and no longer when that is gone", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(1);
        const BlockPlace at = plot(game, town(game));
        room(game, at);
        stand(game, at);
        CHECK(choose(game, 0, "Add the room"));
        CHECK(count(town(game), "inn", true) == 0 && count(town(game), "home", true) == 0);
        furnish(game, at);
        stand(game, at);
        CHECK(choose(game, 0, "Add the room"));
        CHECK(count(town(game), "inn", true) == 1);
        CHECK(choose(game, 0, "Add the room")); // again is still one
        CHECK(count(town(game), "inn", true) == 1);
        put(game, {at.x + 2, at.y, at.z}, "");
        game.run(4);
        CHECK(count(town(game), "inn", true) == 0 && count(town(game), "home", true) == 1);
        put(game, {at.x + 3, at.y + 1, at.z}, ""); // a hole in the wall
        game.run(4);
        CHECK(count(town(game), "home", true) == 0);
    });

    test("ranks need tasks, and give laws and the treasury", [] {
        TestFolder files;
        write(files);
        SaveData kept;
        {
            Playing game(files.folder);
            game.run(1);
            const BlockPlace at = plot(game, town(game));
            const std::string id = town(game).id;
            Towns& all = game.kernel.get<Towns>();
            CHECK(all.rank(id, "") == "guest");
            room(game, at);
            furnish(game, at);
            stand(game, at);
            choose(game, 0, "Add the room");
            choose(game, 3, "mayor");
            CHECK(all.rank(id, "") == "guest");
            CHECK(!choose(game, 4, "taxes", 1)); // only for a mayor
            People& people = game.kernel.get<People>();
            for (const auto& one : living(game)) people.addHearts(one.id, 12);
            choose(game, 3, "mayor");
            CHECK(all.rank(id, "") == "guest");
            game.say("add 1 slain");
            choose(game, 3, "mayor");
            CHECK(all.rank(id, "") == "mayor");
            CHECK(game.value("coins") == "7");
            CHECK(choose(game, 4, "taxes", 1));
            CHECK(town(game).laws.at("taxes") == 2);
            CHECK(town(game).treasury == 0);
            stand(game, at);
            game.say("sleep until 11"); // the next day
            game.run(1.5);
            CHECK(town(game).treasury == 5 * 3 + 2);
            CHECK(choose(game, 0, "Empty the treasury"));
            CHECK(town(game).treasury == 0 && game.value("coins") == "24");
            for (const auto& one : living(game)) people.addHearts(one.id, -80);
            CHECK(!choose(game, 4, "taxes", 1)); // nobody listens to an outlaw
            kept = game.project().save();
        }
        Playing game(files.folder);
        game.project().restore(kept);
        game.run(1);
        CHECK(town(game).ranks.at("") == "mayor" && town(game).laws.at("taxes") == 2);
        CHECK(count(town(game), "inn", true) == 1);
    });

    test("newcomers move into beds of new houses, and stay the same", [] {
        TestFolder files;
        write(files);
        SaveData kept;
        std::string name;
        {
            Playing game(files.folder);
            game.run(1);
            const BlockPlace at = plot(game, town(game));
            room(game, at);
            furnish(game, at);
            stand(game, at);
            choose(game, 0, "Add the room");
            game.say("sleep until 11");
            game.run(1.5);
            CHECK(town(game).newcomers.size() == 1);
            const auto people = living(game);
            CHECK(people.size() == 6 && people.back().home.y == at.y);
            name = people.back().first;
            game.say("sleep until 10");
            game.run(1.5);
            CHECK(town(game).newcomers.size() == 1); // there was only one bed
            kept = game.project().save();
        }
        Playing game(files.folder);
        game.project().restore(kept);
        game.run(1);
        CHECK(town(game).newcomers.size() == 1);
        const auto people = living(game);
        CHECK(people.size() == 6 && people.back().first == name);
    });

    test("travelers stay in the inn for some days", [] {
        TestFolder files;
        std::string all = towns;
        all.replace(all.find("[towns]\n"), 8, "[job scout]\nshare = 0\n[towns]\nvisitors = scout\nvisitors need = inn\nvisitor chance = 1\nvisitor stays = 2\n");
        write(files, all);
        SaveData kept;
        {
            Playing game(files.folder);
            game.run(1);
            const BlockPlace at = plot(game, town(game));
            room(game, at);
            furnish(game, at);
            stand(game, at);
            choose(game, 0, "Add the room");
            game.say("sleep until 11");
            game.run(1.5);
            CHECK(town(game).visitors.size() == 1);
            CHECK(living(game).size() == 7 && living(game).back().job == "scout"); // and a newcomer
            kept = game.project().save();
        }
        Playing game(files.folder);
        game.project().restore(kept);
        game.run(1);
        CHECK(town(game).visitors.size() == 1 && living(game).size() == 7);
        const std::string first = living(game).back().id;
        for (const char* hour : {"10", "9"}) {
            game.say(std::string("sleep until ") + hour);
            game.run(1.5);
        }
        CHECK(town(game).visitors.size() == 1 && living(game).size() == 7 && living(game).back().id != first);
    });

    test("a guest sees the village as it is, adds buildings, and has a rank of their own", [] {
        TestFolder files;
        write(files, towns + "[network]\nport = " + std::to_string(49200 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 8000) + "\nreach = this computer\n");
        Playing host(files.folder), guest(files.folder);
        const auto run = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host.run(1.0 / 60);
                guest.run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        host.run(3);
        const BlockPlace at = plot(host, town(host));
        room(host, at);
        furnish(host, at);
        stand(host, at);
        for (const auto& one : living(host)) host.kernel.get<People>().addHearts(one.id, 50);
        CHECK(host.say("host") && guest.say("nickname Ann") && guest.say("join 127.0.0.1"));
        run(2);
        CHECK(town(guest).buildings.size() == town(host).buildings.size() && town(guest).name == town(host).name);
        stand(guest, at);
        run(0.5);
        CHECK(choose(guest, 0, "Add the room"));
        run(1);
        CHECK(count(town(host), "inn", true) == 1 && count(town(guest), "inn", true) == 1);
        // The hearts of the host do not count for a guest.
        choose(guest, 3, "mayor");
        run(0.5);
        CHECK(host.kernel.get<Towns>().rank(town(host).id, "Ann") == "guest");
        host.say("sleep until 11");
        run(2.5);
        CHECK(town(host).treasury > 0 && town(guest).treasury == town(host).treasury);
        CHECK(town(guest).newcomers.size() == 1 && living(guest).size() == 6 && living(guest).back().first == living(host).back().first);
    });

    test("mistakes in the files are found", [] {
        const auto refused = [](const std::string& more, const std::string& words) {
            TestFolder files;
            write(files, more);
            CHECK_FAILS(Playing game(files.folder), words);
        };
        refused("[housing inn]\nneeds = 1 bed\n", "[towns]");
        refused("[towns]\n[housing inn]\n", "needs = 4 bed");
        refused("[towns]\n[housing inn]\nneeds = 1 moon\n", "no [block moon]");
        refused("[towns]\n[rank lord]\nneeds = castle\n", "no [housing castle]");
        refused("[towns]\n[law taxes]\nchoice 1 = High: gold 3\nchoice 2 = Low\n", "coins, mood or newcomers");
        refused("[towns]\ntreasury for = king\n", "no [rank king]");
        refused("[towns]\n[rank lord]\nwhen reached = nonsense\n", "nonsense");
    });
    return failures == 0 ? 0 : 1;
}
