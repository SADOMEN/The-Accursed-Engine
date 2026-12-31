// Made by AI
#include "room_search.hpp"

#include <algorithm>
#include <utility>

namespace accursed {

RoomSearch::RoomSearch(const BlockPlace& start, std::set<BlockId> doors) : start_(start), low_(start), high_(start), doors_(std::move(doors)), seen_{start}, next_{start} {}

RoomSearch::State RoomSearch::look(const BlockGrid& grid, int places) {
    for (; places > 0 && state_ == State::looking; --places) {
        if (next_.empty()) {
            state_ = free_ >= least ? State::room : State::open;
            break;
        }
        const BlockPlace at = next_.back();
        next_.pop_back();
        const BlockId here = grid.at(at);
        if (here != air) found_[here].push_back(at);
        // Furniture that one can walk through does not end a room, and the rest is a wall or stands there.
        if (here != air && (grid.kinds().kind(here).solid || doors_.contains(here))) {
            // Only one block is seen of what is behind each other, so the start has to be free.
            if (at == start_) state_ = State::open;
            continue;
        }
        if (++free_ > most) state_ = State::open;
        low_ = {std::min(low_.x, at.x), std::min(low_.y, at.y), std::min(low_.z, at.z)};
        high_ = {std::max(high_.x, at.x), std::max(high_.y, at.y), std::max(high_.z, at.z)};
        for (int side = 0; side < 6; ++side) {
            if (grid.isWalled(at, side)) continue; // a thin wall is a wall too
            const BlockPlace to = placeBeside(at, side);
            if (seen_.insert(to).second) next_.push_back(to);
        }
    }
    return state_;
}

} // namespace accursed
