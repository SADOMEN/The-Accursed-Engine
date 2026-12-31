// Made by AI
#include "accursed/tools/tools.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <deque>
#include <optional>
#include <set>
#include <sstream>
#include <utility>

#include "accursed/building/building.hpp"
#include "accursed/commands/commands.hpp"
#include "accursed/gameplay/gameplay.hpp"
#include "accursed/interface/interface.hpp"
#include "accursed/kernel/kernel.hpp"
#include "accursed/project/project.hpp"
#include "accursed/world/world_module.hpp"

namespace accursed {

namespace {

// ---- Numbers worth changing ----
constexpr int mostNamed = 6;    // kinds of ore that one look at the ground names
constexpr int mostProspected = 16;
constexpr double mostReach = 10;           // blocks further than usual
constexpr std::size_t mostBuilt = 20000;   // places to remember, so that building there again does not count
// How much of the ground is ore, and what players read then.
constexpr std::array<std::pair<double, const char*>, 4> amounts{{{0.008, "a lot"}, {0.003, "a good amount"}, {0.0008, "some"}, {0, "a trace"}}};

class ToolsModule final : public Module, public Tools, public GamePart, public Digger {
public:
    ModuleInfo info() const override {
        return {"AI_accursed-tools", {0, 1}, {{"tools", {1, 1}}}, {{"commands", {1, 0}}, {"game parts", {1, 0}}, {"interface", {1, 0}}, {"gameplay", {1, 4}}, {"world", {1, 0}}, {"world building", {2, 5}}}};
    }

    void start(Kernel& kernel) override {
        interface_ = &kernel.get<Interface>();
        commands_ = &kernel.get<Commands>();
        gameplay_ = &kernel.get<Gameplay>();
        building_ = &kernel.get<WorldBuilding>();
        world_ = &kernel.get<World>();
        parts_ = &kernel.get<GameParts>();
        parts_->add(*this);
        commands_->add({"mend tools", "mend tools: every tool of the player is like new", [this](const std::string&, const Doer&) { mend(); }, {}});
        commands_->add({"prospect", "prospect <blocks>: tells which ore is within so many blocks of the player. 'prospect below <blocks>' tells what lies anywhere below", [this](const std::string& rest, const Doer& who) { prospect(rest, who); }, [](const std::string& rest) { (void)wayOf(rest); }});
        commands_->addReader([this](const std::string& name, const Doer&) { return read(name); });
        kernel.provide<Tools>(*this);
    }
    void stop() noexcept override {
        parts_->remove(*this);
        project_ = nullptr;
        kinds_.clear();
        used_.clear();
        made_ = nullptr;
        madeKinds_.clear();
    }

    // ---- The contract ----

    const std::map<std::string, ToolKind>& kinds() const override { return kinds_; }

    const ToolKind* toolFor(const std::string& block) const override {
        const BlockSounds* about = aboutOf(block);
        return about ? best(*about) : nullptr;
    }
    int left(const std::string& item) const override {
        const ToolKind* kind = kindOf(item);
        if (!kind || kind->lasts <= 0) return 0;
        const auto used = used_.find(item);
        return std::max(static_cast<int>(std::ceil(lasting(*kind) - (used == used_.end() ? 0 : used->second))), 1);
    }
    void mend() override { used_.clear(); }
    void mend(const std::string& item) override { used_.erase(item); }
    void useMade(MadeTools* made) override {
        made_ = made;
        madeKinds_.clear();
    }
    double worn(const std::string& item) const override {
        const ToolKind* kind = kindOf(item);
        const auto used = used_.find(item);
        return !kind || kind->lasts <= 0 || used == used_.end() ? 0 : std::clamp(used->second / lasting(*kind), 0.0, 1.0);
    }
    void become(const std::string& item, const std::string& other) override {
        const double share = worn(item);
        const ToolKind* kind = kindOf(other);
        used_.erase(item);
        if (kind && share > 0) used_[other] = share * lasting(*kind);
    }

    // ---- For the project, which does the digging ----

