// Made by AI
#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/environment.hpp"

namespace accursed {

// Sent when the player holds something else.
struct HoldingChanged {};

// How something looks that has no [held], because players put it together.
struct MadeLook {
    std::vector<LookPart> parts;
    Turn turn;
};

// The "holding" contract: shows what players and NPCs have in their hands, the spells that are ready on each hand,
// and a book that floats before the chest with its own spell in front of it. With [holding] and [held].
class Holding {
public:
    virtual ~Holding() = default;

    // What the player holds, as one line. Empty for nothing. Other computers can show it with 'show'.
    [[nodiscard]] virtual const std::string& held() const = 0;
    // Lets an object of the current scene hold what such a line says. What this game does not know is left out.
    virtual void show(ObjectId object, const std::string& held) = 0;
    // Lets it swing what it has in its main hand, such as at work, until this is called with false.
    virtual void swing(ObjectId object, bool swings) = 0;
    // Whether there is something in its main hand. A spell does not count.
    [[nodiscard]] virtual bool armed(ObjectId object) const = 0;
    // Whether there is such a [held].
    [[nodiscard]] virtual bool knows(const std::string& held) const = 0;
    // How many things are shown now, of everyone together.
    [[nodiscard]] virtual int shown() const = 0;
    // For those things. The first one gives a short name for the look of an item, or nothing for other items. It is
    // the same on every computer. The other one makes the look of such a name. Null for none.
    virtual void useMade(std::function<std::string(const std::string& item)> shapeOf, std::function<std::optional<MadeLook>(const std::string& shape)> lookOf) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeHolding();

} // namespace accursed
