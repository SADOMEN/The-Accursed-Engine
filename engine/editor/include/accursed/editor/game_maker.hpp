// Made by AI
#pragma once

// Starts new games and scenes, and sets up a game's main menu, by writing the same text files that
// a person could write. This knows nothing about windows.

#include <filesystem>
#include <string>
#include <vector>

#include "accursed/editor/scene_text.hpp"

namespace accursed {

// The kinds of scenes to start from, such as "3D, with a landscape". To add one, add it in game_maker.cpp.
[[nodiscard]] const std::vector<std::string>& sceneStarts();
// The text for one of them. It uses the blocks and the player that the game has, if any.
[[nodiscard]] std::string newSceneText(std::size_t start, const std::string& gameText);
// Writes scenes/<name>.txt. Fails when there is one with that name, or when the name cannot be used.
void makeScene(const std::filesystem::path& game, const std::string& name, std::size_t start);
// What is wrong with a name for a scene or a game, or nothing.
[[nodiscard]] std::string problemWithName(const std::string& name);

// Makes the folder <where>/<title> with a game in it, and returns that folder.
[[nodiscard]] std::filesystem::path makeGame(const std::filesystem::path& where, const std::string& title, std::size_t start, bool mainMenu);

// The [main menu] of a game.
struct MainMenuSettings {
    bool there = false;
    std::string title, text, picture, scene; // empty for the usual
    bool worlds = true;                      // or one saved game
    std::vector<std::string> types;          // the scenes that a new world can be
    bool autosave = true;
};
[[nodiscard]] MainMenuSettings mainMenuOf(const SceneText& game);
// Keeps everything else, such as the [world choice]s and buttons.
void setMainMenu(SceneText& game, const MainMenuSettings& settings);

} // namespace accursed
