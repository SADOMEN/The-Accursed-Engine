// Made by AI
// Rites that need blocks around them, and creatures with moves in a shuffled order.

#include <cmath>

#include "accursed/blocks/blocks.hpp"
#include "accursed/bosses/bosses.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value life]\nstart = 10\n[value ones]\n[value twos]\n[value threes]\n[value rages]\n[value ready]\n[block stone]\n[block altar]\nwhen used = rite wake\n[block pillar]\n[item pillar]\ntitle = Pillar\n";
const std::string more =
    "[boss lord]\nobject = lord\ntitle = Dark lord\nmoves = add 1 ones | add 1 twos | add 1 threes\nevery = 1\nrages below = 0.5\nrage moves = add 1 rages\nrage every = 0.5\nwhen raging = add 100 rages\n"
    "[rite wake]\nneeds = 3 pillar\nreach = 3\nwhen = ready = 1\nwhen not = Not yet\ndoes = make lord here\n";
const std::string scene =
    "environment = 3D\n[landscape]\nsurface = stone\nhills = 0\ncaves = no\ndepth = 40\n[object hero]\ncontrols = player\nposition = 0, 0, 0\nsize = 0.6, 1.8, 0.6\n[object lord]\ncontrols = npc\nstarts = no\nmodel = hero\nvalues = 40 life\n";

const PlacedObject* lord(Playing& game) {
    for (const auto& one : game.project().objects()) {
        if (one.data->name == "lord") return &one;
    }
    return nullptr;
}

} // namespace

int main() {
    test("a rite says what it needs, and then happens once", [] {
        TestFolder files;
        files.write("game.txt", rules + more).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n");
        Playing game(files.folder);
        game.run(1);
        auto& blocks = game.kernel.get<Blocks>();
        const BlockGrid& grid = *blocks.find("a");
        const int ground = grid.landscape().surface(3, 0);
        const auto put = [&](const std::string& block, int x, int y, int z) { blocks.setBlock("a", {x, ground + y, z}, *grid.kinds().find(block)); };
        const Vec3 at{3, ground + 0.5, 0};
        const auto use = [&] { (void)game.kernel.get<Commands>().run("rite wake", {"a", game.project().player(), 0, at}); };
        put("altar", 3, 0, 0);
        put("pillar", 5, 0, 0);
        use();
        CHECK(game.kernel.get<Interface>().said().find("2 Pillar") != std::string::npos && !lord(game));
        game.run(8); // until that message is over
        put("pillar", 5, 1, 0);
        put("pillar", 3, 0, 2);
        use();
        CHECK(game.kernel.get<Interface>().said() == "Not yet" && !lord(game));
        game.say("set ready to 1");
        use();
        game.run(0.1);
        CHECK(lord(game) && grid.at({3, ground, 0}) == air && game.value("boss") == "Dark lord" && game.value("boss life") == "100");
    });

    test("its moves come in a shuffled order without leaving one out, and it can rage", [] {
        TestFolder files;
        files.write("game.txt", rules + more).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n");
        Playing game(files.folder);
        game.run(1);
        CHECK(game.value("boss") == "none");
        game.say("make lord here");
        game.run(7.5); // the first after 2 seconds, so 6 moves
        CHECK(game.value("ones") == "2" && game.value("twos") == "2" && game.value("threes") == "2" && game.value("rages") == "0");
        game.kernel.get<Gameplay>().setValue("life", 10, lord(game)->name);
        CHECK(game.value("boss life") == "25");
        game.run(0.2);
        CHECK(game.value("rages") == "100");
        game.run(3);
        CHECK(game.value("rages") != "100");
        const Vec3 before = game.scene().placement(lord(game)->id).position, hero = game.scene().placement(game.project().player()).position;
        (void)game.kernel.get<Commands>().run("blink", {"a", game.project().player(), lord(game)->id});
        const Vec3 after = game.scene().placement(lord(game)->id).position;
        const double far = std::hypot(after.x - hero.x, after.z - hero.z);
        CHECK((before.x != after.x || before.z != after.z) && far > 2 && far < 9);
    });

    test("one that sleeps shows nothing yet", [] {
        TestFolder files;
        std::string sleeping = more;
        sleeping.replace(sleeping.find("[boss lord]\n"), 12, "[value roused]\n[boss lord]\nshown when = roused > 0\n");
        files.write("game.txt", rules + sleeping).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n");
        Playing game(files.folder);
        game.run(1);
        game.say("make lord here");
        game.run(1);
        CHECK(game.value("boss") == "none");
        game.say("add 1 roused");
        game.run(0.2);
        CHECK(game.value("boss") != "none");
    });
    test("mistakes in the files are named", [] {
        const auto refused = [](const std::string& extra, const std::string& says) {
            TestFolder files;
            files.write("game.txt", rules + extra).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n");
            std::string problem;
            try {
                Playing game(files.folder);
                game.run(0.1);
            } catch (const std::exception& wrong) {
                problem = wrong.what();
            }
            if (problem.find(says) == std::string::npos) std::printf("  '%s'\n", problem.c_str());
            CHECK(problem.find(says) != std::string::npos);
        };
        const std::string wake = "[rite wake]\ndoes = say hi\n";
        refused(wake + "[boss king]\nmoves = blink\n", "There is no [object king]");
        refused(wake + "[boss lord]\n", "Say what it does");
        refused(wake + "[boss lord]\nmoves = fly away\n", "fly away");
        refused(wake + "[rite two]\ndoes = say hi\nneeds = pillar\n", "'needs' has numbers and blocks");
    });
    return failures == 0 ? 0 : 1;
}
