// Made by AI
#pragma once

// Bows and other gear that shoots something players carry. What flies falls, hits what is in its way, and can often be picked up again.

#include <cstddef>
#include <memory>
#include <string>

namespace accursed {

class Module;

// The "shooting" contract.
class Shooting {
public:
    virtual ~Shooting() = default;
    // What this item would shoot now: something that is worn, or else the first that the player carries. Empty for none.
    [[nodiscard]] virtual std::string ammoFor(const std::string& item) const = 0;
    [[nodiscard]] virtual std::size_t flying() const = 0; // right now
    [[nodiscard]] virtual std::size_t lying() const = 0;  // that can be picked up
};

[[nodiscard]] std::unique_ptr<Module> makeShooting();

} // namespace accursed
