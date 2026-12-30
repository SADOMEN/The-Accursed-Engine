// Made by AI
#include "accursed/editor/viewport.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <cstdio>
#include <limits>
#include <numbers>
#include <utility>

#include "accursed/project/joints.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

namespace {

using namespace geometry;

// ---- Numbers worth changing ----
constexpr double angleShown = 40;         // degrees from top to bottom
constexpr double turnPerPixel = 0.4;      // degrees
constexpr double closest = 0.3, furthest = 200;
constexpr double smallest = 1.0 / 64;     // a part can never be thinner than this
constexpr double turnStep = 5;            // degrees, while the step is on
constexpr double scaleStep = 0.05;
constexpr double pickReach = 12;          // pixels
constexpr double handleLength = 80;       // pixels
constexpr double handleStart = 0.28;      // of its length, so the middle is free for ordinary drags
constexpr int blankFloorReach = 10;       // meters each way, in the blank scene
constexpr int landscapeShown = 2;         // chunks each way when comparing with a landscape
constexpr int dragStart = 3;              // pixels before a click becomes a drag
constexpr std::size_t mostLines = 400;    // shapes with more edges are outlined as a box
constexpr Color selectionColor{1.0f, 0.85f, 0.2f}, otherColor{0.95f, 0.55f, 0.15f}, lineColor{0.08f, 0.08f, 0.10f};
constexpr Color background{0.16f, 0.17f, 0.20f}, gridColor{0.24f, 0.25f, 0.29f};
constexpr Color darkBackground{0.03f, 0.03f, 0.05f}; // while looking at light in the dark
constexpr std::array<Color, 3> axisColors{{{0.90f, 0.30f, 0.33f}, {0.50f, 0.80f, 0.25f}, {0.30f, 0.55f, 0.95f}}};
constexpr std::array<const char*, 3> axisNames{"x", "y", "z"};

const double halfAngle = std::tan(angleShown * std::numbers::pi / 360);

// Where the camera is at first in the blank scene.
Orbit blankOrbit() { return {.focus = {0, 0.5, 0}, .across = 30, .down = 22, .distance = 11}; }

} // namespace

CameraView viewFrom(const Orbit& orbit) {
    const double across = orbit.across * std::numbers::pi / 180, down = orbit.down * std::numbers::pi / 180;
    CameraView view;
    view.forward = {std::sin(across) * std::cos(down), -std::sin(down), std::cos(across) * std::cos(down)};
    view.right = {std::cos(across), 0, -std::sin(across)};
    view.up = cross(view.forward, view.right);
    view.eye = minus(orbit.focus, times(view.forward, orbit.distance));
    view.angleShown = angleShown;
    view.nearest = 0.05;
    if (orbit.flat) {
        view.heightShown = 2 * orbit.distance * halfAngle;
        view.nearest = -500; // a flat view has no eye to be behind
    }
    // The light follows the camera, so the side being worked on is never dark.
    view.towardsLight = unit(plus(plus(times(view.forward, -1), times(view.up, 0.6)), times(view.right, -0.35)));
    return view;
}

namespace {

class OrbitCamera final : public Camera {
public:
    explicit OrbitCamera(std::shared_ptr<const Orbit> orbit) : orbit_(std::move(orbit)) {}
    CameraView look(Vec3) const override { return viewFrom(*orbit_); }

private:
    std::shared_ptr<const Orbit> orbit_;
};

Vec3 axisOf(int d) { return {d == 0 ? 1.0 : 0.0, d == 1 ? 1.0 : 0.0, d == 2 ? 1.0 : 0.0}; }

double length(const Vec3& v) { return std::sqrt(dot(v, v)); }

int mostAlong(const Vec3& v) {
    int most = 0;
    for (int d = 1; d < 3; ++d) {
        if (std::abs(part(v, d)) > std::abs(part(v, most))) most = d;
    }
    return most;
}

// A thin bar from one position to another.
LookPart bar(const Vec3& a, const Vec3& b, double thick, const Color& color) {
    const Vec3 way = minus(b, a);
    const double long_ = length(way);
    Rotation turned;
    if (long_ > 1e-9) {
        turned.z = times(way, 1 / long_);
        turned.x = unit(cross(std::abs(turned.z.y) > 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, turned.z));
        turned.y = cross(turned.z, turned.x);
    }
    return {times(plus(a, b), 0.5), turnOf(turned), {thick, thick, long_ + thick}, color, nullptr, false};
}

LookPart dot3(const Vec3& at, double size, const Color& color) { return {at, {}, {size, size, size}, color, nullptr, false}; }

std::string shortNumber(double value) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.4f", value);
    std::string result = text;
    result.erase(result.find_last_not_of('0') + 1);
    if (result.back() == '.') result.pop_back();
    return result == "-0" ? "0" : result;
}

// Nothing while the person has only typed "-" or ".".
std::optional<double> typedNumber(const std::string& text) {
    double value = 0;
    const auto read = std::from_chars(text.data(), text.data() + text.size(), value);
    return read.ec == std::errc{} && read.ptr == text.data() + text.size() ? std::optional(value) : std::nullopt;
}

// Turning adds tiny errors, which would show up as 44.99999.
Turn cleaned(Turn turn) {
    for (double* value : {&turn.x, &turn.y, &turn.z}) *value = std::round(*value * 1e5) / 1e5 + 0.0;
    return turn;
}

double distanceToLine(double x, double y, const Vec3& a, const Vec3& b) {
    const double dx = b.x - a.x, dy = b.y - a.y, whole = dx * dx + dy * dy;
    const double t = whole > 0 ? std::clamp(((x - a.x) * dx + (y - a.y) * dy) / whole, 0.0, 1.0) : 0;
    return std::hypot(x - a.x - t * dx, y - a.y - t * dy);
}

} // namespace

Viewport::Viewport(Kernel& kernel, ModelEditor& editor)
    : editor_(editor), platform_(kernel.get<Platform>()), world_(kernel.get<World>()),
      rendering_(kernel.get<Rendering>()) {
    world_.createScene(previewScene_, {.environment = "3D"});
    rendering_.cameras().add("editor-camera", [orbit = orbit_] { return std::make_unique<OrbitCamera>(orbit); });
    rendering_.show(previewScene_, "editor-camera");
    blankFloor_ = world_.createScene(blankScene_, {.environment = "3D"}).add({});
    otherOrbit_ = blankOrbit();
    for (ObjectId* object : {&floorObject_, &gridObject_, &modelObject_, &linesObject_, &marksObject_}) *object = scene().add({});
    showDark(false);

    buttons_ = kernel.messages().subscribe<MouseButtonChanged>([this](const MouseButtonChanged& m) { press(m); });
    moves_ = kernel.messages().subscribe<MouseMoved>([this](const MouseMoved& m) { moved(m.x, m.y); });
    wheel_ = kernel.messages().subscribe<MouseWheelTurned>([this](const MouseWheelTurned& m) { wheel(m.steps); });
    refresh();
}

Scene& Viewport::scene() const { return *world_.findScene(previewScene_); }

void Viewport::showDark(bool dark) {
    dark_ = dark;
    rendering_.setDaylight({.strength = dark ? 0.12 : 1, .shadows = dark}); // in full light, shadows would hide what is being worked on
    rendering_.setBackground(dark ? darkBackground : background);
    Look floor{.color = {0.55f, 0.55f, 0.58f}, .size = {}};
    if (dark) floor.parts.push_back({.position = {0, -0.06, 0}, .size = {24, 0.1, 24}, .color = floor.color});
    rendering_.setLook(previewScene_, floorObject_, floor);
    refresh();
    tell();
}

void Viewport::showBlank(bool blank) {
    if (blank == blank_) return;
    cancel();
    looking_ = Looking::no;
    if (std::exchange(flatForNow_, false)) orbit_->flat = false;
    blank_ = blank;
    std::swap(*orbit_, otherOrbit_);
    rendering_.show(blank ? blankScene_ : previewScene_, "editor-camera");
    if (blank) {
        rendering_.setDaylight({.strength = 1, .shadows = false});
        rendering_.setBackground(background);
        drawMarks();
    } else {
        showDark(dark_);
    }
}

// Only in the dark, because it takes a while to work out and would not be seen anyway.
void Viewport::shine() {
    if (stroking_ || operation_ || stretch_) return; // afterwards
    rendering_.setLights(previewScene_, modelObject_, dark_ ? lightsOf(editor_.model(), {}) : std::vector<Light>{});
}

void Viewport::tell() {
    if (onChange) onChange();
}

// ---- Drawing ----

