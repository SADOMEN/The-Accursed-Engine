// Made by AI
#include "accursed/disasters/disasters.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <random>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/effects/effects.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr int spare = 4;                         // blocks between a crack and anything built
constexpr double crackNear = 14, crackFar = 50;  // meters from a player
constexpr int crackTries = 24;
constexpr double shakeTurns = 7;                 // how often the view goes back and forth each second
constexpr double tornadoFrom = 70;               // meters away that it starts
constexpr double tornadoHigh = 26;               // meters
constexpr int tornadoBits = 170;
constexpr double tornadoPulls = 7;               // meters from its middle
constexpr double tornadoTakes = 3;               // the same, where it takes plants
constexpr double tellsEvery = 0.25;              // seconds
const std::string channel = "disasters";

enum class Kind { earthquake, tornado };
struct DisasterKind {
    std::string name, scene;
    Kind kind = Kind::earthquake;
    double every = 3600, lasts = 12, strength = 1, speed = 5;
    int cracks = 3;
    Color color{0.6f, 0.55f, 0.48f};
    std::string effect, starts, ends, near; // near is done each second to a player who is close
    std::string when;                       // a condition, for whether it can start
    std::string file;
    int line = 0;
};

class DisastersModule final : public Module, public Disasters, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-disasters", {0, 1}, {{"disasters", {1, 0}}},
                {{"world", {1, 0}}, {"rendering", {1, 7}}, {"physics", {1, 4}}, {"blocks", {1, 3}}, {"world building", {2, 2}}, {"effects", {1, 1}}, {"network", {1, 3}}, {"commands", {1, 0}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        rendering_ = &kernel.get<Rendering>();
        physics_ = &kernel.get<Physics>();
        blocks_ = &kernel.get<Blocks>();
        building_ = &kernel.get<WorldBuilding>();
        effects_ = &kernel.get<Effects>();
        network_ = &kernel.get<Network>();
        commands_ = &kernel.get<Commands>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        heard_ = kernel.messages().subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && !scene_.empty() && guest()) fromHost(message.text);
        });
        commands_->add({"disaster", "disaster <name>: starts a [disaster] near the player", [this](const std::string& rest, const Doer&) { begin(rest); }, [this](const std::string& rest) {
            if (!kinds_.contains(rest)) throw CommandError("There is no [disaster " + rest + "]");
        }});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (name != "disaster" || kinds_.empty()) return std::nullopt;
            return now_;
        });
        kernel.provide<Disasters>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        kinds_.clear();
        waits_.clear();
        scene_.clear();
        now_.clear();
    }

    const std::string& now() const override { return now_; }

    void begin(const std::string& disaster) override {
        const auto found = kinds_.find(disaster);
        if (found == kinds_.end()) throw BlocksError("There is no [disaster " + disaster + "]");
        if (guest() || scene_.empty()) return;
        const DisasterKind& kind = found->second;
        const auto near_ = somebody();
        if (!near_) return;
        if (!now_.empty()) finish();
        if (kind.kind == Kind::tornado) {
            // It comes by the player, but not straight at them.
            const double angle = between(0, 2 * 3.14159265358979), aside = between(-14, 14);
            const bool flat = blocks_->find(scene_) && blocks_->find(scene_)->flat();
            way_ = {-std::cos(angle), 0, flat ? 0 : -std::sin(angle)};
            at_ = {near_->x - way_.x * tornadoFrom + (flat ? 0 : way_.z * aside), 0, flat ? 0 : near_->z - way_.z * tornadoFrom - way_.x * aside};
        } else at_ = *near_;
        const std::string starts = kind.starts;
        const int cracks = kind.kind == Kind::earthquake && blocks_->find(scene_) ? kind.cracks : 0;
        start(disaster, kind.lasts);
        tell();
        for (int i = 0; i < cracks; ++i) crack(*near_);
        if (!starts.empty()) (void)commands_->run(starts, {scene_, project_->player(), 0});
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"disaster"}; }

    void load(const GameData& game) override {
        std::map<std::string, DisasterKind> kinds;
        std::set<std::string> effects;
        for (const auto& [scene, section] : game.others) {
            if (section.kind == "effect") effects.insert(section.name);
        }
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "disaster") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (section.name.empty()) wrong("This needs a name, such as [disaster earthquake]");
            Fields fields(section);
            const auto within = [&](const std::string& key, double usual, double low, double high) {
                const double number = fields.number(key, usual);
                if (!(number >= low && number <= high)) wrong("'" + key + "' should be from " + textOf(low) + " to " + textOf(high));
                return number;
            };
            DisasterKind made{.name = section.name, .scene = scene, .file = section.file, .line = section.line};
            const std::string kind = fields.text("kind", "");
            if (kind == "earthquake") made.kind = Kind::earthquake;
            else if (kind == "tornado") made.kind = Kind::tornado;
            else wrong("'kind' should be earthquake or tornado");
            made.every = within("every", made.every, 0, 1e6);
            made.lasts = within("lasts", made.kind == Kind::tornado ? 40 : made.lasts, 1, 600);
            made.strength = within("strength", made.strength, 0, 10);
            if (made.kind == Kind::tornado) {
                made.speed = within("speed", made.speed, 0, 50);
                made.color = fields.color("color", made.color);
            } else made.cracks = static_cast<int>(within("cracks", made.cracks, 0, 20));
            made.effect = fields.text("effect", "");
            made.starts = fields.text("when it starts", "");
            made.ends = fields.text("when it ends", "");
            made.near = fields.text("when near", "");
            made.when = fields.text("when", "");
            fields.finish();
            if (!made.effect.empty() && !effects.contains(made.effect)) wrong("There is no [effect " + made.effect + "]");
            if (!kinds.emplace(section.name, made).second) wrong("There is already a [disaster " + section.name + "]");
        }
        kinds_ = std::move(kinds);
        waits_.clear();
        for (const auto& [name, kind] : kinds_) waits_[name] = kind.every * between(0.5, 1.5);
        if (!kinds_.contains(now_)) now_.clear();
    }
    void check(const GameData&) override {
        for (const auto& [name, kind] : kinds_) {
            try {
                for (const auto* line : {&kind.starts, &kind.ends, &kind.near}) {
                    if (!line->empty()) commands_->check(*line);
                }
                if (!kind.when.empty()) (void)commands_->isSo(kind.when, {});
            } catch (const std::exception& error) {
                throw ProjectError(kind.file, kind.line, error.what());
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        now_.clear();
        bits_.clear();
        turned_ = {};
    }
    void leave() override {
        scene_.clear();
        now_.clear();
        bits_.clear();
    }

    void tick(double seconds) override {
        if (!project_ || scene_.empty() || kinds_.empty() || project_->paused()) return;
        if (!guest()) wait(seconds);
        if (scene_.empty() || now_.empty()) return;
        const DisasterKind kind = kinds_.at(now_);
        left_ -= seconds;
        passed_ += seconds;
        if (kind.kind == Kind::earthquake) shake(kind);
        else blow(kind, seconds);
        const Scene& scene = *world_->findScene(scene_);
        const ObjectId player = project_->player();
        if (scene.has(player)) {
            const Vec3 feet = scene.placement(player).position;
            if (!kind.effect.empty()) effects_->around(kind.effect, kind.kind == Kind::tornado ? at_ : feet, seconds);
            const Vec3 gap = geometry::minus(feet, at_);
            const bool near_ = kind.kind == Kind::earthquake || std::hypot(gap.x, gap.z) < tornadoPulls;
            if (near_ && !kind.near.empty() && (nearLeft_ -= seconds) <= 0) {
                nearLeft_ = 1;
                (void)commands_->run(kind.near, {scene_, player, 0});
                if (scene_.empty() || now_.empty()) return;
            }
        }
        if (guest()) {
            if (left_ < -2) finish(); // the host is gone
            return;
        }
        if ((sinceTold_ += seconds) >= tellsEvery) tell();
        if (left_ <= 0) {
            const std::string ends = kind.ends;
            finish();
            tell();
            if (!ends.empty()) (void)commands_->run(ends, {scene_, player, 0});
        }
    }

private:
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    double between(double low, double high) { return std::uniform_real_distribution<double>(low, high)(random_); }

    [[nodiscard]] std::optional<Vec3> somebody() {
        const Scene& scene = *world_->findScene(scene_);
        std::vector<Vec3> all;
        for (const ObjectId id : project_->everyone()) {
            if (scene.has(id)) all.push_back(scene.placement(id).position);
        }
        if (all.empty()) return std::nullopt;
        return all[std::min(static_cast<std::size_t>(between(0, 1) * static_cast<double>(all.size())), all.size() - 1)];
    }

    void wait(double seconds) {
        for (auto& [name, left] : waits_) {
            const DisasterKind& kind = kinds_.at(name);
            if (kind.every <= 0 || (!kind.scene.empty() && kind.scene != scene_) || (left -= seconds) > 0) continue;
            left = kind.every * between(0.5, 1.5);
            if (!now_.empty() || (!kind.when.empty() && !commands_->isSo(kind.when, {scene_, project_->player(), 0}))) continue;
            return begin(std::string(name)); // it can load another scene
        }
    }

    void start(const std::string& name, double seconds) {
        now_ = name;
        left_ = seconds;
        passed_ = 0;
        nearLeft_ = 0;
    }
    void finish() {
        if (project_ && project_->cameraTurns()) project_->turnCamera(-turned_.x, -turned_.y);
        turned_ = {};
        if (Scene* scene = world_->findScene(scene_)) {
            for (const ObjectId id : bits_) {
                if (scene->has(id)) scene->remove(id);
            }
        }
        bits_.clear();
        now_.clear();
    }

    // ---- For guests ----

    void tell() {
        sinceTold_ = 0;
        if (network_->role() != NetworkRole::host) return;
        network_->send(channel, now_.empty() ? "none" : now_ + ";" + textOf(left_) + ";" + textOf(at_.x) + ";" + textOf(at_.z));
    }
    void fromHost(const std::string& text) {
        std::vector<std::string> part;
        std::istringstream all(text);
        for (std::string one; std::getline(all, one, ';');) part.push_back(one);
        if (part.size() != 4 || !kinds_.contains(part[0])) {
            if (!now_.empty()) finish();
            return;
        }
        const auto left = numberIn(part[1]), x = numberIn(part[2]), z = numberIn(part[3]);
        if (!left || !x || !z || std::abs(*x) > 1e8 || std::abs(*z) > 1e8 || std::abs(*left) > 1000) return;
        if (part[0] != now_) {
            if (!now_.empty()) finish();
            start(part[0], *left);
        }
        left_ = *left;
        at_ = {*x, at_.y, *z};
    }

    // ---- Earthquakes ----

    void shake(const DisasterKind& kind) {
        if (!project_->cameraTurns()) return;
        // Strong in the middle, and weak when it starts and ends.
        const double part = std::clamp(std::min(passed_, left_) / 2, 0.0, 1.0) * kind.strength, time = passed_ * shakeTurns * 2 * 3.14159265358979;
        const Vec3 wanted{part * (0.7 * std::sin(time) + 0.4 * std::sin(time * 1.7)), part * 0.6 * std::sin(time * 1.3 + 1), 0};
        // Only what is different from the last time, so that players can still look around.
        project_->turnCamera(wanted.x - turned_.x, wanted.y - turned_.y);
        turned_ = wanted;
    }

    void crack(const Vec3& near_) {
        const BlockGrid& grid = *blocks_->find(scene_);
        const auto height = [&](int x, int z) { return grid.landscape().surface(x, z); };
        for (int i = 0; i < crackTries; ++i) {
            const double angle = between(0, 2 * 3.14159265358979), away = between(crackNear, crackFar);
            double x = near_.x + std::cos(angle) * away, z = grid.flat() ? 0 : near_.z + std::sin(angle) * away, turn = between(0, 2 * 3.14159265358979);
            const int length = static_cast<int>(between(8, 20));
            std::map<std::pair<int, int>, int> columns; // and how deep
            for (int step = 0; step < length; ++step) {
                // Deep in the middle, and nothing at both ends, so that one can climb out.
                const double part = std::sin((step + 0.5) / length * 3.14159265358979);
                const int depth = std::max(1, static_cast<int>(std::lround(part * 6)));
                const int bx = blockAt({x, 0, z}).x, bz = blockAt({x, 0, z}).z;
                columns[{bx, bz}] = std::max(columns[{bx, bz}], depth);
                if (part > 0.7 && !grid.flat()) columns[{bx + 1, bz}] = std::max(columns[{bx + 1, bz}], depth - 1);
                turn += between(-0.5, 0.5);
                x += grid.flat() ? 1 : std::cos(turn);
                z += grid.flat() ? 0 : std::sin(turn);
            }
            // Nowhere near anything built, a player or water.
            const Scene& scene = *world_->findScene(scene_);
            const bool fine = std::all_of(columns.begin(), columns.end(), [&](const auto& column) {
                const auto [cx, cz] = column.first;
                const int top = height(cx, cz);
                const BlockId ground = grid.at({cx, top - 1, cz});
                if (ground == air || !grid.kinds().kind(ground).fluid.empty() || top - column.second <= grid.landscape().lowest() + 1 || building_->isBuilt(scene_, {cx, top, cz}, spare)) return false;
                const BlockId above = grid.at({cx, top, cz});
                if (above != air && (grid.kinds().kind(above).solid || !grid.kinds().kind(above).fluid.empty())) return false;
                for (const ObjectId id : project_->everyone()) {
                    if (scene.has(id) && std::hypot(scene.placement(id).position.x - cx, scene.placement(id).position.z - cz) < spare) return false;
                }
                return true;
            });
            if (!fine) continue;
            for (const auto& [column, depth] : columns) {
                const int top = height(column.first, column.second);
                for (int y = top; y >= top - depth; --y) {
                    const BlockPlace place{column.first, y, column.second};
                    if (grid.at(place) != air) blocks_->setBlock(scene_, place, air);
                }
            }
            return;
        }
    }

    // ---- Tornadoes ----

    void blow(const DisasterKind& kind, double seconds) {
        Scene& scene = *world_->findScene(scene_);
        const BlockGrid* grid = blocks_->find(scene_);
        if (!guest()) {
            const double turn = std::sin(passed_ * 0.35) * 0.25 * seconds;
            if (!grid || !grid->flat()) way_ = {way_.x * std::cos(turn) - way_.z * std::sin(turn), 0, way_.x * std::sin(turn) + way_.z * std::cos(turn)};
            at_ = geometry::plus(at_, geometry::times(way_, kind.speed * seconds));
        }
        const BlockPlace below = blockAt(at_);
        const double ground = grid ? grid->landscape().surface(below.x, below.z) : 0;
        at_.y = at_.y == 0 ? ground : at_.y + (ground - at_.y) * std::min(seconds * 3, 1.0);
        const double grown = std::clamp(std::min(passed_, left_) / 3, 0.0, 1.0);
        if (bits_.empty()) {
            for (int i = 0; i < tornadoBits; ++i) bits_.push_back(scene.add({at_, {}}));
        }
        for (int i = 0; i < tornadoBits; ++i) {
            const ObjectId id = bits_[static_cast<std::size_t>(i)];
            if (!scene.has(id)) continue;
            // Wide above and narrow below, and each bit slowly goes up.
            double high = i * 0.7548777 + passed_ * 0.12;
            high -= std::floor(high);
            const double wide = (0.7 + 6.5 * high * high) * grown, angle = i * i * 0.61 + passed_ * (5 + i % 7 * 0.5), size = (0.4 + 1.5 * high) * grown;
            const double sway = std::sin(passed_ * 1.5 + high * 4) * 1.5 * high;
            scene.place(id, {{at_.x + std::cos(angle) * wide + sway, at_.y + high * tornadoHigh, at_.z + (grid && grid->flat() ? 0 : std::sin(angle) * wide)}, {0, angle * 57.3, 0}});
            const float shade = 0.75f + 0.35f * static_cast<float>(i % 5) / 4;
            rendering_->setLook(scene_, id, Look{.color = {kind.color.red * shade, kind.color.green * shade, kind.color.blue * shade}, .size = {size, size, size}, .parts = {}});
        }
        pull(kind, project_->player());
        if (guest()) return;
        std::vector<ObjectId> others;
        for (const auto& object : project_->objects()) {
            if (object.data->npc) others.push_back(object.id);
        }
        for (const ObjectId id : others) pull(kind, id);
        if (grid) takePlants(*grid, below);
    }

    // Around and up a little. It throws nobody high enough to get hurt.
    void pull(const DisasterKind& kind, ObjectId id) {
        const Scene& scene = *world_->findScene(scene_);
        if (!scene.has(id) || !physics_->hasBody(scene_, id)) return;
        const Vec3 place = scene.placement(id).position, gap = geometry::minus(place, at_);
        const double away = std::hypot(gap.x, gap.z);
        if (away > tornadoPulls || std::abs(gap.y) > 6 || (blocks_->find(scene_) && covered(place))) return;
        const double strong = (1 - away / tornadoPulls) * 9 * kind.strength, one = std::max(away, 0.3);
        physics_->setVelocity(scene_, id, {(-gap.z - gap.x * 0.4) / one * strong, gap.y < 2 ? 3.5 * kind.strength : -1, (gap.x - gap.z * 0.4) / one * strong});
    }
    // Houses keep it out.
    [[nodiscard]] bool covered(const Vec3& place) const {
        const BlockGrid& grid = *blocks_->find(scene_);
        const BlockPlace at = blockAt(place);
        for (int y = at.y + 1; y <= at.y + 8; ++y) {
            const BlockId id = grid.at({at.x, y, at.z});
            if (id != air && grid.kinds().kind(id).solid) return true;
        }
        return false;
    }

    // Grass and flowers go with it, where nobody built.
    void takePlants(const BlockGrid& grid, const BlockPlace& below) {
        const int reach = static_cast<int>(tornadoTakes);
        for (int dx = -reach; dx <= reach; ++dx) {
            for (int dz = grid.flat() ? 0 : -reach; dz <= (grid.flat() ? 0 : reach); ++dz) {
                if (std::hypot(dx, dz) > tornadoTakes) continue;
                const int x = below.x + dx, z = below.z + dz;
                const BlockPlace place{x, grid.landscape().surface(x, z), z};
                const BlockId id = grid.at(place);
                if (id == air || grid.kinds().kind(id).solid || !grid.kinds().kind(id).fluid.empty() || building_->isBuilt(scene_, place, 0)) continue;
                for (int y = place.y; y < place.y + 3; ++y) {
                    const BlockId next = grid.at({place.x, y, place.z});
                    if (next == air || grid.kinds().kind(next).solid) break;
                    blocks_->setBlock(scene_, {place.x, y, place.z}, air);
                }
            }
        }
    }

    World* world_ = nullptr;
    Rendering* rendering_ = nullptr;
    Physics* physics_ = nullptr;
    Blocks* blocks_ = nullptr;
    WorldBuilding* building_ = nullptr;
    Effects* effects_ = nullptr;
    Network* network_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription heard_;
    std::string scene_;
    std::map<std::string, DisasterKind> kinds_;
    std::map<std::string, double> waits_; // seconds until each comes
    std::string now_;
    double left_ = 0, passed_ = 0, nearLeft_ = 0, sinceTold_ = 0;
    Vec3 at_, way_;
    Vec3 turned_;                 // how far the shaking has turned the view
    std::vector<ObjectId> bits_;  // of the tornado
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeDisasters() { return std::make_unique<DisastersModule>(); }

} // namespace accursed
