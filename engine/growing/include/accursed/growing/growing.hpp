// Made by AI
#pragma once

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// A block that becomes another one after a while, such as a seedling. One [growing], with the name of the block.
struct GrowingKind {
    std::string block;
    std::string becomes;          // a block, or a structure such as a tree
    bool structure = false;
    double seconds = 60;
    std::vector<std::string> on;  // it only grows on one of these, or on anything when empty
    std::string faster;           // a value that makes it quicker, in percent, or empty
    std::string whenGrown;        // commands
};

// The "growing" contract: plants and other blocks that change with time. It goes on while the player
// is somewhere else. Only one of them changes at a time, so a thousand fields cost next to nothing.
class Growing {
public:
    virtual ~Growing() = default;
    [[nodiscard]] virtual const std::map<std::string, GrowingKind>& kinds() const = 0;
    // The seconds until the block there has grown, or nothing when it does not grow.
    [[nodiscard]] virtual std::optional<double> left(const BlockPlace& at) const = 0;
    // What a block becomes when somebody tills it, or empty. And whether something grows on a block, right away or when it is tilled.
    [[nodiscard]] virtual std::string tilled(const std::string& block) const = 0;
    enum class Ground { bad, needsTilling, good };
    [[nodiscard]] virtual Ground groundFor(const std::string& plant, const std::string& block) const = 0;
    // Lets everything within so many blocks grow this much sooner, and tells how many there were.
    virtual int hurry(const BlockPlace& at, int reach, double seconds) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeGrowing();

} // namespace accursed
