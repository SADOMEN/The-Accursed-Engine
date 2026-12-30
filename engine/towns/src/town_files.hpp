// Made by AI
#pragma once

// What games write about their villages.

#include <map>
#include <string>
#include <vector>

#include "accursed/project/game_files.hpp"
#include "accursed/project/text_file.hpp"

namespace accursed {

struct TownSettings {
    std::vector<std::string> doors;  // blocks that close a room, also while they are open
    std::vector<std::string> beds;   // one block of each bed
    std::map<std::string, std::vector<std::string>> groups; // "seats: chair/bench"
    double reach = 90;               // blocks from the middle that still belong to it
    double dayLength = 1200;         // seconds, for games without [day]
    std::string outlaw;              // the title of those with fewer hearts than this in total
    double outlawBelow = 0;
    std::string takes;               // the [rank] from which players can empty the treasury
    std::string storage;             // the [housing] that it needs, or empty
    std::string gives;               // commands with <coins>
    std::vector<std::string> visitors; // jobs of people who stay for some days
    std::string visitorsNeed;        // the [housing] where they sleep
    double visitorChance = 0.6;      // each day
    int visitorStays = 2;            // days
    std::string file;
    int line = 0;
};

struct HousingKind {
    std::string name, title, text;
    std::vector<std::pair<std::string, int>> needs; // blocks or groups, and how many
    double mood = 0, coins = 0;      // each day
    int most = 0;                    // that count for mood and coins, or 0 for all
    std::string file;
    int line = 0;
};

struct RankKind {
    std::string name, title, text;
    double hearts = 0;               // of everybody together
    int people = 0, buildings = 0;
    std::vector<std::string> needs;  // [housing] that has to be there
    std::string when, reached;       // a condition, and commands
    std::string file;
    int line = 0;
};

struct LawKind {
    struct Choice {
        std::string title;
        double coins = 0, mood = 0;  // for each of the people, each day
        std::map<std::string, double> rates; // how many times as frequent something is: newcomers, weddings and births
    };
    std::string name, title, text, rank;
    std::vector<Choice> choices;
    std::size_t usual = 0;
    std::string file;
    int line = 0;
};

struct TownFiles {
    bool there = false;
    TownSettings settings;
    std::vector<HousingKind> housing;
    std::vector<RankKind> ranks;     // from the lowest one
    std::vector<LawKind> laws;
};

[[nodiscard]] TownFiles readTowns(const GameData& game);

} // namespace accursed
