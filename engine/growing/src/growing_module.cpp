// Made by AI
#include "accursed/growing/growing.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <sstream>
#include <utility>

#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"
#include "accursed/tools/tools.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

constexpr int eachTime = 4;          // how many grow in one update at most
constexpr double tryAgain = 5;       // seconds, for something that has no room yet
constexpr int away = 3;              // blocks that a player has to be from where a tree comes up
constexpr int widest = 5;            // blocks that are tilled at once
constexpr double least = 0.1;        // of the usual time, however fast it is

class GrowingModule final : public Module, public Growing, public GamePart {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-growing", {0, 1}, {{"growing", {1, 1}}}, {{"world", {1, 0}}, {"blocks", {1, 3}}, {"commands", {1, 0}}, {"game parts", {1, 0}}, {"interface", {1, 0}}, {"gameplay", {1, 4}}, {"world building", {2, 0}}, {"tools", {1, 1}}}};
    }

    void start(Kernel& kernel) override {
        world_ = &kernel.get<World>();
        blocks_ = &kernel.get<Blocks>();
        interface_ = &kernel.get<Interface>();
        commands_ = &kernel.get<Commands>();
        gameplay_ = &kernel.get<Gameplay>();
        building_ = &kernel.get<WorldBuilding>();
        tools_ = &kernel.get<Tools>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        changes_ = kernel.messages().subscribe<BlockChanged>([this](const BlockChanged& change) { changed(change); });
        commands_->add({"hurry growing", "hurry growing <seconds>: everything within 3 blocks of the player grows this much sooner", [this](const std::string& rest, const Doer& who) {
            const auto at = placeOf(who);
            if (at && hurry(*at, 3, numberIn(rest).value_or(0)) == 0) interface_->say(interface_->translate("Nothing grows here"));
        }, [](const std::string& rest) {
            if (numberIn(rest).value_or(0) <= 0) throw CommandError("This needs a number of seconds, such as 'hurry growing 60'");
        }});
        commands_->add({"till", "till <width>: makes farmland out of the ground that the player points at, with the best [tool] for it that they carry. The width is 1 when it is left out", [this](const std::string& rest, const Doer&) {
            const auto hit = project_ ? project_->pointed(false) : std::nullopt;
            if (hit) (void)till(hit->block, static_cast<int>(std::clamp(numberIn(rest).value_or(1), 1.0, static_cast<double>(widest))));
        }, [](const std::string& rest) {
            const double wide = rest.empty() ? 1 : numberIn(rest).value_or(0);
            if (wide != 1 && wide != 3 && wide != widest) throw CommandError("This needs a width of 1, 3 or 5, such as 'till 3'");
        }});
        commands_->addReader([this](const std::string& name, const Doer&) -> std::optional<std::string> {
            if (name != "growing") return std::nullopt;
            const auto here = plants_.find(scene_);
            return std::to_string(here == plants_.end() ? 0 : here->second.size());
        });
        kernel.provide<Growing>(*this);
    }
    void stop() noexcept override {
        changes_.reset();
        parts_->remove(*this);
        project_ = nullptr;
        kinds_.clear();
        soils_.clear();
        tilled_.clear();
        plants_.clear();
        due_.clear();
        scene_.clear();
        now_ = 0;
    }

    // ---- The contract ----

    const std::map<std::string, GrowingKind>& kinds() const override { return kinds_; }

    std::optional<double> left(const BlockPlace& at) const override {
        const auto here = plants_.find(scene_);
        if (here == plants_.end()) return std::nullopt;
        const auto found = here->second.find(at);
        return found == here->second.end() ? std::nullopt : std::optional(std::max(found->second.when - now_, 0.0));
    }

    std::string tilled(const std::string& block) const override {
        const auto found = tilled_.find(block);
        return found == tilled_.end() ? "" : found->second;
    }
    Ground groundFor(const std::string& plant, const std::string& block) const override {
        const auto kind = kinds_.find(plant);
        if (kind == kinds_.end() || block.empty()) return Ground::bad;
        const auto& on = kind->second.on;
        const auto has = [&](const std::string& name) { return !name.empty() && std::find(on.begin(), on.end(), name) != on.end(); };
        return on.empty() || has(block) ? Ground::good : has(tilled(block)) ? Ground::needsTilling : Ground::bad;
    }

    int hurry(const BlockPlace& at, int reach, double seconds) override {
        const auto here = plants_.find(scene_);
        if (here == plants_.end()) return 0;
        int all = 0;
        for (auto one = here->second.lower_bound({at.x - reach, -1000000, -1000000}); one != here->second.end() && one->first.x <= at.x + reach; ++one) {
            if (std::abs(one->first.y - at.y) > reach || std::abs(one->first.z - at.z) > reach) continue;
            due_.erase({one->second.when, one->first});
            one->second.when = std::max(one->second.when - seconds, now_);
            due_.insert({one->second.when, one->first});
            ++all;
        }
        return all;
    }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"growing", "soil", "tilling"}; }

    void load(const GameData& game) override {
        std::map<std::string, GrowingKind> kinds;
        std::map<std::string, double> soils;
        std::map<std::string, std::string> tilled;
        std::string tool, whenTilled;
        bool any = false;
        lines_.clear();
        for (const auto& [scene, section] : game.others) {
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (section.kind == "tilling") {
                if (std::exchange(any, true)) wrong("There can only be one [tilling]");
                Fields fields(section);
                tool = fields.text("tool", "");
                whenTilled = fields.text("when tilled", "");
                fields.finish();
                const auto& all = tools_->kinds();
                if (!tool.empty() && std::none_of(all.begin(), all.end(), [&](const auto& one) { return std::find(one.second.digs.begin(), one.second.digs.end(), tool) != one.second.digs.end(); })) wrong("There is no [tool] with 'digs = " + tool + "'");
                tillingLine_ = {section.file, section.line};
            }
            if (section.kind == "soil") {
                Fields fields(section);
                if (const std::string to = fields.text("tilled", ""); !to.empty()) tilled[section.name] = to;
                const double times = fields.number("times", 1);
                fields.finish();
                if (section.name.empty()) wrong("This needs the name of a block, such as [soil dark earth]");
                if (times <= 0 || times > 100) wrong("'times' is how many times as fast plants grow there, such as 1.5");
                soils[section.name] = times;
                soilLines_[section.name] = {section.file, section.line};
            }
            if (section.kind != "growing") continue;
            if (section.name.empty()) wrong("This needs the name of a block, such as [growing seedling]");
            Fields fields(section);
            GrowingKind made{.block = section.name, .becomes = fields.text("becomes", ""), .on = {}, .faster = fields.text("faster", ""), .whenGrown = fields.text("when grown", "")};
            made.seconds = fields.number("seconds", made.seconds);
            std::istringstream pieces(fields.text("on", ""));
            for (std::string piece; std::getline(pieces, piece, ',');) {
                if (!trimmed(piece).empty()) made.on.push_back(trimmed(piece));
            }
            fields.finish();
            if (made.becomes.empty()) wrong("Say what it grows into, such as: becomes = tree");
            if (made.seconds <= 0) wrong("'seconds' should be more than 0");
            if (!made.faster.empty() && !gameplay_->values().contains(made.faster)) wrong("There is no [value " + made.faster + "]");
            lines_[section.name] = {section.file, section.line};
            if (!kinds.emplace(section.name, std::move(made)).second) wrong("There are two of these named '" + section.name + "'");
        }
        kinds_ = std::move(kinds);
        soils_ = std::move(soils);
        tilled_ = std::move(tilled);
        tool_ = std::move(tool);
        whenTilled_ = std::move(whenTilled);
    }
    // Structures and blocks are read by now.
    void check(const GameData& game) override {
        const auto onSoil = [&](const std::string& soil, const std::string& name) {
            if (std::none_of(game.scenes.begin(), game.scenes.end(), [&](const auto& scene) { return scene.second.landscape && scene.second.landscape->kinds->find(name); })) {
                throw ProjectError(soilLines_.at(soil).first, soilLines_.at(soil).second, "There is no [block " + name + "]");
            }
        };
        for (const auto& [name, times] : soils_) onSoil(name, name);
        for (const auto& [name, to] : tilled_) onSoil(name, to);
        if (!whenTilled_.empty()) {
            try {
                commands_->check(whenTilled_);
            } catch (const std::exception& error) {
                throw ProjectError(tillingLine_.first, tillingLine_.second, error.what());
            }
        }
        for (auto& [name, kind] : kinds_) {
            const auto wrong = [&, name = name](const std::string& what) { throw ProjectError(lines_.at(name).first, lines_.at(name).second, what); };
            const auto known = [&](const std::string& block) {
                return std::any_of(game.scenes.begin(), game.scenes.end(), [&](const auto& scene) { return scene.second.landscape && scene.second.landscape->kinds->find(block); });
            };
            if (!known(name)) wrong("There is no [block " + name + "]");
            kind.structure = !known(kind.becomes);
            if (kind.structure && !building_->structures().contains(kind.becomes)) wrong("There is no block and no structure named '" + kind.becomes + "'");
            for (const auto& block : kind.on) {
                if (!known(block)) wrong("There is no [block " + block + "]");
            }
            if (kind.whenGrown.empty()) continue;
            try {
                commands_->check(kind.whenGrown);
            } catch (const std::exception& error) {
                wrong(error.what());
            }
        }
    }

    void enter(Project& project, const RunningScene& scene) override {
        project_ = &project;
        scene_ = scene.name;
        if (!scene.data || !scene.data->keeps) plants_.erase(scene_);
        sort();
    }
    void leave() override {
        scene_.clear();
        due_.clear();
    }

    void tick(double seconds) override {
        if (!project_ || project_->paused() || scene_.empty()) return;
        now_ += seconds;
        for (int i = 0; i < eachTime && !due_.empty() && due_.begin()->first <= now_; ++i) grow(due_.begin()->second);
    }

    // With a tool for it, the first try tills the ground and the next one plants.
    bool canBuild(const BlockPlace& at, const std::string& block) override {
        if (!kinds_.contains(block)) return true;
        const Ground ground = groundFor(block, nameAt({at.x, at.y - 1, at.z}));
        if (ground == Ground::good) return true;
        if (ground == Ground::needsTilling) (void)till({at.x, at.y - 1, at.z}, 1);
        else interface_->say(interface_->translate("This does not grow on that ground"));
        return false;
    }

    void save(SaveData& to) const override {
        for (const auto& [scene, plants] : plants_) {
            for (const auto& [at, plant] : plants) {
                to["growing " + scene][std::to_string(at.x) + " " + std::to_string(at.y) + " " + std::to_string(at.z)] = plant.block + "|" + textOf(std::max(plant.when - now_, 0.0));
            }
        }
    }
    void restore(const SaveData& from) override {
        plants_.clear();
        for (const auto& [group, all] : from) {
            if (!group.starts_with("growing ")) continue;
            for (const auto& [place, text] : all) {
                BlockPlace at;
                const auto line = text.find('|');
                std::istringstream numbers(place);
                if (line == std::string::npos || !(numbers >> at.x >> at.y >> at.z) || !kinds_.contains(text.substr(0, line))) continue;
                plants_[group.substr(8)][at] = {text.substr(0, line), now_ + numberIn(text.substr(line + 1)).value_or(0)};
            }
        }
        sort();
    }