    Digging digging(const std::string&, const BlockSounds& about) const override {
        const ToolKind* tool = best(about);
        const bool enough = about.toolLevel <= (tool ? tool->level : 0);
        double seconds = about.hardness * (enough ? 1 : without_);
        if (tool) seconds /= tool->times;
        if (!faster_.empty()) seconds /= std::max(1 + gameplay_->value(faster_) / 100, 0.01);
        return {seconds, enough};
    }
    void dug(const std::string&, const BlockSounds& about) override {
        if (const ToolKind* tool = best(about)) wear(std::string(tool->item));
    }
    const ToolKind* carried(const std::string& digs) const override {
        BlockSounds any;
        any.tool = digs;
        return best(any);
    }
    void wear(const std::string& name) override {
        if (const ToolKind* made = madeKind(name)) {
            const double most = lasting(*made);
            const bool wasBlunt = blunt(name);
            if (made->lasts > 0) used_[name] = std::min(used_[name] + 1, most);
            if (!wasBlunt && blunt(name)) interface_->say(interface_->translate(titleOf(name)) + " " + interface_->translate("is blunt now. Mend it"));
            return made_->used(name);
        }
        const auto tool = kinds_.find(itemBase(name));
        if (tool == kinds_.end() || tool->second.lasts <= 0) return;
        // A worked one, when they have no plain one.
        const std::vector<std::string> worked = gameplay_->count(name) > 0 ? std::vector<std::string>{} : gameplay_->carriedOf(itemBase(name));
        const std::string item = worked.empty() ? name : worked.back(); // a copy, because commands can change everything
        if (++used_[item] < lasting(tool->second)) return;
        used_.erase(item);
        gameplay_->give(item, -1);
        interface_->say(interface_->translate(titleOf(item)) + " " + interface_->translate("broke"));
        if (!whenBroken_.empty() && project_) (void)commands_->run(whenBroken_, {project_->currentScene(), project_->player(), 0});
    }

    void built(const BlockPlace& place, const BlockSounds& about) override {
        // Seeds and other things that take no time to dig are planted, not built.
        if (about.hardness <= 0 || whenBuilt_.empty() || !project_ || !builtAt_.insert(place).second) return;
        builtInOrder_.push_back(place);
        if (builtInOrder_.size() > mostBuilt) {
            builtAt_.erase(builtInOrder_.front());
            builtInOrder_.pop_front();
        }
        const std::string line = whenBuilt_; // a copy, because commands can change everything
        (void)commands_->run(line, {project_->currentScene(), project_->player(), 0, Vec3{static_cast<double>(place.x), place.y + 0.5, static_cast<double>(place.z)}});
    }
    double reach() const override { return further_.empty() ? 0 : std::clamp(gameplay_->value(further_), 0.0, mostReach); }

    // ---- As a part of the game ----

    std::vector<std::string> sections() const override { return {"tool", "digging"}; }

    void load(const GameData& game) override {
        std::map<std::string, ToolKind> kinds;
        std::string faster, longer, further, whenBroken, whenBuilt;
        double without = 3;
        bool any = false;
        for (const auto& [scene, section] : game.others) {
            const auto wrong = [&section = section](const std::string& what) { throw ProjectError(section.file, section.line, what); };
            if (section.kind == "digging") {
                if (std::exchange(any, true)) wrong("There can only be one [digging]");
                Fields fields(section);
                faster = fields.text("faster", "");
                longer = fields.text("lasts longer", "");
                without = fields.number("without the tool", without);
                further = fields.text("reaches further", "");
                whenBroken = fields.text("when broken", "");
                whenBuilt = fields.text("when built", "");
                fields.finish();
                for (const auto& value : {faster, longer, further}) {
                    if (!value.empty() && !gameplay_->values().contains(value)) wrong("There is no [value " + value + "]");
                }
                if (without < 1) wrong("'without the tool' is how many times as long it takes, such as 3");
            }
            if (section.kind != "tool") continue;
            if (!gameplay_->items().contains(section.name)) wrong("There is no [item " + section.name + "]");
            Fields fields(section);
            ToolKind made{.item = section.name};
            std::istringstream pieces(fields.text("digs", ""));
            for (std::string piece; std::getline(pieces, piece, ',');) {
                if (!trimmed(piece).empty()) made.digs.push_back(trimmed(piece));
            }
            made.level = static_cast<int>(fields.number("level", made.level));
            made.times = fields.number("times", made.times);
            made.lasts = fields.number("lasts", made.lasts);
            fields.finish();
            if (made.digs.empty()) wrong("Say what kind of tool it is, such as: digs = pick");
            if (made.times <= 0) wrong("'times' should be more than 0");
            if (made.level < 0 || made.lasts < 0) wrong("'level' and 'lasts' should be 0 or more");
            if (!kinds.emplace(section.name, std::move(made)).second) wrong("There are two of these named '" + section.name + "'");
        }
        kinds_ = std::move(kinds);
        faster_ = std::move(faster);
        longer_ = std::move(longer);
        further_ = std::move(further);
        whenBroken_ = std::move(whenBroken);
        whenBuilt_ = std::move(whenBuilt);
        without_ = without;
    }
    void check(const GameData& game) override {
        if (!whenBroken_.empty()) commands_->check(whenBroken_);
        if (!whenBuilt_.empty()) commands_->check(whenBuilt_);
        // A block that no tool can dig is a slip of the pen, unless a game has no tools at all.
        for (const auto& [name, scene] : game.scenes) {
            if (!scene.landscape || kinds_.empty()) continue;
            for (const auto& [block, about] : scene.landscape->sounds) {
                if (!about.tool.empty() && !weakest(about)) throw ProjectError(scene.file, 1, "[block " + block + "] asks for a '" + about.tool + "' of level " + std::to_string(about.toolLevel) + ", but there is no such [tool]");
            }
        }
    }

