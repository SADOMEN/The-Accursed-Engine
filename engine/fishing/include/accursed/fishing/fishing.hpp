// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "fishing" contract: throwing a line into a fluid, waiting for a bite, and pulling it in at the
// right moment. The best rod that the player carries is used by itself. Games use [fishing], [rod]
// and [catch].
class Fishing {
public:
    enum class Line { none, waiting, bite };

    virtual ~Fishing() = default;
    [[nodiscard]] virtual Line line() const = 0;
    // Throws the line to where the player points, or pulls it in when it is out.
    virtual void use() = 0;
    // The rod in use, or empty without a line in the water.
    [[nodiscard]] virtual std::string rod() const = 0;
    // How many more times a rod can catch something, or 0 for ever.
    [[nodiscard]] virtual int left(const std::string& item) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeFishing();

} // namespace accursed
