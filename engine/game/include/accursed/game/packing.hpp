// Made by AI
#pragma once

#include <filesystem>

namespace accursed {

// Makes a folder that can be given to players: the program under the name of the game, and the
// game's files next to it, in a folder named game. Saved games stay behind.
// It looks for mistakes first. Returns the new program. Throws a ProjectError, also when there is
// already something in the folder, so nothing is ever written over.
std::filesystem::path packGame(const std::filesystem::path& game, const std::filesystem::path& program, const std::filesystem::path& to);

// The game that was packed with a program, or empty.
[[nodiscard]] std::filesystem::path packedGame(const std::filesystem::path& program);

} // namespace accursed
