// Made by AI
// Travels between a world and its other dimensions. Those are regions of the same grid of blocks, so everything that
// works in the world works there too. See LandscapeSettings::region.

#include "accursed/travel/travel.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr int gateNear = 24;                 // blocks around the matching place where a gate that is there already is used
// Blocks around it where there may be room, and how many blocks apart it looks up to there.
constexpr std::array<std::pair<int, int>, 3> looks{{{4, 1}, {48, 8}, {480, 48}}};
constexpr double edge = 0.4;                 // of the width of a region: nobody arrives further from its middle

struct Spot {
    BlockPlace feet, gate;
};

class TravelModule final : public Module, public Travel, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-travel", {0, 1}, {{"travel", {1, 0}}}, {{"world", {1, 0}}, {"physics", {1, 1}}, {"blocks", {1, 7}}, {"commands", {1, 1}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        physics_ = &kernel.get<Physics>();
        blocks_ = &kernel.get<Blocks>();
        commands_ = &kernel.get<Commands>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        commands_->add({"travel", "travel <dimension>: brings the player to the matching place there, or back home from there. Add 'with <block>' for a gate that stands there then", [this](const std::string& rest, const Doer&) {
            const auto [to, gate] = readWords(rest);
            go(to, gate);
        }, [this](const std::string& rest) {
            const auto [to, gate] = readWords(rest);
            if (to.empty()) throw CommandError("Say where to, such as: travel moon");
            if (project_ && !area(to)) throw CommandError("There is no scene '" + to + "' with 'region of' for this one");
        }});
        commands_->addReader([this](const std::string& name, const Doer& doer) -> std::optional<std::string> {
            if ((name != "dimension" && name != "dimension title") || !project_) return std::nullopt;
            const Scene* scene = world_->findScene(scene_);
            for (const ObjectId id : {doer.object, doer.player}) {
                if (id == 0 || !scene || !scene->has(id)) continue;
                const SceneData& here = project_->areaAt(scene->placement(id).position);
                return name == "dimension" || here.title.empty() ? here.name : here.title;
            }
            return std::nullopt;
        });
        kernel.provide<Travel>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        scene_.clear();
        project_ = nullptr;
    }

    void go(const std::string& dimension, const std::string& gate) override {
        Scene* scene = project_ ? world_->findScene(scene_) : nullptr;
        const ObjectId player = project_ ? project_->player() : 0;
        const BlockGrid* grid = blocks_->find(scene_);
        if (!scene || !grid || player == 0 || !scene->has(player)) return;
        const SceneData* to = area(dimension);
        if (!to) throw BlocksError("There is no scene '" + dimension + "' with 'region of' for this one");
        const auto block = gate.empty() ? std::optional(air) : grid->kinds().find(gate);
        if (!block) throw BlocksError("There is no block named '" + gate + "'");
        if (commands_->read("riding", {scene_, player, 0}).value_or("None") != "None") throw BlocksError("Get off first");

        const Vec3 from = scene->placement(player).position;
        const SceneData& here = project_->areaAt(from);
        // Who is there already goes home.
        const SceneData& there = here.name == to->name ? *area(scene_) : *to;
        if (there.name == here.name) return;
        const double limit = LandscapeSettings::regionWidth * edge, part = here.scale / there.scale;
        const auto matching = [&](double at, int middleHere, int middleThere) { return static_cast<int>(std::lround(std::clamp((at - middleHere) * part, -limit, limit))) + middleThere; };
        const int width = LandscapeSettings::regionWidth;
        const BlockPlace wanted{matching(from.x, here.region * width, there.region * width), 0, grid->flat() ? 0 : matching(from.z, 0, 0)};

        std::optional<Spot> spot = *block == air ? std::nullopt : besideGate(*grid, wanted, *block);
        const bool stands = spot.has_value();
        if (!spot) spot = room(*grid, wanted);
        const BlockPlace middle{there.region * width, 0, 0}; // there is always something there, unless it is all sea
        if (!spot && std::max(std::abs(wanted.x - middle.x), std::abs(wanted.z)) > looks.back().first / 2) spot = room(*grid, middle);
        if (!spot) spot = make(*grid, wanted);
        const double tall = physics_->hasBody(scene_, player) ? physics_->body(scene_, player).size.y : 1.8;
        scene->place(player, {{static_cast<double>(spot->feet.x), spot->feet.y + tall / 2 + 0.05, static_cast<double>(spot->feet.z)}, scene->placement(player).turn});
        if (physics_->hasBody(scene_, player)) physics_->setVelocity(scene_, player, {});
        if (*block != air && !stands) blocks_->setBlock(scene_, spot->gate, *block);
    }

    // ---- As a part of the game ----
    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
    }
    void leave() override {
        scene_.clear();
        project_ = nullptr;
    }

