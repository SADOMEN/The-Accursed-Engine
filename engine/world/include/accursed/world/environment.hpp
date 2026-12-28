#pragma once

#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace accursed {

class WorldError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

// Every environment stores positions this way, so sound, saves and multiplayer
// can work with all of them. x is right and y is up on screen. z is the third
// direction, which 2D does not use and 2.5D limits.
struct Vec3 {
    double x = 0, y = 0, z = 0;
    bool operator==(const Vec3&) const = default;
};

// Degrees turned around each direction.
struct Turn {
    double x = 0, y = 0, z = 0;
    bool operator==(const Turn&) const = default;
};

using ObjectId = std::uint64_t;

struct RegionId {
    std::int64_t x = 0, y = 0, z = 0;
    bool operator==(const RegionId&) const = default;
};

enum class Axis { x, y, z };

// How a 2.5D environment looks and plays.
struct Style {
    std::string name;
    std::string thirdDirection; // what z means: "depth" or "height"
    Axis turnAxis = Axis::z;    // the one direction objects turn around
    std::string camera;         // the camera Rendering should load by default
};

// ---- The four sub-modules every environment supplies ----

// Decides where things can be and how they can turn.
class Space {
public:
    virtual ~Space() = default;
    [[nodiscard]] virtual Vec3 limit(Vec3 position) const = 0;
    // style is null when the environment has no styles.
    [[nodiscard]] virtual Turn limit(Turn turn, const Style* style) const = 0;
};

// Decides how a level is put together.
class Layout {
public:
    virtual ~Layout() = default;
    // The nearest proper place to build at. Free placement returns the position unchanged.
    [[nodiscard]] virtual Vec3 snap(Vec3 position) const = 0;
};

// Cuts a level into pieces that can be loaded separately.
class Regions {
public:
    virtual ~Regions() = default;
    [[nodiscard]] virtual RegionId regionAt(Vec3 position) const = 0;
};

// Finds what is nearby.
class Lookup {
public:
    virtual ~Lookup() = default;
    virtual void insert(ObjectId id, Vec3 position) = 0;
    virtual void remove(ObjectId id) = 0;
    // Everything within the radius, edge included, in any order.
    [[nodiscard]] virtual std::vector<ObjectId> nearby(Vec3 position, double radius) const = 0;
};

// A named shelf of interchangeable sub-modules of one kind.
template <typename Part>
class PartShelf {
public:
    using Factory = std::function<std::unique_ptr<Part>()>;

    explicit PartShelf(std::string kind) : kind_(std::move(kind)) {}

    void add(const std::string& name, Factory factory) {
        if (name.empty() || !factory) throw WorldError("A " + kind_ + " needs a name and a way to make it");
        if (!factories_.emplace(name, std::move(factory)).second) {
            throw WorldError("There is already a " + kind_ + " named '" + name + "'");
        }
    }

    [[nodiscard]] bool has(const std::string& name) const { return factories_.contains(name); }

    [[nodiscard]] std::unique_ptr<Part> make(const std::string& name) const {
        const auto found = factories_.find(name);
        if (found == factories_.end()) throw WorldError("There is no " + kind_ + " named '" + name + "'");
        auto part = found->second();
        if (!part) throw WorldError("The " + kind_ + " named '" + name + "' could not be made");
        return part;
    }

private:
    std::string kind_;
    std::map<std::string, Factory> factories_;
};

// The default sub-modules an environment loads, by name.
struct EnvironmentDefaults {
    std::string name;
    std::string space, layout, regions, lookup;
    std::string style;              // empty when the environment has no styles
    std::string rendering, physics; // names only: World never relies on either module
};

// What a project or scene asks for. Anything left out uses the default.
struct EnvironmentChoice {
    std::string environment; // empty means the project's default
    std::optional<std::string> space, layout, regions, lookup, style;
};

// One environment, ready to use in one scene.
struct Environment {
    EnvironmentDefaults names; // what was actually loaded, after any swaps
    std::unique_ptr<Space> space;
    std::unique_ptr<Layout> layout;
    std::unique_ptr<Regions> regions;
    std::unique_ptr<Lookup> lookup;
    std::optional<Style> style;
};

// Holds every environment and sub-module a scene can pick from. Mods add theirs here.
class EnvironmentCatalog {
public:
    PartShelf<Space> spaces{"space"};
    PartShelf<Layout> layouts{"layout"};
    PartShelf<Regions> regions{"regions sub-module"};
    PartShelf<Lookup> lookups{"lookup"};

    void addStyle(Style style);
    // Every sub-module it names must have been added first.
    void addEnvironment(EnvironmentDefaults defaults);

    [[nodiscard]] std::vector<std::string> environmentNames() const;
    [[nodiscard]] Environment build(const EnvironmentChoice& choice) const;

private:
    std::map<std::string, Style> styles_;
    std::map<std::string, EnvironmentDefaults> environments_;
};

// Adds the 2D, 2.5D and 3D environments that come with the engine.
void addDefaultEnvironments(EnvironmentCatalog& catalog);

} // namespace accursed
