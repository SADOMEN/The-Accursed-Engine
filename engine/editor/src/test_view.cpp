#include "accursed/editor/test_view.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "accursed/animation/animation.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/rigging/rigging.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

namespace {

using namespace geometry;

constexpr double turnSpeed = 90;       // degrees per second, with Q and E
constexpr double degreesPerPixel = 0.4; // with the middle mouse button

// One of the engine's own cameras, turned around the player and moved nearer or further away.
class TestCamera final : public Camera {
public:
    TestCamera(std::unique_ptr<Camera> usual, std::shared_ptr<const TestView::Turned> turned) : usual_(std::move(usual)), turned_(std::move(turned)) {}

    CameraView look(Vec3 focus) const override {
        CameraView view = usual_->look(focus);
        if (view.heightShown > 0) {
            view.heightShown *= turned_->zoom;
            return view;
        }
        const Vec3 offset = minus(view.eye, focus);
        const double distance = std::sqrt(dot(offset, offset)) * turned_->zoom;
        const double down = std::clamp(std::asin(-view.forward.y) + turned_->down * std::numbers::pi / 180, 0.05, 1.5);
        const double across = std::atan2(view.forward.x, view.forward.z) + turned_->across * std::numbers::pi / 180;
        view.forward = {std::sin(across) * std::cos(down), -std::sin(down), std::cos(across) * std::cos(down)};
        view.right = {std::cos(across), 0, -std::sin(across)};
        view.up = {std::sin(across) * std::sin(down), std::cos(down), std::cos(across) * std::sin(down)};
        view.eye = minus(focus, times(view.forward, distance));
        return view;
    }

private:
    std::unique_ptr<Camera> usual_;
    std::shared_ptr<const TestView::Turned> turned_;
};

} // namespace

TestView::TestView(const std::filesystem::path& game, void* inside, std::function<GameExtras()> extras, bool visible) {
    const GameData data = loadGame(game, extras ? extras() : GameExtras{});
    // The same modules as in engine/launcher/main.cpp.
    kernel_.add(makeWindowsPlatform({.title = data.title, .width = 400, .height = 300, .visible = visible, .inside = inside}));
    kernel_.add(std::make_unique<WorldModule>(EnvironmentChoice{.environment = "3D"}));
    kernel_.add(makePhysics());
    kernel_.add(makeRendering());
    kernel_.add(makeRigging());
    kernel_.add(makeAnimation());
    kernel_.add(makeBlocks());
    kernel_.add(makeProject(game, std::move(extras)));
    for (const auto& [contract, module] : data.modules) kernel_.choose(contract, module);

    scenes_ = kernel_.messages().subscribe<SceneCreated>([this](const SceneCreated& made) {
        environments_[made.scene] = made.environment;
        own_ = false; // a scene starts with its usual camera
    });
    keys_ = kernel_.messages().subscribe<KeyChanged>([this](const KeyChanged& change) {
        held_[change.key] = change.down;
        if (change.down && change.key == "escape") finished_ = true;
    });
    buttons_ = kernel_.messages().subscribe<MouseButtonChanged>([this](const MouseButtonChanged& change) {
        if (change.button == MouseButton::middle) dragging_ = change.down;
        x_ = change.x;
        y_ = change.y;
    });
    moves_ = kernel_.messages().subscribe<MouseMoved>([this](const MouseMoved& moved) {
        if (dragging_) turnCamera((moved.x - x_) * degreesPerPixel, (moved.y - y_) * degreesPerPixel);
        x_ = moved.x;
        y_ = moved.y;
    });
    wheel_ = kernel_.messages().subscribe<MouseWheelTurned>([this](const MouseWheelTurned& wheel) { zoomCamera(std::pow(0.88, wheel.steps)); });

    kernel_.start();
    auto& cameras = kernel_.get<Rendering>().cameras();
    for (const std::string usual : {"flat-camera", "perspective-camera"}) {
        cameras.add("test " + usual, [&cameras, usual, turned = turned_] { return std::make_unique<TestCamera>(cameras.make(usual), turned); });
    }
}

TestView::~TestView() = default;

void TestView::update() {
    const double now = kernel_.get<Platform>().secondsSinceStart();
    update(std::min(now - std::exchange(before_, now), 0.1));
}

void TestView::update(double seconds) {
    if (const double way = (held_["e"] ? 1 : 0) - (held_["q"] ? 1 : 0); way != 0) turnCamera(way * turnSpeed * seconds, 0);
    kernel_.update(seconds);
    useCamera();
}

// The usual camera stays until it is moved, also when that one comes from a mod.
void TestView::useCamera() {
    if (own_ || (turned_->across == 0 && turned_->down == 0 && turned_->zoom == 1)) return;
    const std::string& scene = project().currentScene();
    const std::string& environment = environments_[scene];
    if (environment != "3D" && environment != "2D") return;
    kernel_.get<Rendering>().show(scene, environment == "3D" ? "test perspective-camera" : "test flat-camera");
    own_ = true;
}

void TestView::turnCamera(double across, double down) {
    turned_->across = std::remainder(turned_->across + across, 360.0);
    turned_->down = std::clamp(turned_->down + down, -26.0, 57.0);
}

void TestView::zoomCamera(double times) { turned_->zoom = std::clamp(turned_->zoom * times, 0.25, 4.0); }

} // namespace accursed