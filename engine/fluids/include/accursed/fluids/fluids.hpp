// Made by AI
#pragma once

#include <cstddef>
#include <memory>
#include <string>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// The "fluids" contract. There is a fixed amount of every fluid. It falls, spreads until it lies
// level, and is never made or lost, except where it touches another one it mixes with. Games use
// [fluid] and [mix].
//
// Only places where something changed are looked at, one after the other in the order they were
// changed. A few hundred get a turn each time and the rest wait, so a flood takes longer instead of
// making the game slow. Still fluid costs nothing.
class Fluids {
public:
    virtual ~Fluids() = default;

    // Adds some at a place of the current scene, and tells how much of it fit, from 0 to mostFluid.
    // Throws a BlocksError when there is no such fluid.
    virtual int pour(const std::string& fluid, const BlockPlace& at, int amount) = 0;
    // How many places still wait for their turn.
    [[nodiscard]] virtual std::size_t waiting() const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeFluids();

} // namespace accursed
