// Made by AI
// Weather: one after the other, fitting the climate, with rain that stops at roofs, lightning and snow that melts.

#include <algorithm>
#include <chrono>
#include <cmath>
#include <thread>

#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/effects/effects.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/project/project.hpp"
#include "accursed/weather/weather.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string game = "start = a\n[value hits]\n[value begun]\n[value over]\n[block grass]\n[block roof]\n[block snow cover]\nsolid = no\n"
                         "[effect drops]\neach second = 400\nlife = 1.5\nspeed = 14\ndirection = 0, -1, 0\nspread = 4\nsize = 0.04\ntall = 12\narea = 20, 2, 20\noutside = yes\n";

TestFolder& write(TestFolder& files, const std::string& more, const std::string& climate = "warm") {
    return files.write("game.txt", game + more)
        .write("scenes/a.txt", "environment = 3D\nbackground = #80C0FF\nstart climate = " + climate + "\nclimate size = 20000\n[landscape]\nhills = 0\ndepth = 8\nsurface = grass\nunder = grass\ndeep = grass\nview = 24\n[biome a]\nclimate = cold\n[biome b]\nclimate = cool\n[biome c]\nclimate = warm\n[biome d]\nclimate = hot\n[object hero]\ncontrols = player\nposition = 0, 1, 0\n");
}
Weather& weather(Playing& playing) { return playing.kernel.get<Weather>(); }
const BlockGrid& grid(Playing& playing) { return *playing.kernel.get<Blocks>().find("a"); }
std::size_t covers(Playing& playing) {
    const auto& all = grid(playing).changes();
    return static_cast<std::size_t>(std::count_if(all.begin(), all.end(), [&](const auto& one) { return one.second.block != air && grid(playing).kinds().kind(one.second.block).name == "snow cover"; }));
}
double bright(Playing& playing) {
    const Image picture = playing.kernel.get<Rendering>().capture();
    double all = 0;
    for (const auto one : picture.pixels) all += static_cast<double>(one);
    return all / static_cast<double>(picture.pixels.size()) / 255;
}

} // namespace