    void enter(Project& project, const RunningScene&) override {
        project_ = &project;
        project.useDigger(this);
        builtAt_.clear();
        builtInOrder_.clear();
    }

    void save(SaveData& to) const override {
        for (const auto& [item, used] : used_) to["tools"][item] = textOf(used);
    }
    void restore(const SaveData& from) override {
        used_.clear();
        const auto all = from.find("tools");
        if (all == from.end()) return;
        for (const auto& [item, used] : all->second) {
            if (kinds_.contains(itemBase(item)) || (made_ && madeKind(item))) used_[item] = numberIn(used).value_or(0);
        }
    }

private:
    // How far to look, and whether it is down.
    [[nodiscard]] static std::pair<int, bool> wayOf(const std::string& rest) {
        const bool down = rest.starts_with("below");
        const auto reach = numberIn(trimmed(down ? rest.substr(5) : rest));
        if (!reach || *reach < 1 || *reach > mostProspected || *reach != std::floor(*reach)) throw CommandError("This needs a number of blocks from 1 to " + std::to_string(mostProspected) + ", such as 'prospect 6' or 'prospect below 8'");
        return {static_cast<int>(*reach), down};
    }
    void prospect(const std::string& rest, const Doer& who) const {
        const auto [reach, down] = wayOf(rest);
        const std::string scene = project_ ? project_->currentScene() : "";
        const Scene* here = world_->findScene(scene);
        if (!here || !here->has(who.player)) return;
        std::vector<std::pair<double, std::string>> found;
        for (const auto& [name, share] : building_->oreNear(scene, blockAt(here->placement(who.player).position), reach, down)) found.emplace_back(share, name);
        if (found.empty()) {
            interface_->say(interface_->translate(down ? "There is no ore below here" : "There is no ore near here"));
            return;
        }
        std::sort(found.rbegin(), found.rend());
        std::string text;
        for (std::size_t i = 0; i < found.size() && i < mostNamed; ++i) {
            const auto& [share, name] = found[i];
            const auto amount = std::find_if(amounts.begin(), amounts.end(), [share = share](const auto& one) { return share >= one.first; });
            text += (i == 0 ? "" : ", ") + interface_->translate(name) + ": " + interface_->translate(amount->second);
        }
        interface_->say(interface_->translate(down ? "Below here" : "Near here") + " - " + text);
    }

