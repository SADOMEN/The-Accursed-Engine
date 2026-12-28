#include <algorithm>
#include <cmath>
#include <map>
#include <numbers>
#include <utility>
#include <vector>

#include "accursed/kernel/kernel.hpp"
#include "accursed/platform/platform.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

using namespace geometry;
using Wide = std::array<double, 16>;

Wide multiply(const Wide& a, const Wide& b) {
    Wide result{};
    for (std::size_t row = 0; row < 4; ++row) {
        for (std::size_t column = 0; column < 4; ++column) {
            for (std::size_t i = 0; i < 4; ++i) result[row * 4 + column] += a[row * 4 + i] * b[i * 4 + column];
        }
    }
    return result;
}

Matrix narrow(const Wide& wide) {
    Matrix result{};
    std::transform(wide.begin(), wide.end(), result.begin(), [](double value) { return static_cast<float>(value); });
    return result;
}

// From a position measured from the camera's eye to the screen.
Wide projection(const CameraView& view, double widthPerHeight) {
    const auto& r = view.right;
    const auto& u = view.up;
    const auto& f = view.forward;
    const Wide facing{r.x, r.y, r.z, 0, u.x, u.y, u.z, 0, f.x, f.y, f.z, 0, 0, 0, 0, 1};
    const double depth = view.furthest - view.nearest;
    if (view.heightShown > 0) {
        const double scale = 2 / view.heightShown;
        return multiply({scale / widthPerHeight, 0, 0, 0, 0, scale, 0, 0, 0, 0, 1 / depth, -view.nearest / depth, 0, 0, 0, 1},
                        facing);
    }
    const double scale = 1 / std::tan(view.angleShown * std::numbers::pi / 360);
    const double stretch = view.furthest / depth;
    return multiply({scale / widthPerHeight, 0, 0, 0, 0, scale, 0, 0, 0, 0, stretch, -view.nearest * stretch, 0, 0, 1, 0},
                    facing);
}

class RenderingModule final : public Module, public Rendering {
public:
    explicit RenderingModule(PartShelf<GraphicsBackend>::Factory makeBackend) : makeBackend_(std::move(makeBackend)) {
        addDefaultCameras(cameras_);
    }

