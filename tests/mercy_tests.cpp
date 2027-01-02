// Made by AI
// Whom players do not hurt: friendly fire, and who is spared from weapons, spells and helpers.

#include <cmath>

#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/mercy/mercy.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value life]\nleast = 0\nwhen least = disappear\n[value health]\nstart = 100\n[value crimes]\n[value tame]\n[block stone]\n"
    "[magic]\n[school plain]\ntitle = Plain\n"
    "[spell boom]\ntitle = Boom\nschool = plain\nshape = burst\nradius = 8\ndamage = 5\nknown = yes\n"
    "[spell helper]\ntitle = Helper\nschool = plain\nshape = self\nsummons = wisp\nstays = 60\nknown = yes\n"
    "[mercy]\n"
    "[friends yours]\ntitle = Your own\nwhen = tame of this = 1\nalways = yes\nspared from = weapons, spells, helpers\n"
    "[friends people]\ntitle = People\ncreatures = villagers\nspared from = weapons, spells, helpers\nwhen spell = add 1 crimes\n"
    "[friends animals]\ntitle = Animals\npeaceful = yes\nspared from = helpers\n";
const std::string npc = "model = hero\ncontrols = npc\nstarts = no\nvalues = 20 life\nwhen hit = add -4 life to this\n";

struct Game {
    Game() {
        files.write("game.txt", rules)
            .write("scenes/a.txt", "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 20\n[object hero]\ncontrols = player\nmodel = hero\nposition = 0, 1, 0\n"
                                   "[object wolf]\n" + npc + "chases = 1\nattack = add -1 health\n[object deer]\n" + npc + "[object villager]\n" + npc + "friendly = yes\ngroup = villagers\nchases = 1\nchases when = crimes >= 5\n"
                                   "[object child]\nmodel = hero\ncontrols = npc\nstarts = no\nvalues = 20 life\nfriendly = yes\n"
                                   "[object wisp]\nmodel = hero\nstarts = no\nbody = none\nfriendly = yes\nhelps = add -3 life to this\nhelper every = 0.5\n")
            .write("models/hero.txt", "[part head]\nposition = 0, 0.9, 0\nsize = 0.5, 1.8, 0.5\n");
        game = std::make_unique<Playing>(files.folder);
        game->run(0.3);
    }
    Playing* operator->() { return game.get(); }
    Mercies& mercy() { return game->kernel.get<Mercies>(); }
    double life(const std::string& name) { return game->kernel.get<Gameplay>().value("life", name); }
    std::string make(const std::string& name, double x, double z) {
        const Vec3 at{x, game->at("hero").y + 0.05, z};
        const ObjectId made = game->project().make(name, &at);
        game->run(0.05);
        for (const auto& one : game->project().objects()) {
            if (one.id == made) return one.name;
        }
        return "";
    }
    ObjectId id(const std::string& name) { return game->project().find(name)->id; }
    bool canStrike(const std::string& name) { return game->project().canStrike(id(name)); }
    void wait() { game->run(0.4); } // until answers are new
    TestFolder files;
    std::unique_ptr<Playing> game;
};

} // namespace

