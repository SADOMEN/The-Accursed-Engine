#include "accursed/editor/viewport.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <utility>

#include "accursed/world/geometry.hpp"

namespace accursed {

namespace {

using namespace geometry;

// ---- Numbers worth changing ----
constexpr double angleShown = 40;         // degrees from top to bottom
constexpr double turnPerPixel = 0.4;      // degrees
constexpr double closest = 0.3, furthest = 200;
constexpr double smallest = 1.0 / 64;     // a part can never be thinner than this
constexpr Color selectionColor{1.0f, 0.85f, 0.2f};
constexpr Color background{0.16f, 0.17f, 0.20f};

const std::string previewScene = "editor preview";

CameraView viewFrom(const Orbit& orbit) {
    const double across = orbit.across * std::numbers::pi / 180, down = orbit.down * std::numbers::pi / 180;
    CameraView view;
    view.forward = {std::sin(across) * std::cos(down), -std::sin(down), std::cos(across) * std::cos(down)};
    view.right = {std::cos(across), 0, -std::sin(across)};
    view.up = cross(view.forward, view.right);
    view.eye = minus(orbit.focus, times(view.forward, orbit.distance));
    view.angleShown = angleShown;
    view.nearest = 0.05;
    // The light follows the camera, so the side being worked on is never dark.
    view.towardsLight = unit(plus(plus(times(view.forward, -1), times(view.up, 0.6)), times(view.right, -0.35)));
    return view;
}

class OrbitCamera final : public Camera {
public:
    explicit OrbitCamera(std::shared_ptr<const Orbit> orbit) : orbit_(std::move(orbit)) {}
    CameraView look(Vec3) const override { return viewFrom(*orbit_); }

private:
    std::shared_ptr<const Orbit> orbit_;
};

} // namespace

Viewport::Viewport(Kernel& kernel, ModelEditor& editor)
    : editor_(editor), platform_(kernel.get<Platform>()), world_(kernel.get<World>()),
      rendering_(kernel.get<Rendering>()) {
    world_.createScene(previewScene, {.environment = "3D"});
    rendering_.cameras().add("editor-camera", [orbit = orbit_] { return std::make_unique<OrbitCamera>(orbit); });
    rendering_.show(previewScene, "editor-camera");
    rendering_.setBackground(background);
    modelObject_ = scene().add({});
    selectionObject_ = scene().add({});

    buttons_ = kernel.messages().subscribe<MouseButtonChanged>([this](const MouseButtonChanged& m) { press(m); });
    moves_ = kernel.messages().subscribe<MouseMoved>([this](const MouseMoved& m) { moved(m.x, m.y); });
    wheel_ = kernel.messages().subscribe<MouseWheelTurned>([this](const MouseWheelTurned& m) {
        orbit_->distance = std::clamp(orbit_->distance * std::pow(0.88, m.steps), closest, furthest);
        drawSelection();
    });
    refresh();
}

Scene& Viewport::scene() const { return *world_.findScene(previewScene); }

void Viewport::refresh() {
    Look look = lookOf(editor_.model(), {});
    if (look.parts.empty()) look.size = {}; // nothing to see
    rendering_.setLook(previewScene, modelObject_, look);
    drawSelection();
    if (beside_ && !drag_) placeBeside();
}

// Twelve thin bars along the edges of the selected part.
void Viewport::drawSelection() {
    Look look;
    look.size = {};
    if (const auto* chosen = editor_.selectedPart()) {
        const Rotation turned = rotation(chosen->turn);
        const double thick = orbit_->distance * 0.004;
        for (int along = 0; along < 3; ++along) {
            const int side = (along + 1) % 3, other = (along + 2) % 3;
            for (const double a : {-0.5, 0.5}) {
                for (const double b : {-0.5, 0.5}) {
                    Vec3 middle, size{thick, thick, thick};
                    part(middle, side) = part(chosen->size, side) * a;
                    part(middle, other) = part(chosen->size, other) * b;
                    part(size, along) += part(chosen->size, along);
                    look.parts.push_back({plus(chosen->position, apply(turned, middle)), chosen->turn, size, selectionColor});
                }
            }
        }
    }
    rendering_.setLook(previewScene, selectionObject_, look);
}

void Viewport::frame() {
    Bounds bounds = boundsOf(editor_.model());
    if (beside_) {
        const Bounds other = boundsOf(*beside_);
        const Vec3 at = scene().placement(comparison_.front()).position;
        for (int d = 0; d < 3; ++d) {
            part(bounds.low, d) = std::min(part(bounds.low, d), part(other.low, d) + part(at, d));
            part(bounds.high, d) = std::max(part(bounds.high, d), part(other.high, d) + part(at, d));
        }
    }
    const Vec3 size = bounds.size();
    orbit_->focus = bounds.middle();
    const double reach = std::max(std::sqrt(dot(size, size)) / 2, 0.2);
    orbit_->distance = std::clamp(reach / std::sin(angleShown * std::numbers::pi / 360) * (inTerrain_ ? 2 : 1.15), closest, furthest);
    drawSelection();
}

void Viewport::turnTo(double across, double down) {
    orbit_->across = across;
    orbit_->down = down;
}

void Viewport::clearComparison() {
    for (const auto id : comparison_) scene().remove(id);
    comparison_.clear();
    beside_.reset();
    inTerrain_ = false;
}

void Viewport::showAlone() {
    clearComparison();
    frame();
}

void Viewport::showBeside(Model other) {
    clearComparison();
    comparison_.push_back(scene().add({}));
    rendering_.setLook(previewScene, comparison_.back(), lookOf(other, {}));
    beside_ = std::move(other);
    placeBeside();
    frame();
}

// On the same ground, a little to the right.
void Viewport::placeBeside() {
    const Bounds bounds = boundsOf(*beside_);
    const double right = boundsOf(editor_.model()).high.x + 0.5;
    scene().place(comparison_.front(), {{right - bounds.low.x, -bounds.low.y, -bounds.middle().z}, {}});
}

void Viewport::showIn(const SceneData& data) {
    clearComparison();
    // A short-lived scene tells what kind of world this is.
    const std::string trial = "editor trial";
    const Environment& environment = world_.createScene(trial, data.environment).environment();
    const bool zIsHeight = environment.style && environment.style->thirdDirection == "height";
    const bool flat = environment.space->limit(Vec3{0, 0, 1}).z == 0;
    world_.removeScene(trial);

    Vec3 ground;
    for (const auto& object : data.objects) {
        if (!object.player) continue;
        const ObjectData player = fitted(object, zIsHeight);
        ground = player.placement.position;
        (zIsHeight ? ground.z : ground.y) -= (zIsHeight ? player.body->size.z : player.body->size.y) / 2;
        break;
    }
    int order = 0;
    for (const auto& given : data.objects) {
        ObjectData object = fitted(given, zIsHeight);
        if (object.player || !object.look) continue;
        ++order;
        for (Placement place : placesOf(object)) {
            place.position = minus(place.position, ground);
            if (flat) {
                // Flat worlds have no depth, so scenery goes behind and later things go slightly in front.
                place.position.z = (object.body ? 0 : 1.5) - object.look->layer * 0.05 - order * 0.001;
            }
            Look look = *object.look;
            if (zIsHeight) {
                place = {swapUp(place.position), swapUp(place.turn)};
                look.size = swapUp(look.size);
                for (auto& piece : look.parts) {
                    piece = {swapUp(piece.position), swapUp(piece.turn), swapUp(piece.size), piece.color};
                }
            }
            comparison_.push_back(scene().add(place));
            rendering_.setLook(previewScene, comparison_.back(), look);
        }
    }
    inTerrain_ = true;
    frame(); // from further away, to see what is around
}

Vec3 Viewport::onScreen(Vec3 position) const {
    const CameraView view = viewFrom(*orbit_);
    const WindowSize size = platform_.windowSize();
    const Vec3 from = minus(position, view.eye);
    const double scale = size.height / 2.0 / std::tan(angleShown * std::numbers::pi / 360) / dot(from, view.forward);
    return {size.width / 2.0 + dot(from, view.right) * scale, size.height / 2.0 - dot(from, view.up) * scale, 0};
}

Viewport::Ray Viewport::rayAt(int x, int y) const {
    const CameraView view = viewFrom(*orbit_);
    const WindowSize size = platform_.windowSize();
    const double scale = std::tan(angleShown * std::numbers::pi / 360) / (std::max(size.height, 1) / 2.0);
    const Vec3 across = times(view.right, (x + 0.5 - size.width / 2.0) * scale);
    const Vec3 upward = times(view.up, (size.height / 2.0 - y - 0.5) * scale);
    return {view.eye, unit(plus(view.forward, plus(across, upward)))};
}

std::optional<Viewport::Hit> Viewport::hitBy(const Ray& ray) const {
    std::optional<Hit> nearest;
    const auto& parts = editor_.model().parts;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        const Rotation turned = rotation(parts[i].turn);
        const Vec3 from = undo(turned, minus(ray.from, parts[i].position));
        const Vec3 direction = undo(turned, ray.direction);
        double enter = 0, leave = furthest * 4;
        int side = -1;
        for (int d = 0; d < 3; ++d) {
            const double half = part(parts[i].size, d) / 2, speed = part(direction, d);
            if (std::abs(speed) < 1e-12) {
                if (std::abs(part(from, d)) > half) leave = -1;
                continue;
            }
            const double one = (-half - part(from, d)) / speed, two = (half - part(from, d)) / speed;
            if (std::min(one, two) > enter) {
                enter = std::min(one, two);
                side = d;
            }
            leave = std::min(leave, std::max(one, two));
        }
        if (side < 0 || enter > leave || (nearest && enter >= nearest->distance)) continue;
        nearest = Hit{i, enter, plus(ray.from, times(ray.direction, enter)), side, part(direction, side) > 0 ? -1.0 : 1.0};
    }
    return nearest;
}

