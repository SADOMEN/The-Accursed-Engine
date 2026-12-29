// Made by AI
#pragma once

#include <optional>
#include <string>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/interface/interface.hpp"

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
    // Where the nearest finished one is that the player can reach.
    [[nodiscard]] virtual std::optional<Vec3> nearest(const std::string& station) const = 0;
    // Before one is used. When it is not finished yet, this tells the player so, and is false.
    [[nodiscard]] virtual bool ready(const std::string& station, const Doer& doer) = 0;
};

// What the crafting menu asks about recipes that take time. engine/processing answers this, with
// stations that work by themselves. Without it, such a recipe is done at once.
// 'at' is the block of the station, or nothing for any one that the player can reach.
class WorkingStations {
public:
    virtual ~WorkingStations() = default;
    // Opens a menu of its own for this station, such as for a chest. False when it has none.
    virtual bool open(const std::string& station, const Vec3& at) = 0;
    // How many of an item the station can use besides what the player carries.
    [[nodiscard]] virtual int within(const std::string& item, const std::string& recipe, const std::optional<Vec3>& at) const = 0;
    [[nodiscard]] virtual bool can(const std::string& recipe, const std::optional<Vec3>& at) const = 0;
    // Takes what it needs, and lets the station start as soon as it can.
    virtual bool order(const std::string& recipe, const std::optional<Vec3>& at) = 0;
    // Adds what the station is doing to its menu.
    virtual void fill(MenuData& menu, const std::string& station, const Vec3& at) = 0;
};

} // namespace accursed
