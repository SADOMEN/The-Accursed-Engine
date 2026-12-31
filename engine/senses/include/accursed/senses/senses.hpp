// Made by AI
#pragma once

// What creatures see, hear and smell, and players who sneak past them.

#include <memory>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// The "senses" contract.
class Senses {
public:
    virtual ~Senses() = default;
    // Whether this game has [senses]. Without it NPCs know about everybody who is near, as always.
    [[nodiscard]] virtual bool here() const = 0;
    // Whether an NPC could see, hear or smell another NPC now. Something with this reach that says nothing about its senses.
    [[nodiscard]] virtual bool perceives(ObjectId npc, ObjectId other, double reach) const = 0;
    // How sure an NPC is that this player is there, from 0 to 1. At 1 it comes.
    [[nodiscard]] virtual double sure(ObjectId npc, ObjectId player) const = 0;
    // How bright it is there, from 0 to 1. 1 is in the sun or next to a lamp.
    [[nodiscard]] virtual double light(const Vec3& at) const = 0;
    // The next wound of this NPC does not come from a player.
    virtual void hurtByOther(ObjectId npc) = 0;
    [[nodiscard]] virtual bool sneaking() const = 0; // the player of this computer
    virtual void sneak(bool on) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeSenses();

} // namespace accursed