void Viewport::press(const MouseButtonChanged& button) {
    if (drag_ && !button.down) moved(button.x, button.y); // end exactly where it was let go
    lastX_ = button.x;
    lastY_ = button.y;
    if (button.button != MouseButton::left) {
        if (button.down) looking_ = button.button;
        else looking_.reset();
        return;
    }
    if (!button.down) {
        const bool dragged = drag_.has_value();
        drag_.reset();
        if (looking_ == MouseButton::left) looking_.reset();
        if (dragged) {
            editor_.endDrag();
            refresh();
            if (onChange) onChange();
        }
        return;
    }

    const Ray ray = rayAt(button.x, button.y);
    const auto hit = hitBy(ray);
    if (!hit) {
        // Dragging empty space turns the view.
        editor_.select(std::nullopt);
        looking_ = MouseButton::left;
    } else {
        editor_.select(hit->part);
        const ModelPart chosen = *editor_.selectedPart();
        const Rotation turned = rotation(chosen.turn);
        const auto facing = [&](int side) { return side == 0 ? turned.x : side == 1 ? turned.y : turned.z; };
        if (tool == Tool::paint) {
            ModelPart painted = chosen;
            painted.color = paint;
            editor_.change(painted);
        } else if (tool == Tool::move) {
            // Slide along whichever world direction faces the camera least sideways.
            const Vec3 forward = viewFrom(*orbit_).forward;
            int most = 0;
            for (int d = 1; d < 3; ++d) {
                if (std::abs(part(forward, d)) > std::abs(part(forward, most))) most = d;
            }
            Vec3 flat;
            part(flat, most) = 1;
            drag_ = Drag{chosen, hit->point, flat};
        } else {
            int side = hit->side;
            double sign = hit->sign;
            if (std::abs(dot(facing(side), ray.direction)) > 0.8) {
                // Looking straight at this side, so pull the nearest edge instead.
                const Vec3 inside = undo(turned, minus(hit->point, chosen.position));
                const int one = (side + 1) % 3, two = (side + 2) % 3;
                const auto closeness = [&](int d) { return std::abs(part(inside, d)) - part(chosen.size, d) / 2; };
                side = closeness(one) > closeness(two) ? one : two;
                sign = part(inside, side) < 0 ? -1 : 1;
            }
            drag_ = Drag{chosen, hit->point, times(facing(side), sign), side, sign};
        }
        if (drag_) editor_.beginDrag();
    }
    refresh();
    if (onChange) onChange();
}

