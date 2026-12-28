// Made by AI
// The console, the times of modules, and packing a game.

#include "accursed/console/console.hpp"
#include "accursed/game/packing.hpp"
#include "accursed/interface/interface.hpp"
#include "playing.hpp"

using namespace accursed;

namespace {

void type(Playing& playing, const std::string& text) {
    playing.kernel.messages().publish(TextTyped{text});
    playing.press("enter");
}
bool wrote(Playing& playing, const std::string& words) {
    for (const auto& line : playing.kernel.get<Console>().lines()) {
        if (line.find(words) != std::string::npos) return true;
    }
    return false;
}

} // namespace

int main() {
    test("the console does commands, shows values, and keeps keys from the game", [] {
        TestFolder game;
        game.write("game.txt", "[value coins]\n[menu stop]\nkey = p\n").write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        auto& console = playing.kernel.get<Console>();
        playing.press("f1");
        CHECK(console.isOpen());
        type(playing, "add 3 coins");
        type(playing, "coins");
        CHECK(playing.value("coins") == "3" && wrote(playing, "coins = 3"));
        type(playing, "explode");
        CHECK(wrote(playing, "no command 'explode'"));
        type(playing, "help add");
        CHECK(wrote(playing, "add <number> <value>"));
        type(playing, "inspect hero");
        CHECK(wrote(playing, "scenes/a.txt, line ") && wrote(playing, "position = 0.00"));
        type(playing, "inspect");
        type(playing, "modules");
        CHECK(wrote(playing, "2 objects in a") && wrote(playing, "AI_accursed-physics"));
        // The one before the last one again.
        playing.press("up");
        playing.press("up");
        playing.press("up");
        playing.press("up");
        playing.press("up");
        playing.press("enter");
        CHECK(console.lines().back().find("no command 'explode'") != std::string::npos);
        playing.kernel.messages().publish(TextTyped{"add 1 coinss"});
        playing.press("backspace");
        playing.press("enter");
        CHECK(playing.value("coins") == "4");
        playing.kernel.messages().publish(TextTyped{"insp"});
        playing.press("tab");
        playing.kernel.messages().publish(TextTyped{"floor"});
        playing.press("enter");
        CHECK(wrote(playing, "floor   from"));
        // Neither the player nor a menu may listen now.
        playing.key("d", true);
        playing.press("p");
        playing.run(0.5);
        playing.key("d", false);
        CHECK(std::abs(playing.at("hero").x) < 0.01 && !playing.kernel.get<Interface>().menu());
        playing.press("escape");
        CHECK(!console.isOpen());
        playing.key("d", true);
        playing.run(0.5);
        playing.key("d", false);
        CHECK(playing.at("hero").x > 1);
    });

    test("a game can turn the console off", [] {
        TestFolder game;
        game.write("game.txt", "[console]\non = no\n").write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        playing.press("f1");
        CHECK(!playing.kernel.get<Console>().isOpen());
        game.write("game.txt", "[console]\nkey = f3\n");
        Playing other(game.folder);
        other.press("f1");
        CHECK(!other.kernel.get<Console>().isOpen());
        other.press("f3");
        CHECK(other.kernel.get<Console>().isOpen());
    });

    test("the kernel measures its modules", [] {
        TestFolder game;
        game.write("game.txt", "").write("scenes/a.txt", flatScene);
        Playing playing(game.folder);
        playing.say("profile");
        playing.run(1);
        double total = 0;
        for (const auto& one : playing.kernel.times()) total += one.milliseconds;
        CHECK(playing.kernel.times().size() > 20 && total > 0 && total < 1000);
    });

    test("a packed game has everything but the saves, and never writes over anything", [] {
        TestFolder game, out;
        game.write("game.txt", "title = My: Game?\n").write("scenes/a.txt", flatScene).write("saves/one.txt", "").write("mods/x/mod.txt", "").write("program.exe", "not really");
        const auto program = game.folder / "program.exe", to = out.folder / "new";
        const auto made = packGame(game.folder, program, to);
        CHECK(made == to / "My Game.exe" && std::filesystem::exists(made) && packedGame(made) == to / "game");
        CHECK(std::filesystem::exists(to / "game" / "scenes" / "a.txt") && std::filesystem::exists(to / "game" / "mods" / "x" / "mod.txt") && !std::filesystem::exists(to / "game" / "saves"));
        checkGame(packedGame(made));
        CHECK(failsWith([&] { (void)packGame(game.folder, program, to); }, "already something"));
        CHECK(failsWith([&] { (void)packGame(game.folder, program, game.folder / "out"); }, "outside of the game"));
        CHECK(packedGame(program).empty());
        game.write("scenes/a.txt", "environment = 7D\n");
        CHECK(failsWith([&] { (void)packGame(game.folder, program, out.folder / "other"); }, "7D") && !std::filesystem::exists(out.folder / "other"));
    });

    return failures == 0 ? 0 : 1;
}
