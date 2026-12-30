// Made by AI
#pragma once

// How a module adds something of its own to games made of text files: new [sections], new
// settings for objects, and things that happen while a scene runs. Everything the engine itself
// adds, such as values, menus and particles, uses this too.

#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/project/game_files.hpp"
#include "accursed/project/save_data.hpp"

namespace accursed {

class Project;

// One object of the running scene. The copies of an object each have a name of their own.
struct PlacedObject {
    ObjectId id = 0;
    std::string name;       // such as "coins", and then "coins 2" for its next copy
    std::shared_ptr<const ObjectData> data;
};

struct RunningScene {
    std::string name;
    const SceneData* data = nullptr;
    std::vector<PlacedObject> objects;
};

class GamePart {
public:
    virtual ~GamePart() = default;

    // The names this part takes care of. A file with a name that nobody knows is a mistake.
    [[nodiscard]] virtual std::vector<std::string> sections() const { return {}; }       // [value coins] is "value"
    [[nodiscard]] virtual std::vector<std::string> objectSettings() const { return {}; } // of an [object]
    [[nodiscard]] virtual std::vector<std::string> sceneSettings() const { return {}; }  // at the top of a scene

    // Each time the game's files are read. Throw a ProjectError for a mistake in them. The game
    // is then loaded again as it was before, so nothing needs to be put back.
    virtual void load(const GameData& /*game*/) {}
    // When every part has loaded, for checks that need the others, such as commands.
    virtual void check(const GameData& /*game*/) {}

    // A scene has just been built.
    virtual void enter(Project& /*project*/, const RunningScene& /*scene*/) {}
    // An object was added while the scene runs.
    virtual void added(const PlacedObject& /*object*/) {}
    // An object that was added while the scene runs has been gone for a few seconds, and is forgotten.
    virtual void removed(const PlacedObject& /*object*/) {}
    // The scene is about to go away.
    virtual void leave() {}
    // Every frame, also while the game is paused. It is not named update, because a module that is
    // a part as well already has one of those.
    virtual void tick(double /*seconds*/) {}

    // Whether the player can build this block here. It has to go on the block below. Say why, when it is false.
    [[nodiscard]] virtual bool canBuild(const BlockPlace& /*at*/, const std::string& /*block*/) { return true; }

    // Sections that this part can change in load while the world stays, so that a change in the scene
    // editor is quick.
    [[nodiscard]] virtual std::vector<std::string> quickSections() const { return {}; }
    // Whether this changes how a scene looks. Only these parts also work in the scene editor.
    [[nodiscard]] virtual bool shows() const { return false; }

    // For saved games. restore is called right after enter.
    virtual void save(SaveData& /*to*/) const {}
    virtual void restore(const SaveData& /*from*/) {}
};

// The "game parts" contract. Add your part in your module's start(). It has to live until stop().
class GameParts {
public:
    virtual ~GameParts() = default;
    virtual void add(GamePart& part) = 0;
    virtual void remove(GamePart& part) = 0;
    [[nodiscard]] virtual const std::vector<GamePart*>& all() const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeGameParts();

// ---- For writing parts ----
// The settings that a part takes care of, from an object, as if they were a section of their own.
[[nodiscard]] Section othersOf(const ObjectData& object);
[[nodiscard]] Section othersOf(const SceneData& scene);

} // namespace accursed