int main() {
    test("weapons go past friends, until friendly fire is on", [] {
        Game game;
        const std::string wolf = game.make("wolf", 3, 0), deer = game.make("deer", -3, 0), villager = game.make("villager", 0, 3);
        CHECK(game->value("friendly fire") == "no");
        CHECK(game.canStrike(wolf) && game.canStrike(deer) && !game.canStrike(villager));
        CHECK(!game->project().strike(game.id(villager), {0, 0, 1}) && game.life(villager) == 20);
        CHECK(game->project().strike(game.id(deer), {0, 0, 1}) && game.life(deer) == 16);
        game->say("friendly fire");
        CHECK(game->value("friendly fire") == "yes" && game.canStrike(villager));
        game->say("friendly fire");
        CHECK(!game.canStrike(villager));
        // One that comes after the player is no friend.
        game->say("add 5 crimes");
        game.wait();
        CHECK(game.canStrike(villager));
    });
    test("own creatures are always safe, also from spells", [] {
        Game game;
        const std::string wolf = game.make("wolf", 3, 0), other = game.make("wolf", -3, 0);
        game->kernel.get<Gameplay>().setValue("tame", 1, wolf);
        game.wait();
        CHECK(!game.canStrike(wolf) && game.canStrike(other));
        game->say("cast boom");
        CHECK(game.life(wolf) == 20 && game.life(other) == 15);
    });
    test("spells pass friends, and hurting them is a crime", [] {
        Game game;
        const std::string villager = game.make("villager", 3, 0), child = game.make("child", -3, 0), deer = game.make("deer", 0, 3);
        game->say("cast boom");
        CHECK(game.life(villager) == 20 && game.life(deer) == 15 && game->value("crimes") == "0");
        game.mercy().setSpares("people", Harm::spell, false);
        game->say("cast boom");
        CHECK(game.life(villager) == 15 && game->value("crimes") == "1");
        // Nobody can choose to hurt one without 'when hit'.
        game.mercy().setFriendlyFire(true);
        game->say("cast boom");
        CHECK(game.life(child) == 20 && game.life(villager) == 10);
    });
    test("helpers leave peaceful animals alone, and attack the others", [] {
        Game game;
        const std::string deer = game.make("deer", 2, 0);
        game->say("cast helper");
        game->run(3);
        CHECK(game.life(deer) == 20);
        game.mercy().setFriendlyFire(true);
        game->run(2);
        CHECK(game.life(deer) == 20);
        const std::string wolf = game.make("wolf", -4, 0);
        game->run(3);
        CHECK((!game->project().find(wolf) || !game->scene().has(game.id(wolf)) || game.life(wolf) < 20) && game.life(deer) == 20);
        game.mercy().setSpares("animals", Harm::helper, false);
        game->run(3);
        CHECK(!game->project().find(deer) || !game->scene().has(game.id(deer)) || game.life(deer) < 20);
    });
    test("one kind counts more than its group, and choices are saved", [] {
        Game game;
        const std::string deer = game.make("deer", 2, 0), wolf = game.make("wolf", -3, 0);
        game.mercy().setSparesKind("deer", Harm::weapon, true);
        game.mercy().setSparesKind("wolf", Harm::weapon, true);
        game.mercy().setSpares("people", Harm::helper, false);
        CHECK(!game.canStrike(deer) && !game.canStrike(wolf));
        const SaveData saved = game->project().save();
        game.mercy().setSparesKind("deer", Harm::weapon, std::nullopt);
        game.mercy().setSpares("people", Harm::helper, true);
        CHECK(game.canStrike(deer));
        game->project().restore(saved);
        game->run(0.5);
        CHECK(!game.canStrike(deer) && !game.mercy().spares("people", Harm::helper) && game.mercy().spares("people", Harm::weapon));
    });
    test("the screen changes them", [] {
        Game game;
        auto& face = game->kernel.get<Interface>();
        game->say("choose friends");
        CHECK(face.menu() && face.menu()->choices.size() == 5 && face.menu()->choices[2].text == "People" && face.menu()->choices[2].value() == "Safe");
        face.menu()->choices[2].chosen();
        CHECK(face.menu()->title == "People" && face.menu()->choices[1].value() == "Spare them");
        face.menu()->choices[1].chosen();
        CHECK(!game.mercy().spares("people", Harm::spell) && face.menu()->choices[1].value() == "Hurt them");
        face.close();
        CHECK(face.menu()->choices[2].value() == "Safe from weapons, helpers");
        face.menu()->choices[4].chosen();
        CHECK(face.menu()->choices.size() == 3); // not the child, which nobody can hurt
        face.menu()->choices[0].chosen();
        face.menu()->choices[0].chosen();
        CHECK(face.menu()->choices[0].value() == "Spare them");
    });
    test("mistakes in the files are told", [] {
        for (const std::string wrong : {"[friends x]\ncreatures = nobody\n", "[friends x]\nspared from = rain\n", "[friends x]\nwhen = what what\n"}) {
            TestFolder files;
            files.write("game.txt", "start = a\n[mercy]\n" + wrong).write("scenes/a.txt", flatScene);
            bool told = false;
            try {
                Playing game(files.folder);
                game.run(0.1);
                told = !game.project().problem().empty();
            } catch (const std::exception&) {
                told = true;
            }
            CHECK(told);
        }
    });
    return failures == 0 ? 0 : 1;
}
