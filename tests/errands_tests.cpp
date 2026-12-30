// Made by AI
// People of villages who ask the player for things.

#include <chrono>
#include <cmath>
#include <thread>

#include "accursed/errands/errands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value coins]\n[value life]\nstart = 10\nleast = 0\nwhen least = count beaten; disappear\n[block stone]\n[block wall]\n[block planks]\n[block step]\n[block tilt]\n[block door]\n[block bed]\n[block gravel]\n"
    "[item apple]\ntitle = Apple\n[day]\nstarts = 12\n"
    "[room home]\nfurniture = bed, bed\n[building house]\nwalls = wall\nfloor = planks\nstairs = step\nroof stairs = tilt\ndoor = door\nthemes = home\n"
    "[village oaks]\nhouses = house\nroad = gravel\nmany = 6\nstreets = 2\ncalled = Oak\nafter = -ford\n[names]\n[looks]\nstarts open = no\n"
    "[people]\nobjects = villager\nlive in = oaks\nbeds = bed\nleast = 10\nmost = 10\nwomen = Ada, Mara, Ines\nmen = Tom, Bran, Olaf\nfamilies = Miller, Reed\nchildren = 0\nthanks = Thank you\ngreets = Hello\n[job baker]\n"
    "[errands]\nshare = 1\nevery = 100\nmost = 2\ntitle = Need a hand?\n";
const std::string body = "model = hero\ncontrols = npc\nstarts = no\nspeed = 3\n";
const std::string scene =
    "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 40\n[structures all]\npool = oaks, post\nevery = 200\nchance = 1\n[object hero]\ncontrols = player\nmodel = hero\nposition = 1, 0, 0\n"
    "[object villager]\nvalues = 10 life\nwhen used = meet\n" + body + "[object wolf]\ntitle = Wolf\nvalues = 10 life\n" + body + "[object sheep]\ntitle = Sheep\n" + body;

TestFolder& write(TestFolder& files, const std::string& more) {
    return files.write("game.txt", rules + more).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n").write("structures/post.txt", "[blocks]\np = wall\n[layer]\n1 = p\n");
}
Errands& errands(Playing& game) { return game.kernel.get<Errands>(); }
People& people(Playing& game) { return game.kernel.get<People>(); }
double coins(Playing& game) { return game.kernel.get<Gameplay>().value("coins"); }
std::pair<ObjectId, Person> anybody(Playing& game, std::size_t number = 0) {
    const auto all = people(game).here();
    if (all.size() <= number) throw std::runtime_error("nobody is there");
    return all[number];
}
void go(Playing& game, double x, double z) {
    Placement at = game.scene().placement(game.project().player());
    at.position = {x, 1.0, z};
    game.scene().place(game.project().player(), at);
}
// Chooses the line of the open menu that begins like this.
bool choose(Playing& game, const std::string& begins) {
    auto& screen = game.kernel.get<Interface>();
    if (!screen.menu()) return false;
    const auto& all = screen.menu()->choices;
    for (std::size_t i = 0; i < all.size(); ++i) {
        if (!all[i].text.starts_with(begins)) continue;
        for (std::size_t steps = 0; steps < all.size() && screen.chosen() != i; ++steps) screen.move(1);
        if (screen.chosen() != i) return false;
        screen.choose();
        game.run(0.3);
        return true;
    }
    return false;
}

} // namespace

