// Made by AI
#include "accursed/game/packing.hpp"

#include <windows.h>

#include <string>
#include <vector>

#include "accursed/game/engine_modules.hpp"
#include "accursed/project/game_files.hpp"

namespace accursed {

namespace {

namespace fs = std::filesystem;

// A name that Windows accepts for a file.
std::string fileName(const std::string& title) {
    std::string name;
    for (const char c : title) {
        if (static_cast<unsigned char>(c) >= 32 && std::string("<>:\"/\\|?*").find(c) == std::string::npos) name += c;
    }
    while (!name.empty() && (name.back() == '.' || name.back() == ' ')) name.pop_back();
    return name.empty() ? "game" : name;
}

// The part of Visual C++ that the program uses, which not every computer has.
std::vector<fs::path> libraries() {
    std::vector<fs::path> all;
    for (const wchar_t* name : {L"vcruntime140.dll", L"vcruntime140_1.dll", L"msvcp140.dll", L"msvcp140_atomic_wait.dll"}) {
        const HMODULE library = GetModuleHandleW(name);
        std::vector<wchar_t> file(32768);
        if (library && GetModuleFileNameW(library, file.data(), static_cast<DWORD>(file.size())) > 0) all.emplace_back(file.data());
    }
    return all;
}

} // namespace

fs::path packGame(const fs::path& game, const fs::path& program, const fs::path& to) {
    checkGame(game);
    std::error_code none;
    if (fs::exists(to, none) && (!fs::is_directory(to, none) || !fs::is_empty(to, none))) throw ProjectError("There is already something in " + toText(to) + ". Choose a new folder");
    // Otherwise it would copy itself again and again.
    const fs::path inside = fs::weakly_canonical(to).lexically_relative(fs::weakly_canonical(game));
    if (!inside.empty() && *inside.begin() != "..") throw ProjectError("Choose a folder outside of the game itself");
    try {
        fs::create_directories(to / "game");
        for (const auto& entry : fs::directory_iterator(game)) {
            const std::string name = toText(entry.path().filename());
            if (name == "saves" || name.starts_with(".")) continue;
            fs::copy(entry.path(), to / "game" / entry.path().filename(), fs::copy_options::recursive);
        }
        const fs::path made = to / toPath(fileName(readGameInfo(game).title) + ".exe");
        fs::copy_file(program, made);
        for (const auto& library : libraries()) fs::copy_file(library, to / library.filename());
        return made;
    } catch (const fs::filesystem_error& error) {
        throw ProjectError(std::string("The game could not be copied: ") + error.what());
    }
}

fs::path packedGame(const fs::path& program) {
    const fs::path game = program.parent_path() / "game";
    std::error_code none;
    return fs::is_regular_file(game / "game.txt", none) ? game : fs::path();
}

} // namespace accursed