void Viewport::refresh() {
    // An undo may have changed which points and faces there are.
    if (editor_.selected() != editedPart_) editing_ = false;
    if (!editor_.selectedPart()) sculpting_ = false;
    if (!editing_) chosen_ = {};
    if (editing_ && !operation_) {
        const Mesh mesh = activeMesh();
        const auto edges = edgesOf(mesh);
        const bool fits = std::all_of(chosen_.points.begin(), chosen_.points.end(), [&](PointId p) { return p < mesh.points.size(); }) &&
                          std::all_of(chosen_.edges.begin(), chosen_.edges.end(), [&](const Edge& e) { return edges.contains(e); }) &&
                          std::all_of(chosen_.faces.begin(), chosen_.faces.end(), [&](FaceId f) { return f < mesh.faces.size(); });
        if (!fits) chosen_ = {};
    }
    if (showsPaint()) {
        previewRig_.reset();
        showSoftPaint();
    } else if (rigging_ && (animating_ || previewing() || bent())) {
        previewRig_ = rigOf(editor_.model(), {});
        if (physics_) {
            // Something changed, so it has to be worked out again.
            std::string now = writeModel(editor_.model()) + writeClip(clips.clip());
            for (const auto& part : editor_.model().parts) now += ' ' + std::to_string(reinterpret_cast<std::uintptr_t>(part.skin.get())) + ' ' + std::to_string(reinterpret_cast<std::uintptr_t>(part.gridSkin.get()));
            if (now != simulated_) moments_.clear(), later_.reset();
            simulated_ = std::move(now);
        } else {
            moments_.clear();
            later_.reset();
        }
        showPreview();
    } else {
        previewRig_.reset();
        Look look = lookOf(editor_.model(), {});
        if (look.parts.empty()) look.size = {}; // nothing to see
        rendering_.setLook(previewScene_, modelObject_, look);
        shine();
    }
    if (beside_ && !busy() && !stretch_) placeBeside();
    drawMarks();
}

// The edge of a round brush, lying on the surface.
void Viewport::drawBrush(Look& marks, const Hit& hit, double pixels) const {
    const Vec3 one = unit(cross(hit.normal, std::abs(hit.normal.y) < 0.9 ? Vec3{0, 1, 0} : Vec3{1, 0, 0})), two = cross(hit.normal, one);
    const double wide = unitsPerPixel(hit.point) * pixels;
    Vec3 before;
    for (int i = 0; i <= 32; ++i) {
        const double angle = 2 * std::numbers::pi * i / 32;
        const Vec3 at = plus(hit.point, plus(times(one, std::cos(angle) * wide), times(two, std::sin(angle) * wide)));
        if (i > 0) marks.parts.push_back(bar(before, at, unitsPerPixel(at) * 1.5, {1, 1, 1}));
        before = at;
    }
}

// Lines, outlines and handles over the model.
void Viewport::drawMarks() {
    Look lines, marks, floor;
    lines.size = marks.size = floor.size = {};
    const auto drawFloor = [&](int reach) {
        const double wide = orbit_->distance * 0.0015;
        for (int i = -reach; i <= reach; ++i) {
            floor.parts.push_back(bar({-1.0 * reach, 0, 1.0 * i}, {1.0 * reach, 0, 1.0 * i}, wide, i == 0 ? axisColors[0] : gridColor));
            floor.parts.push_back(bar({1.0 * i, 0, -1.0 * reach}, {1.0 * i, 0, 1.0 * reach}, wide, i == 0 ? axisColors[2] : gridColor));
        }
    };
    if (blank_) {
        drawFloor(blankFloorReach);
        rendering_.setLook(blankScene_, blankFloor_, floor);
        return;
    }
    marks.onTop = true;
    const auto thick = [&](const Vec3& at, double pixels) { return unitsPerPixel(at) * pixels; };

    if (skinning_) {
        drawGuides(lines, marks);
    } else if (editing_ && editor_.selectedPart()) {
        const Mesh mesh = activeMesh();
        const auto points = selectedPoints(mesh);
        const auto edges = edgesOf(mesh);
        for (const auto& edge : edges) {
            const Vec3 &a = mesh.points[edge.first], &b = mesh.points[edge.second];
            const bool chosen = element_ == Element::edge ? chosen_.edges.contains(edge)
                                                          : points.contains(edge.first) && points.contains(edge.second);
            if (element_ != Element::face && chosen) marks.parts.push_back(bar(a, b, thick(a, 3), selectionColor));
            else lines.parts.push_back(bar(a, b, thick(a, 2), lineColor));
        }
        if (element_ == Element::point) {
            for (PointId p = 0; p < mesh.points.size(); ++p) {
                const bool chosen = points.contains(p);
                (chosen ? marks : lines).parts.push_back(dot3(mesh.points[p], thick(mesh.points[p], chosen ? 9 : 7), chosen ? selectionColor : lineColor));
            }
        }
        if (element_ == Element::face) {
            for (const auto f : chosen_.faces) {
                const auto& face = mesh.faces[f];
                Vec3 middle;
                for (std::size_t i = 0; i < face.size(); ++i) {
                    const Vec3& a = mesh.points[face[i]];
                    middle = plus(middle, times(a, 1.0 / static_cast<double>(face.size())));
                    marks.parts.push_back(bar(a, mesh.points[face[(i + 1) % face.size()]], thick(a, 3), selectionColor));
                }
                marks.parts.push_back(dot3(middle, thick(middle, 7), selectionColor));
            }
        }
    } else if (sculpting_) {
        if (sculptAt_) drawBrush(marks, *sculptAt_, sculptSize);
    } else if (showsPaint()) {
        if (softAt_) drawBrush(marks, *softAt_, softSize);
    } else if (!previewing()) {
        const Model shown = shownModel();
        for (const auto i : editor_.selection()) {
            const ModelPart& chosen = shown.parts.at(i);
            const Color color = i == editor_.selected() ? selectionColor : otherColor;
            ModelPart simple = chosen;
            if (chosen.mesh && edgesOf(*chosen.mesh).size() > mostLines) simple.mesh.reset();
            const Mesh mesh = meshOf(simple);
            for (const auto& [a, b] : edgesOf(mesh)) {
                lines.parts.push_back(bar(mesh.points[a], mesh.points[b], thick(mesh.points[a], 3), color));
            }
        }
    }

    if (rigging_ && !previewing()) drawJoints(marks);
    // Handles to pull or turn by.
    if (!skinning_ && !rigging_ && !sculpting_ && !operation_ && !stretch_ && anythingSelected() && (tool_ == Tool::move || tool_ == Tool::rotate)) {
        const Vec3 middle = pivot();
        const double reach = thick(middle, handleLength);
        for (int d = 0; d < 3; ++d) {
            const Color& color = axisColors.at(static_cast<std::size_t>(d));
            if (tool_ == Tool::move) {
                const Vec3 end = plus(middle, times(axisOf(d), reach));
                marks.parts.push_back(bar(plus(middle, times(axisOf(d), reach * handleStart)), end, thick(middle, 3), color));
                marks.parts.push_back(dot3(end, thick(middle, 11), color));
                continue;
            }
            Vec3 before;
            for (int i = 0; i <= 32; ++i) {
                const double angle = 2 * std::numbers::pi * i / 32;
                Vec3 at = middle;
                part(at, (d + 1) % 3) += std::cos(angle) * reach;
                part(at, (d + 2) % 3) += std::sin(angle) * reach;
                if (i > 0) marks.parts.push_back(bar(before, at, thick(middle, 2.5), color));
                before = at;
            }
        }
    }
    if (operation_) {
        const auto& op = *operation_;
        // The direction it is locked to.
        const bool moves = op.action != Action::loopCut && op.action != Action::boxSelect && op.action != Action::inset && op.action != Action::bevel && op.action != Action::knife;
        for (int d = 0; moves && op.axis >= 0 && d < 3; ++d) {
            if ((d == op.axis) == op.plane) continue;
            const Vec3 far_ = times(axisOf(d), orbit_->distance * 4);
            marks.parts.push_back(bar(minus(op.pivot, far_), plus(op.pivot, far_), thick(op.pivot, 1.5), axisColors.at(static_cast<std::size_t>(d))));
        }
        if (op.action == Action::knife) {
            const auto place = [&](double x, double y) {
                const Ray ray = rayAt(x, y);
                return plus(ray.from, times(ray.direction, orbit_->distance / dot(ray.direction, viewFrom(*orbit_).forward)));
            };
            const auto [x, y] = knifeSpot(op.mesh, lastX_, lastY_);
            const Vec3 end = place(x, y);
            if (op.pressed) marks.parts.push_back(bar(place(op.startX, op.startY), end, thick(end, 1.5), {1, 1, 1}));
            if (!op.waiting) marks.parts.push_back(dot3(end, thick(end, 7), {1, 1, 1}));
        }
        if (op.action == Action::boxSelect && op.pressed) {
            const auto corner = [&](double x, double y) {
                const Ray ray = rayAt(x, y);
                const Vec3 forward = viewFrom(*orbit_).forward;
                return plus(ray.from, times(ray.direction, orbit_->distance / dot(ray.direction, forward)));
            };
            const double x = lastX_, y = lastY_;
            const std::array<Vec3, 4> corners{corner(op.startX, op.startY), corner(x, op.startY), corner(x, y), corner(op.startX, y)};
            for (std::size_t i = 0; i < 4; ++i) marks.parts.push_back(bar(corners[i], corners[(i + 1) % 4], thick(corners[i], 1.5), {1, 1, 1}));
        }
    }
    // An empty scene shows the floor as well, or there would be nothing at all.
    if ((grid_ || physics_ || editor_.model().parts.empty()) && !inTerrain_) drawFloor(4);
    rendering_.setLook(previewScene_, linesObject_, lines);
    rendering_.setLook(previewScene_, marksObject_, marks);
    rendering_.setLook(previewScene_, gridObject_, floor);
}

void Viewport::showGrid(bool show) {
    grid_ = show;
    drawMarks();
}