private:
    static std::pair<std::string, std::string> readWords(const std::string& rest) {
        const auto with = rest.find(" with ");
        return {trimmed(rest.substr(0, with)), with == std::string::npos ? "" : trimmed(rest.substr(with + 6))};
    }
    // The scene with this name, when it is the current one or a region of it.
    [[nodiscard]] const SceneData* area(const std::string& name) const {
        const auto& scenes = project_->game().scenes;
        const auto found = scenes.find(name);
        return found != scenes.end() && (name == scene_ || found->second.regionOf == scene_) ? &found->second : nullptr;
    }

    // Solid ground with room for somebody to stand on.
    [[nodiscard]] static bool fits(const BlockGrid& grid, const BlockPlace& feet) {
        const BlockId below = grid.at({feet.x, feet.y - 1, feet.z});
        if (below == air || !grid.kinds().kind(below).solid || !grid.kinds().kind(below).fluid.empty()) return false;
        for (int up = 0; up < 3; ++up) {
            const BlockId in = grid.at({feet.x, feet.y + up, feet.z});
            if (grid.panelsAt({feet.x, feet.y + up, feet.z}) != Panels{}) return false;
            if (in != air && (grid.kinds().kind(in).solid || !grid.kinds().kind(in).fluid.empty())) return false;
        }
        return true;
    }
    [[nodiscard]] static std::optional<BlockPlace> nextTo(const BlockGrid& grid, const BlockPlace& at) {
        for (const auto& [dx, dz] : {std::pair{0, 1}, {1, 0}, {-1, 0}, {0, -1}}) {
            if (grid.flat() && dz != 0) continue;
            for (const int dy : {0, 1, -1}) {
                if (const BlockPlace next{at.x + dx, at.y + dy, at.z + dz}; fits(grid, next)) return next;
            }
        }
        return std::nullopt;
    }
    // Those that somebody built are changes, and changes are in the order of x.
    [[nodiscard]] static std::optional<Spot> besideGate(const BlockGrid& grid, const BlockPlace& wanted, BlockId gate) {
        std::optional<Spot> best;
        int least = std::numeric_limits<int>::max();
        const auto& changes = grid.changes();
        for (auto one = changes.lower_bound({wanted.x - gateNear, std::numeric_limits<int>::min(), 0}); one != changes.end() && one->first.x <= wanted.x + gateNear; ++one) {
            const int far_ = std::abs(one->first.x - wanted.x) + std::abs(one->first.z - wanted.z);
            if (one->second.block != gate || std::abs(one->first.z - wanted.z) > gateNear || far_ >= least) continue;
            if (const auto feet = nextTo(grid, one->first)) {
                best = Spot{*feet, one->first};
                least = far_;
            }
        }
        return best;
    }
    [[nodiscard]] static std::optional<Spot> roomAt(const BlockGrid& grid, int x, int z) {
        const Landscape& land = grid.landscape().part(x);
        const BlockPlace gate{x, land.surface(x, z), z};
        if (gate.y <= land.lowest() || !fits(grid, gate)) return std::nullopt;
        const auto feet = nextTo(grid, gate);
        return feet ? std::optional(Spot{*feet, gate}) : std::nullopt;
    }
    [[nodiscard]] static std::optional<Spot> room(const BlockGrid& grid, const BlockPlace& wanted) {
        int reach = 0;
        for (const auto& [until, step] : looks) {
            for (; reach <= until; reach += step) {
                for (int along = -reach; along <= reach; along += step) {
                    for (const auto& [dx, dz] : {std::pair{along, -reach}, {along, reach}, {-reach, along}, {reach, along}}) {
                        if (grid.flat() && dz != 0) continue;
                        if (const auto found = roomAt(grid, wanted.x + dx, wanted.z + dz)) return found;
                    }
                }
            }
        }
        return std::nullopt;
    }
    // A small floor of what the ground is made of, for a dimension without any.
    [[nodiscard]] Spot make(const BlockGrid& grid, const BlockPlace& wanted) const {
        const LandscapeSettings& settings = project_->areaAt({static_cast<double>(wanted.x), 0, 0}).landscape->settings;
        const int y = std::max(settings.ground, settings.seaLevel) + 1;
        for (int x = -2; x <= 2; ++x) {
            for (int z = grid.flat() ? 0 : -2; z <= (grid.flat() ? 0 : 2); ++z) {
                blocks_->setBlock(scene_, {wanted.x + x, y - 1, wanted.z + z}, settings.deep);
                for (int up = 0; up < 3; ++up) blocks_->setBlock(scene_, {wanted.x + x, y + up, wanted.z + z}, air);
            }
        }
        return {{wanted.x + 1, y, wanted.z}, {wanted.x, y, wanted.z}};
    }

    World* world_ = nullptr;
    Physics* physics_ = nullptr;
    Blocks* blocks_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    std::string scene_;
};

} // namespace

std::unique_ptr<Module> makeTravel() { return std::make_unique<TravelModule>(); }

} // namespace accursed
