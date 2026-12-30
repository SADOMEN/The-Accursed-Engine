// Made by AI
#pragma once

// What games write about families.

#include <string>
#include <vector>

#include "accursed/project/game_files.hpp"

namespace accursed {

// One step towards a marriage: a gift that asks for it.
struct FamilyStep {
    std::vector<std::string> gifts; // items, or what they count as
    double needs = 0;               // hearts
    std::vector<std::string> says;
};

struct FamilyKind {
    FamilyStep courts, promises, weds;
    std::vector<std::string> partsWith, pairsWith; // items that end a marriage, and that bring two others together
    std::vector<std::string> tooSoon, taken, parted, paired, expecting, partner, child; // what they say
    std::string whenMarried;        // commands for the player
    double weddings = 0.1, births = 0.05, twins = 0.05; // chances for each village, for each couple, and for each birth
    double yearsEachDay = 2;        // that children get older
    double grownYearsEachDay = -1;  // and when they are grown up. Below 0 it is the same
    double childHearts = 50;        // of a child for its parents, from the start
    int mostChildren = 5;           // of one couple
    std::vector<std::string> inherits; // names of a [look]
    std::string file;
    int line = 0;
};

// Something that a child of the player can do.
struct ChoreKind {
    std::string name, title;
    double every = 300;             // seconds for one find
    int from = 6;                   // years
    std::vector<std::string> gives; // commands. Each find is one of them
    std::string file;
    int line = 0;
};

struct FamilyFiles {
    bool there = false;
    FamilyKind families;
    std::vector<ChoreKind> chores;
};

[[nodiscard]] FamilyFiles readFamilies(const GameData& game);

} // namespace accursed