void Viewport::setTool(Tool tool) {
    cancel();
    tool_ = tool;
    if (sculpting_) sculpt(false);
    drawMarks();
}

// ---- The camera ----

void Viewport::frame() {
    if (blank_) {
        *orbit_ = blankOrbit();
        drawMarks();
        return;
    }
    Bounds bounds = boundsOf(editor_.model());
    if (editor_.model().parts.empty()) bounds = {{-1.5, 0, -1.5}, {1.5, 1, 1.5}};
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
    const double reach = std::max(length(size) / 2, 0.2);
    orbit_->distance = std::clamp(reach / std::sin(angleShown * std::numbers::pi / 360) * (inTerrain_ ? 2 : 1.15), closest, furthest);
    drawMarks();
}

void Viewport::frameSelected() {
    if (blank_ || !anythingSelected()) {
        frame();
        return;
    }
    Model only;
    for (const auto i : editor_.selection()) only.parts.push_back(editor_.model().parts.at(i));
    const Bounds bounds = boundsOf(only);
    orbit_->focus = editing_ ? pivot() : bounds.middle();
    orbit_->distance = std::clamp(std::max(length(bounds.size()) / 2, 0.1) / std::sin(angleShown * std::numbers::pi / 360) * 1.3, closest, furthest);
    drawMarks();
}

void Viewport::turnTo(double across, double down) {
    if (std::exchange(flatForNow_, false)) orbit_->flat = false;
    orbit_->across = across;
    orbit_->down = down;
    drawMarks();
}

Vec3 Viewport::onScreen(Vec3 position) const {
    const CameraView view = viewFrom(*orbit_);
    const WindowSize size = platform_.windowSize();
    const Vec3 from = minus(position, view.eye);
    const double ahead = dot(from, view.forward);
    const double scale = size.height / 2.0 / halfAngle / (orbit_->flat ? orbit_->distance : std::max(ahead, 1e-6));
    return {size.width / 2.0 + dot(from, view.right) * scale, size.height / 2.0 - dot(from, view.up) * scale, ahead};
}

double Viewport::unitsPerPixel(const Vec3& at) const {
    const CameraView view = viewFrom(*orbit_);
    const double ahead = orbit_->flat ? orbit_->distance : std::max(dot(minus(at, view.eye), view.forward), view.nearest);
    return ahead * halfAngle * 2 / std::max(platform_.windowSize().height, 1);
}

Viewport::Ray Viewport::rayAt(double x, double y) const {
    const CameraView view = viewFrom(*orbit_);
    const WindowSize size = platform_.windowSize();
    const double scale = halfAngle / (std::max(size.height, 1) / 2.0);
    const Vec3 away = plus(times(view.right, (x - size.width / 2.0) * scale), times(view.up, (size.height / 2.0 - y) * scale));
    if (orbit_->flat) {
        // Starts well behind the eye, because a flat view can see that too.
        return {minus(plus(view.eye, times(away, orbit_->distance)), times(view.forward, furthest)), view.forward};
    }
    return {view.eye, unit(plus(view.forward, away))};
}

std::optional<Viewport::Hit> Viewport::hitBy(const Ray& ray, std::optional<std::size_t> onlyPart) const {
    std::optional<Hit> nearest;
    const Model shown = shownModel();
    const auto& parts = shown.parts;
    for (std::size_t i = 0; i < parts.size(); ++i) {
        if (onlyPart && *onlyPart != i) continue;
        const Mesh mesh = meshOf(parts[i]);
        for (FaceId f = 0; f < mesh.faces.size(); ++f) {
            const auto& face = mesh.faces[f];
            for (std::size_t k = 2; k < face.size(); ++k) {
                const Vec3& a = mesh.points[face[0]];
                const Vec3 one = minus(mesh.points[face[k - 1]], a), two = minus(mesh.points[face[k]], a);
                const Vec3 p = cross(ray.direction, two);
                const double area = dot(one, p);
                if (std::abs(area) < 1e-14) continue;
                const Vec3 from = minus(ray.from, a), q = cross(from, one);
                const double u = dot(from, p) / area, v = dot(ray.direction, q) / area, t = dot(two, q) / area;
                if (u < -1e-9 || v < -1e-9 || u + v > 1 + 1e-9 || t <= 1e-6 || (nearest && t >= nearest->distance)) continue;
                Vec3 normal = faceNormal(mesh, face);
                if (dot(normal, ray.direction) > 0) normal = times(normal, -1); // the back of a thin sheet
                nearest = Hit{i, f, t, plus(ray.from, times(ray.direction, t)), normal};
            }
        }
    }
    return nearest;
}

// ---- Selecting ----

bool Viewport::anythingSelected() const { return editing_ ? elementsSelected() > 0 : !editor_.selection().empty(); }

std::size_t Viewport::elementsSelected() const {
    return element_ == Element::point ? chosen_.points.size() : element_ == Element::edge ? chosen_.edges.size() : chosen_.faces.size();
}

Mesh Viewport::activeMesh() const { return meshOf(*editor_.selectedPart()); }

std::set<PointId> Viewport::selectedPoints(const Mesh& mesh) const {
    if (element_ == Element::point) return chosen_.points;
    std::set<PointId> points;
    if (element_ == Element::edge) {
        for (const auto& [a, b] : chosen_.edges) points.insert({a, b});
    } else {
        for (const auto f : chosen_.faces) points.insert(mesh.faces.at(f).begin(), mesh.faces.at(f).end());
    }
    return points;
}

// In point and edge mode, the faces whose corners are all selected.
std::set<FaceId> Viewport::selectedFaces(const Mesh& mesh) const {
    if (element_ == Element::face) return chosen_.faces;
    const auto points = selectedPoints(mesh);
    std::set<FaceId> faces;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) {
        const auto& face = mesh.faces[f];
        if (std::all_of(face.begin(), face.end(), [&](PointId p) { return points.contains(p); })) faces.insert(f);
    }
    return faces;
}

std::set<Edge> Viewport::selectedEdges(const Mesh& mesh) const {
    if (element_ == Element::edge) return chosen_.edges;
    std::set<Edge> edges;
    if (element_ == Element::face) {
        for (const auto f : chosen_.faces) {
            const auto& face = mesh.faces.at(f);
            for (std::size_t i = 0; i < face.size(); ++i) edges.insert(edgeOf(face[i], face[(i + 1) % face.size()]));
        }
        return edges;
    }
    for (const auto& edge : edgesOf(mesh)) {
        if (chosen_.points.contains(edge.first) && chosen_.points.contains(edge.second)) edges.insert(edge);
    }
    return edges;
}

// The middle of whatever is selected.
Vec3 Viewport::pivot() const {
    Vec3 sum;
    double count = 0;
    if (editing_) {
        const Mesh mesh = activeMesh();
        for (const auto p : selectedPoints(mesh)) {
            sum = plus(sum, mesh.points.at(p));
            ++count;
        }
    } else {
        for (const auto i : editor_.selection()) {
            sum = plus(sum, editor_.model().parts.at(i).position);
            ++count;
        }
    }
    return count > 0 ? times(sum, 1 / count) : sum;
}

void Viewport::editShape(bool on) {
    cancel();
    if (on && !editor_.selected() && editor_.model().parts.size() == 1) editor_.select(0);
    editing_ = on && !skinning_ && editor_.selectedPart();
    if (editing_) sculpting_ = false;
    if (editing_) editor_.select(editedPart_ = *editor_.selected()); // one part at a time
    chosen_ = {};
    refresh();
}

void Viewport::setElement(Element element) {
    cancel();
    if (editing_ && element != element_) {
        // Carry the selection over.
        const Mesh mesh = activeMesh();
        Elements next;
        next.points = selectedPoints(mesh);
        for (const auto& edge : edgesOf(mesh)) {
            if (next.points.contains(edge.first) && next.points.contains(edge.second)) next.edges.insert(edge);
        }
        next.faces = selectedFaces(mesh);
        chosen_ = std::move(next);
    }
    element_ = element;
    refresh();
}

void Viewport::selectAll() {
    if (editing_) {
        const Mesh mesh = activeMesh();
        for (PointId p = 0; p < mesh.points.size(); ++p) chosen_.points.insert(p);
        chosen_.edges = edgesOf(mesh);
        for (FaceId f = 0; f < mesh.faces.size(); ++f) chosen_.faces.insert(f);
    } else {
        ModelEditor::Selection all(editor_.model().parts.size());
        for (std::size_t i = 0; i < all.size(); ++i) all[i] = i;
        editor_.select(std::move(all));
    }
    refresh();
}

void Viewport::selectNone() {
    chosen_ = {};
    if (!editing_) editor_.select(std::nullopt);
    refresh();
}

// Whether a position on the shape is not hidden behind another side of it.
bool Viewport::visible(const Vec3& point) const {
    const Vec3 at = onScreen(point);
    const Ray ray = rayAt(at.x, at.y);
    const auto hit = hitBy(ray, editor_.selected());
    return !hit || hit->distance > dot(minus(point, ray.from), ray.direction) - orbit_->distance * 0.004;
}

