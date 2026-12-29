// Made by AI
// The rig layer: the joints of a model, and seeing it move. The animate layer uses
// the same way of bending parts. How a rig works is in engine/rigging, and guessing
// joints from names is in engine/project.

#include <algorithm>
#include <cmath>
#include <numbers>

#include "accursed/editor/viewport.hpp"
#include "accursed/editor/chain_tools.hpp"
#include "accursed/project/joints.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

using namespace geometry;

namespace {

// ---- Numbers worth changing ----
constexpr Color jointColor{0.45f, 0.85f, 1.0f}, activeColor{1.0f, 0.85f, 0.2f}, boneColor{0.75f, 0.90f, 1.0f};
constexpr double jointSize = 9, jointReach = 10; // pixels
constexpr double closestBend = 8;                // pixels. Closer to the joint, a small move would turn too far

constexpr double physicsStep = 1.0 / 60;         // seconds
constexpr std::size_t mostMoments = 1200;        // steps that are kept, to go back to with the slider

// The same turn, written with the numbers closest to another one, so that an animation goes the short way.
Turn nearestTo(const Turn& turn, const Turn& other) {
    const auto close = [](double angle, double to) { return angle + std::round((to - angle) / 360) * 360; };
    const auto near_ = [&](const Turn& t) { return Turn{close(t.x, other.x), close(t.y, other.y), close(t.z, other.z)}; };
    const auto apart = [&](const Turn& t) { return std::abs(t.x - other.x) + std::abs(t.y - other.y) + std::abs(t.z - other.z); };
    const Turn one = near_(turn), two = near_({turn.x + 180, 180 - turn.y, turn.z + 180});
    return apart(one) <= apart(two) ? one : two;
}

std::string shortNumber(double value) { return std::to_string(static_cast<int>(std::lround(value))); }

} // namespace

const std::vector<std::string>& partRoles() {
    static const std::vector<std::string> roles{
        "head", "neck", "torso", "body",
        "left arm", "right arm", "left upper arm", "right upper arm", "left lower arm", "right lower arm", "left hand", "right hand",
        "left leg", "right leg", "left upper leg", "right upper leg", "left lower leg", "right lower leg", "left foot", "right foot",
        "front left leg", "front right leg", "back left leg", "back right leg",
        "left leg 1", "right leg 1", "left leg 2", "right leg 2", "left leg 3", "right leg 3", "left leg 4", "right leg 4",
        "left wing", "right wing", "tail"};
    return roles;
}

void Viewport::enterPosing(bool rig, bool animating) {
    cancel();
    if (rig) editing_ = sculpting_ = false;
    rigging_ = rig;
    animating_ = animating;
    playing_ = physics_ = softPainting_ = false;
    softLooks_.clear();
    softAt_.reset();
    clipTime_ = physicsTime_ = 0;
    clip_.reset();
    trying_ = {};
    bend_.clear();
    note_.clear();
    refresh();
    tell();
}

void Viewport::editRig(bool on) { enterPosing(on, false); }
void Viewport::animate(bool on) { enterPosing(on, on); }

void Viewport::note(std::string text) {
    note_ = std::move(text);
    tell();
}

void Viewport::setRigTool(RigTool tool) {
    rigTool_ = tool;
    straighten();
}

void Viewport::straighten() {
    cancel();
    clip_.reset();
    trying_ = {};
    bend_.clear();
    note_.clear();
    refresh();
    tell();
}

void Viewport::play(bool on) {
    if (!animating_) return;
    cancel();
    if (on && !clips.clip().repeat && clipTime_ >= clips.clip().length - 1e-6) clipTime_ = 0;
    playing_ = on;
    physicsTime_ = clipTime_;
    note_.clear();
    refresh();
    tell();
}

void Viewport::goTo(double seconds) {
    playing_ = false;
    physicsTime_ = clipTime_ = std::clamp(seconds, 0.0, clips.clip().length);
    note_.clear();
    refresh();
    tell();
}

Pose Viewport::poseNow() const {
    Pose pose = animating_ ? poseAt(clips.clip(), clipTime_) : clip_ ? poseAt(*clip_, clipTime_) : bend_;
    std::erase_if(pose, [&](const auto& each) {
        return std::none_of(editor_.model().parts.begin(), editor_.model().parts.end(), [&](const ModelPart& part) { return part.name == each.first; });
    });
    return pose;
}

