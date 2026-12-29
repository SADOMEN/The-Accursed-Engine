// Made by AI
#pragma once

#include <filesystem>

namespace accursed {

// Makes a folder that can be given to players: the program under the name of the game, and the
// game's files next to it, in a folder named game. Saved games stay behind.
// The program can be the one for Windows or the one for Linux. That is seen from the file itself.
// It looks for mistakes first. Returns the new program. Throws a ProjectError, also when there is
// already something in the folder, so nothing is ever written over.
struct PackOptions {
    std::filesystem::path icon = {}; // a picture for the program and its window, or empty
    bool zip = false;                // also makes <to>.zip, one file to upload or send
    bool console = true;             // whether players can open the console, which can also cheat
};
std::filesystem::path packGame(const std::filesystem::path& game, const std::filesystem::path& program, const std::filesystem::path& to, const PackOptions& options = {});

// Puts everything in a folder in one zip file, with the folder itself in it as well. Programs for Linux
// can be started from there, which Windows cannot remember about files in a folder.
void zipFolder(const std::filesystem::path& folder, const std::filesystem::path& zip);
// Gives a program for Windows another icon. The picture can have any size.
void setIcon(const std::filesystem::path& program, const std::filesystem::path& picture);

// The game that was packed with a program, or empty.
[[nodiscard]] std::filesystem::path packedGame(const std::filesystem::path& program);

} // namespace accursed
