// Made by AI
#pragma once

#include <memory>

#include "accursed/world/environment.hpp"

namespace accursed {

// Sorts objects into square cells. With levels, each step of z gets its own grid.
std::unique_ptr<Lookup> makeGridLookup(double cellSize, bool levels);

// Splits space into eight smaller boxes wherever objects crowd together.
std::unique_ptr<Lookup> makeTreeLookup();

} // namespace accursed