std::optional<Edge> Viewport::edgeUnder(double x, double y, const Mesh& mesh, double reach) const {
    std::vector<std::pair<double, Edge>> near_;
    for (const auto& edge : edgesOf(mesh)) {
        const double away = distanceToLine(x, y, onScreen(mesh.points[edge.first]), onScreen(mesh.points[edge.second]));
        if (away <= reach) near_.emplace_back(away, edge);
    }
    std::sort(near_.begin(), near_.end());
    for (const auto& [away, edge] : near_) {
        if (visible(times(plus(mesh.points[edge.first], mesh.points[edge.second]), 0.5))) return edge;
    }
    return std::nullopt;
}

// True when something was under the mouse.
bool Viewport::pickElement(int x, int y, bool adding) {
    const Mesh mesh = activeMesh();
    const auto choose = [&](auto& set, const auto& item) {
        const bool had = set.contains(item);
        if (!adding && !had) chosen_ = {};
        if (adding && had) set.erase(item);
        else set.insert(item);
    };
    if (element_ == Element::point) {
        std::optional<PointId> best;
        double nearest = pickReach;
        for (PointId p = 0; p < mesh.points.size(); ++p) {
            const Vec3 at = onScreen(mesh.points[p]);
            const double away = std::hypot(at.x - x, at.y - y);
            if (away < nearest && visible(mesh.points[p])) {
                nearest = away;
                best = p;
            }
        }
        if (best) choose(chosen_.points, *best);
        return best.has_value();
    }
    if (element_ == Element::edge) {
        const auto edge = edgeUnder(x, y, mesh, pickReach);
        if (edge) choose(chosen_.edges, *edge);
        return edge.has_value();
    }
    const auto hit = hitBy(rayAt(x + 0.5, y + 0.5), editor_.selected());
    if (hit) choose(chosen_.faces, hit->face);
    return hit.has_value();
}

void Viewport::finishBoxSelect() {
    const Operation op = *operation_;
    operation_.reset();
    const auto inside = [&](const Vec3& point) {
        const Vec3 at = onScreen(point);
        return at.z > 0 && at.x >= std::min<double>(op.startX, lastX_) && at.x <= std::max<double>(op.startX, lastX_) &&
               at.y >= std::min<double>(op.startY, lastY_) && at.y <= std::max<double>(op.startY, lastY_);
    };
    if (editing_) {
        if (!op.adding) chosen_ = {};
        const Mesh mesh = activeMesh();
        for (PointId p = 0; p < mesh.points.size(); ++p) {
            if (inside(mesh.points[p])) chosen_.points.insert(p);
        }
        for (const auto& edge : edgesOf(mesh)) {
            if (inside(times(plus(mesh.points[edge.first], mesh.points[edge.second]), 0.5))) chosen_.edges.insert(edge);
        }
        for (FaceId f = 0; f < mesh.faces.size(); ++f) {
            Vec3 middle;
            for (const auto p : mesh.faces[f]) middle = plus(middle, times(mesh.points[p], 1.0 / static_cast<double>(mesh.faces[f].size())));
            if (inside(middle)) chosen_.faces.insert(f);
        }
    } else {
        auto parts = op.adding ? editor_.selection() : ModelEditor::Selection{};
        for (std::size_t i = 0; i < editor_.model().parts.size(); ++i) {
            if (inside(editor_.model().parts[i].position) && std::find(parts.begin(), parts.end(), i) == parts.end()) parts.push_back(i);
        }
        editor_.select(std::move(parts));
    }
}

// ---- Actions that follow the mouse ----

void Viewport::begin(Action action, bool fromButton) {
    cancel();
    beginBy(action, false, -1);
    if (operation_) operation_->waiting = fromButton;
    refresh();
    tell();
}

void Viewport::beginBy(Action action, bool drag, int axis) {
    Operation op;
    op.action = action;
    op.start = editor_.model();
    op.selection = editor_.selection();
    op.before = chosen_;
    op.startX = lastX_;
    op.startY = lastY_;
    op.releaseEnds = drag;
    op.axis = axis;
    const bool shapeOnly = action == Action::extrude || action == Action::inset || action == Action::loopCut || action == Action::bevel || action == Action::knife;
    if (shapeOnly && !editing_) return;
    if (action != Action::boxSelect && action != Action::loopCut && action != Action::knife && !anythingSelected()) return;
    op.pivot = op.grabbed = pivot();

    if (action == Action::duplicate) {
        if (editing_) return; // copying faces inside a shape is not something this can do yet
        std::tie(op.start, op.selection) = editor_.doubled();
        editor_.beginDrag();
        editor_.drag(op.start, op.selection);
        operation_ = std::move(op);
        update();
        return;
    }
    if (editing_ && action != Action::boxSelect) {
        op.mesh = activeMesh();
        op.points = selectedPoints(op.mesh);
        if (action == Action::extrude) {
            const auto faces = selectedFaces(op.mesh);
            if (faces.empty() && element_ != Element::edge) return;
            Changed changed = faces.empty() ? extrudeEdges(op.mesh, chosen_.edges) : extrudeFaces(op.mesh, faces);
            Elements pulledOut = elementsOf(changed);
            op.mesh = std::move(changed.mesh);
            Vec3 out;
            for (const auto f : changed.faces) out = plus(out, faceNormal(op.mesh, op.mesh.faces.at(f)));
            if (length(out) > 1e-6) op.along = unit(out);
            chosen_ = std::move(pulledOut);
            op.points = selectedPoints(op.mesh);
        }
        if (action == Action::inset && selectedFaces(op.mesh).empty()) return;
        if (action == Action::bevel && selectedEdges(op.mesh).empty()) return;
    }
    if (action != Action::boxSelect) editor_.beginDrag();
    op.chosen = chosen_;
    operation_ = std::move(op);
    update();
}

void Viewport::update() {
    if (!operation_) return;
    Operation& op = *operation_;
    switch (op.action) {
    case Action::move:
    case Action::duplicate:
    case Action::extrude: updateMove(op); break;
    case Action::rotate: updateRotate(op); break;
    case Action::scale: updateScale(op); break;
    case Action::inset: {
        const Vec3 middle = onScreen(op.pivot);
        const double pulled = std::hypot(op.startX - middle.x, op.startY - middle.y) - std::hypot(lastX_ - middle.x, lastY_ - middle.y);
        const double amount = op.typed.empty() ? editor_.snap(op.waiting ? 0 : pulled * unitsPerPixel(op.pivot)) : typedNumber(op.typed).value_or(0);
        chosen_ = op.before;
        op.moved = amount > 0;
        Model model = op.start;
        ModelPart& part = model.parts.at(op.selection.back());
        if (op.moved) {
            const Changed changed = insetFaces(op.mesh, selectedFaces(op.mesh), amount);
            putShape(part, changed.mesh, elementsOf(changed), !part.mesh || !part.skin); // fitted each time, unless that is slow
        }
        editor_.drag(std::move(model));
        op.status = "Inset  " + shortNumber(std::max(amount, 0.0));
        break;
    }
    case Action::loopCut: {
        const auto edge = op.waiting ? std::nullopt : edgeUnder(lastX_, lastY_, op.mesh, 60);
        op.moved = edge.has_value();
        Model model = op.start;
        ModelPart& part = model.parts.at(op.selection.back());
        chosen_ = {};
        if (edge) {
            const Changed changed = loopCut(op.mesh, *edge, op.cuts);
            putShape(part, changed.mesh, elementsOf(changed));
        }
        editor_.drag(std::move(model));
        op.status = "Loop cut  " + std::to_string(op.cuts) + (op.cuts == 1 ? " cut" : " cuts") +
                    ". Point at an edge. The wheel changes how many.";
        break;
    }
    case Action::bevel: {
        const Vec3 middle = onScreen(op.pivot);
        const double pulled = std::hypot(lastX_ - middle.x, lastY_ - middle.y) - std::hypot(op.startX - middle.x, op.startY - middle.y);
        const double amount = op.typed.empty() ? editor_.snap(op.waiting ? 0 : pulled * unitsPerPixel(op.pivot)) : typedNumber(op.typed).value_or(0);
        chosen_ = op.before;
        op.moved = false;
        Model model = op.start;
        if (amount > 0) {
            ModelPart& part = model.parts.at(op.selection.back());
            const Changed changed = bevelEdges(op.mesh, selectedEdges(op.mesh), amount, op.cuts);
            op.moved = !changed.faces.empty();
            if (op.moved) {
                putShape(part, changed.mesh, elementsOf(changed), !part.mesh || !part.skin);
            }
        }
        editor_.drag(std::move(model));
        op.status = "Bevel  " + shortNumber(std::max(amount, 0.0)) + (op.cuts == 1 ? "" : ", " + std::to_string(op.cuts) + " steps") + ". The wheel makes it rounder.";
        break;
    }
    case Action::knife: updateKnife(op); break;
    case Action::boxSelect:
        op.status = op.pressed ? "Box select" : "Box select. Drag a box around what you want.";
        break;
    }
    if (!op.releaseEnds && op.action != Action::boxSelect) op.status += "     Click to finish, or Esc to cancel";
}

std::pair<double, double> Viewport::knifeSpot(const Mesh& mesh, double x, double y) const {
    std::pair<double, double> best{x, y};
    double nearest = pickReach;
    const auto look = [&](const Vec3& point) {
        const Vec3 at = onScreen(point);
        const double away = std::hypot(at.x - x, at.y - y);
        if (at.z > 0 && away < nearest && visible(point)) nearest = away, best = {at.x, at.y};
    };
    for (const auto& point : mesh.points) look(point);
    if (nearest < pickReach) return best; // corners come first
    for (const auto& [a, b] : edgesOf(mesh)) look(times(plus(mesh.points[a], mesh.points[b]), 0.5));
    return best;
}

