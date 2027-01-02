// Made by AI
// Creatures that players tame, and golems that they build.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#include "accursed/commands/commands.hpp"
#include "accursed/companions/companions.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/network/network.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value life]\nleast = 0\nwhen least = add 1 beaten; disappear\n[value beaten]\n[value health]\nstart = 100\n[value tamed]\n[value skill]\nstart = 10\n[block stone]\n"
    "[item meat]\ntitle = Meat\n[item wool]\ntitle = Wool\n[item golem]\ntitle = Golem\nused up = no\nwhen used = new companion golem for golem\n[item blade]\ntitle = Blade arm\n[item hammer]\ntitle = Hammer arm\n[item plate]\ntitle = Plate\n"
    "[companions]\nmost = 2+skill/10\ndamage = 100+skill\nharm = 100-skill\n"
    "[companion wolf]\ntitle = Wolf\neats = meat\nchance = 1\nheals = 5\nlife = 40\nhits = 10\nhits every = 0.5\ntakes = 3\nneeds = skill >= 5\nwhen tamed = add 1 tamed\ngives = 2 wool\ngives every = 3\nyoung = pup\nrests = 6\nfeast = 2\ncarries = 15\n"
    "[companion pup]\ntitle = Pup\neats = meat\ngrows into = wolf\ngrows after = 3\n"
    "[companion golem]\ntitle = Golem\nlife = 100\nhits = 20\nhits every = 0.5\nroom = 2\nitem = golem\n"
    "[limb blade]\nslot = arm\nfits = golem\nhits = 15\nquicker = 20\n[limb hammer]\nslot = arm\nfits = golem\nhits = 30\n[limb plate]\nfits = golem\nlife = 50\narmor = 4\n";
const std::string npc = "model = hero\ncontrols = npc\nstarts = no\nspeed = 5\njump = 9\nvalues = 20 life\nwhen used = companion\n";

struct Game {
    explicit Game(const std::string& more = "") {
        files.write("game.txt", rules + more)
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 20\n[object hero]\ncontrols = player\nmodel = hero\nposition = 0, 1, 0\nspeed = 5\n[object wolf]\n" + npc +
                                       "chases = 12\nchases when = tame = no\n[object pup]\n" + npc + "[object golem]\n" + npc + "[object bear]\n" + npc + "chases = 14\n")
            .write("models/hero.txt", "[part head]\nposition = 0, 0.9, 0\nsize = 0.5, 1.8, 0.5\n");
        game = std::make_unique<Playing>(files.folder);
        game->run(0.3);
    }
    Playing* operator->() { return game.get(); }
    const std::vector<Companion>& all() { return game->kernel.get<Companions>().all(); }
    Interface& screen() { return game->kernel.get<Interface>(); }
    Gameplay& play() { return game->kernel.get<Gameplay>(); }
    std::string make(const std::string& name, double x, double z) {
        const Vec3 at{x, game->at("hero").y + 0.2, z};
        const ObjectId made = game->project().make(name, &at);
        for (const auto& one : game->project().objects()) {
            if (one.id == made) return one.name;
        }
        return "";
    }
    double toPlayer(const std::string& name) {
        const Vec3 a = game->at(name), b = game->at("hero");
        return std::hypot(a.x - b.x, a.z - b.z);
    }
    bool there(const std::string& name) {
        const PlacedObject* one = game->project().find(name);
        return one && game->scene().has(one->id);
    }
    void use(const std::string& name) {
        while (screen().menu()) screen().close();
        CHECK(game->kernel.get<Commands>().run("companion", {"a", game->project().player(), game->project().find(name)->id}));
    }
    // The choice whose text begins like this. Empty when it cannot be chosen.
    bool choose(const std::string& text) {
        const MenuData* menu = screen().menu();
        for (const auto& one : menu ? menu->choices : std::vector<MenuChoice>{}) {
            if (!one.text.starts_with(text)) continue;
            if (one.dim) return false;
            const auto chosen = one.chosen;
            if (one.closes) screen().close();
            chosen();
            return true;
        }
        return false;
    }
    TestFolder files;
    std::unique_ptr<Playing> game;
};

} // namespace

