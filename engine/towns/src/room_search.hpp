// Made by AI
#pragma once

// Finds out how far a room goes, and what stands in it.

#include <map>
#include <set>
#include <vector>

#include "accursed/blocks/block_grid.hpp"

namespace accursed {

class RoomSearch {
public:
    enum class State { looking, room, open };

    // doors are the kinds of blocks that close a room.
    RoomSearch(const BlockPlace& start, std::set<BlockId> doors);

    // Goes on for so many places. A room of more than 'most' places is not one, such as the world outside.
    State look(const BlockGrid& grid, int places);
    [[nodiscard]] State state() const { return state_; }

    [[nodiscard]] const BlockPlace& start() const { return start_; }
    [[nodiscard]] const std::map<BlockId, std::vector<BlockPlace>>& found() const { return found_; }
    [[nodiscard]] const BlockPlace& low() const { return low_; }
    [[nodiscard]] const BlockPlace& high() const { return high_; }
    [[nodiscard]] bool has(const BlockPlace& place) const { return seen_.contains(place); }

    static constexpr std::size_t most = 3000, least = 4;

private:
    BlockPlace start_, low_, high_;
    std::set<BlockId> doors_;
    std::set<BlockPlace> seen_;       // free places, and what is around them
    std::vector<BlockPlace> next_;
    std::size_t free_ = 0;
    std::map<BlockId, std::vector<BlockPlace>> found_;
    State state_ = State::looking;
};

} // namespace accursed
