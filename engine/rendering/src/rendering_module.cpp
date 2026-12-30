// Made by AI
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

// ---- Numbers worth changing ----
constexpr double shadowReach = 48;  // how far around the point of interest the daylight casts shadows
constexpr double shadowAhead = 16;  // moves that area into the picture
constexpr double shadowDepth = 150; // how far towards the daylight something can be and still cast one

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

// Tells what cannot be in the picture, because it is beside, above or below it.
class Edges {
public:
    Edges(const CameraView& view, double widthPerHeight) : view_(view) {
        flat_ = view.heightShown > 0;
        up_ = flat_ ? view.heightShown / 2 : std::tan(view.angleShown * std::numbers::pi / 360);
        across_ = up_ * widthPerHeight;
        if (flat_) return;
        // How much further something round still reaches into the picture, because its edges are slanted.
        upSpare_ = std::sqrt(1 + up_ * up_);
        acrossSpare_ = std::sqrt(1 + across_ * across_);
    }
    // from is measured from the eye.
    [[nodiscard]] bool outside(const Vec3& from, double ahead, double reach) const {
        const double wide = std::abs(dot(from, view_.right)), high = std::abs(dot(from, view_.up));
        if (flat_) return wide > across_ + reach || high > up_ + reach;
        return wide > across_ * ahead + reach * acrossSpare_ || high > up_ * ahead + reach * upSpare_;
    }

private:
    const CameraView& view_;
    bool flat_ = false;
    double across_ = 0, up_ = 0, acrossSpare_ = 1, upSpare_ = 1;
};

class RenderingModule final : public Module, public Rendering {
public:
    explicit RenderingModule(PartShelf<GraphicsBackend>::Factory makeBackend) : makeBackend_(std::move(makeBackend)) {
        addDefaultCameras(cameras_);
    }

