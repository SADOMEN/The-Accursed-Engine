// Made by AI
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/project/game_files.hpp"
#include "accursed/project/game_part.hpp"
#include "accursed/project/save_data.hpp"

namespace accursed {

// Sent when a scene has been built, also when it starts again.
struct SceneEntered {
    std::string scene;
};

// The "project" contract: plays a game made of text files.
class Project {
public:
    virtual ~Project() = default;

    [[nodiscard]] virtual const std::string& currentScene() const = 0;
    // Starts a scene, at the next update.
    virtual void goTo(const std::string& scene) = 0;
    // The mistake in the latest saved files, or empty. The last good version keeps playing.
    [[nodiscard]] virtual const std::string& problem() const = 0;

    // Everything from the game's files.
    [[nodiscard]] virtual const GameData& game() const = 0;
    // The objects of the current scene, and one of them by name. Null when it is not there now.
    [[nodiscard]] virtual const std::vector<PlacedObject>& objects() const = 0;
    [[nodiscard]] virtual const PlacedObject* find(const std::string& name) const = 0;
    [[nodiscard]] virtual ObjectId player() const = 0; // the first one, or 0

    // Adds one more of an [object] of this scene, also one with 'starts = no'. Without a place, it
    // goes where the file says.
    virtual ObjectId make(const std::string& name, const Vec3* at = nullptr) = 0;

    // ---- For playing together ----
    // Something that looks like the player and does nothing by itself. 0 when there is no player.
    virtual ObjectId makeFigure(const Vec3& at) = 0;
    // Objects that NPCs notice as if they were players too.
    virtual void setOthers(std::vector<ObjectId> objects) = 0;
    // While this is on NPCs do nothing by themselves, because another computer moves them.
    virtual void setGuided(bool guided) = 0;

    // While this is on nothing moves and players cannot do anything, such as behind a menu.
    virtual void pause(bool paused) = 0;
    [[nodiscard]] virtual bool paused() const = 0;

    // The whole game as it is now, and back to it at the next update.
    [[nodiscard]] virtual SaveData save() const = 0;
    virtual void restore(SaveData data) = 0;
};

// The Project module that comes with the engine. It reloads the game whenever
// one of its files is saved. Extras, if any, are asked for each time it loads.
[[nodiscard]] std::unique_ptr<Module> makeProject(std::filesystem::path folder, std::function<GameExtras()> extras = {});

} // namespace accursed
