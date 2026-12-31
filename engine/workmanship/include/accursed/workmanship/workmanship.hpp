// Made by AI
#pragma once

// Gear that players make better: improved at a workbench, and enchanted.

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"

namespace accursed {

// What was done to a worked item. It is all in the name, such as "steel sword~3~flames:12~x90".
struct Workmanship {
    struct Enchantment {
        std::string name; // of an [enchantment]
        int strength = 1;
    };
    std::string base;    // the item that it was
    int quality = 0;     // 1 for the first of the levels of [improving], and so on. 0 for one that nobody improved
    std::vector<Enchantment> enchantments;
    int charge = 0;      // how many uses a weapon has when it is full, or 0 when it needs none
};
[[nodiscard]] std::string nameOf(const Workmanship& work);
[[nodiscard]] std::optional<Workmanship> workOf(const std::string& item); // empty for a name that nobody could have made

// The "workmanship" contract.
class Works {
public:
    virtual ~Works() = default;
    // The best that the player could improve this item to now, or 0.
    [[nodiscard]] virtual int reachable(const std::string& item) const = 0;
    // Throw a CommandError that tells why when it is not possible now. Both give the name of what came out.
    virtual std::string improve(const std::string& item) = 0;
    virtual std::string enchant(const std::string& item, const std::vector<std::string>& enchantments, const std::string& gem) = 0;
    // Takes an enchanted item apart, and the player learns its enchantments.
    virtual void unmake(const std::string& item) = 0;
    virtual void recharge(const std::string& item, const std::string& gem) = 0;
    [[nodiscard]] virtual bool knows(const std::string& enchantment) const = 0;
    virtual void learn(const std::string& enchantment) = 0;
    [[nodiscard]] virtual double charge(const std::string& item) const = 0; // the uses that are left
};

[[nodiscard]] std::unique_ptr<Module> makeWorkmanship();

} // namespace accursed
