// Made by AI
#pragma once

// What a player holds and wears: slots, gear for them, hands to fight with, and runes to carve into gear.

#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "accursed/gameplay/gameplay.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

// Somewhere to wear something. One [slot].
struct SlotKind {
    std::string name, title, text;
    int places = 1;     // such as 2 for rings
    std::string attack; // left or right: what is in it hits with that mouse button. Empty for anything that is only worn
    std::string empty;  // what players read when nothing is in it
};

// What an item does while it is worn. One [gear], with the name of the item.
struct GearKind {
    std::string item;
    std::vector<std::string> slots; // it fits any of these, the first one first
    std::vector<Amount> gives;      // values, for as long as it is worn. The counts can be below 0
    double hits = 0;                // the damage of an attack with it, or 0 for what is no weapon
    int runes = 1;                  // how many different ones there is room for
    std::string whenSwung;          // commands for each attack with it, such as for a staff
    std::string animation;          // of an attack with it, or empty for the usual one
    double quicker = 0;             // percent more attacks in the same time. Below 0 for less
    double reaches = 0;             // meters further than usual
};

// A sign that makes gear better. Players learn it first, and can then carve it into what they have. One [carving], because a [rune] is a part of a spell.
struct RuneKind {
    std::string name, title, text;
    std::vector<std::string> slots; // for gear that fits any of these
    std::vector<Amount> gives;      // for each level
    double hits = 0;                // more damage for each level
    int levels = 1;
    std::vector<Amount> needs;      // items for each level
    std::string station;            // that has to be near, or empty for anywhere
    std::string whenCarved;         // commands
    bool known = false;             // from the start
};

// Sent when the player attacks, also when there is nothing to hit.
struct Attacked {
    bool main = true;      // with the left mouse button
    std::string item;      // in that hand, or empty
    std::string animation; // that its [gear] wants, or empty for the usual one
};

// Sent when something else is worn, or a rune was carved or learned.
struct EquipmentChanged {};

// Knows about gear that shoots something instead of hitting with it.
class Archer {
public:
    virtual ~Archer() = default;
    [[nodiscard]] virtual bool shoots(const std::string& item) const = 0;
    virtual bool shoot(const std::string& item, double damage) = 0; // damage is that of the item alone. False when it cannot now
};

// The "equipment" contract. Places are a slot and a number, such as "ring 2", or only the slot when it has one.
class Equipment {
public:
    virtual ~Equipment() = default;

    [[nodiscard]] virtual const std::vector<SlotKind>& slots() const = 0;
    [[nodiscard]] virtual std::vector<std::string> places() const = 0;
    [[nodiscard]] virtual std::string worn(const std::string& place) const = 0; // an item, or empty
    // Puts an item in a place, or in the first one that fits when place is empty. Throws a CommandError when it cannot.
    virtual void wear(const std::string& item, const std::string& place = "") = 0;
    virtual void takeOff(const std::string& place) = 0;

    // Whether the mouse buttons attack, and not dig and build.
    [[nodiscard]] virtual bool fighting() const = 0;
    virtual void fight(bool on) = 0;

    // Runes belong to the one of each item that is in use. They are gone when the player has none of it any more.
    [[nodiscard]] virtual const std::map<std::string, RuneKind>& runes() const = 0;
    [[nodiscard]] virtual bool knows(const std::string& rune) const = 0;
    virtual void learn(const std::string& rune) = 0;
    [[nodiscard]] virtual int level(const std::string& item, const std::string& rune) const = 0;
    // What an item is as gear, or null when nobody can wear it. Also for a worked item, see itemBase.
    [[nodiscard]] virtual const GearKind* gear(const std::string& item) const = 0;
    [[nodiscard]] virtual const std::map<std::string, GearKind>& allGear() const = 0; // of the files
    // Decides what a worked item is, from the gear that it was made of. Null for just the same.
    virtual void useWorker(std::function<void(GearKind& gear)> worker) = 0;
    // One of the player's items is another one from now on. It stays where it is worn, with its runes.
    virtual void become(const std::string& item, const std::string& other) = 0;
    // What is in the hand that attacks right now, or empty.
    [[nodiscard]] virtual std::string attacking() const = 0;
    [[nodiscard]] virtual std::string shot() const = 0; // and what came out of it, for something that shoots
    virtual void useArcher(Archer* archer) = 0;         // null takes it away
    // Does something while attacks have so much damage, and go on with this item and what it shot.
    virtual void strikeWith(const std::string& item, const std::string& shot, double damage, const std::function<void()>& what) = 0;
    // One level more, for the items it needs. Throws a CommandError that tells why when that is not possible now.
    virtual void carve(const std::string& item, const std::string& rune) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeEquipment();

} // namespace accursed
