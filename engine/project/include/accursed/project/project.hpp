#pragma once

#include <filesystem>
#include <functional>
#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/project/game_files.hpp"

namespace accursed {

// The "project" contract: plays a game made of text files.
class Project {
public:
    virtual ~Project() = default;

    [[nodiscard]] virtual const std::string& currentScene() const = 0;
    // Starts a scene from the beginning, at the next update.
    virtual void goTo(const std::string& scene) = 0;
    // The mistake in the latest saved files, or empty. The last good version keeps playing.
    [[nodiscard]] virtual const std::string& problem() const = 0;
};

// The Project module that comes with the engine. It reloads the game whenever
// one of its files is saved. Extras, if any, are asked for each time it loads.
[[nodiscard]] std::unique_ptr<Module> makeProject(std::filesystem::path folder, std::function<GameExtras()> extras = {});

} // namespace accursed
