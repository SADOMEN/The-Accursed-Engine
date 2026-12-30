// Made by AI
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"

namespace accursed {

// Who somebody is to others. People are ids of the "people" contract. Players are @ and their name, and only @ for
// the one who owns the world.
struct Relatives {
    std::string partner; // or empty
    std::string bond;    // "courting", "promised" or "married", or empty
    std::vector<std::string> parents, children;
};

// The "families" contract: marriage between grown-ups, children who grow up, and family trees, with [families] and
// [chore]. The command "family" shows them.
class Families {
public:
    virtual ~Families() = default;

    [[nodiscard]] virtual Relatives of(const std::string& person) const = 0;
    // Whether this module counts how old they are, because they were born or adopted here.
    [[nodiscard]] virtual bool raises(const std::string& person) const = 0;
    // A child of these two, or of one when the second is empty, who is born now where the first one lives. Gives the
    // id, or nothing when that place is not known. Only for the host.
    virtual std::string born(const std::string& parent, const std::string& other) = 0;
    // Somebody died, so that who was married to them is free again, or came back. On each computer that asks for it.
    virtual void setGone(const std::string& person, bool gone) = 0;
    // The menu with the family of the player, and those of the village.
    virtual void open() = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeFamilies();

} // namespace accursed
