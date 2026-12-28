// Made by AI
#pragma once

// Chains of joints, such as a tail, a neck or a tentacle. Each joint moves the ones after it.

#include <cstddef>
#include <vector>

#include "accursed/project/model.hpp"

namespace accursed {

struct Chain {
    Model model;
    std::vector<std::size_t> parts; // from the base to the tip
};

// Cuts a part across its longest side into this many pieces, each with a joint where it
// touches the one before. The first piece keeps the name, the joint and what it is attached to.
[[nodiscard]] Chain splitInChain(const Model& model, std::size_t part, int pieces);

// Makes parts that are there already into a chain, in this order. The first one stays
// attached to what it was, unless that is in the chain too.
[[nodiscard]] Chain joinInChain(const Model& model, const std::vector<std::size_t>& parts);

} // namespace accursed
