// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

// The "factions" contract: sides of creatures and people that fight each other, with [factions] and [faction]. One that
// is neutral only fights those who attacked it first. The command is "provoke".
struct Person;

class Factions {
public:
    virtual ~Factions() = default;

    // The name of a [faction], or empty for somebody who belongs to none.
    [[nodiscard]] virtual std::string of(ObjectId object) const = 0;
    // The same for somebody from a village, also when they are not there now, and what a faction is called.
    [[nodiscard]] virtual std::string ofPerson(const Person& person) const = 0;
    [[nodiscard]] virtual std::string title(const std::string& faction) const = 0;
    // For the host: whether a creature goes after an enemy now, who is no player.
    [[nodiscard]] virtual bool fighting(ObjectId object) const = 0;
    // Whether those of the first one attack those of the second one now.
    [[nodiscard]] virtual bool attacks(const std::string& faction, const std::string& other) const = 0;
    // Somebody of the second one hurt somebody of the first one, who remember that for a while.
    virtual void provoke(const std::string& faction, const std::string& by) = 0;
    // The same for a player, by name, or empty for the one on this computer.
    virtual void provokedBy(const std::string& faction, const std::string& player = "") = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeFactions();

} // namespace accursed
