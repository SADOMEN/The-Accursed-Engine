// Made by AI
#include "accursed/kernel/kernel.hpp"

#include <algorithm>
#include <chrono>
#include <functional>
#include <utility>

namespace accursed {

namespace {

std::string text(const Version& version) {
    return std::to_string(version.major) + "." + std::to_string(version.minor);
}

std::string inQuotes(const std::string& name) { return "'" + name + "'"; }

} // namespace

Kernel::~Kernel() { stop(); }

void Kernel::add(std::unique_ptr<Module> module) {
    if (!module) throw KernelError("Cannot add an empty module");
    if (running_ || !started_.empty()) throw KernelError("Modules can only be added before the kernel starts");
    ModuleInfo info = module->info();
    if (info.name.empty()) throw KernelError("A module must have a name");
    for (const auto& entry : entries_) {
        if (entry.info.name == info.name) throw KernelError("Two modules are named " + inQuotes(info.name));
    }
    entries_.push_back({std::move(info), std::move(module)});
}

void Kernel::choose(const std::string& contract, const std::string& module) {
    if (running_ || !started_.empty()) throw KernelError("Modules can only be chosen before the kernel starts");
    choices_[contract] = module;
}

std::map<std::string, const Kernel::Entry*> Kernel::pickProviders() const {
    std::map<std::string, std::vector<const Entry*>> candidates;
    for (const auto& entry : entries_) {
        for (const auto& contract : entry.info.provides) candidates[contract.name].push_back(&entry);
    }

    std::map<std::string, const Entry*> picked;
    for (const auto& [contract, module] : choices_) {
        const auto& options = candidates[contract];
        const auto match = std::find_if(options.begin(), options.end(),
                                        [&](const Entry* entry) { return entry->info.name == module; });
        if (match == options.end()) {
            throw KernelError("Module " + inQuotes(module) + " was chosen for " + inQuotes(contract) +
                              ", but no module with that name provides it");
        }
        picked[contract] = *match;
    }
    for (const auto& [contract, options] : candidates) {
        if (picked.contains(contract) || options.empty()) continue;
        if (options.size() > 1) {
            std::string names;
            for (const auto* option : options) names += (names.empty() ? "" : ", ") + inQuotes(option->info.name);
            throw KernelError("More than one module provides " + inQuotes(contract) + " (" + names +
                              "). Choose one of them");
        }
        picked[contract] = options.front();
    }
    return picked;
}

std::vector<const Kernel::Entry*> Kernel::resolveOrder() const {
    const auto providers = pickProviders();

    std::vector<const Entry*> active;
    for (const auto& entry : entries_) {
        const auto& provides = entry.info.provides;
        const auto wins = std::count_if(provides.begin(), provides.end(), [&](const Contract& contract) {
            return providers.at(contract.name) == &entry;
        });
        if (wins == 0 && !provides.empty()) continue;
        if (wins != std::ssize(provides)) {
            throw KernelError("Module " + inQuotes(entry.info.name) +
                              " was chosen for only some of the contracts it provides. Choose it for all or none");
        }
        active.push_back(&entry);
    }

    enum class Mark { visiting, done };
    std::map<const Entry*, Mark> marks;
    std::vector<const Entry*> order;
    std::vector<const Entry*> path;

    const std::function<void(const Entry*)> visit = [&](const Entry* entry) {
        if (const auto mark = marks.find(entry); mark != marks.end()) {
            if (mark->second == Mark::done) return;
            std::string circle;
            for (auto step = std::find(path.begin(), path.end(), entry); step != path.end(); ++step) {
                circle += inQuotes((*step)->info.name) + " needs ";
            }
            throw KernelError("Modules need each other in a circle: " + circle + inQuotes(entry->info.name));
        }
        marks[entry] = Mark::visiting;
        path.push_back(entry);
        for (const auto& need : entry->info.needs) {
            const std::string wanted = inQuotes(entry->info.name) + " needs " + inQuotes(need.name) + " " + text(need.version);
            const auto found = providers.find(need.name);
            if (found == providers.end()) throw KernelError("Module " + wanted + ", but no module provides it");
            const auto& offers = found->second->info.provides;
            const auto offer = std::find_if(offers.begin(), offers.end(),
                                            [&](const Contract& contract) { return contract.name == need.name; });
            if (!offer->version.satisfies(need.version)) {
                throw KernelError("Module " + wanted + ", but " + inQuotes(found->second->info.name) + " provides " +
                                  text(offer->version));
            }
            visit(found->second);
        }
        path.pop_back();
        marks[entry] = Mark::done;
        order.push_back(entry);
    };
    for (const auto* entry : active) visit(entry);
    return order;
}

void Kernel::start() {
    if (running_ || !started_.empty()) throw KernelError("The kernel has already started");
    const auto order = resolveOrder();
    try {
        for (const auto* entry : order) {
            // Listed first, so a module that fails halfway through start() is still stopped.
            started_.push_back(entry);
            entry->module->start(*this);
        }
    } catch (...) {
        stop();
        throw;
    }
    running_ = true;
}

void Kernel::update(double seconds) {
    if (!running_) throw KernelError("The kernel must be started before it can update");
    times_.resize(started_.size());
    for (std::size_t i = 0; i < started_.size(); ++i) {
        const auto before = std::chrono::steady_clock::now();
        started_[i]->module->update(seconds);
        const double took = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - before).count();
        times_[i] += (took - times_[i]) * 0.05; // smooth enough to read
    }
}

void Kernel::stop() noexcept {
    running_ = false;
    for (auto entry = started_.rbegin(); entry != started_.rend(); ++entry) (*entry)->module->stop();
    started_.clear();
    times_.clear();
    services_.clear();
}

std::vector<ModuleTime> Kernel::times() const {
    std::vector<ModuleTime> all;
    for (std::size_t i = 0; i < std::min(started_.size(), times_.size()); ++i) all.push_back({started_[i]->info.name, times_[i]});
    return all;
}

std::vector<std::string> Kernel::startOrder() const {
    std::vector<std::string> names;
    for (const auto* entry : started_) names.push_back(entry->info.name);
    return names;
}

} // namespace accursed
