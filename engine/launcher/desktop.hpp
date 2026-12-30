// Made by AI
#pragma once

// What the launcher asks of the desktop. See windows_desktop.cpp and linux_desktop.cpp.
// All texts are UTF-8.

#include <filesystem>
#include <string>
#include <vector>

#include "accursed/platform/platform.hpp"

// The file of this program.
[[nodiscard]] std::filesystem::path thisProgram();
// Shows a question. What cannot be answered is a no.
[[nodiscard]] bool askYesNo(const std::string& title, const std::string& question);
// Shows a problem, and asks whether to try again.
[[nodiscard]] bool askRetry(const std::string& title, const std::string& problem);
// Starts this program once more, with these words behind its name. False when that does not work.
[[nodiscard]] bool startAnother(const std::vector<std::string>& words);
// The part of the screen that is free for windows, in pixels.
[[nodiscard]] accursed::WindowPlace screenPlace();
// Lets someone choose a game.txt. Empty when they do not.
[[nodiscard]] std::filesystem::path askForGame();
// Starts the program to make games with. False when it is not next to this one.
[[nodiscard]] bool openEngine();
// Gives the window the icon that was packed with the game, if there is one.
void showIcon(const accursed::Platform& platform);

// Everything that main.cpp does.
[[nodiscard]] int launch(const std::vector<std::string>& words);
