// Made by AI
// Sides of creatures and people that fight each other, and those who stay out of it.

#include <algorithm>
#include <cmath>

#include "accursed/factions/factions.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value health]\nstart = 100\n[value coins]\n[value blows]\n[value life]\nstart = 10\nleast = 0\nwhen least = add 5 coins; disappear\n"
    "[factions]\nwhen hit = add 1 blows\nangry for = 4\n[faction dead]\ntitle = The dead\nmembers = ghoul\nattacks = pack\nhits = 3\n[faction pack]\nmembers = wolf\nhits = 2\nevery = 0.5\n[faction trade]\nmembers = trader\nhits = 4\n";
const std::string ground = "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 20\n[object hero]\ncontrols = player\nmodel = hero\nposition = 0, 1, -40\n";
std::string one(const std::string& name, double x, double z, const std::string& more = "") {
    return "[object " + name + "]\nmodel = hero\ncontrols = npc\nspeed = 4\nposition = " + std::to_string(x) + ", 0, " + std::to_string(z) + "\n" + more;
}
struct Game {
    explicit Game(const std::string& others, const std::string& more = "", const std::string& start = "") {
        std::string missing; // every faction needs its members in the files
        for (const std::string name : {"ghoul", "wolf", "trader"}) {
            if (others.find("[object " + name + "]") == std::string::npos) missing += one(name, 0, 0, "starts = no\n");
        }
        files.write("game.txt", rules + "[block stone]\n" + more).write("scenes/a.txt", ground + start + others + missing).write("models/hero.txt", "[part head]\nposition = 0, 0.9, 0\nsize = 0.5, 1.8, 0.5\n");
        game = std::make_unique<Playing>(files.folder);
        game->run(0.2);
    }
    TestFolder files;
    std::unique_ptr<Playing> game;
    Playing* operator->() { return game.get(); }
    bool there(const std::string& name) { return game->project().find(name) && game->scene().has(game->project().find(name)->id); }
    double life(const std::string& name) { return game->kernel.get<Gameplay>().value("life", name); }
    double apart(const std::string& a, const std::string& b) {
        const Vec3 x = game->at(a), y = game->at(b);
        return std::hypot(x.x - y.x, x.z - y.z);
    }
};

} // namespace

