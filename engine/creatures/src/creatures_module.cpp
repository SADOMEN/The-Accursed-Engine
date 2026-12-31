// Made by AI
#include "accursed/creatures/creatures.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <optional>
#include <random>
#include <sstream>
#include <vector>

#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr int tries = 12;         // places to look at each time
constexpr double byHand = 3;      // meters: attacks from further away do not go through walls
constexpr int caveSearch = 24;    // blocks up and down from the player to look for a cave
constexpr double lookEvery = 1;   // seconds between looking for those that are too far away

struct Spawns {
    std::string name, scene;
    std::vector<std::string> pool, biomes;
    double every = 10, nearest = 24, furthest = 48, leaves = 96;
    int most = 6;
    bool caves = false, water = false;
    std::string when;
    std::string file;
    int line = 0;

    std::vector<std::string> bag; // still to come before the pool starts again
    double left = 0;              // seconds until the next one
};
struct Attack {
    std::string commands;
    double reach = 1.5, every = 1;
    std::string file;
    int line = 0;
};

std::vector<std::string> namesIn(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string name; std::getline(words, name, ',');) all.push_back(trimmed(name));
    return all;
}

class CreaturesModule final : public Module, public Creatures, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-creatures", {0, 1}, {{"creatures", {1, 2}}}, {{"world", {1, 0}}, {"blocks", {1, 3}}, {"world building", {2, 6}}, {"commands", {1, 0}}, {"game parts", {1, 3}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        building_ = &kernel.get<WorldBuilding>();
        commands_ = &kernel.get<Commands>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        messages_ = &kernel.messages();
        arrivals_ = messages_->subscribe<AttackArrived>([this](const AttackArrived& attack) {
            const PlacedObject* object = project_ ? project_->find(attack.object) : nullptr;
            if (!object) return;
            const auto found = attacks_.find({scene_, object->data->name});
            if (found != attacks_.end()) (void)commands_->run(found->second.commands, {scene_, project_->player(), object->id});
        });
        commands_->add({"spawn", "spawn <spawns>: lets the next one of a [spawns] appear near the player", [this](const std::string& rest, const Doer&) {
            if (!spawn(rest)) throw CommandError("There is no fitting place near the player for it");
        }, [this](const std::string& rest) {
            if (std::none_of(spawns_.begin(), spawns_.end(), [&](const Spawns& one) { return one.name == rest; })) throw CommandError("There is no [spawns " + rest + "]");
        }});
        kernel.provide<Creatures>(*this);
    }

    void stop() noexcept override {
        arrivals_.reset();
        parts_->remove(*this);
        spawns_.clear();
        attacks_.clear();
        always_.clear();
        leave();
        project_ = nullptr;
    }

    bool spawn(const std::string& name) override {
        const auto found = std::find_if(spawns_.begin(), spawns_.end(), [&](const Spawns& one) { return one.name == name; });
        if (found == spawns_.end() || !project_) throw ProjectError("There is no [spawns " + name + "] in this scene");
        const std::vector<ObjectId> all = project_->everyone();
        return !all.empty() && appear(*found, all.front());
    }
    void keep(const std::string& object) override { from_.erase(object); }
    std::size_t count(const std::string& name) const override {
        return static_cast<std::size_t>(std::count_if(from_.begin(), from_.end(), [&](const auto& one) { return one.second == name && project_ && project_->find(one.first); }));
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"spawns"}; }
    std::vector<std::string> objectSettings() const override { return {"attack", "attack reach", "attack every", "every second"}; }

    void load(const GameData& game) override {
        std::vector<Spawns> all;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "spawns") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (section.name.empty()) wrong("This needs a name, such as [spawns meadow]");
            if (std::any_of(all.begin(), all.end(), [&, &name = section.name](const Spawns& one) { return one.name == name; })) wrong("There are two of these named '" + section.name + "'");
            Fields fields(section);
            Spawns made{.name = section.name, .scene = scene, .file = section.file, .line = section.line};
            made.pool = namesIn(fields.text("pool", ""));
            made.biomes = namesIn(fields.text("biomes", ""));
            made.every = fields.number("every", made.every);
            const double most = fields.number("most", made.most);
            made.nearest = fields.number("nearest", made.nearest);
            made.furthest = fields.number("furthest", made.furthest);
            made.leaves = fields.number("leaves", std::max(made.leaves, made.furthest * 2));
            const std::string where = fields.text("where", "surface");
            made.when = fields.text("when", "");
            fields.finish();
            if (made.pool.empty()) wrong("Say which objects there are, such as: pool = hare, wolf");
            if (made.every < 0.1) wrong("'every' should be at least 0.1 seconds");
            if (most < 1 || most > 200 || most != std::floor(most)) wrong("'most' should be a whole number from 1 to 200");
            if (made.nearest < 0 || made.furthest < made.nearest || made.furthest > 500) wrong("'nearest' and 'furthest' should go from 0 to 500 meters");
            if (made.leaves < made.furthest) wrong("'leaves' should not be less than 'furthest'");
            if (where != "surface" && where != "caves" && where != "water") wrong("'where' should be surface, caves or water");
            made.most = static_cast<int>(most);
            made.caves = where == "caves";
            made.water = where == "water";
            made.left = made.every;
            for (const auto& [name, data] : game.scenes) {
                if (!scene.empty() && scene != name) continue;
                if (!data.landscape) {
                    if (!scene.empty()) wrong("[spawns] needs a scene with a [landscape]");
                    continue;
                }
                for (const auto& object : made.pool) {
                    const auto found = std::find_if(data.objects.begin(), data.objects.end(), [&](const ObjectData& one) { return one.name == object; });
                    if (found == data.objects.end()) wrong("There is no [object " + object + "] in the scene '" + name + "'");
                    if (found->player) wrong("'" + object + "' is a player, so it cannot appear by itself");
                }
            }
            for (const auto& biome : made.biomes) {
                if (std::none_of(game.others.begin(), game.others.end(), [&](const OtherSection& one) { return isNamed(one.section, biome); })) wrong("There is no [biome " + biome + "], and no biome or cave has it in its 'groups'");
            }
            all.push_back(std::move(made));
        }
        std::map<std::pair<std::string, std::string>, Attack> attacks, always;
        for (const auto& [name, scene] : game.scenes) {
            for (const auto& object : scene.objects) {
                const Section section = othersOf(object);
                Fields fields(section);
                if (const std::string does = fields.text("every second", ""); !does.empty()) always[{name, object.name}] = {.commands = does, .file = section.file, .line = section.line};
                Attack made{.commands = fields.text("attack", ""), .file = section.file, .line = section.line};
                made.reach = fields.number("attack reach", made.reach);
                made.every = fields.number("attack every", made.every);
                if (made.commands.empty()) continue;
                if (made.reach <= 0 || made.reach > 100) throw ProjectError(section.file, section.line, "'attack reach' should be from 0 to 100 meters");
                if (made.every < 0.1) throw ProjectError(section.file, section.line, "'attack every' should be at least 0.1 seconds");
                attacks[{name, object.name}] = made;
            }
        }
        spawns_ = std::move(all);
        attacks_ = std::move(attacks);
        always_ = std::move(always);
    }

    void check(const GameData&) override {
        const auto line = [&](const std::string& text, const std::string& file, int at) {
            try {
                commands_->check(text);
            } catch (const std::exception& error) {
                throw ProjectError(file, at, error.what());
            }
        };
        for (const auto& one : spawns_) {
            if (!one.when.empty()) line("if " + one.when + ": pause", one.file, one.line);
        }
        for (const auto& [name, attack] : attacks_) line(attack.commands, attack.file, attack.line);
        for (const auto& [name, one] : always_) line(one.commands, one.file, one.line);
    }

    void enter(Project& project, const RunningScene& scene) override {
        leave();
        project_ = &project;
        scene_ = scene.name;
    }
    void leave() override {
        scene_.clear();
        from_.clear();
        rests_.clear();
        sinceLook_ = 0;
    }
    void removed(const PlacedObject& object) override {
        from_.erase(object.name);
        rests_.erase(object.id);
    }

    void save(SaveData& to) const override {
        for (const auto& [object, spawns] : from_) {
            if (project_ && project_->find(object)) to["spawned"][object] = spawns;
        }
    }
    void restore(const SaveData& saved) override {
        from_.clear();
        if (const auto found = saved.find("spawned"); found != saved.end()) from_ = found->second;
    }

    void tick(double seconds) override {
        // The host of a shared game does it for everybody.
        if (!project_ || scene_.empty() || project_->paused() || commands_->read("network", {}).value_or("") == "guest") return;
        attack(seconds);
        live(seconds);
        if (!blocks_->find(scene_)) return;
        for (auto& one : spawns_) {
            if ((one.left -= seconds) > 0) continue;
            one.left = one.every * between(0.7, 1.3);
            // Around each player in turn, and as many for each.
            std::vector<ObjectId> all = project_->everyone();
            std::erase_if(all, [&](ObjectId id) { return !here(one, id); });
            if (all.empty()) continue;
            const ObjectId whose = all[++turn_ % all.size()];
            one.left /= static_cast<double>(all.size());
            if (count(one.name) < static_cast<std::size_t>(one.most) * all.size() && wanted(one, whose)) (void)appear(one, whose);
        }
        if ((sinceLook_ += seconds) < lookEvery) return;
        sinceLook_ = 0;
        const std::vector<Vec3> people = places();
        if (people.empty()) return;
        for (const auto& [object, name] : std::map(from_)) {
            const PlacedObject* there = project_->find(object);
            const auto spawns = std::find_if(spawns_.begin(), spawns_.end(), [&, &wantedName = name](const Spawns& one) { return one.name == wantedName; });
            if (!there) continue;
            const double leaves = spawns == spawns_.end() ? Spawns{}.leaves : spawns->leaves; // its [spawns] can be gone from the files
            const Vec3 at = world_->findScene(scene_)->placement(there->id).position;
            if (std::none_of(people.begin(), people.end(), [&](const Vec3& one) { return std::hypot(at.x - one.x, at.y - one.y, at.z - one.z) <= leaves; })) (void)commands_->run("disappear", {scene_, project_->player(), there->id});
        }
    }

