// Made by AI
#include "accursed/machines/machines.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <deque>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <tuple>
#include <unordered_map>
#include <vector>

#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/network/network.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double guestsReach = 12;      // meters to a switch that a guest uses
constexpr double stepLength = 0.05;     // seconds
constexpr double usualBudget = 0.003;   // seconds of work in each frame
constexpr int looksPerFrame = 200;      // blocks that change how they look
constexpr int turnsBetweenLooks = 64;   // at the time
constexpr int wakeAll = 5 * 5 * 5;       // that many chunks, for the number below
constexpr int wakeReach = 2;            // chunks around the player where machines that were always there wake up

// In the order of the sides of a block: low x, high x, low y, high y, low z and high z.
constexpr std::array<BlockPlace, 6> ways{BlockPlace{-1, 0, 0}, {1, 0, 0}, {0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}};
constexpr int front = 4; // where the signal of a gate comes out, before turning it
BlockPlace beside(const BlockPlace& at, int side) {
    const BlockPlace& way = ways[static_cast<std::size_t>(side)];
    return {at.x + way.x, at.y + way.y, at.z + way.z};
}

enum class Does : std::uint8_t { wire, lever, button, clock, all, any, none, odd, memory, device };
const std::map<std::string, Does> names{{"wire", Does::wire}, {"switch", Does::lever}, {"button", Does::button}, {"clock", Does::clock}, {"and", Does::all}, {"or", Does::any}, {"delay", Does::any},
                                        {"not", Does::none}, {"xor", Does::odd}, {"memory", Does::memory}, {"device", Does::device}};
bool isGate(Does does) { return does >= Does::all && does <= Does::memory; }

struct Kind {
    std::string block, lit;
    Does does = Does::wire;
    long long wait = 1; // steps
    std::string whenOn, whenOff;
    std::string file;
    int line = 0;
};

// What is known about one block. There can be millions, so they are small.
struct Cell {
    static constexpr std::uint8_t lit = 1, aim = 2, asked = 4, looks = 8, input = 16; // bits of state
    std::uint8_t kind = 0;  // in kinds_, counted from 1, or 0 for no part at all
    std::uint8_t state = 0; // aim: a gate will be on when what waits is done. input: of a memory
    std::uint8_t from = 0;  // wire: the side its signal comes from. Gates: the side where it comes out
    std::uint8_t age = 0;   // another number when what still waited for this block does not count any more
    [[nodiscard]] bool has(std::uint8_t bit) const { return (state & bit) != 0; }
    void set(std::uint8_t bit, bool on) { state = static_cast<std::uint8_t>(on ? state | bit : state & ~bit); }
};
constexpr std::size_t slots = static_cast<std::size_t>(chunkSize) * chunkSize * chunkSize;
using Cells = std::array<Cell, slots>;
struct Hash {
    std::size_t operator()(const BlockPlace& p) const {
        return static_cast<std::size_t>(p.x) * 73856093u ^ static_cast<std::size_t>(p.y) * 19349663u ^ static_cast<std::size_t>(p.z) * 83492791u;
    }
};

