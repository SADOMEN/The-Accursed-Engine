// Made by AI
// Texts, bars, buttons, menus, themes and languages.

#include <array>

#include "accursed/controls/controls.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/rendering/rendering.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

void tap(Playing& playing, const std::string& key) { playing.press(key); }

} // namespace

int main() {
    test("texts follow the game, and hide when they should", [] {
        TestFolder game;
        game.write("game.txt", "start = a\n[text where]\ntext = In {scene}, {left coin} left\nplace = top right\n[text done]\ntext = All of them!\nshown when = left coin = 0\n")
            .write("scenes/a.txt", flatScene + "[object coin]\nposition = 9, 0\ncopies = 3, 1\n[text here]\ntext = Only here\n")
            .write("scenes/b.txt", flatScene);
        Playing playing(game.folder);
        auto& interface_ = playing.kernel.get<Interface>();
        playing.run(0.1);
        CHECK(interface_.textOfItem("where") == "In a, 3 left" && interface_.textOfItem("done").empty() && interface_.textOfItem("here") == "Only here");
        playing.say("remove coin");
        CHECK(interface_.textOfItem("where") == "In a, 0 left" && interface_.textOfItem("done") == "All of them!");
        playing.say("go to b");
        playing.run(0.1);
        CHECK(interface_.textOfItem("where") == "In b, 0 left" && interface_.textOfItem("here").empty());
        playing.say("say Hello from {scene}; say Bye");
        CHECK(interface_.said() == "Hello from b");
        playing.run(3);
        CHECK(interface_.said() == "Bye");
        playing.run(3);
        CHECK(interface_.said().empty());
    });

    test("menus open with a key, pause the game, and their buttons do commands", [] {
        TestFolder game;
        game.write("game.txt", "start = a\n[menu bag]\ntitle = Bag\nkey = tab\n[button one]\nmenu = bag\ntext = Go\ndo = close; go to b\n[button two]\nmenu = bag\ndo = say two\n[button never]\nmenu = bag\nshown when = scene = b\ndo = close\n")
            .write("scenes/a.txt", flatScene).write("scenes/b.txt", flatScene);
        Playing playing(game.folder);
        auto& interface_ = playing.kernel.get<Interface>();
        playing.run(0.1);
        tap(playing, "tab");
        CHECK(interface_.menu() && interface_.menu()->title == "Bag" && interface_.menu()->choices.size() == 2 && playing.project().paused());
        CHECK(playing.value("menu") == "bag");
        const double before = playing.at("hero").x;
        playing.key("d", true);
        playing.run(0.3);
        playing.key("d", false);
        CHECK(playing.at("hero").x == before);
        tap(playing, "down");
        CHECK(interface_.chosen() == 1);
        tap(playing, "enter");
        CHECK(interface_.said() == "two" && interface_.menu());
        tap(playing, "down");
        CHECK(interface_.chosen() == 0);
        tap(playing, "tab");
        CHECK(!interface_.menu() && !playing.project().paused());
        tap(playing, "tab");
        tap(playing, "enter");
        playing.run(0.1);
        CHECK(!interface_.menu() && playing.project().currentScene() == "b" && !playing.project().paused());
        // The settings can open on top, and escape then only closes those.
        tap(playing, "tab");
        playing.say("settings");
        playing.run(0.1);
        tap(playing, "escape");
        CHECK(!playing.kernel.get<ControlsMenu>().isOpen() && interface_.menu());
        tap(playing, "escape");
        CHECK(!interface_.menu());
        // Without a menu escape still opens the settings.
        tap(playing, "escape");
        CHECK(playing.kernel.get<ControlsMenu>().isOpen());
    });

    test("menus made by other modules lie on top of each other", [] {
        TestFolder game;
        game.write("game.txt", "").write("scenes/a.txt", flatScene + "[menu start]\nstarts open = yes\ncan close = no\n[button go]\nmenu = start\ndo = close\n");
        Playing playing(game.folder);
        auto& interface_ = playing.kernel.get<Interface>();
        playing.run(0.1);
        CHECK(interface_.menu() && playing.project().paused());
        tap(playing, "escape");
        CHECK(interface_.menu());
        int picked = 0;
        interface_.open({.title = "Talk", .text = "Hello", .choices = {{"One", [&] { picked = 1; }}, {"Two", [&] { picked = 2; }}}, .pauses = false});
        tap(playing, "s");
        tap(playing, "e");
        CHECK(picked == 2 && interface_.menu()->choices.size() == 1 && interface_.menu()->choices[0].text == "go");
        tap(playing, "enter");
        CHECK(!interface_.menu() && !playing.project().paused());
    });

    test("languages change the words, and are saved", [] {
        TestFolder game;
        game.write("game.txt", "[text coins]\ntext = Coins: {scene}\n[language]\nuse = dutch\n").write("languages/dutch.txt", "# words\nCoins: {scene} = Munten: {scene}\nHi = Hoi\n").write("languages/odd.txt", "nothing\n").write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        auto& interface_ = playing.kernel.get<Interface>();
        CHECK(interface_.textOfItem("coins") == "Munten: a" && interface_.translate("Hi") == "Hoi" && interface_.translate("No") == "No");
        CHECK(playing.say("language none") && interface_.textOfItem("coins") == "Coins: a");
        CHECK(!playing.say("language klingon") && !playing.say("language odd"));
        const SaveData saved = playing.project().save();
        playing.say("language dutch");
        playing.project().restore(saved);
        playing.run(0.1);
        CHECK(interface_.language().empty());
    });

    test("the interface can be seen and clicked", [] {
        TestFolder game;
        game.write("game.txt", "[theme]\nback = #000000\nchosen = #00FF00\nsolid = 1\n[bar full]\nvalue = 3\nmost = 4\nplace = middle\nsize = 4\nwidth = 10\n[button big]\nplace = top left\nsize = 4\ndo = say clicked\n")
            .write("scenes/a.txt", "environment = 2D\nbackground = #FF0000\n");
        Playing playing(game.folder, {}, true);
        playing.run(0.1);
        const Image image = playing.kernel.get<Rendering>().capture();
        const auto at = [&](int x, int y) {
            const auto index = static_cast<std::size_t>(y * image.width + x) * 4;
            return std::array<int, 3>{image.pixels.at(index), image.pixels.at(index + 1), image.pixels.at(index + 2)};
        };
        // The window is 640 by 360, so letters are 11 high, and the bar 440 by 44 pixels.
        CHECK((at(320, 180) == std::array{0, 255, 0} && at(520, 180) == std::array{0, 0, 0} && at(570, 180) == std::array{255, 0, 0}));
        playing.kernel.get<Input>().setPointer({20, 20});
        tap(playing, "mouse left");
        CHECK(playing.kernel.get<Interface>().said() == "clicked");
    });

    test("mistakes say where they are", [] {
        TestFolder game;
        game.write("scenes/a.txt", flatScene);
        const auto refused = [&](const std::string& text, const std::string& words) {
            game.write("game.txt", text);
            return failsWith([&] { checkGame(game.folder); }, words);
        };
        CHECK(refused("[button a]\n", "needs 'do'"));
        CHECK(refused("[button a]\ndo = fly\n", "fly"));
        CHECK(refused("[button a]\ndo = close\nmenu = none\n", "no [menu none]"));
        CHECK(refused("[text a]\ntext = b\nplace = here\n", "should be one of: top left"));
        CHECK(refused("[menu a]\nkey = nothing\n", "no key named 'nothing'"));
        CHECK(refused("[image a]\n", "pictures/a.png"));
        CHECK(refused("[language]\nuse = moon\n", "languages/moon.txt"));
        CHECK(refused("[theme]\npainter = brush\n", "no painter named 'brush'"));
    });

    return failures == 0 ? 0 : 1;
}
