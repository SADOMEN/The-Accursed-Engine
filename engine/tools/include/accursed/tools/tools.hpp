// Made by AI
#pragma once

#include <map>
#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"

namespace accursed {

// An item that digs. One [tool], with the name of the item.
struct ToolKind {
    std::string item;
    std::vector<std::string> digs; // the kinds of tool that it is, such as pick. Blocks ask for one of them
    int level = 1;                 // blocks can ask for this level or a lower one
    double times = 2;              // as fast as bare hands
    double lasts = 0;              // blocks until it breaks, or 0 for ever
};

// The "tools" contract: how long players dig, and what they dig with. The best tool they carry is
// used by itself, so nobody has to choose one first.
class Tools {
public:
    virtual ~Tools() = default;
    [[nodiscard]] virtual const std::map<std::string, ToolKind>& kinds() const = 0;
    // The one that a player would use now for a kind of block, or null for bare hands.
    [[nodiscard]] virtual const ToolKind* toolFor(const std::string& block) const = 0;
    // How many more blocks the one in use of these can dig, or 0 for ever.
    [[nodiscard]] virtual int left(const std::string& item) const = 0;
    // The best one of a kind that the player carries, or null. And using it once, which wears it out.
    [[nodiscard]] virtual const ToolKind* carried(const std::string& digs) const = 0;
    virtual void wear(const std::string& item) = 0;
    virtual void mend() = 0; // all of them are like new
};

[[nodiscard]] std::unique_ptr<Module> makeTools();

} // namespace accursed
