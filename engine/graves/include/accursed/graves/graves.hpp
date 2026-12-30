// Made by AI
#pragma once

#include <memory>
#include <optional>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// Somebody of a village who died, or who turned into a creature.
struct Departed {
    std::string person; // the id of the "people" contract
    std::string name;
    int age = 0;
    bool turned = false;
    std::optional<BlockPlace> grave;
};

// The "graves" contract: people of villages can be hurt, get sick, turn into creatures, die, be mourned, and come
// back, with [graves] and [sickness]. The commands are "perish", "infect", "read grave" and "heal turned".
class Graves {
public:
    virtual ~Graves() = default;

    [[nodiscard]] virtual std::optional<Departed> departed(const std::string& person) const = 0;
    [[nodiscard]] virtual bool isSick(const std::string& person) const = 0;
    // These are for the host.
    virtual void infect(const std::string& person) = 0;
    virtual void cure(const std::string& person) = 0;
    virtual void die(const std::string& person) = 0;
    // Back among the living, also from being a creature. False when they are not gone.
    virtual bool bringBack(const std::string& person, bool sick) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeGraves();

} // namespace accursed
