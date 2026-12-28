// Made by AI
#pragma once

// Tries a game inside the editor: a test world with everything in it, or one of
// the game's own scenes, really running. This knows nothing about the editor's
// buttons. What is in the test world is decided in test_world.cpp.

#include <filesystem>
#include <functional>
#include <map>
#include <memory>
#include <string>

#include "accursed/audio/audio.hpp"
#include "accursed/captions/captions.hpp"
#include "accursed/controls/player_settings.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

struct TestWorld {
    bool flat = false;  // 2D instead of 3D
    bool night = false; // with colored lights
};

// The name of the sound that a small box near the player makes there, for testing how far sounds reach.
inline constexpr const char* testSound = "test sound";

// The text of a scene with every block, character, animation and item of a game,
// and things to push, climb and pick up. open is the model being worked on, such
// as player/hero, or empty. It gets the best place, and a player model is played.
// extras has models that are not saved.
[[nodiscard]] std::string testWorldText(const std::filesystem::path& game, const TestWorld& world, const std::string& open = "", const GameExtras& extras = {});

class TestView {
public:
    // Opens in another window, such as the editor's. Fails when the game has a mistake.
    TestView(const std::filesystem::path& game, void* inside, std::function<GameExtras()> extras, bool visible = true, bool captions = true,
             std::filesystem::path playerSettings = {});
    ~TestView();
    TestView(const TestView&) = delete;
    TestView& operator=(const TestView&) = delete;

    void update();
    void update(double seconds);
    [[nodiscard]] bool finished() const { return finished_; } // Escape was pressed

    // Turns the camera around the player, in degrees, and moves it: below 1 is nearer.
    void turnCamera(double across, double down);
    void zoomCamera(double times);

    // Draws a ring as wide as a sound can be heard, around everything that makes it. Empty for none.
    void showRange(const std::string& sound);

    [[nodiscard]] Audio& audio() { return kernel_.get<Audio>(); }
    [[nodiscard]] Captions& captions() { return kernel_.get<Captions>(); }
    [[nodiscard]] ControlsMenu& controls() { return kernel_.get<ControlsMenu>(); }
    [[nodiscard]] void* nativeWindow() const { return kernel_.get<Platform>().nativeWindow(); }
    [[nodiscard]] const Project& project() const { return kernel_.get<Project>(); }
    [[nodiscard]] Kernel& kernel() { return kernel_; }

    struct Turned {
        double across = 0, down = 0, zoom = 1;
    };

private:
    struct Ring {
        ObjectId mark = 0;   // the ring itself
        double volume = -1;  // that it was made for
        double left = 0;     // seconds until it goes away
    };
    void useCamera();
    void showRings(double seconds);

    Kernel kernel_;
    std::shared_ptr<Turned> turned_ = std::make_shared<Turned>();
    std::map<std::string, std::string> environments_; // of each scene
    std::map<std::string, bool> held_;
    PlayerSettings settings_;
    std::filesystem::path settingsFile_; // or empty to neither use nor save them
    Subscription quits_;
    std::string range_;
    std::map<ObjectId, Ring> rings_; // by what makes the sound
    bool finished_ = false, own_ = false, dragging_ = false;
    int x_ = 0, y_ = 0;
    double before_ = 0;
    Subscription scenes_, keys_, buttons_, moves_, wheel_; // these stop before the kernel does
};

} // namespace accursed