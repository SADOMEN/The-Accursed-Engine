// Made by AI
#pragma once

#include <map>
#include <string>

namespace accursed {

// What is kept in a saved game: groups of names and values, such as values, coins, 3.
// Each part of the game writes and reads a group of its own.
using SaveData = std::map<std::string, std::map<std::string, std::string>>;

// As text, in the same form as the files of a game.
[[nodiscard]] std::string writeSave(const SaveData& data);
[[nodiscard]] SaveData readSave(const std::string& text, const std::string& name);

} // namespace accursed
