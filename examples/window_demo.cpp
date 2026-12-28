// Made by AI
// Shows a 2D, a 2.5D and a 3D scene in a window.
//
//   1, 2, 3      switch between the scenes
//   arrow keys   move the orange player, and push the yellow crates
//   escape       quit
//
// Run it with "--pictures <folder>" to save a picture of each scene instead.

#include <algorithm>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <memory>
#include <set>
#include <string>

#include "accursed/kernel/kernel.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/world_module.hpp"

using namespace accursed;

namespace {

constexpr Color orange{0.95f, 0.55f, 0.15f};
constexpr Color grass{0.30f, 0.62f, 0.33f};
constexpr Color stone{0.45f, 0.48f, 0.55f};
constexpr Color crate{0.90f, 0.80f, 0.35f};
constexpr Color hill{0.25f, 0.36f, 0.52f};

// A game is a module too: it says what it needs and the kernel does the rest.
class DemoGame final : public Module {
public:
    ModuleInfo info() const override {
        return {"window-demo", {0, 1}, {}, {{"platform", {1, 0}}, {"world", {1, 0}}, {"physics", {1, 0}}, {"rendering", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        platform_ = &kernel.get<Platform>();
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        rendering_ = &kernel.get<Rendering>();
        keys_ = kernel.messages().subscribe<KeyChanged>([this](const KeyChanged& change) { onKey(change); });
        build2D();
        build25D();
        build3D();
        show("2D");
    }

    void update(double) override {
        constexpr double walking = 6, jumping = 11;
        const ObjectId player = players_.at(current_);
        Vec3 velocity = physics_->body(current_, player).velocity;
        velocity.x = walking * (held("right") - held("left"));
        if (current_ == "3D") velocity.z = walking * (held("up") - held("down"));
        if (held("space") && physics_->onGround(current_, player)) velocity.y = jumping;
        physics_->setVelocity(current_, player, velocity);

        // Only the scene on screen moves. Fallen players start again.
        Scene& scene = *world_->findScene(current_);
        if (scene.placement(player).position.y < -15) {
            scene.place(player, Placement{starts_.at(current_), Turn{}});
            physics_->setVelocity(current_, player, Vec3{});
        }
        rendering_->lookAt(scene.placement(player).position);
    }
    void stop() noexcept override { keys_.reset(); }

    void show(const std::string& scene) {
        for (const auto& [name, id] : players_) physics_->setPaused(name, name != scene);
        current_ = scene;
        rendering_->show(scene);
        rendering_->lookAt(world_->findScene(scene)->placement(players_.at(scene)).position);
        platform_->setTitle("The Accursed Engine - " + scene + " (press 1, 2 or 3)");
    }

    [[nodiscard]] bool wantsToQuit() const { return quit_; }

private:
    // Something to look at that nothing bumps into.
    ObjectId box(Scene& scene, Vec3 position, Vec3 size, Color color, int layer = 0) {
        const auto id = scene.add(Placement{position, Turn{}});
        rendering_->setLook(scene.name(), id, Look{color, size, layer});
        return id;
    }

    // Something solid. It is drawn slightly smaller than it is, so each tile can be seen.
    ObjectId solid(Scene& scene, Vec3 position, Vec3 size, Color color, BodyKind kind = BodyKind::still) {
        const Vec3 drawn{size.x - 0.06, size.y - 0.06, size.z - 0.06};
        const auto id = box(scene, position, drawn, color, kind == BodyKind::moving ? 2 : 1);
        physics_->setBody(scene.name(), id, Body{.kind = kind, .size = size});
        return id;
    }

    void player(Scene& scene, Vec3 position) {
        starts_[scene.name()] = position;
        players_[scene.name()] = solid(scene, position, {1, 1, 1}, orange, BodyKind::moving);
    }

    void build2D() {
        Scene& scene = world_->createScene("2D", {.environment = "2D"});
        player(scene, {0, 0, 0});
        for (int x = -20; x <= 20; ++x) solid(scene, {x * 1.0, -1, 0}, {1, 1, 1}, grass);
        for (int x = -15; x <= 15; x += 5) solid(scene, {x + 0.5, 1.5, 0}, {2, 0.5, 1}, stone);
        for (int x = -18; x <= 18; x += 6) box(scene, {x * 1.0, 0.5, 0}, {4, 2, 1}, hill);
        for (const double x : {3.0, -4.0}) solid(scene, {x, 0, 0}, {1, 1, 1}, crate, BodyKind::moving);
    }

    void build25D() {
        Scene& scene = world_->createScene("2.5D", {.environment = "2.5D"});
        player(scene, {0, 0, 2});
        for (int x = -20; x <= 20; ++x) solid(scene, {x * 1.0, -1, 2}, {1, 1, 3}, grass);
        for (int x = -15; x <= 15; x += 5) box(scene, {x + 0.5, 0, 6}, {1, 3, 1}, stone);
        for (int x = -24; x <= 24; x += 8) box(scene, {x * 1.0, 0, 13}, {5, 5, 3}, hill);
        for (const double x : {3.0, -4.0}) solid(scene, {x, 0, 2}, {1, 1, 1}, crate, BodyKind::moving);
    }

    void build3D() {
        Scene& scene = world_->createScene("3D", {.environment = "3D"});
        player(scene, {0, 0, 0});
        for (int x = -10; x <= 10; ++x) {
            for (int z = -10; z <= 10; ++z) {
                solid(scene, {x * 2.0, -1, z * 2.0}, {2, 1, 2}, (x + z) % 2 == 0 ? grass : stone);
            }
        }
        for (int i = 0; i < 6; ++i) solid(scene, {i * 4.0 - 10, 0.5 + i * 0.4, 6}, {1, 2 + i * 0.8, 1}, hill);
        for (const double x : {3.0, -4.0}) solid(scene, {x, 0, 2}, {1, 1, 1}, crate, BodyKind::moving);
    }
    void onKey(const KeyChanged& change) {
        if (change.down) held_.insert(change.key);
        else held_.erase(change.key);
        if (!change.down) return;
        if (change.key == "1") show("2D");
        if (change.key == "2") show("2.5D");
        if (change.key == "3") show("3D");
        if (change.key == "escape") quit_ = true;
    }

    [[nodiscard]] int held(const char* key) const { return held_.contains(key) ? 1 : 0; }

    Platform* platform_ = nullptr;
    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Rendering* rendering_ = nullptr;
    Subscription keys_;
    std::set<std::string> held_;
    std::map<std::string, ObjectId> players_;
    std::map<std::string, Vec3> starts_;
    std::string current_;
    bool quit_ = false;
};

// BMP, because it is the simplest picture file to write.
void savePicture(const Image& image, const std::filesystem::path& path) {
    std::ofstream file(path, std::ios::binary);
    const auto number = [&](std::uint32_t value, int bytes) {
        for (int i = 0; i < bytes; ++i) file.put(static_cast<char>((value >> (8 * i)) & 0xFF));
    };
    const auto bytes = static_cast<std::uint32_t>(image.pixels.size());
    file << "BM";
    for (const std::uint32_t value : {54 + bytes, 0u, 54u, 40u, static_cast<std::uint32_t>(image.width),
                                      static_cast<std::uint32_t>(-image.height)}) number(value, 4);
    number(1, 2);
    number(32, 2);
    for (const std::uint32_t value : {0u, bytes, 0u, 0u, 0u, 0u}) number(value, 4);
    for (std::size_t i = 0; i < image.pixels.size(); i += 4) {
        for (const std::size_t part : {2, 1, 0, 3}) file.put(static_cast<char>(image.pixels[i + part]));
    }
    if (!file) throw std::runtime_error("Could not save " + path.string());
}

} // namespace

int main(int count, char** arguments) {
    try {
        const bool pictures = count == 3 && std::string(arguments[1]) == "--pictures";

        Kernel kernel;
        kernel.add(makeWindowsPlatform({.visible = !pictures}));
        kernel.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
        kernel.add(makePhysics());
        kernel.add(makeRendering());
        auto added = std::make_unique<DemoGame>();
        DemoGame& game = *added;
        kernel.add(std::move(added));
        kernel.start();

        if (pictures) {
            for (const std::string scene : {"2D", "2.5D", "3D"}) {
                game.show(scene);
                savePicture(kernel.get<Rendering>().capture(), std::filesystem::path(arguments[2]) / (scene + ".bmp"));
            }
            return 0;
        }

        const auto& platform = kernel.get<Platform>();
        double before = platform.secondsSinceStart();
        while (!platform.closeRequested() && !game.wantsToQuit()) {
            const double now = platform.secondsSinceStart();
            // After a pause, such as dragging the window, carry on without a jump.
            kernel.update(std::min(now - before, 0.1));
            before = now;
        }
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "Error: " << error.what() << "\n";
        return 1;
    }
}
