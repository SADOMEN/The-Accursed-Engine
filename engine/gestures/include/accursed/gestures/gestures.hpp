// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// Sent when somebody makes a movement on this computer, so that others can see it too.
struct Gestured {
    ObjectId object = 0;
    std::string animation;
    bool mirrored = false;
};

// The "gestures" contract: how players and creatures move when they attack or cast a spell. A game can choose other
// animations with [gestures], 'attack animation' of an [object] and 'animation' of a [gear].
class Gestures {
public:
    virtual ~Gestures() = default;
    // Makes a movement that somebody on another computer made. Nothing happens when this game does not know it.
    virtual void show(ObjectId object, const std::string& animation, bool mirrored) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeGestures();

} // namespace accursed
