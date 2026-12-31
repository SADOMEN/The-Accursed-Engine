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

// Low, with bent knees and the head up.
Clip low(const char* name, bool walks) {
    const double length = walks ? 0.8 : 3;
    Clip clip{.name = name, .length = length};
    const double step = walks ? 24 : 0;
    both(clip, "left", "leg", swing(length, {42 + step, 0, -3}, {42 - step, 0, -3}));
    both(clip, "right", "leg", swing(length, {42 - step, 0, 3}, {42 + step, 0, 3}));
    for (const std::string side : {"left", "right"}) {
        const double way = side == "left" ? -1 : 1;
        clip.joints[side + " lower leg"] = {key(0, {-78, 0, 0})};
        both(clip, side, "arm", swing(length, {30 + way * step / 3, 0, way * 8}, {30 - way * step / 3, 0, way * 10}));
        clip.joints[side + " lower arm"] = {key(0, {45, 0, 0})};
    }
    for (const char* body : {"torso", "body"}) clip.joints[body] = {key(0, {}, {0, -0.2, 0}), key(length / 2, {}, {0, -0.22, 0}), key(length, {}, {0, -0.2, 0})};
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

// Attacks. They are made for the left arm of the model, which is its right hand when one looks through its eyes.
void arm(Clip& clip, const std::string& side, const std::vector<ClipKey>& keys, double bends = 5) {
    both(clip, side, "arm", keys);
    clip.joints[side + " lower arm"] = {key(0, {bends, 0, 0})};
}
// Down from above the shoulder, across to the other side.
Clip strike() {
    Clip clip{.name = "swing", .length = 0.5, .repeat = false};
    arm(clip, "left", {key(0, {120, 0, -15}), key(0.12, {165, 10, -20}), key(0.28, {40, -30, 0}), key(0.5, {15, -25, 0})}, 10);
    clip.joints["torso"] = {key(0, {}), key(0.12, {0, 12, 0}), key(0.28, {0, -14, 0}), key(0.5, {})};
    return clip;
}
Clip punch() {
    Clip clip{.name = "punch", .length = 0.4, .repeat = false};
    arm(clip, "left", {key(0, {20, 0, -5}), key(0.1, {-25, 0, -8}), key(0.2, {92, -14, 0}, {0, 0, -0.12}), key(0.28, {90, -14, 0}, {0, 0, -0.1}), key(0.4, {30, 0, 0})});
    clip.joints["torso"] = {key(0, {}), key(0.1, {0, 10, 0}), key(0.2, {0, -18, 0}), key(0.4, {})};
    return clip;
}
// The open hand goes from the outside to the front, and stays there for a moment.
Clip swipe() {
    Clip clip{.name = "swipe", .length = 0.55, .repeat = false};
    arm(clip, "left", {key(0, {70, 40, 0}), key(0.1, {85, 65, 0}), key(0.26, {95, -28, 0}), key(0.38, {95, -20, 0}), key(0.55, {50, 0, 0})});
    clip.joints["torso"] = {key(0, {}), key(0.1, {0, 10, 0}), key(0.26, {0, -10, 0}), key(0.55, {})};
    return clip;
}
Clip clap() {
    Clip clip{.name = "clap", .length = 0.65, .repeat = false};
    for (const double side : {-1.0, 1.0}) {
        arm(clip, side < 0 ? "left" : "right", {key(0, {75, -side * 45, 0}), key(0.14, {85, -side * 65, 0}), key(0.27, {92, side * 27, 0}, {0, 0, -0.05}), key(0.42, {92, side * 25, 0}, {0, 0, -0.08}), key(0.65, {50, 0, 0})});
    }
    return clip;
}
// For what has no arms: the whole body jumps at the other one, with the head first.
Clip bite() {
    Clip clip{.name = "bite", .length = 0.45, .repeat = false};
    clip.joints["everything"] = {key(0, {}), key(0.12, {}, {0, 0, 0.1}), key(0.24, {}, {0, 0.06, -0.3}), key(0.45, {})};
    clip.joints["head"] = {key(0, {}), key(0.12, {18, 0, 0}), key(0.24, {-14, 0, 0}), key(0.45, {})};
    clip.joints["tail"] = {key(0, {}), key(0.24, {25, 0, 0}), key(0.45, {})};
    return clip;
}

} // namespace

const std::vector<Clip>& usualClips() {
    static const std::vector<Clip> clips{stand(), walk(), jump(), fall(), wave(), sit("sit", 85, 4), sit("ride", 30, 28), strike(), punch(), swipe(), clap(), bite(), low("crouch", false), low("sneak", true)};
    return clips;
}

} // namespace accursed