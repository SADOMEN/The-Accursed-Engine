// Made by AI
#pragma once

#include <cstddef>
#include <memory>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "belts" contract: conveyors that carry who stands on them, and bring things from one station to the next, with
// [conveyor]. It also draws the wires between poles that carry power.
class Belts {
public:
    virtual ~Belts() = default;
    [[nodiscard]] virtual std::size_t carried() const = 0; // things that lie on conveyors now
};

[[nodiscard]] std::unique_ptr<Module> makeBelts();

} // namespace accursed
