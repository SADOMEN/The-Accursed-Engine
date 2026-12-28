// Shows a 2D, a 2.5D and a 3D scene in a window.
//
//   1, 2, 3      switch between the scenes
//   arrow keys   move the orange player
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
#include "accursed/platform/platform.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/world_module.hpp"

using namespace accursed;

namespace {

constexpr Color orange{0.95f, 0.55f, 0.15f};
constexpr Color grass{0.30f, 0.62f, 0.33f};
constexpr Color stone{0.45f, 0.48f, 0.55f};
constexpr Color hill{0.25f, 0.36f, 0.52f};

// A game is a module too: it says what it needs and the kernel does the rest.
class DemoGame final : public Module {
public:
    ModuleInfo info() const override {
        return {"window-demo", {0, 1}, {}, {{"platform", {1, 0}}, {"world", {1, 0}}, {"rendering", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        platform_ = &kernel.get<Platform>();
        world_ = &kernel.get<World>();
        rendering_ = &kernel.get<Rendering>();
        keys_ = kernel.messages().subscribe<KeyChanged>([this](const KeyChanged& change) { onKey(change); });
        build2D();
        build25D();
        build3D();
        show("2D");
    }

    void update(double seconds) override {
        const double step = 6 * seconds;
        const double across = (held("right") - held("left")) * step;
        const double along = (held("up") - held("down")) * step;
        Scene& scene = *world_->findScene(current_);
        Placement player = scene.placement(players_.at(current_));
        player.position.x += across;
        if (current_ == "2D") player.position.y = std::max(player.position.y + along, 0.0);
        if (current_ == "3D") {
            player.position.z += along;
            player.turn.y += 40 * seconds;
        }
        scene.place(players_.at(current_), player);
        rendering_->lookAt(player.position);
    }

    void stop() noexcept override { keys_.reset(); }

    void show(const std::string& scene) {
        current_ = scene;
        rendering_->show(scene);
        rendering_->lookAt(world_->findScene(scene)->placement(players_.at(scene)).position);
        platform_->setTitle("The Accursed Engine - " + scene + " (press 1, 2 or 3)");
    }

    [[nodiscard]] bool wantsToQuit() const { return quit_; }

private:
    ObjectId box(Scene& scene, Vec3 position, Vec3 size, Color color, int layer = 0) {
        const auto id = scene.add(Placement{position, Turn{}});
        rendering_->setLook(scene.name(), id, Look{color, size, layer});
        return id;
    }

    void build2D() {
        Scene& scene = world_->createScene("2D", {.environment = "2D"});
        players_["2D"] = box(scene, {0, 0, 0}, {1, 1, 1}, orange, 2);
        for (int x = -20; x <= 20; ++x) box(scene, {x * 1.0, -1, 0}, {0.94, 0.94, 1}, grass, 1);
        for (int x = -15; x <= 15; x += 5) box(scene, {x + 0.5, 1.5, 0}, {2, 0.5, 1}, stone, 1);
        for (int x = -18; x <= 18; x += 6) box(scene, {x * 1.0, 0.5, 0}, {4, 2, 1}, hill, 0);
    }

    void build25D() {
        Scene& scene = world_->createScene("2.5D", {.environment = "2.5D"});
        players_["2.5D"] = box(scene, {0, 0, 2}, {1, 1, 1}, orange);
        for (int x = -20; x <= 20; ++x) box(scene, {x * 1.0, -1, 2}, {0.94, 0.94, 3}, grass);
        for (int x = -15; x <= 15; x += 5) box(scene, {x + 0.5, 0, 6}, {1, 3, 1}, stone);
        for (int x = -24; x <= 24; x += 8) box(scene, {x * 1.0, 0, 13}, {5, 5, 3}, hill);
    }

    void build3D() {
        Scene& scene = world_->createScene("3D", {.environment = "3D"});
        players_["3D"] = box(scene, {0, 0, 0}, {1, 1, 1}, orange);
        for (int x = -10; x <= 10; ++x) {
            for (int z = -10; z <= 10; ++z) {
                box(scene, {x * 2.0, -1, z * 2.0}, {1.9, 0.9, 1.9}, (x + z) % 2 == 0 ? grass : stone);
            }
        }
        for (int i = 0; i < 6; ++i) box(scene, {i * 4.0 - 10, 0.5 + i * 0.4, 6}, {1, 2 + i * 0.8, 1}, hill);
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
    Rendering* rendering_ = nullptr;
    Subscription keys_;
    std::set<std::string> held_;
    std::map<std::string, ObjectId> players_;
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
