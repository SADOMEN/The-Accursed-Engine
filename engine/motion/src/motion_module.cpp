// Made by AI
#include "accursed/motion/motion.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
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
#include "accursed/project/project.hpp"
#include "accursed/rotation/rotation.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double usualTurns = 64;      // each minute, for a piston that is as fast as its speed says
constexpr double staysFor = 0.1;       // seconds that the moving picture stays after the blocks are back, so that nothing blinks
constexpr double standsOn = 0.12;      // meters above a block that still count as standing on it
constexpr double guestsReach = 12;     // meters to a carriage that a guest sends off
constexpr double triesAgain = 1;       // seconds until a piston with too much in front of it tries again
constexpr int startsPerFrame = 24;     // pistons that get a turn in each frame
constexpr std::size_t mostMoving = 200; // groups at the same time. The others wait
const std::string channel = "motion";

constexpr std::array<BlockPlace, 6> ways{BlockPlace{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
constexpr int front = 4; // where a piston pushes, before it is turned
BlockPlace sum(const BlockPlace& a, const BlockPlace& b, int times = 1) { return {a.x + b.x * times, a.y + b.y * times, a.z + b.z * times}; }
BlockPlace less(const BlockPlace& a, const BlockPlace& b) { return sum(a, b, -1); }
Vec3 inWorld(const BlockPlace& at) { return {static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z)}; }

struct PistonKind {
    std::string block, arm;
    int pushes = 12;
    bool pulls = false;
    double speed = 6;
    bool turns = false; // only moves while something turns it
    std::string file;
    int line = 0;
};
struct CarriageKind {
    std::string block, track, glue;
    double speed = 4, waits = 2; // meters each second, and seconds at the end before a signal sends it back
    int most = 300;              // blocks that it takes along
    std::string file;
    int line = 0;
};

struct Piece {
    BlockPlace at; // compared with where the group is
    BlockId block = air;
    BlockTurn turn;
};
struct Group {
    BlockPlace at, step;         // where it is, and the way that it goes now
    double part = 0, speed = 4;  // of that step, from 0 to 1
    std::vector<Piece> pieces;
    std::optional<BlockPlace> piston;     // that moves it
    std::size_t drops = 0;                // of the first pieces that are gone when it stops, such as the arm that goes back in
    const CarriageKind* carriage = nullptr;
    BlockPlace track, before;             // the part of the track it is at, and the one it comes from
    bool done = false;                    // only its picture is left
    double left = 0;                      // seconds of that
    struct Shown {
        ObjectId id = 0;
        Vec3 from; // compared with where the group is
    };
    std::vector<Shown> looks, bodies;
    std::vector<std::pair<Vec3, Vec3>> boxes; // the middle and size of each body
    Vec3 low, high;
};

// Only what is put into it.
class Nothing final : public Landscape {
public:
    int surface(int, int) const override { return -1000; }
    void column(int, int, int, std::span<BlockId, chunkSize>) const override {}
    int lowest() const override { return -1000; }
    int highest() const override { return -1000; }
};

class MotionModule final : public Module, public Motion, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-motion", {0, 1}, {{"motion", {1, 0}}},
                {{"world", {1, 0}}, {"rendering", {1, 7}}, {"physics", {1, 4}}, {"blocks", {1, 4}}, {"machines", {1, 1}}, {"rotation", {1, 0}}, {"network", {1, 3}}, {"commands", {1, 1}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        rendering_ = &kernel.get<Rendering>();
        physics_ = &kernel.get<Physics>();
        blocks_ = &kernel.get<Blocks>();
        machines_ = &kernel.get<Machines>();
        rotation_ = &kernel.get<Rotation>();
        spun_ = kernel.messages().subscribe<SpeedChanged>([this](const SpeedChanged& message) {
            if (grid_ && !guest() && pistonOf_.contains(grid_->at(message.place))) look(message.place);
        });
        network_ = &kernel.get<Network>();
        commands_ = &kernel.get<Commands>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        turned_ = kernel.messages().subscribe<MachineTurned>([this](const MachineTurned& message) {
            if (message.scene != scene_ || !grid_ || guest()) return;
            const BlockId block = grid_->at(message.place);
            if (pistonOf_.contains(block)) look(message.place);
            else if (carriageOf_.contains(block) && message.on) departs_[message.place] = carriageOf_.at(block)->waits;
            else departs_.erase(message.place);
        });
        // A piston that could not push may be able to now, and one that was built with a signal starts.
        changed_ = kernel.messages().subscribe<BlockChanged>([this](const BlockChanged& change) {
            if (change.scene != scene_ || !grid_ || guest() || setting_) return;
            if (pistonOf_.contains(change.block)) look(change.place);
        });
        heard_ = kernel.messages().subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel != channel || !grid_) return;
            if (guest()) fromHost(message.text);
            else if (network_->role() == NetworkRole::host) fromGuest(message);
        });
        commands_->add({"go", "go: sends the carriage that is used to the other end of its track. Add 'at <x>, <y>, <z>' for another one", [this](const std::string& rest, const Doer& doer) {
            const auto place = rest.empty() ? (doer.at ? std::optional(blockAt(*doer.at)) : std::nullopt) : std::optional(placeIn(rest));
            if (!place) throw CommandError("Say which one, such as: go at 4, 0, 2");
            if (guest()) network_->send(channel, "please " + std::to_string(place->x) + " " + std::to_string(place->y) + " " + std::to_string(place->z));
            else if (!go(*place)) throw CommandError("There is no carriage there that can go");
        }, [](const std::string& rest) {
            if (!rest.empty()) (void)placeIn(rest);
        }});
        kernel.provide<Motion>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        turned_.reset();
        spun_.reset();
        changed_.reset();
        heard_.reset();
        pistons_.clear();
        carriages_.clear();
        project_ = nullptr;
        scene_.clear();
        forget();
    }

    // ---- The contract ----

    std::size_t moving() const override {
        return static_cast<std::size_t>(std::count_if(groups_.begin(), groups_.end(), [](const auto& one) { return !one.second.done; }));
    }
    bool go(const BlockPlace& at) override {
        if (!grid_ || guest()) return false;
        const auto kind = carriageOf_.find(grid_->at(at));
        if (kind == carriageOf_.end() || moving() >= mostMoving) return false;
        // The track that it touches. One that it stands on comes before one next to it.
        for (const int side : {2, 3, 0, 1, 4, 5}) {
            const BlockPlace track = sum(at, ways[static_cast<std::size_t>(side)]);
            if (!isTrack(*kind->second, track)) continue;
            // At one end there is only one way to go. In the middle, it goes on the way that is free.
            for (const auto& way : ways) {
                if (isTrack(*kind->second, sum(track, way)) && depart(at, *kind->second, track, less(track, way), way)) return true;
            }
        }
        return false;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"piston", "carriage"}; }

    void load(const GameData& game) override {
        std::vector<PistonKind> pistons;
        std::vector<CarriageKind> carriages;
        std::set<std::string> known;
        for (const auto& [scene, section] : game.others) {
            const bool piston = section.kind == "piston";
            if (!piston && section.kind != "carriage") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            const auto needed = [&](const std::string& block) {
                if (std::none_of(game.scenes.begin(), game.scenes.end(), [&](const auto& one) { return one.second.landscape && one.second.landscape->kinds->find(block); })) wrong("There is no [block " + block + "]");
            };
            if (section.name.empty()) wrong("This needs the name of a block, such as [" + section.kind + " " + (piston ? "piston" : "lift") + "]");
            if (!known.insert(section.name).second) wrong("There is already a [piston] or [carriage] with this name");
            Fields fields(section);
            const auto within = [&](const std::string& key, double usual, double low, double high) {
                const double number = fields.number(key, usual);
                if (!(number >= low && number <= high)) wrong("'" + key + "' should be from " + textOf(low) + " to " + textOf(high));
                return number;
            };
            needed(section.name);
            if (piston) {
                PistonKind made{.block = section.name, .arm = fields.text("arm", ""), .file = section.file, .line = section.line};
                made.pushes = static_cast<int>(within("pushes", made.pushes, 0, 200));
                made.pulls = fields.yes("pulls", false);
                made.turns = fields.yes("turns", false);
                if (made.turns && std::none_of(game.others.begin(), game.others.end(), [&section = section](const OtherSection& one) { return one.section.kind == "turning" && one.section.name == section.name; })) wrong("'turns' needs a [turning " + section.name + "]");
                made.speed = within("speed", made.speed, 0.5, 40);
                if (made.arm.empty()) wrong("This needs an 'arm', the block that comes out of it");
                needed(made.arm);
                pistons.push_back(std::move(made));
            } else {
                CarriageKind made{.block = section.name, .track = fields.text("track", ""), .glue = fields.text("glue", ""), .file = section.file, .line = section.line};
                made.speed = within("speed", made.speed, 0.2, 20);
                made.waits = within("waits", made.waits, 0, 3600);
                made.most = static_cast<int>(within("most", made.most, 1, 2000));
                if (made.track.empty()) wrong("This needs a 'track', the block that it goes along");
                needed(made.track);
                if (!made.glue.empty()) needed(made.glue);
                carriages.push_back(std::move(made));
            }
            fields.finish();
        }
        // Chests and other stations would lose what is in them, so they stay where they are.
        stays_.clear();
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "station") continue;
            const auto block = std::find_if(section.settings.begin(), section.settings.end(), [](const auto& one) { return one.key == "block"; });
            stays_.insert(block == section.settings.end() ? section.name : block->value);
        }
        pistons_ = std::move(pistons);
        carriages_ = std::move(carriages);
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        forget();
        scene_ = scene.name;
        grid_ = pistons_.empty() && carriages_.empty() ? nullptr : blocks_->find(scene_);
        if (!grid_) return;
        for (const auto& kind : pistons_) {
            if (const auto block = grid_->kinds().find(kind.block)) pistonOf_[*block] = &kind;
            if (const auto arm = grid_->kinds().find(kind.arm)) arms_.insert(*arm);
        }
        for (const auto& kind : carriages_) {
            if (const auto block = grid_->kinds().find(kind.block)) carriageOf_[*block] = &kind;
        }
        // A part with a signal can look different, and is still the same.
        for (const auto& [scene_name, section] : project.game().others) {
            if (section.kind != "machine") continue;
            const auto lit = std::find_if(section.settings.begin(), section.settings.end(), [](const auto& one) { return one.key == "lit"; });
            if (lit == section.settings.end()) continue;
            const auto plain = grid_->kinds().find(section.name), bright = grid_->kinds().find(lit->value);
            if (!plain || !bright) continue;
            if (const auto piston = pistonOf_.find(*plain); piston != pistonOf_.end()) pistonOf_[*bright] = piston->second;
            if (const auto carriage = carriageOf_.find(*plain); carriage != carriageOf_.end()) carriageOf_[*bright] = carriage->second;
        }
        for (const auto& name : stays_) {
            if (const auto block = grid_->kinds().find(name)) staysPut_.insert(*block);
        }
    }
    void leave() override {
        scene_.clear();
        forget();
    }

    // What moves is saved as it is in this step. After opening the game it is set down, and carriages go on.
    void save(SaveData& to) const override {
        int number = 0;
        for (const auto& [id, group] : groups_) {
            if (group.done) continue;
            const BlockPlace at = group.piston ? sum(group.at, group.step) : group.at;
            std::string text;
            const auto add = [&](const BlockPlace& place) { text += std::to_string(place.x) + " " + std::to_string(place.y) + " " + std::to_string(place.z) + " "; };
            add(at);
            add(group.track);
            add(group.before);
            add(group.step);
            text += group.carriage ? "1" : "0";
            for (std::size_t i = group.drops; i < group.pieces.size(); ++i) {
                const Piece& piece = group.pieces[i];
                text += ";";
                add(piece.at);
                text += std::to_string(piece.turn.number) + " " + grid_->kinds().kind(piece.block).name;
            }
            to["moving blocks"][std::to_string(++number)] = text;
        }
        for (const auto& [at, left] : departs_) to["carriages waiting"][std::to_string(at.x) + " " + std::to_string(at.y) + " " + std::to_string(at.z)] = textOf(left);
    }
    void restore(const SaveData& from) override {
        clear();
        if (!grid_ || guest()) return;
        if (const auto group = from.find("moving blocks"); group != from.end()) {
            for (const auto& [number, text] : group->second) {
                std::istringstream all(text);
                std::string first;
                std::getline(all, first, ';');
                std::istringstream places(first);
                BlockPlace at, track, before, step;
                int carriage = 0;
                bool good = true;
                for (auto* place : {&at, &track, &before, &step}) good = good && static_cast<bool>(places >> place->x >> place->y >> place->z);
                if (!good || !(places >> carriage)) continue;
                for (std::string one; std::getline(all, one, ';');) {
                    std::istringstream words(one);
                    BlockPlace piece;
                    int turn = 0;
                    std::string name;
                    if (!(words >> piece.x >> piece.y >> piece.z >> turn) || !std::getline(words >> std::ws, name) || turn < 0 || turn >= BlockTurn::ways) continue;
                    if (const auto block = grid_->kinds().find(name)) set(sum(at, piece), *block, {static_cast<std::uint8_t>(turn)});
                }
                if (carriage == 0) continue;
                if (const auto kind = carriageOf_.find(grid_->at(at)); kind != carriageOf_.end()) (void)depart(at, *kind->second, track, before, step);
            }
        }
        if (const auto waiting = from.find("carriages waiting"); waiting != from.end()) {
            for (const auto& [place, left] : waiting->second) {
                std::istringstream words(place);
                BlockPlace at;
                if (words >> at.x >> at.y >> at.z) departs_[at] = numberIn(left).value_or(0);
            }
        }
    }

    void tick(double seconds) override {
        if (!project_ || project_->paused() || !grid_) return;
        if (!guest()) {
            for (int i = 0; i < startsPerFrame && !look_.empty(); ++i) {
                const BlockPlace at = look_.front();
                look_.pop_front();
                waits_.erase(at);
                reconcile(at);
            }
            if ((untilStuck_ -= seconds) <= 0) {
                untilStuck_ = triesAgain;
                for (const auto& at : stuck_) look(at);
            }
            std::vector<BlockPlace> now;
            for (auto& [at, left] : departs_) {
                if ((left -= seconds) <= 0) now.push_back(at);
            }
            for (const auto& at : now) {
                departs_.erase(at);
                (void)go(at);
            }
        }
        std::vector<int> gone;
        for (auto& [id, group] : groups_) {
            if (group.done) {
                if ((group.left -= seconds) <= 0) gone.push_back(id);
                continue;
            }
            advance(id, group, seconds);
        }
        for (const int id : gone) {
            takeAway(groups_.at(id));
            groups_.erase(id);
        }
    }

