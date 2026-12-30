// Made by AI
// What players and NPCs have in their hands: blocks, gear, tools, spells and a book, and how it follows them.

#include "accursed/holding/holding.hpp"
#include "accursed/magic/magic.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rigging/rigging.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "title = Hands\nstart = a\n[value mana]\nstart = 50\n[value room]\n[item sword]\n[item book]\n[item storm scroll]\n"
    "[slot right]\nattack = left\n[slot left]\nattack = right\n[gear sword]\nslot = right\n[gear book]\nslot = left\ngives = 2 room\n"
    "[magic]\npages = room\n[school fire]\ncolor = #FF8040\n[school storm]\ncolor = #80C0FF\n"
    "[spell spark]\nschool = storm\nshape = beam\nknown = yes\n[spell ember]\nschool = fire\nshape = beam\nknown = yes\n[spell storm]\nschool = storm\nshape = beam\nby = book\nscroll = storm scroll\n"
    "[holding]\nmain hand = right arm\noff hand = left arm\nchest = body\nplace in hand = 0, -0.5, 0\n"
    "[held blade]\nmodel = blade\nitems = sword\nreplaces = #FFFFFF\ncolor = #FF0000\n[held tome]\nmodel = blade\nitems = book\nfloats = yes\n[held flame]\nmodel = blade\nschools = fire\ntakes color = yes\nspins = 90\nlight = 4\n";
const std::string body =
    "[part body]\nposition = 0, 1, 0\nsize = 0.5, 1, 0.3\n[part right arm]\nposition = 0.4, 1, 0\nsize = 0.2, 0.8, 0.2\n[part left arm]\nposition = -0.4, 1, 0\nsize = 0.2, 0.8, 0.2\n";
const std::string scene =
    "environment = 3D\n[object hero]\nmodel = body\nposition = 0, 1, 0\nbody = moving\ncontrols = player\n[object floor]\nposition = 0, -1, 0\nsize = 40, 1, 40\nbody = still\n"
    "[object wizard]\nmodel = body\nposition = 5, 1, 0\nbody = moving\ncontrols = npc\nholds book = tome\nholds page = flame\n";

struct Game {
    explicit Game(const std::string& more = "", const std::string& others = "") {
        files.write("game.txt", rules + more).write("scenes/a.txt", scene + others).write("models/body.txt", body).write("models/blade.txt", "[part blade]\nsize = 0.1, 0.6, 0.1\ncolor = #FFFFFF\n");
        game = std::make_unique<Playing>(files.folder);
        game->run(0.2);
    }
    TestFolder files;
    std::unique_ptr<Playing> game;
    Playing* operator->() { return game.get(); }
    Holding& holding() { return game->kernel.get<Holding>(); }
    bool holds(const std::string& what) { return (";" + holding().held() + ";").find(";" + what + ";") != std::string::npos; }
};

} // namespace

int main() {
    test("gear goes into the hands and a book floats, each spell on its own hand", [] {
        Game game;
        game->say("give 1 sword; give 1 book; equip sword; equip book; ready spark; ready off hand ember");
        game->run(0.1);
        CHECK(game.holds("main hand=blade") && game.holds("book=tome"));
        CHECK(game.holds("main spell=/spell,#80C0FF") && game.holds("off spell=flame,#FF8040"));
        // Those four, and the two of the wizard.
        CHECK(game.holding().shown() == 6);
        game->say("give 1 storm scroll; read scroll storm");
        game->run(0.1);
        game->press("enter");
        game->run(0.2);
        CHECK(game.holds("page=/spell,#80C0FF") && game.holding().shown() == 7);
        game->say("take off left; ready off hand");
        game->run(0.1);
        CHECK(!game.holds("book=tome") && game.holding().held().find("page") == std::string::npos && game.holding().shown() == 4);
    });
    test("a line of somebody else is shown, and what is unknown is left out", [] {
        Game game;
        const int before = game.holding().shown();
        const ObjectId wizard = game->project().find("wizard")->id;
        game.holding().show(wizard, "main hand=blade;off hand=nothing;main spell=/spell,#00FF00;feet=blade;=;page");
        CHECK(game.holding().shown() == before);
        game.holding().show(wizard, "");
        CHECK(game.holding().shown() == before - 2);
        game.holding().show(wizard, std::string(5000, 'x'));
        CHECK(game.holding().shown() == before - 2);
    });
    test("joints say where a hand is", [] {
        Game game;
        const auto& rigging = game->kernel.get<Rigging>();
        const ObjectId hero = game->project().player();
        const auto arm = rigging.jointPlace("a", hero, "right arm");
        CHECK(arm.has_value() && !rigging.jointPlace("a", hero, "tail"));
        CHECK(!rigging.jointPlace("a", 999999, "right arm"));
    });
    test("mistakes about what is held say where they are", [] {
        for (const auto& [more, others, problem] : std::vector<std::array<std::string, 3>>{
                 {"[held a]\nitems = sword\n", "", "needs a 'model'"},
                 {"[held a]\nmodel = blade\nitems = spoon\n", "", "no [item spoon]"},
                 {"[held a/b]\nmodel = blade\n", "", "needs a name"},
                 {"[holding]\n", "", "only be one [holding]"},
                 {"", "[object other]\nholds main hand = spoon\n", "no [held spoon]"}}) {
            TestFolder files;
            files.write("game.txt", rules + more).write("scenes/a.txt", scene + others).write("models/body.txt", body).write("models/blade.txt", "[part blade]\nsize = 0.1, 0.6, 0.1\n");
            CHECK_FAILS(checkGame(files.folder), problem);
        }
    });
    return failures == 0 ? 0 : 1;
}