Pose Viewport::shownPose() const {
    const Rig rig = rigOf(editor_.model(), {});
    if (!animating_ && !clip_) return withFollowers(poseNow(), rig);
    Pose pose = poseAt(animating_ ? clips.clip() : *clip_, clipTime_, rig);
    std::erase_if(pose, [&](const auto& each) { return !rig.find(each.first); });
    return pose;
}

std::size_t Viewport::movedBy(const Clip& clip) const {
    const auto parts = withJoints(editor_.model()).parts;
    return static_cast<std::size_t>(std::count_if(parts.begin(), parts.end(), [&](const ModelPart& part) { return clip.joints.contains(part.name) || clip.joints.contains(part.bendsWith); }));
}

Model Viewport::shownModel() const {
    const Pose pose = rigging_ && !previewing() ? shownPose() : Pose{};
    if (pose.empty()) return editor_.model();
    Model model = withJoints(editor_.model());
    const auto places = placesOf(rigOf(model, {}), pose);
    for (std::size_t i = 0; i < model.parts.size(); ++i) {
        ModelPart& part = model.parts[i];
        part.turn = turnOf(combine(places[i].turn, rotation(part.turn)));
        part.position = places[i].of(part.position);
    }
    return model;
}

void Viewport::playClip(std::optional<Clip> clip) {
    bend_.clear();
    note_.clear();
    clip_ = std::move(clip);
    clipTime_ = 0;
    refresh();
}

void Viewport::tryFacing(const Facing& facing) {
    trying_ = allowed(facing);
    bend_.clear();
    refresh();
}

void Viewport::advance(double seconds) {
    if (animating_) {
        if (!playing_) return;
        const Clip& clip = clips.clip();
        clipTime_ += seconds;
        physicsTime_ += seconds;
        if (clip.happening.any() && clip.repeat && clipTime_ >= clip.length) physicsTime_ = std::fmod(clipTime_, clip.length);
        if (clip.repeat) clipTime_ = std::fmod(clipTime_, clip.length);
        else if (clipTime_ >= clip.length) {
            clipTime_ = clip.length;
            play(false);
            return;
        }
        showPreview();
        return;
    }
    if (!rigging_ || !clip_) return;
    clipTime_ += seconds;
    if (!clip_->repeat && clipTime_ > clip_->length + 0.5) clipTime_ = 0; // seen again and again
    showPreview();
}

void Viewport::showPreview() {
    if (!previewRig_) return;
    Posed now = physics_ ? physicsAt(physicsTime_).shown() : posed(*previewRig_, shownPose(), trying_);
    rendering_.setLook(previewScene_, modelObject_, {.size = {}, .parts = std::move(now.parts)});
    rendering_.setLights(previewScene_, modelObject_, dark_ ? std::move(now.lights) : std::vector<Light>{});
}

// ---- Physics ----

void Viewport::showPhysics(bool on) {
    if (!animating_ || on == physics_) return;
    cancel();
    playing_ = false;
    physics_ = on;
    softPainting_ = false;
    physicsTime_ = clipTime_;
    note_.clear();
    refresh();
    tell();
}

void Viewport::setSubstance(const Substance& substance) {
    Model model = editor_.model();
    for (const auto i : editor_.selection()) model.parts.at(i).substance = substance;
    editor_.change(std::move(model));
    refresh();
    tell();
}

// Works out every step from the start once, so that the slider can go back and forth.
const SoftSolver& Viewport::physicsAt(double seconds) {
    const Clip& clip = clips.clip();
    const auto poseOf = [&](std::size_t step) { return poseAt(clip, static_cast<double>(step) * physicsStep, *previewRig_); };
    if (moments_.empty()) {
        moments_.push_back(makeSoftSolver());
        moments_.back()->start(std::make_shared<const Rig>(*previewRig_), clip.happening, poseOf(0), {}, {});
        later_.reset();
    }
    const auto wanted = static_cast<std::size_t>(std::floor(std::max(seconds, 0.0) / physicsStep + 1e-6));
    if (wanted < moments_.size()) return *moments_[wanted];
    if (!later_ || laterStep_ > wanted || laterStep_ + 1 < moments_.size()) {
        later_ = moments_.back()->copy();
        laterStep_ = moments_.size() - 1;
    }
    while (laterStep_ < wanted) {
        later_->step(poseOf(++laterStep_), {}, {}, physicsStep);
        if (laterStep_ == moments_.size() && moments_.size() < mostMoments) moments_.push_back(later_->copy());
    }
    return *later_;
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
    straighten();
    Model model = withJoints(editor_.model());
    ModelPart& part = model.parts.at(*editor_.selected());
    part.joint = asJoint(part, place);
    editor_.change(std::move(model));
    refresh();
}

