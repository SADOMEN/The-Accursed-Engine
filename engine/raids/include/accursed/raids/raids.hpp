// Made by AI
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "accursed/blocks/block_grid.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// How it is with the totem of one village.
struct TotemState {
    std::string village;        // its id, see Village
    BlockPlace place;
    std::string home, holder;   // the [faction] that lives there, and the one that has the totem now
    std::string taker;          // who is taking it, or empty
    double share = 0;           // how much of it they have, from 0 to 1
    std::string raiders;        // who attacks the village now, or empty
    int wave = 0;               // 0 while they are only on their way to the totem
    std::size_t left = 0;       // of the raiders
};

// The "raids" contract: totems in the middle of villages, which a [faction] can take from another one, with [raids] and
// a [raid] for each faction. Whoever takes one has to hold the village against waves of the others. The commands are
// "claim totem" and "raid".
class Raids {
public:
    virtual ~Raids() = default;
    // Of the villages that somebody was near since the scene began. A guest knows only what the host told.
    [[nodiscard]] virtual std::vector<TotemState> totems() const = 0;
    // Those of a faction come for the totem of a village now. False when it has none, or when somebody is there already.
    virtual bool begin(const std::string& village, const std::string& faction) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeRaids();

} // namespace accursed
