// Made by AI
#pragma once

#include <cstddef>
#include <functional>
#include <memory>
#include <string>

#include "accursed/kernel/module.hpp"

namespace accursed {

// Sent when something in the background went wrong and there was nobody to tell.
struct WorkFailed {
    std::string problem;
};

// The "work" contract: does slow things on other processor cores, so the game stays smooth.
class Work {
public:
    virtual ~Work() = default;

    // job runs in the background, so it should only use things that nobody else changes. Give it
    // copies. Afterwards done is called during an update, where it can use everything again.
    // problem is empty when it went well. Without a done, a problem is sent as WorkFailed.
    using Done = std::function<void(const std::string& problem)>;
    virtual void start(std::function<void()> job, Done done = {}) = 0;
    // Waits until everything is finished, and calls every done.
    virtual void finish() = 0;
    [[nodiscard]] virtual std::size_t unfinished() const = 0;
};

// With 0 it uses as many cores as is good for this computer.
[[nodiscard]] std::unique_ptr<Module> makeWork(unsigned cores = 0);

} // namespace accursed
