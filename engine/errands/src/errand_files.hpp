// Made by AI
#pragma once

#include <map>
#include <string>
#include <utility>
#include <vector>

#include "accursed/project/game_files.hpp"

namespace accursed {

enum class ErrandWay { bring, hunt, visit, find, message };

struct ErrandKind { // [errand <name>]
    std::string name, title, file;
    int line = 0;
    ErrandWay way = ErrandWay::bring;
    std::vector<std::pair<std::string, int>> wants; // items, objects or structures. One of them is picked
    std::map<std::string, std::string> called;      // what the player reads for them
    std::vector<std::string> jobs;                  // or empty for everybody
    double share = 1;                               // against the other ones
    double hearts = 0;                              // that the player needs
    double gives = 6;                               // hearts
    double cheers = 0;                              // the mood of everybody in the village
    double nearest = 60, furthest = 160;            // blocks, for something lost, and the furthest for a place
    std::string whenDone;                           // commands
    std::vector<std::string> asks, thanks, waits;   // with <what>, <count>, <where> and <to>
};
struct ErrandFiles {
    bool there = false;
    std::string file;
    int line = 0;
    double share = 0.3;  // of the people who would like something
    double every = 1200; // seconds until somebody has another wish
    int most = 5;        // that a player can promise
    std::string hint;    // the choice in the menu
    std::vector<ErrandKind> kinds;
};

[[nodiscard]] ErrandFiles readErrands(const GameData& game);

} // namespace accursed
