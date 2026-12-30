// Made by AI
#pragma once

#include <filesystem>
#include <map>
#include <string>
#include <vector>

#include "accursed/controls/controls.hpp"
#include "accursed/input/input.hpp"

namespace accursed {

// What a player chose, for every game, kept in a small text file.
struct PlayerSettings {
    bool captions = true;
    bool fullScreen = false;
    std::map<std::string, std::vector<std::string>> keys; // by action, only the ones they changed
    std::vector<std::string> keyboards;                   // in the order of their numbers

    bool operator==(const PlayerSettings&) const = default;
};

// The usual settings when there is no such file. Lines with mistakes are left out.
[[nodiscard]] PlayerSettings loadPlayerSettings(const std::filesystem::path& file);
void savePlayerSettings(const PlayerSettings& settings, const std::filesystem::path& file);

// Gives the player's keys to a game that just started. The first time, the only keyboard becomes
// number 1, and when there are more, the player is asked for their default one.
void useSettings(const PlayerSettings& settings, Input& input, ControlsMenu& menu, const Platform& platform);

} // namespace accursed