void Viewport::setParent(const std::string& name) {
    if (!editor_.selected()) return;
    straighten();
    Model model = withJoints(editor_.model());
    model.parts.at(*editor_.selected()).attachedTo = name;
    editor_.change(std::move(model));
    refresh();
}

void Viewport::placeJoint(JointSpot spot) {
    if (!editor_.selected()) return;
    straighten();
    Model model = withJoints(editor_.model());
    ModelPart& part = model.parts.at(*editor_.selected());
    if (spot == JointSpot::usual) {
        const std::string bendsWith = part.bendsWith;
        const bool wave = part.wave;
        part.joint.reset(); // worked out again from its name and what it belongs to
        model = withJoints(std::move(model));
        model.parts.at(*editor_.selected()).bendsWith = bendsWith;
        model.parts.at(*editor_.selected()).wave = wave;
    } else {
        const Bounds box = boundsOf(Model{"", {part}});
        Vec3 at = box.middle();
        if (spot != JointSpot::middle) at.y = spot == JointSpot::top ? box.high.y : box.low.y;
        part.joint = asJoint(part, at);
    }
    editor_.change(std::move(model));
    refresh();
    tell();
}

void Viewport::splitPart(int pieces) {
    if (!editor_.selected()) return;
    Chain chain = splitInChain(editor_.model(), *editor_.selected(), pieces);
    straighten();
    const std::string name = chain.model.parts.at(chain.parts.front()).name;
    editor_.change(std::move(chain.model));
    editor_.select(chain.parts);
    refresh();
    note(name + " now bends in " + std::to_string(pieces) + " places. They are all selected, so you can choose above the picture how they bend.");
}

void Viewport::chainSelected() {
    Chain chain = joinInChain(editor_.model(), editor_.selection());
    straighten();
    const std::string first = chain.model.parts.at(chain.parts.front()).name;
    editor_.change(std::move(chain.model));
    refresh();
    note("These parts are now a chain that begins with " + first + ". Each one carries the ones after it, and only bends by itself.");
}

Bending Viewport::bending() const {
    const Model model = withJoints(editor_.model());
    std::string leader;
    bool wave = false;
    for (const auto i : editor_.selection()) {
        const ModelPart& part = model.parts.at(i);
        const auto follower = std::find_if(model.parts.begin(), model.parts.end(), [&](const ModelPart& each) { return part.bendsWith.empty() ? each.bendsWith == part.name : &each == &part; });
        if (follower == model.parts.end()) return Bending::alone;
        if (!leader.empty() && leader != follower->bendsWith) return Bending::alone; // not all in one group
        leader = follower->bendsWith;
        wave = follower->wave;
    }
    return leader.empty() ? Bending::alone : wave ? Bending::wave : Bending::together;
}

std::string Viewport::leader() const {
    if (!editor_.selected()) return "";
    const auto parts = withJoints(editor_.model()).parts;
    const ModelPart& part = parts.at(*editor_.selected());
    if (!part.bendsWith.empty()) return part.bendsWith;
    return std::any_of(parts.begin(), parts.end(), [&](const ModelPart& each) { return each.bendsWith == part.name; }) ? part.name : "";
}

std::string Viewport::setBending(Bending bending) {
    const auto& chosen = editor_.selection();
    if (chosen.empty()) return "Choose the joints first. Hold Shift to click more than one.";
    Model model = withJoints(editor_.model());
    auto& parts = model.parts;
    const std::string first = parts.at(chosen.front()).name;
    if (bending == Bending::alone) {
        for (const auto i : chosen) {
            for (auto& part : parts) {
                if (&part == &parts[i] || part.bendsWith == parts[i].name) part.bendsWith.clear(), part.wave = false;
            }
        }
    } else if (chosen.size() == 1) {
        // The others of its group are known already.
        const std::string leader = parts[chosen.front()].bendsWith.empty() ? first : parts[chosen.front()].bendsWith;
        bool any = false;
        for (auto& part : parts) {
            if (part.bendsWith == leader) part.wave = bending == Bending::wave, any = true;
        }
        if (!any) return "Hold Shift and click the other joints that should bend with " + first + ", then choose this again.";
    } else {
        for (const auto i : chosen) {
            // Those that copied this one now copy the first one too.
            for (auto& part : parts) {
                if (part.name != first && (&part == &parts[i] || part.bendsWith == parts[i].name)) part.bendsWith = first, part.wave = bending == Bending::wave;
            }
        }
        parts[chosen.front()].bendsWith.clear();
        parts[chosen.front()].wave = false;
    }
    straighten();
    editor_.change(std::move(model));
    refresh();
    note(bending == Bending::alone ? "Bending one of these no longer bends any other joint."
         : bending == Bending::wave ? "The others now follow the first one in a wave. Drag the first one, or choose walk under See it move."
                                    : "The others now bend together with the first one. Drag the first one to try it.");
    return "";
}

