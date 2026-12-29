// Made by AI
#pragma once

#include <cstddef>
#include <map>
#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// What one station is doing.
struct WorkState {
    std::string running;               // the recipe it works on, or empty
    double part = 0;                   // of that, from 0 to 1
    std::string kept;                  // the recipe it goes on with by itself, or empty
    std::size_t orders = 0;            // that still wait
    std::string waits;                 // why it does not go on: "power", "things", "room", "when", "blocks" or empty
    std::map<std::string, int> inside; // items by their name
};

// The "processing" contract: stations that work by themselves on recipes with 'seconds'.
//
// A station that works has one moment in a list, which is when it will be done. One that waits is
// looked at again when what it waits for changes. So nothing goes over all stations, and a thousand
// that stand still cost nothing. Each frame has a small amount of time for this. When there is more
// to do, the clock of the stations waits, so a factory that is too large runs slower and not the game.
//
// Stations use what is in the ones they touch, and in those at the other end of a [line].
class Processing {
public:
    virtual ~Processing() = default;
    [[nodiscard]] virtual WorkState state(const BlockPlace& at) const = 0;
    // How many of an item could be put in, or with a negative number taken out.
    virtual int put(const BlockPlace& at, const std::string& item, int count) = 0;
    // The recipe it goes on with, or empty for none.
    virtual bool keep(const BlockPlace& at, const std::string& recipe) = 0;
    [[nodiscard]] virtual std::size_t working() const = 0; // stations that work now
    // The seconds that all stations together may use in each frame.
    virtual void setBudget(double seconds) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeProcessing();

} // namespace accursed
