// Made by AI
#pragma once

#include <memory>
#include <string>
#include <vector>

#include "accursed/kernel/module.hpp"

namespace accursed {

struct Goal {
    std::string name, title, chapter;
    bool done = false;
    bool open = true; // everything that comes before it is done
};
// Sent when a goal is reached while the game runs.
struct GoalReached {
    std::string goal;
};

// The "guide" contract: a book in the game with goals, in chapters, and pages about everything there is.
// Games use [guide], [chapter], [goal] and [page].
class Guide {
public:
    virtual ~Guide() = default;

    [[nodiscard]] virtual std::vector<Goal> goals() const = 0; // in the order of the files
    // The one that the player follows, or empty. It is shown on the screen by a [text] with {goal}.
    [[nodiscard]] virtual const std::string& followed() const = 0;
    virtual void follow(const std::string& goal) = 0; // empty for none
    // Also for one whose condition is not so. Nothing happens when it was done before.
    virtual void reach(const std::string& goal) = 0;
    virtual void open() = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeGuide();

} // namespace accursed