private:
    // Whether this is a biome or cave of that name, climate or group.
    [[nodiscard]] static bool isNamed(const Section& section, const std::string& name) {
        if (section.kind != "biome" && section.kind != "cave") return false;
        if (section.name == name) return true;
        return std::any_of(section.settings.begin(), section.settings.end(), [&](const Setting& one) {
            if (one.key != "groups" && one.key != "climate") return false;
            const auto names = namesIn(one.value);
            return std::find(names.begin(), names.end(), name) != names.end();
        });
    }
    // Whether it is for the dimension that a player is in.
    [[nodiscard]] bool here(const Spawns& one, ObjectId player) const {
        const Scene* scene = world_->findScene(scene_);
        return one.scene.empty() || (scene && scene->has(player) && project_->areaAt(scene->placement(player).position).name == one.scene);
    }
    double between(double low, double high) { return std::uniform_real_distribution<double>(low, high)(random_); }

    [[nodiscard]] std::vector<Vec3> places() const {
        std::vector<Vec3> all;
        for (const ObjectId id : project_->everyone()) all.push_back(world_->findScene(scene_)->placement(id).position);
        return all;
    }

    [[nodiscard]] bool wanted(const Spawns& one, ObjectId player) const {
        try {
            return one.when.empty() || commands_->isSo(one.when, {scene_, player, 0});
        } catch (const std::exception&) {
            return false; // something it is about is not there now
        }
    }

    bool appear(Spawns& one, ObjectId whose) {
        const Scene* here = world_->findScene(scene_);
        const BlockGrid* grid = blocks_->find(scene_);
        if (!here || !here->has(whose) || !grid) return false;
        const std::optional<Vec3> around = here->placement(whose).position;
        if (one.bag.empty()) {
            one.bag = one.pool;
            std::shuffle(one.bag.begin(), one.bag.end(), random_);
        }
        const std::string name = one.bag.back();
        const auto& all = project_->game().scenes.at(scene_).objects;
        const auto data = std::find_if(all.begin(), all.end(), [&](const ObjectData& object) { return object.name == name; });
        if (data == all.end()) return false;
        const Vec3 size = data->body ? data->body->size : Vec3{1, 1, 1};
        for (int i = 0; i < tries; ++i) {
            const double angle = between(0, 2 * 3.14159265358979), away = between(one.nearest, one.furthest);
            const BlockPlace column = blockAt({around->x + std::cos(angle) * away, 0, grid->flat() ? 0 : around->z + std::sin(angle) * away});
            const auto feet = one.caves ? inCave(*grid, column, *around, size) : one.water ? inWater(*grid, column, size) : onSurface(*grid, column, size);
            if (!feet) continue;
            const BlockPlace stands{column.x, *feet, column.z};
            if (!one.biomes.empty() && std::none_of(one.biomes.begin(), one.biomes.end(), [&](const std::string& biome) { return building_->isIn(scene_, stands, biome); })) continue;
            const Vec3 at{static_cast<double>(column.x), *feet + size.y / 2 + 0.01, static_cast<double>(column.z)};
            const ObjectId id = project_->make(name, &at);
            for (const auto& object : project_->objects()) {
                if (object.id == id) from_[object.name] = one.name;
            }
            one.bag.pop_back();
            return true;
        }
        return false;
    }

    // Solid ground below, and nothing at all in the space above it, no fluid either.
    [[nodiscard]] static bool fits(const BlockGrid& grid, const BlockPlace& feet, const Vec3& size) {
        const auto below = grid.at({feet.x, feet.y - 1, feet.z});
        if (below == air || !grid.kinds().kind(below).solid) return false;
        const int wide = static_cast<int>(std::ceil(std::max(size.x, size.z) / 2 - 0.5)), tall = std::max(static_cast<int>(std::ceil(size.y)), 1);
        for (int dx = -wide; dx <= wide; ++dx) {
            for (int dz = grid.flat() ? 0 : -wide; dz <= (grid.flat() ? 0 : wide); ++dz) {
                for (int y = 0; y < tall; ++y) {
                    if (!grid.isFree({feet.x + dx, feet.y + y, feet.z + dz})) return false;
                }
            }
        }
        return true;
    }
    [[nodiscard]] static std::optional<int> onSurface(const BlockGrid& grid, BlockPlace at, const Vec3& size) {
        at.y = grid.landscape().surface(at.x, at.z);
        return fits(grid, at, size) ? std::optional(at.y) : std::nullopt;
    }
    // Right under the top of a lake or sea of any fluid that is deep enough.
    [[nodiscard]] static std::optional<int> inWater(const BlockGrid& grid, BlockPlace at, const Vec3& size) {
        const auto wet = [&](int y) {
            const BlockId block = grid.at({at.x, y, at.z});
            return block != air && !grid.kinds().kind(block).fluid.empty();
        };
        int top = grid.landscape().surface(at.x, at.z);
        while (wet(top)) ++top;
        const int tall = std::max(static_cast<int>(std::ceil(size.y)), 1);
        for (int down = 1; down <= tall; ++down) {
            if (!wet(top - down)) return std::nullopt;
        }
        return top - tall;
    }
    [[nodiscard]] static std::optional<int> inCave(const BlockGrid& grid, BlockPlace at, const Vec3& around, const Vec3& size) {
        const int top = grid.landscape().surface(at.x, at.z) - static_cast<int>(std::ceil(size.y)) - 1, middle = static_cast<int>(std::floor(around.y));
        for (int step = 0; step <= caveSearch; ++step) {
            for (const int y : {middle - step, middle + step}) {
                at.y = y;
                if (y <= top && y > grid.landscape().lowest() && fits(grid, at, size)) return y;
            }
        }
        return std::nullopt;
    }

    [[nodiscard]] bool isInside(const Vec3& at) const {
        const BlockGrid* grid = blocks_->find(scene_);
        const BlockId block = grid ? grid->at(blockAt(at)) : air;
        return block != air && grid->kinds().kind(block).solid;
    }
    // Whether there is no wall between them, for those that attack from afar.
    [[nodiscard]] bool sees(const Vec3& from, const Vec3& to) const {
        const BlockGrid* grid = blocks_->find(scene_);
        if (!grid) return true;
        const Vec3 way = geometry::minus(to, from);
        const int steps = static_cast<int>(std::ceil(std::sqrt(geometry::dot(way, way)) * 4));
        for (int i = 1; i < steps; ++i) {
            const Vec3 at = geometry::plus(from, geometry::times(way, static_cast<double>(i) / steps));
            if (grid->isInPanel(at)) return false;
            const BlockId block = grid->at(blockAt(at));
            if (block != air && grid->kinds().kind(block).solid) return false;
        }
        return true;
    }
    // What some do by themselves each second, such as burning in the sun.
    void live(double seconds) {
        if (always_.empty() || (sinceLived_ += seconds) < 1) return;
        sinceLived_ = 0;
        std::vector<std::pair<ObjectId, std::string>> all; // commands can take away objects
        for (const auto& object : project_->objects()) {
            if (const auto found = always_.find({scene_, object.data->name}); found != always_.end()) all.push_back({object.id, found->second.commands});
        }
        for (const auto& [id, commands] : all) {
            if (world_->findScene(scene_)->has(id)) (void)commands_->run(commands, {scene_, project_->player(), id});
        }
    }
    void attack(double seconds) {
        for (auto& [id, left] : rests_) left -= seconds;
        std::erase_if(rests_, [](const auto& one) { return one.second <= 0; });
        const std::vector<ObjectId> people = project_->everyone();
        if (attacks_.empty() || people.empty()) return;
        const Scene& scene = *world_->findScene(scene_);
        struct Now {
            const PlacedObject* object;
            const Attack* how;
            ObjectId whom;
        };
        std::vector<Now> now;
        for (const auto& object : project_->objects()) {
            const auto found = attacks_.find({scene_, object.data->name});
            if (found == attacks_.end() || !scene.has(object.id) || rests_.contains(object.id)) continue;
            // Out of the ground or a wall, nobody can reach anybody.
            if (object.data->ethereal && isInside(scene.placement(object.id).position)) continue;
            // The nearest one, from side to side, so that a big one does not have to be in the same place.
            const Vec3 at = scene.placement(object.id).position;
            const auto away = [&](ObjectId one) {
                const Vec3 between = geometry::minus(at, scene.placement(one).position);
                return geometry::dot(between, between);
            };
            const ObjectId whom = *std::min_element(people.begin(), people.end(), [&](ObjectId a, ObjectId b) { return away(a) < away(b); });
            const Vec3 way = geometry::minus(at, scene.placement(whom).position);
            const Vec3 half = object.data->body ? geometry::times(object.data->body->size, 0.5) : Vec3{};
            const Vec3 gap{std::max(std::abs(way.x) - half.x, 0.0), std::max(std::abs(way.y) - half.y, 0.0), std::max(std::abs(way.z) - half.z, 0.0)};
            if (std::sqrt(geometry::dot(gap, gap)) <= found->second.reach && (found->second.reach <= byHand || sees(at, scene.placement(whom).position))) now.push_back({&object, &found->second, whom});
        }
        // Commands can make and take away objects, so nothing points at one while they run.
        std::vector<std::pair<OtherAttacked, ObjectId>> attacks;
        for (const auto& one : now) {
            rests_[one.object->id] = one.how->every;
            attacks.push_back({{one.whom, one.object->name}, one.object->id});
        }
        for (std::size_t i = 0; i < now.size(); ++i) {
            messages_->publish(ObjectAttacks{attacks[i].first.object, now[i].how->reach > byHand});
            if (now[i].whom == project_->player()) (void)commands_->run(now[i].how->commands, {scene_, project_->player(), attacks[i].second});
            else messages_->publish(attacks[i].first);
        }
    }

    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    WorldBuilding* building_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    std::string scene_;
    std::vector<Spawns> spawns_;
    std::map<std::pair<std::string, std::string>, Attack> attacks_; // by scene and object
    std::map<std::string, std::string> from_;                       // objects, and the [spawns] they are from
    std::map<ObjectId, double> rests_;                              // seconds until each can attack again
    std::map<std::pair<std::string, std::string>, Attack> always_;  // the same, for 'every second'
    double sinceLived_ = 0;
    double sinceLook_ = 0;
    std::size_t turn_ = 0; // whose turn it is to have something appear
    MessageBus* messages_ = nullptr;
    Subscription arrivals_;
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeCreatures() { return std::make_unique<CreaturesModule>(); }

} // namespace accursed
