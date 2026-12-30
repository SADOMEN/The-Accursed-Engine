// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "disasters" contract: earthquakes, tornadoes and eruptions now and then, with [disaster]. They never change anything
// that was built, dug or made as a structure.
class Disasters {
public:
    virtual ~Disasters() = default;
    // Starts one near a player. On a guest it does nothing. Throws a BlocksError when there is no such [disaster].
    virtual void begin(const std::string& disaster) = 0;
    // The one that goes on now, or empty.
    [[nodiscard]] virtual const std::string& now() const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeDisasters();

} // namespace accursed
