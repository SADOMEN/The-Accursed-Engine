// Made by AI
// The movements that come with the engine. They use the part names of the base
// models. A game can replace each of them with a text file of the same name.
//
// Turning around x is forwards when positive, for anything that hangs down.

#include "accursed/animation/clip.hpp"

namespace accursed {

namespace {

ClipKey key(double time, Turn turn, Vec3 move = {}) { return {time, {turn, move}}; }

// From one turn to the other and back.
std::vector<ClipKey> swing(double length, Turn one, Turn other) { return {key(0, one), key(length / 2, other), key(length, one)}; }

// The names of a whole arm or leg, or of its upper half.
void both(Clip& clip, const std::string& side, const std::string& limb, const std::vector<ClipKey>& keys) {
    clip.joints[side + " " + limb] = clip.joints[side + " upper " + limb] = keys;
}

void flap(Clip& clip, double seconds) {
    const int times = std::max(static_cast<int>(clip.length / seconds + 0.5), 1);
    for (const double side : {-1.0, 1.0}) {
        auto& keys = clip.joints[side < 0 ? "left wing" : "right wing"];
        for (int i = 0; i <= times * 2; ++i) keys.push_back(key(clip.length * i / (times * 2), {0, 0, side * (i % 2 == 0 ? 35 : -25)}));
    }
}

// Only its base. The other joints of a tail follow it when the model says so.
void sway(Clip& clip, double degrees) { clip.joints["tail"] = clip.joints["tail 1"] = swing(clip.length, {0, -degrees, 0}, {0, degrees, 0}); }

Clip stand() {
    Clip clip{.name = "stand", .length = 3};
    both(clip, "left", "arm", swing(3, {0, 0, -2}, {0, 0, -6}));
    both(clip, "right", "arm", swing(3, {0, 0, 2}, {0, 0, 6}));
    for (const std::string side : {"left", "right"}) clip.joints[side + " lower arm"] = {key(0, {8, 0, 0})};
    flap(clip, 0.4);
    sway(clip, 8);
    return clip;
}

Clip walk() {
    constexpr double length = 0.6;
    Clip clip{.name = "walk", .length = length};
    both(clip, "left", "leg", swing(length, {28, 0, 0}, {-28, 0, 0}));
    both(clip, "right", "leg", swing(length, {-28, 0, 0}, {28, 0, 0}));
    both(clip, "left", "arm", swing(length, {-24, 0, -3}, {24, 0, -3}));
    both(clip, "right", "arm", swing(length, {24, 0, 3}, {-24, 0, 3}));
    for (const std::string side : {"left", "right"}) clip.joints[side + " lower arm"] = {key(0, {18, 0, 0})};
    // A knee bends while its leg comes forward.
    clip.joints["left lower leg"] = {key(0, {0, 0, 0}), key(length / 2, {-10, 0, 0}), key(length * 0.75, {-55, 0, 0}), key(length, {0, 0, 0})};
    clip.joints["right lower leg"] = {key(0, {-10, 0, 0}), key(length / 4, {-55, 0, 0}), key(length / 2, {0, 0, 0}), key(length, {-10, 0, 0})};
    // Lowest when the legs are furthest apart, so that the feet stay on the ground.
    for (const char* body : {"torso", "body"}) {
        clip.joints[body] = {key(0, {}, {0, -0.07, 0}), key(length / 4, {}), key(length / 2, {}, {0, -0.07, 0}), key(length * 0.75, {}), key(length, {}, {0, -0.07, 0})};
    }
    // Four legs: the ones across from each other go together.
    for (const char* leg : {"front left leg", "back right leg"}) clip.joints[leg] = swing(length, {35, 0, 0}, {-35, 0, 0});
    for (const char* leg : {"front right leg", "back left leg"}) clip.joints[leg] = swing(length, {-35, 0, 0}, {35, 0, 0});
    // Legs that stick out sideways.
    for (int i = 1; i <= 4; ++i) {
        const double way = i % 2 == 0 ? 25 : -25;
        clip.joints["left leg " + std::to_string(i)] = swing(length, {0, way, 0}, {0, -way, 0});
        clip.joints["right leg " + std::to_string(i)] = swing(length, {0, way, 0}, {0, -way, 0});
    }
    flap(clip, 0.3);
    sway(clip, 14);
    return clip;
}

Clip jump() {
    Clip clip{.name = "jump", .length = 0.2, .repeat = false};
    const auto go = [](Turn to) { return std::vector<ClipKey>{key(0, {}), key(0.2, to)}; };
    both(clip, "left", "leg", go({40, 0, 0}));
    both(clip, "right", "leg", go({-20, 0, 0}));
    both(clip, "left", "arm", go({-25, 0, -30}));
    both(clip, "right", "arm", go({45, 0, 30}));
    for (const std::string side : {"left", "right"}) {
        clip.joints[side + " lower arm"] = go({35, 0, 0});
        clip.joints[side + " lower leg"] = go({-50, 0, 0});
    }
    for (const char* leg : {"front left leg", "front right leg"}) clip.joints[leg] = go({45, 0, 0});
    for (const char* leg : {"back left leg", "back right leg"}) clip.joints[leg] = go({-45, 0, 0});
    return clip;
}

Clip fall() {
    Clip clip{.name = "fall", .length = 0.6};
    both(clip, "left", "arm", swing(0.6, {0, 0, -100}, {0, 0, -130}));
    both(clip, "right", "arm", swing(0.6, {0, 0, 100}, {0, 0, 130}));
    both(clip, "left", "leg", {key(0, {15, 0, 0})});
    both(clip, "right", "leg", {key(0, {-15, 0, 0})});
    for (const std::string side : {"left", "right"}) clip.joints[side + " lower leg"] = {key(0, {-20, 0, 0})};
    flap(clip, 0.2);
    return clip;
}

Clip sit(const char* name, double legs, double apart) {
    Clip clip{.name = name, .length = 3};
    both(clip, "left", "leg", {key(0, {legs, 0, -apart})});
    both(clip, "right", "leg", {key(0, {legs, 0, apart})});
    both(clip, "left", "arm", swing(3, {32, 0, -4}, {35, 0, -4}));
    both(clip, "right", "arm", swing(3, {32, 0, 4}, {35, 0, 4}));
    for (const std::string side : {"left", "right"}) {
        clip.joints[side + " lower arm"] = {key(0, {25, 0, 0})};
        clip.joints[side + " lower leg"] = {key(0, {-legs, 0, 0})};
    }
    return clip;
}

Clip wave() {
    Clip clip = stand();
    clip.name = "wave";
    clip.length = 3;
    std::vector<ClipKey> keys{key(0, {0, 0, 165})};
    for (int i = 1; i <= 8; ++i) keys.push_back(key(3.0 * i / 8, {0, 0, i % 2 == 0 ? 165.0 : 130.0}));
    both(clip, "right", "arm", keys);
    clip.joints["right lower arm"] = {key(0, {0, 0, 0})};
    return clip;
}

} // namespace

const std::vector<Clip>& usualClips() {
    static const std::vector<Clip> clips{stand(), walk(), jump(), fall(), wave(), sit("sit", 85, 4), sit("ride", 30, 28)};
    return clips;
}

} // namespace accursed