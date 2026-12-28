// The rig layer: the joints of a model, and seeing it move. How a rig works is
// in engine/rigging, and guessing joints from names is in engine/project.

#include <cmath>

#include "accursed/editor/viewport.hpp"
#include "accursed/project/joints.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

// ---- Numbers worth changing ----
constexpr Color jointColor{0.45f, 0.85f, 1.0f}, activeColor{1.0f, 0.85f, 0.2f}, boneColor{0.75f, 0.90f, 1.0f};
constexpr double jointSize = 9, jointReach = 10; // pixels

} // namespace

void Viewport::editRig(bool on) {
    cancel();
    if (on) editing_ = false;
    rigging_ = on;
    jointDrag_.reset();
    clip_.reset();
    trying_ = {};
    refresh();
    tell();
}

void Viewport::playClip(std::optional<Clip> clip) {
    clip_ = std::move(clip);
    clipTime_ = 0;
    refresh();
}

void Viewport::tryFacing(const Facing& facing) {
    trying_ = allowed(facing);
    refresh();
}

void Viewport::advance(double seconds) {
    if (!rigging_ || !clip_) return;
    clipTime_ += seconds;
    if (!clip_->repeat && clipTime_ > clip_->length + 0.5) clipTime_ = 0; // seen again and again
    showPreview();
}

void Viewport::showPreview() {
    if (!previewRig_) return;
    Posed now = posed(*previewRig_, clip_ ? poseAt(*clip_, clipTime_) : Pose{}, trying_);
    rendering_.setLook(previewScene_, modelObject_, {.size = {}, .parts = std::move(now.parts)});
    rendering_.setLights(previewScene_, modelObject_, dark_ ? std::move(now.lights) : std::vector<Light>{});
}

std::optional<Vec3> Viewport::activeJoint() const {
    if (!editor_.selected()) return std::nullopt;
    return jointOf(withJoints(editor_.model()).parts.at(*editor_.selected()));
}

std::string Viewport::activeParent() const {
    return editor_.selected() ? withJoints(editor_.model()).parts.at(*editor_.selected()).attachedTo : "";
}

std::vector<std::string> Viewport::possibleParents() const {
    std::vector<std::string> names;
    if (!editor_.selected()) return names;
    const Model model = withJoints(editor_.model());
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        if (!wouldLoop(model, *editor_.selected(), i)) names.push_back(model.parts[i].name);
    }
    return names;
}

void Viewport::setJoint(const Vec3& place) {
    if (!editor_.selected()) return;
    Model model = withJoints(editor_.model());
    ModelPart& part = model.parts.at(*editor_.selected());
    part.joint = asJoint(part, place);
    editor_.change(std::move(model));
    refresh();
}

void Viewport::setParent(const std::string& name) {
    if (!editor_.selected()) return;
    Model model = withJoints(editor_.model());
    model.parts.at(*editor_.selected()).attachedTo = name;
    editor_.change(std::move(model));
    refresh();
}

void Viewport::guessJoints() {
    Model model = editor_.model();
    for (auto& part : model.parts) part.joint.reset(), part.attachedTo.clear();
    editor_.change(withJoints(std::move(model)));
    refresh();
}

// A line from each joint to the one it goes along with, and a dot on it.
void Viewport::drawJoints(Look& marks) const {
    const Model model = withJoints(editor_.model());
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const int parent = parentOf(model, i);
        if (parent < 0) continue;
        const Vec3 from = jointOf(model.parts[static_cast<std::size_t>(parent)]), to = jointOf(model.parts[i]);
        const Vec3 way = minus(to, from), middle = times(plus(from, to), 0.5);
        const double far_ = std::sqrt(dot(way, way)), thick = unitsPerPixel(middle) * 2;
        if (far_ < 1e-6) continue;
        Rotation turned;
        turned.z = times(way, 1 / far_);
        turned.x = unit(cross(std::abs(turned.z.y) > 0.9 ? Vec3{1, 0, 0} : Vec3{0, 1, 0}, turned.z));
        turned.y = cross(turned.z, turned.x);
        marks.parts.push_back({.position = middle, .turn = turnOf(turned), .size = {thick, thick, far_}, .color = boneColor, .light = false});
    }
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        const Vec3 at = jointOf(model.parts[i]);
        const bool active = i == editor_.selected();
        const double size = unitsPerPixel(at) * (active ? jointSize + 3 : jointSize);
        marks.parts.push_back({.position = at, .size = {size, size, size}, .color = active ? activeColor : jointColor, .light = false});
    }
}

// Where the mouse is, on the plane through a place that faces the camera.
Vec3 Viewport::onPlane(int x, int y, const Vec3& through) const {
    const Ray ray = rayAt(x + 0.5, y + 0.5), ahead = rayAt(platform_.windowSize().width / 2.0, platform_.windowSize().height / 2.0);
    return plus(ray.from, times(ray.direction, dot(minus(through, ray.from), ahead.direction) / dot(ray.direction, ahead.direction)));
}

// True when it was used here. The rest, such as turning the view, works as in the other layers.
bool Viewport::pressRig(const MouseButtonChanged& button) {
    if (button.button != MouseButton::left) return jointDrag_.has_value();
    if (!button.down) {
        if (!jointDrag_) return false;
        jointDrag_.reset();
        editor_.endDrag();
        refresh();
        tell();
        return true;
    }
    if (!previewing()) {
        const Model model = withJoints(editor_.model());
        std::optional<std::size_t> nearest;
        double least = jointReach;
        for (std::size_t i = 0; i < model.parts.size(); ++i) {
            const Vec3 at = onScreen(jointOf(model.parts[i]));
            // The selected one first, when several are in one place.
            const double away = std::hypot(at.x - button.x, at.y - button.y) - (i == editor_.selected() ? 2 : 0);
            if (at.z > 0 && away < least) least = away, nearest = i;
        }
        if (nearest) {
            editor_.select(*nearest);
            const Vec3 joint = jointOf(model.parts[*nearest]);
            jointDrag_ = {joint, minus(joint, onPlane(button.x, button.y, joint)), false, button.x, button.y};
            editor_.beginDrag();
        } else if (const auto hit = hitBy(rayAt(button.x + 0.5, button.y + 0.5))) {
            editor_.select(hit->part);
        } else {
            editor_.select(std::nullopt);
        }
        if (editor_.selected()) {
            refresh();
            tell();
            return true;
        }
        refresh();
        tell();
    }
    looking_ = button.shift ? Looking::sliding : Looking::turning;
    lookButton_ = MouseButton::left;
    return true;
}

void Viewport::dragJoint(int x, int y) {
    if (!jointDrag_->moved && std::hypot(x - jointDrag_->x, y - jointDrag_->y) < 3) return; // only a click so far
    jointDrag_->moved = true;
    Vec3 place = plus(onPlane(x, y, jointDrag_->start), jointDrag_->grabbed);
    for (int d = 0; d < 3; ++d) {
        // A direction that hardly changed stays exactly as it was.
        const double off = part(place, d) - part(jointDrag_->start, d);
        part(place, d) = std::abs(off) < 1e-6 ? part(jointDrag_->start, d) : editor_.snap(part(place, d));
    }
    Model model = withJoints(editor_.model());
    ModelPart& chosen = model.parts.at(*editor_.selected());
    chosen.joint = asJoint(chosen, place);
    editor_.drag(std::move(model));
    refresh();
    tell();
}

} // namespace accursed