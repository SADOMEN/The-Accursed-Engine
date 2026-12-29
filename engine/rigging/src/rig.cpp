// Made by AI
#include "accursed/rigging/rig.hpp"

#include <algorithm>
#include <cmath>

namespace accursed {

double SoftPaint::at(const std::array<float, count>& values, const Vec3& place) {
    std::array<int, 3> cell{};
    std::array<double, 3> share{};
    const std::array<double, 3> in{place.x, place.y, place.z};
    for (std::size_t d = 0; d < 3; ++d) {
        const double along = std::clamp(in[d] + 0.5, 0.0, 1.0) * (across - 1);
        cell[d] = std::min(static_cast<int>(along), across - 2);
        share[d] = along - cell[d];
    }
    double sum = 0;
    for (int c = 0; c < 8; ++c) {
        const int x = c & 1, y = (c >> 1) & 1, z = c >> 2;
        sum += values[number(cell[0] + x, cell[1] + y, cell[2] + z)] * (x ? share[0] : 1 - share[0]) * (y ? share[1] : 1 - share[1]) * (z ? share[2] : 1 - share[2]);
    }
    return sum;
}

bool SoftPaint::anySoft() const {
    return std::any_of(softness.begin(), softness.end(), [](float value) { return value > 0; });
}

using namespace geometry;

namespace {

double around(double degrees) {
    const double rest = std::fmod(degrees, 360);
    return rest < 0 ? rest + 360 : rest;
}
double straight(double degrees) { // from -180 to 180
    const double turned = around(degrees);
    return turned > 180 ? turned - 360 : turned;
}
double stepped(double degrees) { return std::round(degrees / facingStep) * facingStep; }

} // namespace

std::optional<std::size_t> Rig::find(const std::string& joint) const {
    const auto found = std::find_if(joints.begin(), joints.end(), [&](const Joint& each) { return each.name == joint; });
    return found == joints.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - joints.begin()));
}

std::optional<std::size_t> Rig::head() const {
    const auto found = std::find_if(joints.begin(), joints.end(), [](const Joint& each) {
        return each.name.find("head") != std::string::npos || each.name.find("Head") != std::string::npos;
    });
    return found == joints.end() ? std::nullopt : std::optional(static_cast<std::size_t>(found - joints.begin()));
}

std::string problemOf(const Rig& rig) {
    const int count = static_cast<int>(rig.joints.size());
    for (const auto& joint : rig.joints) {
        if (joint.parent < -1 || joint.parent >= count) return "Joint '" + joint.name + "' belongs to a joint that does not exist";
        if (joint.leader < -1 || joint.leader >= count) return "Joint '" + joint.name + "' bends with a joint that does not exist";
        int at = joint.parent;
        for (int steps = 0; at >= 0; ++steps) {
            if (steps > count) return "Joint '" + joint.name + "' belongs to itself";
            at = rig.joints[static_cast<std::size_t>(at)].parent;
            if (at >= count) break;
        }
    }
    for (const auto& piece : rig.pieces) {
        if (piece.joint < 0 || piece.joint >= count) return "A piece belongs to a joint that does not exist";
    }
    for (const auto& shine : rig.lights) {
        if (shine.joint < -1 || shine.joint >= count) return "A light belongs to a joint that does not exist";
    }
    return "";
}

bool canLook(double up) { return std::abs(straight(up)) <= furthestLook; }

Facing allowed(const Facing& facing) {
    Facing result = facing;
    result.across = around(stepped(facing.across));
    result.lean = around(stepped(facing.lean));
    result.up = std::clamp(stepped(straight(facing.up)), -furthestLook, furthestLook);
    return result;
}

Facing towards(const Vec3& way, const Facing& before) {
    constexpr double degrees = 180 / std::numbers::pi;
    Facing result = before;
    const double flat = std::hypot(way.x, way.z);
    if (flat > 1e-6) result.across = std::atan2(-way.x, -way.z) * degrees;
    if (flat > 1e-6 || std::abs(way.y) > 1e-6) result.up = std::atan2(way.y, flat) * degrees;
    return result;
}

Facing closer(const Facing& now, const Facing& wanted, double most) {
    Facing result = wanted;
    const auto one = [&](double from, double to) { return from + std::clamp(straight(to - from), -most, most); };
    result.across = one(now.across, wanted.across);
    result.lean = one(now.lean, wanted.lean);
    result.up = now.up + std::clamp(wanted.up - now.up, -most, most); // never over the top
    return allowed(result);
}

