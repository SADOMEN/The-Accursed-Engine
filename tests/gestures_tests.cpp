// Made by AI
// How players and creatures move when they attack or cast a spell.

#include <algorithm>
#include <cmath>

#include "accursed/animation/animation.hpp"
#include "accursed/equipment/equipment.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rigging/rigging.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "title = Blows\nstart = a\n[value damage]\nstart = 5\n[value room]\n[value health]\nstart = 100\n[value double]\nstart = 50\n[item sword]\n[item book]\n[item storm scroll]\n"
    "[slot right]\nattack = left\n[slot left]\nattack = right\n[gear sword]\nslot = right, left\nhits for = 9\n[gear book]\nslot = left\ngives = 2 room\nanimation = none\n"
    "[fighting]\ndamage = damage\nwait = 0.05\n[magic]\npages = room\ndual power = double\n"
    "[spell spark]\nshape = beam\nknown = yes\n[spell shock]\nshape = touch\nknown = yes\n[spell storm]\nshape = beam\nby = book\nscroll = storm scroll\n";
const std::string arms =
    "[part body]\nposition = 0, 1, 0\nsize = 0.5, 1, 0.3\n[part head]\nposition = 0, 1.7, 0\nsize = 0.4, 0.4, 0.4\n[part right arm]\nposition = 0.4, 1, 0\nsize = 0.2, 0.8, 0.2\n[part left arm]\nposition = -0.4, 1, 0\nsize = 0.2, 0.8, 0.2\n";
const std::string noArms = "[part body]\nposition = 0, 0.5, 0\nsize = 0.5, 0.5, 1\n[part head]\nposition = 0, 0.7, -0.6\nsize = 0.4, 0.4, 0.4\n";
const std::string scene = "environment = 3D\n[object hero]\nmodel = arms\nposition = 0, 1, 0\nbody = moving\ncontrols = player\n[object floor]\nposition = 0, -1, 0\nsize = 40, 1, 40\nbody = still\n";
std::string creature(const std::string& name, const std::string& model, const std::string& more = "") {
    return "[object " + name + "]\nmodel = " + model + "\nposition = 2, 1, 0\nbody = moving\ncontrols = npc\nattack = add -1 health\nattack reach = 3\nattack every = 1\n" + more;
}

struct Game {
    explicit Game(const std::string& others = "", const std::string& more = "") {
        files.write("game.txt", rules + more).write("scenes/a.txt", scene + others).write("models/arms.txt", arms).write("models/none.txt", noArms)
            .write("animations/slam.txt", "length = 0.5\nrepeat = no\n[joint head]\n0 = 0, 0, 0\n0.5 = 40, 0, 0\n");
        game = std::make_unique<Playing>(files.folder);
        game->run(0.05);
    }
    TestFolder files;
    std::unique_ptr<Playing> game;
    Playing* operator->() { return game.get(); }
    // Such as "swing" or "swing mirrored", or empty.
    std::string now(const std::string& object = "hero") {
        const Act* act = game->kernel.get<Animation>().acting("a", game->project().find(object)->id);
        return act ? act->clip + (act->mirrored ? " mirrored" : "") : "";
    }
    // After a click or a command, and then until that movement is over.
    std::string after(const std::function<void()>& does) {
        does();
        const std::string seen = now();
        game->run(1);
        CHECK(now().empty());
        return seen;
    }
    std::string click(const std::string& button) {
        return after([&] { game->press(button); });
    }
    std::string say(const std::string& line) {
        return after([&] { CHECK(game->say(line)); });
    }
};

} // namespace