    ModuleInfo info() const override {
        return {"AI_accursed-rendering", {0, 1}, {{"rendering", {1, 14}}}, {{"platform", {1, 0}}, {"world", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        platform_ = &kernel.get<Platform>();
        world_ = &kernel.get<World>();
        backend_ = makeBackend_();
        backend_->start(platform_->nativeWindow());
        sceneRemoved_ = kernel.messages().subscribe<SceneRemoved>(
            [this](const SceneRemoved& message) {
                looks_.erase(message.scene);
                lights_.erase(message.scene);
                materials_.erase(message.scene);
            });
        kernel.provide<Rendering>(*this);
    }

    void update(double) override { draw(false); }

    void stop() noexcept override {
        sceneRemoved_.reset();
        backend_.reset();
        camera_.reset();
        orbit_.reset();
        unseen_ = 0;
        stage_.reset();
        stageCamera_.reset();
        looks_.clear();
        materials_.clear();
        specks_ = {};
        screen_ = {};
        lights_.clear();
        pictures_.clear();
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

    void setMaterial(const std::string& scene, ObjectId object, const Material& material) override {
        if (!find(scene).has(object)) throw RenderingError("Scene '" + scene + "' has no object " + std::to_string(object));
        if (!(material.shine >= 0 && material.shine <= 1)) throw RenderingError("A material's shine has to be from 0 to 1");
        materials_[scene][object] = material;
    }
    void setSpecks(const std::string& scene, std::vector<Speck> specks) override { specks_ = {scene, std::move(specks)}; }
    void setScreen(const ScreenLook& look) override { screen_ = look; }

    void setLights(const std::string& scene, ObjectId object, std::vector<Light> lights) override {
        if (!find(scene).has(object)) {
            throw RenderingError("Scene '" + scene + "' has no object " + std::to_string(object));
        }
        for (const auto& light : lights) {
            if (!(light.reach > 0 && light.reach <= Light::furthest)) throw RenderingError("A light has to reach more than 0 and at most 200 meters");
            if (!(light.strength >= 0 && light.strength <= 100)) throw RenderingError("A light's strength has to be from 0 to 100");
            if (light.towards && !(dot(*light.towards, *light.towards) > 1e-12)) throw RenderingError("A beam of light has to shine somewhere, so not towards 0, 0, 0");
            if (!(light.angle > 0 && light.angle <= 180)) throw RenderingError("A beam of light has to be more than 0 and at most 180 degrees wide");
        }
        if (lights.empty()) lights_[scene].erase(object);
        else lights_[scene][object] = std::move(lights);
    }

    void setDaylight(const Daylight& daylight) override {
        if (!(daylight.strength >= 0 && daylight.strength <= 100)) throw RenderingError("The daylight's strength has to be from 0 to 100");
        if (!(daylight.shade >= 0 && daylight.shade <= 1)) throw RenderingError("The daylight's shade has to be from 0 to 1");
        if (daylight.from && !(dot(*daylight.from, *daylight.from) > 1e-12)) throw RenderingError("The daylight has to come from somewhere, so not from 0, 0, 0");
        daylight_ = daylight;
        if (daylight_.from) daylight_.from = unit(*daylight_.from);
    }
    void lookAt(Vec3 focus, double furthest) override {
        focus_ = focus;
        furthest_ = furthest;
    }
    void setOrbit(std::optional<CameraOrbit> orbit, ObjectId unseen) override {
        orbit_ = orbit;
        unseen_ = unseen;
    }
    std::optional<CameraOrbit> orbit() const override {
        if (!camera_) return std::nullopt;
        const CameraView view = camera_->look(focus_);
        if (view.heightShown > 0) return std::nullopt;
        if (orbit_) return orbit_;
        constexpr double degrees = 180 / std::numbers::pi;
        const Vec3 away = minus(view.eye, focus_);
        return CameraOrbit{std::atan2(view.forward.x, view.forward.z) * degrees, std::asin(std::clamp(-view.forward.y, -1.0, 1.0)) * degrees, std::sqrt(dot(away, away))};
    }
    void setBackground(Color color) override { background_ = color; }
    void setStage(std::optional<Stage> stage) override {
        if (stage) {
            (void)find(stage->scene);
            stageCamera_ = cameras_.make(stage->camera);
        }
        stage_ = std::move(stage);
    }
    void setPicture(const std::string& name, std::shared_ptr<const Image> picture, int left, int top) override {
        if (!picture) {
            pictures_.erase(name);
            return;
        }
        if (picture->width <= 0 || picture->height <= 0 || picture->pixels.size() != static_cast<std::size_t>(picture->width) * static_cast<std::size_t>(picture->height) * 4) {
            throw RenderingError("The picture '" + name + "' needs 4 numbers for each pixel");
        }
        pictures_[name] = {std::move(picture), left, top};
    }
    Sight sightAt(double x, double y) const override {
        if (!camera_) return {{}, {0, 0, 1}};
        const CameraView view = looking();
        const WindowSize size = platform_->windowSize();
        const double tall = view.heightShown > 0 ? view.heightShown : 2 * std::tan(view.angleShown * std::numbers::pi / 360);
        const double scale = tall / std::max(size.height, 1);
        const Vec3 away = plus(times(view.right, (x - size.width / 2.0) * scale), times(view.up, (size.height / 2.0 - y) * scale));
        if (view.heightShown > 0) return {plus(view.eye, away), view.forward};
        return {view.eye, unit(plus(view.forward, away))};
    }
    std::optional<std::pair<double, double>> pixelOf(const Vec3& place) const override {
        if (!camera_) return std::nullopt;
        const CameraView view = looking();
        const WindowSize size = platform_->windowSize();
        const Vec3 way = plus(place, times(view.eye, -1));
        const double ahead = dot(way, view.forward);
        if (view.heightShown <= 0 && ahead <= view.nearest) return std::nullopt;
        const double tall = view.heightShown > 0 ? view.heightShown : 2 * std::tan(view.angleShown * std::numbers::pi / 360) * ahead;
        const double scale = std::max(size.height, 1) / tall;
        return std::pair{size.width / 2.0 + dot(way, view.right) * scale, size.height / 2.0 - dot(way, view.up) * scale};
    }
    Image capture() override { return draw(true); }
    PartShelf<Camera>& cameras() override { return cameras_; }

private:
    [[nodiscard]] Scene& find(const std::string& name) const {
        if (auto* scene = world_->findScene(name)) return *scene;
        throw RenderingError("There is no scene named '" + name + "' to draw");
    }

    [[nodiscard]] CameraView looking() const {
        CameraView view = camera_->look(focus_);
        if (orbit_ && view.heightShown <= 0) {
            const double across = orbit_->across * std::numbers::pi / 180, down = orbit_->down * std::numbers::pi / 180;
            view.forward = {std::sin(across) * std::cos(down), -std::sin(down), std::cos(across) * std::cos(down)};
            view.right = {std::cos(across), 0, -std::sin(across)};
            view.up = cross(view.forward, view.right);
            view.eye = plus(focus_, times(view.forward, -orbit_->away));
        }
        const Vec3 away = plus(view.eye, times(focus_, -1));
        const double distance = std::sqrt(dot(away, away));
        if (view.heightShown <= 0 && distance > furthest_) view.eye = plus(focus_, times(away, furthest_ / distance));
        return view;
    }

    Image draw(bool capture) {
        if (!stage_ || !world_->findScene(stage_->scene)) return drawShown(capture);
        // The stage takes the place of everything for as long as this takes.
        const auto change = [this] {
            std::swap(camera_, stageCamera_);
            std::swap(shown_, stage_->scene);
            std::swap(focus_, stage_->focus);
            std::swap(background_, stage_->background);
            std::swap(daylight_, stage_->daylight);
        };
        const ScreenLook screen = std::exchange(screen_, ScreenLook{});
        const double furthest = std::exchange(furthest_, std::numeric_limits<double>::infinity());
        const auto orbit = std::exchange(orbit_, std::nullopt);
        const ObjectId unseen = std::exchange(unseen_, 0);
        change();
        Image image = drawShown(capture);
        change();
        screen_ = screen;
        furthest_ = furthest;
        orbit_ = orbit;
        unseen_ = unseen;
        return image;
    }

    Image drawShown(bool capture) {
        const WindowSize size = platform_->windowSize();
        if (size.width <= 0 || size.height <= 0) return {};
        Frame frame{.width = size.width, .height = size.height, .background = background_};
        if (const auto* scene = world_->findScene(shown_); scene && camera_) fill(frame, *scene);
        for (const auto& [name, picture] : pictures_) frame.pictures.push_back(picture);
        frame.screen = screen_;
        return backend_->draw(frame, capture);
    }

    void fill(Frame& frame, const Scene& scene) {
        const CameraView view = looking();
        frame.flat = view.flat;
        const Vec3 towards = daylight_.from.value_or(view.towardsLight);
        frame.towardsLight = {static_cast<float>(towards.x), static_cast<float>(towards.y), static_cast<float>(towards.z)};
        frame.forward = {static_cast<float>(view.forward.x), static_cast<float>(view.forward.y), static_cast<float>(view.forward.z)};
        const auto strength = static_cast<float>(daylight_.strength);
        frame.daylight = {daylight_.color.red * strength, daylight_.color.green * strength, daylight_.color.blue * strength};
        frame.shade = static_cast<float>(daylight_.shade);
        frame.shadows = daylight_.shadows && !view.flat;
        if (frame.shadows) frame.toDaylight = narrow(seenByDaylight(view, towards));
        addLights(frame, scene, view);
        const Wide toScreen = projection(view, static_cast<double>(frame.width) / frame.height);
        const Edges edges(view, static_cast<double>(frame.width) / frame.height);

        auto& looks = looks_[scene.name()];
        std::erase_if(looks, [&](const auto& entry) { return !scene.has(entry.first); });
        auto& materials = materials_[scene.name()];
        std::erase_if(materials, [&](const auto& entry) { return !scene.has(entry.first); });
        std::vector<std::pair<ObjectId, const Look*>> order;
        for (const auto& [id, look] : looks) {
            if (id != unseen_) order.emplace_back(id, &look);
        }
        if (view.flat) {
            std::stable_sort(order.begin(), order.end(),
                             [](const auto& a, const auto& b) { return a.second->layer < b.second->layer; });
        }

        for (const auto& [id, look] : order) {
            const std::size_t first = frame.boxes.size();
            const auto found = materials.find(id);
            const Material material = found == materials.end() ? Material{} : found->second;
            const bool bright = look->glow || material.glow;
            const Placement& placement = scene.placement(id);
            const Rotation turn = rotation(placement.turn);
            // Measured from the eye before losing precision, so distant places stay steady.
            const Vec3 from = minus(placement.position, view.eye);
            if (look->parts.empty()) drawBox(frame, view, edges, toScreen, from, turn, look->size, look->color, nullptr, !bright);
            for (const auto& part : look->parts) {
                const std::size_t before = frame.boxes.size();
                drawBox(frame, view, edges, toScreen, plus(from, apply(turn, part.position)), combine(turn, rotation(part.turn)),
                        part.size, part.color, part.mesh, part.light && !bright, part.skin);
                if (frame.boxes.size() == before) continue;
                frame.boxes.back().cutout = part.cutout;
                frame.boxes.back().clear = part.clear;
            }
            for (std::size_t i = first; i < frame.boxes.size(); ++i) {
                frame.boxes[i].onTop = look->onTop;
                frame.boxes[i].owner = id;
                frame.boxes[i].tint = material.tint;
                frame.boxes[i].shine = static_cast<float>(material.shine);
            }
        }
        if (specks_.first == scene.name()) {
            for (const auto& speck : specks_.second) {
                if (speck.size > 0) drawBox(frame, view, edges, toScreen, minus(speck.position, view.eye), Rotation{}, {speck.size, speck.size * speck.tall, speck.size}, speck.color, nullptr, false);
            }
        }
        const auto top = std::stable_partition(frame.boxes.begin(), frame.boxes.end(), [](const Box& box) { return !box.onTop; });
        if (view.flat) return;
        const auto clear = std::stable_partition(frame.boxes.begin(), top, [](const Box& box) { return !box.seeThrough(); });
        const auto far = [](const Box& box) { return box.place[3] * box.place[3] + box.place[7] * box.place[7] + box.place[11] * box.place[11]; };
        std::stable_sort(clear, top, [&](const Box& a, const Box& b) { return far(a) > far(b); });
    }

    // Looks at the point of interest from where the daylight comes, without perspective.
    [[nodiscard]] Wide seenByDaylight(const CameraView& view, const Vec3& towards) const {
        const Vec3 forward = times(towards, -1);
        const Vec3 right = unit(cross(std::abs(forward.y) > 0.9 ? Vec3{0, 0, 1} : Vec3{0, 1, 0}, forward)), up = cross(forward, right);
        const Vec3 middle = plus(focus_, times(view.forward, shadowAhead));
        // Moves in whole steps of the shadow's own pixels, so its edges do not crawl while walking.
        constexpr double step = 2 * shadowReach / Frame::daylightPixels;
        const auto along = [&](const Vec3& way) { return (dot(view.eye, way) - std::floor(dot(middle, way) / step) * step) / shadowReach; };
        constexpr double wide = 1 / shadowReach, deep = 1 / (2 * shadowDepth);
        return {right.x * wide, right.y * wide, right.z * wide, along(right), up.x * wide, up.y * wide, up.z * wide, along(up),
                forward.x * deep, forward.y * deep, forward.z * deep, dot(minus(view.eye, middle), forward) * deep + 0.5, 0, 0, 0, 1};
    }

    // The lights nearest to what the camera looks at, the nearest one first.
    void addLights(Frame& frame, const Scene& scene, const CameraView& view) {
        const auto found = lights_.find(scene.name());
        if (found == lights_.end()) return;
        std::erase_if(found->second, [&](const auto& entry) { return !scene.has(entry.first); });
        std::vector<std::pair<double, FrameLight>> all;
        for (const auto& [id, lights] : found->second) {
            const Placement& placement = scene.placement(id);
            const Rotation turn = rotation(placement.turn);
            for (const auto& light : lights) {
                const Vec3 at = plus(placement.position, apply(turn, light.position)), from = minus(at, view.eye), away = minus(at, focus_);
                const auto strength = static_cast<float>(light.strength);
                all.push_back({std::sqrt(dot(away, away)) - light.reach,
                               {{static_cast<float>(from.x), static_cast<float>(from.y), static_cast<float>(from.z)}, static_cast<float>(light.reach),
                                {light.color.red * strength, light.color.green * strength, light.color.blue * strength},
                                light.insideOwner ? id : 0}});
                FrameLight& made = all.back().second;
                made.clear = static_cast<float>(std::clamp(light.clear, 0.05, std::max(light.reach * 0.9, 0.05)));
                made.clear = std::min(made.clear, made.reach / 2);
                if (!light.towards) continue;
                Vec3 way = unit(apply(turn, *light.towards));
                if (view.flat) {
                    way = minus(way, times(view.forward, dot(way, view.forward)));
                    if (dot(way, way) < 0.1) continue; // towards the viewer, so it lights up what is around it
                    way = unit(way);
                }
                made.towards = {static_cast<float>(way.x), static_cast<float>(way.y), static_cast<float>(way.z)};
                made.edge = static_cast<float>(std::cos(light.angle * std::numbers::pi / 360));
            }
        }
        const auto kept = all.begin() + static_cast<std::ptrdiff_t>(std::min(all.size(), Frame::mostLights));
        std::partial_sort(all.begin(), kept, all.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
        for (auto light = all.begin(); light != kept; ++light) frame.lights.push_back(light->second);
    }

    static void drawBox(Frame& frame, const CameraView& view, const Edges& edges, const Wide& toScreen, const Vec3& from,
                        const Rotation& turn, const Vec3& size, const Color& color,
                        const std::shared_ptr<const Mesh>& mesh = nullptr, bool light = true,
                        const std::shared_ptr<const Image>& skin = nullptr) {
        const double reach = std::sqrt(dot(size, size)) / 2;
        const double ahead = dot(from, view.forward);
        const bool hidden = ahead + reach < view.nearest || ahead - reach > view.furthest || edges.outside(from, ahead, reach);
        if (hidden && (!frame.shadows || !light || dot(from, from) > 1e4)) return;
        const auto placed = [&](const Vec3& s, const Vec3& at) {
            const auto& [x, y, z] = turn;
            return Wide{x.x * s.x, y.x * s.y, z.x * s.z, at.x, x.y * s.x, y.y * s.y, z.y * s.z, at.y,
                        x.z * s.x, y.z * s.y, z.z * s.z, at.z, 0,         0,         0,         1};
        };
        // Stretching a shape tilts its slopes the opposite way.
        const Vec3 facing = mesh ? Vec3{1 / size.x, 1 / size.y, 1 / size.z} : Vec3{1, 1, 1};
        const Wide place = placed(size, from);
        Box box{.toScreen = narrow(multiply(toScreen, place)), .turn = narrow(placed(facing, {})), .place = narrow(place), .color = color, .mesh = mesh, .skin = skin, .bright = !light, .hidden = hidden};
        for (std::uint32_t i = 0; light && i < frame.lights.size() && box.lights.size() < Frame::mostLightsOnBox; ++i) {
            const FrameLight& one = frame.lights[i];
            Vec3 away = minus({one.place[0], one.place[1], one.place[2]}, from);
            if (frame.flat) away = minus(away, times(view.forward, dot(away, view.forward)));
            const double touching = one.reach + reach;
            if (dot(away, away) < touching * touching) box.lights.push_back(i);
        }
        frame.boxes.push_back(std::move(box));
    }

    PartShelf<GraphicsBackend>::Factory makeBackend_;
    PartShelf<Camera> cameras_{"camera"};
    Platform* platform_ = nullptr;
    World* world_ = nullptr;
    std::unique_ptr<GraphicsBackend> backend_;
    std::unique_ptr<Camera> camera_;
    std::optional<CameraOrbit> orbit_;
    ObjectId unseen_ = 0;
    std::string shown_;
    std::optional<Stage> stage_;
    std::unique_ptr<Camera> stageCamera_;
    std::map<std::string, std::map<ObjectId, Look>> looks_;
    std::map<std::string, std::map<ObjectId, std::vector<Light>>> lights_;
    std::map<std::string, std::map<ObjectId, Material>> materials_;
    std::pair<std::string, std::vector<Speck>> specks_; // and their scene
    ScreenLook screen_;
    std::map<std::string, FlatPicture> pictures_;
    Vec3 focus_;
    double furthest_ = std::numeric_limits<double>::infinity(); // of the camera from the focus
    Daylight daylight_;
    Color background_{0.09f, 0.10f, 0.14f};
    Subscription sceneRemoved_;
};

} // namespace

std::unique_ptr<Module> makeRendering(PartShelf<GraphicsBackend>::Factory backend) {
    return std::make_unique<RenderingModule>(std::move(backend));
}

} // namespace accursed
