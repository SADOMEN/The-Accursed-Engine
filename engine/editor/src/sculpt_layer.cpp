// Made by AI
// Sculpting in the picture: turns the mouse into touches of a brush. What a touch does is in sculpt_tools.cpp.

#include <algorithm>
#include <cmath>

#include "accursed/editor/viewport.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

constexpr std::size_t mostFaces = 6200; // more would make every touch slow

} // namespace

void Viewport::sculpt(bool on) {
    cancel();
    if (on && !editor_.selected() && !editor_.model().parts.empty()) editor_.select(0);
    if (on) editShape(false);
    sculpting_ = on && !skinning_ && !rigging_ && editor_.selectedPart();
    sculptAt_.reset();
    refresh();
    tell();
}

bool Viewport::canAddDetail() const {
    const ModelPart* part = editor_.selectedPart();
    if (!part) return false;
    std::size_t corners = 0; // each becomes a face
    for (const auto& face : (part->mesh ? *part->mesh : boxMesh()).faces) corners += face.size();
    return corners <= mostFaces;
}

void Viewport::addDetail() {
    if (busy() || sculptStroke_ || !canAddDetail()) return;
    const ModelPart part = *editor_.selectedPart();
    const Mesh mesh = meshOf(part);
    std::set<FaceId> all;
    for (FaceId f = 0; f < mesh.faces.size(); ++f) all.insert(f);
    chosen_ = {};
    editor_.change(withMesh(part, subdivide(mesh, all).mesh, true));
    refresh();
    tell();
}

bool Viewport::pressSculpt(const MouseButtonChanged& button) {
    if (button.button != MouseButton::left) return false;
    if (!button.down) {
        if (!sculptStroke_) return false;
        sculptStroke_.reset();
        editor_.endDrag();
        refresh();
        tell();
        return true;
    }
    const auto hit = hitBy(rayAt(button.x + 0.5, button.y + 0.5));
    if (!hit) return false; // turns the view
    editor_.select(hit->part);
    const ModelPart& part = *editor_.selectedPart();
    editor_.beginDrag();
    sculptStroke_ = SculptStroke{part, meshOf(part), hit->point, hit->normal, hit->point, button.shift ? SculptTool::smooth : sculptTool, {part.position, rotation(part.turn).x}};
    if (sculptStroke_->tool != SculptTool::grab) touch(*hit);
    refresh();
    tell();
    return true;
}

// The brush on both sides, when the two halves stay alike.
std::vector<Dab> Viewport::dabsAt(const Dab& dab) const {
    std::vector<Dab> dabs{dab};
    const auto& [middle, normal] = sculptStroke_->mirror;
    if (!sculptStroke_->start.symmetric) return dabs;
    const auto turned = [&](const Vec3& way) { return minus(way, times(normal, 2 * dot(way, normal))); };
    dabs.push_back({plus(middle, turned(minus(dab.at, middle))), turned(dab.normal), dab.radius, turned(dab.by)});
    return dabs;
}

void Viewport::touch(const Hit& hit) {
    SculptStroke& stroke = *sculptStroke_;
    const ModelPart& part = *editor_.selectedPart();
    editor_.drag(withMesh(part, dabbed(meshOf(part), stroke.tool, dabsAt({hit.point, hit.normal, sculptSize * unitsPerPixel(hit.point), {}}))));
    stroke.last = hit.point;
}

void Viewport::sculptTo(int x, int y) {
    const Ray ray = rayAt(x + 0.5, y + 0.5);
    if (!sculptStroke_) {
        sculptAt_ = hitBy(ray);
        return;
    }
    SculptStroke& stroke = *sculptStroke_;
    if (stroke.tool == SculptTool::grab) {
        // Slides level with the screen, at the distance where it was grabbed.
        const Vec3 forward = viewFrom(*orbit_).forward;
        const double away = dot(minus(stroke.grabbed, ray.from), forward) / dot(ray.direction, forward);
        const Vec3 by = minus(plus(ray.from, times(ray.direction, away)), stroke.grabbed);
        editor_.drag(withMesh(stroke.start, dabbed(stroke.mesh, stroke.tool, dabsAt({stroke.grabbed, stroke.normal, sculptSize * unitsPerPixel(stroke.grabbed), by}))));
        sculptAt_.reset();
        return;
    }
    // Touches close together, or a fast stroke would leave gaps.
    const Vec3 from = onScreen(stroke.last);
    const double far_ = std::hypot(x - from.x, y - from.y), gap = std::max(sculptSize / 4.0, 4.0);
    const int touches = std::min(static_cast<int>(far_ / gap), 12);
    for (int i = 1; i <= touches; ++i) {
        const double along = static_cast<double>(i) / touches;
        const auto hit = hitBy(rayAt(from.x + (x - from.x) * along, from.y + (y - from.y) * along), editor_.selected());
        if (hit) touch(*hit);
    }
    sculptAt_ = hitBy(ray, editor_.selected());
}

} // namespace accursed
