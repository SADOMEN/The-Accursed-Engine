// Made by AI
#pragma once

#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace accursed {

class PartError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// A named shelf of interchangeable sub-modules of one kind. A module fills it
// with its defaults, and a game or mod can add more.
template <typename Part>
class PartShelf {
public:
    using Factory = std::function<std::unique_ptr<Part>()>;

    explicit PartShelf(std::string kind) : kind_(std::move(kind)) {}

    void add(const std::string& name, Factory factory) {
        if (name.empty() || !factory) throw PartError("A " + kind_ + " needs a name and a way to make it");
        if (!factories_.emplace(name, std::move(factory)).second) {
            throw PartError("There is already a " + kind_ + " named '" + name + "'");
        }
    }

    [[nodiscard]] bool has(const std::string& name) const { return factories_.contains(name); }

    // In alphabetical order.
    [[nodiscard]] std::vector<std::string> names() const {
        std::vector<std::string> all;
        for (const auto& [name, factory] : factories_) all.push_back(name);
        return all;
    }

    [[nodiscard]] std::unique_ptr<Part> make(const std::string& name) const {
        const auto found = factories_.find(name);
        if (found == factories_.end()) throw PartError("There is no " + kind_ + " named '" + name + "'");
        auto part = found->second();
        if (!part) throw PartError("The " + kind_ + " named '" + name + "' could not be made");
        return part;
    }

private:
    std::string kind_;
    std::map<std::string, Factory> factories_;
};

} // namespace accursed
