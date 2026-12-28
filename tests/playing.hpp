// Made by AI
#pragma once

// A small game in a folder of its own, and the whole engine playing it.

#include <cmath>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <string>

#include "accursed/commands/commands.hpp"
#include "accursed/game/engine_modules.hpp"
#include "accursed/input/input.hpp"
#include "accursed/world/world_module.hpp"
#include "check.hpp"

class TestFolder {
public:
    TestFolder() : folder(ownFolder("accursed-game")) { std::filesystem::create_directories(folder); }
    ~TestFolder() {
        std::error_code ignored;
        std::filesystem::remove_all(folder, ignored);
    }
    TestFolder(const TestFolder&) = delete;
    TestFolder& operator=(const TestFolder&) = delete;

    TestFolder& write(const std::string& file, const std::string& text) {
        const auto path = folder / file;
        std::filesystem::create_directories(path.parent_path());
        std::ofstream(path, std::ios::binary) << text;
        // Saving twice in quick succession must still look like two different times.
        std::filesystem::last_write_time(path, std::filesystem::file_time_type::clock::now() + std::chrono::seconds(++saves_));
        return *this;
    }
    std::filesystem::path folder;

private:
    int saves_ = 0;
};

struct Playing {
    accursed::Kernel kernel;
    std::string failed; // the last command that could not be done
    accursed::Subscription failures;

    // more can add modules of its own, before those of the engine. mods come right before the game.
    explicit Playing(const std::filesystem::path& folder, const std::function<void(accursed::Kernel&)>& more = {}, bool draws = false, const std::function<void(accursed::Kernel&)>& mods = {}) {
        using namespace accursed;
        const GameInfo game = readGameInfo(folder);
        if (more) more(kernel);
        addEngineModules(kernel, {.game = folder, .window = {.width = 640, .height = 360, .visible = false}, .sound = "silent", .draws = draws, .mods = mods});
        chooseModules(kernel, game);
        failures = kernel.messages().subscribe<CommandFailed>([this](const CommandFailed& message) { failed = message.text + ": " + message.problem; });
        kernel.start();
    }
    accursed::Project& project() { return kernel.get<accursed::Project>(); }
    accursed::Scene& scene() { return *kernel.get<accursed::World>().findScene(project().currentScene()); }
    accursed::Vec3 at(const std::string& object) { return scene().placement(project().find(object)->id).position; }
    void key(const std::string& name, bool down) { kernel.messages().publish(accursed::KeyChanged{name, down}); }
    void press(const std::string& name) {
        key(name, true);
        run(1.0 / 60);
        key(name, false);
        run(1.0 / 60);
    }
    void run(double seconds) {
        for (int i = 0; i < static_cast<int>(std::lround(seconds * 60)); ++i) kernel.update(1.0 / 60);
    }
    // Does a line of commands as the player.
    bool say(const std::string& line) {
        return kernel.get<accursed::Commands>().run(line, {project().currentScene(), project().player(), 0});
    }
    std::string value(const std::string& name) {
        return kernel.get<accursed::Commands>().read(name, {project().currentScene(), project().player(), 0}).value_or("nothing");
    }
};

inline const std::string flatScene = "environment = 2D\n[object floor]\nposition = 0, -1\nsize = 60, 1\nbody = still\n[object hero]\ncontrols = player\n";