// The line on the screen cuts straight away from the camera.
void Viewport::updateKnife(Operation& op) {
    Model model = op.start;
    editor_.drag(model); // the shape as it was, for finding what is under the line
    chosen_ = {};
    op.moved = false;
    op.status = std::string(op.pressed ? "Knife. Click where the cut ends." : "Knife. Click where the cut starts.") +
                (op.through ? " It goes all the way through (C)." : " It cuts what you see. Press C to cut all the way through.");
    if (!op.pressed) return;
    const auto [x, y] = knifeSpot(op.mesh, lastX_, lastY_);
    const double long_ = std::hypot(x - op.startX, y - op.startY);
    if (long_ < 2) return;
    const Ray from = rayAt(op.startX, op.startY), to = rayAt(x, y);
    const Vec3 normal = cross(from.direction, minus(plus(to.from, times(to.direction, orbit_->distance)), from.from));
    if (length(normal) < 1e-12) return;
    std::set<FaceId> faces;
    if (op.through) {
        for (FaceId f = 0; f < op.mesh.faces.size(); ++f) faces.insert(f);
    } else {
        const int looks = std::clamp(static_cast<int>(long_ / 3), 8, 300);
        for (int i = 0; i < looks; ++i) {
            const double along = (i + 0.5) / looks;
            if (const auto hit = hitBy(rayAt(op.startX + (x - op.startX) * along, op.startY + (y - op.startY) * along), op.selection.back())) faces.insert(hit->face);
        }
    }
    const Changed changed = cutFaces(op.mesh, faces, from.from, unit(normal));
    if (changed.edges.empty()) return;
    op.moved = true;
    ModelPart& part = model.parts.at(op.selection.back());
    putShape(part, changed.mesh, elementsOf(changed));
    editor_.drag(std::move(model));
}

void Viewport::updateMove(Operation& op) {
    const auto snapped = [&](double value) { return editor_.snap(value); };
    const auto typed = typedNumber(op.typed);
    Vec3 by;
    std::string words;
    const Ray from = rayAt(op.startX, op.startY), to = rayAt(lastX_, lastY_);
    // How far along a line through the grabbed spot the mouse is, going by how that line looks in the picture.
    const auto alongLine = [&](double x, double y, const Vec3& way) -> std::optional<double> {
        const Vec3 a = onScreen(op.grabbed), b = onScreen(plus(op.grabbed, times(way, orbit_->distance * 0.01)));
        const double dx = b.x - a.x, dy = b.y - a.y, whole = dx * dx + dy * dy;
        if (whole < 0.01) return std::nullopt; // it points at the camera
        const double t = ((x - a.x) * dx + (y - a.y) * dy) / whole;
        const Ray ray = rayAt(a.x + t * dx, a.y + t * dy);
        const Vec3 between = minus(op.grabbed, ray.from);
        const double slant = dot(way, ray.direction), apart = 1 - slant * slant;
        if (apart < 1e-4) return std::nullopt;
        return (slant * dot(ray.direction, between) - dot(way, between)) / apart;
    };
    const auto slide = [&](const Vec3& way) {
        if (typed) return *typed;
        const auto a = alongLine(op.startX, op.startY, way), b = alongLine(lastX_, lastY_, way);
        return a && b && !op.waiting ? snapped(*b - *a) : 0.0;
    };
    if (op.axis >= 0 && !op.plane) {
        const double amount = slide(axisOf(op.axis));
        by = times(axisOf(op.axis), amount);
        words = std::string(axisNames.at(static_cast<std::size_t>(op.axis))) + " " + shortNumber(amount);
    } else if (op.axis < 0 && op.along) {
        const double amount = slide(*op.along);
        by = times(*op.along, amount);
        words = shortNumber(amount);
    } else {
        // Slides on the flat surface that faces the camera most, or the one it is locked to.
        const int flat = op.plane ? op.axis : mostAlong(viewFrom(*orbit_).forward);
        const auto onFlat = [&](const Ray& ray) -> std::optional<Vec3> {
            const double speed = part(ray.direction, flat);
            if (std::abs(speed) < 1e-6) return std::nullopt;
            const double t = part(minus(op.grabbed, ray.from), flat) / speed;
            if (t <= 0 || t > furthest * 4) return std::nullopt;
            return plus(ray.from, times(ray.direction, t));
        };
        const auto a = onFlat(from), b = onFlat(to);
        if (typed) by.x = *typed;
        else if (a && b && !op.waiting) by = minus(*b, *a);
        for (int d = 0; d < 3; ++d) {
            part(by, d) = d == flat && !typed ? 0 : typed ? part(by, d) : snapped(part(by, d));
            if (d != flat) words += (words.empty() ? "" : "  ") + std::string(axisNames.at(static_cast<std::size_t>(d))) + " " + shortNumber(part(by, d));
        }
    }
    op.moved = by != Vec3{};
    Model model = op.start;
    if (editing_) {
        Mesh mesh = op.mesh;
        for (const auto p : op.points) mesh.points.at(p) = plus(mesh.points[p], by);
        ModelPart& active = model.parts.at(op.selection.back());
        chosen_ = op.chosen;
        if (op.moved || op.action == Action::extrude) putShape(active, mesh, op.chosen);
        editor_.drag(std::move(model));
    } else {
        for (const auto i : op.selection) model.parts.at(i).position = plus(model.parts[i].position, by);
        editor_.drag(std::move(model), op.selection);
    }
    op.status = (op.action == Action::extrude ? "Extrude  " : op.action == Action::duplicate ? "Duplicate  " : "Move  ") + words;
}

void Viewport::updateRotate(Operation& op) {
    const Vec3 forward = viewFrom(*orbit_).forward;
    const int axis = op.axis >= 0 ? op.axis : mostAlong(forward);
    double angle = 0;
    if (const auto typed = typedNumber(op.typed)) {
        angle = *typed;
    } else if (!op.waiting && op.typed.empty()) {
        const Vec3 middle = onScreen(op.pivot);
        const double before = std::atan2(middle.y - op.startY, op.startX - middle.x);
        const double after = std::atan2(middle.y - lastY_, lastX_ - middle.x);
        angle = std::remainder(after - before, 2 * std::numbers::pi) * 180 / std::numbers::pi;
        if (part(forward, axis) < 0) angle = -angle;
        if (editor_.step > 0) angle = std::round(angle / turnStep) * turnStep;
    }
    op.moved = angle != 0;
    Turn by;
    (axis == 0 ? by.x : axis == 1 ? by.y : by.z) = angle;
    const Rotation turned = rotation(by);
    const auto around = [&](const Vec3& point) { return plus(op.pivot, apply(turned, minus(point, op.pivot))); };
    Model model = op.start;
    if (editing_) {
        Mesh mesh = op.mesh;
        for (const auto p : op.points) mesh.points.at(p) = around(mesh.points[p]);
        chosen_ = op.chosen;
        if (op.moved) putShape(model.parts.at(op.selection.back()), mesh, op.chosen);
    } else if (op.moved) {
        for (const auto i : op.selection) {
            ModelPart& piece = model.parts.at(i);
            piece.position = around(piece.position);
            piece.turn = cleaned(turnOf(combine(turned, rotation(piece.turn))));
        }
    }
    editor_.drag(std::move(model));
    op.status = "Rotate  " + std::string(axisNames.at(static_cast<std::size_t>(axis))) + " " + shortNumber(angle) + " degrees";
}

void Viewport::updateScale(Operation& op) {
    double factor = 1;
    if (const auto typed = typedNumber(op.typed)) {
        factor = *typed > 0 ? *typed : 1;
    } else if (!op.waiting && op.typed.empty()) {
        const Vec3 middle = onScreen(op.pivot);
        const double before = std::max(std::hypot(op.startX - middle.x, op.startY - middle.y), 10.0);
        factor = std::hypot(lastX_ - middle.x, lastY_ - middle.y) / before;
        if (editor_.step > 0) factor = std::round(factor / scaleStep) * scaleStep;
        factor = std::clamp(factor, scaleStep, 100.0);
    }
    op.moved = factor != 1;
    Vec3 by{1, 1, 1};
    for (int d = 0; d < 3; ++d) {
        if (op.axis < 0 || (d == op.axis) != op.plane) part(by, d) = factor;
    }
    const auto around = [&](Vec3 point) {
        for (int d = 0; d < 3; ++d) part(point, d) = part(op.pivot, d) + (part(point, d) - part(op.pivot, d)) * part(by, d);
        return point;
    };
    Model model = op.start;
    if (editing_) {
        Mesh mesh = op.mesh;
        for (const auto p : op.points) mesh.points.at(p) = around(mesh.points[p]);
        chosen_ = op.chosen;
        if (op.moved) putShape(model.parts.at(op.selection.back()), mesh, op.chosen);
    } else if (op.moved) {
        for (const auto i : op.selection) {
            ModelPart& piece = model.parts.at(i);
            piece.position = around(piece.position);
            // A turned part stretches along its own direction that is closest to the chosen one.
            const Rotation turned = rotation(piece.turn);
            const std::array<Vec3, 3> own{turned.x, turned.y, turned.z};
            for (int d = 0; d < 3; ++d) {
                part(piece.size, d) = std::max(part(piece.size, d) * part(by, mostAlong(own.at(static_cast<std::size_t>(d)))), 0.001);
            }
        }
    }
    editor_.drag(std::move(model));
    op.status = "Scale  " + std::string(op.axis < 0 ? "" : std::string(op.plane ? "all but " : "") + axisNames.at(static_cast<std::size_t>(op.axis)) + " ") + shortNumber(factor);
}