    ModuleInfo info() const override {
        return {"accursed-rendering", {0, 1}, {{"rendering", {1, 4}}}, {{"platform", {1, 0}}, {"world", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        platform_ = &kernel.get<Platform>();
        world_ = &kernel.get<World>();
        backend_ = makeBackend_();
        backend_->start(platform_->nativeWindow());
        sceneRemoved_ = kernel.messages().subscribe<SceneRemoved>(
            [this](const SceneRemoved& message) { looks_.erase(message.scene); });
        kernel.provide<Rendering>(*this);
    }

    void update(double) override { draw(false); }

    void stop() noexcept override {
        sceneRemoved_.reset();
        backend_.reset();
        camera_.reset();
        looks_.clear();
        shown_.clear();
        world_ = nullptr;
        platform_ = nullptr;
    }

    void show(const std::string& scene) override {
        const Environment& environment = find(scene).environment();
        const bool styleDecides = environment.names.rendering == "style-camera" && environment.style;
        show(scene, styleDecides ? environment.style->camera : environment.names.rendering);
    }

    void show(const std::string& scene, const std::string& camera) override {
        (void)find(scene);
        camera_ = cameras_.make(camera);
        shown_ = scene;
    }

    void setLook(const std::string& scene, ObjectId object, const Look& look) override {
        if (!find(scene).has(object)) {
            throw RenderingError("Scene '" + scene + "' has no object " + std::to_string(object));
        }
        looks_[scene][object] = look;
    }

    void lookAt(Vec3 focus) override { focus_ = focus; }
    void setBackground(Color color) override { background_ = color; }
    Sight sightAt(double x, double y) const override {
        if (!camera_) return {{}, {0, 0, 1}};
        const CameraView view = camera_->look(focus_);
        const WindowSize size = platform_->windowSize();
        const double tall = view.heightShown > 0 ? view.heightShown : 2 * std::tan(view.angleShown * std::numbers::pi / 360);
        const double scale = tall / std::max(size.height, 1);
        const Vec3 away = plus(times(view.right, (x - size.width / 2.0) * scale), times(view.up, (size.height / 2.0 - y) * scale));
        if (view.heightShown > 0) return {plus(view.eye, away), view.forward};
        return {view.eye, unit(plus(view.forward, away))};
    }
    Image capture() override { return draw(true); }
    PartShelf<Camera>& cameras() override { return cameras_; }

private:
    [[nodiscard]] Scene& find(const std::string& name) const {
        if (auto* scene = world_->findScene(name)) return *scene;
        throw RenderingError("There is no scene named '" + name + "' to draw");
    }

    Image draw(bool capture) {
        const WindowSize size = platform_->windowSize();
        if (size.width <= 0 || size.height <= 0) return {};
        Frame frame{.width = size.width, .height = size.height, .background = background_};
        if (const auto* scene = world_->findScene(shown_); scene && camera_) fill(frame, *scene);
        return backend_->draw(frame, capture);
    }

    void fill(Frame& frame, const Scene& scene) {
        const CameraView view = camera_->look(focus_);
        frame.flat = view.flat;
        frame.towardsLight = {static_cast<float>(view.towardsLight.x), static_cast<float>(view.towardsLight.y),
                              static_cast<float>(view.towardsLight.z)};
        const Wide toScreen = projection(view, static_cast<double>(frame.width) / frame.height);

        auto& looks = looks_[scene.name()];
        std::erase_if(looks, [&](const auto& entry) { return !scene.has(entry.first); });
        std::vector<std::pair<ObjectId, const Look*>> order;
        for (const auto& [id, look] : looks) order.emplace_back(id, &look);
        if (view.flat) {
            std::stable_sort(order.begin(), order.end(),
                             [](const auto& a, const auto& b) { return a.second->layer < b.second->layer; });
        }

        for (const auto& [id, look] : order) {
            const std::size_t first = frame.boxes.size();
            const Placement& placement = scene.placement(id);
            const Rotation turn = rotation(placement.turn);
            // Measured from the eye before losing precision, so distant places stay steady.
            const Vec3 from = minus(placement.position, view.eye);
            if (look->parts.empty()) drawBox(frame, view, toScreen, from, turn, look->size, look->color);
            for (const auto& part : look->parts) {
                drawBox(frame, view, toScreen, plus(from, apply(turn, part.position)), combine(turn, rotation(part.turn)),
                        part.size, part.color, part.mesh, part.light, part.skin);
            }
            for (std::size_t i = first; i < frame.boxes.size(); ++i) frame.boxes[i].onTop = look->onTop;
        }
        std::stable_partition(frame.boxes.begin(), frame.boxes.end(), [](const Box& box) { return !box.onTop; });
    }

    static void drawBox(Frame& frame, const CameraView& view, const Wide& toScreen, const Vec3& from,
                        const Rotation& turn, const Vec3& size, const Color& color,
                        const std::shared_ptr<const Mesh>& mesh = nullptr, bool light = true,
                        const std::shared_ptr<const Image>& skin = nullptr) {
        const double reach = std::sqrt(dot(size, size)) / 2;
        const double ahead = dot(from, view.forward);
        if (ahead + reach < view.nearest || ahead - reach > view.furthest) return;
        const auto placed = [&](const Vec3& s, const Vec3& at) {
            const auto& [x, y, z] = turn;
            return Wide{x.x * s.x, y.x * s.y, z.x * s.z, at.x, x.y * s.x, y.y * s.y, z.y * s.z, at.y,
                        x.z * s.x, y.z * s.y, z.z * s.z, at.z, 0,         0,         0,         1};
        };
        // Stretching a shape tilts its slopes the opposite way. No turn at all means no light.
        const Vec3 facing = !light ? Vec3{} : mesh ? Vec3{1 / size.x, 1 / size.y, 1 / size.z} : Vec3{1, 1, 1};
        frame.boxes.push_back({narrow(multiply(toScreen, placed(size, from))), narrow(placed(facing, {})), color, mesh, skin});
    }
    PartShelf<GraphicsBackend>::Factory makeBackend_;
    PartShelf<Camera> cameras_{"camera"};
    Platform* platform_ = nullptr;
    World* world_ = nullptr;
    std::unique_ptr<GraphicsBackend> backend_;
    std::unique_ptr<Camera> camera_;
    std::string shown_;
    std::map<std::string, std::map<ObjectId, Look>> looks_;
    Vec3 focus_;
    Color background_{0.09f, 0.10f, 0.14f};
    Subscription sceneRemoved_;
};

} // namespace

std::unique_ptr<Module> makeRendering(PartShelf<GraphicsBackend>::Factory backend) {
    return std::make_unique<RenderingModule>(std::move(backend));
}

} // namespace accursed
