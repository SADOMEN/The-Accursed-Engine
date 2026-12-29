// Made by AI
// The console, the times of modules, and packing a game.

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstdlib>

#include "accursed/console/console.hpp"
#include "accursed/game/packing.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/rendering/image_file.hpp"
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

        // With an icon, as a zip, and without the console. The program is this one, because it has to be a real one.
#ifdef _WIN32
        wchar_t self[1000]{};
        GetModuleFileNameW(nullptr, self, 1000);
#else
        const auto self = std::filesystem::read_symlink("/proc/self/exe");
#endif
        const Image dot{2, 1, {255, 0, 0, 255, 0, 0, 255, 255}};
        writeImage(dot, game.folder / "icon.png");
        game.write("game.txt", readTextFile(game.folder / "game.txt", "game.txt") + "[console]\non = yes\n");
        const auto second = packGame(game.folder, self, out.folder / "second", {.icon = game.folder / "icon.png", .zip = true, .console = false});
#ifdef _WIN32
        const HMODULE there = LoadLibraryExW(second.c_str(), nullptr, LOAD_LIBRARY_AS_DATAFILE);
        CHECK(there && FindResourceW(there, MAKEINTRESOURCEW(1), RT_GROUP_ICON) && FindResourceW(there, MAKEINTRESOURCEW(6), RT_ICON));
        const HICON icon = there ? static_cast<HICON>(LoadImageW(there, MAKEINTRESOURCEW(1), IMAGE_ICON, 32, 32, 0)) : nullptr;
        CHECK(icon != nullptr);
        if (icon) DestroyIcon(icon);
        if (there) FreeLibrary(there);
#endif
        const std::string text = readTextFile(out.folder / "second" / "game" / "game.txt", "game.txt");
        CHECK(text.find("[console]\non = no\n") != std::string::npos && text.find("on = yes") == std::string::npos);
        checkGame(out.folder / "second" / "game");
        const auto zip = out.folder / "second.zip";
        CHECK(std::filesystem::exists(zip) && std::filesystem::file_size(zip) > std::filesystem::file_size(second));
        // The system itself can open it.
#ifdef _WIN32
        const std::string command = "%SystemRoot%\\System32\\tar.exe -tf \"" + zip.string() + "\" > \"" + (out.folder / "list.txt").string() + "\"";
        CHECK(std::system(("\"" + command + "\"").c_str()) == 0);
#else
        CHECK(std::system(("unzip -Z \"" + zip.string() + "\" > \"" + (out.folder / "list.txt").string() + "\"").c_str()) == 0);
        CHECK(readTextFile(out.folder / "list.txt", "list").find("-rwxr-xr-x") != std::string::npos);
#endif
        CHECK(readTextFile(out.folder / "list.txt", "list").find("second/game/game.txt") != std::string::npos);
        CHECK(failsWith([&] { zipFolder(out.folder / "second", zip); }, "already a file"));
        CHECK(failsWith([&] { (void)packGame(game.folder, program, game.folder / "out"); }, "outside of the game"));
        CHECK(packedGame(program).empty());

        // A program for Linux has no ending, no libraries of Windows, and its icon next to it. It works from both systems.
        game.write("for linux", "\x7F" "ELF, but not really");
        const auto third = packGame(game.folder, game.folder / "for linux", out.folder / "third", {.icon = game.folder / "icon.png", .zip = true});
        CHECK(third == out.folder / "third" / "My Game" && readImage(out.folder / "third" / "icon.png").width == 128 && !std::filesystem::exists(out.folder / "third" / "msvcp140.dll"));
        CHECK(readTextFile(out.folder / "third.zip", "zip").find(std::string("\x00\x00\xED\x81", 4)) != std::string::npos);
        game.write("scenes/a.txt", "environment = 7D\n");
        CHECK(failsWith([&] { (void)packGame(game.folder, program, out.folder / "other"); }, "7D") && !std::filesystem::exists(out.folder / "other"));
    });

    return failures == 0 ? 0 : 1;
}
