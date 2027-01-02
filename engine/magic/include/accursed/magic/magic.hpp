// Made by AI
#pragma once

#include <cstddef>
#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/rendering/rendering.hpp"

namespace accursed {

// How a spell looks before it is cast.
struct SpellLook {
    std::string spell, school; // either can be empty
    Color color;
    bool operator==(const SpellLook&) const = default;
};

// Sent when the player casts a spell. One that goes on for a while sends it again and again.
struct SpellCast {
    enum class By { mainHand, offHand, both, book };
    std::string spell;
    By by = By::mainHand;
    bool touches = false; // only what is close
};

// Sent when a spell with damage reaches a creature that is a friend as long as nobody hurts it.
struct SpellHurts {
    ObjectId object = 0;
};

// The "magic" contract: spells, with [spell], [school] and [magic], spells that players put together
// from [rune]s, pools such as mana that grow with use, with [pool], and what lasts for a while on a
// creature or the player, with [status].
// These throw a CommandError for something that the game does not have.
class Magic {
public:
    virtual ~Magic() = default;

    [[nodiscard]] virtual bool knows(const std::string& spell) const = 0; // also a [rune]
    virtual void learn(const std::string& spell) = 0;
    [[nodiscard]] virtual std::vector<std::string> known() const = 0;     // spells, also those the player made
    // The one that is cast with the command 'cast'. Empty when there is none.
    [[nodiscard]] virtual const std::string& ready() const = 0;
    virtual void makeReady(const std::string& spell) = 0;

    // The spell in a hand, or empty. One that needs both hands is in both, also when it is on the open page of the grimoire.
    [[nodiscard]] virtual std::string inHand(bool main) const = 0;
    [[nodiscard]] virtual std::string onPage() const = 0; // empty without a grimoire
    virtual void putInHand(const std::string& spell, bool main) = 0; // an empty one empties the hand
    virtual bool castHand(bool main) = 0;
    [[nodiscard]] virtual SpellLook lookOf(const std::string& spell) const = 0;
    // Where the player points. False when something is missing for it, such as mana.
    virtual bool cast(const std::string& spell) = 0;

    // A spell of the player's own: the name of a [rune] that says how it goes, then those for what it
    // does and those that change it. False when that is not possible.
    virtual bool make(const std::string& title, const std::vector<std::string>& runes) = 0;

    // How much there can be in a [pool] now.
    [[nodiscard]] virtual double most(const std::string& pool) const = 0;

    // Starts a [status], or lets it last as long as at first again. object is empty for the player.
    virtual void afflict(const std::string& status, const std::string& object, double seconds = 0) = 0;
    virtual void cure(const std::string& status, const std::string& object) = 0;
    [[nodiscard]] virtual bool has(const std::string& status, const std::string& object) const = 0;

    // Bolts in the air, places where a spell still works, and helpers.
    [[nodiscard]] virtual std::size_t flying() const = 0;
    [[nodiscard]] virtual std::size_t helpers() const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeMagic();

} // namespace accursed
