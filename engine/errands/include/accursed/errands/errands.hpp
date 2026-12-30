// Made by AI
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "accursed/blocks/blocks.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// Something that one of the people asked of the player of this computer.
struct Favor {
    std::string person; // the id of who asked
    std::string kind;   // the name of the [errand]
    std::string what;   // the item, the object, or the kind of place
    int count = 1, done = 0;
    BlockPlace place;   // where to go, for those that have a place
    std::string to;     // the id of who gets the message
    bool ready = false; // everything is done, apart from telling them
};

// The "errands" contract: people of villages ask for things, such as items, to hunt something, to look at a place, to
// find what they lost, or to bring somebody a message. Games use [errands] and [errand]. Each player has their own.
class Errands {
public:
    virtual ~Errands() = default;
    // What the player promised.
    [[nodiscard]] virtual std::vector<Favor> open() const = 0;
    // What somebody would ask now. Its kind is empty when there is nothing.
    [[nodiscard]] virtual Favor wish(const std::string& person) = 0;
    virtual bool promise(const std::string& person) = 0;
    // Hands it in. False when it is not ready.
    virtual bool finish(const std::string& person) = 0;
    virtual void giveUp(const std::string& person) = 0;
    // The player has beaten one of these objects.
    virtual void beaten(const std::string& object) = 0;
    // One line, such as "Bring 12 Iron to Ada (3 of 12)".
    [[nodiscard]] virtual std::string about(const Favor& errand) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeErrands();

} // namespace accursed