void Viewport::confirm() {
    if (!operation_) return;
    if (operation_->action == Action::boxSelect) {
        if (operation_->pressed) finishBoxSelect();
        else operation_.reset();
    } else if (!operation_->moved && operation_->action != Action::duplicate) {
        const auto clicked = operation_->clicked;
        const bool clickedShape = operation_->clickedShape;
        cancel(); // nothing happened, so leave no hidden copies behind
        // A click on one of several selected things chooses only that one.
        if (clicked) {
            editor_.select(*clicked);
        } else if (clickedShape) {
            const Elements before = std::exchange(chosen_, {});
            if (!pickElement(lastX_, lastY_, false)) chosen_ = before;
        } else {
            return;
        }
    } else {
        if (editing_ && (operation_->action == Action::inset || operation_->action == Action::bevel)) {
            // The skin was fitted while the size was still changing.
            const std::size_t i = operation_->selection.back();
            Model model = editor_.model();
            model.parts.at(i) = withMesh(operation_->start.parts.at(i), activeMesh(), true);
            editor_.drag(std::move(model));
        }
        operation_.reset();
        editor_.endDrag();
    }
    refresh();
    tell();
}

void Viewport::cancel() {
    if (sculptStroke_) {
        sculptStroke_.reset();
        editor_.cancelDrag();
    }
    if (softLast_) {
        softLast_.reset();
        editor_.cancelDrag();
    }
    if (jointDrag_) {
        jointDrag_.reset();
        editor_.cancelDrag();
    }
    if (bendDrag_) {
        if (animating_) clips.endDrag();
        bendDrag_.reset();
    }
    attachDrag_.reset();
    if (stroking_) {
        stroking_ = false;
        strokes_.clear();
        shapes_.clear();
        alike_.clear();
        editor_.cancelDrag();
    }
    if (stretch_) {
        stretch_.reset();
        editor_.cancelDrag();
    }
    if (operation_) {
        chosen_ = operation_->before;
        operation_.reset();
        editor_.cancelDrag();
    }
    refresh();
    tell();
}

std::string Viewport::status() const { return operation_ ? operation_->status : skinning_ ? (said_.empty() ? hover_ : said_) : note_; }

// What to select after a tool, in the way of every mode.
Viewport::Elements Viewport::elementsOf(const Changed& changed) {
    Elements result{{}, changed.edges, changed.faces};
    for (const auto f : changed.faces) {
        const auto& face = changed.mesh.faces.at(f);
        for (std::size_t i = 0; i < face.size(); ++i) result.edges.insert(edgeOf(face[i], face[(i + 1) % face.size()]));
    }
    for (const auto& [a, b] : result.edges) result.points.insert({a, b});
    return result;
}

namespace {

using PlaceKey = std::array<long long, 3>;
PlaceKey keyOf(const Vec3& p) { return {std::llround(p.x * 1e6), std::llround(p.y * 1e6), std::llround(p.z * 1e6)}; }

} // namespace

void Viewport::putShape(ModelPart& part, const Mesh& mesh, const Elements& chosen, bool finished) {
    chosen_ = chosen;
    if (!part.symmetric) {
        part = withMesh(part, mesh, finished);
        return;
    }
    // The half with the selection is the one that was changed.
    const Vec3 normal = rotation(part.turn).x;
    double side = 0;
    for (const auto p : chosen.points) side += dot(minus(mesh.points.at(p), part.position), normal);
    const Mesh both = symmetric(mesh, part.position, normal, side > -1e-6);
    part = withMesh(part, both, finished);

    // The same things have other numbers now.
    std::set<PlaceKey> places;
    for (const auto p : chosen.points) places.insert(keyOf(mesh.points[p]));
    chosen_ = {};
    for (PointId p = 0; p < both.points.size(); ++p) {
        if (places.contains(keyOf(both.points[p]))) chosen_.points.insert(p);
    }
    std::set<std::pair<PlaceKey, PlaceKey>> lines;
    for (const auto& [a, b] : chosen.edges) lines.insert(std::minmax(keyOf(mesh.points.at(a)), keyOf(mesh.points.at(b))));
    for (const auto& edge : edgesOf(both)) {
        if (lines.contains(std::minmax(keyOf(both.points[edge.first]), keyOf(both.points[edge.second])))) chosen_.edges.insert(edge);
    }
    std::set<std::set<PlaceKey>> areas;
    std::vector<FaceId> halved; // faces that lie on both sides, and are two faces now
    for (const auto f : chosen.faces) {
        std::set<PlaceKey> corners;
        bool front = false, behind = false;
        for (const auto p : mesh.faces.at(f)) {
            corners.insert(keyOf(mesh.points[p]));
            const double away = dot(minus(mesh.points[p], part.position), normal);
            front = front || away > 1e-6;
            behind = behind || away < -1e-6;
        }
        if (front && behind) halved.push_back(f);
        areas.insert(std::move(corners));
    }
    for (FaceId f = 0; f < both.faces.size(); ++f) {
        std::set<PlaceKey> corners;
        Vec3 middle;
        for (const auto p : both.faces[f]) {
            corners.insert(keyOf(both.points[p]));
            middle = plus(middle, times(both.points[p], 1.0 / static_cast<double>(both.faces[f].size())));
        }
        const bool same = areas.contains(corners) || std::any_of(halved.begin(), halved.end(), [&](FaceId old) {
            const auto& face = mesh.faces[old];
            return dot(faceNormal(mesh, face), faceNormal(both, both.faces[f])) > 0.9999 &&
                   nearestOnFace(mesh, face, std::vector<PicturePoint>(face.size()), middle).distance2 < 1e-10;
        });
        if (same) chosen_.faces.insert(f);
    }
}

void Viewport::keepSymmetric(bool on) {
    if (!editor_.selectedPart() || busy()) return;
    ModelPart part = *editor_.selectedPart();
    part.symmetric = on;
    if (on) putShape(part, meshOf(part), chosen_, true);
    editor_.change(part);
    refresh();
    tell();
}

void Viewport::commitShape(const Changed& changed) {
    ModelPart part = *editor_.selectedPart();
    putShape(part, changed.mesh, elementsOf(changed));
    editor_.change(part);
    refresh();
    tell();
}

void Viewport::mergeSelected(bool onlyClose) {
    if (!editing_ || busy()) return;
    const Mesh mesh = activeMesh();
    auto points = selectedPoints(mesh);
    if (onlyClose && points.empty()) {
        for (PointId p = 0; p < mesh.points.size(); ++p) points.insert(p);
    }
    const Changed changed = onlyClose ? mergeClose(mesh, points, 0.01) : mergePoints(mesh, points);
    if (changed.mesh.faces.empty()) return; // nothing would be left
    if (changed.mesh.faces == mesh.faces) return;
    commitShape(changed);
}

void Viewport::separateSelected() {
    if (!editing_ || busy()) return;
    const auto faces = selectedFaces(activeMesh());
    if (faces.empty() || faces.size() >= activeMesh().faces.size()) return;
    editor_.separate(faces);
    editShape(false);
    tell();
}

void Viewport::subdivideSelected() {
    if (!editing_ || busy()) return;
    const Mesh mesh = activeMesh();
    const auto faces = selectedFaces(mesh);
    if (faces.empty() || mesh.faces.size() > 5000) return;
    commitShape(subdivide(mesh, faces));
}

void Viewport::removeSelected() {
    if (busy()) return;
    if (!editing_) {
        editor_.remove();
    } else if (elementsSelected() > 0) {
        const Mesh mesh = activeMesh();
        std::set<FaceId> faces = chosen_.faces;
        if (element_ != Element::face) {
            // Every face that touches the selection.
            faces.clear();
            for (FaceId f = 0; f < mesh.faces.size(); ++f) {
                const auto& face = mesh.faces[f];
                for (std::size_t i = 0; i < face.size(); ++i) {
                    if (element_ == Element::point ? chosen_.points.contains(face[i])
                                                   : chosen_.edges.contains(edgeOf(face[i], face[(i + 1) % face.size()]))) faces.insert(f);
                }
            }
        }
        if (faces.size() >= mesh.faces.size()) return; // delete the whole part instead
        commitShape(removeFaces(mesh, faces));
        return;
    }
    refresh();
    tell();
}

// ---- Keys ----

