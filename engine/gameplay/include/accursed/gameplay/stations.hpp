// Made by AI
#pragma once

#include <string>
#include <vector>

#include "accursed/commands/commands.hpp"

namespace accursed {

// What the crafting menu asks about the stations that recipes need. engine/stations answers this
// with blocks in the world. Without it, a station is only a name in "crafting <station>".
class CraftingStations {
public:
    virtual ~CraftingStations() = default;
    [[nodiscard]] virtual bool has(const std::string& station) const = 0;
    [[nodiscard]] virtual std::string title(const std::string& station) const = 0; // the name itself when it is not known
    [[nodiscard]] virtual std::string text(const std::string& station) const = 0;
    // Whether this one can make what is for another one.
    [[nodiscard]] virtual bool makes(const std::string& station, const std::string& wanted) const = 0;
    // The finished ones that the player can reach.
    [[nodiscard]] virtual std::vector<std::string> near() const = 0;
    // Before one is used. When it is not finished yet, this tells the player so, and is false.
    [[nodiscard]] virtual bool ready(const std::string& station, const Doer& doer) = 0;
};

} // namespace accursed
