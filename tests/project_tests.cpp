#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/world_module.hpp"
#include "check.hpp"

using namespace accursed;
namespace fs = std::filesystem;

namespace {

// A game in a temporary folder, removed again afterwards.
class TestGame {
public:
    TestGame() {
        static int number = 0;
        const auto now = std::chrono::steady_clock::now().time_since_epoch().count();
        folder = fs::temp_directory_path() / ("accursed-test-" + std::to_string(now) + "-" + std::to_string(++number));
        fs::create_directories(folder / "scenes");
    }
    ~TestGame() {
        std::error_code ignored;
        fs::remove_all(folder, ignored);
    }
    TestGame& write(const std::string& file, const std::string& text) {
        std::ofstream(folder / file, std::ios::binary) << text;
        // Saving twice in quick succession must still look like two different times.
        fs::last_write_time(folder / file, fs::file_time_type::clock::now() + std::chrono::seconds(++saves_));
        return *this;
    }
    fs::path folder;

private:
    int saves_ = 0;
};

struct Running {
    Kernel kernel;
    explicit Running(const fs::path& folder) {
        kernel.add(makeWindowsPlatform({.width = 320, .height = 240, .visible = false}));
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel.add(makePhysics());
        kernel.add(makeRendering());
        kernel.add(makeBlocks());
        kernel.add(makeProject(folder));
        kernel.start();
    }
    Project& project() { return kernel.get<Project>(); }
    Scene& scene() { return *kernel.get<World>().findScene(project().currentScene()); }
    void key(const std::string& name, bool down) { kernel.messages().publish(KeyChanged{name, down}); }
    void run(double seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60)); ++i) kernel.update(1.0 / 60);
    }
};

const std::string floorText = "[object floor]\nposition = 0, -1\nsize = 60, 1, 60\nbody = still\n";

} // namespace

