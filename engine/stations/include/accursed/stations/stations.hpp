// Made by AI
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// Somewhere to make things: one block, or many together. One [station].
struct StationKind {
    std::string name, title, text;
    std::string block;             // the one that is used
    std::string shape;             // a structure that has to stand around it, or empty for one block
    std::vector<std::string> also; // other stations whose recipes it can make too
};

// What a station of many blocks still needs, for the way that it can be turned with the least work.
struct StationState {
    struct Missing {
        BlockPlace place;
        std::string block;
        BlockTurn turn;
    };
    std::vector<Missing> missing; // from the lowest one up
    int inTheWay = 0;             // of those, places with another block
    int parts = 0;                // of the whole shape
    [[nodiscard]] bool finished() const { return missing.empty(); }
};

// The "stations" contract.
class Stations {
public:
    virtual ~Stations() = default;
    [[nodiscard]] virtual const std::map<std::string, StationKind>& kinds() const = 0;
    [[nodiscard]] virtual StationState state(const std::string& station, const BlockPlace& at) const = 0;
    // Puts what is missing in place, as far as the player carries it. How many blocks that were.
    virtual int build(const std::string& station, const BlockPlace& at) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeStations();

} // namespace accursed
