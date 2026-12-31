// Made by AI
// Bands who roam the land: for hire, after a creature, or after the player's coins.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#include "accursed/bands/bands.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value life]\nleast = 0\nwhen least = add 1 beaten; disappear\n[value beaten]\n[value health]\nstart = 100\n[value coins]\nstart = 50\n[value rewards]\n[block stone]\n"
    "[band swords]\ntitle = The swords\nmembers = sword\nfewest = 2\nmany = 2\nmost = 0\nnearest = 10\nfurthest = 14\nhits = 5\nhits every = 0.5\nsays = Good day\nhire title = Hire them for 20 coins\nhire needs = coins >= 20\nhire pays = add -20 coins\nhire lasts = 60\n"
    "[band hunters]\nmembers = sword\nfewest = 1\nmany = 1\nmost = 0\nnearest = 10\nfurthest = 14\nhits = 5\nhits every = 0.5\nhunts = bear\nsays hunting = We are after the {band target}\nwhen done = add 1 rewards\n"
    "[band rogues]\nmembers = rogue\nfewest = 1\nmany = 1\nmost = 0\nnearest = 8\nfurthest = 10\ndemand says = Your coins\ndemand title = Give them 30 coins\ndemand needs = coins >= 30\ndemand pays = add -30 coins\n";
const std::string npc = "model = hero\ncontrols = npc\nstarts = no\nspeed = 5\njump = 9\nvalues = 20 life\n";

struct Game {
    explicit Game(const std::string& more = "", const std::string& objects = "") {
        files.write("game.txt", rules + more)
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 20\n[object hero]\ncontrols = player\nmodel = hero\nposition = 0, 1, 0\n[object sword]\n" + npc + "friendly = yes\nwhen used = talk to band\n[object rogue]\n" + npc +
                                       "chases = 20\nchases when = band hostile = yes\nattack = if band hostile = yes: add -1 health\nwhen used = talk to band\n[object bear]\ntitle = Brown bear\n" + npc + "[object wolf]\n" + npc + "chases = 12\n" + objects)
            .write("models/hero.txt", "[part head]\nposition = 0, 0.9, 0\nsize = 0.5, 1.8, 0.5\n");
        game = std::make_unique<Playing>(files.folder);
        game->run(0.3);
    }
    Playing* operator->() { return game.get(); }
    const std::vector<Band>& bands() { return game->kernel.get<Bands>().all(); }
    Interface& screen() { return game->kernel.get<Interface>(); }
    int count(const std::string& name) {
        int many = 0;
        for (const auto& one : game->project().objects()) many += one.data->name == name && game->scene().has(one.id) ? 1 : 0;
        return many;
    }
    double toPlayer(const std::string& name) {
        const Vec3 a = game->at(name), b = game->at("hero");
        return std::hypot(a.x - b.x, a.z - b.z);
    }
    void talk(const std::string& name) { CHECK(game->kernel.get<Commands>().run("talk to band", {"a", game->project().player(), game->project().find(name)->id})); }
    void choose(const std::string& text) {
        const MenuData* menu = screen().menu();
        CHECK(menu);
        if (!menu) return;
        for (const auto& one : menu->choices) {
            if (one.text != text) continue;
            CHECK(!one.dim);
            const auto chosen = one.chosen;
            screen().close();
            return chosen();
        }
        CHECK(false);
    }
    TestFolder files;
    std::unique_ptr<Playing> game;
};

} // namespace

