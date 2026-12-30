// Made by AI
// People of villages who do their jobs: crops, animals, fish, goods that are made, meals and trade.

#include <chrono>
#include <cmath>
#include <set>
#include <thread>

#include "accursed/blocks/blocks.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/labor/labor.hpp"
#include "accursed/network/network.hpp"
#include "accursed/people/people.hpp"
#include "accursed/project/project.hpp"
#include "accursed/towns/towns.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string blocks =
    "[block grass]\n[block wall]\n[block planks]\n[block step]\n[block tilt]\n[block door]\n[block bed]\n[block oven]\n[block gravel]\n[block tree]\n[block seedling]\nsolid = no\n[block ripe]\nsolid = no\n[growing seedling]\nbecomes = ripe\nseconds = 6\non = grass\n"
    "[fluid water]\n[fishing]\nreach = 12\n[catch carp]\n[catch shark]\nrod level = 3\n";
const std::string village =
    "[room home]\nfurniture = bed, bed, oven\n[building house]\nwalls = wall\nfloor = planks\nstairs = step\nroof stairs = tilt\ndoor = door\nthemes = home\nfloors = 1\n"
    "[village oaks]\nhouses = house\nroad = gravel\nmany = 4\nstreets = 1\ncalled = Oak\nafter = -ford\n";
const std::string rules =
    "[value coins]\nstart = 50\n[item wheat]\ncounts as = grain\n[group grain]\n[group food]\n[item bread]\ncounts as = food\n[item meat]\n[item hide]\n[item log]\n[item carp]\n[item shark]\n[item iron]\n[names]\n[looks]\nstarts open = no\n"
    "[holding]\n[held hoe]\nmodel = hat\n[people]\nobjects = villager\nlive in = oaks\nbeds = bed\nleast = 5\nmost = 5\nwomen = Ada, Mara, Ines\nmen = Tom, Bran, Olaf\nchildren = 0\n[job worker]\n[job idler]\nshare = 0\n"
    "[towns]\ndoors = door\n[labor]\nreach = 40\nrests = 1\nkeeps = 30\n";
const std::string scene =
    "environment = 3D\n[landscape]\nsurface = grass\nhills = 0\ncaves = no\ndepth = 40\n[structures all]\npool = oaks\nevery = 200\nchance = 1\n[object hero]\ncontrols = player\nmodel = hero\nposition = 1, 0, 0\n"
    "[object villager]\ncontrols = npc\nmodel = hero\nstarts = no\nwanders = 6\nspeed = 3\njump = 8\nwhen used = meet\n[object hare]\ncontrols = npc\nmodel = hat\nstarts = no\nwanders = 4\nspeed = 2\njump = 8\n";

TestFolder& write(TestFolder& files, const std::string& more, const std::string& first = "start = a\n") {
    return files.write("game.txt", first + blocks + village + rules + more).write("scenes/a.txt", scene).write("models/hero.txt", "[part head]\nsize = 0.5, 1.8, 0.5\n").write("models/hat.txt", "[part head]\nsize = 0.4, 0.4, 0.4\n");
}
Labor& labor(Playing& game) { return game.kernel.get<Labor>(); }
std::string home(Playing& game) {
    const auto all = game.kernel.get<People>().villages();
    return all.empty() ? "" : all.front();
}
int has(Playing& game, const std::string& item) {
    const auto all = labor(game).store(home(game));
    const auto found = all.find(item);
    return found == all.end() ? 0 : found->second;
}
// Goes on until something is so, or for so many seconds.
template <typename So> bool until(Playing& game, double seconds, const So& so) {
    for (double gone = 0; gone < seconds; gone += 0.5) {
        if (so()) return true;
        game.run(0.5);
    }
    return so();
}
int count(Playing& game, const std::string& block) {
    const BlockGrid& grid = *game.kernel.get<Blocks>().find("a");
    const auto id = grid.kinds().find(block);
    int all = 0;
    for (const auto& [at, change] : grid.changes()) all += id && change.block == *id;
    return all;
}

} // namespace