private:
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }

    static BlockPlace placeIn(const std::string& text) {
        const Section section{.settings = {{"at", trimmed(text.starts_with("at ") ? text.substr(3) : text), "", 0}}};
        try {
            return blockAt(Fields(section).vector("at", {}));
        } catch (const ProjectError&) {
            throw CommandError("'" + trimmed(text) + "' should be a place, such as at 4, 0, 2");
        }
    }

    void forget() {
        clear();
        grid_ = nullptr;
        pistonOf_.clear();
        carriageOf_.clear();
        arms_.clear();
        staysPut_.clear();
    }
    void clear() {
        for (auto& [id, group] : groups_) takeAway(group);
        groups_.clear();
        look_.clear();
        waits_.clear();
        departs_.clear();
        stuck_.clear();
    }

    void set(const BlockPlace& at, BlockId block, BlockTurn turn = {}) {
        setting_ = true;
        blocks_->setBlock(scene_, at, block, turn);
        setting_ = false;
    }

    // ---- Which blocks ----

    // Nothing is there, or only something that gives way, such as grass or water.
    [[nodiscard]] bool isFree(const BlockPlace& at) const {
        const BlockId block = grid_->at(at);
        return block == air || (!grid_->kinds().kind(block).solid && !grid_->changes().contains(at)) || !grid_->kinds().kind(block).fluid.empty();
    }
    [[nodiscard]] bool canMove(const BlockPlace& at) const {
        const BlockId block = grid_->at(at);
        if (staysPut_.contains(block) || arms_.contains(block) || at.y <= grid_->landscape().lowest() + 1) return false;
        // One that is out holds on to its arm.
        if (const auto piston = pistonOf_.find(block); piston != pistonOf_.end()) return !isOut(at);
        return true;
    }
    [[nodiscard]] BlockPlace frontOf(const BlockPlace& at) const { return ways[static_cast<std::size_t>(turnedSide(front, grid_->turnAt(at)))]; }
    [[nodiscard]] bool isOut(const BlockPlace& at) const {
        const BlockPlace next = sum(at, frontOf(at));
        return arms_.contains(grid_->at(next)) && frontOf(next) == frontOf(at);
    }
    [[nodiscard]] bool isTrack(const CarriageKind& kind, const BlockPlace& at) const {
        const BlockId block = grid_->at(at);
        return block != air && grid_->kinds().kind(block).name == kind.track;
    }

    // ---- Pistons ----

    void look(const BlockPlace& at) {
        if (waits_.insert(at).second) look_.push_back(at);
    }
    // Its arm should be out with a signal, and in without.
    void reconcile(const BlockPlace& at) {
        const auto found = pistonOf_.find(grid_->at(at));
        if (found == pistonOf_.end()) return;
        const PistonKind& kind = *found->second;
        if (moving() >= mostMoving || std::any_of(groups_.begin(), groups_.end(), [&](const auto& one) { return !one.second.done && one.second.piston == at; })) return look(at);
        stuck_.erase(at);
        const bool wanted = machines_->on(at), out = isOut(at);
        if (wanted == out) return;
        const double turning = kind.turns ? std::abs(rotation_->speedAt(at)) / usualTurns : 1;
        if (turning <= 0) return; // it looks again when it turns
        const BlockPlace way = frontOf(at), next = sum(at, way);
        const BlockTurn turn = grid_->turnAt(at);
        Group group{.at = at, .step = way, .speed = std::clamp(kind.speed * turning, 0.2, 40.0), .piston = at};
        if (wanted) {
            std::vector<BlockPlace> pushed;
            for (BlockPlace place = next; !isFree(place); place = sum(place, way)) {
                if (static_cast<int>(pushed.size()) >= kind.pushes || !canMove(place)) { // too much for it
                    stuck_.insert(at);
                    return;
                }
                pushed.push_back(place);
            }
            group.pieces.push_back({{}, *grid_->kinds().find(kind.arm), turn});
            for (const auto& place : pushed) group.pieces.push_back({less(place, at), grid_->at(place), grid_->turnAt(place)});
            for (auto place = pushed.rbegin(); place != pushed.rend(); ++place) set(*place, air);
        } else {
            group.at = next;
            group.step = {-way.x, -way.y, -way.z};
            group.pieces.push_back({{}, grid_->at(next), grid_->turnAt(next)});
            group.drops = 1;
            const BlockPlace held = sum(next, way);
            const bool takes = kind.pulls && !isFree(held) && canMove(held);
            if (takes) group.pieces.push_back({way, grid_->at(held), grid_->turnAt(held)});
            set(next, air);
            if (takes) set(held, air);
        }
        begin(std::move(group));
    }

    // ---- Carriages ----

    // Everything that somebody built and that is glued to it. Blocks hold on to glue, and glue to more glue.
    [[nodiscard]] std::optional<std::vector<BlockPlace>> partsOf(const BlockPlace& carriage, const CarriageKind& kind) const {
        std::vector<BlockPlace> all{carriage};
        std::set<BlockPlace> seen{carriage};
        for (std::size_t i = 0; i < all.size(); ++i) {
            const BlockPlace at = all[i];
            const auto isGlue = [&](BlockId block) { return !kind.glue.empty() && grid_->kinds().kind(block).name == kind.glue; };
            // The carriage itself only holds on to glue, so that a lever next to it stays where it is.
            if (i > 0 && !isGlue(grid_->at(at))) continue;
            for (const auto& way : ways) {
                const BlockPlace next = sum(at, way);
                const auto change = grid_->changes().find(next);
                if (change == grid_->changes().end() || change->second.block == air || seen.contains(next)) continue;
                if (i == 0 && !isGlue(change->second.block)) continue;
                if (isTrack(kind, next) || !canMove(next) || !grid_->kinds().kind(change->second.block).fluid.empty() || carriageOf_.contains(change->second.block)) continue;
                if (static_cast<int>(all.size()) >= kind.most) return std::nullopt;
                seen.insert(next);
                all.push_back(next);
            }
        }
        return all;
    }

    bool depart(const BlockPlace& at, const CarriageKind& kind, const BlockPlace& track, const BlockPlace& before, const BlockPlace& way) {
        if (!isTrack(kind, sum(track, way))) return false;
        const auto parts = partsOf(at, kind);
        if (!parts) return false;
        const std::set<BlockPlace> own(parts->begin(), parts->end());
        for (const auto& part : *parts) {
            const BlockPlace next = sum(part, way);
            if (!own.contains(next) && !isFree(next)) return false;
        }
        Group group{.at = at, .step = way, .speed = kind.speed, .carriage = &kind, .track = track, .before = before};
        for (const auto& part : *parts) group.pieces.push_back({less(part, at), grid_->at(part), grid_->turnAt(part)});
        // What hangs on others goes first, so that nothing falls off.
        for (auto part = parts->rbegin(); part != parts->rend(); ++part) set(*part, air);
        departs_.erase(at);
        begin(std::move(group));
        return true;
    }
    // The way on from here, straight ahead when there is a choice.
    [[nodiscard]] std::optional<BlockPlace> onwards(const Group& group) const {
        std::vector<BlockPlace> tries{group.step};
        tries.insert(tries.end(), ways.begin(), ways.end());
        for (const auto& way : tries) {
            const BlockPlace next = sum(group.track, way);
            if (next == group.before || !isTrack(*group.carriage, next)) continue;
            const bool room = std::all_of(group.pieces.begin(), group.pieces.end(), [&](const Piece& piece) { return isFree(sum(sum(group.at, piece.at), way)); });
            return room ? std::optional(way) : std::nullopt;
        }
        return std::nullopt;
    }

    // ---- Moving ----

    void begin(Group group) {
        const int id = ++last_;
        shape(group);
        if (!guest()) tell(id, group);
        groups_.emplace(id, std::move(group));
    }

    // The picture and the solid boxes of a group.
    void shape(Group& group) {
        Scene& scene = *world_->findScene(scene_);
        BlockGrid own(std::shared_ptr<const BlockKinds>(std::shared_ptr<const BlockKinds>{}, &grid_->kinds()), std::make_shared<Nothing>(), grid_->flat());
        std::set<BlockPlace> chunks, solid;
        for (const auto& piece : group.pieces) {
            own.set(piece.at, piece.block, piece.turn);
            chunks.insert(BlockGrid::chunkOf(piece.at));
            if (grid_->kinds().kind(piece.block).solid) solid.insert(piece.at);
        }
        constexpr double wide = chunkSize;
        for (const auto& chunk : chunks) {
            const auto shape = own.chunkShape(chunk, grid_->flat());
            Look look{.layer = -1, .parts = {}};
            for (const auto& mesh : {shape.solid, shape.clear}) {
                if (mesh) look.parts.push_back({.size = {wide, wide, wide}, .color = {1, 1, 1}, .mesh = mesh, .skin = grid_->kinds().picture()});
            }
            if (look.parts.empty()) continue;
            const Vec3 from = own.chunkMiddle(chunk);
            const ObjectId id = scene.add({geometry::plus(inWorld(group.at), from), {}});
            rendering_->setLook(scene_, id, std::move(look));
            if (grid_->kinds().anyLight()) rendering_->setLights(scene_, id, own.chunkLights(chunk));
            group.looks.push_back({id, from});
        }
        // Rows of blocks are one box, and rows next to each other as well when they are as long.
        while (!solid.empty()) {
            const BlockPlace first = *solid.begin();
            int x = 1, z = 1;
            while (solid.contains({first.x + x, first.y, first.z})) ++x;
            const auto row = [&](int dz) {
                for (int dx = 0; dx < x; ++dx) {
                    if (!solid.contains({first.x + dx, first.y, first.z + dz})) return false;
                }
                return true;
            };
            while (row(z)) ++z;
            for (int dx = 0; dx < x; ++dx) {
                for (int dz = 0; dz < z; ++dz) solid.erase({first.x + dx, first.y, first.z + dz});
            }
            const Vec3 middle{first.x + (x - 1) / 2.0, first.y + 0.5, first.z + (z - 1) / 2.0}, size{static_cast<double>(x), 1, static_cast<double>(z)};
            const ObjectId id = scene.add({geometry::plus(inWorld(group.at), middle), {}});
            physics_->setBody(scene_, id, {.kind = BodyKind::still, .size = size});
            group.bodies.push_back({id, middle});
            group.boxes.emplace_back(middle, size);
        }
        for (std::size_t i = 0; i < group.pieces.size(); ++i) {
            const Vec3 at = inWorld(group.pieces[i].at);
            const Vec3 low{at.x - 0.5, at.y, at.z - 0.5}, high{at.x + 0.5, at.y + 1, at.z + 0.5};
            group.low = i == 0 ? low : Vec3{std::min(group.low.x, low.x), std::min(group.low.y, low.y), std::min(group.low.z, low.z)};
            group.high = i == 0 ? high : Vec3{std::max(group.high.x, high.x), std::max(group.high.y, high.y), std::max(group.high.z, high.z)};
        }
    }
    void takeAway(const Group& group) {
        Scene* scene = world_->findScene(scene_);
        for (const auto* all : {&group.looks, &group.bodies}) {
            for (const auto& one : *all) {
                if (scene && scene->has(one.id)) scene->remove(one.id);
            }
        }
    }
    [[nodiscard]] static Vec3 placeOf(const Group& group) { return geometry::plus(inWorld(group.at), geometry::times(inWorld(group.step), group.part)); }

    void advance(int id, Group& group, double seconds) {
        if (group.step == BlockPlace{}) return; // a guest waits for the host
        const Vec3 before = placeOf(group);
        group.part += seconds * group.speed;
        bool stops = false;
        // One step at a time, also after a long frame.
        while (group.part >= 1 && !stops) {
            group.part -= 1;
            group.at = sum(group.at, group.step);
            stops = true;
            if (guest()) {
                // The host says where it goes on. Until then it stands at the end of this step.
                group.step = {};
                group.part = 0;
                if (!group.carriage && !coming_[id].empty()) {
                    group.step = coming_[id].front();
                    coming_[id].pop_front();
                    stops = false;
                }
                break;
            }
            if (!group.carriage) break;
            const BlockPlace old = group.track;
            group.track = sum(group.track, group.step);
            group.before = old;
            if (const auto way = onwards(group)) {
                group.step = *way;
                stops = false;
                network_->role() == NetworkRole::host ? network_->send(channel, "step " + std::to_string(id) + " " + std::to_string(way->x) + " " + std::to_string(way->y) + " " + std::to_string(way->z)) : void();
            }
        }
        if (stops) group.part = 0;
        move(group, geometry::minus(placeOf(group), before));
        if (stops && !guest()) land(id, group);
    }

    // Moves the picture and the boxes, and everybody who stands on them or is in their way.
    void move(Group& group, const Vec3& by) {
        Scene& scene = *world_->findScene(scene_);
        const Vec3 now = placeOf(group), was = geometry::minus(now, by);
        std::vector<ObjectId> riders;
        const Vec3 room{0.6, 0.6, 0.6};
        for (const ObjectId id : physics_->bodiesIn(scene_, geometry::minus(geometry::plus(was, group.low), room), geometry::plus(geometry::plus(was, group.high), room))) {
            if (physics_->body(scene_, id).kind != BodyKind::moving || !isOurs(id)) continue;
            riders.push_back(id);
        }
        std::set<ObjectId> taken;
        for (const ObjectId id : riders) {
            if (on(group, was, id)) {
                taken.insert(id);
                shift(id, by);
            }
        }
        for (const auto* all : {&group.looks, &group.bodies}) {
            for (const auto& one : *all) {
                if (scene.has(one.id)) scene.place(one.id, {geometry::plus(now, one.from), {}});
            }
        }
        for (const ObjectId id : riders) {
            if (!taken.contains(id) && inside(group, now, id)) shift(id, by);
        }
    }
    // Every computer moves its own player, and the host everything else.
    [[nodiscard]] bool isOurs(ObjectId id) const {
        if (id == project_->player()) return true;
        if (guest()) return false;
        const auto players = project_->everyone();
        return std::find(players.begin(), players.end(), id) == players.end();
    }
    [[nodiscard]] bool across(const Vec3& a, const Vec3& aSize, const Vec3& b, const Vec3& bSize) const {
        return std::abs(a.x - b.x) < (aSize.x + bSize.x) / 2 - 0.01 && (grid_->flat() || std::abs(a.z - b.z) < (aSize.z + bSize.z) / 2 - 0.01);
    }
    [[nodiscard]] bool on(const Group& group, const Vec3& place, ObjectId id) const {
        const Vec3 at = world_->findScene(scene_)->placement(id).position, size = physics_->body(scene_, id).size;
        return std::any_of(group.boxes.begin(), group.boxes.end(), [&](const auto& box) {
            const Vec3 middle = geometry::plus(place, box.first);
            return across(at, size, middle, box.second) && std::abs(at.y - size.y / 2 - (middle.y + box.second.y / 2)) < standsOn;
        });
    }
    [[nodiscard]] bool inside(const Group& group, const Vec3& place, ObjectId id) const {
        const Vec3 at = world_->findScene(scene_)->placement(id).position, size = physics_->body(scene_, id).size;
        return std::any_of(group.boxes.begin(), group.boxes.end(), [&](const auto& box) {
            const Vec3 middle = geometry::plus(place, box.first);
            return across(at, size, middle, box.second) && std::abs(at.y - middle.y) < (size.y + box.second.y) / 2 - 0.01;
        });
    }
    // Not into a wall.
    void shift(ObjectId id, const Vec3& by) {
        Scene& scene = *world_->findScene(scene_);
        Placement placement = scene.placement(id);
        const Vec3 half = geometry::times(physics_->body(scene_, id).size, 0.5), next = geometry::plus(placement.position, by), edge{0.02, 0.05, 0.02};
        const Vec3 low = geometry::plus(geometry::minus(next, half), edge), high = geometry::minus(geometry::plus(next, half), edge);
        if (terrainIn(low, high)) return;
        placement.position = next;
        scene.place(id, placement);
    }
    // Blocks of the world, which the moving ones do not belong to.
    [[nodiscard]] bool terrainIn(const Vec3& low, const Vec3& high) const {
        const BlockPlace from = blockAt(low), to = blockAt(high);
        for (int x = from.x; x <= to.x; ++x) {
            for (int y = from.y; y <= to.y; ++y) {
                for (int z = from.z; z <= to.z; ++z) {
                    const BlockId block = grid_->at({x, y, z});
                    if (block != air && grid_->kinds().fills(block, 3) && grid_->kinds().kind(block).solid) return true;
                }
            }
        }
        return false;
    }

    // They are blocks again.
    void land(int id, Group& group) {
        group.done = true;
        group.left = staysFor;
        Scene& scene = *world_->findScene(scene_);
        for (const auto& one : group.bodies) {
            if (scene.has(one.id)) scene.remove(one.id);
        }
        group.bodies.clear();
        for (std::size_t i = group.drops; i < group.pieces.size(); ++i) set(sum(group.at, group.pieces[i].at), group.pieces[i].block, group.pieces[i].turn);
        if (network_->role() == NetworkRole::host) network_->send(channel, "stop " + std::to_string(id));
        if (group.piston) look(*group.piston); // the signal can be another one by now
        for (std::size_t i = group.drops; i < group.pieces.size(); ++i) {
            if (pistonOf_.contains(group.pieces[i].block)) look(sum(group.at, group.pieces[i].at));
        }
    }

    // ---- For guests ----

    void tell(int id, const Group& group) {
        if (network_->role() != NetworkRole::host) return;
        std::string text = "go " + std::to_string(id) + " " + textOf(group.speed);
        const auto add = [&](const BlockPlace& place) { text += " " + std::to_string(place.x) + " " + std::to_string(place.y) + " " + std::to_string(place.z); };
        add(group.at);
        add(group.step);
        for (const auto& piece : group.pieces) {
            text += ";" + std::to_string(piece.turn.number);
            add(piece.at);
            text += " " + grid_->kinds().kind(piece.block).name;
        }
        network_->send(channel, text);
    }
    void fromGuest(const ChannelHeard& message) {
        std::istringstream words(message.text);
        std::string what;
        BlockPlace at;
        const Scene& scene = *world_->findScene(scene_);
        const ObjectId figure = network_->figure(message.from);
        if (!(words >> what >> at.x >> at.y >> at.z) || what != "please" || figure == 0 || !scene.has(figure)) return;
        const Vec3 far_ = geometry::minus(scene.placement(figure).position, inWorld(at));
        if (std::hypot(far_.x, far_.y, far_.z) <= guestsReach) departs_[at] = 0; // in the next frame, so that every guest hears what changes
    }
    void fromHost(const std::string& text) {
        std::istringstream all(text);
        std::string first, what;
        std::getline(all, first, ';');
        std::istringstream words(first);
        int id = 0;
        if (!(words >> what >> id)) return;
        const auto step = [](const BlockPlace& way) { return std::abs(way.x) + std::abs(way.y) + std::abs(way.z) == 1; };
        const auto known = groups_.find(id);
        if (what == "stop") {
            const auto rest = std::exchange(coming_[id], {});
            coming_.erase(id);
            if (known == groups_.end() || known->second.done) return;
            Group& group = known->second;
            // It can be a little behind the host, so it goes the rest of the way first.
            const Vec3 before = placeOf(group);
            group.at = sum(group.at, group.step);
            for (const auto& way : rest) group.at = sum(group.at, way);
            group.step = {};
            group.part = 0;
            move(group, geometry::minus(placeOf(group), before));
            group.done = true;
            group.left = staysFor;
            for (const auto& one : group.bodies) {
                if (world_->findScene(scene_)->has(one.id)) world_->findScene(scene_)->remove(one.id);
            }
            group.bodies.clear();
        } else if (what == "step") {
            BlockPlace way;
            if (!(words >> way.x >> way.y >> way.z) || !step(way) || known == groups_.end()) return;
            if (known->second.step == BlockPlace{}) known->second.step = way;
            else coming_[id].push_back(way);
        } else if (what == "go" && known == groups_.end() && groups_.size() < 2 * mostMoving) {
            Group group;
            if (!(words >> group.speed >> group.at.x >> group.at.y >> group.at.z >> group.step.x >> group.step.y >> group.step.z) || !step(group.step) || !(group.speed > 0 && group.speed <= 40)) return;
            for (std::string one; std::getline(all, one, ';') && group.pieces.size() < 2100;) {
                std::istringstream piece(one);
                Piece made;
                int turn = 0;
                std::string name;
                if (!(piece >> turn >> made.at.x >> made.at.y >> made.at.z) || !std::getline(piece >> std::ws, name) || turn < 0 || turn >= BlockTurn::ways) continue;
                if (std::max({std::abs(made.at.x), std::abs(made.at.y), std::abs(made.at.z)}) > 2100) continue;
                const auto block = grid_->kinds().find(name);
                if (!block) continue;
                made.block = *block;
                made.turn = {static_cast<std::uint8_t>(turn)};
                group.pieces.push_back(made);
            }
            if (group.pieces.empty()) return;
            shape(group);
            groups_.emplace(id, std::move(group));
        }
    }

    World* world_ = nullptr;
    Rendering* rendering_ = nullptr;
    Physics* physics_ = nullptr;
    Blocks* blocks_ = nullptr;
    Machines* machines_ = nullptr;
    Rotation* rotation_ = nullptr;
    Network* network_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    const BlockGrid* grid_ = nullptr; // of the current scene, when there is anything here that moves
    std::string scene_;
    std::vector<PistonKind> pistons_;
    std::vector<CarriageKind> carriages_;
    std::set<std::string> stays_; // blocks of stations
    std::map<BlockId, const PistonKind*> pistonOf_;
    std::map<BlockId, const CarriageKind*> carriageOf_;
    std::set<BlockId> arms_, staysPut_;

    std::map<int, Group> groups_;
    int last_ = 0;
    std::deque<BlockPlace> look_; // pistons that may have to do something
    std::set<BlockPlace> waits_;  // the same ones
    std::set<BlockPlace> stuck_;
    double untilStuck_ = 0;
    std::map<BlockPlace, double> departs_; // carriages with a signal, and the seconds until they go
    std::map<int, std::deque<BlockPlace>> coming_; // for a guest: steps that the host already told
    bool setting_ = false;
    Subscription turned_, changed_, heard_, spun_;
};

} // namespace

std::unique_ptr<Module> makeMotion() { return std::make_unique<MotionModule>(); }

} // namespace accursed
