// Made by AI
// People of different races who get older, and have birthdays.

#include <chrono>
#include <cmath>
#include <set>
#include <thread>

#include "accursed/birthdays/birthdays.hpp"
#include "accursed/families/families.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/looks/looks.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string blocks = "[block stone]\n[block wall]\n[block planks]\n[block step]\n[block tilt]\n[block door]\n[block bed]\n[block oven]\n[block gravel]\n";
const std::string village =
    "[room home]\nfurniture = bed, bed, oven\n[building house]\nwalls = wall\nfloor = planks\nstairs = step\nroof stairs = tilt\ndoor = door\nthemes = home\n"
    "[village oaks]\nhouses = house\nroad = gravel\nmany = 6\nstreets = 2\ncalled = Oak\nafter = -ford\n";
const std::string rules =
    "[value coins]\n[item loaf]\ncounts as = food\n[group food]\n[item rock]\n[names]\n[looks]\nstarts open = no\n[look hat]\nchoice 1 = None\nchoice 2 = Tall: hat\nchoice 3 = Crown: hat\n"
    "[people]\nobjects = villager, child\nlive in = oaks\nbeds = bed\nleast = 6\nmost = 9\nwomen = Ada, Mara, Ines\nmen = Tom, Bran, Olaf\nfamilies = Miller, Reed, Stone\nnever = hat: Crown\nusually = hat 0\n"
    "children = 0.3\ntraits = 0.5\nfriends from = 20\nfollow from = 5\ngreets = Welcome to <village>, I am <me>\nagrees = Fine\nrefuses = No\nthanks = Thank you\ndeclines = Keep it\ngives = add 5 coins\ngives every = 100\n"
    "[job baker]\nplaces = oven\nlikes = food\ntrade = add 1 coins\n[job guard]\nmost = 1\n[personality calm]\nmood = 10\n[personality wild]\nwins = 2\n[trait tough]\ndislikes = rock\n"
    "[mood sad]\n[mood fine]\nfrom = 0\n[mood merry]\nfrom = 40\n"
    "[way chat]\nchance = 1\nhearts = 6\nfits = calm 5, wild 5\ngood = Good\nbad = Bad\n[way tease]\nchance = 0\nfails = 3\ngood = Good\nbad = Bad\n[way hug]\nneeds = 50\ngood = Good\nbad = Bad\n";
const std::string scene =
    "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 40\n[structures all]\npool = oaks\nevery = 200\nchance = 1\n[object hero]\ncontrols = player\nmodel = hero\nposition = 1, 0, 0\n"
    "[object villager]\ncontrols = npc\nmodel = hero\nstarts = no\nwanders = 6\nspeed = 3\njump = 8\nwhen used = meet\n[object child]\ncontrols = npc\nmodel = hero\nscale = 0.5\nstarts = no\nwanders = 6\nspeed = 3\nwhen used = meet\n";

TestFolder& write(TestFolder& files, const std::string& first = "start = a\n", const std::string& more = "") {
    return files.write("game.txt", first + blocks + village + rules + more).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n").write("models/hat.txt", "[part head]\n[part hat]\nposition = 0, 1.2, 0\nattached to = head\n");
}
People& people(Playing& game) { return game.kernel.get<People>(); }
void beside(Playing& game, ObjectId who) {
    Placement at = game.scene().placement(who);
    at.position.x += 1.5;
    at.position.y += 0.6;
    game.scene().place(game.project().player(), at);
}
const std::string days = "[day]\nlength = 240\nstarts = 8\n[value cake]\n[birthdays]\nyear = 5\nchildren grow = 2\noldest = 60\nhearts = 7\ngift hearts = 20\nsays = It is my birthday\nthanks = You remembered\nwhen wished = add 1 cake\n";
Birthdays& birthdays(Playing& game) { return game.kernel.get<Birthdays>(); }
std::vector<Person> everybody(Playing& game, const std::string& home) { return people(game).village(home)->people; }
void nextDay(Playing& game) {
    game.say("sleep until 8");
    game.run(1.6);
}

} // namespace

