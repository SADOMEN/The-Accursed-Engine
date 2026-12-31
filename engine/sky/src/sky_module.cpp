// Made by AI
#include "accursed/sky/sky.hpp"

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
#include "accursed/map/map.hpp"
#include "accursed/network/network.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double fromAbove = 90, fromAside = 60; // meters away that they start
constexpr int tries = 16;                        // places to look at before giving up
constexpr int spare = 3;                         // blocks around a crater that have to be free as well
constexpr double puddlePart = 0.6;               // of the crater that is its flat lowest part
constexpr std::size_t mostMarks = 40;            // that are on the map, and then the oldest one goes
const std::string channel = "sky";               // on which guests hear where something is
constexpr int treesUpTo = 10;                    // blocks above the ground that are cleared

struct MeteorKind {
    std::string name;
    std::vector<std::string> core, puddle; // blocks, one picked at random each time
    double size = 1.5;                     // from the middle to the edge of the core
    int crater = 4;                        // the same for the hole
    double speed = 45;
    Color color{0.35f, 0.3f, 0.3f};
    std::string trail, crash, landed;      // two effects, and commands
    std::string title;
    bool onMap = true;
    std::string file;
    int line = 0;
};
struct Shower {
    std::string scene;
    std::vector<std::string> pool;
    double every = 1200, nearest = 40, furthest = 100;
    std::vector<std::string> bag; // still to come before the pool starts again
    double left = 0;              // seconds until the next one
};
// It stays on the map until somebody has dug up what it brought.
struct Landed {
    std::string meteor;
    BlockPlace place; // the middle of its core
    bool operator==(const Landed&) const = default;
};
struct Falling {
    std::string meteor;
    ObjectId object = 0;
    BlockPlace place;
    Vec3 way; // meters per second
    double left = 0;
};

std::vector<std::string> namesIn(const std::string& text) {
    std::vector<std::string> all;
    std::istringstream words(text);
    for (std::string name; std::getline(words, name, ',');) all.push_back(trimmed(name));
    return all;
}

