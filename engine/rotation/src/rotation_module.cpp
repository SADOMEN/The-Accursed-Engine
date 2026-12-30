// Made by AI
// Turning things: shafts, cogwheels, gearboxes and belts, what turns them, and what they move.

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <unordered_map>
#include <vector>

#include "accursed/blocks/block_group.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/network/network.hpp"
#include "accursed/processing/processing.hpp"
#include "accursed/project/project.hpp"
#include "accursed/rendering/rendering.hpp"
#include "accursed/rotation/rotation.hpp"
#include "accursed/world/geometry.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {
namespace {

const std::string channel = "rotation";
constexpr double fastest = 256;        // turns each minute
constexpr double usual = 64;           // turns each minute at which a station works as fast as its recipes say
constexpr double looksEvery = 0.5;     // seconds between two looks at wheels, fires and what is near
constexpr double seen = 56;            // meters that turning things are drawn
constexpr std::size_t mostParts = 20000; // that are joined
constexpr std::size_t mostSails = 256;
constexpr std::size_t mostFelled = 200; // blocks of one tree
constexpr double strapFar = 0.4, strapThick = 0.05, strapWide = 0.2; // of a belt, in meters. The first is from the middle of the wheel
constexpr int leavesReach = 4;         // blocks from the trunk
constexpr double turnsWhole = 360.0 / 60; // degrees each second for one turn each minute
constexpr double close = 1e-6;
constexpr std::array<BlockPlace, 6> ways{BlockPlace{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
constexpr int front = 4;

BlockPlace sum(const BlockPlace& a, const BlockPlace& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }
BlockPlace times(const BlockPlace& a, int many) { return {a.x * many, a.y * many, a.z * many}; }
int along(const BlockPlace& at, int axis) { return axis == 0 ? at.x : axis == 1 ? at.y : at.z; }
Vec3 inWorld(const BlockPlace& at) { return {static_cast<double>(at.x), static_cast<double>(at.y), static_cast<double>(at.z)}; }

struct Hash {
    std::size_t operator()(const BlockPlace& p) const {
        return static_cast<std::size_t>(p.x) * 73856093u ^ static_cast<std::size_t>(p.y) * 19349663u ^ static_cast<std::size_t>(p.z) * 83492791u;
    }
};

enum class Is { shaft, cog, largeCog, gearbox, belt, chain, clutch, reverser, sail, source, user, drill };
enum class Driver { always, hand, water, wind, station };

struct TurningKind {
    std::string block;
    Is is = Is::shaft;
    int axis = 2;              // of the block before it is turned: x, y or z
    int reaches = 16;          // blocks to the next belt wheel
    Driver driver = Driver::always;
    double speed = 16;         // of a source
    double strength = 0;       // that it adds for each turn a minute
    double load = 0;           // the same for what it needs
    double least = 0;          // the speed below which it does nothing
    bool needed = true;        // whether a station stands still without it
    double seconds = 3;        // that a crank goes on
    std::string runs;          // the recipe that a station starts with by itself
    std::string tool;          // of a drill: only blocks for this tool
    int level = 0;             // of that tool
    double digs = 1;           // how many times as fast as bare hands
    bool fells = false;        // whole trees
};

struct Part {
    const TurningKind* kind = nullptr;
    int axis = 2;              // in the world
    bool turned = false;       // its front is towards the high side
    bool on = false;           // a clutch or a reverser with a signal
    double ratio = 1;          // compared with its net
    int net = 0;               // 0 while that is not known
    double told = 0;           // the speed that others know
};
struct Net {
    std::vector<BlockPlace> parts, sources, users;
    std::vector<int> drawn;    // of segments_
    double speed = 0, load = 0, strength = 0, angle = 0;
    bool wrong = false;        // two ways to the same part give it another speed
    bool jammed = false;       // so it cannot turn, or its sources go against each other
};
// What turns around one line as one piece.
struct Segment {
    Vec3 middle;
    int axis = 0;
    double ratio = 1, start = 0; // degrees
    std::vector<BlockPiece> pieces;
    BlockPlace strap{};        // or it is the belt from there to another wheel, this far away
    ObjectId shown = 0;
};
struct Source {
    double speed = 0;
    double left = 0;           // seconds of a crank
    int sails = 0;
};

class RotationModule final : public Module, public Rotation, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-rotation", {0, 1}, {{"rotation", {1, 0}}},
                {{"world", {1, 0}}, {"rendering", {1, 7}}, {"blocks", {1, 6}}, {"processing", {1, 4}}, {"gameplay", {1, 5}}, {"network", {1, 3}}, {"commands", {1, 1}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        rendering_ = &kernel.get<Rendering>();
        blocks_ = &kernel.get<Blocks>();
        processing_ = &kernel.get<Processing>();
        gameplay_ = &kernel.get<Gameplay>();
        network_ = &kernel.get<Network>();
        messages_ = &kernel.messages();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        changed_ = kernel.messages().subscribe<BlockChanged>([this](const BlockChanged& change) {
            if (change.scene == scene_ && grid_) changed(change.place, change.block);
        });
        heard_ = kernel.messages().subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel == channel && grid_) letters_.push_back(message);
        });
        arrived_ = kernel.messages().subscribe<GuestArrived>([this](const GuestArrived&) { sent_.clear(); }); // everything again
        Commands& commands = kernel.get<Commands>();
        commands.add({"crank", "crank: turns the hand crank that is used", [this](const std::string&, const Doer& doer) {
            if (!doer.at || !grid_) throw CommandError("This belongs to a block, in its 'when used'");
            crank(blockAt(*doer.at));
        }, [](const std::string& rest) {
            if (!rest.empty()) throw CommandError("'crank' needs nothing after it");
        }});
        commands.addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (kinds_.empty()) return std::nullopt;
            if (name == "turning parts") return std::to_string(size_);
            if (!name.starts_with("pointed turning")) return std::nullopt;
            const auto hit = project_ ? project_->pointed(false) : std::nullopt;
            const State now = hit && grid_ ? state(hit->block) : State{};
            if (!now.found) return "None";
            if (name == "pointed turning") return textOf(std::round(std::abs(now.speed)));
            if (name == "pointed turning load") return textOf(std::round(now.load));
            if (name == "pointed turning strength") return textOf(std::round(now.strength));
            if (name == "pointed turning problem") return now.jammed ? "jammed" : now.tooMuch() ? "too much" : "none";
            return std::nullopt;
        });
        kernel.provide<Rotation>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        changed_.reset();
        heard_.reset();
        arrived_.reset();
        project_ = nullptr;
        scene_.clear();
        forget();
        kinds_.clear();
    }

    // ---- The contract ----

    double speedAt(const BlockPlace& at) override {
        const auto found = all_.find(at);
        if (found == all_.end()) return 0;
        settle();
        const Part& part = found->second;
        const auto net = nets_.find(part.net);
        if (net == nets_.end()) return 0;
        return net->second.speed * part.ratio;
    }
    State state(const BlockPlace& at) override {
        const auto found = all_.find(at);
        if (found == all_.end()) return {};
        settle();
        State now{.found = true, .speed = speedAt(at)};
        if (const auto net = nets_.find(found->second.net); net != nets_.end()) {
            now.load = net->second.load;
            now.strength = net->second.strength;
            now.jammed = net->second.jammed;
        }
        return now;
    }
    std::size_t parts() const override { return all_.size(); }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"turning"}; }

    void load(const GameData& game) override {
        std::vector<TurningKind> kinds;
        std::set<std::string> driven;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "turning") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            const auto has = [&](const std::string& kind, const std::string& name) {
                return std::any_of(game.others.begin(), game.others.end(), [&](const OtherSection& other) { return other.section.kind == kind && other.section.name == name; });
            };
            if (section.name.empty()) wrong("This needs the name of a block, such as [turning shaft]");
            if (std::any_of(kinds.begin(), kinds.end(), [&section = section](const auto& one) { return one.block == section.name; })) wrong("There is already a [turning " + section.name + "]");
            if (std::none_of(game.scenes.begin(), game.scenes.end(), [&section = section](const auto& one) { return one.second.landscape && one.second.landscape->kinds->find(section.name); })) wrong("There is no [block " + section.name + "]");
            Fields fields(section);
            const auto within = [&](const std::string& key, double usually, double low, double high) {
                const double number = fields.number(key, usually);
                if (!(number >= low && number <= high)) wrong("'" + key + "' should be from " + textOf(low) + " to " + textOf(high));
                return number;
            };
            TurningKind made{.block = section.name};
            static const std::map<std::string, Is> all{{"shaft", Is::shaft}, {"cogwheel", Is::cog}, {"large cogwheel", Is::largeCog}, {"gearbox", Is::gearbox}, {"belt wheel", Is::belt}, {"chain", Is::chain}, {"clutch", Is::clutch}, {"reverser", Is::reverser}, {"sail", Is::sail}, {"source", Is::source}, {"user", Is::user}, {"drill", Is::drill}};
            const auto is = all.find(fields.text("is", "shaft"));
            if (is == all.end()) wrong("'is' should be shaft, cogwheel, large cogwheel, gearbox, belt wheel, chain, clutch, reverser, sail, source, user or drill");
            made.is = is->second;
            const std::string axis = fields.text("around", "front");
            if (axis != "front" && axis != "side" && axis != "up") wrong("'around' should be front, side or up");
            made.axis = axis == "side" ? 0 : axis == "up" ? 1 : 2;
            made.load = within("load", 0, 0, 100000);
            if (made.is == Is::belt) made.reaches = static_cast<int>(within("reaches", made.reaches, 1, 64));
            if (made.is == Is::source) {
                static const std::map<std::string, Driver> drivers{{"always", Driver::always}, {"hand", Driver::hand}, {"water", Driver::water}, {"wind", Driver::wind}, {"station", Driver::station}};
                const auto driver = drivers.find(fields.text("driven by", "always"));
                if (driver == drivers.end()) wrong("'driven by' should be always, hand, water, wind or station");
                made.driver = driver->second;
                made.speed = within("speed", made.speed, 0.1, fastest);
                made.strength = within("strength", 1, 0, 100000);
                if (made.driver == Driver::hand) made.seconds = within("seconds", made.seconds, 0.1, 600);
                if (made.driver == Driver::station && !has("station", section.name)) wrong("There is no [station " + section.name + "] that could turn this");
            }
            if (made.is == Is::source || made.is == Is::user) {
                made.runs = fields.text("runs", "");
                if (!made.runs.empty() && !has("recipe", made.runs)) wrong("There is no [recipe " + made.runs + "]");
            }
            if (made.is == Is::user) made.needed = fields.yes("needed", true);
            if (made.is == Is::user || made.is == Is::drill) made.least = within("least speed", 1, 0, fastest);
            if (made.is == Is::drill) {
                made.tool = fields.text("tool", "");
                made.level = static_cast<int>(within("tool level", 0, 0, 1000));
                made.digs = within("digs", 1, 0.01, 1000);
                made.fells = fields.yes("fells trees", false);
            }
            fields.finish();
            if (made.is == Is::user && made.needed && has("station", section.name)) driven.insert(section.name);
            kinds.push_back(std::move(made));
        }
        forget();
        kinds_ = std::move(kinds);
        processing_->setDriven(std::move(driven));
        lit_.clear();
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "machine") continue;
            for (const auto& one : section.settings) {
                if (one.key == "lit") lit_[one.value] = section.name;
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        forget();
        scene_ = scene.name;
        grid_ = blocks_->find(scene_);
        if (!grid_ || kinds_.empty()) return;
        for (const auto& kind : kinds_) {
            if (const auto block = grid_->kinds().find(kind.block)) kindOf_[*block] = {&kind, false};
        }
        // One with a signal can look different then.
        for (const auto& [bright, plain] : lit_) {
            const auto a = grid_->kinds().find(plain), b = grid_->kinds().find(bright);
            if (a && b && kindOf_.contains(*a)) kindOf_[*b] = {kindOf_.at(*a).first, true};
        }
        blocks_->showParts(scene_, PartsShown::still);
        findAll();
    }
    void leave() override {
        scene_.clear();
        forget();
    }
    void restore(const SaveData&) override {
        if (!grid_) return;
        findAll();
    }

    void tick(double seconds) override {
        if (!project_ || project_->paused() || !grid_ || kindOf_.empty()) return;
        for (const auto& letter : std::exchange(letters_, {})) hear(letter);
        if (all_.empty()) return;
        for (auto& [at, source] : sources_) {
            if (source.left <= 0 || guest()) continue;
            if ((source.left -= seconds) <= 0) setSpeed(at, 0);
        }
        if ((untilLook_ -= seconds) <= 0) {
            untilLook_ = looksEvery;
            lookAtSources();
            for (auto& [number, net] : nets_) showNear(net);
        }
        settle();
        dig(seconds);
        for (auto& [number, net] : nets_) turn(net, seconds);
        tellGuests();
    }

