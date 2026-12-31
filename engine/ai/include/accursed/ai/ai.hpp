// Made by AI
#pragma once

// How NPCs decide where to go, and how they find a way there.
// Directions are the same in every environment here: y is up.

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/kernel/part_shelf.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// Somebody else an NPC knows about.
struct SeenCharacter {
    ObjectId id = 0;
    Vec3 position;
    double distance = 0;
};

// Everything an NPC knows at one moment.
struct MindView {
    Vec3 position, home;     // home is where it started
    double seconds = 0;      // since the last time
    double wanders = 0, chases = 0; // the settings of the object, in meters
    bool deep = false;       // whether it can walk along z as well
    std::vector<SeenCharacter> players; // those it can see, the nearest first
    std::optional<Vec3> called;         // what another NPC of its group is after
    bool arrived = false, stuck = false; // how the last goal went
    std::function<double(double from, double to)> chance;
};

// What it wants to do now.
struct Thought {
    std::optional<Vec3> goal; // empty to stand still
    double speed = 1;         // a part of its own speed
    bool hunting = false;     // it is after a player, so it looks at them and calls its group
};

// Each NPC has a mind of its own, so it can remember things. Write one of these for a new behaviour.
class Mind {
public:
    virtual ~Mind() = default;
    virtual Thought think(const MindView& view) = 0;
};

// A question for the way from one place to another.
struct PathAsk {
    Vec3 from, to;          // the middle of the one who walks
    Vec3 size{1, 1, 1};
    bool jumps = true;      // whether it can get onto a block that is 1 meter high
    double deepestDrop = 3; // meters it dares to go down at once
    // Whether something is in the way in the space from low to high.
    std::function<bool(const Vec3& low, const Vec3& high)> solid;
    // For somebody who has to get there from far away: looks for longer, and when that finds no way, the answer is one
    // to the nearest place that was found.
    bool determined = false;
    // Whether it would get hurt in that space, or empty when nothing can hurt it. It only goes through such places to get
    // out of them.
    std::function<bool(const Vec3& low, const Vec3& high)> hurts = {};
};

// The "ai" contract. Objects use it with the setting 'mind'.
class Ai {
public:
    virtual ~Ai() = default;
    // Mods add their own minds here. There already: roamer, guard, follower and coward.
    [[nodiscard]] virtual PartShelf<Mind>& minds() = 0;
    // The places to walk to, one after another. Empty when there is no way, or it is too far.
    [[nodiscard]] virtual std::vector<Vec3> findPath(const PathAsk& ask) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeAi();

} // namespace accursed