bool Viewport::key(const std::string& name, bool shift, bool ctrl, bool alt) {
    if (operation_) {
        Operation& op = *operation_;
        if (name == "escape") {
            cancel();
        } else if (name == "enter" || name == "space") {
            confirm();
        } else if (name == "c" && op.action == Action::knife) {
            op.through = !op.through;
        } else if (name == "x" || name == "y" || name == "z") {
            const int axis = name[0] - 'x';
            const bool again = op.axis == axis && op.plane == shift;
            op.axis = again ? -1 : axis;
            op.plane = !again && shift;
        } else if (name == "backspace") {
            if (!op.typed.empty()) op.typed.pop_back();
        } else if (name == "minus") {
            op.typed = op.typed.starts_with("-") ? op.typed.substr(1) : "-" + op.typed;
        } else if ((name == "period" || name == "numperiod") && op.typed.find('.') == std::string::npos) {
            op.typed += ".";
        } else if (name.size() == 1 || (name.size() == 4 && name.starts_with("num"))) {
            if (const char digit = name.back(); digit >= '0' && digit <= '9' && op.typed.size() < 12) op.typed += digit;
        }
        update();
        refresh();
        tell();
        return true; // nothing else happens until this is done
    }

    if (blank_ && name != "home" && !name.starts_with("num")) return false; // the rest is about the model
    const std::string held = std::string(ctrl ? "ctrl+" : "") + (shift ? "shift+" : "") + (alt ? "alt+" : "") + name;
    const auto look = [&](double across, double down) {
        const bool wasFlat = orbit_->flat && !flatForNow_;
        turnTo(across, down);
        orbit_->flat = true;
        flatForNow_ = !wasFlat;
        drawMarks();
    };
    if (!blank_ && skinning_) {
        const auto choose = [&](SkinTool tool) { chooseSkinTool(tool); };
        if (held == "escape") cancel();
        else if (held == "b") paintShape = PaintShape::free, choose(SkinTool::brush);
        else if (held == "l" || held == "u" || held == "shift+u") {
            paintShape = held == "l" ? PaintShape::line : held == "u" ? PaintShape::box : PaintShape::filledBox;
            if (skinTool != SkinTool::erase) choose(SkinTool::brush);
        }
        else if (held == "r") return turnFace(), true;
        else if (held == "f" || held == "shift+f") return flipFace(held != "f"), true;
        else if (held == "e") choose(SkinTool::erase);
        else if (held == "g") choose(SkinTool::fill);
        else if (held == "i") choose(SkinTool::pick);
        else if (held == "t") choose(SkinTool::grid);
        else if (held == "ctrl+c") return copyFace(), true;
        else if (held == "ctrl+v") return pasteFace(), true;
        else if (held != "home" && held != "period" && held.find("num") == std::string::npos) return false; // the rest is about shapes
        if (held == "escape" || held.size() == 1 || held == "shift+u") {
            tell();
            return true;
        }
    }
    if (!blank_ && rigging_ && held != "home" && held != "period" && held.find("num") == std::string::npos) {
        if (animating_ && held == "space") {
            play(!playing_);
            return true;
        }
        if (held != "escape") return false; // the rest is about shapes
        selectNone();
        tell();
        return true;
    }
    if (sculpting_ && (held == "escape" || held == "tab")) {
        sculpt(false);
        if (held == "tab") editShape(true);
        tell();
        return true;
    }
    if (sculpting_ && held != "home" && held != "period" && held.find("num") == std::string::npos) return false; // the rest is for whole parts
    if (held == "g") begin(Action::move);
    else if (held == "r") begin(Action::rotate);
    else if (held == "s") begin(Action::scale);
    else if (held == "b") begin(Action::boxSelect);
    else if (held == "shift+d") begin(Action::duplicate);
    else if (held == "a") selectAll();
    else if (held == "alt+a" || held == "escape") selectNone();
    else if (held == "x" || held == "delete") removeSelected();
    else if (held == "tab") editShape(!editing_);
    else if (held == "home") frame();
    else if (held == "period" || held == "numperiod") frameSelected();
    else if (held == "num1") look(0, 0);
    else if (held == "ctrl+num1") look(180, 0);
    else if (held == "num3") look(-90, 0);
    else if (held == "ctrl+num3") look(90, 0);
    else if (held == "num7") look(0, 89);
    else if (held == "ctrl+num7") look(0, -89);
    else if (held == "num5") orbit_->flat = !orbit_->flat, flatForNow_ = false, drawMarks();
    else if (editing_ && held == "1") setElement(Element::point);
    else if (editing_ && held == "2") setElement(Element::edge);
    else if (editing_ && held == "3") setElement(Element::face);
    else if (editing_ && held == "e") begin(Action::extrude);
    else if (editing_ && held == "i") begin(Action::inset);
    else if (editing_ && held == "ctrl+r") begin(Action::loopCut);
    else if (editing_ && held == "ctrl+b") begin(Action::bevel);
    else if (editing_ && held == "k") begin(Action::knife);
    else if (editing_ && held == "m") mergeSelected();
    else if (editing_ && held == "p") separateSelected();
    else if (!editing_ && held == "ctrl+j") editor_.join(), refresh();
    else return false;
    tell();
    return true;
}

// ---- The mouse ----

bool Viewport::selectAt(int x, int y) {
    if (blank_) return false;
    bool found = false;
    if (editing_) {
        found = pickElement(x, y, false);
    } else if (const auto hit = hitBy(rayAt(x + 0.5, y + 0.5))) {
        found = true;
        if (skinning_ || !editor_.isSelected(hit->part)) editor_.select(hit->part);
        if (skinning_) {
            const auto* use = gridOn(editor_.model().parts.at(hit->part), hit->face);
            activeGridPart_ = hit->part;
            activeGrid_ = use ? use->grid : -1;
        }
    }
    refresh();
    tell();
    return found;
}

int Viewport::handleUnder(int x, int y) const {
    if (!anythingSelected() || (tool_ != Tool::move && tool_ != Tool::rotate)) return -1;
    const Vec3 middle = pivot();
    const double reach = unitsPerPixel(middle) * handleLength;
    int best = -1;
    double nearest = 8;
    for (int d = 0; d < 3; ++d) {
        double away = nearest;
        if (tool_ == Tool::move) {
            const Vec3 a = onScreen(plus(middle, times(axisOf(d), reach * handleStart))), b = onScreen(plus(middle, times(axisOf(d), reach)));
            if (std::hypot(a.x - b.x, a.y - b.y) > 20) away = distanceToLine(x, y, a, b); // not when it points at the camera
        } else {
            Vec3 before;
            for (int i = 0; i <= 32; ++i) {
                const double angle = 2 * std::numbers::pi * i / 32;
                Vec3 at = middle;
                part(at, (d + 1) % 3) += std::cos(angle) * reach;
                part(at, (d + 2) % 3) += std::sin(angle) * reach;
                at = onScreen(at);
                if (i > 0) away = std::min(away, distanceToLine(x, y, before, at));
                before = at;
            }
        }
        if (away < nearest) {
            nearest = away;
            best = d;
        }
    }
    return best;
}