private:
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }
    [[nodiscard]] Scene* scene() const { return scene_.empty() ? nullptr : world_->findScene(scene_); }

    void forget() {
        for (auto& [number, segment] : segments_) takeAway(segment);
        sailed_.clear();
        segments_.clear();
        nets_.clear();
        all_.clear();
        loose_.clear();
        sources_.clear();
        told_.clear();
        dug_.clear();
        drills_.clear();
        kindOf_.clear();
        letters_.clear();
        sent_.clear();
        grid_ = nullptr;
        size_ = 0;
        untilLook_ = 0;
    }
    void findAll() {
        for (auto& [number, segment] : segments_) takeAway(segment);
        sailed_.clear();
        segments_.clear();
        nets_.clear();
        all_.clear();
        loose_.clear();
        sources_.clear();
        dug_.clear();
        drills_.clear();
        for (const auto& [place, change] : grid_->changes()) {
            if (kindOf_.contains(change.block)) add(place, change.block, change.turn);
        }
        size_ = all_.size();
        untilLook_ = 0;
    }

    // ---- What is where ----

    void add(const BlockPlace& at, BlockId block, BlockTurn turn) {
        const auto& [kind, on] = kindOf_.at(block);
        const int side = turnedSide(kind->axis * 2, turn); // where its low side is now
        all_[at] = {.kind = kind, .axis = side / 2, .turned = side % 2 == 1, .on = on};
        loose_.insert(at);
        if (kind->is == Is::source && sources_.try_emplace(at).second) untilLook_ = 0;
        if (kind->is == Is::drill) drills_.insert(at);
    }
    void changed(const BlockPlace& at, BlockId block) {
        const bool was = all_.contains(at), is = kindOf_.contains(block);
        if (!was && !is) return;
        if (was) {
            dissolve(all_.at(at).net);
            const TurningKind* kind = is ? kindOf_.at(block).first : nullptr;
            if (kind != all_.at(at).kind) {
                sources_.erase(at);
                told_.erase(at);
                dug_.erase(at);
            }
            all_.erase(at);
            loose_.erase(at);
            drills_.erase(at);
        }
        if (is) {
            add(at, block, grid_->turnAt(at));
            // What it joins is one with it now. Two belt wheels can also have been joined across this place.
            for (const auto& [other, ratio] : joined(at)) dissolve(all_.at(other).net);
        }
        size_ = all_.size();
    }
    void dissolve(int number) {
        const auto found = nets_.find(number);
        if (found == nets_.end()) return;
        for (const auto& at : found->second.parts) {
            if (const auto part = all_.find(at); part != all_.end()) {
                part->second.net = 0;
                loose_.insert(at);
            }
        }
        std::vector<BlockPlace> sails; // that turned with it, and stand still now
        for (const int drawn : found->second.drawn) {
            const Segment& segment = segments_.at(drawn);
            for (const auto& piece : segment.pieces) {
                if (const BlockPlace at = sum(blockAt(segment.middle), piece.at); sailed_.erase(at) > 0) sails.push_back(at);
            }
            takeAway(segments_.at(drawn));
            segments_.erase(drawn);
        }
        nets_.erase(found);
        for (const auto& at : sails) {
            if (const auto sail = all_.find(at); sail != all_.end()) dissolve(sail->second.net);
        }
    }

    // ---- What is joined ----

    // How the end of a part at one of its sides turns, compared with the part. Nothing when it has no end there.
    [[nodiscard]] static std::optional<double> endAt(const Part& part, int side) {
        const double high = side % 2 == 1 ? 1 : -1;
        switch (part.kind->is) {
        case Is::sail: return std::nullopt;
        case Is::gearbox: {
            // Each cone turns the next one the other way, seen from outside. The two that face each other turn the same.
            if (side / 2 == part.axis) return std::nullopt;
            const int first = part.axis == 0 ? 1 : 0;
            return side / 2 == first ? high : -high;
        }
        case Is::clutch:
        case Is::reverser: {
            if (side / 2 != part.axis) return std::nullopt;
            const bool back = (side % 2 == 1) != part.turned;
            if (back || !part.on) return 1.0;
            return part.kind->is == Is::reverser ? std::optional(-1.0) : std::nullopt;
        }
        case Is::source: {
            // Sails are in front of what they turn.
            if (part.kind->driver == Driver::wind && side == frontOf(part)) return std::nullopt;
            break;
        }
        case Is::drill:
            if (side == frontOf(part)) return std::nullopt;
            break;
        default: break;
        }
        return side / 2 == part.axis ? std::optional(1.0) : std::nullopt;
    }
    [[nodiscard]] static int frontOf(const Part& part) { return part.axis * 2 + (part.turned ? 1 : 0); }

    // Everything that turns along with a part, and how fast compared with it.
    [[nodiscard]] std::vector<std::pair<BlockPlace, double>> joined(const BlockPlace& at) const {
        std::vector<std::pair<BlockPlace, double>> found;
        const Part& part = all_.at(at);
        const auto other = [&](const BlockPlace& there) -> const Part* {
            const auto one = all_.find(there);
            return one == all_.end() ? nullptr : &one->second;
        };
        for (int side = 0; side < 6; ++side) {
            const auto own = endAt(part, side);
            const BlockPlace there = sum(at, ways[static_cast<std::size_t>(side)]);
            const Part* next = own ? other(there) : nullptr;
            const auto its = next ? endAt(*next, side ^ 1) : std::nullopt;
            if (its) found.emplace_back(there, *own / *its);
        }
        const Is is = part.kind->is;
        if (is != Is::cog && is != Is::largeCog && is != Is::belt && is != Is::chain) return found;
        std::array<BlockPlace, 2> across{};
        for (int axis = 0, i = 0; axis < 3; ++axis) {
            if (axis != part.axis) across[static_cast<std::size_t>(i++)] = ways[static_cast<std::size_t>(axis * 2 + 1)];
        }
        const auto same = [&](const Part* one, Is wanted) { return one && one->kind->is == wanted && one->axis == part.axis; };
        for (const auto& way : {across[0], times(across[0], -1), across[1], times(across[1], -1)}) {
            const BlockPlace beside = sum(at, way);
            if (is == Is::cog && same(other(beside), Is::cog)) found.emplace_back(beside, -1);
            if (is == Is::chain && same(other(beside), Is::chain) && other(beside)->kind == part.kind) found.emplace_back(beside, 1);
        }
        if (is == Is::belt) {
            for (const auto& next : beltsOf(at, part)) found.emplace_back(next, 1);
        }
        // A large cogwheel and a small one touch across a corner.
        if (is == Is::cog || is == Is::largeCog) {
            for (const int a : {-1, 1}) {
                for (const int b : {-1, 1}) {
                    const BlockPlace corner = sum(at, sum(times(across[0], a), times(across[1], b)));
                    if (same(other(corner), is == Is::cog ? Is::largeCog : Is::cog)) found.emplace_back(corner, is == Is::cog ? -0.5 : -2);
                }
            }
        }
        return found;
    }

    // The next belt wheels in line with this one.
    [[nodiscard]] std::vector<BlockPlace> beltsOf(const BlockPlace& at, const Part& part) const {
        std::vector<BlockPlace> found;
        for (int side = 0; side < 6; ++side) {
            if (side / 2 == part.axis) continue;
            for (int far = 1; far <= part.kind->reaches; ++far) {
                const BlockPlace there = sum(at, times(ways[static_cast<std::size_t>(side)], far));
                const auto next = all_.find(there);
                if (next == all_.end() || next->second.kind->is != Is::belt || next->second.axis != part.axis) continue;
                if (far <= next->second.kind->reaches) found.push_back(there);
                break;
            }
        }
        return found;
    }

    // Everything new or changed gets its net.
    void settle() {
        while (!loose_.empty()) {
            const BlockPlace first = *loose_.begin();
            const int number = ++lastNet_;
            Net net;
            std::vector<BlockPlace> look{first};
            Part& start = all_.at(first);
            start.net = number;
            start.ratio = 1;
            for (std::size_t i = 0; i < look.size(); ++i) {
                const BlockPlace at = look[i];
                loose_.erase(at);
                Part& part = all_.at(at);
                net.parts.push_back(at);
                if (std::abs(part.ratio) > 1e6 || std::abs(part.ratio) < 1e-6) net.wrong = true;
                if (part.kind->is == Is::source) net.sources.push_back(at);
                if (part.kind->load > 0 || part.kind->is == Is::user || part.kind->is == Is::drill || part.kind->is == Is::chain) net.users.push_back(at);
                for (const auto& [there, ratio] : joined(at)) {
                    Part& next = all_.at(there);
                    const double wanted = part.ratio * ratio;
                    if (next.net == number) {
                        if (std::abs(next.ratio - wanted) > close * std::abs(wanted)) net.wrong = true;
                        continue;
                    }
                    if (look.size() >= mostParts) {
                        net.wrong = true;
                        continue;
                    }
                    next.net = number;
                    next.ratio = wanted;
                    look.push_back(there);
                }
            }
            Net& made = nets_[number] = std::move(net);
            draw(made);
            work(made);
        }
    }

    // How fast a net turns now.
    void work(Net& net) {
        double speed = 0;
        bool jammed = net.wrong;
        for (const auto& at : net.sources) {
            const double own = sources_.at(at).speed;
            if (own == 0) continue;
            const double wanted = own / all_.at(at).ratio;
            if (speed != 0 && wanted * speed < 0) jammed = true;
            if (std::abs(wanted) > std::abs(speed)) speed = wanted;
        }
        net.load = net.strength = 0;
        for (const auto& at : net.sources) {
            const Part& part = all_.at(at);
            const Source& source = sources_.at(at);
            net.strength += part.kind->strength * std::abs(source.speed) * (part.kind->driver == Driver::wind ? source.sails : 1);
        }
        double most = 0;
        for (const auto& at : net.parts) most = std::max(most, std::abs(all_.at(at).ratio * speed));
        for (const auto& at : net.users) net.load += all_.at(at).kind->load * std::abs(all_.at(at).ratio * speed);
        net.jammed = jammed || most > fastest + close;
        const bool stands = net.jammed || net.load > net.strength + close;
        net.speed = stands ? 0 : speed;
        for (const auto& at : net.users) {
            Part& part = all_.at(at);
            double own = net.speed * part.ratio;
            if (std::abs(own) < part.kind->least) own = 0;
            if (part.told == own) continue;
            part.told = own;
            if (part.kind->is == Is::user && !guest()) processing_->drive(at, std::abs(own) / usual);
            messages_->publish(SpeedChanged{at, own});
        }
    }

    // ---- What turns them ----

    void setSpeed(const BlockPlace& at, double speed) {
        Source& source = sources_.at(at);
        if (source.speed == speed) return;
        source.speed = speed;
        const auto part = all_.find(at);
        if (part == all_.end()) return;
        if (const auto net = nets_.find(part->second.net); net != nets_.end()) work(net->second);
    }
    void crank(const BlockPlace& at) {
        const auto part = all_.find(at);
        if (part == all_.end() || part->second.kind->driver != Driver::hand || part->second.kind->is != Is::source) return;
        if (guest()) {
            network_->send(channel, "crank " + textOf(at));
            return;
        }
        Source& source = sources_.at(at);
        source.left = std::min(source.left + part->second.kind->seconds, part->second.kind->seconds * 2);
        setSpeed(at, part->second.kind->speed);
    }
    void lookAtSources() {
        std::vector<std::pair<BlockPlace, double>> now;
        for (auto& [at, source] : sources_) {
            const Part& part = all_.at(at);
            const TurningKind& kind = *part.kind;
            if (kind.driver == Driver::wind) {
                const int sails = static_cast<int>(sailsOf(at, part).size());
                if (sails != source.sails) {
                    source.sails = sails;
                    dissolve(part.net); // it looks different, and is as strong as its sails
                }
            }
            if (guest()) {
                const auto told = told_.find(at);
                now.emplace_back(at, told == told_.end() ? 0 : told->second);
                continue;
            }
            double speed = source.speed;
            switch (kind.driver) {
            case Driver::always: speed = kind.speed; break;
            case Driver::hand: break;
            case Driver::water: speed = isWet(at, part) ? kind.speed : 0; break;
            case Driver::wind: speed = source.sails > 0 ? kind.speed : 0; break;
            case Driver::station: speed = works(at, kind) ? kind.speed : 0; break;
            }
            now.emplace_back(at, speed);
        }
        for (const auto& [at, speed] : now) setSpeed(at, speed);
        for (const auto& [at, part] : all_) {
            if (!guest() && part.kind->is == Is::user && !part.kind->runs.empty()) begins(at, *part.kind);
        }
    }
    // Water on one, two or three of its sides turns a wheel. In the middle of a lake it stands still.
    [[nodiscard]] bool isWet(const BlockPlace& at, const Part& part) const {
        int wet = 0;
        for (int side = 0; side < 6; ++side) {
            if (side / 2 == part.axis) continue;
            const BlockId block = grid_->at(sum(at, ways[static_cast<std::size_t>(side)]));
            wet += block != air && !grid_->kinds().kind(block).fluid.empty();
        }
        return wet > 0 && wet < 4;
    }
    void begins(const BlockPlace& at, const TurningKind& kind) {
        if (!kind.runs.empty() && processing_->state(at).kept.empty()) (void)processing_->keep(at, kind.runs);
    }
    [[nodiscard]] bool works(const BlockPlace& at, const TurningKind& kind) {
        begins(at, kind);
        const WorkState now = processing_->state(at);
        return !now.running.empty() && now.waits.empty();
    }
    // The sails that are joined in front of a windmill, all in one plane.
    [[nodiscard]] std::vector<BlockPlace> sailsOf(const BlockPlace& at, const Part& part) const {
        const BlockPlace first = sum(at, ways[static_cast<std::size_t>(frontOf(part))]);
        std::vector<BlockPlace> found;
        std::set<BlockPlace> known{first};
        std::vector<BlockPlace> look{first};
        for (std::size_t i = 0; i < look.size() && found.size() < mostSails; ++i) {
            const auto one = all_.find(look[i]);
            if (one == all_.end() || one->second.kind->is != Is::sail) continue;
            found.push_back(look[i]);
            for (int side = 0; side < 6; ++side) {
                if (side / 2 == part.axis) continue;
                if (const BlockPlace next = sum(look[i], ways[static_cast<std::size_t>(side)]); known.insert(next).second) look.push_back(next);
            }
        }
        return found;
    }

    // ---- Drills and saws ----

    void dig(double seconds) {
        if (guest() || drills_.empty()) return;
        const auto& sounds = project_->game().scenes.at(scene_).landscape->sounds;
        for (const auto& at : std::vector<BlockPlace>(drills_.begin(), drills_.end())) {
            const auto found = all_.find(at);
            if (found == all_.end()) continue;
            const Part part = found->second;
            const double speed = std::abs(part.told);
            if (speed <= 0) continue;
            const BlockPlace there = sum(at, ways[static_cast<std::size_t>(frontOf(part))]);
            const BlockId block = grid_->at(there);
            const auto about = block == air ? sounds.end() : sounds.find(grid_->kinds().kind(block).name);
            auto& [what, done] = dug_[at];
            if (what != block) done = 0;
            what = block;
            if (about == sounds.end() || there.y <= grid_->landscape().lowest() || !grid_->kinds().kind(block).fluid.empty()) continue;
            const BlockSounds& kind = about->second;
            if (!part.kind->tool.empty() && kind.tool != part.kind->tool) continue;
            if (kind.toolLevel > part.kind->level) continue;
            done += seconds * part.kind->digs * speed / usual;
            if (done < std::max(kind.hardness, 0.1)) continue;
            done = 0;
            std::vector<BlockPlace> blocks{there};
            if (part.kind->fells && kind.tree == "trunk") blocks = treeAt(there, block);
            // It keeps nothing itself, so there has to be a chest or something else next to it.
            for (const auto& place : blocks) {
                if (!kind.item.empty() && !putAway(at, there, kind.item)) break;
                blocks_->setBlock(scene_, place, air);
            }
            if (blocks.size() > 1) dropLeaves(blocks);
        }
    }
    // The leaves of a tree that was cut down.
    void dropLeaves(const std::vector<BlockPlace>& trunk) {
        const auto& sounds = project_->game().scenes.at(scene_).landscape->sounds;
        const auto isLeaf = [&](const BlockPlace& at) {
            const BlockId block = grid_->at(at);
            const auto about = block == air ? sounds.end() : sounds.find(grid_->kinds().kind(block).name);
            return about != sounds.end() && about->second.tree == "leaves";
        };
        std::vector<std::pair<BlockPlace, int>> look;
        std::set<BlockPlace> known;
        for (const auto& at : trunk) look.emplace_back(at, 0);
        for (std::size_t i = 0; i < look.size() && look.size() < 4 * mostFelled; ++i) {
            const auto [at, far] = look[i];
            if (far > 0) blocks_->setBlock(scene_, at, air);
            if (far >= leavesReach) continue;
            for (const auto& way : ways) {
                if (const BlockPlace next = sum(at, way); isLeaf(next) && known.insert(next).second) look.emplace_back(next, far + 1);
            }
        }
    }
    [[nodiscard]] std::vector<BlockPlace> treeAt(const BlockPlace& start, BlockId trunk) const {
        std::vector<BlockPlace> found{start};
        std::set<BlockPlace> known{start};
        for (std::size_t i = 0; i < found.size() && found.size() < mostFelled; ++i) {
            for (int x = -1; x <= 1; ++x) {
                for (int y = 0; y <= 1; ++y) {
                    for (int z = -1; z <= 1; ++z) {
                        const BlockPlace next = sum(found[i], {x, y, z});
                        if (grid_->at(next) == trunk && known.insert(next).second) found.push_back(next);
                    }
                }
            }
        }
        std::sort(found.begin(), found.end(), [](const BlockPlace& a, const BlockPlace& b) { return a.y > b.y; }); // from the top
        return found;
    }
    bool putAway(const BlockPlace& at, const BlockPlace& dug, const std::string& item) {
        for (const auto& way : ways) {
            const BlockPlace beside = sum(at, way);
            if (beside == dug) continue;
            if (const auto store = processing_->storeAt(beside); store && processing_->bring(*store, item)) return true;
        }
        return false;
    }

    // ---- What one sees ----

    void draw(Net& net) {
        const auto& kinds = grid_->kinds();
        const auto turns = [&](BlockId block) {
            const auto& parts = kinds.kind(block).turning;
            return std::any_of(parts.begin(), parts.end(), [](bool one) { return one; });
        };
        std::map<std::tuple<int, int, int, int, double>, int> rows; // axis, the line and the part of it, and how fast
        const auto put = [&](Segment& segment, const BlockPlace& first, const BlockPlace& at) {
            const BlockPlace from{at.x - first.x, at.y - first.y, at.z - first.z};
            segment.pieces.push_back({from, grid_->at(at), grid_->turnAt(at)});
        };
        for (const auto& at : net.parts) {
            const Part& part = all_.at(at);
            if (part.kind->is == Is::source && part.kind->driver == Driver::wind) {
                const auto sails = sailsOf(at, part);
                if (!sails.empty()) {
                    Segment segment{.middle = inWorld(sails.front()), .axis = part.axis, .ratio = part.ratio};
                    for (const auto& sail : sails) {
                        put(segment, sails.front(), sail);
                        sailed_.insert(sail);
                        // Until now it was drawn standing still.
                        const auto own = nets_.find(all_.at(sail).net);
                        if (own == nets_.end()) continue;
                        for (const int drawn : std::exchange(own->second.drawn, {})) {
                            takeAway(segments_.at(drawn));
                            segments_.erase(drawn);
                        }
                    }
                    net.drawn.push_back(++lastSegment_);
                    segments_[lastSegment_] = std::move(segment);
                }
            }
            if (part.kind->is == Is::belt) {
                // Each belt is drawn once, by the wheel that comes first.
                for (const auto& next : beltsOf(at, part)) {
                    if (!(at < next)) continue;
                    net.drawn.push_back(++lastSegment_);
                    segments_[lastSegment_] = Segment{.middle = inWorld(at), .axis = part.axis, .ratio = 0, .strap = {next.x - at.x, next.y - at.y, next.z - at.z}};
                }
            }
            if (!turns(grid_->at(at))) continue;
            if (part.kind->is == Is::sail && sailed_.contains(at)) continue; // its windmill draws it
            const bool toothed = part.kind->is == Is::cog || part.kind->is == Is::largeCog;
            const bool alone = toothed || part.kind->is == Is::gearbox || part.kind->is == Is::sail;
            const int here = along(at, part.axis);
            const auto key = std::tuple{part.axis, part.axis == 0 ? at.y : at.x, part.axis == 2 ? at.y : at.z, here >= 0 ? here / 8 : (here - 7) / 8, part.ratio};
            const auto row = alone ? rows.end() : rows.find(key);
            if (row != rows.end()) {
                Segment& segment = segments_.at(row->second);
                put(segment, blockAt(segment.middle), at);
                continue;
            }
            Segment segment{.middle = inWorld(at), .axis = part.axis, .ratio = part.ratio};
            // Teeth go between the teeth of the next one.
            const bool odd = (at.x + at.y + at.z) % 2 != 0;
            if (part.kind->is == Is::cog && odd) segment.start = 22.5;
            if (part.kind->is == Is::largeCog && !odd) segment.start = 11.25;
            put(segment, at, at);
            net.drawn.push_back(++lastSegment_);
            segments_[lastSegment_] = std::move(segment);
            if (!alone) rows[key] = lastSegment_;
        }
    }
    void takeAway(Segment& segment) const {
        if (Scene* now = scene(); now && segment.shown != 0 && now->has(segment.shown)) now->remove(segment.shown);
        segment.shown = 0;
    }
    [[nodiscard]] static Vec3 pivot(const Segment& segment) { return geometry::plus(segment.middle, {0, 0.5, 0}); }
    void showNear(Net& net) {
        Scene* now = scene();
        const ObjectId player = project_->player();
        if (!now || !now->has(player)) return;
        const Vec3 me = now->placement(player).position;
        for (const int number : net.drawn) {
            Segment& segment = segments_.at(number);
            const Vec3 way = geometry::minus(segment.middle, me);
            const double far = std::hypot(way.x, way.y, way.z);
            if (segment.shown == 0 && far < seen) {
                segment.shown = now->add({pivot(segment), turnOf(net, segment)});
                rendering_->setLook(scene_, segment.shown, segment.pieces.empty() ? lookOfStrap(segment) : lookOfBlocks(grid_->kinds(), segment.pieces, {0, 0.5, 0}, PartsShown::turning).first);
            } else if (segment.shown != 0 && far > seen + 8) {
                if (now->has(segment.shown)) now->remove(segment.shown);
                segment.shown = 0;
            }
        }
    }
    // Two straight pieces, one on each side of the wheels.
    [[nodiscard]] static Look lookOfStrap(const Segment& segment) {
        const Vec3 all = inWorld(segment.strap), half = geometry::times(all, 0.5);
        const double length = std::hypot(all.x, all.y, all.z);
        const Vec3 round{segment.axis == 0 ? 1.0 : 0.0, segment.axis == 1 ? 1.0 : 0.0, segment.axis == 2 ? 1.0 : 0.0};
        const Vec3 way = geometry::times(all, 1 / length), side{way.y * round.z - way.z * round.y, way.z * round.x - way.x * round.z, way.x * round.y - way.y * round.x};
        const auto size = [&](double Vec3::*one) { return std::abs(way.*one) * length + std::abs(side.*one) * strapThick + std::abs(round.*one) * strapWide; };
        Look look{.parts = {}};
        for (const double which : {-strapFar, strapFar}) {
            look.parts.push_back({.position = geometry::plus(half, geometry::times(side, which)), .size = {size(&Vec3::x), size(&Vec3::y), size(&Vec3::z)}, .color = {0.16f, 0.12f, 0.1f}});
        }
        return look;
    }
    [[nodiscard]] static Turn turnOf(const Net& net, const Segment& segment) {
        const double angle = std::remainder(net.angle * segment.ratio + segment.start, 360);
        return {segment.axis == 0 ? angle : 0, segment.axis == 1 ? angle : 0, segment.axis == 2 ? angle : 0};
    }
    void turn(Net& net, double seconds) {
        if (net.speed == 0) return;
        // The ratios are halves and doubles, so after many turns all of them are back where they were.
        net.angle = std::fmod(net.angle + net.speed * turnsWhole * seconds, 360.0 * 4096);
        Scene* now = scene();
        for (const int number : net.drawn) {
            const Segment& segment = segments_.at(number);
            if (segment.shown != 0 && now->has(segment.shown)) now->place(segment.shown, {pivot(segment), turnOf(net, segment)});
        }
    }

    // ---- Playing together ----

    static std::string textOf(const BlockPlace& at) { return std::to_string(at.x) + " " + std::to_string(at.y) + " " + std::to_string(at.z); }
    static std::string textOf(double number) { return accursed::textOf(number); }
    // Everybody has the same blocks, so only what turns them has to be told.
    void tellGuests() {
        if (network_->role() != NetworkRole::host) return;
        for (const auto& [at, source] : sources_) {
            const auto [sent, isNew] = sent_.try_emplace(at, 0);
            if (sent->second == source.speed) continue;
            sent->second = source.speed;
            network_->send(channel, "speed " + textOf(at) + " " + textOf(source.speed));
        }
    }
    void hear(const ChannelHeard& letter) {
        std::istringstream words(letter.text);
        std::string what, speed;
        BlockPlace at;
        if (!(words >> what >> at.x >> at.y >> at.z)) return;
        if (what == "crank" && !guest()) {
            const ObjectId who = network_->figure(letter.from);
            Scene* now = scene();
            if (who == 0 || !now || !now->has(who)) return;
            const Vec3 way = geometry::minus(now->placement(who).position, inWorld(at));
            if (std::hypot(way.x, way.y, way.z) < 12) crank(at);
        } else if (what == "speed" && guest() && words >> speed) {
            const double number = numberIn(speed).value_or(0);
            told_[at] = std::isfinite(number) ? std::clamp(number, -fastest, fastest) : 0;
            if (sources_.contains(at)) setSpeed(at, told_.at(at));
        }
    }

    World* world_ = nullptr;
    Rendering* rendering_ = nullptr;
    Blocks* blocks_ = nullptr;
    Processing* processing_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    Network* network_ = nullptr;
    MessageBus* messages_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    const BlockGrid* grid_ = nullptr;
    std::string scene_;
    std::vector<TurningKind> kinds_;
    std::map<std::string, std::string> lit_;  // how a block looks with a signal, and which one it is without
    std::map<BlockId, std::pair<const TurningKind*, bool>> kindOf_;
    std::unordered_map<BlockPlace, Part, Hash> all_;
    std::size_t size_ = 0;
    std::set<BlockPlace> loose_;              // that have no net
    std::map<int, Net> nets_;
    int lastNet_ = 0, lastSegment_ = 0;
    std::map<int, Segment> segments_;
    std::set<BlockPlace> sailed_;             // sails that a windmill turns
    std::map<BlockPlace, Source> sources_;
    std::map<BlockPlace, double> told_, sent_; // speeds of sources: from the host, and to guests
    std::set<BlockPlace> drills_;
    std::map<BlockPlace, std::pair<BlockId, double>> dug_;
    std::vector<ChannelHeard> letters_;
    double untilLook_ = 0;
    Subscription changed_, heard_, arrived_;
};

} // namespace

std::unique_ptr<Module> makeRotation() { return std::make_unique<RotationModule>(); }

} // namespace accursed
