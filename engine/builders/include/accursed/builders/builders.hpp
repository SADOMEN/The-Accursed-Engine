// Made by AI
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// A place where something is being built.
struct BuildingSite {
    std::string plan;  // the name of its [plan]
    BlockPlace at;     // its middle, on the ground
    int way = 0;       // where its door is: 0 for east, 1 for north, 2 for west, 3 for south
    std::size_t done = 0, all = 0; // blocks
};

// The "builders" contract: whole buildings that are put up block by block, for a price. Games use [builders] and
// [plan], and the command "raise".
class Builders {
public:
    virtual ~Builders() = default;
    [[nodiscard]] virtual std::vector<BuildingSite> sites() const = 0;
    // Why something can not be built there, or empty when it can.
    [[nodiscard]] virtual std::string problem(const std::string& plan, const BlockPlace& at, int way) const = 0;
    // For the host. False when there is a problem.
    virtual bool begin(const std::string& plan, const BlockPlace& at, int way) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeBuilders();

} // namespace accursed