    [[nodiscard]] static bool fits(const ToolKind& kind, const BlockSounds& about) {
        return !about.tool.empty() && std::find(kind.digs.begin(), kind.digs.end(), about.tool) != kind.digs.end();
    }
    // One that is good enough comes first, and then the fastest.
    [[nodiscard]] const ToolKind* best(const BlockSounds& about) const {
        const ToolKind* found = nullptr;
        const auto rank = [&](const ToolKind& kind) { return std::pair{kind.level >= about.toolLevel, kind.times}; };
        for (const auto& [item, kind] : kinds_) {
            if (fits(kind, about) && (!found || rank(kind) > rank(*found)) && !gameplay_->carriedOf(item).empty()) found = &kind;
        }
        for (const auto& base : made_ ? made_->bases() : std::vector<std::string>{}) {
            for (const auto& item : gameplay_->carriedOf(base)) {
                const ToolKind* kind = madeKind(item);
                if (kind && fits(*kind, about) && !blunt(item) && (!found || rank(*kind) > rank(*found))) found = kind;
            }
        }
        return found;
    }
    [[nodiscard]] const ToolKind* madeKind(const std::string& item) const {
        if (!made_ || item.find(workedMark) == std::string::npos) return nullptr;
        auto known = madeKinds_.find(item);
        if (known == madeKinds_.end()) known = madeKinds_.emplace(item, made_->tool(item)).first;
        return known->second ? &*known->second : nullptr;
    }
    [[nodiscard]] const ToolKind* kindOf(const std::string& item) const {
        if (const ToolKind* made = madeKind(item)) return made;
        const auto kind = kinds_.find(itemBase(item));
        return kind == kinds_.end() ? nullptr : &kind->second;
    }
    [[nodiscard]] bool blunt(const std::string& item) const {
        const ToolKind* kind = madeKind(item);
        const auto used = used_.find(item);
        return kind && kind->lasts > 0 && used != used_.end() && used->second >= lasting(*kind);
    }
    // The simplest one that gets something out of a block, or null.
    [[nodiscard]] const ToolKind* weakest(const BlockSounds& about) const {
        const ToolKind* found = nullptr;
        for (const auto& [item, kind] : kinds_) {
            if (fits(kind, about) && kind.level >= about.toolLevel && (!found || std::pair{kind.level, kind.times} < std::pair{found->level, found->times})) found = &kind;
        }
        return found;
    }
    [[nodiscard]] double lasting(const ToolKind& kind) const { return kind.lasts * (longer_.empty() ? 1 : std::max(1 + gameplay_->value(longer_) / 100, 0.01)); }
    [[nodiscard]] const BlockSounds* aboutOf(const std::string& block) const {
        if (!project_ || !project_->game().scenes.contains(project_->currentScene())) return nullptr;
        const auto& land = project_->game().scenes.at(project_->currentScene()).landscape;
        if (!land) return nullptr;
        const auto found = land->sounds.find(block);
        return found == land->sounds.end() ? nullptr : &found->second;
    }
    [[nodiscard]] std::string titleOf(const std::string& item) const {
        const auto found = gameplay_->items().find(item);
        return found == gameplay_->items().end() || found->second.title.empty() ? item : found->second.title;
    }

    // "pointed tool" is what the player would dig with at what they point at, or what they are missing.
    [[nodiscard]] std::optional<std::string> read(const std::string& name) const {
        if (name != "pointed tool") return std::nullopt;
        const auto block = commands_->read("pointed kind", {});
        const BlockSounds* about = block && !block->empty() ? aboutOf(*block) : nullptr;
        if (!about || about->tool.empty()) return "";
        const ToolKind* tool = best(*about);
        if (about->toolLevel > (tool ? tool->level : 0)) {
            const ToolKind* needed = weakest(*about);
            return needed ? interface_->translate("Needs") + " " + interface_->translate(titleOf(needed->item)) : "";
        }
        if (!tool) return "";
        const int more = left(tool->item);
        return interface_->translate(titleOf(tool->item)) + (more > 0 ? " (" + std::to_string(more) + ")" : "");
    }

    std::map<std::string, ToolKind> kinds_;
    MadeTools* made_ = nullptr;
    mutable std::map<std::string, std::optional<ToolKind>> madeKinds_; // of those that somebody asked for
    std::map<std::string, double> used_; // blocks that the one in use of each kind has dug
    std::string faster_, longer_, further_, whenBroken_, whenBuilt_;
    std::set<BlockPlace> builtAt_; // where a block that the player built has counted
    std::deque<BlockPlace> builtInOrder_;
    double without_ = 3;
    Interface* interface_ = nullptr;
    Commands* commands_ = nullptr;
    Gameplay* gameplay_ = nullptr;
    GameParts* parts_ = nullptr;
    WorldBuilding* building_ = nullptr;
    World* world_ = nullptr;
    Project* project_ = nullptr;
};

} // namespace

std::unique_ptr<Module> makeTools() { return std::make_unique<ToolsModule>(); }

} // namespace accursed