void Viewport::moved(int x, int y) {
    const int dx = x - std::exchange(lastX_, x), dy = y - std::exchange(lastY_, y);
    if (looking_ == MouseButton::middle) {
        const CameraView view = viewFrom(*orbit_);
        const double scale = orbit_->distance * std::tan(angleShown * std::numbers::pi / 360) * 2 /
                             std::max(platform_.windowSize().height, 1);
        orbit_->focus = plus(orbit_->focus, plus(times(view.right, -dx * scale), times(view.up, dy * scale)));
    } else if (looking_) {
        orbit_->across = std::remainder(orbit_->across + dx * turnPerPixel, 360);
        orbit_->down = std::clamp(orbit_->down + dy * turnPerPixel, -89.0, 89.0);
    }
    if (!drag_) return;

    const Ray ray = rayAt(x, y);
    ModelPart changed = drag_->start;
    if (tool == Tool::move) {
        const double speed = dot(ray.direction, drag_->direction);
        if (std::abs(speed) < 1e-6) return;
        const double distance = dot(minus(drag_->point, ray.from), drag_->direction) / speed;
        if (distance <= 0 || distance > furthest * 4) return;
        const Vec3 by = minus(plus(ray.from, times(ray.direction, distance)), drag_->point);
        for (int d = 0; d < 3; ++d) part(changed.position, d) += editor_.snap(part(by, d));
    } else {
        // How far along the pulled direction the mouse is: the closest point between two lines.
        const Vec3 between = minus(drag_->point, ray.from);
        const double along = dot(drag_->direction, ray.direction);
        const double apart = 1 - along * along;
        if (apart < 1e-6) return;
        const double pulled = (along * dot(ray.direction, between) - dot(drag_->direction, between)) / apart;
        const double before = part(drag_->start.size, drag_->side);
        const double least = editor_.step > 0 ? std::min(editor_.step, before) : smallest;
        const double after = std::clamp(before + editor_.snap(pulled), least, furthest);
        part(changed.size, drag_->side) = after;
        changed.position = plus(changed.position, times(drag_->direction, (after - before) / 2));
    }
    editor_.drag(changed);
    refresh();
    if (onChange) onChange();
}

} // namespace accursed