std::vector<JointPlace> placesOf(const Rig& rig, const Pose& pose, const Facing& given) {
    const Facing facing = allowed(given);
    const auto head = rig.head();
    const bool whole = facing.wholeBody || !head;
    const Rotation upwards = rotation(Turn{facing.up, 0, 0});
    Rotation body = rotation(Turn{0, facing.across, 0});
    if (whole) body = combine(body, upwards);
    body = combine(body, rotation(Turn{0, 0, facing.lean}));

    std::vector<JointPlace> places(rig.joints.size());
    std::vector<bool> known(rig.joints.size());
    const auto work = [&](const auto& self, std::size_t i) -> const JointPlace& {
        if (known[i]) return places[i];
        const Joint& joint = rig.joints[i];
        const JointPlace parent = joint.parent < 0 ? JointPlace{body, {}} : self(self, static_cast<std::size_t>(joint.parent));
        JointPose own;
        if (const auto found = pose.find(joint.name); found != pose.end()) own = found->second;
        Rotation turn = rotation(own.turn);
        if (!whole && i == *head) turn = combine(upwards, turn);
        // Turns around the joint, and then goes along with its parent.
        const Vec3 move = plus(minus(joint.place, apply(turn, joint.place)), own.move);
        places[i] = {combine(parent.turn, turn), parent.of(move)};
        known[i] = true;
        return places[i];
    };
    for (std::size_t i = 0; i < places.size(); ++i) (void)work(work, i);
    // For lights that belong to no joint.
    places.push_back({body, {}});
    return places;
}

Posed posed(const Rig& rig, const Pose& pose, const Facing& facing) { return posedAt(rig, placesOf(rig, pose, facing)); }

void backFirst(const Rig& rig, Posed& posed) {
    if (rig.zIsHeight) return;
    std::stable_sort(posed.parts.begin(), posed.parts.end(), [](const LookPart& a, const LookPart& b) { return a.position.z > b.position.z + 1e-9; });
}

Posed posedAt(const Rig& rig, const std::vector<JointPlace>& places) {
    Posed result;
    for (const auto& piece : rig.pieces) {
        const JointPlace& place = places.at(static_cast<std::size_t>(piece.joint));
        LookPart part = piece.look;
        part.position = place.of(part.position);
        part.turn = turnOf(combine(place.turn, rotation(part.turn)));
        if (rig.zIsHeight) {
            part.position = geometry::swapUp(part.position);
            part.turn = geometry::swapUp(part.turn);
        }
        result.parts.push_back(std::move(part));
    }
    backFirst(rig, result);
    for (const auto& shine : rig.lights) {
        const JointPlace& place = places.at(shine.joint < 0 ? places.size() - 1 : static_cast<std::size_t>(shine.joint));
        Light light = shine.light;
        light.position = place.of(light.position);
        if (light.towards) light.towards = apply(place.turn, *light.towards);
        result.lights.push_back(rig.zIsHeight ? swapUp(light) : light);
    }
    return result;
}

Light swapUp(const Light& light) {
    Light result = light;
    result.position = geometry::swapUp(light.position);
    if (light.towards) result.towards = geometry::swapUp(*light.towards);
    return result;
}

LookPart swapUp(const LookPart& part) {
    LookPart result = part;
    result.position = geometry::swapUp(part.position);
    result.turn = geometry::swapUp(part.turn);
    result.size = geometry::swapUp(part.size);
    if (part.mesh) {
        Mesh mesh = *part.mesh;
        for (auto& point : mesh.points) point = geometry::swapUp(point);
        // Swapping two directions is a mirror, which turns every face inside out.
        for (auto& face : mesh.faces) std::reverse(face.begin(), face.end());
        for (auto& corners : mesh.facePicture) std::reverse(corners.begin(), corners.end());
        for (auto& corners : mesh.cornerNormals) {
            std::reverse(corners.begin(), corners.end());
            for (auto& normal : corners) normal = geometry::swapUp(normal);
        }
        result.mesh = std::make_shared<const Mesh>(std::move(mesh));
    }
    return result;
}

// Only the shapes change here, so they are made once. posed swaps the rest.
Rig swapUp(Rig rig) {
    for (auto& piece : rig.pieces) {
        const LookPart swapped = swapUp(piece.look);
        piece.look.mesh = swapped.mesh;
        piece.look.size = swapped.size;
    }
    rig.zIsHeight = !rig.zIsHeight;
    return rig;
}

} // namespace accursed