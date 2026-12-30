// Made by AI
#pragma once

#include <map>
#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "labor" contract: people of villages do their jobs. They grow crops on fields of their own, hunt, fish, look for
// things, make goods out of others and travel to trade, and all of it goes to the store of their village. They eat from
// it, and shops sell what is in it. Games use [labor], [task] and [goods].
class Labor {
public:
    virtual ~Labor() = default;

    // What is in the store of a village, by item. Guests hear it from the host.
    [[nodiscard]] virtual std::map<std::string, int> store(const std::string& village) const = 0;
    // For the host: more of an item, or less, but never less than none and not more than the store keeps.
    virtual void add(const std::string& village, const std::string& item, int by) = 0;
    // What somebody does now, such as "Fishing". Empty when they are not at work.
    [[nodiscard]] virtual std::string doing(const std::string& person) const = 0;
    // Opens the menu about the store of the village where the player is.
    virtual void openStore() = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeLabor();

} // namespace accursed
