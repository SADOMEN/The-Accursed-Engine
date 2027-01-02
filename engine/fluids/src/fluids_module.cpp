// Made by AI
#include "accursed/fluids/fluids.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <map>
#include <optional>
#include <set>
#include <sstream>
#include <tuple>
#include <utility>
#include <vector>

#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr double stepLength = 0.05; // seconds
constexpr int mostPerStep = 200;    // places that get a turn in one step
constexpr int levelReach = 8;       // blocks that a fluid looks around to lie level
constexpr int swallows = 2;         // how much of one fluid is gone for each part of the one that it only makes more of
constexpr std::size_t mostScooped = 60; // places that one bucket is filled from
constexpr double meltsAfter = 8;    // seconds until something frozen melts, and up to twice that

constexpr std::array<BlockPlace, 4> sides{BlockPlace{1, 0, 0}, {0, 0, 1}, {-1, 0, 0}, {0, 0, -1}};
BlockPlace plus(const BlockPlace& a, const BlockPlace& b) { return {a.x + b.x, a.y + b.y, a.z + b.z}; }

struct FluidKind {
    double wait = 0.15;             // seconds from one move to the next
    std::string frozen;             // the block it becomes, or empty
    double freezesAt = 0;           // degrees Celsius
    bool endless = false;           // where it is by nature
    std::string filled, empty;      // items: a full bucket of it, and what is left of that one
    std::string title;              // what players call it, or empty
    std::string file;
    int line = 0;
};
struct MixKind {
    std::string one, other, makes;
    std::string file;
    int line = 0;
};

