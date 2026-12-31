// Made by AI
#pragma once

#include <memory>
#include <stdexcept>
#include <string>

#include "accursed/animation/clip.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

class AnimationError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// A movement that is made once on top of another animation, such as a blow while walking.
struct Act {
    std::string clip;
    bool mirrored = false; // left and right are the other way round
    double time = 0;       // seconds since it began
    double share = 0;      // how much of it is seen, from 0 to 1. It comes and goes smoothly
    Pose pose;             // now, if it was all of what is seen
};

// The "animation" contract. Moves the joints of objects that have a rig.
class Animation {
public:
    virtual ~Animation() = default;

    // Adds a clip, or replaces the one with the same name.
    virtual void setClip(Clip clip) = 0;
    // Null when there is none.
    [[nodiscard]] virtual const Clip* findClip(const std::string& name) const = 0;

    // Goes over to a clip, smoothly. If it is already playing it goes on, and only the speed changes.
    virtual void play(const std::string& scene, ObjectId object, const std::string& clip, double speed = 1) = 0;
    // The name of the clip, or empty.
    [[nodiscard]] virtual std::string playing(const std::string& scene, ObjectId object) const = 0;

    // Plays a clip once, on top of what is playing: only the joints of this clip move differently. A joint named
    // "everything" stands for all that belongs to no other joint, so that the whole model moves.
    virtual void act(const std::string& scene, ObjectId object, const std::string& clip, bool mirrored = false) = 0;
    // Null when nothing is.
    [[nodiscard]] virtual const Act* acting(const std::string& scene, ObjectId object) const = 0;
};

// The Animation module that comes with the engine.
[[nodiscard]] std::unique_ptr<Module> makeAnimation();

} // namespace accursed