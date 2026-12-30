// Made by AI
#include "accursed/belts/belts.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <utility>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/machines/machines.hpp"
#include "accursed/network/network.hpp"
#include "accursed/physics/physics.hpp"
#include "accursed/processing/processing.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rotation/rotation.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double apart = 0.5;          // meters from one thing on a belt to the next
constexpr double thingSize = 0.3;
constexpr double seen = 48;            // meters from the player, for things and wires that are drawn
constexpr double looksAgain = 0.5;     // seconds between two looks at who is close and which wires there are
constexpr double wireThick = 0.07, wireSag = 0.06; // meters, and how far a wire hangs down for each meter of it
constexpr double usualTurns = 64;      // each minute, for a conveyor that goes as fast as its speed says
constexpr int wireParts = 8;
constexpr std::size_t longest = 512;   // conveyors in one belt

constexpr std::array<BlockPlace, 6> ways{BlockPlace{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
constexpr int front = 4; // where a conveyor goes, before it is turned
BlockPlace sum(const BlockPlace& a, const BlockPlace& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
Vec3 inWorld(const BlockPlace& at) { return {static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z)}; }

struct ConveyorKind {
    std::string block;
    double speed = 2;
    bool needsSignal = false;
    bool turns = false; // only runs while something turns it, and as fast as that does
    double high = 1; // meters from the bottom of the block to where things lie
};
struct Thing {
    std::string item;
    double at = 0; // meters from the start of the belt
    ObjectId shown = 0;
};
// Conveyors one after the other, from a first one that no other leads to.
struct Belt {
    std::vector<BlockPlace> places;
    std::vector<Thing> things; // the one that is furthest comes first
    [[nodiscard]] double length() const { return static_cast<double>(places.size()); }
};

class BeltsModule final : public Module, public Belts, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-belts", {0, 1}, {{"belts", {1, 0}}},
                {{"world", {1, 0}}, {"rendering", {1, 7}}, {"physics", {1, 4}}, {"blocks", {1, 3}}, {"machines", {1, 1}}, {"processing", {1, 3}}, {"rotation", {1, 0}}, {"network", {1, 3}}, {"commands", {1, 0}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        rendering_ = &kernel.get<Rendering>();
        physics_ = &kernel.get<Physics>();
        blocks_ = &kernel.get<Blocks>();
        machines_ = &kernel.get<Machines>();
        processing_ = &kernel.get<Processing>();
        rotation_ = &kernel.get<Rotation>();
        network_ = &kernel.get<Network>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        changed_ = kernel.messages().subscribe<BlockChanged>([this](const BlockChanged& change) {
            if (change.scene != scene_ || !grid_) return;
            wiresLeft_ = 0;
            const bool was = conveyors_.erase(change.place) > 0, is = kindOf_.contains(change.block);
            if (is) conveyors_.insert(change.place);
            if (was || is) known_ = false;
        });
        kernel.get<Commands>().addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (name != "things on conveyors" || kinds_.empty()) return std::nullopt;
            return std::to_string(carried());
        });
        kernel.provide<Belts>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        changed_.reset();
        kinds_.clear();
        project_ = nullptr;
        scene_.clear();
        forget();
    }

    std::size_t carried() const override {
        std::size_t all = 0;
        for (const auto& belt : belts_) all += belt.things.size();
        return all;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"conveyor"}; }

    void load(const GameData& game) override {
        std::vector<ConveyorKind> kinds;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "conveyor") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (section.name.empty()) wrong("This needs the name of a block, such as [conveyor belt]");
            if (std::any_of(kinds.begin(), kinds.end(), [&section = section](const auto& one) { return one.block == section.name; })) wrong("There is already a [conveyor " + section.name + "]");
            if (std::none_of(game.scenes.begin(), game.scenes.end(), [&section = section](const auto& one) { return one.second.landscape && one.second.landscape->kinds->find(section.name); })) wrong("There is no [block " + section.name + "]");
            Fields fields(section);
            ConveyorKind made{.block = section.name};
            made.speed = fields.number("speed", made.speed);
            made.needsSignal = fields.yes("needs signal", false);
            made.turns = fields.yes("turns", false);
            if (made.turns && std::none_of(game.others.begin(), game.others.end(), [&section = section](const OtherSection& one) { return one.section.kind == "turning" && one.section.name == section.name; })) wrong("'turns' needs a [turning " + section.name + "]");
            made.high = fields.number("high", made.high);
            fields.finish();
            if (!(made.speed > 0 && made.speed <= 20)) wrong("'speed' should be more than 0, and at most 20 meters each second");
            if (!(made.high > 0 && made.high <= 1)) wrong("'high' should be more than 0, and at most 1 meter");
            kinds.push_back(std::move(made));
        }
        kinds_ = std::move(kinds);
        colors_.clear();
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        forget();
        scene_ = scene.name;
        grid_ = blocks_->find(scene_);
        if (!grid_) return;
        for (const auto& kind : kinds_) {
            if (const auto block = grid_->kinds().find(kind.block)) kindOf_[*block] = &kind;
        }
        // One that runs with a signal can look different then.
        for (const auto& [name, section] : project.game().others) {
            if (section.kind != "machine") continue;
            const auto lit = std::find_if(section.settings.begin(), section.settings.end(), [](const auto& one) { return one.key == "lit"; });
            if (lit == section.settings.end()) continue;
            const auto plain = grid_->kinds().find(section.name), bright = grid_->kinds().find(lit->value);
            if (plain && bright && kindOf_.contains(*plain)) kindOf_[*bright] = kindOf_.at(*plain);
        }
        findConveyors();
    }
    void leave() override {
        scene_.clear();
        forget();
    }

    void save(SaveData& to) const override {
        int number = 0;
        for (const auto& belt : belts_) {
            for (const auto& thing : belt.things) {
                const auto slot = std::min(static_cast<std::size_t>(std::max(thing.at, 0.0)), belt.places.size() - 1);
                const BlockPlace& at = belt.places[slot];
                to["on conveyors"][std::to_string(++number)] = std::to_string(at.x) + " " + std::to_string(at.y) + " " + std::to_string(at.z) + " " + textOf(thing.at - static_cast<double>(slot)) + " " + thing.item;
            }
        }
    }
    void restore(const SaveData& from) override {
        dropThings();
        belts_.clear();
        if (!grid_) return;
        findConveyors();
        known_ = false;
        if (const auto group = from.find("on conveyors"); group != from.end() && !guest()) {
            for (const auto& [number, text] : group->second) {
                std::istringstream words(text);
                BlockPlace at;
                std::string part, item;
                if (words >> at.x >> at.y >> at.z >> part && std::getline(words >> std::ws, item)) loose_.push_back({at, std::clamp(numberIn(part).value_or(0), 0.0, 1.0), item});
            }
        }
    }

    void tick(double seconds) override {
        if (!project_ || project_->paused() || !grid_) return;
        if ((wiresLeft_ -= seconds) <= 0) {
            wiresLeft_ = looksAgain;
            drawWires();
        }
        if (kindOf_.empty()) return;
        carryBodies(seconds);
        if (guest() || conveyors_.empty()) return;
        if (!known_) join();
        for (auto& belt : belts_) run(belt, seconds);
    }

