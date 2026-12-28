// Made by AI
#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/kernel/part_shelf.hpp"
#include "accursed/project/save_data.hpp"

namespace accursed {

class SaveError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Where saved games are kept. Swap this to keep them somewhere else, such as online.
// write is called in the background. The others wait until that is finished.
class SaveStorage {
public:
    virtual ~SaveStorage() = default;
    virtual void open(const std::filesystem::path& game) = 0; // the game's folder
    virtual void write(const std::string& name, const std::string& text) = 0;
    [[nodiscard]] virtual std::optional<std::string> read(const std::string& name) = 0;
    [[nodiscard]] virtual std::vector<std::string> names() = 0;
    virtual void remove(const std::string& name) = 0;
};
// Text files in the folder "saves" of the game.
[[nodiscard]] std::unique_ptr<SaveStorage> makeFileStorage();

struct SavedGame {
    std::string name, scene;
    std::string when; // such as "2026-12-28 21:30:05"
};

// Sent when a game was saved or opened, or when saving went wrong.
struct GameSaved {
    std::string name;
};
struct GameOpened {
    std::string name;
};
struct SaveFailed {
    std::string name, problem;
};

// The "saves" contract. Games use the commands "save" and "open save", and [saves] in game.txt.
class Saves {
public:
    virtual ~Saves() = default;

    // Names are letters, numbers, spaces, - and _.
    virtual void save(const std::string& name) = 0;
    // Goes on from there at the next update. Throws a SaveError when there is no such game.
    virtual void open(const std::string& name) = 0;
    virtual void remove(const std::string& name) = 0;
    [[nodiscard]] virtual std::vector<SavedGame> list() = 0; // the newest first
    // From now on, 'save' without a name and every autosave go to this one, such as the world that
    // is played. Empty goes back to the usual names.
    virtual void useName(const std::string& name) = 0;
    virtual void holdAutosaves(bool hold) = 0; // such as at a main menu, where nothing is played

    // A game counts the versions of its saves. This changes one of an older version into the next,
    // after the changes from the files under [save upgrade].
    using Upgrade = std::function<void(SaveData&)>;
    virtual void addUpgrade(int from, Upgrade upgrade) = 0;

    // Mods add their own kinds of storage here. "files" is there already.
    [[nodiscard]] virtual PartShelf<SaveStorage>& storages() = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeSaves();

} // namespace accursed
