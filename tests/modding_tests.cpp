// Made by AI
// Mods, scripts, rules and modules from a file.

#include "accursed/interface/interface.hpp"
#include "accursed/modding/modding.hpp"
#include "accursed/modding/native.hpp"
#include "accursed/modding/scripts.hpp"
#include "playing.hpp"

using namespace accursed;

int main() {
    test("mods add to the game, change it and replace its files", [] {
        TestFolder game;
        game.write("game.txt", "[value coins]\nstart = 1\n[talk hello]\ntext = Hi\n").write("scenes/a.txt", flatScene + "[object box]\nposition = 5, 0\n").write("structures/x.txt", "[blocks]\nw = wood\n[layer]\n1 = w\n")
            .write("mods/rich/mod.txt", "title = Rich\nversion = 1.2\n").write("mods/rich/add/game.txt", "[value coins]\nstart = 50\n[value gems]\nstart = 3\n")
            .write("mods/rich/add/a.txt", "[object box]\nposition = 9, 0\n[object chest]\nposition = -5, 0\n")
            .write("mods/world/mod.txt", "").write("mods/world/scenes/b.txt", flatScene).write("mods/world/add/game.txt", "start = a\n");
        Playing playing(game.folder);
        CHECK(playing.value("coins") == "50" && playing.value("gems") == "3" && playing.value("mod rich") == "on" && playing.value("mod poor") == "off");
        CHECK(playing.at("box").x == 9 && playing.at("chest").x == -5 && playing.say("go to b"));
        auto& mods = playing.kernel.get<Mods>();
        CHECK(mods.all().size() == 2 && mods.all()[0].title == "Rich" && mods.conflicts().empty());
        // Turning one off loads the game again.
        CHECK(playing.say("stop mod rich"));
        playing.run(1.5);
        playing.say("go to a");
        playing.run(0.1);
        CHECK(playing.value("coins") == "1" && playing.value("gems") == "nothing" && playing.at("box").x == 5);
        playing.say("mods");
        CHECK(playing.kernel.get<Interface>().menu()->choices.size() == 2);
        playing.kernel.get<Interface>().choose();
        playing.run(1.5);
        CHECK(playing.value("gems") == "3" && !playing.say("use mod nothing"));
    });

    test("mods come in the right order, and say when they change the same thing", [] {
        TestFolder game;
        game.write("game.txt", "[value coins]\n").write("scenes/a.txt", flatScene)
            .write("mods/a/mod.txt", "after = c\n").write("mods/a/add/game.txt", "[value coins]\nstart = 1\n")
            .write("mods/b/mod.txt", "").write("mods/b/add/game.txt", "[value coins]\nstart = 2\n")
            .write("mods/c/mod.txt", "").write("mods/c/add/game.txt", "[value coins]\nstart = 3\n")
            .write("mods/d/mod.txt", "needs = e\n").write("mods/f/mod.txt", "needs = d\n").write("mods/g/mod.txt", "color = red\n");
        const auto names = [&] {
            std::string all;
            for (const auto& mod : readMods(game.folder)) all += mod.name + (mod.active() ? "" : "-") + " ";
            return all;
        };
        CHECK(names() == "c a b d- f- g- ");
        CHECK(readMods(game.folder)[3].problem.find("'e'") != std::string::npos && readMods(game.folder)[5].problem.find("color") != std::string::npos);
        const auto conflicts = conflictsOf(readMods(game.folder));
        CHECK(conflicts.size() == 1 && conflicts[0].starts_with("'start' of [value coins] is changed by c, a, b"));
        CHECK(Playing(game.folder).value("coins") == "2");
        game.write("mods/mods.txt", "order = b, a\noff = d\n");
        CHECK(names() == "b c a d- f- g- " && Playing(game.folder).value("coins") == "1");
        game.write("mods/c/mod.txt", "needs = a\n");
        CHECK(names().find("c-") != std::string::npos || names().find("a-") != std::string::npos);
    });

    test("mistakes in a mod say which one it is", [] {
        TestFolder game;
        game.write("game.txt", "").write("scenes/a.txt", flatScene).write("mods/bad/mod.txt", "").write("mods/bad/add/a.txt", "\n[object box]\nshape = round\n");
        CHECK(failsWith([&] { checkGame(game.folder); }, "mods/bad/add/a.txt, line 3"));
        game.write("mods/bad/add/a.txt", "").write("mods/bad/add/moon.txt", "gravity = 0, 1\n");
        CHECK(failsWith([&] { checkGame(game.folder); }, "no scene named 'moon'"));
    });

    test("rules and scripts do things by themselves", [] {
        TestFolder game;
        game.write("game.txt", "[value coins]\n[value beats]\n[value shown]\n[value steps]\n[rule rich]\nwhen = coins >= 3\ndo = add 1 shown\n[rule beat]\nevery = 0.5\ndo = add 1 beats\n[rule begin]\ndo = run intro\n")
            .write("scenes/a.txt", flatScene).write("scripts/intro.txt", "# The first one\nadd 1 steps\nwait 1\nadd 1 steps\nif coins >= 3: stop\nadd 1 steps\n").write("scripts/clock.txt", "add 1 steps\nwait 0.5\nagain\n");
        Playing playing(game.folder);
        playing.run(0.1);
        CHECK(playing.value("steps") == "1" && playing.value("shown") == "0" && playing.kernel.get<Scripts>().running() == 1);
        playing.run(1.2);
        CHECK(playing.value("steps") == "3" && playing.value("beats") == "2" && playing.kernel.get<Scripts>().running() == 0);
        playing.say("add 5 coins");
        playing.run(0.2);
        CHECK(playing.value("shown") == "1");
        playing.say("set coins to 0; set steps to 0");
        playing.run(0.1);
        playing.say("add 5 coins; run clock");
        playing.run(1.1);
        CHECK(playing.value("shown") == "2" && playing.value("steps") == "3");
        playing.say("end script clock");
        playing.run(1);
        CHECK(playing.value("steps") == "3" && !playing.say("run nothing"));
        const auto refused = [&](const std::string& script, const std::string& words) {
            game.write("scripts/clock.txt", script);
            return failsWith([&] { checkGame(game.folder); }, words);
        };
        CHECK(refused("\nexplode\n", "scripts/clock.txt, line 2"));
        CHECK(refused("again\n", "needs a line such as 'wait 1'"));
        CHECK(refused("wait long\n", "number of seconds"));
    });

    test("another language for scripts can be added", [] {
        struct Loud final : Script {
            std::string text;
            bool go(double, Commands& commands, const Doer& doer) override { return (void)commands.run("add " + text + " coins", doer), false; }
        };
        struct Mod final : Module {
            ModuleInfo info() const override { return {"loud", {1, 0}, {}, {{"scripts", {1, 0}}}}; }
            void start(Kernel& kernel) override {
                kernel.get<Scripts>().addLanguage(".loud", [](const std::string& text, const std::string&, const Commands&) {
                    auto script = std::make_unique<Loud>();
                    script->text = trimmed(text);
                    return script;
                });
            }
        };
        TestFolder game;
        game.write("game.txt", "[value coins]\n").write("scenes/a.txt", flatScene).write("scripts/x.loud", "7\n");
        Playing playing(game.folder, {}, false, [](Kernel& kernel) { kernel.add(std::make_unique<Mod>()); });
        playing.say("run x");
        playing.run(0.1);
        CHECK(playing.value("coins") == "7");
    });

    test("a C++ module is only loaded when it is the file that was allowed", [] {
        TestFolder game;
        game.write("game.txt", "").write("scenes/a.txt", flatScene).write("mods/wave/mod.txt", "module = test_mod.dll\n");
        const std::filesystem::path built = TEST_MOD;
        const std::string found = readMods(game.folder)[0].module;
#ifdef _WIN32
        CHECK(found == "test_mod.dll");
#else
        CHECK(found == "test_mod.so");
#endif
        const std::filesystem::path file = game.folder / "mods" / "wave" / "not a module.dll";
        const std::string print = fingerprint(built);
        CHECK(print.size() == 64 && print == fingerprint(built));
        CHECK(fingerprint(game.folder / "game.txt") == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855"); // of an empty file
        // Playing by itself never loads it.
        CHECK(Playing(game.folder).value("wave") == "nothing");
        Playing playing(game.folder, {}, false, [&](Kernel& kernel) { addNativeModules(kernel, built, print); });
        CHECK(playing.value("wave") == "hello from a mod");
        game.write("mods/wave/not a module.dll", "words");
        Kernel kernel;
        CHECK(failsWith([&] { addNativeModules(kernel, file, print); }, "not the file that was allowed"));
        CHECK(failsWith([&] { addNativeModules(kernel, file, fingerprint(file)); }, "cannot be loaded"));
        game.write("mods/wave/mod.txt", "module = ../test_mod.dll\n");
        CHECK(!readMods(game.folder)[0].problem.empty());
    });

    return failures == 0 ? 0 : 1;
}
