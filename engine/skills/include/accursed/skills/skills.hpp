// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "skills" contract: skills that grow by being used, with [skill], and perks to pick with the
// points that this gives, with [perk]. What a perk does is up to its commands.
// These throw a CommandError for a skill or perk that the game does not have.
class Skills {
public:
    virtual ~Skills() = default;

    [[nodiscard]] virtual int level(const std::string& skill) const = 0;
    // How far it is on its way to the next level, from 0 to 1.
    [[nodiscard]] virtual double progress(const std::string& skill) const = 0;
    virtual void train(const std::string& skill, double amount) = 0;

    // Of the player. It goes up with the levels of all the skills together, or with experience when
    // [leveling] says how much that takes. Levels are then also what perk points are bought with.
    [[nodiscard]] virtual int level() const = 0;
    [[nodiscard]] virtual int levelsLeft() const = 0; // that nothing was bought with yet
    virtual void gain(double experience) = 0;
    virtual bool buyPoint() = 0; // false when there are too few levels
    [[nodiscard]] virtual int points() const = 0; // to spend on perks
    [[nodiscard]] virtual bool has(const std::string& perk) const = 0;
    [[nodiscard]] virtual int rank(const std::string& perk) const = 0; // how many times it was taken
    [[nodiscard]] virtual bool canTake(const std::string& perk) const = 0;
    // False when it cannot be taken now.
    virtual bool take(const std::string& perk) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeSkills();

} // namespace accursed