int main() {
    test("files are read, with templates, copies and notes", [] {
        TestGame game;
        game.write("game.txt", "\xEF\xBB\xBF# a note\r\nTitle = Caf\xC3\xA9\r\nwindow = 800, 600\r\n[template box]\r\ncolor = #FF0000\r\nsize = 2, 3\r\n")
            .write("scenes/one.txt", "environment = 2d\n[Object a]\ntemplate = box\nsize = 4, 5, 6\n[object]\ncopies = 3, 2\nbody = moving\nbounce = 0.5\n");
        const GameData data = loadGame(game.folder);
        CHECK(data.title == "Caf\xC3\xA9" && data.start == "one" && data.width == 800);
        const auto& objects = data.scenes.at("one").objects;
        CHECK(objects.size() == 2 && objects[0].name == "a");
        CHECK(objects[0].look->color.red == 1 && objects[0].look->color.green == 0);
        CHECK((objects[0].look->size == Vec3{4, 5, 6}));
        CHECK(!objects[0].body && objects[1].body->bounce == 0.5);
        Running engine(game.folder);
        CHECK(engine.scene().environment().names.name == "2D");
        CHECK(engine.scene().objectCount() == 7);
    });

    test("mistakes name the file and line", [] {
        const auto refused = [](const std::string& scene, const std::string& words) {
            TestGame game;
            game.write("game.txt", "start = a\n").write("scenes/a.txt", scene);
            const bool failed = failsWith([&] { Running engine(game.folder); }, words);
            if (!failed) std::cerr << "for: " << scene << "\n";
            return failed;
        };
        CHECK(refused("environment = 2D\n\n[object x]\ncolour = red\n", "scenes/a.txt, line 4: There is no setting named 'colour'"));
        CHECK(refused("environment = 2D\n[object x]\ncolor = redd\n", "line 3: 'redd' is not a colour"));
        CHECK(refused("environment = 2D\n[object x]\nposition = 1\n", "line 3: 'position' should be two or three numbers"));
        CHECK(refused("environment = 2D\n[object x]\nposition = 1, two\n", "two or three numbers"));
        CHECK(refused("environment = 2D\n[object x]\nbounce = lots\n", "line 3: 'bounce' should be a number"));
        CHECK(refused("environment = 2D\n[object x]\nbody = moving\nbounce = 5\n", "line 2: Bounce must be from 0 to 1"));
        CHECK(refused("environment = 2D\n[object x\n", "line 2: This heading needs a ]"));
        CHECK(refused("environment = 2D\nhello\n", "line 2: Expected 'name = value'"));
        CHECK(refused("environment = 2D\nstyle =\n", "line 2: 'style' has no value"));
        CHECK(refused("environment = 2D\nenvironment = 3D\n", "already set on line 1"));
        CHECK(refused("environment = 5D\n", "There is no environment named '5D'. The choices are: 2.5D, 2D, 3D"));
        CHECK(refused("[object x]\n", "needs a line such as 'environment = 2D'"));
        CHECK(refused("environment = 2D\ncamera = nope\n", "no camera named 'nope'"));
        CHECK(refused("environment = 2D\n[object x]\ntemplate = nope\n", "no template named 'nope'"));
        CHECK(refused("environment = 2D\n[object x]\nwhen touched = go to nope\n", "but the scenes are: a"));
        CHECK(refused("environment = 2D\n[object x]\nwhen touched = go to \n", "'when touched' should be"));
        CHECK(refused("environment = 2D\n[object x]\ncopies = 1000, 1000\n", "more than 100000"));
        CHECK(refused("environment = 2D\n[object x]\ncopies = 1.5, 1\n", "whole numbers"));
        CHECK(refused("environment = 2D\n[object x]\ncontrols = player\nbody = still\n", "needs 'body = moving'"));

        TestGame empty;
        CHECK_FAILS((void)loadGame(empty.folder), "no game.txt");
        empty.write("game.txt", "title = x\n");
        CHECK_FAILS((void)loadGame(empty.folder), "no scenes");
        empty.write("scenes/a.txt", "environment = 2D\n").write("scenes/b.txt", "environment = 2D\n");
        CHECK_FAILS((void)loadGame(empty.folder), "needs a line such as 'start = a'");
        empty.write("game.txt", "start = c\n");
        CHECK_FAILS((void)loadGame(empty.folder), "The choices are: a, b");
    });

    test("players walk and jump in every kind of world", [] {
        for (const std::string world : {"environment = 2D", "environment = 2.5D", "environment = 2.5D\nstyle = angled-view", "environment = 3D"}) {
            const bool angled = world.find("angled") != std::string::npos;
            TestGame game;
            game.write("game.txt", "title = x\n")
                .write("scenes/a.txt", world + "\n" + (angled ? "" : floorText) + "[object p]\ncontrols = player\n");
            Running engine(game.folder);
            const ObjectId player = angled ? 1 : 2;
            const auto at = [&] { return engine.scene().placement(player).position; };
            engine.run(0.2);
            engine.key("d", true);
            engine.key("up", true);
            engine.run(1);
            CHECK(std::abs(at().x - 6) < 0.3);
            CHECK(std::abs(at().z - (world == "environment = 3D" ? 6 : 0)) < 0.3);
            CHECK(std::abs(at().y - (angled ? 6 : 0)) < 0.3);
            engine.key("d", false);
            engine.key("up", false);
            engine.key("space", true);
            engine.run(0.3);
            CHECK((angled ? at().z : at().y) > 1.5);
        }
    });

    test("touching can collect, restart and change scene", [] {
        TestGame game;
        game.write("game.txt", "start = a\n")
            .write("scenes/a.txt", "environment = 2D\n" + floorText +
                "[object p]\ncontrols = player\n[object coin]\nposition = 2, 0\nwhen touched = disappear\n"
                "[object crate]\nposition = -3, 0\nbody = moving\n"
                "[object door]\nposition = 6, 0\nwhen touched = go to b\n")
            .write("scenes/b.txt", "environment = 3D\n" + floorText +
                "[object p]\ncontrols = player\n[object spike]\nposition = 3, 0\nwhen touched = restart\n");
        Running engine(game.folder);
        engine.run(0.2);
        CHECK(engine.scene().objectCount() == 5);
        engine.key("right", true);
        engine.run(0.5);
        CHECK(engine.project().currentScene() == "a" && engine.scene().objectCount() == 4);
        engine.run(0.5);
        CHECK(engine.project().currentScene() == "b");
        engine.key("right", false);
        engine.project().goTo("b");
        engine.run(0.1);
        engine.key("right", true);
        engine.run(0.25);
        const double before = engine.scene().placement(2).position.x;
        engine.run(0.15);
        CHECK(before > 1 && engine.scene().placement(2).position.x < before);
        CHECK_FAILS(engine.project().goTo("nope"), "no scene named 'nope'");
    });

    test("a fallen player starts again", [] {
        TestGame game;
        game.write("game.txt", "title = x\n")
            .write("scenes/a.txt", "environment = 2D\nfall limit = -5\n[object p]\ncontrols = player\nposition = 1, 2\n");
        Running engine(game.folder);
        double lowest = 0;
        for (int i = 0; i < 180; ++i) {
            engine.run(1.0 / 60);
            lowest = std::min(lowest, engine.scene().placement(1).position.y);
        }
        CHECK(lowest > -6 && lowest < -4);
    });

    test("saving a file updates the running game, and a mistake does not stop it", [] {
        TestGame game;
        game.write("game.txt", "start = a\n").write("scenes/a.txt", "environment = 2D\n[object x]\n").write("scenes/b.txt", "environment = 2D\n");
        Running engine(game.folder);
        engine.project().goTo("b");
        engine.run(1);
        CHECK(engine.project().currentScene() == "b" && engine.scene().objectCount() == 0);

        game.write("scenes/b.txt", "environment = 2D\n[object x]\ncopies = 4, 1\n");
        engine.run(1);
        CHECK(engine.project().currentScene() == "b" && engine.scene().objectCount() == 4);

        game.write("scenes/b.txt", "environment = 2D\n[object x]\nbody = moving\nbounce = 9\n");
        engine.run(1);
        CHECK(engine.project().problem().find("scenes/b.txt, line 2") != std::string::npos);
        CHECK(engine.scene().objectCount() == 4);

        game.write("scenes/b.txt", "environment = 3D\n[object x]\n");
        engine.run(1);
        CHECK(engine.project().problem().empty() && engine.scene().objectCount() == 1);
        fs::remove(game.folder / "scenes/b.txt");
        engine.run(1);
        CHECK(engine.project().currentScene() == "a");
    });

    return failures == 0 ? 0 : 1;
}
