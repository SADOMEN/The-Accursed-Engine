// Made by AI
// Creatures that see, hear and smell, and players who sneak past them.

#include <chrono>
#include <thread>

#include "accursed/animation/animation.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/network/network.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/senses/senses.hpp"
#include "accursed/world/world_module.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = one\n[value life]\nstart = 100\nleast = 0\n[value quiet]\n[value stealth]\n[value seen]\n"
    "[senses]\nusual = sight 1, hearing 0.7\nseen = 100-quiet\nnoise = 100-quiet\nlife = life\nwhen unnoticed = add 1 stealth\nwhen noticed = add 1 seen\nevery = 1\nforgets after = 2\n";
// The creature looks to the right, and the player is on that side or behind it.
std::string scene(double heroAt, const std::string& creature, const std::string& more = "") {
    return "environment = 2D\n[object hero]\ncontrols = player\nposition = " + std::to_string(heroAt) + ", 0.5\nsize = 1, 1\nspeed = 4\n[object beast]\ncontrols = npc\nposition = 0, 0.5\nsize = 1, 1\nmodel = person\nturn = 0, 270, 0\nvalues = 100 life\n" + (creature.find("speed") == std::string::npos ? "speed = 3\n" : "") + creature + "\n"
           "[object floor]\nposition = 0, -1\nsize = 90, 2\nbody = still\n" + more;
}

struct Game {
    Game(double heroAt, const std::string& creature, const std::string& more = "", const std::string& own = rules) {
        files.write("game.txt", own).write("scenes/one.txt", scene(heroAt, creature, more)).write("models/person.txt", "[part head]\nsize = 1, 1, 1\n");
        game = std::make_unique<Playing>(files.folder);
        game->run(0.05);
        start = game->at("beast").x;
    }
    TestFolder files;
    std::unique_ptr<Playing> game;
    double start = 0;
    Playing* operator->() { return game.get(); }
    Senses& senses() { return game->kernel.get<Senses>(); }
    double value(const std::string& name, const std::string& object = "") { return game->kernel.get<Gameplay>().value(name, object); }
    double moved() { return game->at("beast").x - start; }
    void hold(const std::string& key, bool down) { game->kernel.messages().publish(KeyChanged{key, down}); }
};

} // namespace

