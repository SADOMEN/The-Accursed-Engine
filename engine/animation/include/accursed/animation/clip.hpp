// Made by AI
#pragma once

// A clip is one movement, such as walking: how joints turn as time goes by.

#include <map>
#include <string>
#include <vector>

#include "accursed/rigging/rig.hpp"

namespace accursed {

struct ClipKey {
    double time = 0; // seconds from the start
    JointPose pose;
};

struct Clip {
    std::string name;
    double length = 1;  // seconds
    bool repeat = true; // or else it stops at the end
    // The keys of each joint, in order of time. A rig only uses the joints it has, so one clip
    // can suit many models.
    std::map<std::string, std::vector<ClipKey>> joints;
    Happening happening = {}; // whether the model falls or is hit

    [[nodiscard]] bool empty() const { return joints.empty() && !happening.any(); }
};

// Empty when the clip can be used, or else what is wrong with it.
[[nodiscard]] std::string problemOf(const Clip& clip);

// The pose at a time, going smoothly from one key to the next.
[[nodiscard]] Pose poseAt(const Clip& clip, double seconds);
// The same, with the joints that copy the turns of another one. In a wave they do so a little later.
[[nodiscard]] Pose poseAt(const Clip& clip, double seconds, const Rig& rig);
// A pose that is held still, with those joints. A wave then has the shape of an S.
[[nodiscard]] Pose withFollowers(Pose pose, const Rig& rig);
// Between two poses: 0 is all from, and 1 is all to.
[[nodiscard]] Pose mixed(const Pose& from, const Pose& to, double share);

// The clips that come with the engine: stand, walk, jump, fall, wave, sit and ride,
// and those of attacks: swing, punch, swipe, clap and bite.
[[nodiscard]] const std::vector<Clip>& usualClips();

} // namespace accursed