int main() {
    test("a band roams together, and can be hired to come along and fight", [] {
        Game game;
        game->say("band swords");
        CHECK(game.bands().size() == 1 && game.count("sword") == 2);
        const Vec3 before = game->at("sword");
        game->run(4);
        const Vec3 now = game->at("sword"), other = game->at("sword 2");
        CHECK(std::hypot(now.x - before.x, now.z - before.z) > 3 && std::hypot(now.x - other.x, now.z - other.z) < 8);
        game.talk("sword");
        CHECK(game.screen().menu() && game.screen().menu()->text == "Good day");
        game.choose("Hire them for 20 coins");
        CHECK(game->value("coins") == "30" && game.bands()[0].is == Band::Is::hired);
        game->run(8);
        CHECK(game.toPlayer("sword") < 7 && game.toPlayer("sword 2") < 8);
        const Vec3 near_{6, 1, 0};
        (void)game->project().make("wolf", &near_);
        game->run(6);
        CHECK(game.count("wolf") == 0 && game->value("beaten") == "1"); // it counts as the player's
        game.talk("sword");
        game.choose("You can go now");
        CHECK(game.bands()[0].is == Band::Is::roaming && game->failed.empty());
    });
    test("they go after a creature that somebody pays for, and whoever is there gets a part", [] {
        Game game;
        game->say("band hunters");
        CHECK(game.count("bear") == 1 && game.bands()[0].is == Band::Is::hunting);
        game.talk("sword");
        CHECK(game.screen().menu()->text == "We are after the Brown bear");
        game.choose("Goodbye");
        for (int i = 0; i < 80 && game.count("bear") > 0; ++i) {
            Placement along = game->scene().placement(game->project().player()); // only those who come along get a part
            along.position = {game->at("sword").x + 3, 1, game->at("sword").z};
            game->scene().place(game->project().player(), along);
            game->run(0.5);
        }
        game->run(0.6);
        CHECK(game.count("bear") == 0 && game->value("beaten") == "0" && game->value("rewards") == "1");
        CHECK(game.bands()[0].is == Band::Is::roaming && game->failed.empty());
    });
    test("rogues want coins, and fight for them", [] {
        const auto meet = [](Game& game) {
            game->say("band rogues");
            for (int i = 0; i < 40 && !game.screen().menu(); ++i) game->run(0.25);
            CHECK(game.screen().menu() && game.screen().menu()->text == "Your coins" && game.toPlayer("rogue") < 6);
        };
        Game pays;
        meet(pays);
        pays.choose("Give them 30 coins");
        pays->run(3);
        CHECK(pays->value("coins") == "20" && pays->value("health") == "100" && pays.bands()[0].is == Band::Is::leaving);
        Game fights;
        meet(fights);
        fights.choose("Fight them");
        fights->run(4);
        CHECK(fights->value("coins") == "50" && std::stod(fights->value("health")) < 100 && fights.bands()[0].is == Band::Is::hostile);
        const SaveData saved = fights->project().save();
        fights->project().restore(saved);
        fights->run(1);
        CHECK(fights.bands().size() == 1 && fights.bands()[0].is == Band::Is::hostile && fights.bands()[0].members.size() == 1);
        Game angry;
        angry->say("band swords");
        CHECK(angry->kernel.get<Commands>().run("anger band", {"a", angry->project().player(), angry->project().find("sword")->id}));
        CHECK(angry.bands()[0].is == Band::Is::hostile);
        Game waits;
        meet(waits);
        waits.screen().closeAll();
        waits->run(27);
        CHECK(waits.bands()[0].is == Band::Is::hostile && waits->failed.empty());
    });
    test("they come by themselves, and go when nobody is near", [] {
        Game game("[band visitors]\nmembers = sword\nfewest = 1\nmany = 1\nmost = 1\nevery = 1\nnearest = 8\nfurthest = 10\nleaves = 20\nwhen = coins > 0\n");
        game->run(3);
        CHECK(game.bands().size() == 1);
        game->say("set coins to 0");
        Placement far = game->scene().placement(game->project().player());
        far.position.x += 60;
        game->scene().place(game->project().player(), far);
        game->run(1.5);
        CHECK(game.bands().empty() && game.count("sword") == 0);
    });
    test("a guest can hire them", [] {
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
        host->say("band swords");
        run(2);
        CHECK(guest.bands().size() == 1);
        if (guest.bands().empty()) return;
        const std::string name = guest.bands()[0].members.front();
        Placement near_ = guest->scene().placement(guest->project().player());
        near_.position.x = guest->at(name).x + 2;
        near_.position.z = guest->at(name).z;
        guest->scene().place(guest->project().player(), near_);
        run(0.5);
        guest.talk(name);
        guest.choose("Hire them for 20 coins");
        run(2);
        CHECK(host.bands()[0].is == Band::Is::hired && host.bands()[0].whom == "Ann" && guest.bands()[0].is == Band::Is::hired);
        CHECK(guest->value("coins") == "30" && host->value("coins") == "50" && guest->value("band followers") == "2" && host->value("band followers") == "0");
    });
    test("mistakes about bands say where they are", [] {
        const auto fails = [](const std::string& more, const std::string& problem) {
            try {
                Game game(more);
            } catch (const std::exception& error) {
                CHECK(std::string(error.what()).find(problem) != std::string::npos);
                return;
            }
            CHECK(false);
        };
        fails("[band empty]\n", "Say who is in it");
        fails("[band elves]\nmembers = elf\n", "There is no [object elf]");
        fails("[band swords]\nmembers = sword\n", "two of these");
        fails("[band x]\nmembers = sword\nfewest = 5\nmany = 2\n", "out of range");
        fails("[band x]\nmembers = sword\nhire pays = dance\n", "dance");
    });
    return failures == 0 ? 0 : 1;
}
