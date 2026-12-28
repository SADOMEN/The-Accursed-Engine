// Made by AI
#pragma once

#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <typeindex>
#include <unordered_map>
#include <vector>

#include "accursed/kernel/messages.hpp"
#include "accursed/kernel/module.hpp"

namespace accursed {

class KernelError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// How long a module takes for one update, over the last second or so.
struct ModuleTime {
    std::string module;
    double milliseconds = 0;
};

// The small core: checks that modules fit together, starts them in the right
// order, updates them every frame and carries their messages.
class Kernel {
public:
    Kernel() = default;
    ~Kernel();
    Kernel(const Kernel&) = delete;
    Kernel& operator=(const Kernel&) = delete;

    void add(std::unique_ptr<Module> module);

    // Picks which module supplies a contract when more than one can.
    // Modules that are not picked stay loaded but never start.
    void choose(const std::string& contract, const std::string& module);

    void start();
    void update(double seconds);
    void stop() noexcept;

    [[nodiscard]] bool running() const { return running_; }
    // The names of the started modules, in the order they started.
    [[nodiscard]] std::vector<std::string> startOrder() const;
    // In the same order.
    [[nodiscard]] std::vector<ModuleTime> times() const;
    [[nodiscard]] MessageBus& messages() { return messages_; }

    // A module calls this in start() to offer the interface behind its contract.
    template <typename Interface>
    void provide(Interface& service) {
        if (!services_.emplace(typeid(Interface), &service).second) {
            throw KernelError(std::string("Two modules offered the same interface: ") + typeid(Interface).name());
        }
    }

    // Returns nullptr when no started module offers the interface.
    template <typename Interface>
    [[nodiscard]] Interface* find() const {
        const auto found = services_.find(typeid(Interface));
        return found == services_.end() ? nullptr : static_cast<Interface*>(found->second);
    }

    template <typename Interface>
    [[nodiscard]] Interface& get() const {
        if (auto* service = find<Interface>()) return *service;
        throw KernelError(std::string("No started module offers ") + typeid(Interface).name());
    }

private:
    struct Entry {
        ModuleInfo info;
        std::unique_ptr<Module> module;
    };

    [[nodiscard]] std::map<std::string, const Entry*> pickProviders() const;
    [[nodiscard]] std::vector<const Entry*> resolveOrder() const;

    // Declared before entries_, so modules are destroyed while the bus still exists.
    MessageBus messages_;
    std::vector<Entry> entries_;
    std::map<std::string, std::string> choices_;
    std::vector<const Entry*> started_;
    std::vector<double> times_; // in milliseconds, for each of those
    std::unordered_map<std::type_index, void*> services_;
    bool running_ = false;
};

} // namespace accursed
