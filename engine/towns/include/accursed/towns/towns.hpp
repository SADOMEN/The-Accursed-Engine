// Made by AI
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// A room of a village that counts as something, by what stands in it.
struct TownBuilding {
    std::string kind;    // the name of a [housing]
    BlockPlace start;    // a free place inside
    BlockPlace low, high; // its corners
    std::vector<BlockPlace> beds;
    bool added = false;  // by a player
};

// What a village is like now.
// Somebody who sleeps in the village for some days.
struct TownVisitor {
    BlockPlace bed;
    std::string job;
    long long until = 0;                       // the day on which they go on
};

struct Town {
    std::string id, name;
    BlockPlace middle;
    std::vector<TownBuilding> buildings;
    std::map<std::string, std::string> ranks;  // by the name of a player, with an empty one for who owns the world
    std::map<std::string, std::size_t> laws;   // which choice of each [law]
    std::map<int, BlockPlace> newcomers;       // by their number, with their bed
    std::map<int, TownVisitor> visitors;
    double treasury = 0;
    long long day = -1;                        // the last one that was counted, or -1
};

// The "towns" contract: villages have buildings, ranks for players, laws and a treasury, with [towns], [housing],
// [rank] and [law]. The command "blueprint" shows them.
class Towns {
public:
    virtual ~Towns() = default;

    // The one that a place belongs to, or nothing.
    [[nodiscard]] virtual std::optional<Town> at(const Vec3& place) = 0;
    // The rank that a player has there, or empty. The one who owns the world has an empty name.
    [[nodiscard]] virtual std::string rank(const std::string& town, const std::string& player) const = 0;
    // How many times as frequent something is because of the laws: "newcomers", "weddings" or "births".
    [[nodiscard]] virtual double rate(const std::string& town, const std::string& what) const = 0;
    // For the host: there is a new room at this free place, such as in a building that was just finished. If it counts
    // as something, the village has one more building a moment later.
    virtual void notice(const BlockPlace& inside) = 0;
    // For the host: coins for the treasury, such as from trade.
    virtual void earn(const std::string& town, double coins) = 0;
    // One more line in that menu, for as long as shown says so.
    struct Extra {
        std::string title;
        std::function<bool()> shown;
        std::function<void()> chosen;
    };
    virtual void offer(Extra extra) = 0;
    // Opens the menu about the village where the player is.
    virtual void blueprint() = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeTowns();

} // namespace accursed
