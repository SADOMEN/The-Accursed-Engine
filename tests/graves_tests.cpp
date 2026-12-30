// Made by AI
// People of villages who are hurt, get sick, turn into creatures, die, are mourned, and come back.

#include <chrono>
#include <cmath>
#include <thread>

#include "accursed/blocks/blocks.hpp"
#include "accursed/families/families.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/graves/graves.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/looks/looks.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value life]\nstart = 10\nleast = 0\nwhen least = perish; disappear\n[block stone]\n[block wall]\n[block planks]\n[block step]\n[block tilt]\n[block door]\n[block bed]\n[block gravel]\n[block grave]\nwhen used = read grave\n"
    "[item apple]\n[item potion]\n[item staff]\n[item scythe]\n[day]\nstarts = 12\n"
    "[room home]\nfurniture = bed, bed\n[building house]\nwalls = wall\nfloor = planks\nstairs = step\nroof stairs = tilt\ndoor = door\nthemes = home\n"
    "[village oaks]\nhouses = house\nroad = gravel\nmany = 6\nstreets = 2\ncalled = Oak\nafter = -ford\n"
    "[names]\n[looks]\nstarts open = no\n[look hat]\nchoice 1 = None\nchoice 2 = Tall: hat\n"
    "[people]\nobjects = villager, child\nlive in = oaks\nbeds = bed\nleast = 10\nmost = 10\nwomen = Ada, Mara, Ines\nmen = Tom, Bran, Olaf\nfamilies = Miller, Reed\nchildren = 0.2\nthanks = Thank you\ngreets = Hello\n[job baker]\n[families]\n";
const std::string graves =
    "[graves]\nblock = grave\nmonsters do = add -4 life to this\nmonsters every = 0.5\nmonsters reach = 3\nflees = 0\nmourns says = I miss <dead>\nrevives with = staff\nrevives sick with = scythe\n"
    "[sickness]\nfrom = biter\nchance = 1\nlasts = 3\nturns into = ghoul\ncured by = apple\nturned needs = potion, apple\nlooks = hat: Tall\nsays = Urgh\ncured says = Better\n";
const std::string body = "model = hero\ncontrols = npc\nstarts = no\nspeed = 3\n";
const std::string scene =
    "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 40\n[structures all]\npool = oaks\nevery = 200\nchance = 1\n[object hero]\ncontrols = player\nmodel = hero\nposition = 1, 0, 0\n"
    "[object villager]\nvalues = 10 life\nwhen used = meet\n" + body + "[object child]\nscale = 0.6\nwhen used = meet\n" + body + "[object biter]\nchases = 5\n" + body + "[object ghoul]\nvalues = 10 life\nwhen used = heal turned\n" + body;

TestFolder& write(TestFolder& files, const std::string& more = graves) {
    return files.write("game.txt", rules + more).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n").write("models/hat.txt", "[part head]\n[part hat]\nposition = 0, 1.2, 0\nattached to = head\n");
}
People& people(Playing& game) { return game.kernel.get<People>(); }
Graves& gone(Playing& game) { return game.kernel.get<Graves>(); }
ObjectId objectOf(Playing& game, const std::string& person) {
    for (const auto& [object, one] : people(game).here()) {
        if (one.id == person) return object;
    }
    return 0;
}
Person grownUp(Playing& game, bool withFamily = false) {
    for (const auto& [object, one] : people(game).here()) {
        if (one.age >= 18 && (!withFamily || !game.kernel.get<Families>().of(one.id).partner.empty())) return one;
    }
    throw std::runtime_error("nobody is there");
}
bool isThere(Playing& game, const std::string& person) { return people(game).person(person).has_value(); }
std::string blockThere(Playing& game, const BlockPlace& at) {
    const BlockGrid& grid = *game.kernel.get<Blocks>().find("a");
    return grid.at(at) == air ? "" : grid.kinds().kind(grid.at(at)).name;
}

} // namespace

