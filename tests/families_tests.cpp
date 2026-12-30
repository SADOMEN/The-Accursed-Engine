// Made by AI
// Marriage between grown-ups, children who grow up, adoption, chores and family trees.

#include <chrono>
#include <cmath>
#include <thread>

#include "accursed/families/families.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/looks/looks.hpp"
#include "accursed/network/network.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value coins]\n[block stone]\n[block wall]\n[block planks]\n[block step]\n[block tilt]\n[block door]\n[block bed]\n[block gravel]\n"
    "[item flowers]\n[item ring]\n[item band]\n[item papers]\n[item match]\n[item wheat]\n[day]\nstarts = 12\n"
    "[room home]\nfurniture = bed, bed\n[building house]\nwalls = wall\nfloor = planks\nstairs = step\nroof stairs = tilt\ndoor = door\nthemes = home\n"
    "[village oaks]\nhouses = house\nroad = gravel\nmany = 6\nstreets = 2\ncalled = Oak\nafter = -ford\n"
    "[names]\n[looks]\nstarts open = no\n[look hat]\nchoice 1 = None\nchoice 2 = Tall: hat\n[look eyes]\nreplaces = #112233\nusual = Blue\ncolors = Green #208040, Red #A02020\n"
    "[people]\nobjects = villager, child, baby\nlive in = oaks\nbeds = bed\nleast = 10\nmost = 10\nwomen = Ada, Mara, Ines\nmen = Tom, Bran, Olaf\nfamilies = Miller, Reed, Stone\nchildren = 0.2\nthanks = Thank you\n[job baker]\n";
const std::string families =
    "[families]\ncourts with = flowers\ncourts says = How lovely\npromises with = ring\npromises says = Yes\nweds with = band\nweds says = I do\nparts with = papers\npairs with = match\npaired = We will\ntoo soon = Too soon\ntaken = Taken\nparted = Farewell\nexpecting = Oh my\n"
    "when married = add 7 coins\nweddings = 0\nbirths = 0\ntwins = 0\nyears each day = 6\ninherits = eyes\n[chore field]\ntitle = Work on the field\nevery = 2\ngives = give 1 wheat\n";
const std::string body = "model = hero\ncontrols = npc\nstarts = no\nspeed = 3\nwanders = 4\nwhen used = meet\n";
const std::string scene =
    "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 40\n[structures all]\npool = oaks\nevery = 200\nchance = 1\n[object hero]\ncontrols = player\nmodel = hero\nposition = 1, 0, 0\n"
    "[object villager]\n" + body + "[object child]\nscale = 0.6\n" + body + "[object baby]\nscale = 0.4\n" + body;

TestFolder& write(TestFolder& files, const std::string& more = families) {
    return files.write("game.txt", rules + more).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n").write("models/hat.txt", "[part head]\n[part hat]\nposition = 0, 1.2, 0\nattached to = head\n");
}
People& people(Playing& game) { return game.kernel.get<People>(); }
Families& family(Playing& game) { return game.kernel.get<Families>(); }
ObjectId objectOf(Playing& game, const std::string& person) {
    for (const auto& [object, one] : people(game).here()) {
        if (one.id == person) return object;
    }
    return 0;
}
// Somebody who is grown up and has nobody.
Person single(Playing& game, const std::string& but = "") {
    for (const auto& [object, one] : people(game).here()) {
        if (one.age >= 18 && one.id != but && family(game).of(one.id).partner.empty()) return one;
    }
    throw std::runtime_error("nobody is free");
}
std::string gives(Playing& game, const std::string& person, const std::string& item) {
    game.say("give 1 " + item);
    people(game).give(objectOf(game, person), item);
    return people(game).answer();
}
void nextDay(Playing& game) {
    game.say("sleep until 11");
    game.run(1.5);
    game.say("sleep until 12");
    game.run(1.5);
}
Person marry(Playing& game) {
    const Person one = single(game);
    people(game).addHearts(one.id, 150);
    CHECK(gives(game, one.id, "flowers") == "How lovely" && gives(game, one.id, "ring") == "Yes" && gives(game, one.id, "band") == "I do");
    return one;
}

} // namespace

