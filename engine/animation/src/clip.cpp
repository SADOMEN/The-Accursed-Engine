// Made by AI
#include "accursed/animation/clip.hpp"

#include <algorithm>
#include <cmath>

namespace accursed {

using namespace geometry;

namespace {

JointPose between(const JointPose& a, const JointPose& b, double share) {
    const auto one = [&](double from, double to) { return from + (to - from) * share; };
    return {{one(a.turn.x, b.turn.x), one(a.turn.y, b.turn.y), one(a.turn.z, b.turn.z)}, plus(times(a.move, 1 - share), times(b.move, share))};
}

} // namespace

std::string problemOf(const Clip& clip) {
    if (clip.name.empty()) return "An animation needs a name";
    if (!(clip.length > 0) || !(clip.length <= 3600)) return "An animation has to take more than 0 and at most 3600 seconds";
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
    const double time = clip.repeat ? seconds - std::floor(seconds / clip.length) * clip.length : std::clamp(seconds, 0.0, clip.length);
    Pose pose;
    for (const auto& [joint, keys] : clip.joints) {
        const auto after = std::upper_bound(keys.begin(), keys.end(), time, [](double t, const ClipKey& key) { return t < key.time; });
        if (after == keys.begin()) pose[joint] = keys.front().pose;
        else if (after == keys.end()) pose[joint] = keys.back().pose;
        else {
            const ClipKey& before = *(after - 1);
            const double share = (time - before.time) / (after->time - before.time);
            pose[joint] = between(before.pose, after->pose, share * share * (3 - 2 * share)); // starts and ends slowly
        }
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