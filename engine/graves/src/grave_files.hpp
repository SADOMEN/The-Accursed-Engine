// Made by AI
#pragma once

#include <map>
#include <string>
#include <vector>

#include "accursed/project/game_files.hpp"

namespace accursed {

struct GraveKind { // [graves]
    std::string file;
    int line = 0;
    std::string block, life = "life";
    std::string monstersDo;            // commands for the one who is hurt
    std::vector<std::string> monsters; // names of objects, or empty for everything that comes after players
    double monstersEvery = 1.5, monstersReach = 2, flees = 9, heals = 0;
    double grief = 45, villageGrief = 8, mournsFor = 1800;
    std::vector<std::string> mourns;   // what they say, with <dead>
    std::vector<std::string> revives, revivesSick, back; // items, items, and what is said
};
struct SicknessKind { // [sickness]
    std::string file;
    int line = 0;
    bool there = false;
    std::vector<std::string> from;     // names of objects
    double chance = 0.15, lasts = 1800;
    std::string turnsInto;             // the name of an object
    std::vector<std::string> cures, curesTurned; // items. All of the second list are needed
    std::map<std::string, std::string> looks;
    std::vector<std::string> says, thanks;
};
struct GraveFiles {
    bool there = false;
    GraveKind graves;
    SicknessKind sickness;
};

[[nodiscard]] GraveFiles readGraves(const GameData& game);

} // namespace accursed