int main() {
    test("weathers take turns, and tell when they start and end", [] {
        TestFolder files;
        write(files, "[weather sun]\nlasts = 1\n[weather rain]\nlasts = 1\nwhen it starts = add 1 begun\nwhen it ends = add 1 over\n[weather storm]\nturns = 0\n");
        Playing playing(files.folder);
        std::string last;
        int changes = 0;
        for (int i = 0; i < 60; ++i) {
            playing.run(0.1);
            const std::string now = weather(playing).front();
            CHECK(now == "sun" || now == "rain");
            changes += now != last ? 1 : 0;
            last = now;
        }
        CHECK(changes >= 4 && changes <= 12);
        CHECK(playing.say("weather rain 60"));
        playing.run(25);
        CHECK(weather(playing).here() == "rain" && weather(playing).strength() == 1 && playing.value("weather") == "rain");
        const std::string begun = playing.value("begun");
        CHECK(playing.say("weather storm 60"));
        CHECK(weather(playing).here() == "rain"); // it goes away slowly
        playing.run(25);
        CHECK(weather(playing).here() == "storm" && playing.value("begun") == begun && playing.value("over") == begun);
        CHECK(!playing.say("weather nothing"));
    });

    test("each climate has its own", [] {
        const std::string kinds = "[weather rain]\nlasts = 99\nwhere = cool, warm\nabove = 0\notherwise = snow, sand\n[weather snow]\nturns = 0\nbelow = 0\n[weather sand]\nturns = 0\nwhere = hot\n";
        for (const auto& [climate, wanted] : {std::pair<std::string, std::string>{"warm", "rain"}, {"cold", "snow"}, {"hot", "sand"}}) {
            TestFolder files;
            write(files, kinds, climate);
            Playing playing(files.folder);
            playing.run(1);
            CHECK(weather(playing).front() == "rain");
            CHECK(weather(playing).here() == wanted);
        }
    });

    test("it rains outside and not under a roof", [] {
        TestFolder files;
        write(files, "[weather rain]\neffect = drops\nlasts = 999\nwind = 4\n");
        Playing playing(files.folder);
        playing.run(16);
        const auto& effects = playing.kernel.get<Effects>();
        const std::size_t open = effects.count();
        CHECK(open > 20 && open < 600); // drops end on the ground
        CHECK(playing.value("outside") == "yes" && std::stoi(playing.value("wind")) >= 2);
        for (int x = -14; x <= 14; ++x) {
            for (int z = -14; z <= 14; ++z) playing.kernel.get<Blocks>().setBlock("a", {x, 4, z}, *grid(playing).kinds().find("roof"));
        }
        playing.run(3);
        CHECK(playing.value("outside") == "no");
        CHECK(effects.count() < open / 8);
    });

    test("clouds make it darker, and lightning is a flash", [] {
        TestFolder files;
        write(files, "[weather sun]\n[weather storm]\nturns = 0\ncloudy = 1\nclouds = #303840\ndark = 0.6\nlasts = 999\n");
        Playing playing(files.folder, {}, true);
        playing.run(1);
        const double sun = bright(playing);
        playing.say("weather storm");
        playing.run(28);
        const double storm = bright(playing);
        CHECK(storm < sun * 0.7);
        playing.say("lightning");
        playing.run(0.05);
        CHECK(bright(playing) > storm * 1.3);
        playing.run(1);
        CHECK(std::abs(bright(playing) - storm) < 0.03);
    });

    test("lightning strikes what is high, and hits who is there", [] {
        TestFolder files;
        write(files, "[weather storm]\nlasts = 999\nlightning every = 9999\n");
        files.write("scenes/a.txt", "");
        write(files, "[weather storm]\nlasts = 999\nlightning every = 3000\nwhen struck = add 1 begun\nstrike hits player = add 1 hits\n");
        Playing playing(files.folder);
        playing.run(1);
        std::vector<BlockPlace> places;
        const auto heard = playing.kernel.messages().subscribe<LightningStruck>([&](const LightningStruck& one) { places.push_back(one.place); });
        weather(playing).strike(30, 30);
        CHECK(playing.value("begun") == "1" && playing.value("hits") == "0");
        CHECK(places.size() == 1 && places[0].y == grid(playing).landscape().surface(30, 30));
        const std::size_t changes = grid(playing).changes().size();
        for (int x = 24; x <= 36; ++x) {
            for (int z = 24; z <= 36; ++z) playing.kernel.get<Blocks>().setBlock("a", {x, 9, z}, *grid(playing).kinds().find("roof"));
        }
        weather(playing).strike(30, 30);
        CHECK(places.size() == 2 && places[1].y == 10);
        CHECK(grid(playing).changes().size() == changes + 169); // it breaks nothing
        for (int i = 0; i < 40 && playing.value("hits") == "0"; ++i) weather(playing).strike(0, 0);
        CHECK(playing.value("hits") != "0");
    });

    test("snow lies for a while, only where nobody built, and a saved game keeps it", [] {
        TestFolder files;
        write(files, "[weather sun]\n[weather snow]\nturns = 0\ncovers = snow cover\ncover every = 0.05\ncover stays = 6\nlasts = 999\n");
        Playing playing(files.folder);
        playing.run(0.5);
        for (int x = -30; x <= 30; ++x) {
            for (int z = 0; z <= 30; ++z) playing.kernel.get<Blocks>().setBlock("a", {x, grid(playing).landscape().surface(x, z) - 1, z}, *grid(playing).kinds().find("roof"));
        }
        playing.say("weather snow");
        playing.run(8);
        CHECK(covers(playing) > 20);
        for (const auto& [at, change] : grid(playing).changes()) {
            if (grid(playing).kinds().kind(change.block == air ? BlockId{1} : change.block).name == "snow cover") CHECK(at.z < 0);
        }
        const SaveData saved = playing.project().save();
        CHECK(saved.at("weather").at("front") == "snow" && saved.at("weather").size() > 20);
        playing.project().restore(saved);
        playing.run(0.1);
        CHECK(weather(playing).here() == "snow" && weather(playing).strength() == 1 && covers(playing) > 20);
        playing.say("weather sun 999");
        playing.run(9);
        CHECK(covers(playing) == 0);
    });

    test("heat waves feel warmer, and only above the ground", [] {
        TestFolder files;
        write(files, "[weather sun]\n[weather heat]\nturns = 0\nwarmer = 15\nlasts = 999\n");
        Playing playing(files.folder);
        playing.run(1);
        const int before = std::stoi(playing.value("temperature"));
        Commands& commands = playing.kernel.get<Commands>();
        const Doer deep{"a", 0, 0, Vec3{0, -5, 0}};
        const auto under = commands.read("temperature", deep);
        playing.say("weather heat");
        playing.run(26);
        CHECK(std::stoi(playing.value("temperature")) == before + 15);
        CHECK(under && commands.read("temperature", deep) == under);
    });

    test("mistakes in weather are found", [] {
        for (const std::string wrong : {"[weather]\n", "[weather rain]\neffect = nothing\n", "[weather rain]\notherwise = nothing\n", "[weather rain]\ncovers = nothing\n", "[weather rain]\ncloudy = 3\n", "[weather rain]\nwhen struck = dance\n", "[weather rain]\nplants grow = 0.5\n"}) {
            TestFolder files;
            write(files, wrong);
            CHECK(failsWith([&] { Playing playing(files.folder); }, "game.txt"));
        }
    });
    test("guests have the weather of the host, and see the same lightning", [] {
        TestFolder files;
        write(files, "[network]\nport = " + std::to_string(25500 + std::chrono::steady_clock::now().time_since_epoch().count() / 1000 % 7000) + "\nreach = this computer\n[weather sun]\nlasts = 999\n[weather storm]\nlasts = 999\nturns = 0\nlightning every = 3000\nstrike hits player = add 1 hits\n");
        Playing host(files.folder), guest(files.folder);
        const auto both = [&](double seconds) {
            for (int i = 0; i < static_cast<int>(seconds * 60); ++i) {
                host.run(1.0 / 60);
                guest.run(1.0 / 60);
                std::this_thread::sleep_for(std::chrono::milliseconds(1));
            }
        };
        both(0.5);
        CHECK(host.say("host"));
        both(0.5);
        CHECK(guest.say("join 127.0.0.1"));
        both(3);
        host.say("weather storm");
        for (int i = 0; i < 100 && weather(guest).front() != "storm"; ++i) both(0.2);
        CHECK(weather(guest).front() == "storm");
        int seen = 0;
        const auto heard = guest.kernel.messages().subscribe<LightningStruck>([&](const LightningStruck&) { ++seen; });
        guest.say("weather sun");
        weather(guest).strike(20, 20);
        both(0.3);
        CHECK(weather(guest).front() == "storm" && seen == 0); // only the host decides
        weather(host).strike(20, 20);
        both(0.5);
        CHECK(seen == 1);
    });

    return failures == 0 ? 0 : 1;
}
