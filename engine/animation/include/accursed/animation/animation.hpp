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
};

// The Animation module that comes with the engine.
[[nodiscard]] std::unique_ptr<Module> makeAnimation();

} // namespace accursed