class MachinesModule final : public Module, public Machines, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-machines", {0, 1}, {{"machines", {1, 1}}}, {{"world", {1, 0}}, {"blocks", {1, 3}}, {"network", {1, 3}}, {"commands", {1, 1}}, {"game parts", {1, 0}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        commands_ = &kernel.get<Commands>();
        network_ = &kernel.get<Network>();
        parts_ = &kernel.get<GameParts>();
        messages_ = &kernel.messages();
        parts_->add(*this);
        changes_ = kernel.messages().subscribe<BlockChanged>([this](const BlockChanged& change) {
            if (change.scene == scene_ && !showing_ && grid_) changed(change.place, change.block, change.turn);
        });
        heard_ = kernel.messages().subscribe<ChannelHeard>([this](const ChannelHeard& message) {
            if (message.channel != "machines" || !grid_ || network_->role() != NetworkRole::host) return;
            std::istringstream words(message.text);
            std::string what;
            BlockPlace at;
            if (!(words >> what >> at.x >> at.y >> at.z) || what != "operate") return;
            // Only what is close to them.
            const Scene& scene = *world_->findScene(scene_);
            const ObjectId figure = network_->figure(message.from);
            if (figure == 0 || !scene.has(figure)) return;
            const Vec3 from = scene.placement(figure).position;
            if (std::hypot(from.x - at.x, from.y - at.y, from.z - at.z) <= guestsReach) (void)operate(at);
        });
        commands_->add({"operate", "operate: turns the switch or presses the button that is used. Add 'at <x>, <y>, <z>' for another one", [this](const std::string& rest, const Doer& doer) {
            const auto place = rest.empty() ? (doer.at ? std::optional(blockAt(*doer.at)) : std::nullopt) : std::optional(placeIn(rest));
            if (!place) throw CommandError("Say which one, such as: operate at 4, 0, 2");
            // The host's computer runs the machines, so a guest asks it.
            if (guest()) network_->send("machines", "operate " + std::to_string(place->x) + " " + std::to_string(place->y) + " " + std::to_string(place->z));
            else if (!operate(*place)) throw CommandError("There is no switch or button there");
        }, [](const std::string& rest) {
            if (!rest.empty()) (void)placeIn(rest);
        }});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (name == "machines waiting") return std::to_string(waiting());
            if (!name.starts_with("signal at ") || !grid_) return std::nullopt;
            try {
                return on(placeIn(name.substr(7))) ? "on" : "off";
            } catch (const CommandError&) {
                return std::nullopt;
            }
        });
        kernel.provide<Machines>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        changes_.reset();
        heard_.reset();
        kinds_.clear();
        project_ = nullptr;
        scene_.clear();
        forget();
    }

    // ---- The contract ----

    bool on(const BlockPlace& at) override { return grid_ && cell(at).has(Cell::lit); }
    bool operate(const BlockPlace& at) override {
        if (!grid_) return false;
        Cell& one = cell(at);
        if (one.kind == 0) return false;
        const Kind& kind = kindOf(one);
        if (kind.does == Does::lever) turn(at, one, !one.has(Cell::lit));
        else if (kind.does == Does::button) {
            ++one.age; // pressed again, it stays in for longer
            later(at, kind.wait, false);
            turn(at, one, true);
        } else return false;
        return true;
    }
    std::size_t waiting() const override {
        const bool due = !timed_.empty() && std::get<0>(*timed_.begin()) <= now_;
        return lost_.size() + again_.size() + spreading_.size() + asked_.size() + (due ? 1 : 0);
    }
    std::uint64_t fired() const override { return fired_; }
    std::int64_t steps() const override { return now_; }
    void setBudget(double seconds) override { budget_ = std::max(seconds, 0.0); }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"machine"}; }

    void load(const GameData& game) override {
        std::vector<Kind> kinds;
        std::set<std::string> known;
        for (const auto& [scene, section] : game.others) {
            if (section.kind != "machine") continue;
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            Fields fields(section);
            Kind made{.block = section.name, .lit = fields.text("lit", ""), .whenOn = fields.text("when on", ""), .whenOff = fields.text("when off", ""), .file = section.file, .line = section.line};
            const std::string does = lowercase(fields.text("is", ""));
            const auto found = names.find(does);
            if (found == names.end()) wrong("'is' should be wire, switch, button, clock, and, or, not, xor, memory, delay or device");
            made.does = found->second;
            const double wait = fields.number(made.does == Does::clock ? "every" : "wait", made.does == Does::button || made.does == Does::clock ? 1 : stepLength);
            if (wait < stepLength || wait > 3600) wrong(std::string(made.does == Does::clock ? "'every'" : "'wait'") + " should be from 0.05 to 3600 seconds");
            // A clock is on for one half and off for the other.
            made.wait = std::max(std::llround(wait / stepLength / (made.does == Does::clock ? 2 : 1)), 1LL);
            fields.finish();
            if (section.name.empty()) wrong("This needs the name of a block, such as [machine wire]");
            for (const auto* block : {&made.block, &made.lit}) {
                if (!block->empty() && !known.insert(*block).second) wrong("The block '" + *block + "' is already part of a [machine]");
            }
            kinds.push_back(made);
            if (kinds.size() > 250) wrong("There can be at most 250 of these");
        }
        for (const auto& kind : kinds) {
            const auto there = [&](const std::string& block) {
                return std::any_of(game.scenes.begin(), game.scenes.end(), [&](const auto& scene) { return scene.second.landscape && scene.second.landscape->kinds->find(block); });
            };
            for (const auto* block : {&kind.block, &kind.lit}) {
                if (!block->empty() && !there(*block)) throw ProjectError(kind.file, kind.line, "There is no [block " + *block + "]");
            }
        }
        kinds_ = std::move(kinds);
    }
    void check(const GameData&) override {
        for (const auto& kind : kinds_) {
            for (const auto* line : {&kind.whenOn, &kind.whenOff}) {
                if (line->empty()) continue;
                try {
                    commands_->check(*line);
                } catch (const std::exception& error) {
                    throw ProjectError(kind.file, kind.line, error.what());
                }
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        forget();
        scene_ = scene.name;
        grid_ = kinds_.empty() ? nullptr : blocks_->find(scene_);
        if (!grid_) return;
        const BlockKinds& all = grid_->kinds();
        kindOfBlock_.assign(all.count() + 1, 0);
        shown_.assign(kinds_.size() + 1, {air, air});
        for (std::size_t i = 0; i < kinds_.size(); ++i) {
            const auto number = static_cast<std::uint8_t>(i + 1);
            const auto block = all.find(kinds_[i].block), lit = kinds_[i].lit.empty() ? block : all.find(kinds_[i].lit);
            if (!block || !lit) continue;
            kindOfBlock_[*block] = kindOfBlock_[*lit] = number;
            shown_[number] = {*block, *lit};
        }
    }
    void leave() override {
        scene_.clear();
        forget();
    }

    // Parts that have a signal, by chunk. Everything else is made again from the blocks.
    void save(SaveData& to) const override {
        for (const auto& [chunk, cells] : cells_) {
            if (!cells) continue;
            std::string text;
            for (std::size_t i = 0; i < slots; ++i) {
                const Cell& one = (*cells)[i];
                const int state = one.state & (Cell::lit | Cell::aim | Cell::input);
                if (one.kind != 0 && state != 0) text += (text.empty() ? "" : " ") + std::to_string(i) + ":" + std::to_string(state) + ":" + std::to_string(one.from);
            }
            to["machines"][std::to_string(chunk.x) + " " + std::to_string(chunk.y) + " " + std::to_string(chunk.z)] = text;
        }
        int number = 0;
        for (const auto& [due, order, at, sets, age] : timed_) {
            if (const auto chunk = cells_.find(BlockGrid::chunkOf(at)); chunk == cells_.end() || !chunk->second || (*chunk->second)[slotOf(at, chunk->first)].age != age) continue;
            to["machines waiting"][std::to_string(++number)] = std::to_string(due - now_) + " " + std::to_string(at.x) + " " + std::to_string(at.y) + " " + std::to_string(at.z) + " " + (sets ? "1" : "0");
        }
    }
    void restore(const SaveData& from) override {
        if (!grid_) return;
        const auto group = from.find("machines");
        if (group == from.end()) {
            // From before there were machines, or built by hand.
            wakeChanges();
            return;
        }
        clear();
        restoring_ = true;
        for (const auto& [name, text] : group->second) {
            std::istringstream place(name), entries(text);
            BlockPlace chunk;
            if (!(place >> chunk.x >> chunk.y >> chunk.z)) continue;
            if (!cellsOf(chunk)) continue; // nothing there any more
            Cells& cells = *cells_.at(chunk);
            std::size_t slot = 0;
            int state = 0, side = 0;
            char mark = 0;
            while (entries >> slot >> mark >> state >> mark >> side) {
                if (slot >= slots || side < 0 || side > 5 || cells[slot].kind == 0) continue;
                cells[slot].state = static_cast<std::uint8_t>(state & (Cell::lit | Cell::aim | Cell::input));
                if (kindOf(cells[slot]).does == Does::wire) cells[slot].from = static_cast<std::uint8_t>(side);
            }
        }
        restoring_ = false;
        if (const auto timed = from.find("machines waiting"); timed != from.end()) {
            std::map<int, std::string> inOrder; // "10" would come before "2"
            for (const auto& [number, text] : timed->second) inOrder[static_cast<int>(numberIn(number).value_or(0))] = text;
            for (const auto& [number, text] : inOrder) {
                std::istringstream words(text);
                long long due = 0;
                BlockPlace at;
                int sets = 0;
                if (words >> due >> at.x >> at.y >> at.z >> sets) later(at, due, sets != 0);
            }
        }
        // What had not come to its turn yet finds out by looking around.
        for (const auto& [chunk, cells] : cells_) {
            for (std::size_t i = 0; cells && i < slots; ++i) {
                Cell& one = (*cells)[i];
                if (one.kind == 0) continue;
                const BlockPlace at = placeIn(chunk, i);
                const Does does = kindOf(one).does;
                if (does == Does::wire) (one.has(Cell::lit) ? spreading_ : again_).push_back(at);
                else if (isGate(does) || does == Does::device) ask(at, one);
            }
        }
        // A wire whose signal was just being taken away.
        checkWires();
    }

    void tick(double seconds) override {
        if (!project_ || project_->paused() || !grid_ || guest()) return;
        const auto began = Time::now();
        const auto late = [&] { return std::chrono::duration<double>(Time::now() - began).count() >= budget_; };
        // Never more than two steps behind, so that a slow machine does not hurry afterwards.
        behind_ = std::min(behind_ + seconds, 2 * stepLength);
        wakeNear();
        for (int turns = 1;; ++turns) {
            if (!next()) {
                if (behind_ < stepLength) break;
                behind_ -= stepLength;
                ++now_;
            }
            if (!grid_) return; // a command went to another scene
            if (turns % turnsBetweenLooks == 0 && late()) break;
        }
        show();
    }

private:
    using Time = std::chrono::steady_clock;

    void forget() {
        clear();
        grid_ = nullptr;
        now_ = order_ = 0;
        behind_ = 0;
        fired_ = 0;
    }
    void clear() {
        cells_.clear();
        nearChunk_ = nullptr;
        lost_.clear();
        again_.clear();
        spreading_.clear();
        asked_.clear();
        looks_.clear();
        timed_.clear();
    }
    [[nodiscard]] bool guest() const { return network_->role() == NetworkRole::guest; }

    static BlockPlace placeIn(const std::string& text) {
        const Section section{.settings = {{"at", trimmed(text.starts_with("at ") ? text.substr(3) : text), "", 0}}};
        try {
            return blockAt(Fields(section).vector("at", {}));
        } catch (const ProjectError&) {
            throw CommandError("'" + trimmed(text) + "' should be a place, such as at 4, 0, 2");
        }
    }

    // ---- What is where ----

    static std::size_t slotOf(const BlockPlace& at, const BlockPlace& chunk) {
        return static_cast<std::size_t>(((at.z - chunk.z * chunkSize) * chunkSize + at.x - chunk.x * chunkSize) * chunkSize + at.y - chunk.y * chunkSize);
    }
    static BlockPlace placeIn(const BlockPlace& chunk, std::size_t slot) {
        const int number = static_cast<int>(slot);
        return {chunk.x * chunkSize + number / chunkSize % chunkSize, chunk.y * chunkSize + number % chunkSize, chunk.z * chunkSize + number / chunkSize / chunkSize};
    }
    // Neighbours are usually in the same chunk, so the last one is remembered.
    [[nodiscard]] Cell& cell(const BlockPlace& at) {
        const BlockPlace chunk = BlockGrid::chunkOf(at);
        if (!nearChunk_ || chunk != near_) {
            Cells* cells = cellsOf(chunk);
            near_ = chunk;
            nearChunk_ = cells ? cells : &nothing_;
        }
        return (*nearChunk_)[slotOf(at, chunk)];
    }
    // The parts of a chunk are looked up in the world when a signal or a player first gets there.
    // Null when it has none.
    Cells* cellsOf(const BlockPlace& chunk) {
        const auto [found, isNew] = cells_.try_emplace(chunk);
        if (!isNew) return found->second.get();
        for (std::size_t i = 0; i < slots; ++i) {
            const BlockPlace at = placeIn(chunk, i);
            const BlockId block = grid_->at(at);
            const std::uint8_t kind = kindOfBlock(block);
            if (kind == 0) continue;
            if (!found->second) found->second = std::make_unique<Cells>();
            fill((*found->second)[i], kind, at, grid_->turnAt(at), block);
        }
        return found->second.get();
    }
    [[nodiscard]] std::uint8_t kindOfBlock(BlockId block) const { return block < kindOfBlock_.size() ? kindOfBlock_[block] : std::uint8_t{0}; }
    // Machines that were there from the start wake up when a player comes near, one chunk at a time.
    void wakeNear() {
        const Scene* scene = world_->findScene(scene_);
        const std::vector<ObjectId> all = project_->everyone();
        if (!scene || all.empty()) return;
        // One player after the other, each until everything around them is awake.
        if (wakeNext_ >= wakeAll) ++wakeTurn_;
        const ObjectId player = all[wakeTurn_ % all.size()];
        const BlockPlace middle = BlockGrid::chunkOf(blockAt(scene->placement(player).position));
        if (middle != wakeMiddle_) {
            wakeMiddle_ = middle;
            wakeNext_ = 0;
        }
        constexpr int wide = 2 * wakeReach + 1;
        while (wakeNext_ < wakeAll) {
            const int i = wakeNext_++;
            const BlockPlace chunk{middle.x + i % wide - wakeReach, middle.y + i / wide % wide - wakeReach, middle.z + i / wide / wide - wakeReach};
            if (cells_.contains(chunk)) continue;
            (void)cellsOf(chunk);
            return;
        }
    }
    // A new part, without any signal.
    void fill(Cell& one, std::uint8_t kind, const BlockPlace& at, BlockTurn turned, BlockId block) {
        one = {.kind = kind, .from = static_cast<std::uint8_t>(turnedSide(front, turned)), .age = static_cast<std::uint8_t>(one.age + 1)};
        if (kind == 0) return;
        if (block != shown_[kind].first) look(at, one);
        if (restoring_) return;
        const Kind& made = kindOf(one);
        if (made.does == Does::clock) later(at, made.wait, true, one.age);
        else if (made.does == Does::wire) again_.push_back(at);
        else if (made.does != Does::lever && made.does != Does::button) ask(at, one);
    }
    [[nodiscard]] const Kind& kindOf(const Cell& one) const { return kinds_[one.kind - 1u]; }

    // Someone built or dug.
    void changed(const BlockPlace& at, BlockId block, BlockTurn turned) {
        const BlockPlace chunk = BlockGrid::chunkOf(at);
        const std::uint8_t kind = kindOfBlock(block);
        const auto known = cells_.find(chunk);
        const bool fresh = known == cells_.end(); // then it is found with everything else in there
        if (kind != 0 && !fresh && !known->second) {
            known->second = std::make_unique<Cells>();
            nearChunk_ = nullptr;
        }
        Cell& one = cell(at);
        if (one.kind == 0 && kind == 0) return;
        if (!fresh) {
            // The same part again. It may look different.
            if (one.kind == kind && (!isGate(kindOf(one).does) || one.from == turnedSide(front, turned))) {
                look(at, one);
                return;
            }
            fill(one, kind, at, turned, block);
        }
        // Everything that got its signal from here loses it, and gates have another neighbour.
        for (int way = 0; way < 6; ++way) {
            const BlockPlace next = beside(at, way);
            Cell& other = cell(next);
            if (other.kind == 0) continue;
            const Does does = kindOf(other).does;
            if (does == Does::wire) {
                if (other.has(Cell::lit) && other.from == (way ^ 1)) dark(next, other);
            } else if (isGate(does) || does == Does::device) ask(next, other);
        }
    }

    // For a game that was not saved with machines: the parts that somebody built find each other.
    void wakeChanges() {
        std::set<BlockPlace> chunks;
        for (const auto& [place, change] : grid_->changes()) {
            if (kindOfBlock(change.block) != 0) chunks.insert(BlockGrid::chunkOf(place));
        }
        for (const auto& chunk : chunks) (void)cellsOf(chunk);
    }

    // ---- Signals ----

    // Whether a part gives a signal to what is at that side of it.
    [[nodiscard]] bool gives(const Cell& one, int side) const {
        if (one.kind == 0 || !one.has(Cell::lit)) return false;
        const Does does = kindOf(one).does;
        return does != Does::device && (!isGate(does) || one.from == side);
    }
    // Whether it could, when it is on.
    [[nodiscard]] bool couldGive(const Cell& one, int side) const {
        if (one.kind == 0) return false;
        const Does does = kindOf(one).does;
        return does != Does::device && (!isGate(does) || one.from == side);
    }

    void later(const BlockPlace& at, long long steps, bool sets) { later(at, steps, sets, cell(at).age); }
    void later(const BlockPlace& at, long long steps, bool sets, std::uint8_t age) { timed_.insert({now_ + std::max(steps, 0LL), ++order_, at, sets, age}); }
    void ask(const BlockPlace& at, Cell& one) {
        if (one.has(Cell::asked)) return;
        one.set(Cell::asked, true);
        asked_.push_back(at);
    }
    void look(const BlockPlace& at, Cell& one) {
        if (one.has(Cell::looks)) return;
        one.set(Cell::looks, true);
        looks_.push_back(at);
    }

    void dark(const BlockPlace& at, Cell& one) {
        one.set(Cell::lit, false);
        look(at, one);
        lost_.push_back(at);
        again_.push_back(at); // it may have another way to a source
    }
    // A part that makes signals goes on or off.
    void turn(const BlockPlace& at, Cell& one, bool on) {
        if (one.has(Cell::lit) == on) return;
        one.set(Cell::lit, on);
        look(at, one);
        (on ? spreading_ : lost_).push_back(at);
        done(at, one, on);
    }
    void done(const BlockPlace& at, const Cell& one, bool on) {
        if (kindOf(one).does == Does::device) messages_->publish(MachineTurned{scene_, at, on});
        const std::string line = on ? kindOf(one).whenOn : kindOf(one).whenOff; // a copy, because commands can change everything
        if (line.empty()) return;
        const double z = grid_->flat() ? 0.0 : at.z;
        (void)commands_->run(line, {scene_, project_ ? project_->player() : 0, 0, Vec3{static_cast<double>(at.x), at.y + 0.5, z}});
    }

    // One part has its turn. False when there is nothing left to do in this step.
    bool next() {
        const auto take = [](std::deque<BlockPlace>& from) {
            const BlockPlace at = from.front();
            from.pop_front();
            return at;
        };
        if (!timed_.empty() && std::get<0>(*timed_.begin()) <= now_) happen();
        else if (!lost_.empty()) lose(take(lost_));
        else if (!again_.empty()) findAgain(take(again_));
        else if (!spreading_.empty()) spread(take(spreading_));
        else if (!asked_.empty()) decide(take(asked_));
        else return false;
        ++fired_;
        return true;
    }

    // It has no signal any more, so what got it from here has none either.
    void lose(const BlockPlace& at) {
        const Cell own = cell(at); // a copy, because looking further can move on to another chunk
        const bool gate = own.kind != 0 && isGate(kindOf(own).does);
        for (int side = 0; side < 6; ++side) {
            if (gate && side != own.from) continue;
            const BlockPlace place = beside(at, side);
            Cell& other = cell(place);
            if (other.kind == 0) continue;
            const Does does = kindOf(other).does;
            if (does == Does::wire) {
                if (other.has(Cell::lit) && other.from == (side ^ 1)) dark(place, other);
            } else hears(place, other, side ^ 1);
        }
    }
    // After everything that lost its signal is known, a wire can trust any neighbour that has one.
    void findAgain(const BlockPlace& at) {
        const Cell own = cell(at);
        if (own.kind == 0 || own.has(Cell::lit) || kindOf(own).does != Does::wire) return;
        for (int side = 0; side < 6; ++side) {
            if (!gives(cell(beside(at, side)), side ^ 1)) continue;
            light(at, cell(at), side);
            return;
        }
    }
    void light(const BlockPlace& at, Cell& one, int from) {
        one.set(Cell::lit, true);
        one.from = static_cast<std::uint8_t>(from);
        look(at, one);
        spreading_.push_back(at);
    }
    void spread(const BlockPlace& at) {
        const Cell own = cell(at);
        if (own.kind == 0 || !own.has(Cell::lit)) return;
        for (int side = 0; side < 6; ++side) {
            if (!gives(own, side)) continue;
            const BlockPlace place = beside(at, side);
            Cell& other = cell(place);
            if (other.kind == 0) continue;
            if (kindOf(other).does == Does::wire) {
                if (!other.has(Cell::lit)) light(place, other, side ^ 1);
            } else hears(place, other, side ^ 1);
        }
    }
    void hears(const BlockPlace& at, Cell& one, int side) {
        const Does does = kindOf(one).does;
        if (does == Does::device || (isGate(does) && one.from != side)) ask(at, one);
    }

    // A gate or a device looks at what comes in.
    void decide(const BlockPlace& at) {
        Cell own = cell(at);
        if (own.kind == 0) return;
        cell(at).set(Cell::asked, false);
        const Kind& kind = kindOf(own);
        if (kind.does != Does::device && !isGate(kind.does)) return;
        int inputs = 0, signals = 0;
        for (int side = 0; side < 6; ++side) {
            if (isGate(kind.does) && side == own.from) continue;
            const Cell& other = cell(beside(at, side));
            inputs += couldGive(other, side ^ 1);
            signals += gives(other, side ^ 1);
        }
        Cell& one = cell(at);
        if (kind.does == Does::device) {
            if (one.has(Cell::lit) == (signals > 0)) return;
            one.set(Cell::lit, signals > 0);
            look(at, one);
            done(at, one, signals > 0);
            return;
        }
        bool wants = one.has(Cell::aim);
        if (kind.does == Does::all) wants = inputs > 0 && signals == inputs;
        else if (kind.does == Does::any) wants = signals > 0;
        else if (kind.does == Does::none) wants = signals == 0;
        else if (kind.does == Does::odd) wants = signals % 2 == 1;
        else {
            if (signals > 0 && !one.has(Cell::input)) wants = !wants;
            one.set(Cell::input, signals > 0);
        }
        if (wants == one.has(Cell::aim)) return;
        one.set(Cell::aim, wants);
        later(at, kind.wait, wants);
    }

    // Something that was set to happen in this step. All of these come first, in the order in which
    // they were set, so that a gate sees everything that changes at the same time.
    void happen() {
        const auto [due, order, at, sets, age] = *timed_.begin();
        timed_.erase(timed_.begin());
        Cell& one = cell(at);
        if (one.kind == 0 || one.age != age) return;
        const Kind& kind = kindOf(one);
        if (kind.does == Does::clock) later(at, kind.wait, !sets);
        turn(at, one, sets);
    }

    // After opening a saved game: a wire that has a signal without a neighbour to get it from has none.
    void checkWires() {
        for (const auto& at : std::deque<BlockPlace>(spreading_)) {
            Cell& one = cell(at);
            const int from = one.from;
            if (one.has(Cell::lit) && !gives(cell(beside(at, from)), from ^ 1)) dark(at, cell(at));
        }
    }

    // The blocks follow a little later, a few at a time. One that goes on and off in between is left alone.
    void show() {
        for (int i = 0, seen = 0; i < looksPerFrame && seen < 50 * looksPerFrame && !looks_.empty(); ++i, ++seen) {
            const BlockPlace at = looks_.front();
            looks_.pop_front();
            Cell& one = cell(at);
            one.set(Cell::looks, false);
            if (one.kind == 0) continue;
            const auto& [plain, lit] = shown_[one.kind];
            const BlockId wanted = one.has(Cell::lit) ? lit : plain;
            if (grid_->at(at) == wanted) {
                --i; // that costs next to nothing
                continue;
            }
            showing_ = true;
            blocks_->setBlock(scene_, at, wanted, grid_->turnAt(at));
            showing_ = false;
        }
    }

    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    Commands* commands_ = nullptr;
    Network* network_ = nullptr;
    GameParts* parts_ = nullptr;
    MessageBus* messages_ = nullptr;
    Project* project_ = nullptr;
    const BlockGrid* grid_ = nullptr; // of the current scene, when it has any
    std::string scene_;
    std::vector<Kind> kinds_;
    std::vector<std::uint8_t> kindOfBlock_;           // by the number of a block
    std::vector<std::pair<BlockId, BlockId>> shown_;  // by kind: the block without and with a signal

    std::unordered_map<BlockPlace, std::unique_ptr<Cells>, Hash> cells_;
    BlockPlace near_;
    Cells* nearChunk_ = nullptr;
    Cells nothing_{}; // stands for every chunk without parts, and stays empty
    BlockPlace wakeMiddle_;
    int wakeNext_ = 0;
    std::size_t wakeTurn_ = 0; // whose surroundings are looked at

    std::deque<BlockPlace> lost_, again_, spreading_, asked_, looks_;
    std::set<std::tuple<long long, long long, BlockPlace, bool, std::uint8_t>> timed_; // when, in which order, where, on or off, and the age
    long long now_ = 0, order_ = 0;
    std::uint64_t fired_ = 0;
    double behind_ = 0, budget_ = usualBudget;
    bool showing_ = false, restoring_ = false;
    Subscription changes_, heard_;
};

} // namespace

std::unique_ptr<Module> makeMachines() { return std::make_unique<MachinesModule>(); }

} // namespace accursed