int main() {
    test("who dies gets a grave, is missed, and stays dead in a saved game", [] {
        TestFolder files;
        SaveData saved;
        std::string who;
        {
            write(files);
        Playing game(files.folder);
            game.run(4);
            const Person one = grownUp(game, true);
            const std::string partner = game.kernel.get<Families>().of(one.id).partner;
            who = one.id;
            gone(game).die(who);
            game.run(2);
            const auto there = gone(game).departed(who);
            CHECK(!isThere(game, who) && objectOf(game, who) == 0);
            CHECK(there && !there->turned && there->grave && blockThere(game, *there->grave) == "grave" && there->name.starts_with(one.first));
            CHECK(game.kernel.get<Families>().of(partner).partner.empty());
            CHECK(people(game).person(partner)->mood < -10);
            people(game).meet(objectOf(game, partner));
            CHECK(people(game).answer() == "I miss " + one.first);
            saved = game.kernel.get<Project>().save();
        }
        Playing again(files.folder);
        again.kernel.get<Project>().restore(saved);
        again.run(4);
        CHECK(!people(again).here().empty() && !isThere(again, who) && gone(again).departed(who)->grave);
    });

    test("somebody comes back from a grave, healthy or sick", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(4);
        const Person one = grownUp(game);
        gone(game).die(one.id);
        const BlockPlace grave = *gone(game).departed(one.id)->grave;
        CHECK(gone(game).bringBack(one.id, false) && !gone(game).bringBack(one.id, false));
        const Vec3 back = game.scene().placement(objectOf(game, one.id)).position;
        CHECK(std::hypot(back.x - grave.x, back.z - grave.z) < 1);
        game.run(3);
        CHECK(isThere(game, one.id) && people(game).person(one.id)->first == one.first && people(game).person(one.id)->age == one.age && people(game).person(one.id)->looks == one.looks);
        CHECK(objectOf(game, one.id) != 0 && blockThere(game, grave).empty() && !gone(game).isSick(one.id));
        gone(game).die(one.id);
        CHECK(gone(game).bringBack(one.id, true) && gone(game).isSick(one.id));
    });

    test("the sick can be cured, or else they turn, and need more after that", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(4);
        const Person one = grownUp(game);
        gone(game).infect(one.id);
        people(game).meet(objectOf(game, one.id));
        CHECK(gone(game).isSick(one.id) && people(game).answer() == "Urgh");
        game.kernel.get<Interface>().closeAll();
        game.say("give 2 apple");
        people(game).give(objectOf(game, one.id), "apple");
        CHECK(people(game).answer() == "Better" && !gone(game).isSick(one.id));
        game.run(5);
        CHECK(isThere(game, one.id));
        gone(game).infect(one.id);
        game.run(5);
        CHECK(!isThere(game, one.id) && gone(game).departed(one.id)->turned);
        ObjectId ghoul = 0;
        for (const auto& object : game.kernel.get<Project>().objects()) {
            if (object.data->name == "ghoul") ghoul = object.id;
        }
        CHECK(ghoul != 0);
        const auto use = [&] { (void)game.kernel.get<Commands>().run("heal turned", {"a", game.kernel.get<Project>().player(), ghoul}); };
        use();
        CHECK(!isThere(game, one.id));
        game.say("give 1 potion");
        use();
        game.run(3);
        CHECK(isThere(game, one.id) && !gone(game).departed(one.id) && game.kernel.get<Gameplay>().count("apple") == 0 && game.kernel.get<Gameplay>().count("potion") == 0);
    });

    test("monsters hurt grown-ups, and their bite makes sick", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(4);
        const Person one = grownUp(game);
        const Vec3 at = game.kernel.get<World>().findScene("a")->placement(objectOf(game, one.id)).position;
        (void)game.kernel.get<Project>().make("biter", &at);
        game.run(0.4);
        CHECK(gone(game).isSick(one.id));
        game.run(2);
        CHECK(!isThere(game, one.id) && gone(game).departed(one.id) && !gone(game).departed(one.id)->turned);
        for (const auto& [object, person] : people(game).here()) CHECK(person.age >= 18 || !gone(game).isSick(person.id));
    });

    test("a guest sees who died, and can bring them back", [] {
        TestFolder files;
        write(files, graves + "[network]\nport = " + std::to_string(41200 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 7000) + "\nreach = this computer\n");
        Playing host(files.folder), guest(files.folder);
        const auto run = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host.run(1.0 / 60);
                guest.run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        host.run(4);
        const Person first = grownUp(host);
        gone(host).die(first.id);
        CHECK(host.say("host") && guest.say("nickname Ann") && guest.say("join 127.0.0.1"));
        run(3);
        const Person one = grownUp(host);
        gone(host).die(one.id);
        run(1);
        CHECK(gone(guest).departed(first.id) && gone(guest).departed(one.id) && !isThere(guest, first.id) && !isThere(guest, one.id));
        CHECK(gone(guest).departed(one.id)->grave == gone(host).departed(one.id)->grave);
        guest.say("give 1 staff");
        const BlockPlace grave = *gone(guest).departed(one.id)->grave;
        (void)guest.kernel.get<Commands>().run("read grave", {"a", guest.project().player(), 0, Vec3{static_cast<double>(grave.x), grave.y + 0.5, static_cast<double>(grave.z)}});
        CHECK(guest.kernel.get<Interface>().menu() && guest.kernel.get<Interface>().menu()->choices.size() == 2);
        guest.kernel.get<Interface>().choose();
        run(1);
        CHECK(isThere(host, one.id) && isThere(guest, one.id) && guest.kernel.get<Gameplay>().count("staff") == 0 && !gone(guest).departed(one.id));
    });

    test("mistakes in the files are named", [] {
        const auto problem = [](const std::string& more) {
            TestFolder files;
            try {
                write(files, more);
                Playing game(files.folder);
            } catch (const std::exception& wrong) {
                return std::string(wrong.what());
            }
            return std::string();
        };
        CHECK(problem("[graves]\nrevives with = nothing\n").find("There is no [item nothing]") != std::string::npos);
        CHECK(problem("[graves]\nlife = luck\n").find("There is no [value luck]") != std::string::npos);
        CHECK(problem("[graves]\n[sickness]\nturns into = nobody\n").find("There is no [object nobody]") != std::string::npos);
        CHECK(problem("[graves]\n[sickness]\nlooks = hat: Round\n").find("no choice named 'Round'") != std::string::npos);
        CHECK(problem("[sickness]\n").find("needs a [graves]") != std::string::npos);
    });
    return failures == 0 ? 0 : 1;
}
