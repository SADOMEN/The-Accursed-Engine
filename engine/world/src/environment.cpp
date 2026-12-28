// Made by AI
#include "accursed/world/environment.hpp"

namespace accursed {

void EnvironmentCatalog::addStyle(Style style) {
    if (style.name.empty()) throw WorldError("A style needs a name");
    const std::string name = style.name;
    if (!styles_.emplace(name, std::move(style)).second) {
        throw WorldError("There is already a style named '" + name + "'");
    }
}

void EnvironmentCatalog::addEnvironment(EnvironmentDefaults defaults) {
    if (defaults.name.empty()) throw WorldError("An environment needs a name");
    const auto require = [&](bool exists, const std::string& kind, const std::string& part) {
        if (!exists) {
            throw WorldError("Environment '" + defaults.name + "' uses the " + kind + " '" + part +
                             "', which has not been added");
        }
    };
    require(spaces.has(defaults.space), "space", defaults.space);
    require(layouts.has(defaults.layout), "layout", defaults.layout);
    require(regions.has(defaults.regions), "regions sub-module", defaults.regions);
    require(lookups.has(defaults.lookup), "lookup", defaults.lookup);
    require(defaults.style.empty() || styles_.contains(defaults.style), "style", defaults.style);

    const std::string name = defaults.name;
    if (!environments_.emplace(name, std::move(defaults)).second) {
        throw WorldError("There is already an environment named '" + name + "'");
    }
}

std::vector<std::string> EnvironmentCatalog::environmentNames() const {
    std::vector<std::string> names;
    for (const auto& [name, defaults] : environments_) names.push_back(name);
    return names;
}

Environment EnvironmentCatalog::build(const EnvironmentChoice& choice) const {
    const auto found = environments_.find(choice.environment);
    if (found == environments_.end()) {
        std::string known;
        for (const auto& name : environmentNames()) known += (known.empty() ? "" : ", ") + name;
        throw WorldError("There is no environment named '" + choice.environment + "'. The choices are: " + known);
    }

    Environment built;
    built.names = found->second;
    if (choice.style) {
        if (built.names.style.empty()) {
            throw WorldError("Environment '" + built.names.name + "' has no styles to choose from");
        }
        built.names.style = *choice.style;
    }
    built.names.space = choice.space.value_or(built.names.space);
    built.names.layout = choice.layout.value_or(built.names.layout);
    built.names.regions = choice.regions.value_or(built.names.regions);
    built.names.lookup = choice.lookup.value_or(built.names.lookup);

    built.space = spaces.make(built.names.space);
    built.layout = layouts.make(built.names.layout);
    built.regions = regions.make(built.names.regions);
    built.lookup = lookups.make(built.names.lookup);
    if (!built.names.style.empty()) {
        const auto style = styles_.find(built.names.style);
        if (style == styles_.end()) throw WorldError("There is no style named '" + built.names.style + "'");
        built.style = style->second;
    }
    return built;
}

} // namespace accursed
