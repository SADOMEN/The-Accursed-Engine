// Made by AI
#pragma once

#include <string>
#include <utility>
#include <vector>

#include "accursed/gameplay/gameplay.hpp"
#include "accursed/project/game_part.hpp"

namespace accursed {

using Load = std::vector<Amount>; // some of one or more items

enum class Work { grow, hunt, fish, gather, make, trade };

// One [task]. What people with certain jobs do.
struct TaskKind {
    std::string name, title;
    Work work = Work::gather;
    std::vector<std::string> jobs;
    bool helped = false;                              // when nobody in a village has one of those, others do it besides their own work
    double share = 1;                                 // how frequent it is next to other tasks of the same person
    double seconds = 10;                              // for each time
    int times = 1;                                    // before they bring it home
    std::string holds;                                // a [held], while they do it
    bool swings = true;
    std::string whenWorks, whenDone;                  // commands, at the place, each few seconds and for each time
    std::vector<std::pair<std::string, Load>> crops;  // the block of a seedling, and what the ripe plant gives
    int plot = 4;                                     // blocks along each side of a field
    std::vector<std::pair<std::string, Load>> prey;   // an object, and what it gives
    double hits = 2, reach = 2.2, sees = 30;          // for hunting. Reach and sees are meters
    int level = 0;                                    // of the rod
    std::string pond;                                 // the fluid of the pond that a village without water digs
    std::vector<std::string> at;                      // blocks to work at
    Load takes;                                       // out of the store
    std::vector<Load> gives;                          // one of these
    std::string file;
    int line = 0;
};

// One [goods]. An item that a village can have.
struct GoodsKind {
    std::string item;
    int starts = 0, most = 0;   // most is 0 for that of [labor]
    double arrives = 0;         // each day, from elsewhere
    double worth = 0;           // coins for the treasury, for one that is sold
};

struct LaborKind { // [labor]
    bool there = false;
    int keeps = 40;                      // of each item in the store of a village
    double reach = 60;                   // blocks from the middle of a village to where they work
    double rests = 15;                   // seconds between two tasks
    double day = 1200;                   // seconds, for what arrives
    std::vector<std::string> meals;      // items, or what they count as
    double eatsEvery = 600;              // seconds
    double fed = 1, hungry = 4;          // how much the mood goes up or down
    std::string mealTitle = "Eating", bringTitle = "Bringing goods home";
    std::string file;
    int line = 0;
};

struct LaborFiles {
    LaborKind labor;
    std::vector<TaskKind> tasks;
    std::vector<GoodsKind> goods;
};

[[nodiscard]] LaborFiles readLabor(const GameData& game);

} // namespace accursed