class SkyModule final : public Module, public Sky, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-sky", {0, 1}, {{"sky", {1, 0}}}, {{"world", {1, 0}}, {"rendering", {1, 7}}, {"blocks", {1, 3}}, {"world building", {2, 2}}, {"effects", {1, 0}}, {"commands", {1, 0}}, {"network", {1, 3}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        rendering_ = &kernel.get<Rendering>();
        blocks_ = &kernel.get<Blocks>();
        building_ = &kernel.get<WorldBuilding>();
        effects_ = &kernel.get<Effects>();
        commands_ = &kernel.get<Commands>();
        parts_ = &kernel.get<GameParts>();
        messages_ = &kernel.messages();
        network_ = &kernel.get<Network>();
        heard_ = messages_->subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && !scene_.empty() && network_->role() == NetworkRole::guest) fromHost(message.text);
        });
        arrived_ = messages_->subscribe<GuestArrived>([this](const GuestArrived& message) { tell(message.number); });
        changed_ = messages_->subscribe<BlockChanged>([this](const BlockChanged& message) {
            if (message.scene == scene_) lookAgain_.insert(message.place);
        });
        parts_->add(*this);
        commands_->add({"meteor", "meteor <name>: lets one fall near the player, where nothing was built", [this](const std::string& rest, const Doer&) {
            if (!drop(rest)) throw CommandError("There is no free place near the player for it");
        }, [this](const std::string& rest) {
            if (!kinds_.contains(rest)) throw CommandError("There is no [meteor " + rest + "]");
        }});
        kernel.provide<Sky>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        heard_.reset();
        arrived_.reset();
        changed_.reset();
        landed_.clear();
        lookAgain_.clear();
        kinds_.clear();
        showers_.clear();
        falling_.clear();
        scene_.clear();
    }

    bool drop(const std::string& meteor) override {
        const MeteorKind& kind = named(meteor);
        const auto shower = std::find_if(showers_.begin(), showers_.end(), [&](const Shower& one) { return here(one); });
        return dropAround(kind, shower == showers_.end() ? Shower{} : *shower);
    }
    bool drop(const std::string& meteor, const BlockPlace& at) override {
        const MeteorKind& kind = named(meteor);
        if (!free(kind, at)) return false;
        fall(kind, at);
        return true;
    }
    std::size_t falling() const override { return falling_.size(); }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"meteor", "meteors"}; }

    void load(const GameData& game) override {
        std::map<std::string, MeteorKind> kinds;
        std::vector<Shower> showers;
        std::set<std::string> effects;
        for (const auto& [scene, section] : game.others) {
            if (section.kind == "effect") effects.insert(section.name);
        }
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "meteor" && section.kind != "meteors") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            Fields fields(section);
            if (section.kind == "meteor") {
                if (section.name.empty()) wrong("This needs a name, such as [meteor iron]");
                MeteorKind made{.name = section.name, .file = section.file, .line = section.line};
                made.core = namesIn(fields.text("core", ""));
                made.puddle = namesIn(fields.text("puddle", ""));
                made.size = fields.number("size", made.size);
                const double crater = fields.number("crater", made.crater);
                made.speed = fields.number("speed", made.speed);
                made.color = fields.color("color", made.color);
                made.trail = fields.text("trail", "");
                made.crash = fields.text("crash", "");
                made.landed = fields.text("when landed", "");
                made.title = fields.text("title", section.name);
                made.onMap = fields.yes("on map", true);
                fields.finish();
                if (made.core.empty() && made.puddle.empty()) wrong("Say what it leaves, such as: core = iron");
                if (made.size < 0.5 || made.size > 8) wrong("'size' should be from 0.5 to 8");
                if (crater < 1 || crater > 16 || crater != std::floor(crater)) wrong("'crater' should be a whole number from 1 to 16");
                if (made.speed < 5 || made.speed > 200) wrong("'speed' should be from 5 to 200");
                made.crater = static_cast<int>(crater);
                for (const auto* effect : {&made.trail, &made.crash}) {
                    if (!effect->empty() && !effects.contains(*effect)) wrong("There is no [effect " + *effect + "]");
                }
                kinds[section.name] = made;
            } else {
                Shower made{.scene = scene, .pool = namesIn(fields.text("pool", ""))};
                made.every = fields.number("every", made.every);
                made.nearest = fields.number("nearest", made.nearest);
                made.furthest = fields.number("furthest", made.furthest);
                fields.finish();
                if (made.pool.empty()) wrong("Say which there are, such as: pool = iron, comet");
                if (made.every < 1) wrong("'every' should be at least 1 second");
                if (made.nearest < 0 || made.furthest < made.nearest || made.furthest > 1000) wrong("'nearest' and 'furthest' should go from 0 to 1000 meters");
                made.left = waitFor(made);
                showers.push_back(std::move(made));
            }
        }
        for (const auto& shower : showers) {
            for (const auto& name : shower.pool) {
                if (!kinds.contains(name)) throw ProjectError("[meteors]: There is no [meteor " + name + "]");
            }
        }
        for (const auto& [name, scene] : game.scenes) {
            if (!scene.landscape) continue;
            for (const auto& [meteor, kind] : kinds) {
                for (const auto* list : {&kind.core, &kind.puddle}) {
                    for (const auto& block : *list) {
                        if (!scene.landscape->kinds->find(block)) throw ProjectError(kind.file, kind.line, "There is no block named '" + block + "'");
                    }
                }
            }
        }
        kinds_ = std::move(kinds);
        showers_ = std::move(showers);
    }
    void check(const GameData&) override {
        for (const auto& [name, kind] : kinds_) {
            if (kind.landed.empty()) continue;
            try {
                commands_->check(kind.landed);
            } catch (const std::exception& error) {
                throw ProjectError(kind.file, kind.line, error.what());
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        falling_.clear();
        lookAgain_.clear();
        show();
    }
    void leave() override {
        scene_.clear();
        falling_.clear();
    }

    void save(SaveData& to) const override {
        for (const auto& [scene, all] : landed_) {
            for (std::size_t i = 0; i < all.size(); ++i) to["meteors"][scene + "/" + std::to_string(i)] = lineOf(all[i]);
        }
    }
    void restore(const SaveData& from) override {
        landed_.clear();
        if (const auto group = from.find("meteors"); group != from.end()) {
            std::map<std::pair<std::string, double>, Landed> all; // in the order they came
            for (const auto& [key, line] : group->second) {
                const auto slash = key.rfind('/');
                const auto one = readLine(line);
                if (slash != std::string::npos && one) all[{key.substr(0, slash), numberIn(key.substr(slash + 1)).value_or(0)}] = *one;
            }
            for (const auto& [key, one] : all) landed_[key.first].push_back(one);
        }
        show();
    }

    void tick(double seconds) override {
        if (!project_ || project_->paused() || !blocks_->find(scene_)) return;
        // The host of a shared game does it for everybody.
        if (network_->role() == NetworkRole::guest) return;
        if (!lookAgain_.empty()) dugUp();
        for (auto& shower : showers_) {
            if (!here(shower) || (shower.left -= seconds) > 0) continue;
            shower.left = waitFor(shower);
            if (shower.bag.empty()) {
                shower.bag = shower.pool;
                std::shuffle(shower.bag.begin(), shower.bag.end(), random_);
            }
            if (dropAround(kinds_.at(shower.bag.back()), shower)) shower.bag.pop_back();
        }
        Scene& scene = *world_->findScene(scene_);
        std::vector<Falling> down;
        for (auto& one : falling_) {
            one.left -= seconds;
            if (one.left <= 0) down.push_back(one);
            else if (scene.has(one.object)) {
                Placement at = scene.placement(one.object);
                at.position = geometry::plus(at.position, geometry::times(one.way, seconds));
                scene.place(one.object, at);
            }
        }
        std::erase_if(falling_, [](const Falling& one) { return one.left <= 0; });
        for (const auto& one : down) land(one);
    }

private:
    // ---- Where they are ----

    [[nodiscard]] static std::string lineOf(const Landed& one) { return std::to_string(one.place.x) + " " + std::to_string(one.place.y) + " " + std::to_string(one.place.z) + " " + one.meteor; }
    [[nodiscard]] static std::optional<Landed> readLine(const std::string& line) {
        std::istringstream from(line);
        Landed one;
        if (!(from >> one.place.x >> one.place.y >> one.place.z)) return std::nullopt;
        std::getline(from, one.meteor);
        one.meteor = trimmed(one.meteor);
        return one;
    }
    // Tells the map, and with it the guests.
    void show() {
        if (scene_.empty()) return;
        MapMarked message{"sky", scene_, {}};
        for (const Landed& one : landed_[scene_]) {
            const auto kind = kinds_.find(one.meteor);
            if (kind != kinds_.end() && kind->second.onMap) message.marks.push_back({kind->second.title, kind->second.color, one.place.x, one.place.z});
        }
        messages_->publish(message);
        tell(0);
    }
    void tell(int to) {
        if (network_->role() != NetworkRole::host || scene_.empty()) return;
        network_->send(channel, "none", to);
        for (const Landed& one : landed_[scene_]) network_->send(channel, lineOf(one), to);
    }
    void fromHost(const std::string& text) {
        auto& all = landed_[scene_];
        if (text == "none") all.clear();
        else if (const auto one = readLine(text)) all.push_back(*one);
        show();
    }
    // Forgets those that have nothing left.
    void dugUp() {
        const BlockGrid& grid = *blocks_->find(scene_);
        const auto changed = std::exchange(lookAgain_, {});
        const auto gone = std::erase_if(landed_[scene_], [&](const Landed& one) {
            const auto found = kinds_.find(one.meteor);
            if (found == kinds_.end()) return false;
            const MeteorKind& kind = found->second;
            const int wide = kind.core.empty() ? kind.crater : static_cast<int>(std::ceil(kind.size)), high = kind.core.empty() ? 0 : wide;
            const auto near = [&](const BlockPlace& at) { return std::abs(at.x - one.place.x) <= wide && std::abs(at.y - one.place.y) <= high && std::abs(at.z - one.place.z) <= wide; };
            if (std::none_of(changed.begin(), changed.end(), near)) return false;
            for (int dx = -wide; dx <= wide; ++dx) {
                for (int dy = -high; dy <= high; ++dy) {
                    for (int dz = grid.flat() ? 0 : -wide; dz <= (grid.flat() ? 0 : wide); ++dz) {
                        const BlockId block = grid.at({one.place.x + dx, one.place.y + dy, one.place.z + dz});
                        if (block == air) continue;
                        // Of what melts, all that is there counts.
                        const auto& names = kind.core.empty() ? kind.puddle : kind.core;
                        if (std::find(names.begin(), names.end(), grid.kinds().kind(block).name) != names.end() || (kind.core.empty() && !grid.kinds().kind(block).fluid.empty())) return false;
                    }
                }
            }
            return true;
        });
        if (gone > 0) show();
    }

    [[nodiscard]] const MeteorKind& named(const std::string& name) const {
        const auto found = kinds_.find(name);
        if (found == kinds_.end()) throw BlocksError("There is no [meteor " + name + "]");
        return found->second;
    }
    [[nodiscard]] bool here(const Shower& shower) const { return shower.scene.empty() || shower.scene == scene_; }
    double between(double low, double high) { return std::uniform_real_distribution<double>(low, high)(random_); }
    double waitFor(const Shower& shower) { return shower.every * between(0.5, 1.5); }
    BlockId oneOf(const std::vector<std::string>& names) {
        return *blocks_->find(scene_)->kinds().find(names[std::min(static_cast<std::size_t>(between(0, 1) * static_cast<double>(names.size())), names.size() - 1)]);
    }

    [[nodiscard]] bool free(const MeteorKind& kind, const BlockPlace& at) const { return !building_->isBuilt(scene_, at, kind.crater + spare); }

    bool dropAround(const MeteorKind& kind, const Shower& shower) {
        const Scene* scene = world_->findScene(scene_);
        const std::vector<ObjectId> all = project_ ? project_->everyone() : std::vector<ObjectId>{};
        const ObjectId player = all.empty() ? 0 : all[std::min(static_cast<std::size_t>(between(0, 1) * static_cast<double>(all.size())), all.size() - 1)];
        const BlockGrid* grid = blocks_->find(scene_);
        if (!scene || !grid || player == 0 || !scene->has(player)) return false;
        const Vec3 around = scene->placement(player).position;
        if (project_->areaAt(around).region != 0) return false; // other dimensions have none
        for (int i = 0; i < tries; ++i) {
            const double angle = between(0, 2 * 3.14159265358979), away = between(shower.nearest, shower.furthest);
            BlockPlace at = blockAt({around.x + std::cos(angle) * away, 0, grid->flat() ? 0 : around.z + std::sin(angle) * away});
            at.y = grid->landscape().surface(at.x, at.z);
            if (!free(kind, at) || grid->landscape().top(at.x, at.z) > at.y) continue; // nobody finds it below a sea
            fall(kind, at);
            return true;
        }
        return false;
    }

    void fall(const MeteorKind& kind, const BlockPlace& at) {
        const double angle = between(0, 2 * 3.14159265358979);
        const bool flat = blocks_->find(scene_)->flat();
        const Vec3 off{std::cos(angle) * fromAside, fromAbove, flat ? 0 : std::sin(angle) * fromAside};
        const double far_ = std::sqrt(geometry::dot(off, off)), wide = kind.size * 2;
        Scene& scene = *world_->findScene(scene_);
        Falling one{.meteor = kind.name, .place = at, .way = geometry::times(off, -kind.speed / far_), .left = far_ / kind.speed};
        one.object = scene.add({geometry::plus({static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z)}, off), {}});
        rendering_->setLook(scene_, one.object, {.color = kind.color, .size = {wide, wide, wide}, .glow = true});
        if (!kind.trail.empty()) effects_->attach(one.object, kind.trail);
        falling_.push_back(one);
    }

    void land(const Falling& one) {
        Scene& scene = *world_->findScene(scene_);
        if (scene.has(one.object)) scene.remove(one.object);
        const MeteorKind kind = kinds_.at(one.meteor);
        // Somebody may have built there while it fell. Then it breaks up in the air.
        const bool lands = free(kind, one.place);
        if (!kind.crash.empty()) effects_->burst(kind.crash, {static_cast<double>(one.place.x), one.place.y + (lands ? 1.0 : 20.0), static_cast<double>(one.place.z)});
        if (!lands) return;
        const int floor = dig(kind, one.place);
        lookAgain_.clear();
        auto& all = landed_[scene_];
        all.push_back({kind.name, {one.place.x, floor, one.place.z}});
        if (all.size() > mostMarks) all.erase(all.begin());
        show();
        messages_->publish(MeteorLanded{scene_, kind.name, one.place});
        if (!kind.landed.empty()) (void)commands_->run(kind.landed, {scene_, project_->player(), 0});
    }

    // Gives the height of the middle of its core.
    int dig(const MeteorKind& kind, const BlockPlace& at) {
        const BlockGrid& grid = *blocks_->find(scene_);
        const int wide = kind.crater, deepest = std::max(wide / 2, 1);
        // Below all of the ground around it, so that nothing runs out where it lands on a slope.
        int around = at.y;
        for (int dx = -wide; dx <= wide; ++dx) {
            for (int dz = grid.flat() ? 0 : -wide; dz <= (grid.flat() ? 0 : wide); ++dz) {
                if (std::hypot(dx, dz) <= wide * puddlePart + 1.5) around = std::min(around, grid.landscape().surface(at.x + dx, at.z + dz));
            }
        }
        const int floor = std::max(std::min(at.y - deepest, around - 1), grid.landscape().lowest() + 1);
        const auto set = [&](const BlockPlace& place, BlockId block) {
            if (grid.at(place) != block) blocks_->setBlock(scene_, place, block);
        };
        for (int dx = -wide; dx <= wide; ++dx) {
            for (int dz = grid.flat() ? 0 : -wide; dz <= (grid.flat() ? 0 : wide); ++dz) {
                const double away = std::hypot(dx, dz) / (wide + 0.5);
                if (away > 1) continue;
                const int x = at.x + dx, z = at.z + dz, top = grid.landscape().surface(x, z);
                // A bowl: deep in the middle and level at its edge.
                const bool lowest = std::hypot(dx, dz) <= wide * puddlePart;
                const int low = lowest ? floor : std::max(at.y - static_cast<int>(std::lround(deepest * (1 - away * away))), floor + 1);
                for (int y = top + treesUpTo; y >= low; --y) set({x, y, z}, air);
                // The lowest part is filled, so that what melts there stays in it.
                if (!kind.puddle.empty() && lowest) set({x, floor, z}, oneOf(kind.puddle));
            }
        }
        const int reach = static_cast<int>(std::ceil(kind.size));
        for (int dx = -reach; dx <= reach && !kind.core.empty(); ++dx) {
            for (int dy = -reach; dy <= reach; ++dy) {
                for (int dz = grid.flat() ? 0 : -reach; dz <= (grid.flat() ? 0 : reach); ++dz) {
                    if (std::sqrt(dx * dx + dy * dy + dz * dz) > kind.size || floor + dy <= grid.landscape().lowest()) continue;
                    set({at.x + dx, floor + dy, at.z + dz}, oneOf(kind.core));
                }
            }
        }
        return floor;
    }

    World* world_ = nullptr;
    Rendering* rendering_ = nullptr;
    Blocks* blocks_ = nullptr;
    WorldBuilding* building_ = nullptr;
    Effects* effects_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    MessageBus* messages_ = nullptr;
    Network* network_ = nullptr;
    Subscription heard_, arrived_, changed_;
    std::map<std::string, std::vector<Landed>> landed_; // by scene
    std::set<BlockPlace> lookAgain_;                    // blocks that changed
    Project* project_ = nullptr;
    std::string scene_;
    std::map<std::string, MeteorKind> kinds_;
    std::vector<Shower> showers_;
    std::vector<Falling> falling_;
    std::mt19937 random_{std::random_device{}()};
};

} // namespace

std::unique_ptr<Module> makeSky() { return std::make_unique<SkyModule>(); }

} // namespace accursed