int main() {
    test("somebody asks for items, and is glad to get them", [] {
        TestFolder files;
        write(files, "[errand fruit]\ntitle = Fruit\nbrings = 3 apple\ngives hearts = 7\ncheers village = 30\nwhen done = add 20 coins\nasks = Bring me <count> <what>\nthanks = Good fruit\nwaits = Still hungry\n");
        SaveData saved;
        std::string who;
        {
            Playing game(files.folder);
            game.run(4);
            const auto [object, one] = anybody(game);
            who = one.id;
            CHECK(errands(game).open().empty() && errands(game).wish(who).kind == "fruit" && errands(game).wish(who).count == 3);
            people(game).meet(object);
            game.run(0.3);
            CHECK(game.kernel.get<Interface>().menu()->text.find("Would like some help") != std::string::npos);
            CHECK(choose(game, "Need a hand?") && people(game).answer() == "Bring me 3 Apple");
            CHECK(choose(game, "Not now") && errands(game).open().empty());
            CHECK(choose(game, "Need a hand?") && choose(game, "I will do it") && errands(game).open().size() == 1);
            CHECK(choose(game, "About your errand") && people(game).answer() == "Still hungry" && !errands(game).finish(who));
            game.kernel.get<Interface>().closeAll();
            game.say("give 2 apple");
            CHECK(game.value("errand") == "Bring 3 Apple to " + one.first + " (2/3)");
            saved = game.project().save();
        }
        Playing game(files.folder);
        game.project().restore(saved);
        game.run(4);
        CHECK(errands(game).open().size() == 1 && game.value("errands open") == "1");
        game.say("give 2 apple");
        ObjectId object = 0;
        for (const auto& [id, one] : people(game).here()) object = one.id == who ? id : object;
        CHECK(object != 0);
        const double before = people(game).hearts(who);
        const auto moods = [&] {
            double sum = 0;
            for (const auto& [id, one] : people(game).here()) sum += one.mood;
            return sum;
        };
        const double sad = moods();
        people(game).meet(object);
        game.run(0.3);
        CHECK(choose(game, "Here is what you asked for") && people(game).answer() == "Good fruit");
        CHECK(game.kernel.get<Gameplay>().count("apple") == 1 && coins(game) == 20 && people(game).hearts(who) == before + 7 && errands(game).open().empty());
        CHECK(errands(game).wish(who).kind.empty()); // not again at once
        CHECK(moods() > sad + 100); // of ten people
        game.kernel.get<Interface>().closeAll();
        game.run(101);
        CHECK(errands(game).wish(who).kind == "fruit");
    });

    test("hunting counts, only as much as was promised can be promised, and it can be given up", [] {
        TestFolder files;
        write(files, "[errand wolves]\nhunts = 2 wolf\ncalled = Grey wolf\nwhen done = add 5 coins\nasks = Hunt\n");
        Playing game(files.folder);
        game.run(4);
        const std::string a = anybody(game).second.id, b = anybody(game, 1).second.id, c = anybody(game, 2).second.id;
        CHECK(errands(game).promise(a) && errands(game).promise(b) && !errands(game).promise(c));
        for (int i = 0; i < 2; ++i) {
            CHECK(!errands(game).finish(a));
            const ObjectId wolf = game.project().make("wolf");
            (void)game.kernel.get<Commands>().run("add -10 life to this", {"a", game.project().player(), wolf});
            game.run(0.1);
        }
        CHECK(errands(game).finish(a) && coins(game) == 5);
        errands(game).giveUp(b);
        CHECK(errands(game).open().empty() && !errands(game).finish(b));
    });

    test("a place is seen, a lost sheep found, and a message delivered", [] {
        TestFolder files;
        write(files, "[errand look]\nvisits = post\ncalled = old post\nasks = It is <where>\nfurthest = 900\n");
        {
            Playing game(files.folder);
            game.run(4);
            const std::string who = anybody(game).second.id;
            CHECK(errands(game).promise(who));
            const Favor one = errands(game).open().front();
            CHECK(!errands(game).finish(who) && game.value("errand").starts_with("Look at the place: old post, "));
            go(game, one.place.x + 5.0, one.place.z);
            game.run(1);
            CHECK(errands(game).open().front().done == 1 && errands(game).finish(who));
        }
        write(files, "[errand flock]\nfinds = sheep\nasks = It is <where>\nnearest = 60\nfurthest = 90\n");
        {
            Playing game(files.folder);
            game.run(4);
            const std::string who = anybody(game).second.id;
            CHECK(errands(game).promise(who));
            const Favor one = errands(game).open().front();
            const auto sheep = [&] {
                for (const auto& object : game.project().objects()) {
                    if (object.data->name == "sheep" && game.scene().has(object.id)) return object.id;
                }
                return ObjectId(0);
            };
            CHECK(sheep() == 0);
            go(game, one.place.x + 20.0, one.place.z);
            game.run(1.2);
            CHECK(sheep() != 0 && !errands(game).finish(who));
            const Vec3 there = game.scene().placement(sheep()).position;
            go(game, there.x + 1, there.z);
            game.run(1);
            CHECK(sheep() == 0 && errands(game).finish(who));
        }
        write(files, "[errand letter]\nmessage = letter\nasks = For <to>\nthanks = At last\nwhen done = add 9 coins\n");
        Playing game(files.folder);
        game.run(4);
        const std::string who = anybody(game).second.id;
        CHECK(errands(game).promise(who));
        const std::string to = errands(game).open().front().to;
        ObjectId there = 0;
        for (const auto& [id, one] : people(game).here()) there = one.id == to ? id : there;
        CHECK(to != who && there != 0);
        people(game).meet(there);
        game.run(0.3);
        CHECK(choose(game, "I have a message from") && people(game).answer() == "At last" && coins(game) == 9 && errands(game).open().empty());
    });

    test("a guest has errands of their own, and the host hears of the hearts", [] {
        TestFolder files;
        write(files, "[errand fruit]\nbrings = 1 apple\ngives hearts = 7\nasks = Please\n[network]\nport = " + std::to_string(48300 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 7000) + "\nreach = this computer\n");
        Playing host(files.folder), guest(files.folder);
        const auto run = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host.run(1.0 / 60);
                guest.run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        host.run(4);
        CHECK(host.say("host") && guest.say("nickname Ann") && guest.say("join 127.0.0.1"));
        run(4);
        // Somebody close enough to talk to.
        const auto [object, one] = anybody(host);
        const Vec3 at = host.scene().placement(object).position;
        go(guest, at.x + 1, at.z);
        run(0.5);
        CHECK(errands(guest).promise(one.id) && errands(host).open().empty());
        guest.say("give 1 apple");
        CHECK(errands(guest).finish(one.id));
        run(1);
        CHECK(people(host).heartsFor(one.id, "Ann") == 7 && people(host).hearts(one.id) == 0 && people(guest).hearts(one.id) == 7);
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
        CHECK(problem("[errand x]\nasks = Please\n").find("one of 'brings'") != std::string::npos);
        CHECK(problem("[errand x]\nbrings = 2 gold\nasks = Please\n").find("There is no [item gold]") != std::string::npos);
        CHECK(problem("[errand x]\nhunts = dragon\nasks = Please\n").find("There is no [object dragon]") != std::string::npos);
        CHECK(problem("[errand x]\nvisits = castle\nasks = Please\n").find("named 'castle'") != std::string::npos);
        CHECK(problem("[errand x]\nbrings = apple\n").find("how they ask") != std::string::npos);
        CHECK(problem("[errand x]\nbrings = apple\njobs = king\nasks = Please\n").find("There is no [job king]") != std::string::npos);
        CHECK(problem("[errand x]\nbrings = apple\nwhen done = dance\nasks = Please\n").find("dance") != std::string::npos);
    });
    return failures == 0 ? 0 : 1;
}