std::string Viewport::setRole(const std::string& name) {
    if (!editor_.selected()) return "Choose a part first.";
    const std::size_t chosen = *editor_.selected();
    Model model = editor_.model();
    const std::string before = model.parts.at(chosen).name;
    if (before == name) return "";
    if (std::any_of(model.parts.begin(), model.parts.end(), [&](const ModelPart& part) { return part.name == name; })) {
        return "There is already a part named " + name + ". Give that one another name first.";
    }
    straighten();
    for (auto& part : model.parts) {
        if (part.attachedTo == before) part.attachedTo = name;
        if (part.bendsWith == before) part.bendsWith = name;
    }
    model.parts[chosen].name = name;
    model.parts[chosen].joint.reset();
    model.parts[chosen].attachedTo.clear();
    editor_.change(withJoints(std::move(model)));
    refresh();
    tell();
    return "";
}

void Viewport::guessJoints() {
    straighten();
    Model model = editor_.model();
    for (auto& part : model.parts) part.joint.reset(), part.attachedTo.clear();
    editor_.change(withJoints(std::move(model)));
    refresh();
}

// A line from each joint to the one it goes along with, and a dot on it.
void Viewport::drawJoints(Look& marks) const {
    const Model model = withJoints(shownModel());
    if (attachDrag_) {
        const Vec3 from = jointOf(model.parts.at(*attachDrag_)), to = onPlane(lastX_, lastY_, from);
        for (int i = 1; i <= 12; ++i) {
            const Vec3 at = plus(from, times(minus(to, from), i / 12.0));
            const double size = unitsPerPixel(at) * 5;
            marks.parts.push_back({.position = at, .size = {size, size, size}, .color = activeColor, .light = false});
        }
    }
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
    if (button.button != MouseButton::left) return jointDrag_ || bendDrag_ || attachDrag_;
    if (!button.down) {
        if (bendDrag_) {
            bendDrag_.reset();
            if (animating_) clips.endDrag();
            refresh();
            tell();
            return true;
        }
        if (softLast_) return pressSoft(button);
        if (attachDrag_) {
            attachAt(button.x, button.y);
            return true;
        }
        if (!jointDrag_) return false;
        jointDrag_.reset();
        editor_.endDrag();
        refresh();
        tell();
        return true;
    }
    note_.clear();
    if (physics_ && softPainting_) return pressSoft(button);
    if (physics_) {
        if (const auto hit = hitBy(rayAt(button.x + 0.5, button.y + 0.5))) {
            if (button.shift) editor_.toggle(hit->part);
            else editor_.select(hit->part);
            refresh();
            tell();
            return true;
        }
    }
    if (animating_ && playing_ && !physics_ && hitBy(rayAt(button.x + 0.5, button.y + 0.5))) play(false);
    if (!previewing()) {
        const RigTool tool = animating_ ? RigTool::bend : rigTool_;
        const Model model = withJoints(shownModel());
        std::optional<std::size_t> nearest;
        double least = jointReach;
        for (std::size_t i = 0; i < model.parts.size(); ++i) {
            const Vec3 at = onScreen(jointOf(model.parts[i]));
            // The selected one first, when several are in one place.
            const double away = std::hypot(at.x - button.x, at.y - button.y) - (i == editor_.selected() ? 2 : 0);
            if (at.z > 0 && away < least) least = away, nearest = i;
        }
        if (button.shift) {
            // One more for a chain, or one less.
            const auto hit = hitBy(rayAt(button.x + 0.5, button.y + 0.5));
            if (const auto chosen = nearest ? nearest : hit ? std::optional(hit->part) : std::nullopt) {
                editor_.toggle(*chosen);
                refresh();
                tell();
                return true;
            }
        }
        if (nearest) {
            editor_.select(*nearest);
            if (tool == RigTool::joint) {
                const Vec3 joint = jointOf(model.parts[*nearest]);
                jointDrag_ = {joint, minus(joint, onPlane(button.x, button.y, joint)), false, button.x, button.y};
                editor_.beginDrag();
            }
        } else if (const auto hit = hitBy(rayAt(button.x + 0.5, button.y + 0.5))) {
            editor_.select(hit->part);
        } else if (!button.shift) {
            editor_.select(std::nullopt);
        }
        if (const auto chosen = button.shift ? std::nullopt : editor_.selected()) {
            lastX_ = button.x;
            lastY_ = button.y;
            if (tool == RigTool::attach) attachDrag_ = chosen;
            if (tool == RigTool::bend) {
                const Rig rig = rigOf(editor_.model(), {});
                const Pose pose = shownPose();
                const auto places = placesOf(rig, pose);
                const int parent = rig.joints.at(*chosen).parent;
                const Vec3 at = onScreen(jointOf(model.parts.at(*chosen)));
                BendDrag drag{.part = *chosen, .x = at.x, .y = at.y, .start = places[*chosen].turn};
                drag.angle = std::atan2(at.y - button.y, button.x - at.x);
                if (parent >= 0) drag.parent = places[static_cast<std::size_t>(parent)].turn;
                const Pose own = poseNow();
                if (const auto found = own.find(rig.joints[*chosen].name); found != own.end()) drag.before = found->second;
                if (const auto found = pose.find(rig.joints[*chosen].name); found != pose.end()) {
                    const Turn &all = found->second.turn, &mine = drag.before.turn;
                    drag.copied = {all.x - mine.x, all.y - mine.y, all.z - mine.z};
                }
                bendDrag_ = drag;
                if (animating_) clips.beginDrag();
            }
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

// Turns the part around its joint, as if it was a clock hand in the picture.
void Viewport::dragBend(int x, int y) {
    BendDrag& drag = *bendDrag_;
    if (std::hypot(x - drag.x, y - drag.y) < closestBend) return;
    const double angle = std::atan2(drag.y - y, x - drag.x);
    const double step = std::remainder(angle - std::exchange(drag.angle, angle), 2 * std::numbers::pi);
    if (step == 0) return;
    drag.turned += step;

    const CameraView view = viewFrom(*orbit_);
    const double c = std::cos(drag.turned), s = std::sin(drag.turned);
    const auto around = [&](const Vec3& v) {
        const double right = dot(v, view.right), up = dot(v, view.up);
        return plus(v, plus(times(view.right, right * c - up * s - right), times(view.up, right * s + up * c - up)));
    };
    const Rotation turned{around(drag.start.x), around(drag.start.y), around(drag.start.z)};
    const Rotation own{undo(drag.parent, turned.x), undo(drag.parent, turned.y), undo(drag.parent, turned.z)};
    const Turn &before = drag.before.turn, &copied = drag.copied;
    Turn turn = nearestTo(turnOf(own), {before.x + copied.x, before.y + copied.y, before.z + copied.z});
    turn = {turn.x - copied.x, turn.y - copied.y, turn.z - copied.z};
    for (double* each : {&turn.x, &turn.y, &turn.z}) *each = std::round(*each * 10) / 10;

    const std::string name = editor_.model().parts.at(drag.part).name;
    const JointPose pose{turn, drag.before.move};
    if (animating_) clips.setPose(name, pose, clipTime_);
    else bend_[name] = pose;
    refresh();
    note(name + " is turned " + shortNumber(turn.x) + ", " + shortNumber(turn.y) + ", " + shortNumber(turn.z) + " degrees." +
         (animating_ ? "" : " This is only to try it. Stand straight puts it back."));
}

// The mouse was let go over the part that the dragged one should go along with.
void Viewport::attachAt(int x, int y) {
    const std::size_t child = *std::exchange(attachDrag_, std::nullopt);
    const auto hit = hitBy(rayAt(x + 0.5, y + 0.5));
    const auto& parts = editor_.model().parts;
    if (!hit || hit->part == child) {
        refresh();
        note(parts.at(child).name + " is chosen. Drag it onto the part that it should go along with.");
        return;
    }
    const std::string name = parts.at(child).name, parent = parts.at(hit->part).name;
    if (wouldLoop(withJoints(editor_.model()), child, hit->part)) {
        refresh();
        note(parent + " already goes along with " + name + ", so it cannot be the other way around as well.");
        return;
    }
    editor_.select(child);
    setParent(parent);
    note(name + " now goes along with " + parent + ".");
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