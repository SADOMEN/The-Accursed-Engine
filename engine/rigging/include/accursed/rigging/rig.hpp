// Made by AI
#pragma once

// A rig is what makes a model able to move: joints that its pieces turn around.
// Everything here is measured in the model, where y is up and the front faces -z.

#include <array>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"

namespace accursed {

// ---- Numbers worth changing ----
constexpr double facingStep = 1.5;    // players and NPCs turn this many degrees at a time
constexpr double furthestLook = 90; // they can look from straight up to straight down

// How a joint holds the part that hangs on it.
enum class Hold { stiff, springy, loose }; // stiff follows the animation, springy swings back to it, and loose hangs down

// How soft and how jiggly each spot of a part is, from 0 to 100. The values are on a grid through the box of the part:
// first left to right, then up, then from the front to the back. In between they change evenly.
struct SoftPaint {
    static constexpr int across = 9; // values along each side
    static constexpr std::size_t count = across * across * across;
    std::array<float, count> softness{}, jiggle{};

    [[nodiscard]] static std::size_t number(int x, int y, int z) { return static_cast<std::size_t>(x + across * (y + across * z)); }
    [[nodiscard]] static double at(const std::array<float, count>& values, const Vec3& place); // from -0.5 to 0.5 each way
    [[nodiscard]] bool anySoft() const;
    bool operator==(const SoftPaint&) const = default;
};

// What a part is made of. A part that is all firm and stiff only moves by its animation. See soft.hpp.
struct Substance {
    double softness = 0;      // 0 never changes its shape, 70 is jelly, and 100 is no more than a puddle
    double springsBack = 100; // 0 keeps every dent, and 100 none
    double wobble = 40;       // how long it goes on wobbling, from 0 to 100
    Hold hold = Hold::stiff;
    std::shared_ptr<const SoftPaint> paint = {}; // or empty when it is the same everywhere. It goes before softness and wobble
    bool ripples = false; // each step or landing sends one ripple up through it, and it never wobbles

    bool operator==(const Substance&) const = default;
    [[nodiscard]] bool soft() const { return paint ? paint->anySoft() : softness > 0; }
    [[nodiscard]] bool still() const { return !soft() && hold == Hold::stiff; }
};

// What happens to a whole model during an animation.
struct Happening {
    enum class Hit { none, above, front, back, left, right };
    double fall = 0;       // it falls from this many meters at the start, or stays when 0
    Hit hit = Hit::none;   // a heavy ball comes from this side
    double hitTime = 0.5;  // seconds from the start
    double hitSpeed = 6;   // meters per second

    bool operator==(const Happening&) const = default;
    [[nodiscard]] bool any() const { return fall > 0 || hit != Hit::none; }
};

// A point that pieces turn around, such as a shoulder. When its parent moves, it moves along.
struct Joint {
    std::string name;
    int parent = -1; // a joint's number, or -1 when it belongs to nothing
    Vec3 place;      // compared with the object
    int leader = -1; // the joint whose turns this one copies on top of its own, or -1
    double behind = 0; // 0 is at the same moment. In a wave it is above 0, up to 1 for the last joint
    Substance substance = {};
};

struct Rig {
    struct Piece {
        int joint = 0;
        LookPart look; // placed as if nothing has moved
    };
    struct Shine {
        int joint = -1; // or -1 when it only turns with the whole object
        Light light;
    };
    std::vector<Joint> joints;
    std::vector<Piece> pieces;
    std::vector<Shine> lights;
    bool zIsHeight = false; // made ready for a world where z is height, by swapUp

    [[nodiscard]] std::optional<std::size_t> find(const std::string& joint) const;
    [[nodiscard]] std::optional<std::size_t> head() const; // the first joint with "head" in its name
};

// Empty when the rig can be used, or else what is wrong with it.
[[nodiscard]] std::string problemOf(const Rig& rig);

// How far a joint is turned and moved, compared with how the model was made.
struct JointPose {
    Turn turn;
    Vec3 move;
    bool operator==(const JointPose&) const = default;
};
using Pose = std::map<std::string, JointPose>; // joints that are left out stay as they are

// Which way a player or NPC faces, in degrees. All 0 is the way the model was made.
struct Facing {
    double across = 0;      // around the up direction
    double up = 0;          // 0 is straight ahead, 90 is straight up, and 270 or -90 is straight down
    double lean = 0;        // over to one side
    bool wholeBody = false; // looking up and down tilts the whole body, and not only the head

    bool operator==(const Facing&) const = default;
};

// Whether an angle is between straight down and straight up.
[[nodiscard]] bool canLook(double up);
// In whole steps of facingStep, and never past straight up or down. across and lean go from 0 to 360, up from -90 to 90.
[[nodiscard]] Facing allowed(const Facing& facing);
// The way from one place to another. Keeps the other angles of before.
[[nodiscard]] Facing towards(const Vec3& way, const Facing& before = {});
// One step closer to wanted, by at most this many degrees for each angle, and around the short way.
[[nodiscard]] Facing closer(const Facing& now, const Facing& wanted, double most);

// Where a joint takes the things that belong to it.
struct JointPlace {
    geometry::Rotation turn;
    Vec3 move;
    [[nodiscard]] Vec3 of(const Vec3& p) const { return geometry::plus(geometry::apply(turn, p), move); }
};
[[nodiscard]] std::vector<JointPlace> placesOf(const Rig& rig, const Pose& pose, const Facing& facing = {});

// How to draw the rig in a pose. Flat pictures draw parts in order, so the ones at the back come first.
struct Posed {
    std::vector<LookPart> parts;
    std::vector<Light> lights;
};
[[nodiscard]] Posed posed(const Rig& rig, const Pose& pose, const Facing& facing = {});
[[nodiscard]] Posed posedAt(const Rig& rig, const std::vector<JointPlace>& places); // as from placesOf
// Puts the parts at the back first, for a rig that needs it.
void backFirst(const Rig& rig, Posed& posed);

// The same for a world where z is height, and back again.
[[nodiscard]] LookPart swapUp(const LookPart& part);
[[nodiscard]] Light swapUp(const Light& light);
[[nodiscard]] Rig swapUp(Rig rig);

} // namespace accursed