int main() {
    test("weapons swing, empty hands punch, and each hand moves its own arm", [] {
        Game game;
        auto& equipment = game->kernel.get<Equipment>();
        equipment.fight(true);
        const auto attack = [&](bool left) {
            return game.after([&] {
                game->kernel.get<Input>().setPointer({5, 5});
                game->press(left ? "mouse left" : "mouse right");
            });
        };
        CHECK(attack(true) == "punch" && attack(false) == "punch mirrored");
        game->say("give 2 sword; equip sword");
        CHECK(attack(true) == "swing" && attack(false) == "punch mirrored");
        game->say("give 1 book; equip book");
        CHECK(attack(false).empty()); // it says so itself
    });
    test("a movement goes on top of what plays, comes and goes, and is mirrored", [] {
        Game game;
        auto& animation = game->kernel.get<Animation>();
        auto& rigging = game->kernel.get<Rigging>();
        const ObjectId hero = game->project().player();
        const auto hand = [&](const std::string& arm) { // how far in front of the body the end of an arm is
            const Rig& rig = *rigging.rig("a", hero);
            return -rigging.jointPlace("a", hero, arm)->of(geometry::plus(rig.joints[*rig.find(arm)].place, {0, -0.7, 0})).z;
        };
        const double before = hand("left arm");
        animation.act("a", hero, "punch");
        game->run(0.2);
        CHECK(hand("left arm") > before + 0.4 && hand("right arm") < before + 0.2);
        game->run(0.5);
        CHECK(std::abs(hand("left arm") - before) < 0.1 && !animation.acting("a", hero));
        animation.act("a", hero, "punch", true);
        game->run(0.2);
        CHECK(hand("right arm") > before + 0.4 && hand("left arm") < before + 0.2);
        CHECK(animation.playing("a", hero) == "stand");
    });
    test("spells of a hand swipe or touch, both hands clap, and a grimoire leaves them still", [] {
        Game game;
        game->say("ready spark; ready off hand shock");
        CHECK(game.say("cast") == "swipe");
        CHECK(game.say("cast off hand") == "punch mirrored");
        game->say("ready off hand spark");
        CHECK(game.say("cast both") == "clap");
        game->say("give 1 book; equip book; give 1 storm scroll; read scroll storm");
        game->run(0.1);
        game->press("enter");
        game->run(0.1);
        CHECK(game.say("cast page").empty());
    });
    test("creatures punch or bite, or move the way their object says", [] {
        const auto seen = [](const std::string& model, const std::string& more, const std::string& rule = "") {
            Game game(creature("foe", model, more), rule);
            game->run(0.1);
            const std::string clip = game.now("foe");
            CHECK(game->failed.empty());
            return clip;
        };
        CHECK(seen("arms", "").starts_with("punch"));
        CHECK(seen("none", "") == "bite");
        CHECK(seen("none", "attack animation = slam\n") == "slam");
        CHECK(seen("none", "attack animation = none\n").empty());
        CHECK(seen("none", "", "[gestures]\nno arms = slam\n") == "slam");
        // All of it jumps, and comes back.
        Game game(creature("foe", "none", "attack every = 30\n").replace(creature("foe", "none").find("attack every = 1\n"), 17, ""));
        const ObjectId foe = game->project().find("foe")->id;
        auto& rigging = game->kernel.get<Rigging>();
        const auto front = [&] { const Vec3 at = rigging.jointPlace("a", foe, "body")->move; return std::hypot(at.x, at.z); };
        double furthest = 0;
        for (int i = 0; i < 25; ++i) {
            game->run(1.0 / 60);
            furthest = std::max(furthest, front());
        }
        CHECK(furthest > 0.2);
        game->run(1);
        CHECK(std::abs(front()) < 0.05);
    });
    test("mistakes about movements say where they are", [] {
        const auto fails = [](const std::string& more, const std::string& object, const std::string& problem) {
            TestFolder files;
            files.write("game.txt", rules + more).write("scenes/a.txt", scene + object).write("models/arms.txt", arms);
            try {
                Playing game(files.folder);
            } catch (const std::exception& error) {
                CHECK(std::string(error.what()).find(problem) != std::string::npos);
                return;
            }
            CHECK(false);
        };
        fails("[gestures]\nweapon = twirl\n", "", "There is no animation named 'twirl'");
        fails("[gestures]\nwepon = swing\n", "", "wepon");
        fails("[gestures]\n[gestures]\n", "", "only be one");
        fails("", creature("foe", "arms", "attack animation = twirl\n"), "twirl");
        fails("[item axe]\n[gear axe]\nslot = right\nanimation = twirl\n", "", "twirl");
    });
    return failures == 0 ? 0 : 1;
}
