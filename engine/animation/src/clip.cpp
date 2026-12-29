// Made by AI
#include "accursed/animation/clip.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>

namespace accursed {

using namespace geometry;

namespace {

// ---- Numbers worth changing ----
constexpr double waveLength = 0.6; // how much of a swing to and fro the last joint of a wave is behind. More makes more curves

JointPose between(const JointPose& a, const JointPose& b, double share) {
    const auto one = [&](double from, double to) { return from + (to - from) * share; };
    return {{one(a.turn.x, b.turn.x), one(a.turn.y, b.turn.y), one(a.turn.z, b.turn.z)}, plus(times(a.move, 1 - share), times(b.move, share))};
}

void add(Turn& turn, const Turn& more, double share = 1) {
    turn.x += more.x * share;
    turn.y += more.y * share;
    turn.z += more.z * share;
}

JointPose poseIn(const Clip& clip, const std::vector<ClipKey>& keys, double seconds) {
    const double time = clip.repeat ? seconds - std::floor(seconds / clip.length) * clip.length : std::clamp(seconds, 0.0, clip.length);
    const auto after = std::upper_bound(keys.begin(), keys.end(), time, [](double t, const ClipKey& key) { return t < key.time; });
    if (after == keys.begin()) return keys.front().pose;
    if (after == keys.end()) return keys.back().pose;
    const ClipKey& before = *(after - 1);
    const double share = (time - before.time) / (after->time - before.time);
    return between(before.pose, after->pose, share * share * (3 - 2 * share)); // starts and ends slowly
}

} // namespace

std::string problemOf(const Clip& clip) {
    if (clip.name.empty()) return "An animation needs a name";
    if (!(clip.length > 0) || !(clip.length <= 3600)) return "An animation has to take more than 0 and at most 3600 seconds";
    const Happening& happening = clip.happening;
    if (!(happening.fall >= 0 && happening.fall <= 100)) return "A model can fall from 0 to 100 meters";
    if (!(happening.hitTime >= 0 && happening.hitTime <= 3600)) return "The time of the hit has to be from 0 to 3600 seconds";
    if (!(happening.hitSpeed > 0 && happening.hitSpeed <= 100)) return "The speed of the hit has to be more than 0 and at most 100 meters per second";
    for (const auto& [joint, keys] : clip.joints) {
        if (keys.empty()) return "Joint '" + joint + "' has no keys";
        for (std::size_t i = 0; i < keys.size(); ++i) {
            if (!(keys[i].time >= 0) || keys[i].time > clip.length + 1e-9) return "A key of '" + joint + "' is outside the animation, which takes " + std::to_string(clip.length) + " seconds";
            if (i > 0 && !(keys[i].time > keys[i - 1].time)) return "The keys of '" + joint + "' are not in order of time";
        }
    }
    return "";
}

Pose poseAt(const Clip& clip, double seconds) {
    Pose pose;
    for (const auto& [joint, keys] : clip.joints) pose[joint] = poseIn(clip, keys, seconds);
    return pose;
}

Pose poseAt(const Clip& clip, double seconds, const Rig& rig) {
    Pose pose = poseAt(clip, seconds);
    for (const auto& joint : rig.joints) {
        if (joint.leader < 0) continue;
        const auto found = clip.joints.find(rig.joints.at(static_cast<std::size_t>(joint.leader)).name);
        if (found == clip.joints.end()) continue;
        // To and fro takes two steps between keys.
        const double swing = found->second.size() < 2 ? 0 : 2 * clip.length / static_cast<double>(found->second.size() - 1);
        add(pose[joint.name].turn, poseIn(clip, found->second, seconds - joint.behind * waveLength * swing).turn);
    }
    return pose;
}

Pose withFollowers(Pose pose, const Rig& rig) {
    const Pose own = pose;
    for (const auto& joint : rig.joints) {
        if (joint.leader < 0) continue;
        const auto found = own.find(rig.joints.at(static_cast<std::size_t>(joint.leader)).name);
        if (found != own.end()) add(pose[joint.name].turn, found->second.turn, std::cos(2 * std::numbers::pi * waveLength * joint.behind));
    }
    return pose;
}

Pose mixed(const Pose& from, const Pose& to, double share) {
    if (share >= 1) return to;
    Pose result;
    for (const auto& [joint, pose] : from) result[joint] = between(pose, {}, share);
    for (const auto& [joint, pose] : to) {
        const auto old = from.find(joint);
        result[joint] = between(old == from.end() ? JointPose{} : old->second, pose, share);
    }
    return result;
}

} // namespace accursed