int main() {
    test("those who always lived in a village have families, and only grown-ups are married", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(4);
        const auto all = people(game).here();
        CHECK(all.size() == 10);
        int couples = 0;
        for (const auto& [object, one] : all) {
            const Relatives own = family(game).of(one.id);
            if (!own.partner.empty()) {
                ++couples;
                const auto other = people(game).person(own.partner);
                CHECK(other && other->age >= 18 && one.age >= 18 && family(game).of(own.partner).partner == one.id && other->family == one.family);
            }
            for (const auto& parent : own.parents) {
                const auto older = people(game).person(parent);
                CHECK(older && older->age - one.age >= 18);
            }
        }
        CHECK(couples >= 2);
    });

    test("a marriage goes step by step, and a second one at the same time is not possible", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(4);
        const Person one = single(game);
        CHECK(gives(game, one.id, "flowers") == "Too soon"); // they do not know the player yet
        people(game).addHearts(one.id, 150);
        CHECK(gives(game, one.id, "band") == "Too soon");
        CHECK(gives(game, one.id, "flowers") == "How lovely" && family(game).of(one.id).bond == "courting" && family(game).of("@").partner == one.id);
        CHECK(gives(game, one.id, "band") == "Too soon" && game.kernel.get<Gameplay>().count("band") == 2);
        CHECK(gives(game, one.id, "ring") == "Yes" && gives(game, one.id, "band") == "I do");
        CHECK(family(game).of(one.id).bond == "married" && game.value("coins") == "7" && game.value("married") == "yes");
        for (const auto& [object, other] : people(game).here()) {
            if (other.id == one.id) continue;
            people(game).addHearts(other.id, 150);
            CHECK(gives(game, other.id, "flowers") == (other.age < 18 ? "Too soon" : "Taken"));
        }
        CHECK(gives(game, one.id, "papers") == "Farewell" && family(game).of(one.id).partner.empty() && game.value("married") == "no");
    });

    test("a child is born, does chores, grows up, and stays the same in a saved world", [] {
        TestFolder files;
        write(files);
        SaveData kept;
        std::string id, name;
        {
            Playing game(files.folder);
            game.run(4);
            const Person one = marry(game);
            people(game).ask(objectOf(game, one.id), "child");
            CHECK(people(game).answer() == "Oh my" && family(game).of("@").children.empty());
            nextDay(game);
            game.run(2);
            const Relatives own = family(game).of("@");
            CHECK(own.children.size() == 1 && family(game).of(own.children.front()).parents == (std::vector<std::string>{one.id, "@"}));
            id = own.children.front();
            const auto child = people(game).person(id);
            CHECK(child && child->age < 18 && child->family == one.family && child->job.empty() && objectOf(game, id) != 0);
            name = child->first;
            nextDay(game);
            game.run(3);
            CHECK(people(game).person(id)->age == child->age + 6);
            const ObjectId object = objectOf(game, id);
            CHECK(object != 0);
            people(game).ask(object, "chore field");
            game.run(5);
            people(game).ask(object, "bring");
            CHECK(game.kernel.get<Gameplay>().count("wheat") == 2);
            people(game).ask(object, "come");
            CHECK(people(game).who(object)->order == "follow");
            people(game).ask(object, "go home");
            game.say("call family");
            CHECK(people(game).who(object)->order == "follow" && people(game).person(one.id)->order == "follow");
            CHECK(gives(game, id, "flowers") == "Too soon");
            kept = game.project().save();
        }
        Playing game(files.folder);
        game.project().restore(kept);
        game.run(3);
        CHECK(people(game).person(id)->first == name && family(game).of("@").children.size() == 1);
        for (int day = 0; day < 3; ++day) nextDay(game);
        game.run(3);
        const auto grown = people(game).person(id);
        CHECK(grown->age >= 18 && grown->job == "baker");
        const auto object = objectOf(game, id);
        CHECK(object != 0 && game.project().find(game.project().objects().front().name) != nullptr);
        people(game).addHearts(id, 200);
        CHECK(gives(game, id, "flowers") == "Too soon"); // never with somebody who grew up here
    });

    test("others can be brought together, and a child can be adopted and gets a name", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(4);
        const Person one = single(game), other = single(game, one.id);
        gives(game, one.id, "match");
        const bool related = family(game).of(one.id).parents == family(game).of(other.id).parents && !family(game).of(one.id).parents.empty();
        CHECK(gives(game, other.id, "match") == (related ? "Too soon" : "We will"));
        if (!related) CHECK(family(game).of(one.id).partner == other.id && game.kernel.get<Gameplay>().count("match") == 1);
        game.say("adopt");
        const auto own = family(game).of("@").children;
        CHECK(own.size() == 1 && people(game).person(own.front())->age == 4);
        Interface& screen = game.kernel.get<Interface>();
        family(game).open();
        CHECK(screen.menu() && screen.menu()->choices.size() == 2 && !screen.menu()->choices.front().details().empty());
        screen.menu()->choices.front().chosen();
        screen.menu()->choices.front().typed("Wil;low");
        screen.menu()->choices[1].chosen();
        screen.closeAll();
        CHECK(people(game).person(own.front())->first == "Willow");
        family(game).open();
        screen.openTab(1);
        CHECK(screen.menu()->choices.size() == 12); // everybody, the child, and to close it
    });

    test("a guest has a family of their own, and sees the others", [] {
        TestFolder files;
        write(files, families + "[network]\nport = " + std::to_string(49200 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 8000) + "\nreach = this computer\n");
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
        run(2.5);
        const Person one = single(host);
        people(host).addHeartsFor(one.id, "Ann", 150);
        Placement at = guest.scene().placement(objectOf(guest, one.id));
        at.position.x += 1.5;
        at.position.y += 0.6;
        guest.scene().place(guest.project().player(), at);
        run(0.4);
        for (const char* gift : {"flowers", "ring", "band"}) {
            guest.say("give 1 " + std::string(gift));
            people(guest).give(objectOf(guest, one.id), gift);
            run(0.4);
        }
        CHECK(family(host).of(one.id).partner == "@Ann" && family(guest).of(one.id).bond == "married" && guest.value("coins") == "7" && host.value("coins") == "0");
        guest.say("adopt");
        run(3);
        const auto own = family(guest).of("@Ann").children;
        CHECK(own.size() == 1 && family(host).of("@Ann").children == own);
        CHECK(people(guest).person(own.front()) && people(guest).person(own.front())->first == people(host).person(own.front())->first && objectOf(guest, own.front()) != 0);
        for (const auto& [object, person] : people(host).here()) CHECK(family(guest).of(person.id).partner == family(host).of(person.id).partner);
    });

    test("mistakes in the files are found", [] {
        const auto refused = [](const std::string& more, const std::string& words) {
            TestFolder files;
            write(files, more);
            CHECK_FAILS(Playing game(files.folder), words);
        };
        refused("[chore dig]\ngives = add 1 coins\n", "needs a [families]");
        refused("[families]\nweds with = gold\n", "no [item gold]");
        refused("[families]\ninherits = nose\n", "no [look nose]");
        refused("[families]\n[chore dig]\n", "Say what the child brings");
        refused("[families]\nbirths = 2\n", "out of range");
    });
    return failures == 0 ? 0 : 1;
}