void Viewport::press(const MouseButtonChanged& button) {
    if (!button.down && (stretch_ || jointDrag_ || (stroking_ && !lastFlat_) || (operation_ && operation_->releaseEnds))) moved(button.x, button.y); // end exactly where it was let go
    lastX_ = button.x;
    lastY_ = button.y;

    if (operation_) {
        Operation& op = *operation_;
        if (op.waiting) {
            op.waiting = false;
            op.startX = lastX_;
            op.startY = lastY_;
        }
        if (button.button == MouseButton::right && button.down) {
            cancel();
        } else if (button.button == MouseButton::left && button.down && op.action == Action::knife && !op.pressed) {
            std::tie(op.startX, op.startY) = knifeSpot(op.mesh, lastX_, lastY_);
            op.pressed = true;
            update();
            refresh();
            tell();
        } else if (button.button == MouseButton::left && op.action == Action::boxSelect) {
            if (button.down) {
                op.pressed = true;
                op.adding = button.shift;
                op.startX = lastX_;
                op.startY = lastY_;
            } else if (op.pressed) {
                confirm();
            }
        } else if (button.button == MouseButton::left && button.down != op.releaseEnds) {
            if (!op.releaseEnds) update();
            confirm();
        }
        return;
    }
    if (!blank_ && skinning_ && pressSkin(button)) return;
    if (!blank_ && rigging_ && pressRig(button)) return;
    if (!blank_ && sculpting_ && pressSculpt(button)) return;
    if (!button.down) {
        if (stretch_ && button.button == MouseButton::left) {
            stretch_.reset();
            editor_.endDrag();
            refresh();
            tell();
        }
        if (button.button == lookButton_) looking_ = Looking::no;
        if (button.button == MouseButton::right && std::exchange(rightClick_, std::nullopt)) {
            selectAt(button.x, button.y);
            if (onMenu) onMenu(button.x, button.y);
        }
        return;
    }
    if (button.button != MouseButton::left) {
        if (stretch_ || stroking_) return;
        if (button.button == MouseButton::right) rightClick_ = {button.x, button.y};
        looking_ = button.shift ? Looking::sliding : Looking::turning;
        lookButton_ = button.button;
        return;
    }
    if (blank_) {
        looking_ = button.shift ? Looking::sliding : Looking::turning;
        lookButton_ = MouseButton::left;
        return;
    }

    if (const int axis = sculpting_ ? -1 : handleUnder(button.x, button.y); axis >= 0) {
        beginBy(tool_ == Tool::rotate ? Action::rotate : Action::move, true, axis);
        // A click without a drag chooses what is behind the handle.
        if (operation_) operation_->clickedShape = editing_;
        const auto behind = editing_ ? std::nullopt : hitBy(rayAt(button.x + 0.5, button.y + 0.5));
        if (operation_ && behind) operation_->clicked = behind->part;
        refresh();
        tell();
        return;
    }
    const auto dragAction = tool_ == Tool::rotate ? Action::rotate : tool_ == Tool::resize ? Action::scale : Action::move;
    if (editing_ && tool_ != Tool::paint) {
        if (pickElement(button.x, button.y, button.shift)) {
            if (!button.shift && anythingSelected()) beginBy(dragAction, true, -1);
            if (operation_) operation_->clickedShape = true;
        } else {
            if (!button.shift) chosen_ = {};
            looking_ = button.shift ? Looking::sliding : Looking::turning;
            lookButton_ = MouseButton::left;
        }
        refresh();
        tell();
        return;
    }

    const Ray ray = rayAt(button.x + 0.5, button.y + 0.5);
    const auto hit = hitBy(ray);
    if (!hit) {
        // Dragging empty space turns the view.
        if (!button.shift && !editing_ && !sculpting_) editor_.select(std::nullopt);
        looking_ = button.shift ? Looking::sliding : Looking::turning;
        lookButton_ = MouseButton::left;
    } else if (tool_ == Tool::paint) {
        if (!editing_) editor_.select(hit->part);
        Model model = editor_.model();
        model.parts.at(hit->part).color = paint;
        editor_.change(std::move(model));
    } else if (button.shift) {
        editor_.toggle(hit->part);
    } else {
        // Dragging one of several selected parts takes them all along.
        if (!editor_.isSelected(hit->part)) editor_.select(hit->part);
        if (tool_ != Tool::resize) {
            beginBy(dragAction, true, -1);
            if (operation_) {
                operation_->clicked = hit->part;
                operation_->grabbed = hit->point;
            }
        } else {
            editor_.select(hit->part);
            const ModelPart chosen = *editor_.selectedPart();
            const Rotation turned = rotation(chosen.turn);
            int side = mostAlong(undo(turned, hit->normal));
            if (std::abs(dot(hit->normal, ray.direction)) > 0.8) {
                // Looking straight at this side, so pull the nearest edge instead.
                const Vec3 inside = undo(turned, minus(hit->point, chosen.position));
                const int one = (side + 1) % 3, two = (side + 2) % 3;
                const auto closeness = [&](int d) { return std::abs(part(inside, d)) - part(chosen.size, d) / 2; };
                side = closeness(one) > closeness(two) ? one : two;
            }
            const Vec3 inside = undo(turned, minus(hit->point, chosen.position));
            const Vec3 facing = side == 0 ? turned.x : side == 1 ? turned.y : turned.z;
            stretch_ = Stretch{chosen, hit->point, times(facing, part(inside, side) < 0 ? -1 : 1), side};
            editor_.beginDrag();
        }
    }
    refresh();
    tell();
}

void Viewport::moved(int x, int y) {
    if (stroking_ && !lastFlat_) {
        strokeTo(x, y);
        return;
    }
    if (jointDrag_) {
        dragJoint(x, y);
        return;
    }
    if (bendDrag_ || attachDrag_) {
        lastX_ = x;
        lastY_ = y;
        if (bendDrag_) dragBend(x, y);
        else drawMarks();
        return;
    }
    const int dx = x - std::exchange(lastX_, x), dy = y - std::exchange(lastY_, y);
    if (!blank_ && sculpting_ && looking_ == Looking::no) {
        sculptTo(x, y);
        if (sculptStroke_) refresh(), tell();
        else drawMarks();
        return;
    }
    if (!blank_ && showsPaint() && looking_ == Looking::no) {
        softTo(x, y);
        return;
    }
    if (!blank_ && skinning_ && looking_ == Looking::no) hover(x, y);
    if (operation_) {
        Operation& op = *operation_;
        if (op.waiting) {
            op.waiting = false;
            op.startX = x;
            op.startY = y;
        }
        // A hand always shakes a little during a click.
        if (op.releaseEnds && !op.moved && std::hypot(x - op.startX, y - op.startY) < dragStart) return;
        update();
        refresh();
        tell();
        return;
    }
    if (stretch_) {
        stretch(x, y);
        return;
    }
    if (looking_ == Looking::no) return;
    if (rightClick_) {
        if (std::hypot(x - rightClick_->first, y - rightClick_->second) < dragStart) return;
        rightClick_.reset();
    }
    if (looking_ == Looking::sliding) {
        const CameraView view = viewFrom(*orbit_);
        const double scale = unitsPerPixel(orbit_->focus);
        orbit_->focus = plus(orbit_->focus, plus(times(view.right, -dx * scale), times(view.up, dy * scale)));
    } else {
        if (std::exchange(flatForNow_, false)) orbit_->flat = false;
        orbit_->across = std::remainder(orbit_->across + dx * turnPerPixel, 360);
        orbit_->down = std::clamp(orbit_->down + dy * turnPerPixel, -89.0, 89.0);
    }
    drawMarks();
}

void Viewport::wheel(double steps) {
    if (operation_ && (operation_->action == Action::loopCut || operation_->action == Action::bevel)) {
        operation_->cuts = std::clamp(operation_->cuts + (steps > 0 ? 1 : -1), 1, 32);
        update();
        refresh();
        tell();
        return;
    }
    orbit_->distance = std::clamp(orbit_->distance * std::pow(0.88, steps), closest, furthest);
    drawMarks();
}

void Viewport::stretch(int x, int y) {
    const Ray ray = rayAt(x + 0.5, y + 0.5);
    ModelPart changed = stretch_->start;
    // How far along the pulled direction the mouse is: the closest point between two lines.
    const Vec3 between = minus(stretch_->point, ray.from);
    const double along = dot(stretch_->direction, ray.direction);
    const double apart = 1 - along * along;
    if (apart < 1e-6) return;
    const double pulled = (along * dot(ray.direction, between) - dot(stretch_->direction, between)) / apart;
    const double before = part(stretch_->start.size, stretch_->side);
    const double least = std::min(editor_.step > 0 ? editor_.step : smallest, before);
    const double after = std::clamp(before + editor_.snap(pulled), least, furthest);
    part(changed.size, stretch_->side) = after;
    changed.position = plus(changed.position, times(stretch_->direction, (after - before) / 2));
    editor_.drag(changed);
    refresh();
    tell();
}

// ---- Comparing ----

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
    rendering_.setLook(previewScene_, comparison_.back(), lookOf(other, {}));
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

    std::optional<BlockGrid> grid;
    if (data.landscape) {
        LandscapeSettings settings = data.landscape->settings;
        settings.flat = flat;
        // Shapes from mods are not known here, so those show only the objects.
        if (const auto landscape = makeLandscape(settings)) grid.emplace(data.landscape->kinds, landscape, flat);
    }
    const Landscape* landscape = grid ? &grid->landscape() : nullptr;

    Vec3 ground;
    for (const auto& object : data.objects) {
        if (!object.player) continue;
        const ObjectData player = fitted(object, zIsHeight);
        ground = placesOf(player, landscape).front().position;
        (zIsHeight ? ground.z : ground.y) -= (zIsHeight ? player.body->size.z : player.body->size.y) / 2;
        break;
    }
    int order = 0;
    for (const auto& given : data.objects) {
        ObjectData object = fitted(given, zIsHeight);
        if (object.player || !object.look) continue;
        ++order;
        Look look = *object.look;
        if (zIsHeight) {
            look.size = swapUp(look.size);
            for (auto& piece : look.parts) piece = accursed::swapUp(piece);
        }
        for (Placement place : placesOf(object, landscape)) {
            place.position = minus(place.position, ground);
            if (flat) {
                // Flat worlds have no depth, so scenery goes behind and later things go slightly in front.
                place.position.z = (object.body ? 0 : 1.5) - look.layer * 0.05 - order * 0.001;
            }
            if (zIsHeight) place = {swapUp(place.position), swapUp(place.turn)};
            comparison_.push_back(scene().add(place));
            rendering_.setLook(previewScene_, comparison_.back(), look);
        }
    }
    if (grid) {
        const BlockPlace middle = BlockGrid::chunkOf(blockAt(ground));
        for (int x = -landscapeShown; x <= landscapeShown; ++x) {
            for (int y = -1; y <= 1; ++y) {
                for (int z = flat ? 0 : -landscapeShown; z <= (flat ? 0 : landscapeShown); ++z) {
                    const BlockPlace chunk{middle.x + x, middle.y + y, flat ? 0 : middle.z + z};
                    const auto shape = grid->chunkShape(chunk, false);
                    if (!shape.solid && !shape.clear) continue;
                    constexpr double wide = chunkSize;
                    comparison_.push_back(scene().add({minus(grid->chunkMiddle(chunk), ground), {}}));
                    Look look;
                    for (const auto& mesh : {shape.solid, shape.clear}) {
                        if (mesh) look.parts.push_back({.size = {wide, wide, wide}, .color = {1, 1, 1}, .mesh = mesh, .skin = grid->kinds().picture()});
                    }
                    rendering_.setLook(previewScene_, comparison_.back(), std::move(look));
                }
            }
        }
    }
    inTerrain_ = true;
    frame(); // from further away, to see what is around
}

} // namespace accursed
