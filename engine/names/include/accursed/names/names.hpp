// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"
#include "accursed/world/scene.hpp"

namespace accursed {

struct ShownName {
    ObjectId object = 0;
    std::string text;
};

// The "names" contract: the name of a creature or a player is above it while the mouse points at it.
// Games turn it on with [names].
class Names {
public:
    virtual ~Names() = default;
    [[nodiscard]] virtual const ShownName& shown() const = 0; // now, or 0 and empty
};

[[nodiscard]] std::unique_ptr<Module> makeNames();

} // namespace accursed