private:
    struct Plant {
        std::string block;
        double when = 0;
    };

    void sort() {
        due_.clear();
        const auto here = plants_.find(scene_);
        if (here == plants_.end()) return;
        for (const auto& [at, plant] : here->second) due_.insert({plant.when, at});
    }
    void forget(const BlockPlace& at) {
        const auto here = plants_.find(scene_);
        if (here == plants_.end()) return;
        const auto found = here->second.find(at);
        if (found == here->second.end()) return;
        due_.erase({found->second.when, at});
        here->second.erase(found);
    }

    void changed(const BlockChanged& change) {
        if (kinds_.empty() || change.scene != scene_) return;
        const BlockGrid* grid = blocks_->find(scene_);
        if (!grid) return;
        const std::string name = change.block == air ? "" : grid->kinds().kind(change.block).name;
        const auto kind = name.empty() ? kinds_.end() : kinds_.find(name);
        if (kind == kinds_.end()) {
            forget(change.place);
            return;
        }
        const auto here = plants_.find(scene_);
        if (here != plants_.end()) {
            const auto known = here->second.find(change.place);
            if (known != here->second.end() && known->second.block == name) return;
        }
        forget(change.place);
        if (!grows(*grid, kind->second, change.place)) return;
        put(change.place, name, kind->second.seconds * part(kind->second) / soilBelow(*grid, change.place));
    }
    [[nodiscard]] double soilBelow(const BlockGrid& grid, const BlockPlace& at) const {
        const BlockId below = grid.at({at.x, at.y - 1, at.z});
        const auto found = below == air ? soils_.end() : soils_.find(grid.kinds().kind(below).name);
        return found == soils_.end() ? 1 : found->second;
    }
    [[nodiscard]] double part(const GrowingKind& kind) const {
        return kind.faster.empty() ? 1 : std::max(1 / std::max(1 + gameplay_->value(kind.faster) / 100, 0.01), least);
    }
    [[nodiscard]] static bool grows(const BlockGrid& grid, const GrowingKind& kind, const BlockPlace& at) {
        if (kind.on.empty()) return true;
        const BlockId below = grid.at({at.x, at.y - 1, at.z});
        return below != air && std::find(kind.on.begin(), kind.on.end(), grid.kinds().kind(below).name) != kind.on.end();
    }
    // What was planted before a game asked for other ground can still grow.
    [[nodiscard]] bool stillGrows(const BlockGrid& grid, const GrowingKind& kind, const BlockPlace& at) const {
        const BlockId below = grid.at({at.x, at.y - 1, at.z});
        return grows(grid, kind, at) || (below != air && soils_.contains(grid.kinds().kind(below).name));
    }
    [[nodiscard]] std::string nameAt(const BlockPlace& at) const {
        const BlockGrid* grid = blocks_->find(scene_);
        const BlockId id = grid ? grid->at(at) : air;
        return id == air ? "" : grid->kinds().kind(id).name;
    }
    // Makes farmland there and around it, where nothing solid is on top. Grass and wild flowers make room, and what somebody planted stays.
    bool till(const BlockPlace& middle, int wide) {
        const BlockGrid* grid = blocks_->find(scene_);
        if (!grid) return false;
        // Pointing at a flower means the ground below it.
        BlockPlace start = middle;
        if (const BlockId id = grid->at(start); id != air && !grid->kinds().kind(id).solid) --start.y;
        std::vector<BlockPlace> places;
        for (int dx = -wide / 2; dx <= wide / 2; ++dx) {
            for (int dz = grid->flat() ? 0 : -wide / 2; dz <= (grid->flat() ? 0 : wide / 2); ++dz) {
                const BlockPlace at{start.x + dx, start.y, start.z + dz};
                const BlockId on = grid->at({at.x, at.y + 1, at.z});
                if (tilled(nameAt(at)).empty() || (on != air && (grid->kinds().kind(on).solid || !grid->kinds().kind(on).fluid.empty()))) continue;
                places.push_back(at);
            }
        }
        if (places.empty()) return false;
        for (const auto& at : places) {
            const ToolKind* tool = tool_.empty() ? nullptr : tools_->carried(tool_);
            if (!tool && !tool_.empty()) {
                if (at == places.front()) interface_->say(interface_->translate("This ground has to be tilled first. Needs") + " " + interface_->translate(simplest()));
                return false;
            }
            const std::string item = tool ? tool->item : "", to = tilled(nameAt(at));
            const BlockPlace above{at.x, at.y + 1, at.z};
            if (grid->at(above) != air && !kinds_.contains(nameAt(above))) blocks_->setBlock(scene_, above, air);
            blocks_->setBlock(scene_, at, *grid->kinds().find(to));
            if (!item.empty()) tools_->wear(item);
            const std::string line = whenTilled_; // a copy, because commands can change everything
            if (!line.empty()) (void)commands_->run(line, {scene_, project_->player(), 0, Vec3{static_cast<double>(at.x), at.y + 1.0, static_cast<double>(at.z)}});
        }
        return true;
    }
    // The title of the first tool that can till, for players who have none.
    [[nodiscard]] std::string simplest() const {
        const ToolKind* best = nullptr;
        for (const auto& [name, kind] : tools_->kinds()) {
            if (std::find(kind.digs.begin(), kind.digs.end(), tool_) != kind.digs.end() && (!best || std::pair{kind.level, kind.times} < std::pair{best->level, best->times})) best = &kind;
        }
        if (!best) return tool_;
        const auto item = gameplay_->items().find(best->item);
        return item == gameplay_->items().end() || item->second.title.empty() ? best->item : item->second.title;
    }
    void put(const BlockPlace& at, const std::string& block, double seconds) {
        plants_[scene_][at] = {block, now_ + seconds};
        due_.insert({now_ + seconds, at});
    }

    void grow(const BlockPlace at) { // a copy, because forgetting the plant takes away the place that it was called with
        const std::string name = plants_.at(scene_).at(at).block;
        const GrowingKind kind = kinds_.contains(name) ? kinds_.at(name) : GrowingKind{};
        const BlockGrid* grid = blocks_->find(scene_);
        forget(at);
        if (!grid || kind.becomes.empty()) return;
        // The host does it for everyone.
        if (commands_->read("network", {}).value_or("") == "guest") return;
        const BlockId now = grid->at(at);
        if (now == air || grid->kinds().kind(now).name != name || !stillGrows(*grid, kind, at)) return;
        if (!kind.structure) {
            blocks_->setBlock(scene_, at, *grid->kinds().find(kind.becomes), grid->turnAt(at));
        } else {
            if (near(at)) {
                put(at, name, tryAgain);
                return;
            }
            blocks_->setBlock(scene_, at, air);
            for (const auto& [place, block] : building_->structures().at(kind.becomes).blocks) {
                const BlockPlace there{at.x + place.x, at.y + place.y, at.z + place.z};
                const auto id = block.block.empty() ? std::nullopt : grid->kinds().find(block.block);
                if (id && grid->at(there) == air) blocks_->setBlock(scene_, there, grid->flat() ? *id : grid->kinds().asGrown(*id), block.turn);
            }
        }
        if (!kind.whenGrown.empty()) (void)commands_->run(kind.whenGrown, {scene_, project_->player(), 0, Vec3{static_cast<double>(at.x), at.y + 0.5, static_cast<double>(at.z)}});
    }
    // Whether a player stands so close that a tree would come up around them.
    [[nodiscard]] bool near(const BlockPlace& at) const {
        const Scene* scene = world_->findScene(scene_);
        if (!scene) return false;
        const std::vector<ObjectId> all = project_->everyone();
        return std::any_of(all.begin(), all.end(), [&](ObjectId one) {
            const BlockPlace player = blockAt(scene->placement(one).position);
            return std::abs(player.x - at.x) < away && std::abs(player.z - at.z) < away && std::abs(player.y - at.y) < 3 * away;
        });
    }
    [[nodiscard]] std::optional<BlockPlace> placeOf(const Doer& who) const {
        if (who.at) return blockAt(*who.at);
        const Scene* scene = world_->findScene(scene_);
        return scene && scene->has(who.player) ? std::optional(blockAt(scene->placement(who.player).position)) : std::nullopt;
    }

    std::map<std::string, std::string> tilled_; // what a block becomes
    std::string tool_, whenTilled_;
    std::pair<std::string, int> tillingLine_;
    Tools* tools_ = nullptr;
    std::map<std::string, double> soils_; // how many times as fast plants grow on a block
    std::map<std::string, GrowingKind> kinds_;
    std::map<std::string, std::pair<std::string, int>> lines_, soilLines_;
    std::map<std::string, std::map<BlockPlace, Plant>> plants_;      // by scene
    std::set<std::pair<double, BlockPlace>> due_;                    // of this scene, the first one first
    double now_ = 0;
    std::string scene_;
    World* world_ = nullptr;
    Blocks* blocks_ = nullptr;
    Interface* interface_ = nullptr;
    Commands* commands_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    WorldBuilding* building_ = nullptr;
    GameParts* parts_ = nullptr;
    Project* project_ = nullptr;
    Subscription changes_;
};

} // namespace

std::unique_ptr<Module> makeGrowing() { return std::make_unique<GrowingModule>(); }

} // namespace accursed