int main() {
    test("two sides go to each other and fight until one is beaten, and the player gets nothing for it", [] {
        Game game(one("ghoul", 0, 0, "values = 30 life\n") + one("wolf", 9, 0));
        CHECK(game->kernel.get<Factions>().of(game->project().find("wolf")->id) == "pack");
        game->run(1);
        CHECK(game.apart("ghoul", "wolf") < 7); // the wolf does not know yet
        game->run(8);
        CHECK(game.there("ghoul") && !game.there("wolf"));
        CHECK(game.life("ghoul") < 30); // it hit back
        CHECK(game->value("coins") == "0" && std::stod(game->value("blows")) >= 4);
        CHECK(game->failed.empty());
        const Vec3 rests = game->at("ghoul");
        game->run(1);
        CHECK(std::abs(game->at("ghoul").x - rests.x) < 0.5); // and goes on as before
    });
    test("they do not see through walls, and others are left alone", [] {
        Game game(one("ghoul", 0, 0) + one("wolf", 9, 0) + one("trader", 0, 5) + "[object wall]\nposition = 5, 2, 0\nsize = 1, 8, 60\nbody = still\n");
        game->run(4);
        CHECK(game.life("wolf") == 10 && game.life("ghoul") == 10 && game.life("trader") == 10);
        CHECK(game.apart("ghoul", "wolf") > 8);
    });
    test("a neutral side only fights those who attacked first, and forgets", [] {
        Game game(one("ghoul", 0, 0, "values = 500 life\n") + one("trader", 3, 0, "values = 500 life\nchases = 9\nchases when = provoked = yes\nwhen hit = provoke\nattack = if provoked = yes: add -1 health\n"));
        auto& factions = game->kernel.get<Factions>();
        game->run(2);
        CHECK(game.life("ghoul") == 500 && !factions.attacks("trade", "dead"));
        factions.provoke("trade", "dead");
        game->run(2);
        CHECK(game.life("ghoul") < 500 && game.life("trader") < 500); // the other side is angry now too
        // A player who hits one of them makes all of them angry.
        const ObjectId trader = game->project().find("trader")->id;
        CHECK(game->kernel.get<Commands>().read("provoked", {"a", game->project().player(), trader}) == "no");
        CHECK(game->kernel.get<Commands>().read("faction", {"a", game->project().player(), trader}) == "trade");
        CHECK(game->kernel.get<Commands>().run("provoke", {"a", game->project().player(), trader}));
        CHECK(game->kernel.get<Commands>().read("provoked", {"a", game->project().player(), trader}) == "yes");
        game->run(4.2);
        CHECK(game->kernel.get<Commands>().read("provoked", {"a", game->project().player(), trader}) == "no");
    });
    test("a player who is nearer goes before an enemy, and an object can say how hard it hits", [] {
        Game game(one("ghoul", 0, -33, "chases = 12\nattack = add -1 health\n") + one("wolf", 0, -22, "values = 100 life\n"));
        game->run(2.5);
        CHECK(std::stod(game->value("health")) < 100 && game.life("wolf") == 100);
        Game hard(one("ghoul", 0, 0, "faction hits = 20\nfaction every = 30\n") + one("wolf", 2, 0, "values = 25 life\n"));
        hard->run(2);
        CHECK(hard.life("wolf") == 5);
    });
    test("people of villages take the side of their race, and those of another side do not hurt them", [] {
        const auto play = [](const std::string& race, int version) {
            const std::string town = "[block wall]\n[block planks]\n[block step]\n[block tilt]\n[block door]\n[block bed]\n[block gravel]\n[room home]\nfurniture = bed, bed\n[building house]\nwalls = wall\nfloor = planks\nstairs = step\nroof stairs = tilt\ndoor = door\nthemes = home\n"
                                     "[village oaks]\nhouses = house\nroad = gravel\nmany = 6\n[people]\nobjects = villager\nlive in = oaks\nbeds = bed\nleast = 8\nmost = 8\nwomen = Ada\nmen = Tom\nfamilies = Reed\n[day]\nstarts = 12\n[job guard]\nnot for = vampire\nfights = add -1 life to this\nsees = 40\n[job watcher]\nraces = vampire\nsince version = 3\nshare = 5\n[job mage]\nraces = vampire\nshare = 0\nleast = 2\nleast since version = 3\n"
                                     "[graves]\nmonsters = biter\nmonsters do = add -1 life to this\nmonsters reach = 20\nmonsters every = 0.5\nflees = 0\n"
                                     "[race human]\n[race vampire]\nshare = 0\nvillages = 1\nsince version = 3\nnights = yes\n[faction night]\nmembers = biter\nraces = vampire\nattacks = day\n[faction day]\npeople = yes\nattacks = night\n";
            Game game(one("biter", 0, 0, "values = 500 life\nchases = 1\n") + "[object villager]\nvalues = 10 life\nstarts = no\nmodel = hero\ncontrols = npc\n", town, "[structures all]\npool = oaks\nevery = 200\nchance = 1\n");
            std::string land = ground;
            land.insert(land.find("depth"), "version = " + std::to_string(version) + "\n");
            game.game.reset();
            std::string hero = land.replace(land.find("0, 1, -40"), 9, "3, 1, 0");
            game.files.write("scenes/a.txt", hero + "[structures all]\npool = oaks\nevery = 200\nchance = 1\n" + one("biter", 0, 0, "values = 500 life\nchases = 1\n") + "[object villager]\nvalues = 10 life\nstarts = no\nmodel = hero\ncontrols = npc\n" + one("ghoul", 0, 0, "starts = no\n") + one("wolf", 0, 0, "starts = no\n") + one("trader", 0, 0, "starts = no\n"));
            game.game = std::make_unique<Playing>(game.files.folder);
            game->run(3);
            const auto all = game->kernel.get<People>().here();
            CHECK(!all.empty());
            bool hurt = false;
            int mages = 0;
            for (const auto& [object, person] : all) {
                CHECK(person.race == race && (person.job == (race == "vampire" ? "watcher" : "guard") || (race == "vampire" && person.job == "mage")));
                mages += person.job == "mage" ? 1 : 0;
                CHECK(game->kernel.get<Factions>().of(object) == (race == "vampire" ? "night" : "day"));
                for (const auto& placed : game->project().objects()) hurt = hurt || (placed.id == object && game.life(placed.name) < 10);
            }
            CHECK(hurt == (race == "human"));
            CHECK(mages == (race == "human" ? 0 : 2));
            CHECK((game.life("biter") < 500) == (race == "human"));
            // Vampires are free to work at night, and the others by day.
            const auto free = [&] { return std::any_of(all.begin(), all.end(), [&](const auto& someone) { return game->kernel.get<People>().isFree(someone.second.id); }); };
            CHECK(race == "human" || !free());
            CHECK(game->failed.empty());
        };
        play("vampire", 3);
        play("human", 2); // nobody changes where players were before
    });
    test("mistakes about factions say where they are", [] {
        const auto fails = [](const std::string& more, const std::string& object, const std::string& problem) {
            try {
                Game game(one("ghoul", 0, 0) + one("wolf", 9, 0) + one("trader", 0, 9) + object, more);
            } catch (const std::exception& error) {
                CHECK(std::string(error.what()).find(problem) != std::string::npos);
                return;
            }
            CHECK(false);
        };
        fails("[faction elves]\nattacks = orcs\n", "", "There is no [faction orcs]");
        fails("[faction elves]\nmembers = elf\n", "", "There is no [object elf]");
        fails("[faction elves]\nmembers = wolf\n", "", "is in 'pack' already");
        fails("[faction elves]\npeople = yes\n[faction orcs]\npeople = yes\n", "", "are in 'elves' already");
        fails("[faction elves]\nreach = 0\n", "", "out of range");
        fails("[faction elves]\nraces = elf\n", "", "There is no [race elf]");
        fails("[race elf]\n[faction a]\nraces = elf\n[faction b]\nraces = elf\n", "", "is in 'a' already");
        fails("[faction]\n", "", "needs a name");
        fails("", one("elf", 5, 5, "faction hits = -1\n"), "out of range");
    });
    return failures == 0 ? 0 : 1;
}
