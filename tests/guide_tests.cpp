// Made by AI
// The book in the game: goals, and pages about everything.

#include "accursed/commands/commands.hpp"
#include "accursed/guide/guide.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/project/project.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

const std::string rules =
    "start = a\n[value wood]\n[value bench]\n[value prize]\n[value depth]\n"
    "[guide]\ntitle = The book\nbegins with = wood\n[chapter days]\ntitle = First days\n[chapter deep]\n"
    "[goal wood]\nchapter = days\ntitle = Collect wood\ntext = Hit a tree | + It falls\ndone when = wood >= 4\ngives = add 2 prize\n"
    "[goal bench]\nchapter = days\nafter = wood\ndone when = bench > 0\n[goal talk]\nchapter = days\n"
    "[goal core]\nchapter = deep\ndone when = depth > 10\n"
    "[page wolf]\ntitle = Wolf\ntab = Creatures\nin = Forest / Hunters\ntext = It bites. | # Taming | + Meat | = | - Teeth\n[page bear]\ntab = Creatures\nin = Forest\ntext = Large\n";

TestFolder& write(TestFolder& files, const std::string& more = "") { return files.write("game.txt", rules + more).write("scenes/a.txt", "environment = 3D\n[object hero]\ncontrols = player\nposition = 0, 0, 0\nbody = moving\n"); }
Guide& guide(Playing& game) { return game.kernel.get<Guide>(); }
std::string problemWith(const std::string& more) {
    TestFolder files;
    write(files, more);
    try {
        Playing game(files.folder);
    } catch (const std::exception& error) {
        return error.what();
    }
    return "";
}

} // namespace

int main() {
    test("goals are done by themselves, give something once, and the next one is followed", [] {
        TestFolder files;
        write(files);
        Playing game(files.folder);
        game.run(2.5);
        CHECK(guide(game).followed() == "wood" && game.kernel.get<Commands>().fill("{goal}, {goals done} of {goals}", {}) == "Collect wood, 0 of 4");
        CHECK(!guide(game).goals()[1].open && guide(game).goals()[3].chapter == "deep");
        game.say("add 4 wood");
        game.run(1.5);
        CHECK(guide(game).goals()[0].done && guide(game).goals()[1].open && guide(game).followed() == "bench" && game.value("prize") == "2");
        CHECK(game.kernel.get<Interface>().said() == "Goal reached: Collect wood");
        game.say("set wood to 0");
        game.run(1.5);
        CHECK(guide(game).goals()[0].done && game.value("prize") == "2");
        game.say("add 1 bench");
        game.run(1.5);
        CHECK(guide(game).followed() == "talk" && game.value("reached talk") == "no");
        CHECK(game.say("reach goal talk"));
        CHECK(guide(game).followed() == "core" && game.value("reached talk") == "yes");
        CHECK(!game.say("reach goal moon") || !game.failed.empty());
    });

    test("what is done stays done in a saved world, and an older world catches up with one line", [] {
        TestFolder files;
        write(files);
        SaveData saved;
        {
            Playing game(files.folder);
            game.run(2);
            game.say("add 4 wood");
            game.run(1.5);
            game.say("set wood to 0");
            guide(game).follow("core");
            saved = game.project().save();
        }
        {
            Playing game(files.folder);
            game.project().restore(saved);
            game.run(2);
            CHECK(guide(game).goals()[0].done && guide(game).followed() == "core" && game.value("prize") == "2");
        }
        saved.erase("guide");
        saved["values"]["wood"] = "9";
        saved["values"]["bench"] = "1";
        Playing game(files.folder);
        game.project().restore(saved);
        game.run(1.5);
        CHECK(guide(game).goals()[0].done && guide(game).goals()[1].done);
        CHECK(game.kernel.get<Interface>().said() == "2 goals in your guide are done already");
    });

    test("the book has chapters, categories and pages, and long pages move", [] {
        TestFolder files;
        std::string longPage = "[page zebra]\ntab = Long\ntext = Line 1";
        for (int i = 2; i <= 60; ++i) longPage += " | Line " + std::to_string(i);
        write(files, longPage + "\n");
        Playing game(files.folder);
        game.run(0.1);
        CHECK(game.say("guide"));
        Interface& menus = game.kernel.get<Interface>();
        game.run(0.1);
        CHECK(menus.menu() && menus.menu()->title == "The book" && menus.menu()->tabs == std::vector<std::string>({"Goals", "Creatures", "Long"}));
        menus.choose();
        CHECK(menus.path() == std::vector<std::string>{"First days  0/3"});
        CHECK(menus.menu()->choices[0].value() == "Followed" && menus.menu()->choices[1].dim && menus.menu()->choices[0].details()[2].look == MenuDetail::Look::good);
        menus.choose();
        CHECK(guide(game).followed().empty() && menus.menu());
        menus.openTab(1);
        menus.choose();
        menus.choose();
        CHECK(menus.path() == std::vector<std::string>({"Forest", "Hunters"}));
        const auto lines = menus.menu()->choices[0].details();
        CHECK(lines.size() == 6 && lines[2].look == MenuDetail::Look::title && lines[2].text == "Taming" && lines[4].text.empty() && lines[5].look == MenuDetail::Look::bad);
        menus.openTab(2);
        game.run(0.1);
        game.press("page down");
        game.press("page up");
        CHECK(menus.menu() && menus.menu()->tab == 2);
    });

    test("mistakes in the files are found", [] {
        CHECK(problemWith("").empty());
        CHECK(problemWith("[goal x]\nchapter = moon\n").find("There is no [chapter moon]") != std::string::npos);
        CHECK(problemWith("[goal x]\nchapter = days\nafter = y\n").find("There is no [goal y]") != std::string::npos);
        CHECK(problemWith("[goal x]\nchapter = days\ngives = dance wildly\n").find("dance") != std::string::npos);
        CHECK(problemWith("[page x]\n").find("needs a 'text'") != std::string::npos);
    });

    return failures == 0 ? 0 : 1;
}