int main() {
    test("without senses, everybody who is near is known", [] {
        Game game(8, "chases = 12", "", "start = one\n[value life]\n");
        game->run(1);
        CHECK(game.moved() > 1 && !game.senses().here());
    });
    test("what sees comes, unless there is a wall in between", [] {
        Game open(8, "chases = 12\nsenses = sight 12");
        open->run(1.5);
        CHECK(open.moved() > 1 && open->value("noticed") == "100" && open->value("noticed word") == "Noticed");
        Game wall(8, "chases = 12\nsenses = sight 12", "[object wall]\nposition = 4, 2\nsize = 1, 6\nbody = still\n");
        wall->run(1.5);
        CHECK(wall.moved() < 0.1 && wall->value("noticed") == "0");
        Game away(14, "chases = 12\nsenses = sight 12");
        away->run(1.5);
        CHECK(away.moved() < 0.1);
    });
    test("what is blind hears those who walk, also behind a wall, but not those who stand or sneak", [] {
        const std::string wall = "[object wall]\nposition = 2, 2\nsize = 1, 6\nbody = still\n";
        Game game(7, "chases = 12\nsenses = hearing 14", wall);
        game->run(1.5);
        CHECK(game.moved() < 0.1);
        game->say("sneak");
        CHECK(game.senses().sneaking() && game->value("sneaking") == "yes");
        game.hold("d", true);
        const double before = game->at("hero").x;
        game->run(0.5);
        CHECK(std::abs(game->at("hero").x - before - 1) < 0.25); // half as fast
        CHECK(game->value("noticed") == "0" && game.moved() < 0.1);
        game->say("sneak");
        game.hold("d", false);
        game.hold("a", true);
        game->run(0.4);
        game.hold("a", false);
        CHECK(game->failed.empty() && game->value("noticed") != "0");
        // A noise of any kind does it as well.
        Game loud(7, "chases = 12\nsenses = hearing 14", wall);
        loud->say("noise 3");
        loud->run(1);
        CHECK(loud->value("noticed") == "100");
    });
    test("what smells does not care about sneaking", [] {
        Game game(5, "chases = 12\nsenses = smell 9", "[object wall]\nposition = 2, 2\nsize = 1, 6\nbody = still\n");
        game->say("sneak");
        game->run(1.5);
        CHECK(game->value("noticed") == "100");
    });
    test("sneaking makes one harder to see, and skill does too", [] {
        const auto noticedAt = [](double at, bool sneaks, double quiet) {
            Game game(at, "chases = 14\nsenses = sight 14\nspeed = 0.01");
            game->say("set quiet to " + std::to_string(static_cast<int>(quiet)));
            if (sneaks) game->say("sneak");
            game->run(3);
            return game->value("noticed") == "100";
        };
        CHECK(noticedAt(10, false, 0) && !noticedAt(10, true, 0) && noticedAt(5, true, 0) && !noticedAt(5, true, 60));
    });
    test("whoever sneaks past somebody learns from it, and running ends it", [] {
        Game game(10, "chases = 14\nsenses = sight 14\nspeed = 0.01");
        game->say("sneak");
        game.hold("d", true);
        game->run(1.4);
        CHECK(game.value("stealth") >= 1 && game.value("seen") == 0);
        game.hold("d", false);
        game.hold("a", true);
        game->run(5);
        CHECK(game.value("seen") == 1);
        game.hold("shift", true);
        game->run(0.1);
        CHECK(!game.senses().sneaking());
    });
    test("they look where they noticed somebody last, and forget it after a while", [] {
        Game game(5, "chases = 12\nsenses = hearing 14\nspeed = 0.01");
        game->say("noise 3");
        game->run(1);
        CHECK(game->value("noticed") == "100");
        game->run(3.5);
        CHECK(game->value("noticed") != "100");
    });
    test("whoever is hurt knows it", [] {
        Game game(6, "chases = 12\nsenses = hearing 14");
        game->run(0.5);
        CHECK(game->value("noticed") == "0");
        game->kernel.get<Gameplay>().setValue("life", 50, "beast");
        game->run(0.2);
        CHECK(game->value("noticed") == "100");
        // Not when somebody else did it.
        Game other(6, "chases = 12\nsenses = hearing 14");
        other->run(0.5);
        other.senses().hurtByOther(other->project().find("beast")->id);
        other->kernel.get<Gameplay>().setValue("life", 50, "beast");
        other->run(0.2);
        CHECK(other->value("noticed") == "0");
    });
    test("animals that run away can be sneaked up to", [] {
        Game game(5, "mind = coward\nsenses = hearing 14\nwanders = 0");
        game->run(1);
        CHECK(std::abs(game.moved()) < 0.1);
        game.hold("d", true);
        game->run(1.5);
        CHECK(game.moved() < -0.5 && game->value("noticed") == "0"); // it does not come for anybody
    });
    test("a guest is noticed or not as they go themselves, and knows it", [] {
        const std::string net = rules + "[network]\nport = " + std::to_string(49200 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 8000) + "\nreach = this computer\n", beast = "chases = 14\nsenses = sight 14\nspeed = 0.01";
        Game host(30, beast, "", net), guest(30, beast, "", net);
        const auto both = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host->run(1.0 / 60);
                guest->run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        CHECK(host->say("host") && guest->say("sneak") && guest->say("nickname Ann") && guest->say("join 127.0.0.1"));
        both(2);
        CHECK(guest->kernel.get<Network>().role() == NetworkRole::guest);
        Placement near_ = guest->scene().placement(guest->project().player());
        near_.position.x = 12;
        guest->scene().place(guest->project().player(), near_);
        if (!guest.senses().sneaking()) guest->say("sneak");
        both(1);
        const ObjectId there = guest->project().find("beast")->id;
        const auto noticed = [&] { return guest->kernel.get<Commands>().read("noticed by this", Doer{"one", guest->project().player(), there}).value_or(""); };
        guest->run(0.1);
        guest->say("sneak");
        both(5);
        CHECK(guest->value("noticed") == "100" && host->value("noticed") == "0" && noticed() == "yes");
        guest->say("sneak");
        both(4);
        CHECK(guest->value("noticed") != "100" && noticed() == "no");
    });
    test("mistakes in the files are named", [] {
        const auto wrong = [](const std::string& creature, const std::string& own, const std::string& problem) {
            try {
                Game game(5, creature, "", own);
            } catch (const std::exception& error) {
                if (std::string(error.what()).find(problem) == std::string::npos) std::printf("%s\n", error.what());
                CHECK(std::string(error.what()).find(problem) != std::string::npos);
                return;
            }
            CHECK(false);
        };
        wrong("senses = taste 4", rules, "should be sight, hearing and smell");
        wrong("sight angle = 900", rules, "should be from 1 to 360");
        wrong("", "start = one\n[value life]\n[senses]\nnoise = loudness\n", "should be a sum");
        wrong("", "start = one\n[value life]\n[senses]\nlife = blood\n", "There is no [value blood]");
        wrong("", "start = one\n[value life]\n[senses]\nwhen noticed = shout\n", "shout");
    });
    return failures == 0 ? 0 : 1;
}
