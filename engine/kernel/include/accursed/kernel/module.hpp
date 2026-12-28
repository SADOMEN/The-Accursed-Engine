// Made by AI
#pragma once

#include <string>
#include <vector>

namespace accursed {

class Kernel;

struct Version {
    int major = 1;
    int minor = 0;

    // A newer minor version only adds features, so it can stand in for an older one.
    // A different major version cannot.
    [[nodiscard]] bool satisfies(const Version& wanted) const {
        return major == wanted.major && minor >= wanted.minor;
    }
};

// A named, versioned promise about what a module can do, such as "world" 1.0.
struct Contract {
    std::string name;
    Version version;
};

struct ModuleInfo {
    std::string name;
    Version version;
    std::vector<Contract> provides;
    std::vector<Contract> needs;
};

// Every module derives from this, including the engine's own.
class Module {
public:
    virtual ~Module() = default;

    [[nodiscard]] virtual ModuleInfo info() const = 0;

    // Called once everything this module needs has started.
    virtual void start(Kernel&) {}
    // Called every frame, after everything this module needs has updated.
    virtual void update(double /*seconds*/) {}
    // Called before anything this module needs has stopped.
    virtual void stop() noexcept {}
};

} // namespace accursed
