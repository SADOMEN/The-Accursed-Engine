// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "vehicles" contract: things and animals that players ride and steer, with [vehicle].
//
// A vehicle is an [object] of the scene, so it is saved and shared like all others. The computer of the host moves it,
// and gets told what the one in the first seat does. Every computer seats its own player.
class Vehicles {
public:
    virtual ~Vehicles() = default;
    // The object that the player of this computer rides, or empty.
    [[nodiscard]] virtual std::string riding() const = 0;
    // Gets on, or off when already on it. False when there is no free seat, or it is no vehicle.
    virtual bool ride(const std::string& object) = 0;
    virtual void getOff() = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeVehicles();

} // namespace accursed