int main() {
    test("a creature is tamed with what it likes, and follows from then on", [] {
        Game game;
        const std::string wolf = game.make("wolf", 5, 0);
        game.use(wolf);
        CHECK(game.screen().menu()->text == "It likes: Meat" && !game.choose("Give it"));
        game->say("give 3 meat");
        game.use(wolf);
        CHECK(game.choose("Give it Meat (3)") && game.all().size() == 1 && game.all()[0].object == wolf && game.play().count("meat") == 2 && game->value("tamed") == "1" && game->value("companions") == "1");
        CHECK(game.play().value("life", wolf) == 40);
        while (game.screen().menu()) game.screen().close();
        Placement far_ = game->scene().placement(game->project().player());
        far_.position.x -= 12;
        game->scene().place(game->project().player(), far_);
        game->run(4);
        CHECK(game.toPlayer(wolf) < 6);
        // It stays where it is told to.
        game.use(wolf);
        CHECK(game.choose("Stay here") && game.all()[0].order == "stay");
        while (game.screen().menu()) game.screen().close();
        far_.position.x += 20;
        game->scene().place(game->project().player(), far_);
        game->run(2);
        CHECK(game.toPlayer(wolf) > 12);
        game->say("companions");
        CHECK(game.choose("Wolf") && game.all()[0].order == "follow");
        // One that is far away comes back.
        far_.position.x += 60;
        game->scene().place(game->project().player(), far_);
        while (game.screen().menu()) game.screen().close();
        game->run(3);
        CHECK(game.toPlayer(wolf) < 8);
        game.use(wolf);
        CHECK(game.choose("Let it go") && game.all().empty() && game.there(wolf));
    });
    test("skill decides whether one can, and how many", [] {
        Game game;
        game->say("give 9 meat");
        game->say("set skill to 0");
        const std::string wolf = game.make("wolf", 4, 0);
        game.use(wolf);
        CHECK(game.screen().menu()->text == "You do not know enough about these creatures yet");
        game->say("set skill to 10");
        for (int i = 0; i < 4; ++i) {
            const std::string one = i == 0 ? wolf : game.make("wolf", 4, i * 2.0);
            game.use(one);
            game.choose("Give it");
        }
        CHECK(game.all().size() == 3 && game.play().count("meat") == 6);
    });
    test("it fights whoever comes after the player, is hurt, and can die", [] {
        Game game;
        game->say("give 2 meat");
        const std::string wolf = game.make("wolf", 2, 0);
        game.use(wolf);
        game.choose("Give it");
        while (game.screen().menu()) game.screen().close();
        const std::string bear = game.make("bear", 6, 0);
        game->run(5);
        CHECK(!game.there(bear) && game->value("beaten") == "1" && game.play().value("life", wolf) < 40);
        const double life = game.play().value("life", wolf);
        game.use(wolf);
        CHECK(game.choose("Feed it") && game.play().value("life", wolf) == life + 5);
        while (game.screen().menu()) game.screen().close();
        game.play().setValue("life", 1, wolf);
        (void)game.make("bear", 6, 0);
        game->run(4);
        CHECK(game.all().empty() && !game.there(wolf));
    });
    test("it gives something now and then, and two of them have young ones who grow up", [] {
        Game game;
        game->say("give 5 meat");
        const std::string one = game.make("wolf", 2, 0), other = game.make("wolf", 3, 1);
        for (const auto& name : {one, other}) {
            game.use(name);
            game.choose("Give it");
        }
        game.use(one);
        CHECK(!game.choose("Take 2 Wool") && !game.choose("Have young ones"));
        while (game.screen().menu()) game.screen().close();
        game->run(3.5);
        game.use(one);
        CHECK(game.choose("Take 2 Wool") && game.play().count("wool") == 2);
        CHECK(game.choose("Have young ones") && game.all().size() == 3 && game.all()[2].kind == "pup" && game.play().count("meat") == 1 && game->value("companions carry") == "30" && !game.choose("Have young ones"));
        while (game.screen().menu()) game.screen().close();
        game->run(4);
        CHECK(game.all().size() == 3 && game.all()[2].kind == "wolf");
        CHECK(!game.there("pup"));
    });
    test("a golem comes out of an item, gets parts, and goes back into it", [] {
        Game game;
        for (const char* what : {"golem", "blade", "hammer", "plate"}) game->say(std::string("give 1 ") + what);
        game->say("use item golem");
        CHECK(game->failed.empty() && game.all().size() == 1 && game.play().count("golem") == 0);
        const std::string golem = game.all()[0].object;
        CHECK(game.play().value("life", golem) == 100);
        game.use(golem);
        CHECK(game.choose("Parts") && game.choose("Put on: Blade arm") && game.play().count("blade") == 0);
        // Only one goes on each arm.
        CHECK(!game.choose("Put on: Hammer arm") && game.choose("Put on: Plate") && game.play().value("life", golem) == 150 && game.all()[0].parts.size() == 2);
        CHECK(game.choose("Take off: Blade arm") && game.play().count("blade") == 1 && game.choose("Put on: Hammer arm"));
        game.use(golem);
        CHECK(game.screen().menu()->text == "Life 150 / 150.  Damage 50");
        CHECK(game.choose("Take it apart and along") && game.all().empty() && !game.there(golem) && game.play().count("golem") == 1 && game.play().count("hammer") == 1 && game.play().count("plate") == 1);
    });
    test("they are in saved games", [] {
        Game game;
        game->say("give 1 meat");
        const std::string wolf = game.make("wolf", 2, 0);
        game.use(wolf);
        game.choose("Give it");
        for (const auto& one : game.screen().menu()->choices) {
            if (one.text == "Name") one.typed("Fen;ris/");
        }
        game.choose("Guard this place");
        CHECK(game.all()[0].name == "Fenris");
        const SaveData saved = game->project().save();
        Game other;
        other->project().restore(saved);
        other->run(0.5);
        CHECK(other.all().size() == 1 && other.all()[0].name == "Fenris" && other.all()[0].order == "guard" && other.there(other.all()[0].object) && other.play().value("life", other.all()[0].object) == 40);
    });
    test("a guest has their own", [] {
        const std::string net = "[network]\nport = " + std::to_string(49200 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 8000) + "\nreach = this computer\n";
        Game host(net), guest(net);
        const auto run = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host->run(1.0 / 60);
                guest->run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        CHECK(host->say("host") && guest->say("nickname Ann") && guest->say("join 127.0.0.1"));
        run(2);
        guest->say("give 1 golem");
        guest->say("give 1 plate");
        guest->say("use item golem");
        run(2);
        CHECK(host.all().size() == 1 && host.all()[0].owner == "Ann" && guest.all().size() == 1 && guest->value("companions") == "1" && host->value("companions") == "0");
        if (guest.all().empty()) return;
        guest.use(guest.all()[0].object);
        CHECK(guest.choose("Parts") && guest.choose("Put on: Plate"));
        run(1.5);
        CHECK(host.all()[0].parts.size() == 1 && guest.all()[0].parts.size() == 1);
        host.use(host.all()[0].object);
        CHECK(!host.screen().menu());
        guest.use(guest.all()[0].object);
        CHECK(guest.choose("Take it apart and along"));
        run(1.5);
        CHECK(host.all().empty() && guest.all().empty() && guest.play().count("golem") == 1 && guest.play().count("plate") == 1);
    });
    test("a large enough village has a golem that walks around it, and gets another one later", [] {
        TestFolder files;
        files.write("game.txt", "start = a\n[value life]\nleast = 0\nwhen least = disappear\n[block stone]\n[block wall]\n[block planks]\n[block step]\n[block tilt]\n[block door]\n[block bed]\n[block gravel]\n[block well]\n"
                                "[room home]\nfurniture = bed, bed\n[building house]\nwalls = wall\nfloor = planks\nstairs = step\nroof stairs = tilt\ndoor = door\nthemes = home\n[village oaks]\nhouses = house\nroad = gravel\nmany = 4\nmiddle = well\n"
                                "[race folk]\nshare = 1\n[people]\nobjects = villager\nlive in = oaks\nbeds = bed\nleast = 4\nmost = 4\nwomen = Ada\nmen = Tom\nfamilies = Reed\n[day]\nstarts = 12\n[job baker]\n"
                                "[companion golem]\nhits = 5\nvillages of = folk\none for = 4\nmost = 1\n")
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 20\n[structures all]\npool = oaks\nevery = 400\nchance = 1\n[object hero]\ncontrols = player\nmodel = hero\nposition = 20, 1, 20\n"
                                   "[object villager]\nvalues = 10 life\nstarts = no\nmodel = hero\ncontrols = npc\n[object golem]\nvalues = 50 life\nstarts = no\nmodel = hero\ncontrols = npc\nspeed = 5\nwhen used = companion\n")
            .write("models/hero.txt", "[part head]\nposition = 0, 0.9, 0\nsize = 0.5, 1.8, 0.5\n")
            .write("structures/well.txt", "[blocks]\nw = well\n[layer]\n1 = w\n");
        Playing game(files.folder);
        game.run(12);
        const auto& all = game.kernel.get<Companions>().all();
        CHECK(all.size() == 1);
        if (all.empty()) return;
        CHECK(all[0].village == "0 0" && all[0].order == "wander" && all[0].place.x == 0 && all[0].place.z == 0);
        const std::string name = all[0].object;
        const Vec3 before = game.at(name);
        double farthest = 0; // it may be back again at the end
        for (int seconds = 0; seconds < 20; ++seconds) {
            game.run(1);
            farthest = std::max(farthest, std::hypot(game.at(name).x - before.x, game.at(name).z - before.z));
        }
        CHECK(farthest > 1 && all.size() == 1);
        CHECK(game.kernel.get<Commands>().run("companion", {"a", game.project().player(), game.project().find(name)->id}) && !game.kernel.get<Interface>().menu());
        game.kernel.get<Gameplay>().setValue("life", 0, name);
        game.run(12);
        CHECK(all.empty());
    });
    test("an animal to ride is tamed with food or by riding it, and then belongs to the player", [] {
        // It throws nobody off, or almost always does.
        const auto stable = [](const std::string& wild) {
            return "[vehicle wolf]\nmoves = animal\nspeed = 8\nthrows off = " + wild + "\nwhen tamed = befriend\n[companion bear]\ntitle = Bear\neats = meat\nchance = 1\nlife = 30\ndoes = Ride: ride | Praise: add 1 beaten\nwild does = Ride: ride\n"
                   "[vehicle bear]\nmoves = animal\nspeed = 8\nthrows off = " + wild + "\nwhen tamed = befriend\n";
        };
        Game calm(stable("0"));
        const std::string bear = calm.make("bear", 2, 0);
        calm->run(0.2);
        calm.use(bear);
        CHECK(calm.choose("Ride") && calm->value("riding") == "bear" && calm.all().empty());
        calm->run(4);
        CHECK(calm.all().size() == 1 && calm.all()[0].object == bear && calm->value("riding") == "bear");
        // It goes where its rider wants, and comes along afterwards.
        calm->key("w", true);
        calm->run(2);
        calm->key("w", false);
        const Vec3 there = calm->at(bear);
        CHECK(std::hypot(there.x, there.z) > 6);
        calm->say("get off");
        calm->run(0.5);
        calm.use(bear);
        CHECK(calm.choose("Stay here") && calm.choose("Praise") && calm->value("beaten") == "1");
        while (calm.screen().menu()) calm.screen().close();
        calm->run(3);
        CHECK(std::hypot(calm->at(bear).x - there.x, calm->at(bear).z - there.z) < 3);
        // One that somebody tamed by riding and let go needs no food.
        calm.use(bear);
        CHECK(calm.choose("Let it go") && calm.all().empty());
        calm.use(bear);
        CHECK(calm.choose("Come with me") && calm.all().size() == 1);

        // One that was fed first throws nobody off.
        Game wild(stable("0.95"));
        wild->say("give 1 meat");
        const std::string fed = wild.make("bear", 2, 0);
        wild->run(0.2);
        wild.use(fed);
        CHECK(wild.choose("Give it") && wild.all().size() == 1);
        wild.use(fed);
        CHECK(wild.choose("Ride"));
        wild->run(12);
        CHECK(wild->value("riding") == "bear" && wild.all().size() == 1);
    });
    test("mistakes in the files are named", [] {
        const auto wrong = [](const std::string& more, const std::string& problem) {
            try {
                Game game(more);
            } catch (const std::exception& error) {
                if (std::string(error.what()).find(problem) == std::string::npos) std::printf("%s\n", error.what());
                CHECK(std::string(error.what()).find(problem) != std::string::npos);
                return;
            }
            CHECK(false);
        };
        wrong("[companion cat]\n", "This needs the name of an [object]");
        wrong("[companion bear]\ndoes = ride\n", "should be a title and commands");
        wrong("[companion bear]\neats = honey\n", "There is no [item honey]");
        wrong("[companion bear]\nyoung = cub\n", "There is no [companion cub]");
        wrong("[companion bear]\ngives = honey\n", "should be a number and an [item]");
        wrong("[limb stone]\n", "There is no [item stone]");
    });
    return failures == 0 ? 0 : 1;
}
