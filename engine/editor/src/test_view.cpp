// Made by AI
#include "accursed/editor/test_view.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "accursed/animation/animation.hpp"
#include "accursed/blocks/blocks.hpp"
#include "accursed/game/engine_modules.hpp"
#include "accursed/input/input.hpp"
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

// A flat ring, 1 meter across. thick is a part of that.
std::shared_ptr<const Mesh> ringMesh(double thick, bool lying, bool towardsLow) {
    constexpr std::uint32_t pieces = 96;
    auto mesh = std::make_shared<Mesh>();
    for (std::uint32_t i = 0; i < pieces; ++i) {
        const double angle = 2 * std::numbers::pi * i / pieces;
        for (const double far_ : {0.5, 0.5 - thick}) {
            const double x = std::cos(angle) * far_, y = std::sin(angle) * far_;
            mesh->points.push_back(lying ? Vec3{x, 0, y} : Vec3{x, y, 0});
        }
        const std::uint32_t a = i * 2, b = (i + 1) % pieces * 2;
        mesh->faces.push_back({a, b, b + 1, a + 1});
    }
    // Flat pictures only show faces that look at the camera.
    for (auto& face : mesh->faces) {
        const Vec3 normal = faceNormal(*mesh, face);
        if (((lying ? normal.y : normal.z) < 0) != towardsLow) std::reverse(face.begin(), face.end());
    }
    return mesh;
}

constexpr double ringWidth = 0.08; // meters
constexpr double ringStays = 8;    // seconds after a sound, so it does not flicker

} // namespace

TestView::TestView(const std::filesystem::path& game, void* inside, std::function<GameExtras()> extras, bool visible, bool captions, std::filesystem::path playerSettings)
    : settingsFile_(std::move(playerSettings)) {
    const GameInfo data = readGameInfo(game);
    addEngineModules(kernel_, {.game = game,
                               .window = {.title = data.title, .width = 400, .height = 300, .visible = visible, .inside = inside},
                               .captions = captions,
                               .extras = std::move(extras)});
    chooseModules(kernel_, data);

    scenes_ = kernel_.messages().subscribe<SceneCreated>([this](const SceneCreated& made) {
        environments_[made.scene] = made.environment;
        rings_.clear();
        own_ = false; // a scene starts with its usual camera
    });
    keys_ = kernel_.messages().subscribe<KeyChanged>([this](const KeyChanged& change) {
        if (controls().isOpen()) held_.clear();
        else held_[change.key] = change.down;
    });
    quits_ = kernel_.messages().subscribe<ActionChanged>([this](const ActionChanged& change) {
        if (change.down && change.action == "quit") finished_ = true;
    });
    // In 3D the game itself turns the camera and zooms, as it does for players.
    buttons_ = kernel_.messages().subscribe<MouseButtonChanged>([this](const MouseButtonChanged& change) {
        if (change.button == MouseButton::middle) dragging_ = change.down;
        x_ = change.x;
        y_ = change.y;
    });
    moves_ = kernel_.messages().subscribe<MouseMoved>([this](const MouseMoved& moved) {
        if (dragging_ && !project().cameraTurns()) turnCamera((moved.x - x_) * degreesPerPixel, (moved.y - y_) * degreesPerPixel);
        x_ = moved.x;
        y_ = moved.y;
    });
    wheel_ = kernel_.messages().subscribe<MouseWheelTurned>([this](const MouseWheelTurned& wheel) { 
        if (!controls().isOpen() && !project().cameraTurns()) zoomCamera(std::pow(0.88, wheel.steps));
    });

    kernel_.start();
    this->captions().showDistances(true);
    if (!settingsFile_.empty()) {
        settings_ = loadPlayerSettings(settingsFile_);
        useSettings(settings_, kernel_.get<Input>(), controls(), kernel_.get<Platform>());
    }
    auto& cameras = kernel_.get<Rendering>().cameras();
    for (const std::string usual : {"flat-camera", "perspective-camera"}) {
        cameras.add("test " + usual, [&cameras, usual, turned = turned_] { return std::make_unique<TestCamera>(cameras.make(usual), turned); });
    }
}

TestView::~TestView() {
    try {
        kernel_.messages().publish(GameEnds{});
    } catch (const std::exception&) {
        // Closing goes on, whatever could not be saved.
    }
}

void TestView::update() {
    const double now = kernel_.get<Platform>().secondsSinceStart();
    update(std::min(now - std::exchange(before_, now), 0.1));
}

void TestView::update(double seconds) {
    if (const double way = (held_["e"] ? 1 : 0) - (held_["q"] ? 1 : 0); way != 0) {
        if (project().cameraTurns()) kernel_.get<Project>().turnCamera(way * turnSpeed * seconds, 0);
        else turnCamera(way * turnSpeed * seconds, 0);
    }
    kernel_.update(seconds);
    useCamera();
    showRings(seconds);
    if (settingsFile_.empty()) return;
    const Input& input = kernel_.get<Input>();
    // The captions of the editor are a setting of its own.
    if (const PlayerSettings chosen{settings_.captions, settings_.fullScreen, input.changes(), input.keyboards()}; chosen != settings_) {
        settings_ = chosen;
        savePlayerSettings(settings_, settingsFile_);
    }
}

void TestView::showRange(const std::string& sound) {
    if (sound == range_) return;
    range_ = sound;
    for (auto& [object, ring] : rings_) ring.left = 0;
}

void TestView::showRings(double seconds) {
    Scene* scene = kernel_.get<World>().findScene(project().currentScene());
    if (!scene) return;
    for (const auto& heard : audio().heard()) {
        if (!range_.empty() && heard.sound == range_ && heard.object != 0) rings_[heard.object].left = ringStays;
    }
    std::erase_if(rings_, [&](auto& entry) {
        auto& [object, ring] = entry;
        ring.left -= seconds;
        if (ring.left > 0 && scene->has(object) && audio().sounds().contains(range_)) return false;
        if (scene->has(ring.mark)) scene->remove(ring.mark);
        return true;
    });
    const auto& style = scene->environment().style;
    const bool lying = environments_[project().currentScene()] == "3D";
    for (auto& [object, ring] : rings_) {
        const Placement place{scene->placement(object).position, {}};
        if (!scene->has(ring.mark)) {
            ring.mark = scene->add(place);
            ring.volume = -1;
        } else scene->place(ring.mark, place);
        const double volume = std::max(audio().sounds().at(range_).volume, 0.1);
        if (volume == ring.volume) continue;
        ring.volume = volume;
        const double across = 2 * volume;
        Look look{.color = {1.0f, 0.85f, 0.2f}, .size = {across, lying ? 1 : across, lying ? across : 1}, .layer = 1000000, .parts = {}, .onTop = true, .glow = true};
        const bool towardsLow = !lying && !(style && style->thirdDirection == "height");
        look.parts.push_back({.size = look.size, .color = look.color, .mesh = ringMesh(std::min(ringWidth / across, 0.4), lying, towardsLow), .light = false});
        kernel_.get<Rendering>().setLook(project().currentScene(), ring.mark, look);
    }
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