private:
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }

    void forget() {
        dropThings();
        if (Scene* scene = scene_.empty() ? nullptr : world_->findScene(scene_)) {
            for (const auto& [wire, id] : wires_) {
                if (scene->has(id)) scene->remove(id);
            }
        }
        wires_.clear();
        wiresLeft_ = 0;
        belts_.clear();
        loose_.clear();
        conveyors_.clear();
        kindOf_.clear();
        grid_ = nullptr;
        known_ = false;
    }
    void dropThings() {
        Scene* scene = scene_.empty() ? nullptr : world_->findScene(scene_);
        for (auto& belt : belts_) {
            for (auto& thing : belt.things) {
                if (scene && scene->has(thing.shown)) scene->remove(thing.shown);
                thing.shown = 0;
            }
        }
    }

    // ---- Which conveyors there are ----

    void findConveyors() {
        conveyors_.clear();
        for (const auto& [place, change] : grid_->changes()) {
            if (kindOf_.contains(change.block)) conveyors_.insert(place);
        }
    }
    [[nodiscard]] const ConveyorKind* kindAt(const BlockPlace& at) const {
        const auto found = kindOf_.find(grid_->at(at));
        return found == kindOf_.end() ? nullptr : found->second;
    }
    [[nodiscard]] BlockPlace wayOf(const BlockPlace& at) const { return ways[static_cast<std::size_t>(turnedSide(front, grid_->turnAt(at)))]; }
    [[nodiscard]] bool runs(const BlockPlace& at) const { return speedOf(at) > 0; }
    // Meters each second now.
    [[nodiscard]] double speedOf(const BlockPlace& at) const {
        const ConveyorKind* kind = kindAt(at);
        if (!kind || (kind->needsSignal && !machines_->on(at))) return 0;
        return kind->turns ? std::min(kind->speed * std::abs(rotation_->speedAt(at)) / usualTurns, 20.0) : kind->speed;
    }

    // Finds the belts again, after somebody built or took away a conveyor. What lies on them stays where it is.
    void join() {
        known_ = true;
        dropThings();
        for (const auto& belt : belts_) {
            for (const auto& thing : belt.things) {
                const auto slot = std::min(static_cast<std::size_t>(std::max(thing.at, 0.0)), belt.places.size() - 1);
                loose_.push_back({belt.places[slot], thing.at - static_cast<double>(slot), thing.item});
            }
        }
        belts_.clear();
        std::map<BlockPlace, std::vector<BlockPlace>> from;
        for (const auto& at : conveyors_) {
            const BlockPlace next = sum(at, wayOf(at));
            if (conveyors_.contains(next) && sum(next, wayOf(next)) != at) from[next].push_back(at);
        }
        // Straight on is the same belt. One that comes from the side is a belt of its own, which ends there.
        const auto before = [&](const BlockPlace& at) -> std::optional<BlockPlace> {
            const auto found = from.find(at);
            if (found == from.end()) return std::nullopt;
            for (const auto& one : found->second) {
                if (sum(one, wayOf(at)) == at) return one;
            }
            return found->second.front();
        };
        std::set<BlockPlace> done;
        const auto follow = [&](const BlockPlace& start) {
            Belt belt;
            for (BlockPlace at = start; belt.places.size() < longest && done.insert(at).second;) {
                belt.places.push_back(at);
                const BlockPlace next = sum(at, wayOf(at));
                if (!conveyors_.contains(next) || before(next) != at) break;
                at = next;
            }
            if (!belt.places.empty()) belts_.push_back(std::move(belt));
        };
        for (const auto& at : conveyors_) {
            if (!before(at)) follow(at);
        }
        for (const auto& at : conveyors_) follow(at); // the ones that go round in a circle
        for (const auto& loose : loose_) {
            for (auto& belt : belts_) {
                const auto slot = std::find(belt.places.begin(), belt.places.end(), loose.at);
                if (slot == belt.places.end()) continue;
                belt.things.push_back({loose.item, static_cast<double>(slot - belt.places.begin()) + loose.part});
                break;
            }
        }
        loose_.clear();
        for (auto& belt : belts_) {
            std::stable_sort(belt.things.begin(), belt.things.end(), [](const Thing& a, const Thing& b) { return a.at > b.at; });
        }
    }

    // ---- Things ----

    void run(Belt& belt, double seconds) {
        const BlockPlace last = belt.places.back(), first = belt.places.front();
        const BlockPlace end = sum(last, wayOf(last));
        double free = belt.length() + apart; // up to where the next thing can go
        for (auto thing = belt.things.begin(); thing != belt.things.end();) {
            const BlockPlace& under = belt.places[std::min(static_cast<std::size_t>(std::max(thing->at, 0.0)), belt.places.size() - 1)];
            if (runs(under)) thing->at = std::max(thing->at, std::min({thing->at + speedOf(under) * seconds, free - apart, belt.length()}));
            // In a circle, it goes on where the belt comes back to.
            if (const auto again = std::find(belt.places.begin(), belt.places.end(), end); thing->at >= belt.length() - 1e-6 && again != belt.places.end()) {
                const double at = static_cast<double>(again - belt.places.begin());
                if (std::any_of(belt.things.begin(), belt.things.end(), [&](const Thing& one) { return std::abs(one.at - at) < apart * 0.9; })) {
                    free = thing->at;
                    ++thing;
                    continue;
                }
                Thing back = *thing;
                back.at = at;
                belt.things.erase(thing);
                belt.things.insert(std::find_if(belt.things.begin(), belt.things.end(), [&](const Thing& one) { return one.at < at; }), back);
                return;
            }
            if (thing->at >= belt.length() - 1e-6 && runs(last) && handOver(end, thing->item)) {
                if (Scene& scene = *world_->findScene(scene_); scene.has(thing->shown)) scene.remove(thing->shown);
                thing = belt.things.erase(thing);
                continue;
            }
            free = thing->at;
            show(belt, *thing);
            ++thing;
        }
        // The next one, from the station at its start.
        if (!runs(first) || free < apart) return;
        const BlockPlace way = wayOf(first);
        const auto store = processing_->storeAt({first.x - way.x, first.y - way.y, first.z - way.z});
        if (!store) return;
        const std::string item = processing_->ready(*store);
        if (!item.empty() && processing_->put(*store, item, -1) == -1) belt.things.push_back({item, 0});
    }
    // At the end of a belt: into a station, or onto another belt.
    bool handOver(const BlockPlace& to, const std::string& item) {
        if (conveyors_.contains(to)) {
            for (auto& other : belts_) {
                const auto slot = std::find(other.places.begin(), other.places.end(), to);
                if (slot == other.places.end()) continue;
                const double at = static_cast<double>(slot - other.places.begin()) + 0.5;
                if (std::any_of(other.things.begin(), other.things.end(), [&](const Thing& one) { return std::abs(one.at - at) < apart * 0.9; })) return false;
                const auto after = std::find_if(other.things.begin(), other.things.end(), [&](const Thing& one) { return one.at < at; });
                other.things.insert(after, Thing{item, at});
                return true;
            }
            return false;
        }
        const auto store = processing_->storeAt(to);
        return store && processing_->bring(*store, item);
    }

    void show(const Belt& belt, Thing& thing) {
        Scene& scene = *world_->findScene(scene_);
        const std::size_t slot = std::min(static_cast<std::size_t>(std::max(thing.at, 0.0)), belt.places.size() - 1);
        const BlockPlace& at = belt.places[slot];
        const Vec3 way = inWorld(wayOf(at));
        // Around a corner it goes to the middle first, and then the new way.
        const double part = thing.at - static_cast<double>(slot) - 0.5;
        const Vec3 along = part < 0 && slot > 0 ? inWorld(wayOf(belt.places[slot - 1])) : way;
        const ConveyorKind* kind = kindAt(at);
        const Vec3 place = geometry::plus(geometry::plus(inWorld(at), {0, (kind ? kind->high : 1) + thingSize / 2, 0}), geometry::times(along, part));
        const ObjectId player = project_->player();
        const Vec3 gap = scene.has(player) ? geometry::minus(scene.placement(player).position, place) : Vec3{};
        const bool close = std::hypot(gap.x, gap.y, gap.z) < seen;
        if (thing.shown == 0 || !scene.has(thing.shown)) {
            if (!close) return;
            thing.shown = scene.add({place, {}});
            rendering_->setLook(scene_, thing.shown, Look{.color = colorOf(thing.item), .size = {thingSize, thingSize, thingSize}, .parts = {}});
        } else if (!close) {
            scene.remove(thing.shown);
            thing.shown = 0;
        } else scene.place(thing.shown, {place, {}});
    }
    // The color of its block, or always the same one of its own.
    [[nodiscard]] Color colorOf(const std::string& item) {
        const auto [found, isNew] = colors_.try_emplace(item);
        if (!isNew) return found->second;
        const auto block = grid_->kinds().find(item);
        if (block && !grid_->kinds().kind(*block).parts.empty() && !grid_->kinds().kind(*block).parts.front().skin) return found->second = grid_->kinds().kind(*block).parts.front().color;
        unsigned number = 2166136261u;
        for (const char letter : item) number = (number ^ static_cast<unsigned char>(letter)) * 16777619u;
        const auto shade = [&](int by) { return 0.35f + 0.5f * static_cast<float>(number >> by & 255u) / 255.0f; };
        return found->second = {shade(0), shade(8), shade(16)};
    }

    // ---- People and creatures ----

    void carryBodies(double seconds) {
        Scene& scene = *world_->findScene(scene_);
        const auto carry = [&](ObjectId id) {
            if (!scene.has(id) || !physics_->hasBody(scene_, id) || physics_->body(scene_, id).kind != BodyKind::moving) return;
            const Vec3 size = physics_->body(scene_, id).size;
            Placement placement = scene.placement(id);
            const double feet = placement.position.y - size.y / 2;
            const BlockPlace under = blockAt({placement.position.x, feet - 0.1, placement.position.z});
            const ConveyorKind* kind = kindAt(under);
            if (!kind || std::abs(under.y + kind->high - feet) > 0.12 || !runs(under)) return;
            const Vec3 next = geometry::plus(placement.position, geometry::times(inWorld(wayOf(under)), speedOf(under) * seconds));
            const Vec3 half{size.x / 2 - 0.02, size.y / 2 - 0.05, size.z / 2 - 0.02};
            if (physics_->solidIn(scene_, geometry::minus(next, half), geometry::plus(next, half))) return;
            placement.position = next;
            scene.place(id, placement);
        };
        carry(project_->player());
        if (guest()) return; // everybody else is moved by their own computer
        const auto players = project_->everyone();
        for (const auto& object : project_->objects()) {
            if (std::find(players.begin(), players.end(), object.id) == players.end()) carry(object.id);
        }
    }

    // ---- Wires from pole to pole ----

    void drawWires() {
        Scene& scene = *world_->findScene(scene_);
        const ObjectId player = project_->player();
        std::set<std::pair<BlockPlace, BlockPlace>> wanted;
        if (scene.has(player)) {
            const Vec3 me = scene.placement(player).position;
            const auto close = [&](const BlockPlace& at) { return std::hypot(at.x - me.x, at.y - me.y, at.z - me.z) < 2 * seen; };
            for (const auto& wire : processing_->wires()) {
                if (close(wire.first) || close(wire.second)) wanted.insert(wire);
            }
        }
        std::erase_if(wires_, [&](const auto& one) {
            if (wanted.contains(one.first)) return false;
            if (scene.has(one.second)) scene.remove(one.second);
            return true;
        });
        for (const auto& wire : wanted) {
            if (!wires_.contains(wire)) wires_[wire] = hang(scene, wire.first, wire.second);
        }
    }
    ObjectId hang(Scene& scene, const BlockPlace& a, const BlockPlace& b) {
        const Vec3 from = geometry::plus(inWorld(a), {0, 0.9, 0}), to = geometry::plus(inWorld(b), {0, 0.9, 0}), all = geometry::minus(to, from);
        const double length = std::hypot(all.x, all.y, all.z);
        Look look{.parts = {}};
        const auto at = [&](double part) {
            Vec3 place = geometry::times(all, part);
            place.y -= length * wireSag * 4 * part * (1 - part);
            return place;
        };
        for (int i = 0; i < wireParts; ++i) {
            const Vec3 one = at(static_cast<double>(i) / wireParts), two = at(static_cast<double>(i + 1) / wireParts), piece = geometry::minus(two, one);
            const double flat = std::hypot(piece.x, piece.z), degrees = 57.29577951308232;
            // Along z, then up or down, and around.
            const Turn turn{-std::atan2(piece.y, flat) * degrees, std::atan2(piece.x, piece.z) * degrees, 0};
            look.parts.push_back({.position = geometry::times(geometry::plus(one, two), 0.5), .turn = turn, .size = {wireThick, wireThick, std::hypot(flat, piece.y) + 0.02}, .color = {0.12f, 0.1f, 0.1f}});
        }
        const ObjectId id = scene.add({from, {}});
        rendering_->setLook(scene_, id, std::move(look));
        return id;
    }

    World* world_ = nullptr;
    Rendering* rendering_ = nullptr;
    Physics* physics_ = nullptr;
    Blocks* blocks_ = nullptr;
    Machines* machines_ = nullptr;
    Processing* processing_ = nullptr;
    Rotation* rotation_ = nullptr;
    Network* network_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    const BlockGrid* grid_ = nullptr;
    std::string scene_;
    std::vector<ConveyorKind> kinds_;
    std::map<BlockId, const ConveyorKind*> kindOf_;
    std::set<BlockPlace> conveyors_; // that somebody built
    std::vector<Belt> belts_;
    bool known_ = false;             // whether these are still right
    struct Loose {
        BlockPlace at;
        double part = 0;
        std::string item;
    };
    std::vector<Loose> loose_;       // things that have no belt until the next look
    std::map<std::string, Color> colors_;
    std::map<std::pair<BlockPlace, BlockPlace>, ObjectId> wires_;
    double wiresLeft_ = 0;
    Subscription changed_;
};

} // namespace

std::unique_ptr<Module> makeBelts() { return std::make_unique<BeltsModule>(); }

} // namespace accursed
