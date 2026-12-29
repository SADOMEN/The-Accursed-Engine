// Made by AI
// Measures how much the engine can handle at 60 pictures a second on this computer. It plays
// made-up games in a window that is not shown, with more and more of one thing, until it gets too slow.
//
//   how_much            measures everything
//   how_much crates     only the lines whose name has that word in it
//
// Use a Release build, and close other programs that are busy.

#include <chrono>
#include <cstdio>
#include <functional>
#include <vector>

#include "accursed/rendering/rendering.hpp"
#include "playing.hpp"

namespace {

using namespace accursed;

// ---- Numbers worth changing ----
constexpr double budget = 1000.0 / 60; // milliseconds for one picture
constexpr int warmup = 40, measured = 40; // pictures
constexpr int width = 1280, height = 720;

struct Case {
    std::string name;
    int first = 125, most = 64000;
    std::function<std::string(int)> scene; // the scene file with so many of it
    std::string more = {};                 // for game.txt
    bool loads = false;                    // waits until all of the land is there
};

std::string place(double x, double y, double z) { return std::to_string(x) + ", " + std::to_string(y) + ", " + std::to_string(z); }

// So many on a square on the ground around the player.
std::string spread(int count, double apart, const std::function<std::string(int, double, double)>& one) {
    std::string text;
    const int side = static_cast<int>(std::ceil(std::sqrt(count)));
    for (int i = 0; i < count; ++i) text += one(i, (i % side - side / 2.0) * apart, (i / side - side / 4.0) * apart + 3);
    return text;
}

const std::string space = "environment = 3D\n[object floor]\nposition = 0, -1, 0\nsize = 400, 1, 400\nbody = still\n[object hero]\ncontrols = player\nposition = 0, 0.5, 0\n";

// A person of six parts, like the models of the samples.
const std::string person =
    "[part torso]\nposition = 0, 1.1, 0\nsize = 0.5, 0.7, 0.25\n[part head]\nposition = 0, 1.7, 0\nsize = 0.5, 0.5, 0.5\n"
    "[part left arm]\nposition = 0.36, 1.1, 0\nsize = 0.22, 0.7, 0.25\n[part right arm]\nposition = -0.36, 1.1, 0\nsize = 0.22, 0.7, 0.25\n"
    "[part left leg]\nposition = 0.13, 0.38, 0\nsize = 0.24, 0.75, 0.25\n[part right leg]\nposition = -0.13, 0.38, 0\nsize = 0.24, 0.75, 0.25\n";

std::string people(int count, const std::string& how, const std::string& model = "person") {
    return space + spread(count, 2.5, [&](int i, double x, double z) {
        return "[object npc" + std::to_string(i) + "]\nmodel = player/" + model + "\ncontrols = npc\nposition = " + place(x, 0.6, z) + "\n" + how;
    });
}

std::vector<Case> cases() {
    const std::string blocks = "[block AI_grass]\ncolor = green\n[block AI_stone]\ncolor = gray\n";
    return {
        {"things standing still", 1000, 64000, [](int n) {
             return space + spread(n, 1.6, [](int i, double x, double z) { return "[object box" + std::to_string(i) + "]\nbody = still\nposition = " + place(x, 0, z) + "\n"; });
         }},
        {"crates that fall and lie on the ground", 125, 32000, [](int n) {
             return space + spread(n, 1.6, [](int i, double x, double z) { return "[object box" + std::to_string(i) + "]\nbody = moving\nposition = " + place(x, 0.5 + i % 3, z) + "\n"; });
         }},
        {"crates that never stop bouncing", 125, 32000, [](int n) {
             return space + spread(n, 1.6, [](int i, double x, double z) { return "[object box" + std::to_string(i) + "]\nbody = moving\nbounce = 1\nposition = " + place(x, 1 + i % 3, z) + "\n"; });
         }},
        {"characters walking around", 25, 6400, [](int n) { return people(n, "wanders = 6\n"); }},
        {"characters walking with a soft belly", 5, 1280, [](int n) { return people(n, "wanders = 6\n", "soft"); }},
        {"characters walking with a painted belly", 5, 1280, [](int n) { return people(n, "wanders = 6\n", "painted"); }},
        {"characters walking with loose arms", 5, 1280, [](int n) { return people(n, "wanders = 6\n", "loose"); }},
        {"characters hunting the player", 25, 6400, [](int n) { return people(n, "chases = 200\n"); }},
        {"lamps", 256, 64000, [](int n) {
             return space + spread(n, 4, [](int i, double x, double z) { return "[light lamp" + std::to_string(i) + "]\nreach = 6\ncolor = orange\nposition = " + place(x, 1.5, z) + "\n"; });
         }},
        {"meters of land you can see (3D)", 64, 256, [](int n) {
             return "environment = 3D\n[landscape]\nseed = 7\nhills = 5\nhill width = 60\ndepth = 24\nsurface = AI_grass\nunder = AI_stone\ndeep = AI_stone\nview = " + std::to_string(n) + "\n[object hero]\ncontrols = player\nposition = 0, 1, 0\n";
         }, blocks, true},
        {"things in a 2D scene", 1000, 64000, [](int n) {
             std::string text = "environment = 2D\n[object floor]\nposition = 0, -1\nsize = 400, 1\nbody = still\n[object hero]\ncontrols = player\n";
             for (int i = 0; i < n; ++i) text += "[object box" + std::to_string(i) + "]\nsize = 0.2, 0.2\nposition = " + std::to_string(i % 100 * 0.25 - 12) + ", " + std::to_string(i / 100 % 40 * 0.25) + "\n";
             return text;
         }},
    };
}

struct Result {
    double milliseconds = 0;
    std::string slowest;
};

Result measure(const Case& one, int count) {
    TestFolder game;
    game.write("game.txt", "start = scene\nwindow = " + std::to_string(width) + ", " + std::to_string(height) + "\n" + one.more);
    game.write("models/player/person.txt", person);
    const auto with = [](const std::string& part, const std::string& setting) {
        std::string text = person;
        for (auto at = text.find(part); at != std::string::npos; at = text.find(part, at + part.size() + setting.size())) text.insert(at + part.size(), setting);
        return text;
    };
    game.write("models/player/soft.txt", with("torso]\n", "softness = 49\n"));
    // The front half of the torso, at 60.
    std::string paint;
    for (int z = 0; z < 9; ++z) paint += std::string(z ? ", " : "") + (z < 4 ? "0x9, 60x36, 0x36" : "0x81");
    game.write("models/player/painted.txt", with("torso]\n", "painted softness = " + paint + "\n"));
    game.write("models/player/loose.txt", with("arm]\n", "held = loose\n"));
    game.write("scenes/scene.txt", one.scene(count));
    Kernel kernel;
    addEngineModules(kernel, {.game = game.folder, .window = {.width = width, .height = height, .visible = false}, .sound = "silent"});
    chooseModules(kernel, readGameInfo(game.folder));
    kernel.start();
    if (const std::string problem = kernel.get<Project>().problem(); !problem.empty()) throw std::runtime_error(problem);
    using Clock = std::chrono::steady_clock;
    const auto started = Clock::now();
    const auto stillLoading = [&] {
        for (const auto& time : kernel.times()) {
            if (time.module.ends_with("blocks") && time.milliseconds > 1) return true;
        }
        return false;
    };
    for (int i = 0; i < warmup || (one.loads && stillLoading()); ++i) {
        kernel.update(1.0 / 60);
        if (std::chrono::duration<double>(Clock::now() - started).count() > (one.loads ? 60 : 6)) break; // far too slow already
    }
    if (one.loads) std::printf("  all of it was there after %.1f seconds\n", std::chrono::duration<double>(Clock::now() - started).count());
    (void)kernel.get<Rendering>().capture(); // waits until the graphics card has caught up
    std::vector<ModuleTime> sum = kernel.times();
    const auto from = Clock::now();
    int done = 0;
    while (done < measured && std::chrono::duration<double>(Clock::now() - from).count() < 3) {
        kernel.update(1.0 / 60);
        ++done;
    }
    (void)kernel.get<Rendering>().capture();
    Result result{std::chrono::duration<double, std::milli>(Clock::now() - from).count() / done, {}};
    auto times = kernel.times();
    std::sort(times.begin(), times.end(), [](const ModuleTime& a, const ModuleTime& b) { return a.milliseconds > b.milliseconds; });
    for (std::size_t i = 0; i < 3 && i < times.size(); ++i) {
        char text[100];
        std::snprintf(text, sizeof(text), "%s %.1f", times[i].module.c_str(), times[i].milliseconds);
        result.slowest += (i ? ", " : "") + std::string(text);
    }
    return result;
}

} // namespace

int main(int count, char** words) {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    for (const auto& one : cases()) {
        if (count > 1 && one.name.find(words[1]) == std::string::npos) continue;
        try {
            int before = 0;
            double timeBefore = 0;
            for (int n = one.first;; n *= 2) {
                const Result now = measure(one, n);
                std::printf("  %6d: %6.1f ms (%s)\n", n, now.milliseconds, now.slowest.c_str());
                if (now.milliseconds > budget) {
                    const double part = before == 0 ? 0 : (budget - timeBefore) / (now.milliseconds - timeBefore);
                    std::printf("%s: %s%d\n", one.name.c_str(), before == 0 ? "less than " : "about ", before == 0 ? n : before + static_cast<int>(part * (n - before)));
                    break;
                }
                before = n;
                timeBefore = now.milliseconds;
                if (n * 2 > one.most) {
                    std::printf("%s: more than %d\n", one.name.c_str(), n);
                    break;
                }
            }
        } catch (const std::exception& problem) {
            std::printf("%s: %s\n", one.name.c_str(), problem.what());
        }
    }
    return 0;
}
