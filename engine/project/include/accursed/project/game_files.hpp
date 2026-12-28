#pragma once

#include <array>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

#include "accursed/physics/physics.hpp"
#include "accursed/project/text_file.hpp"
#include "accursed/rendering/rendering.hpp"

namespace accursed {

// What happens when a player touches an object.
struct TouchAction {
    enum class Kind { nothing, disappear, restart, goTo } kind = Kind::nothing;
    std::string scene; // for goTo
};

// One [object] in a scene file.
struct ObjectData {
    std::string name;
    std::string file;
    int line = 0;
    Placement placement;
    std::optional<Look> look; // empty when it is invisible
    std::optional<Body> body; // empty when nothing bumps into it
    std::array<int, 3> copies{1, 1, 1};
    Vec3 spacing{1, 1, 1};
    TouchAction touched;
    bool player = false;
    double speed = 6, jump = 11; // for players
};

// One file in the scenes folder.
struct SceneData {
    std::string name;
    std::string file;
    EnvironmentChoice environment;
    std::string camera; // empty means the environment's own
    Color background{0.09f, 0.10f, 0.14f};
    std::optional<Vec3> gravity;
    Vec3 lookAt;            // only used when there is no player
    double fallLimit = -30; // players below this start again
    std::vector<ObjectData> objects;
};

// Everything in a game's folder.
struct GameData {
    std::string title;
    std::string start; // the first scene
    int width = 1280, height = 720;
    std::map<std::string, std::string> modules; // contract to module name
    std::map<std::string, SceneData> scenes;
};

// Reads game.txt and every .txt file in the scenes folder.
[[nodiscard]] GameData loadGame(const std::filesystem::path& folder);

// When each of the game's files was last saved, to notice changes.
using SaveTimes = std::map<std::filesystem::path, std::filesystem::file_time_type>;
[[nodiscard]] SaveTimes saveTimes(const std::filesystem::path& folder);

} // namespace accursed