int main() {
    test("farmers make a field, wait until it is ripe, harvest it and bring it home, also in a saved game", [] {
        TestFolder files;
        write(files, "[task field]\ntitle = Working on a field\nwork = grow\njobs = worker\ncrops = seedling: 3 wheat\nfield = 2\nseconds = 0.3\nholds = hoe\n");
        Playing game(files.folder);
        std::set<std::string> seen;
        CHECK(until(game, 60, [&] {
            for (const auto& [object, person] : game.kernel.get<People>().here()) seen.insert(labor(game).doing(person.id));
            return count(game, "seedling") + count(game, "ripe") >= 4;
        }));
        CHECK(seen.contains("Working on a field"));
        CHECK(until(game, 90, [&] { return has(game, "wheat") >= 6; }) && has(game, "wheat") % 3 == 0);
        // Only on the ground of the world, and never on the road or inside.
        const BlockGrid& grid = *game.kernel.get<Blocks>().find("a");
        for (const auto& [at, change] : grid.changes()) {
            if (change.block != air) CHECK(grid.kinds().kind(grid.at({at.x, at.y - 1, at.z})).name == "grass");
        }
        const SaveData saved = game.project().save();
        CHECK(saved.contains("village fields") && saved.at("village store").at(home(game) + "/wheat") != "0");
        const int before = has(game, "wheat");
        game.project().restore(saved);
        game.run(3);
        CHECK(has(game, "wheat") >= before && game.failed.empty());
    });

    test("farmers till the ground before they plant", [] {
        TestFolder files;
        write(files, "[task field]\nwork = grow\njobs = worker\ncrops = seedling: 3 wheat\nfield = 2\nseconds = 0.3\n[block farmland]\n[soil grass]\ntilled = farmland\n");
        std::string all;
        {
            std::ifstream in(files.folder / "game.txt");
            all.assign(std::istreambuf_iterator<char>(in), {});
        }
        const auto on = all.find("on = grass");
        CHECK(on != std::string::npos);
        files.write("game.txt", all.replace(on, 10, "on = farmland"));
        Playing game(files.folder);
        CHECK(until(game, 90, [&] { return has(game, "wheat") >= 3; }));
        const BlockGrid& grid = *game.kernel.get<Blocks>().find("a");
        for (const auto& [at, change] : grid.changes()) {
            if (change.block == air || grid.kinds().kind(change.block).name == "farmland") continue;
            CHECK(grid.kinds().kind(grid.at({at.x, at.y - 1, at.z})).name == "farmland");
        }
        CHECK(count(game, "farmland") >= 4 && game.failed.empty());
    });

    test("hunters go after animals, and only after those that they hunt", [] {
        TestFolder files;
        write(files, "[value hits]\n[task hunt]\nwork = hunt\njobs = worker\nhunts = hare: 2 meat & 1 hide\nseconds = 2\nhits = 2\nsees = 40\nwhen works = add 1 hits\n");
        Playing game(files.folder);
        game.run(2);
        CHECK(has(game, "meat") == 0);
        const Vec3 at = game.at("hero");
        for (int i = 0; i < 2; ++i) {
            const Vec3 place{at.x + 6 + i, at.y + 1, at.z + 5};
            game.project().make("hare", &place);
        }
        CHECK(until(game, 90, [&] { return has(game, "meat") >= 4; }) && has(game, "meat") == 4 && has(game, "hide") == 2);
        CHECK(game.value("left hare") == "0" && game.value("hits") == "4" && game.failed.empty());
    });

    test("fishers stand at the water and catch what their rod can", [] {
        TestFolder files;
        write(files, "[task fish]\nwork = fish\njobs = worker\nseconds = 1\ntimes = 2\n");
        Playing game(files.folder);
        game.run(0.1);
        auto& all = game.kernel.get<Blocks>();
        const BlockGrid& grid = *all.find("a");
        const auto middle = game.kernel.get<People>().village(home(game))->of.middle;
        // A pond wherever there is only grass.
        for (int far = 14; far < 34; ++far) {
            bool open = true;
            for (int x = -4; x <= 4; ++x) {
                for (int z = -4; z <= 4; ++z) open = open && grid.at({middle.x + far + x, middle.y, middle.z + far + z}) == air && grid.kinds().kind(grid.at({middle.x + far + x, middle.y - 1, middle.z + far + z})).name == "grass";
            }
            if (!open) continue;
            for (int x = -2; x <= 2; ++x) {
                for (int z = -2; z <= 2; ++z) all.setBlock("a", {middle.x + far + x, middle.y - 1, middle.z + far + z}, *grid.kinds().find("water 8"));
            }
            break;
        }
        CHECK(count(game, "water 8") == 25);
        CHECK(until(game, 90, [&] { return has(game, "carp") >= 2; }) && has(game, "shark") == 0 && game.failed.empty());
    });

    test("a village without water digs a pond to fish in", [] {
        TestFolder files;
        write(files, "[task fish]\nwork = fish\njobs = worker\nseconds = 1\ntimes = 2\npond = water 8\n");
        Playing game(files.folder);
        CHECK(until(game, 60, [&] { return has(game, "carp") >= 1; }));
        CHECK(count(game, "water 8") == 30 && game.failed.empty());
    });

    test("goods are made out of others, looked for and eaten, and shops sell what is there", [] {
        TestFolder files;
        write(files, "[goods wheat]\nstart = 6\n[goods bread]\nworth = 3\nmost = 9\n[goods iron]\nstart = 2\nworth = 5\n[task bake]\nwork = make\njobs = worker\nat = oven\ntakes = 2 grain\ngives = 1 bread\nseconds = 1\n"
                     "[task wood]\nwork = gather\njobs = worker\nat = tree\ngives = 2 log\nseconds = 1\n[recipe iron]\nmakes = 2 iron\nwhen = coins >= 10 and village store iron >= 2\nwhen made = add -10 coins; village sells 2 iron\n");
        Playing game(files.folder);
        game.run(1);
        CHECK(game.value("village store iron") == "2" && game.kernel.get<Gameplay>().canCraft("iron") == true);
        CHECK(game.say("craft iron") && game.value("iron") == "2" && game.value("village store iron") == "0" && game.value("coins") == "40");
        CHECK(!game.kernel.get<Gameplay>().canCraft("iron"));
        CHECK(game.kernel.get<Towns>().at(game.at("hero"))->treasury == 10);
        CHECK(game.say("village gets 1 iron") && game.value("village store iron") == "1");
        // Three times two of the grain, and no more than that.
        CHECK(until(game, 120, [&] { return has(game, "bread") == 3 && has(game, "log") >= 2; }) && has(game, "wheat") == 0);
        CHECK(until(game, 200, [&] { return has(game, "log") == 30; })); // no more than the store keeps
        CHECK(game.say("village store"));
        const MenuData* menu = game.kernel.get<Interface>().menu();
        CHECK(menu && menu->choices.size() == 4 && menu->choices.at(0).value);
        CHECK(game.failed.empty());
    });

    test("they eat from the store and pay for it, get goods from elsewhere, and work while nobody is there", [] {
        TestFolder files;
        write(files, "meals = food\neats every = 4\nday length = 10\n[goods bread]\nstart = 5\nworth = 2\n[goods iron]\narrives = 10\nworth = 1\n[task wood]\nwork = gather\njobs = worker\ngives = 1 log\nseconds = 5\n");
        Playing game(files.folder);
        game.run(1);
        CHECK(has(game, "bread") > 0);
        CHECK(until(game, 60, [&] { return has(game, "bread") == 0; }) && has(game, "iron") > 5);
        CHECK(game.kernel.get<Towns>().at(game.at("hero"))->treasury >= 10);
        const std::string id = home(game);
        SaveData saved = game.project().save();
        // As if the player had been somewhere else for a long time.
        saved["labor"]["clock"] = textOf(std::stod(saved["labor"]["clock"]) + 3000);
        saved["village store"][id + "/log"] = "0";
        game.project().restore(saved);
        game.run(1);
        CHECK(has(game, "log") >= 20 && game.failed.empty());
    });

    test("somebody who trades brings what is missing", [] {
        TestFolder files;
        write(files, "[goods iron]\nworth = 5\nmost = 12\n[goods bread]\nstart = 30\nworth = 1\n[task trade]\nwork = trade\njobs = worker\nseconds = 1\n");
        Playing game(files.folder);
        CHECK(until(game, 120, [&] { return has(game, "iron") >= 4; }) && has(game, "bread") < 30 && game.failed.empty());
    });

    test("guests see the store and what people do, and what they buy is gone for everybody", [] {
        TestFolder files;
        const int port = 41300 + static_cast<int>(std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 8000);
        write(files, "[goods iron]\nstart = 9\n[task wood]\ntitle = Cutting wood\nwork = gather\njobs = idler\nothers help = yes\ngives = 1 log\nseconds = 20\nholds = hoe\n", "start = a\n[network]\nport = " + std::to_string(port) + "\nreach = this computer\n");
        Playing host(files.folder), guest(files.folder);
        const auto both = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host.run(1.0 / 60);
                guest.run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        CHECK(host.say("host"));
        both(0.5);
        CHECK(guest.say("join 127.0.0.1"));
        both(6);
        CHECK(guest.kernel.get<Network>().role() == NetworkRole::guest && guest.value("village store iron") == "9");
        CHECK(guest.say("village sells 4 iron"));
        both(1.5);
        CHECK(host.value("village store iron") == "5" && guest.value("village store iron") == "5");
        int busy = 0;
        for (const auto& [object, person] : host.kernel.get<People>().here()) busy += labor(host).doing(person.id) == "Cutting wood" && labor(guest).doing(person.id) == "Cutting wood";
        CHECK(busy > 0 && host.failed.empty() && guest.failed.empty());
    });

    test("mistakes in the files are found", [] {
        for (const auto& [wrong, what] : {std::pair<std::string, std::string>{"[task a]\njobs = nobody\ngives = 1 log\n", "There is no [job nobody]"}, {"[task a]\njobs = worker\n", "Say what it gives"}, {"[task a]\nwork = grow\njobs = worker\ncrops = oven: 1 log\n", "There is no [growing oven]"},
                                          {"[task a]\nwork = hunt\njobs = worker\nhunts = bear: 1 meat\n", "There is no [object bear]"}, {"[task a]\nwork = swim\njobs = worker\n", "'work' should be"}, {"[goods gold]\n", "There is no [item gold]"}, {"[task a]\nwork = gather\njobs = worker\ngives = 1 log\ncrops = seedling: 1 log\n", "not for this kind"}}) {
            TestFolder files;
            write(files, wrong);
            std::string problem;
            try {
                Playing game(files.folder);
                game.run(0.1);
                problem = game.project().problem();
            } catch (const std::exception& error) {
                problem = error.what();
            }
            if (problem.find(what) == std::string::npos) std::printf("%s\n", problem.c_str());
            CHECK(problem.find(what) != std::string::npos);
        }
    });
    return failures == 0 ? 0 : 1;
}
