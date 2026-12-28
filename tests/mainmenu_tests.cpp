// Made by AI
// The main menu of a game, making a world, and playing it.

#include "accursed/blocks/blocks.hpp"
#include "accursed/controls/controls.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/mainmenu/main_menu.hpp"
#include "accursed/saves/saves.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string land = "environment = 3D\n[landscape]\nsurface = grass\nunder = dirt\ndeep = stone\nseed = 3\nview = 16\n[object hero]\ncontrols = player\nposition = 0, 40, 0\n";

const std::string menuGame = "title = Caves\nstart = home\n[main menu]\ntext = Dig deep.\n"
                             "[world type land]\ntitle = Wide land\n[world type flat]\n"
                             "[world choice difficulty]\ntitle = Difficulty\nchoice 1 = Easy: set hearts to 9\nchoice 2 = Hard: set hearts to 2\nusual = Hard\n"
                             "[button credits]\nmenu = main menu\ntext = Credits\ndo = set seen to 1\n[value seen]\n[value hearts]\nstart = 3\n[block grass]\ncolor = green\n[block dirt]\ncolor = brown\n[block stone]\ncolor = gray\n";

void addGame(TestFolder& folder) {
    folder.write("game.txt", menuGame).write("scenes/home.txt", flatScene).write("scenes/flat.txt", flatScene);
    folder.write("scenes/land.txt", land);
}

std::vector<std::string> texts(const MenuData* menu) {
    std::vector<std::string> all;
    if (menu) for (const auto& choice : menu->choices) all.push_back(choice.text);
    return all;
}

MenuChoice* line(const MenuData* menu, const std::string& start) {
    if (menu) for (const auto& choice : menu->choices) if (choice.text.starts_with(start)) return const_cast<MenuChoice*>(&choice);
    return nullptr;
}

} // namespace