class FluidsModule final : public Module, public Fluids, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-fluids", {0, 1}, {{"fluids", {1, 0}}}, {{"world", {1, 0}}, {"blocks", {1, 3}}, {"world building", {2, 1}}, {"commands", {1, 0}}, {"game parts", {1, 2}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        building_ = &kernel.get<WorldBuilding>();
        commands_ = &kernel.get<Commands>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        changes_ = kernel.messages().subscribe<BlockChanged>([this](const BlockChanged& change) {
            if (change.scene != scene_) return;
            wake(change.place);
            for (const auto& side : sides) wake(plus(change.place, side));
            wake(plus(change.place, {0, 1, 0}));
            wake(plus(change.place, {0, -1, 0}));
        });
        commands_->add({"pour", "pour <fluid>: fills the block where the command is done. Add 'at <x>, <y>, <z>' for another place", [this](const std::string& rest, const Doer& doer) {
            const auto at = rest.find(" at ");
            BlockPlace place;
            if (at != std::string::npos) place = placeIn(rest.substr(at + 4));
            else if (const auto own = placeOf(doer)) place = *own;
            else throw CommandError("Say where, such as: at 4, 0, 2");
            (void)pour(trimmed(rest.substr(0, at)), place, mostFluid);
        }, [this](const std::string& rest) {
            const auto at = rest.find(" at ");
            if (!kinds_.contains(trimmed(rest.substr(0, at)))) throw CommandError("There is no [fluid " + trimmed(rest.substr(0, at)) + "]");
            if (at != std::string::npos) (void)placeIn(rest.substr(at + 4));
        }});
        commands_->add({"scoop", "scoop: fills what the player holds, such as a bucket, with the fluid they point at. That needs a 'filled' and an 'empty' in its [fluid]", [this](const std::string&, const Doer& doer) { scoop(doer); }, {}});
        commands_->add({"pour out", "pour out <fluid>: empties the 'filled' item of a fluid where the player points", [this](const std::string& rest, const Doer& doer) {
            const FluidKind& kind = inBucket(rest);
            const auto hit = project_ ? project_->pointed(false) : std::nullopt;
            if (!hit || !grid() || number(kind.filled, doer) < 1) return;
            const Some there = fluidAt(hit->before);
            if (there.amount == 0 && grid()->at(hit->before) != air) return;
            if (there.amount > 0 && *there.name == rest && there.amount == mostFluid) return;
            // It can also be poured into another fluid, and then they mix.
            if (there.amount > 0 && *there.name != rest) (void)mix(hit->before, *there.name, there.amount, false, hit->before, {&rest, mostFluid});
            else (void)pour(rest, hit->before, mostFluid);
            (void)commands_->run("take 1 " + std::string(kind.filled), doer);
            if (!kind.empty.empty()) (void)commands_->run("give 1 " + std::string(kind.empty), doer);
        }, [this](const std::string& rest) {
            (void)inBucket(rest);
        }});
        commands_->addReader([this](const std::string& name, const Doer& doer) -> std::optional<std::string> {
            if (name == "pointed fluid" && grid()) {
                // From inside of a fluid everything would be that fluid, so then it does not count.
                const auto hit = project_ ? project_->pointed(true) : std::nullopt;
                const auto there = hit && (grid()->flat() || hit->side >= 0) ? fluidAt(hit->block) : Some{};
                if (there.amount == 0) return "";
                const auto kind = kinds_.find(*there.name);
                return kind == kinds_.end() || kind->second.title.empty() ? *there.name : kind->second.title;
            }
            if (name != "fluid" || !grid()) return std::nullopt;
            const auto at = placeOf(doer);
            if (!at) return std::nullopt;
            const auto found = fluidAt(*at);
            return found.amount > 0 ? *found.name : "none";
        });
        kernel.provide<Fluids>(*this);
    }

    void stop() noexcept override {
        parts_->remove(*this);
        changes_.reset();
        kinds_.clear();
        mixes_.clear();
        found_.clear();
        frozen_.clear();
        scene_.clear();
        forget();
    }

    int pour(const std::string& fluid, const BlockPlace& at, int amount) override {
        if (!kinds_.contains(fluid)) throw BlocksError("There is no [fluid " + fluid + "]");
        if (!grid()) throw BlocksError("This scene has no [landscape] to pour into");
        const auto there = fluidAt(at);
        if (there.amount == 0 && grid()->at(at) != air) return 0;
        if (there.amount > 0 && *there.name != fluid) return 0;
        const int fits = std::clamp(amount, 0, mostFluid - there.amount);
        if (fits > 0) put(at, fluid, there.amount + fits);
        return fits;
    }
    std::size_t waiting() const override { return known_.size(); }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"fluid", "mix"}; }

    void load(const GameData& game) override {
        std::map<std::string, FluidKind> kinds;
        std::vector<MixKind> mixes;
        for (const auto& [scene, section] : game.others) {
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            Fields fields(section);
            if (section.kind == "fluid") {
                for (const char* looks : {"color", "model", "light", "light reach", "light strength"}) (void)fields.find(looks); // read with the blocks
                FluidKind made{.file = section.file, .line = section.line};
                made.wait = fields.number("wait", made.wait);
                made.frozen = fields.text("frozen", "");
                made.freezesAt = fields.number("freezes at", made.freezesAt);
                made.endless = fields.yes("endless", false);
                made.filled = fields.text("filled", "");
                made.empty = fields.text("empty", "");
                made.title = fields.text("title", "");
                fields.finish();
                if (made.wait < stepLength || made.wait > 60) wrong("'wait' should be from 0.05 to 60 seconds");
                kinds[section.name] = made;
            } else if (section.kind == "mix") {
                MixKind made{.makes = fields.text("makes", section.name), .file = section.file, .line = section.line};
                const std::string of = fields.text("of", "");
                const auto comma = of.find(',');
                if (comma == std::string::npos) wrong("Say what is mixed, such as: of = water, lava");
                made.one = trimmed(of.substr(0, comma));
                made.other = trimmed(of.substr(comma + 1));
                fields.finish();
                mixes.push_back(made);
            }
        }
        for (const auto& mix : mixes) {
            for (const auto* name : {&mix.one, &mix.other}) {
                if (!kinds.contains(*name)) throw ProjectError(mix.file, mix.line, "There is no [fluid " + *name + "]");
            }
        }
        for (const auto& [name, scene] : game.scenes) {
            if (!scene.landscape) continue;
            const BlockKinds& blocks = *scene.landscape->kinds;
            for (const auto& mix : mixes) {
                if (!kinds.contains(mix.makes) && !blocks.find(mix.makes)) throw ProjectError(mix.file, mix.line, "There is no fluid or block named '" + mix.makes + "'");
            }
            for (const auto& [fluid, kind] : kinds) {
                if (!kind.frozen.empty() && !blocks.find(kind.frozen)) throw ProjectError(kind.file, kind.line, "There is no block named '" + kind.frozen + "'");
            }
        }
        kinds_ = std::move(kinds);
        mixes_ = std::move(mixes);
        found_.clear();
        for (std::size_t i = 0; i < mixes_.size(); ++i) found_.emplace(std::minmax(mixes_[i].one, mixes_[i].other), i);
        frozen_.clear();
        for (const auto& [name, kind] : kinds_) {
            if (!kind.frozen.empty()) frozen_[kind.frozen] = name;
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        forget();
    }
    // What was still flowing or melting goes on.
    void restore(const SaveData&) override {
        if (!grid()) return;
        const auto changed = grid()->changes(); // a copy
        for (const auto& [place, change] : changed) wake(place);
    }
    void leave() override {
        scene_.clear();
        forget();
    }

    void tick(double seconds) override {
        // The host of a shared game does it for everybody.
        if (!project_ || project_->paused() || !grid() || commands_->read("network", {}).value_or("") == "guest") return;
        late_ = std::min(late_ + seconds, 4 * stepLength);
        while (late_ >= stepLength) {
            late_ -= stepLength;
            ++now_;
            for (int i = 0; i < mostPerStep && !queue_.empty(); ++i) {
                const auto [due, order, place] = *queue_.begin();
                if (due > now_) break;
                queue_.erase(queue_.begin());
                known_.erase(place);
                flow(place);
            }
        }
    }

private:
    struct Some {
        const std::string* name = nullptr;
        int amount = 0;
    };

    [[nodiscard]] double number(const std::string& item, const Doer& doer) const {
        const auto text = commands_->read(item, doer);
        return text && !text->empty() ? std::strtod(text->c_str(), nullptr) : 0;
    }

    [[nodiscard]] const FluidKind& inBucket(const std::string& fluid) const {
        const auto found = kinds_.find(fluid);
        if (found == kinds_.end()) throw CommandError("There is no [fluid " + fluid + "]");
        if (found->second.filled.empty()) throw CommandError("[fluid " + fluid + "] has no 'filled', which is the item that holds it");
        return found->second;
    }

    // One full block of the fluid that the player points at, together with what lies around it.
    void scoop(const Doer& doer) {
        const auto hit = project_ ? project_->pointed(true) : std::nullopt;
        if (!hit || !grid()) return;
        const Some there = fluidAt(hit->block);
        if (there.amount == 0 || !kinds_.contains(*there.name)) return;
        const std::string fluid = *there.name;
        const FluidKind kind = kinds_.at(fluid);
        if (kind.filled.empty() || (!kind.empty.empty() && number(kind.empty, doer) < 1)) return;
        std::vector<BlockPlace> places{hit->block};
        int all = there.amount;
        for (std::size_t i = 0; i < places.size() && all < mostFluid && places.size() < mostScooped; ++i) {
            for (const auto& side : sides) {
                const BlockPlace next = plus(places[i], side);
                if ((grid()->flat() && side.z != 0) || std::find(places.begin(), places.end(), next) != places.end()) continue;
                const Some more = fluidAt(next);
                if (more.amount == 0 || *more.name != fluid) continue;
                places.push_back(next);
                all += more.amount;
            }
        }
        if (all < mostFluid) return;
        int left = mostFluid;
        for (const auto& place : places) {
            const int amount = fluidAt(place).amount, taken = std::min(amount, left);
            if (kind.endless && building_->natural(scene_, place) == grid()->at(place)) break; // there is always more of it
            put(place, fluid, amount - taken);
            if ((left -= taken) == 0) break;
        }
        if (!kind.empty.empty()) (void)commands_->run("take 1 " + kind.empty, doer);
        (void)commands_->run("give 1 " + kind.filled, doer);
    }

    void forget() {
        queue_.clear();
        known_.clear();
        now_ = order_ = 0;
        late_ = 0;
    }

    [[nodiscard]] const BlockGrid* grid() const { return scene_.empty() ? nullptr : blocks_->find(scene_); }

    [[nodiscard]] Some fluidAt(const BlockPlace& at) const {
        const BlockId id = grid()->at(at);
        if (id == air) return {};
        const BlockKind& kind = grid()->kinds().kind(id);
        return kind.fluid.empty() ? Some{} : Some{&kind.fluid, kind.amount};
    }

    static BlockPlace placeIn(const std::string& text) {
        const Section section{.settings = {{"at", trimmed(text), "", 0}}};
        try {
            return blockAt(Fields(section).vector("at", {}));
        } catch (const ProjectError&) {
            throw CommandError("'" + trimmed(text) + "' should be two or three numbers, such as 4, 0, 2");
        }
    }
    [[nodiscard]] std::optional<BlockPlace> placeOf(const Doer& doer) const {
        if (doer.at) return blockAt(*doer.at);
        const Scene* scene = world_->findScene(scene_);
        for (const ObjectId id : {doer.object, doer.player}) {
            if (scene && id != 0 && scene->has(id)) return blockAt(scene->placement(id).position);
        }
        return std::nullopt;
    }

    // Gives a place a turn, if there is anything in it that can do something.
    void wake(const BlockPlace& at) {
        if (!grid() || known_.contains(at)) return;
        const BlockId id = grid()->at(at);
        if (id == air) return;
        const BlockKind& kind = grid()->kinds().kind(id);
        double wait = 0;
        if (!kind.fluid.empty()) wait = kinds_.contains(kind.fluid) ? kinds_.at(kind.fluid).wait : 1;
        else if (const auto melts = frozen_.find(kind.name); melts != frozen_.end()) {
            if (temperature(at) <= kinds_.at(melts->second).freezesAt) return;
            const unsigned mixed = static_cast<unsigned>(at.x) * 73856093u ^ static_cast<unsigned>(at.y) * 19349663u ^ static_cast<unsigned>(at.z) * 83492791u;
            wait = meltsAfter * (1 + mixed % 100 / 100.0);
        } else return;
        known_.insert(at);
        queue_.insert({now_ + std::max<long long>(std::llround(wait / stepLength), 1), ++order_, at});
    }

    [[nodiscard]] double temperature(const BlockPlace& at) const { return building_->temperature(scene_, at); }

    void put(const BlockPlace& at, const std::string& fluid, int amount) {
        blocks_->setBlock(scene_, at, amount <= 0 ? air : *grid()->kinds().find(fluid + " " + std::to_string(amount)));
    }

    // One turn: fall, or else mix, or else give some to the side that has least.
    void flow(const BlockPlace& at) {
        const BlockId id = grid()->at(at);
        if (id == air) return;
        const std::string block = grid()->kinds().kind(id).name;
        if (const auto melts = frozen_.find(block); melts != frozen_.end()) {
            if (temperature(at) > kinds_.at(melts->second).freezesAt) put(at, melts->second, mostFluid);
            return;
        }
        const Some own = fluidAt(at);
        if (own.amount == 0) return;
        const std::string fluid = *own.name; // copies, because blocks change below
        const auto known = kinds_.find(fluid);
        if (known == kinds_.end()) return;
        const FluidKind& kind = known->second;
        int amount = own.amount;
        if (!kind.frozen.empty() && amount == mostFluid && temperature(at) <= kind.freezesAt) {
            if (const auto ice = grid()->kinds().find(kind.frozen)) blocks_->setBlock(scene_, at, *ice);
            return;
        }
        const bool endless = kind.endless && building_->natural(scene_, at) == id;
        const auto lose = [&](int some) {
            if (endless) wakeAgain(at);
            else put(at, fluid, amount -= some);
        };

        const BlockPlace below = plus(at, {0, -1, 0});
        if (below.y >= grid()->lowest()) {
            const Some under = fluidAt(below);
            const bool empty = grid()->at(below) == air;
            if (empty || (under.amount > 0 && *under.name == fluid && under.amount < mostFluid)) {
                const int falls = std::min(amount, mostFluid - under.amount);
                put(below, fluid, under.amount + falls);
                lose(falls);
                return;
            }
            if (under.amount > 0 && *under.name != fluid && mix(at, fluid, amount, endless, below, under)) return;
        }
        const bool flat = grid()->flat();
        std::optional<BlockPlace> least;
        int low = amount - 1;
        for (std::size_t i = 0; i < sides.size(); ++i) {
            // Another side comes first at each place, so that nothing leans one way.
            const BlockPlace side = sides[(i + static_cast<std::size_t>((at.x + at.z) & 3)) % 4];
            if (flat && side.z != 0) continue;
            const BlockPlace next = plus(at, side);
            const Some there = fluidAt(next);
            if (there.amount > 0 && *there.name != fluid) {
                if (mix(at, fluid, amount, endless, next, there)) return;
                continue;
            }
            if (there.amount == 0 && grid()->at(next) != air) continue;
            if (there.amount < low) {
                low = there.amount;
                least = next;
            }
        }
        if (least) {
            put(*least, fluid, low + 1);
            lose(1);
            return;
        }
        level(at, fluid, amount, endless);
    }

    // Steps of one would stay forever, as a staircase. So this looks further through the same fluid,
    // for a place with at least two less to give one to, or at least two more to take one from.
    void level(const BlockPlace& at, const std::string& fluid, int amount, bool endless) {
        constexpr int wide = 2 * levelReach + 1;
        std::array<bool, static_cast<std::size_t>(wide) * wide> seen{};
        const auto see = [&](const BlockPlace& place) {
            const int dx = place.x - at.x + levelReach, dz = place.z - at.z + levelReach;
            if (dx < 0 || dz < 0 || dx >= wide || dz >= wide) return false;
            return !std::exchange(seen[static_cast<std::size_t>(dz) * wide + static_cast<std::size_t>(dx)], true);
        };
        std::vector<BlockPlace> places{at};
        (void)see(at);
        for (std::size_t i = 0; i < places.size(); ++i) {
            for (const auto& side : sides) {
                const BlockPlace next = plus(places[i], side);
                if ((grid()->flat() && side.z != 0) || !see(next)) continue;
                const Some there = fluidAt(next);
                if (there.amount == 0 ? grid()->at(next) != air : *there.name != fluid) continue;
                if (there.amount <= amount - 2) {
                    put(next, fluid, there.amount + 1);
                    if (endless) wake(at);
                    else put(at, fluid, amount - 1);
                    return;
                }
                if (there.amount >= amount + 2) {
                    const bool more = kinds_.at(fluid).endless && building_->natural(scene_, next) == grid()->at(next);
                    put(at, fluid, amount + 1);
                    if (!more) put(next, fluid, there.amount - 1);
                    return;
                }
                if (there.amount > 0) places.push_back(next);
            }
        }
    }
    // It did not change, so nothing else wakes it.
    void wakeAgain(const BlockPlace& at) { wake(at); }

    // Two fluids touch. Whether they became something else.
    bool mix(const BlockPlace& at, const std::string& fluid, int amount, bool endless, const BlockPlace& other, const Some& there) {
        const std::string second = *there.name;
        const auto found = found_.find(std::minmax(fluid, second));
        if (found == found_.end()) return false;
        const std::string makes = mixes_.at(found->second).makes;
        if (makes == fluid || makes == second) {
            // One of them uses up the other, and some of itself, so that a bucket of acid does not eat a whole sea.
            int own = amount, others = there.amount;
            int &wins = makes == fluid ? own : others, &loses = makes == fluid ? others : own;
            const int gone = std::min(loses, wins * swallows);
            loses -= gone;
            wins -= (gone + swallows - 1) / swallows;
            if (&at != &other || own > 0) put(at, fluid, own);
            if (&at != &other || own == 0) put(other, second, others);
            return true;
        }
        if (kinds_.contains(makes)) {
            const int all = amount + there.amount, first = std::min(all, mostFluid);
            put(other, makes, first);
            if (&at != &other) put(at, makes, all - first);
            return true;
        }
        const auto block = grid()->kinds().find(makes);
        if (!block) return false;
        // A block uses up all of one and as much of the other.
        const int used = there.amount;
        blocks_->setBlock(scene_, other, *block);
        if (!endless && &at != &other) put(at, fluid, std::max(amount - used, 0));
        return true;
    }

    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    WorldBuilding* building_ = nullptr;
    Commands* commands_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    std::string scene_;
    std::map<std::string, FluidKind> kinds_;
    std::vector<MixKind> mixes_;
    std::map<std::pair<std::string, std::string>, std::size_t> found_; // the mix of two fluids
    std::map<std::string, std::string> frozen_; // blocks, and the fluid they melt into
    std::set<std::tuple<long long, long long, BlockPlace>> queue_; // when, in which order, and where
    std::set<BlockPlace> known_;                                   // the places in it
    long long now_ = 0, order_ = 0;
    double late_ = 0;
    Subscription changes_;
};

} // namespace

std::unique_ptr<Module> makeFluids() { return std::make_unique<FluidsModule>(); }

} // namespace accursed
