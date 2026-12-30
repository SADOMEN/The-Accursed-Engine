// Made by AI
#pragma once

#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "birthdays" contract: the people of villages get older as the days go by, and have a day in each year on which
// one can wish them well. Games use [birthdays].
class Birthdays {
public:
    virtual ~Birthdays() = default;
    // Whether it is the birthday of this person today, by the id of the "people" contract.
    [[nodiscard]] virtual bool isToday(const std::string& person) const = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeBirthdays();

} // namespace accursed