int main() {
    test("a game with a main menu begins there, and a world can be made and played", [] {
        TestFolder folder;
        addGame(folder);
        Playing playing(folder.folder);
        playing.run(0.1);
        auto& menu = playing.kernel.get<MainMenu>();
        auto& interface = playing.kernel.get<Interface>();
        CHECK(menu.isOpen() && menu.world().empty() && playing.project().paused());
        CHECK(interface.menu() && interface.menu()->title == "Caves" && interface.menu()->alone);
        CHECK((texts(interface.menu()) == std::vector<std::string>{"Play", "Settings", "Credits", "Quit"}));

        // No world yet, so Play goes straight to making one.
        playing.press("enter");
        CHECK(interface.menu()->title == "New world");
        CHECK(line(interface.menu(), "Name")->value() == "New world");
        // Writing: the keys of the menu are letters now.
        for (int i = 0; i < 9; ++i) playing.press("backspace");
        for (const char* letter : {"w", "e", "s", "t"}) {
            playing.key(letter, true);
            playing.kernel.messages().publish(TextTyped{letter});
            playing.run(1.0 / 60);
            playing.key(letter, false);
        }
        CHECK(line(interface.menu(), "Name")->value() == "west");
        playing.press("down");
        CHECK(line(interface.menu(), "World type")->value() == "Wide land");
        playing.press("right");
        CHECK(line(interface.menu(), "World type")->value() == "flat");
        playing.press("left");
        playing.press("down");
        CHECK(line(interface.menu(), "Difficulty")->value() == "Hard");
        playing.press("left");
        CHECK(line(interface.menu(), "Difficulty")->value() == "Easy");
        playing.press("down"); // to the seed
        playing.kernel.messages().publish(TextTyped{"7"});
        playing.press("enter"); // to the button
        playing.press("enter");
        playing.run(0.2);
        CHECK(!menu.isOpen() && !interface.menu() && !playing.project().paused());
        CHECK(playing.project().currentScene() == "land" && menu.world() == "west");
        CHECK(playing.value("hearts") == "9" && playing.value("seed") == "7" && playing.value("choice difficulty") == "Easy");
        CHECK(playing.kernel.get<Saves>().list().size() == 1);
        CHECK(playing.failed.empty());

        // Back, and on again with everything as it was.
        CHECK(playing.say("set hearts to 5"));
        CHECK(playing.say("main menu"));
        playing.run(0.1);
        CHECK(menu.isOpen() && playing.project().currentScene() == "home");
        CHECK(texts(interface.menu()).front() == "Continue: west");
        CHECK(playing.value("hearts") != "5");
        playing.press("enter");
        playing.run(0.1);
        CHECK(menu.world() == "west" && playing.value("hearts") == "5" && playing.value("seed") == "7" && playing.value("choice difficulty") == "Easy");
    });

    test("worlds have names and seeds of their own", [] {
        TestFolder folder;
        addGame(folder);
        Playing playing(folder.folder);
        playing.run(0.1);
        auto& menu = playing.kernel.get<MainMenu>();
        const auto heights = [&](const std::string& seed) {
            menu.make({"Same", "land", seed, {}});
            playing.run(0.1);
            std::vector<int> all;
            const auto& landscape = playing.kernel.get<Blocks>().find("land")->landscape();
            for (int x = 0; x < 200; x += 5) all.push_back(static_cast<int>(landscape.surface(x, x)));
            return all;
        };
        const auto first = heights("apple"), second = heights("pear"), third = heights("apple");
        CHECK(first == third && first != second);
        CHECK(menu.world() == "Same 3" && playing.kernel.get<Saves>().list().size() == 3);
        CHECK(playing.value("hearts") == "2"); // the usual choice
        menu.make({"a/b: c?", "flat", "", {}});
        playing.run(0.1);
        CHECK(menu.world() == "ab c" && playing.project().currentScene() == "flat");
    });

    test("the world is saved by its own name, also when the program closes", [] {
        TestFolder folder;
        addGame(folder);
        {
            Playing playing(folder.folder);
            playing.run(0.1);
            playing.kernel.get<MainMenu>().make({"One", "flat", "", {}});
            playing.run(0.1);
            CHECK(playing.say("set hearts to 4"));
            playing.kernel.messages().publish(GameEnds{});
        }
        Playing playing(folder.folder);
        playing.run(0.1);
        playing.kernel.get<MainMenu>().play("One");
        playing.run(0.1);
        CHECK(playing.value("hearts") == "4");
        CHECK(playing.say("set hearts to 3; save"));
        CHECK(playing.kernel.get<Saves>().list().size() == 1); // not one named "game" as well
    });

    test("autosaves wait at the main menu, and go to the world after that", [] {
        TestFolder folder;
        addGame(folder);
        folder.write("game.txt", menuGame + "[saves]\nautosave = 0.2\nsave new scenes = yes\n");
        Playing playing(folder.folder);
        playing.run(1);
        CHECK(playing.kernel.get<Saves>().list().empty());
        playing.kernel.get<MainMenu>().make({"One", "flat", "", {}});
        playing.run(1);
        CHECK(playing.kernel.get<Saves>().list().size() == 1 && playing.kernel.get<Saves>().list().front().name == "One");
    });

    test("a game can have one story instead of worlds", [] {
        TestFolder folder;
        folder.write("game.txt", "title = Story\nstart = home\n[main menu]\nworlds = no\n").write("scenes/home.txt", flatScene);
        Playing playing(folder.folder);
        playing.run(0.1);
        auto& interface = playing.kernel.get<Interface>();
        CHECK((texts(interface.menu()) == std::vector<std::string>{"New game", "Settings", "Quit"}));
        playing.press("enter");
        playing.run(0.1);
        CHECK(!interface.menu() && playing.kernel.get<MainMenu>().world() == "game");
        playing.kernel.get<MainMenu>().open();
        playing.run(0.1);
        CHECK((texts(interface.menu()) == std::vector<std::string>{"Continue", "New game", "Settings", "Quit"}));
    });

    test("without a main menu, or when trying one scene, a game starts right away", [] {
        TestFolder folder;
        folder.write("game.txt", "title = Plain\nstart = home\n").write("scenes/home.txt", flatScene);
        Playing playing(folder.folder);
        playing.run(0.1);
        CHECK(!playing.kernel.get<MainMenu>().isOpen() && !playing.kernel.get<Interface>().menu());
        CHECK(!playing.say("main menu"));

        TestFolder other;
        addGame(other);
        Kernel kernel;
        addEngineModules(kernel, {.game = other.folder, .window = {.width = 320, .height = 200, .visible = false}, .sound = "silent", .extras = [] { return GameExtras{.start = "flat"}; }, .draws = false});
        kernel.start();
        for (int i = 0; i < 5; ++i) kernel.update(1.0 / 60);
        CHECK(!kernel.get<MainMenu>().isOpen() && kernel.get<Project>().currentScene() == "flat");
        kernel.stop();
    });

    test("mistakes in the main menu are explained", [] {
        const auto problem = [](const std::string& more) {
            TestFolder folder;
            folder.write("game.txt", "title = Wrong\nstart = home\n" + more).write("scenes/home.txt", flatScene);
            try {
                Playing playing(folder.folder);
            } catch (const std::exception& error) {
                return std::string(error.what());
            }
            return std::string();
        };
        const auto says = [&](const std::string& more, const std::string& words) { return problem(more).find(words) != std::string::npos; };
        CHECK(says("[main menu]\nscene = moon\n", "There is no scene named 'moon'"));
        CHECK(says("[main menu]\npicture = sky.png\n", "sky.png"));
        CHECK(says("[main thing]\ntitle = x\n", "[main menu]"));
        CHECK(says("[world choice size]\ntitle = x\n", "This needs choices"));
        CHECK(says("[world choice size]\nchoice 1 = Big: dance\n", "'Big'"));
        CHECK(says("[world choice size]\nchoice 1 = Big\nusual = Small\n", "'usual'"));
    });

    return failures == 0 ? 0 : 1;
}