int main() {
    test("people get older on their birthday, up to a limit, and children grow up", [] {
        TestFolder files;
        write(files, "start = a\n", days);
        Playing game(files.folder);
        game.run(3);
        const std::string home = people(game).villages().front();
        people(game).settleIn(home, 500, {.bed = people(game).village(home)->of.middle, .first = "Kid", .looks = "hat=Tall", .age = 8});
        std::map<std::string, Person> first;
        for (const auto& one : everybody(game, home)) first[one.id] = one;
        std::map<std::string, int> parties;
        for (int day = 0; day < 20; ++day) {
            std::map<std::string, int> before;
            for (const auto& one : everybody(game, home)) before[one.id] = one.age;
            nextDay(game);
            for (const auto& one : everybody(game, home)) {
                const bool today = birthdays(game).isToday(one.id);
                parties[one.id] += today;
                if (before.at(one.id) >= 18 && before.at(one.id) < 60) CHECK(one.age == before.at(one.id) + (today ? 1 : 0));
            }
        }
        bool grew = false;
        for (const auto& one : everybody(game, home)) {
            const Person& was = first.at(one.id);
            CHECK(parties[one.id] == 4 && one.startAge == was.startAge && one.first == was.first);
            if (was.age >= 18 && was.age < 50) CHECK(one.age >= was.age + 3 && one.age <= was.age + 5);
            if (was.age >= 60) CHECK(one.age == was.age);
            if (was.age < 18) {
                grew = true;
                CHECK(one.age >= 18 && one.age <= 23 && !one.job.empty());
            }
        }
        CHECK(grew);
        // It is the same after loading.
        people(game).moveOut(home, 500);
        const SaveData saved = game.project().save();
        Playing again(files.folder);
        again.project().restore(saved);
        again.run(3);
        for (const auto& one : everybody(game, home)) CHECK(people(again).person(one.id) && people(again).person(one.id)->age == one.age && people(again).person(one.id)->job == one.job);
    });

    test("one can wish them well once on that day, and a present is worth more", [] {
        TestFolder files;
        write(files, "start = a\n", days);
        Playing game(files.folder);
        game.run(3);
        ObjectId who = 0;
        Person person;
        for (int day = 0; day < 6 && who == 0; ++day) {
            nextDay(game);
            for (const auto& [object, one] : people(game).here()) {
                if (birthdays(game).isToday(one.id)) who = object, person = one;
            }
        }
        CHECK(who != 0 && game.value("birthdays").find(person.first) != std::string::npos);
        beside(game, who);
        auto& screen = game.kernel.get<Interface>();
        People& all = people(game);
        all.meet(who);
        CHECK(all.answer() == "It is my birthday" && screen.menu() && screen.menu()->text.find("It is their birthday today") != std::string::npos);
        const auto choice = [&] {
            const auto& choices = screen.menu()->choices;
            return std::find_if(choices.begin(), choices.end(), [](const MenuChoice& one) { return one.text == "Happy birthday!"; });
        };
        const double before = all.hearts(person.id);
        CHECK(choice() != screen.menu()->choices.end());
        const auto wishes = choice()->chosen;
        wishes();
        CHECK(all.hearts(person.id) == before + 7 && all.answer() == "You remembered" && game.value("cake") == "1");
        game.run(0.1);
        all.meet(who);
        CHECK(choice() == screen.menu()->choices.end());
        game.say("give 2 loaf");
        all.give(who, "loaf");
        const double gift = all.hearts(person.id) - before - 7;
        CHECK(gift == 28 || gift == 22);
        all.give(who, "loaf");
        CHECK(all.hearts(person.id) - before - 7 - gift <= 4);
        screen.closeAll();
        nextDay(game);
        CHECK(!birthdays(game).isToday(person.id));
    });

    test("races have their own looks and objects, and age changes what one sees but not what children get", [] {
        TestFolder files;
        write(files, "start = a\n", days + "[race human]\nshown = no\nshare = 0\n[race giant]\ntitle = Giant\nobject = big\nwears = hat: Crown\nsays = Hm\n[age 18]\nwears = hat: None\npace = 0.5\n[age 40]\nstops working = 1\nworks as = rest\nwears = hat: Tall\n[job rest]\nshare = 0\n");
        files.write("scenes/a.txt", scene + "[object big]\ncontrols = npc\nmodel = hero\nscale = 1.5\nstarts = no\nwanders = 6\nspeed = 3\nwhen used = meet\n");
        Playing game(files.folder);
        game.run(3);
        int old = 0, young = 0;
        for (const auto& [object, one] : people(game).here()) {
            CHECK(one.race == "giant" && one.looks == "hat=Crown;race=giant");
            const std::string name = [&, id = object] {
                for (const auto& placed : game.project().objects()) {
                    if (placed.id == id) return placed.data->name;
                }
                return std::string();
            }();
            CHECK(name == (one.age >= 18 ? "big" : "child"));
            CHECK(one.shown == (one.age < 18 ? one.looks : one.age < 40 ? "hat=None;race=giant" : "hat=Tall;race=giant"));
            CHECK((one.job == "rest") == (one.age >= 40));
            ++(one.age >= 40 ? old : young);
        }
        CHECK(old > 0 && young > 0);
        // Somebody turns 40.
        const std::string home = people(game).villages().front();
        for (const auto& one : everybody(game, home)) (void)people(game).setAge(one.id, 41);
        for (const auto& one : everybody(game, home)) CHECK(one.job == "rest" && one.shown == "hat=Tall;race=giant" && one.looks == "hat=Crown;race=giant");
        game.run(1);
        const auto [object, person] = people(game).here().front();
        beside(game, object);
        people(game).meet(object);
        CHECK(game.kernel.get<Interface>().menu()->text.find("Giant, rest") != std::string::npos);
        CHECK(game.kernel.get<Families>().raises(person.id) == false);
    });

    test("mistakes in the files are named", [] {
        const auto problem = [](const std::string& more) {
            TestFolder files;
            try {
                write(files, "start = a\n", more);
                Playing game(files.folder);
            } catch (const std::exception& wrong) {
                return std::string(wrong.what());
            }
            return std::string();
        };
        CHECK(problem("[birthdays]\n").find("Say what they answer") != std::string::npos);
        CHECK(problem("[birthdays]\nthanks = Hi\nwhen wished = nonsense\n").find("nonsense") != std::string::npos);
        CHECK(problem("[age old]\n").find("The name is the years") != std::string::npos);
        CHECK(problem("[age 60]\nstops working = 1\nworks as = nobody\n").find("There is no [job nobody]") != std::string::npos);
        CHECK(problem("[race elf]\nobject = elf\n").find("There is no [object elf]") != std::string::npos);
    });
    return failures == 0 ? 0 : 1;
}
