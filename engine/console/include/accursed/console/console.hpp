// Made by AI
#pragma once

#include <deque>
#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

// The "console" contract: a place to type commands while a game runs. F1 opens it, unless
// [console] has another key. It also shows what went wrong, and how long each module takes.
class Console {
public:
    virtual ~Console() = default;

    virtual void open(bool shown) = 0;
    [[nodiscard]] virtual bool isOpen() const = 0;

    // The same as typing a line. The name of a value alone shows what it is.
    virtual void enter(const std::string& line) = 0;
    // Adds a line to read.
    virtual void write(const std::string& line) = 0;
    [[nodiscard]] virtual const std::deque<std::string>& lines() const = 0;

    // Shows the time of every module in a corner.
    virtual void showTimes(bool shown) = 0;
};

[[nodiscard]] std::unique_ptr<Module> makeConsole();

} // namespace accursed
